// SPDX-License-Identifier: Apache-2.0
//
// Banc de mesure des performances du pipeline (sans Qt). N'est PAS un test :
// il chronomètre chaque étape sur une image donnée et affiche les temps
// (min / médiane sur N répétitions) et la mémoire de pointe du processus.
// Protocole et résultats : docs/performance-audit.md.
//
// Usage : openstitch-bench <image> [--reps N] [--dpi D] [--order]
//                          [--save-osp projet.osp] [--from-osp projet.osp]
//
// Les étapes enchaînées reprennent exactement les appels de l'application :
// segmentation et auto-numérisation avec les valeurs par défaut du dialogue
// desktop (cf. apps/cli/main.cpp run_digitize), puis ce que
// MainWindow::refreshImage recalcule après CHAQUE mutation du document
// (apply_pipeline + refresh_context).
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <random>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "openstitch/autodigitize/autodigitize.hpp"
#include "openstitch/formats/dst.hpp"
#include "openstitch/image/image.hpp"
#include "openstitch/image/ops.hpp"
#include "openstitch/optimization/order.hpp"
#include "openstitch/project_io/project_io.hpp"
#include "openstitch/segmentation/color_merge.hpp"
#include "openstitch/segmentation/segmentation.hpp"
#include "openstitch/stitch/sequence.hpp"
#include "openstitch/stitch_generation/generate.hpp"
#include "openstitch/stitch_generation/overrides.hpp"
#include "openstitch/vectorization/vectorize.hpp"

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
// clang-format off
#include <psapi.h>
// clang-format on
#endif

using namespace openstitch;

namespace {

double peak_mb() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        return static_cast<double>(pmc.PeakWorkingSetSize) / (1024.0 * 1024.0);
    }
#endif
    return 0.0;
}

double current_mb() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        return static_cast<double>(pmc.WorkingSetSize) / (1024.0 * 1024.0);
    }
#endif
    return 0.0;
}

// Chronomètre `fn` `reps` fois ; la première exécution est rapportée à part
// (démarrage à froid : caches, allocations initiales, initialisation OpenCV).
void measure(const char* label, int reps, const std::function<void()>& fn) {
    std::vector<double> ms;
    ms.reserve(static_cast<std::size_t>(reps));
    for (int r = 0; r < reps; ++r) {
        const auto t0 = std::chrono::steady_clock::now();
        fn();
        const auto t1 = std::chrono::steady_clock::now();
        ms.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
    }
    const double first = ms.front();
    std::vector<double> warm(ms.begin() + (reps > 1 ? 1 : 0), ms.end());
    std::sort(warm.begin(), warm.end());
    std::printf("%-44s froid %9.2f ms | chaud min %9.2f med %9.2f ms | pic %7.1f Mo\n", label,
                first, warm.front(), warm[warm.size() / 2], peak_mb());
    std::fflush(stdout);
}

std::uint64_t fnv(const std::vector<std::uint32_t>& v) {
    std::uint64_t h = 1469598103934665603ull;
    for (const std::uint32_t x : v) {
        h ^= x;
        h *= 1099511628211ull;
    }
    return h;
}

std::uint64_t image_fingerprint(const image::Image& img) {
    std::uint64_t h = 1469598103934665603ull;
    for (const std::uint8_t x : img.rgba) {
        h ^= x;
        h *= 1099511628211ull;
    }
    return h;
}

// Empreinte des régions vivantes (identifiant, couleur, nombre de pixels).
std::uint64_t regions_fingerprint(const segmentation::Segmentation& seg) {
    std::vector<std::uint32_t> v;
    for (const auto& slot : seg.region_slots) {
        if (slot) {
            v.push_back(static_cast<std::uint32_t>(slot->id.value));
            v.push_back((std::uint32_t{slot->rgb[0]} << 16) | (std::uint32_t{slot->rgb[1]} << 8) |
                        slot->rgb[2]);
            v.push_back(static_cast<std::uint32_t>(slot->pixel_count));
        }
    }
    return fnv(v);
}

// Chaîne de Studio après `segment` (`segmentImageSource`) : couleur moyenne de chaque région, puis
// réduction à 8 teintes (recoloration seule) ; et réduction avec fusion des régions voisines de
// même teinte (auto-numérisation). La copie de la segmentation est comprise dans la mesure.
void bench_region_colors(const char* label, const segmentation::Segmentation& seg,
                         const image::Image& img, int reps) {
    segmentation::Segmentation colored;
    measure((std::string("couleurs moyennes (") + label + ")").c_str(), reps, [&] {
        colored = seg;
        segmentation::assign_region_mean_colors(colored, img);
    });
    segmentation::Segmentation recolored;
    measure((std::string("réduction 8 teintes (") + label + ")").c_str(), reps, [&] {
        recolored = colored;
        const auto plan = segmentation::plan_reduce_colors(recolored, 8, 0.0, false);
        (void)segmentation::apply_color_merge(recolored, plan);
    });
    segmentation::Segmentation merged;
    measure((std::string("réduction 6 teintes + fusion (") + label + ")").c_str(), reps, [&] {
        merged = colored;
        const auto plan = segmentation::plan_reduce_colors(merged, 6, 0.0, true);
        (void)segmentation::apply_color_merge(merged, plan);
    });
    std::printf("  empreintes : moyennes %016llx | 8 teintes %016llx | fusion %016llx %016llx "
                "(%zu régions)\n",
                static_cast<unsigned long long>(regions_fingerprint(colored)),
                static_cast<unsigned long long>(regions_fingerprint(recolored)),
                static_cast<unsigned long long>(regions_fingerprint(merged)),
                static_cast<unsigned long long>(fnv(merged.labels)), merged.region_count());
}

double dist(Vec2um a, Vec2um b) {
    return length_um(a - b);
}

void bench_order(int reps) {
    for (const int n : {100, 1000, 5000}) {
        std::mt19937 rng(42);
        std::vector<optimization::OrderItem> items;
        for (int i = 0; i < n; ++i) {
            optimization::OrderItem it;
            it.id = ObjectId{static_cast<std::uint64_t>(i + 1)};
            const auto c = static_cast<std::uint8_t>(rng() % 8);
            it.rgb = {c, c, c};
            it.centroid = Vec2um{Micrometers{static_cast<std::int32_t>(rng() % 200000)},
                                 Micrometers{static_cast<std::int32_t>(rng() % 200000)}};
            it.area_mm2 = static_cast<double>(rng() % 10000) / 10.0;
            items.push_back(it);
        }
        for (const auto [name, strategy] :
             {std::pair{"ByColor", optimization::OrderStrategy::ByColor},
              std::pair{"ByProximity", optimization::OrderStrategy::ByProximity},
              std::pair{"ColorThenProximity", optimization::OrderStrategy::ColorThenProximity},
              std::pair{"Layered", optimization::OrderStrategy::LayeredColorThenProximity}}) {
            const std::string label = "order " + std::string(name) + " n=" + std::to_string(n);
            measure(label.c_str(), reps, [&] {
                const auto order = optimization::optimize_order(items, strategy);
                if (order.size() != items.size()) {
                    std::abort();
                }
            });
        }
    }
}

// Écart entre le coût estimé par centroïdes (ce que l'optimiseur minimise)
// et le déplacement réel entre la sortie d'un objet et l'entrée du suivant
// dans la séquence effective.
void report_travel(const document::Project& project, const stitch::StitchSequence& seq) {
    std::vector<ObjectId> order;
    std::vector<Vec2um> first;
    std::vector<Vec2um> last;
    for (const auto& c : seq.commands) {
        if (!c.source.valid()) {
            continue;
        }
        if (order.empty() || order.back() != c.source) {
            order.push_back(c.source);
            first.push_back(c.pos);
            last.push_back(c.pos);
        } else {
            last.back() = c.pos;
        }
    }
    double real = 0.0;
    for (std::size_t i = 1; i < order.size(); ++i) {
        real += dist(last[i - 1], first[i]);
    }
    double jumps = 0.0;
    for (std::size_t i = 1; i < seq.commands.size(); ++i) {
        if (seq.commands[i].type == stitch::CommandType::Jump) {
            jumps += dist(seq.commands[i - 1].pos, seq.commands[i].pos);
        }
    }
    // Centroïdes (boîte englobante du contour extérieur, même calcul que
    // autodigitize::order_in_layers) dans l'ordre du document.
    double centroidCost = 0.0;
    std::optional<Vec2um> prev;
    for (const auto& e : project.embroidery_objects) {
        const auto* vec = project.findObject(e.source_vector);
        if (vec == nullptr) {
            continue;
        }
        std::int64_t x0 = INT64_MAX, y0 = INT64_MAX, x1 = INT64_MIN, y1 = INT64_MIN;
        for (const auto& set : vec->paths) {
            for (const auto& n : set.outer.nodes) {
                x0 = std::min<std::int64_t>(x0, n.pos.x.value);
                y0 = std::min<std::int64_t>(y0, n.pos.y.value);
                x1 = std::max<std::int64_t>(x1, n.pos.x.value);
                y1 = std::max<std::int64_t>(y1, n.pos.y.value);
            }
        }
        if (x0 > x1) {
            continue;
        }
        const Vec2um c{Micrometers{static_cast<std::int32_t>((x0 + x1) / 2)},
                       Micrometers{static_cast<std::int32_t>((y0 + y1) / 2)}};
        if (prev) {
            centroidCost += dist(*prev, c);
        }
        prev = c;
    }
    std::printf("travel : centroïdes %.1f mm | sortie->entrée réel %.1f mm | somme sauts %.1f mm "
                "(%zu blocs d'objets)\n",
                centroidCost / 1000.0, real / 1000.0, jumps / 1000.0, order.size());
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: openstitch-bench <image> [--reps N] [--dpi D] [--order] "
                             "[--satin-bands] [--knockout]\n");
        return 2;
    }
    std::string imagePath = argv[1];
    int reps = 5;
    double dpi = 96.0;
    bool orderOnly = false;
    bool satinBands = false;
    bool knockout = false;
    bool segOnly = false;
    std::string saveOsp;
    std::string fromOsp;
    for (int i = 2; i < argc; ++i) {
        if (std::strcmp(argv[i], "--reps") == 0 && i + 1 < argc) {
            reps = std::max(1, std::atoi(argv[++i]));
        } else if (std::strcmp(argv[i], "--dpi") == 0 && i + 1 < argc) {
            dpi = std::atof(argv[++i]);
        } else if (std::strcmp(argv[i], "--order") == 0) {
            orderOnly = true;
        } else if (std::strcmp(argv[i], "--seg-only") == 0) {
            segOnly = true; // s'arrête après la chaîne de segmentation
        } else if (std::strcmp(argv[i], "--satin-bands") == 0) {
            satinBands =
                true; // option « Satin automatique » du dialogue (essai de satin par région)
        } else if (std::strcmp(argv[i], "--knockout") == 0) {
            knockout = true; // option « Retirer les recouvrements » (HP-ENG-011)
        } else if (std::strcmp(argv[i], "--save-osp") == 0 && i + 1 < argc) {
            saveOsp = argv[++i];
        } else if (std::strcmp(argv[i], "--from-osp") == 0 && i + 1 < argc) {
            fromOsp = argv[++i]; // <image> ignorée : projet déjà numérisé
        }
    }
    if (orderOnly) {
        bench_order(reps);
        return 0;
    }

    std::printf("image %s | reps %d | dpi %.1f | mémoire de départ %.1f Mo\n", imagePath.c_str(),
                reps, dpi, current_mb());

    document::Project project;
    if (!fromOsp.empty()) {
        auto loaded = project_io::load_project(fromOsp);
        if (!loaded) {
            std::fprintf(stderr, "projet illisible : %s\n", loaded.error().message.c_str());
            return 1;
        }
        project = std::move(*loaded);
        std::printf("projet %s : objets vectoriels %zu | objets brodés %zu\n", fromOsp.c_str(),
                    project.vector_objects.size(), project.embroidery_objects.size());
        // Réécrit le projet tel que chargé : comparer les octets valide un changement de lecture.
        if (!saveOsp.empty() && !project_io::save_project(saveOsp, project)) {
            std::fprintf(stderr, "écriture de %s impossible\n", saveOsp.c_str());
            return 1;
        }
    } else {
        image::Image img;
        measure("load_image", reps, [&] {
            auto r = image::load_image(imagePath);
            if (!r) {
                std::fprintf(stderr, "chargement impossible : %s\n", r.error().message.c_str());
                std::exit(1);
            }
            img = std::move(*r);
        });
        std::printf("  %d x %d px (%.2f Mpx)\n", img.width, img.height,
                    img.width * static_cast<double>(img.height) / 1e6);

        const std::vector<image::ImageOp> noOps;
        const std::vector<image::ImageOp> quantOps{image::QuantizeOp{8}};
        const std::vector<image::ImageOp> mixOps{image::MedianDenoiseOp{1},
                                                 image::BrightnessContrastOp{10.0, 10.0}};
        measure("apply_pipeline (0 op)", reps, [&] { (void)image::apply_pipeline(img, noOps); });
        measure("apply_pipeline (quantize 8)", reps,
                [&] { (void)image::apply_pipeline(img, quantOps); });
        measure("apply_pipeline (median+bright/contrast)", reps,
                [&] { (void)image::apply_pipeline(img, mixOps); });
        const std::vector<image::ImageOp> median3{image::MedianDenoiseOp{1}};
        const std::vector<image::ImageOp> median5{image::MedianDenoiseOp{2}};
        const std::vector<image::ImageOp> brightOps{image::BrightnessContrastOp{10.0, 10.0}};
        measure("apply_pipeline (median 3)", reps,
                [&] { (void)image::apply_pipeline(img, median3); });
        measure("apply_pipeline (median 5)", reps,
                [&] { (void)image::apply_pipeline(img, median5); });
        measure("apply_pipeline (bright/contrast)", reps,
                [&] { (void)image::apply_pipeline(img, brightOps); });
        std::printf("  empreinte median+bright/contrast : %016llx\n",
                    static_cast<unsigned long long>(
                        image_fingerprint(*image::apply_pipeline(img, mixOps))));
        std::printf("  empreinte median 5 : %016llx\n",
                    static_cast<unsigned long long>(
                        image_fingerprint(*image::apply_pipeline(img, median5))));
        std::printf("  empreinte quantize 8 : %016llx\n",
                    static_cast<unsigned long long>(
                        image_fingerprint(*image::apply_pipeline(img, quantOps))));
        const std::vector<image::ImageOp> darkOps{image::BrightnessContrastOp{-40.0, -30.0}};
        std::printf("  empreinte bright/contrast -40/-30 : %016llx\n",
                    static_cast<unsigned long long>(
                        image_fingerprint(*image::apply_pipeline(img, darkOps))));

        segmentation::Segmentation seg;
        measure("segment (8 coul, min 16, lissage 0)", reps, [&] {
            seg = *segmentation::segment(
                img, {.max_colors = 8, .min_region_px = 16, .smoothing_radius_px = 0});
        });
        std::printf("  régions : %zu\n", seg.region_count());
        measure("segment (8 coul, min 16, lissage 3)", reps, [&] {
            seg = *segmentation::segment(
                img, {.max_colors = 8, .min_region_px = 16, .smoothing_radius_px = 3});
        });
        std::printf("  régions : %zu (défauts desktop)\n", seg.region_count());
        measure("segment (16 coul, min 16, lissage 3)", reps, [&] {
            (void)segmentation::segment(
                img, {.max_colors = 16, .min_region_px = 16, .smoothing_radius_px = 3});
        });
        {
            segmentation::SegmentationOptions fineOptions{
                .max_colors = 8, .min_region_px = 16, .smoothing_radius_px = 3};
            fineOptions.fine_structures = segmentation::FineStructureOptions{};
            segmentation::Segmentation fineSeg;
            measure("segment (8 coul, lissage 3, traits fins)", reps,
                    [&] { fineSeg = *segmentation::segment(img, fineOptions); });
            std::printf("  régions : %zu | empreinte %016llx\n", fineSeg.region_count(),
                        static_cast<unsigned long long>(fnv(fineSeg.labels)));
        }
        {
            // Beaucoup de petites régions : photo, nettoyage faible.
            segmentation::Segmentation many;
            measure("segment (16 coul, min 4, lissage 0)", reps, [&] {
                many = *segmentation::segment(
                    img, {.max_colors = 16, .min_region_px = 4, .smoothing_radius_px = 0});
            });
            std::printf("  régions : %zu | empreinte %016llx\n", many.region_count(),
                        static_cast<unsigned long long>(fnv(many.labels)));
            bench_region_colors("16 coul, min 4", many, img, reps);
        }
        std::printf("  empreinte segmentation (défauts) %016llx\n",
                    static_cast<unsigned long long>(fnv(seg.labels)));
        bench_region_colors("défauts", seg, img, reps);
        measure("background_candidate", reps,
                [&] { (void)segmentation::background_candidate(seg); });
        measure("render_map", reps, [&] { (void)segmentation::render_map(seg); });
        if (segOnly) {
            return 0;
        }

        measure("region_adjacency", reps, [&] { (void)segmentation::region_adjacency(seg); });
        {
            const vectorization::VectorizeOptions vo{Millimeters{25.4 / dpi}, Micrometers{100}};
            std::size_t n = 0;
            measure("vectorize_region (toutes régions)", reps, [&] {
                n = 0;
                std::vector<RegionId> all;
                for (const auto& slot : seg.region_slots) {
                    if (slot) {
                        all.push_back(slot->id);
                    }
                }
                for (const auto& r : vectorization::vectorize_regions(seg, all, vo)) {
                    n += r ? r->size() : 0;
                }
            });
            std::printf("  morceaux vectorisés : %zu\n", n);
        }

        project.mm_per_px = Millimeters{25.4 / dpi};
        project.original = img;
        project.segmentation = seg;
        autodigitize::AutoOptions opts;
        opts.mm_per_px = project.mm_per_px;
        const auto cand = segmentation::background_candidate(seg);
        opts.skip_largest_region = cand && cand->recommended;
        opts.satin_bands = satinBands;
        opts.remove_overlaps = knockout;

        autodigitize::AutoResult auto_result;
        measure("auto_digitize", std::max(1, reps / 2), [&] {
            IdGenerator<ObjectId> ids;
            auto r = autodigitize::auto_digitize(seg, ids, opts);
            if (!r) {
                std::fprintf(stderr, "auto_digitize : %s\n", r.error().message.c_str());
                std::exit(1);
            }
            auto_result = std::move(*r);
            project.object_ids = ids;
        });
        project.vector_objects = auto_result.vectors;
        project.embroidery_objects = auto_result.embroideries;
        std::printf("  objets vectoriels %zu | objets brodés %zu\n", project.vector_objects.size(),
                    project.embroidery_objects.size());
        std::printf("  empreinte segmentation %016llx\n",
                    static_cast<unsigned long long>(fnv(seg.labels)));
        if (!saveOsp.empty() && !project_io::save_project(saveOsp, project)) {
            std::fprintf(stderr, "écriture de %s impossible\n", saveOsp.c_str());
            return 1;
        }
    } // fin du pipeline image -> projet

    // Cache de régénération par objet (HP-PERF-002) désactivé pour ces deux étapes : elles
    // mesurent le coût complet, comparable aux relevés antérieurs de docs/performance-audit.md.
    stitch_generation::set_chunk_cache_enabled(false);
    stitch::StitchSequence raw;
    measure("generate_sequence (brut)", reps,
            [&] { raw = *stitch_generation::generate_sequence(project); });
    stitch::StitchSequence eff;
    measure("effective_sequence", reps,
            [&] { eff = *stitch_generation::effective_sequence(project); });
    stitch_generation::set_chunk_cache_enabled(true);
    const auto st = stitch::compute_stats(eff);
    std::printf("  commandes %zu | points %zu | sauts %zu | coupes %zu\n", eff.commands.size(),
                st.stitches, st.jumps, st.trims);
    report_travel(project, eff);
    std::printf("  empreinte séquence effective %016llx\n",
                static_cast<unsigned long long>(stitch_generation::fingerprint(eff.commands)));

    // HP-PERF-002 : ce que l'utilisateur vit après une modification d'un seul objet. Le cache
    // chaud sert tous les objets inchangés ; seul l'objet touché est régénéré (le paramètre
    // alterne entre deux valeurs pour que chaque répétition soit un vrai changement).
    {
        stitch_generation::clear_chunk_cache();
        measure("effective_sequence (cache chaud)", reps,
                [&] { (void)stitch_generation::effective_sequence(project); });
        // Objets tatami triés par nombre de commandes : on touche le médian (cas courant) puis
        // le plus gros (pire cas : un fond).
        std::vector<std::pair<std::size_t, std::size_t>> bySize; // (commandes, index objet)
        for (std::size_t i = 0; i < project.embroidery_objects.size(); ++i) {
            const auto& obj = project.embroidery_objects[i];
            if (std::holds_alternative<document::TatamiParams>(obj.params)) {
                bySize.emplace_back(stitch_generation::raw_slice(raw, obj.id).size(), i);
            }
        }
        std::sort(bySize.begin(), bySize.end());
        const auto touchOne = [&](const char* label, std::size_t objectIndex) {
            document::Project one = project;
            auto& tatami =
                std::get<document::TatamiParams>(one.embroidery_objects[objectIndex].params);
            const Micrometers base = tatami.row_spacing;
            bool flip = false;
            measure(label, reps, [&] {
                flip = !flip;
                tatami.row_spacing = Micrometers{base.value + (flip ? 50 : 0)};
                (void)stitch_generation::effective_sequence(one);
            });
        };
        if (!bySize.empty()) {
            touchOne("effective_sequence (1 objet médian modifié)",
                     bySize[bySize.size() / 2].second);
            touchOne("effective_sequence (le plus gros objet modifié)", bySize.back().second);
        }
        // Satins et auto-satin : cache à clé (paramètres effectifs, dernière commande). On touche
        // l'objet médian de chaque famille présente.
        const auto touchFamily = [&](const char* label, auto isFamily, auto edit) {
            std::vector<std::size_t> idx;
            for (std::size_t i = 0; i < project.embroidery_objects.size(); ++i) {
                if (isFamily(project.embroidery_objects[i])) {
                    idx.push_back(i);
                }
            }
            if (idx.empty()) {
                return;
            }
            document::Project one = project;
            auto& obj = one.embroidery_objects[idx[idx.size() / 2]];
            bool flip = false;
            measure(label, reps, [&] {
                flip = !flip;
                edit(obj, flip);
                (void)stitch_generation::effective_sequence(one);
            });
        };
        touchFamily(
            "effective_sequence (1 satin médian modifié)",
            [](const document::EmbroideryObject& o) { return o.is_satin(); },
            [](document::EmbroideryObject& o, bool flip) {
                std::get<document::SatinParams>(o.params).density =
                    Micrometers{400 + (flip ? 20 : 0)};
            });
        touchFamily(
            "effective_sequence (1 auto-satin médian modifié)",
            [](const document::EmbroideryObject& o) { return o.is_auto_satin(); },
            [](document::EmbroideryObject& o, bool flip) {
                std::get<document::AutoSatinParams>(o.params).spacing =
                    Micrometers{400 + (flip ? 20 : 0)};
            });
        const auto cs = stitch_generation::chunk_cache_stats();
        std::printf("  cache : %zu objets, %.1f Mo | %zu succès, %zu échecs\n", cs.entries,
                    static_cast<double>(cs.bytes) / (1024.0 * 1024.0), cs.hits, cs.misses);
    }
    // Les étapes suivantes restent sans cache : elles se comparent aux relevés antérieurs.
    stitch_generation::set_chunk_cache_enabled(false);

    // Projet avec retouches manuelles : un point déplacé dans les trois
    // premiers objets qui ont des points TopStitch.
    document::Project edited = project;
    int editedCount = 0;
    std::optional<ObjectId> target;
    for (auto& obj : edited.embroidery_objects) {
        if (editedCount >= 3) {
            break;
        }
        const auto slice = stitch_generation::raw_slice(raw, obj.id);
        for (std::size_t i = 0; i < slice.size(); ++i) {
            if (slice[i].pass == stitch::StitchPass::TopStitch &&
                stitch_generation::is_movable_point(slice[i])) {
                document::StitchOverride o;
                o.base_index = i;
                o.moved_to = slice[i].pos + Vec2um{Micrometers{150}, Micrometers{0}};
                obj.overrides.push_back(o);
                obj.edited_fingerprint = stitch_generation::fingerprint(slice);
                obj.edited_point_count = static_cast<std::uint32_t>(slice.size());
                ++editedCount;
                target = obj.id;
                break;
            }
        }
    }
    std::printf("  objets retouchés : %d\n", editedCount);
    measure("effective_sequence (avec retouches)", reps,
            [&] { (void)stitch_generation::effective_sequence(edited); });
    measure("refresh_context (cible retouchée)", reps,
            [&] { (void)stitch_generation::refresh_context(edited, target); });
    // Ce que MainWindow::refreshImage recalcule après CHAQUE mutation (glisser
    // de nœud, bascule de visibilité, paramètre…), hors rendu Qt.
    edited.ops = {image::QuantizeOp{8}};
    measure("refreshImage-equivalent (quantize + ctx)", reps, [&] {
        (void)image::apply_pipeline(edited.original, edited.ops);
        (void)stitch_generation::refresh_context(edited, target);
    });

    std::vector<std::uint8_t> dst;
    measure("encode_dst", reps, [&] { dst = *formats::encode_dst(eff); });
    measure("decode_dst", reps, [&] { (void)formats::decode_dst(dst); });

    const auto osp = std::filesystem::temp_directory_path() / "openstitch-bench.osp";
    measure("save_project (.osp)", reps, [&] {
        if (!project_io::save_project(osp, edited)) {
            std::abort();
        }
    });
    std::printf("  taille .osp : %.1f Ko\n",
                static_cast<double>(std::filesystem::file_size(osp)) / 1024.0);
    measure("load_project (.osp)", reps, [&] {
        if (!project_io::load_project(osp)) {
            std::abort();
        }
    });
    std::filesystem::remove(osp);
    measure("copie de Project (deep copy)", reps, [&] {
        const document::Project copy = edited;
        (void)copy;
    });
    std::printf("mémoire finale %.1f Mo | pic %.1f Mo\n", current_mb(), peak_mb());
    return 0;
}
