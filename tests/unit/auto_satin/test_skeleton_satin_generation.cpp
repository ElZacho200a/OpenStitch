// SPDX-License-Identifier: Apache-2.0
// Intégration de l'auto-satin par squelette dans la génération de points :
// document::AutoSatinParams -> stitch_generation::generate_sequence.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

#include "openstitch/auto_satin/shapes.hpp"
#include "openstitch/auto_satin/skeleton_satin.hpp"
#include "openstitch/geometry/polyline.hpp"
#include "openstitch/stitch_generation/generate.hpp"

using namespace openstitch;
namespace as = openstitch::auto_satin;
namespace sg = openstitch::stitch_generation;

namespace {

document::Project project_with(const std::string& shape, const document::AutoSatinParams& params) {
    document::Project project;
    const auto region = as::make_shape(shape);
    REQUIRE(region.has_value());
    document::VectorObject vec;
    vec.id = project.object_ids.next();
    vec.paths.push_back(*region);
    project.vector_objects.push_back(vec);

    document::EmbroideryObject emb;
    emb.id = project.object_ids.next();
    emb.name = "auto-satin " + shape;
    emb.source_vector = vec.id;
    emb.rgb = {20, 40, 200};
    emb.params = params;
    project.embroidery_objects.push_back(emb);
    return project;
}

std::vector<Vec2um> top_stitches(const stitch::StitchSequence& seq) {
    std::vector<Vec2um> out;
    for (const auto& c : seq.commands) {
        if (c.type == stitch::CommandType::Stitch && c.pass == stitch::StitchPass::TopStitch) {
            out.push_back(c.pos);
        }
    }
    return out;
}

double len(Vec2um a, Vec2um b) {
    return std::hypot(static_cast<double>(a.x.value - b.x.value),
                      static_cast<double>(a.y.value - b.y.value));
}

// Distance (µm) dont un point sort de la région (0 s'il est dedans) : pair-impair sur tous les
// anneaux aplatis, distance au bord la plus courte sinon.
double outside_distance(const geometry::PathSet& flat, double px, double py) {
    bool inside = false;
    double best = 1e300;
    const auto ring = [&](const geometry::Path& path) {
        const auto& n = path.nodes;
        for (std::size_t i = 0, j = n.size() - 1; i < n.size(); j = i++) {
            const double xi = n[i].pos.x.value, yi = n[i].pos.y.value;
            const double xj = n[j].pos.x.value, yj = n[j].pos.y.value;
            if ((yi > py) != (yj > py) && px < (xj - xi) * (py - yi) / (yj - yi) + xi) {
                inside = !inside;
            }
            const double dx = xj - xi, dy = yj - yi;
            const double l2 = dx * dx + dy * dy;
            const double t =
                l2 > 0.0 ? std::clamp(((px - xi) * dx + (py - yi) * dy) / l2, 0.0, 1.0) : 0.0;
            best = std::min(best, std::hypot(px - (xi + t * dx), py - (yi + t * dy)));
        }
    };
    ring(flat.outer);
    for (const auto& h : flat.holes) {
        ring(h);
    }
    return inside ? 0.0 : best;
}

// Plus grande sortie de la région le long des segments cousus du dessus (points continus, les
// sauts exclus), échantillonnés tous les 50 µm.
double max_top_excursion(const stitch::StitchSequence& seq, const geometry::PathSet& region) {
    const auto flat = geometry::flatten_to_polygon(region, Micrometers{20});
    double worst = 0.0;
    for (std::size_t i = 1; i < seq.commands.size(); ++i) {
        const auto& p = seq.commands[i - 1];
        const auto& c = seq.commands[i];
        if (p.type != stitch::CommandType::Stitch || c.type != stitch::CommandType::Stitch ||
            c.pass != stitch::StitchPass::TopStitch) {
            continue;
        }
        const double l = len(p.pos, c.pos);
        const int steps = std::max(1, static_cast<int>(l / 50.0));
        for (int s = 0; s <= steps; ++s) {
            const double t = static_cast<double>(s) / steps;
            worst = std::max(
                worst, outside_distance(flat, p.pos.x.value + t * (c.pos.x.value - p.pos.x.value),
                                        p.pos.y.value + t * (c.pos.y.value - p.pos.y.value)));
        }
    }
    return worst;
}

} // namespace

TEST_CASE("generation: un auto-satin produit sous-couche et points de dessus", "[skeleton_satin]") {
    const auto project = project_with("capsule", {});
    const auto seq = sg::generate_sequence(project);
    REQUIRE(seq.has_value());
    int underlay = 0;
    int top = 0;
    for (const auto& c : seq->commands) {
        if (c.type != stitch::CommandType::Stitch) {
            continue;
        }
        underlay += c.pass == stitch::StitchPass::Underlay ? 1 : 0;
        top += c.pass == stitch::StitchPass::TopStitch ? 1 : 0;
    }
    CHECK(underlay > 5); // sous-couche centrale activée par défaut
    CHECK(top > 100);
    CHECK(seq->commands.back().type == stitch::CommandType::End);
}

TEST_CASE("generation: deterministe, deux executions identiques", "[skeleton_satin]") {
    for (const char* shape : {"capsule", "t", "ring", "s"}) {
        INFO(shape);
        const auto project = project_with(shape, {});
        const auto a = sg::generate_sequence(project);
        const auto b = sg::generate_sequence(project);
        REQUIRE(a.has_value());
        REQUIRE(b.has_value());
        REQUIRE(a->commands.size() == b->commands.size());
        for (std::size_t i = 0; i < a->commands.size(); ++i) {
            CHECK(a->commands[i].pos == b->commands[i].pos);
            CHECK(a->commands[i].type == b->commands[i].type);
        }
    }
}

TEST_CASE("generation: Lmax et y sont distincts et bornent la longueur des points",
          "[skeleton_satin]") {
    // 'wide' : ruban de 100 x 20 mm, donc des traversées de 20 mm.
    document::AutoSatinParams params;
    params.split_stitch = document::SatinSplit::Simple;
    params.split_threshold = Micrometers{7'000};
    params.split_length = Micrometers{4'000};
    params.center_underlay = false;
    const auto seq = sg::generate_sequence(project_with("wide", params));
    REQUIRE(seq.has_value());
    const auto pts = top_stitches(*seq);
    REQUIRE(pts.size() > 100);
    double longest = 0.0;
    for (std::size_t i = 1; i < pts.size(); ++i) {
        longest = std::max(longest, len(pts[i - 1], pts[i]));
    }
    // 20 mm / y = 4 mm -> 5 segments de ~4 mm, sur les traversées ET les retours.
    CHECK(longest <= 4'000.0 * 1.05);

    // Sans fractionnement : des points de pleine largeur (20 mm).
    params.split_stitch = document::SatinSplit::Disabled;
    const auto raw = sg::generate_sequence(project_with("wide", params));
    REQUIRE(raw.has_value());
    const auto rawPts = top_stitches(*raw);
    double rawLongest = 0.0;
    for (std::size_t i = 1; i < rawPts.size(); ++i) {
        rawLongest = std::max(rawLongest, len(rawPts[i - 1], rawPts[i]));
    }
    CHECK(rawLongest > 15'000.0);
}

TEST_CASE("generation: le seuil Lmax ne fractionne pas les traversees plus courtes",
          "[skeleton_satin]") {
    // 'capsule' : traversées de moins de 7 mm -> aucune subdivision, même avec y petit.
    document::AutoSatinParams a;
    a.split_stitch = document::SatinSplit::Simple;
    a.split_threshold = Micrometers{20'000};
    a.split_length = Micrometers{1'000};
    a.center_underlay = false;
    document::AutoSatinParams b = a;
    b.split_stitch = document::SatinSplit::Disabled;
    const auto withSplit = sg::generate_sequence(project_with("capsule", a));
    const auto without = sg::generate_sequence(project_with("capsule", b));
    REQUIRE(withSplit.has_value());
    REQUIRE(without.has_value());
    CHECK(withSplit->commands.size() == without->commands.size());
}

TEST_CASE("generation: un reseau en T couvre ses trois branches avec des sauts entre colonnes",
          "[skeleton_satin]") {
    document::AutoSatinParams params;
    params.center_underlay = false;
    const auto seq = sg::generate_sequence(project_with("t", params));
    REQUIRE(seq.has_value());
    int jumps = 0;
    for (const auto& c : seq->commands) {
        jumps += c.type == stitch::CommandType::Jump ? 1 : 0;
    }
    CHECK(jumps >= 3); // une entrée par colonne (3 branches), au moins
    // Tous les points restent dans la boîte englobante de la forme (à la tolérance près).
    const auto region = as::make_shape("t");
    std::int32_t minx = INT32_MAX, miny = INT32_MAX, maxx = INT32_MIN, maxy = INT32_MIN;
    for (const auto& n : region->outer.nodes) {
        minx = std::min(minx, n.pos.x.value);
        maxx = std::max(maxx, n.pos.x.value);
        miny = std::min(miny, n.pos.y.value);
        maxy = std::max(maxy, n.pos.y.value);
    }
    for (const auto& c : seq->commands) {
        if (c.type != stitch::CommandType::Stitch) {
            continue;
        }
        CHECK(c.pos.x.value >= minx - 10);
        CHECK(c.pos.x.value <= maxx + 10);
        CHECK(c.pos.y.value >= miny - 10);
        CHECK(c.pos.y.value <= maxy + 10);
    }
}

TEST_CASE("generation: le point d'entree choisit le sens de couture", "[skeleton_satin]") {
    const auto region = as::make_shape("rectangle");
    REQUIRE(region.has_value());
    std::int32_t minx = INT32_MAX, maxx = INT32_MIN;
    for (const auto& n : region->outer.nodes) {
        minx = std::min(minx, n.pos.x.value);
        maxx = std::max(maxx, n.pos.x.value);
    }
    document::AutoSatinParams params;
    params.center_underlay = false;

    params.entry_point = Vec2um{Micrometers{minx}, Micrometers{0}};
    const auto leftStart = top_stitches(*sg::generate_sequence(project_with("rectangle", params)));
    params.entry_point = Vec2um{Micrometers{maxx}, Micrometers{0}};
    const auto rightStart = top_stitches(*sg::generate_sequence(project_with("rectangle", params)));
    REQUIRE_FALSE(leftStart.empty());
    REQUIRE_FALSE(rightStart.empty());
    CHECK(leftStart.front().x.value < rightStart.front().x.value);
}

TEST_CASE("generation: un guide absolu incline les traversees", "[skeleton_satin]") {
    const auto region = as::make_shape("rectangle");
    std::int64_t sx = 0, sy = 0;
    for (const auto& n : region->outer.nodes) {
        sx += n.pos.x.value;
        sy += n.pos.y.value;
    }
    const auto count = static_cast<std::int64_t>(region->outer.nodes.size());
    document::AutoSatinParams params;
    params.center_underlay = false;
    params.split_stitch = document::SatinSplit::Disabled;
    params.guides.push_back({Vec2um{Micrometers{static_cast<std::int32_t>(sx / count)},
                                    Micrometers{static_cast<std::int32_t>(sy / count)}},
                             Angle{0.5}, false});
    const auto guided = top_stitches(*sg::generate_sequence(project_with("rectangle", params)));
    params.guides.clear();
    const auto plain = top_stitches(*sg::generate_sequence(project_with("rectangle", params)));
    REQUIRE(guided.size() > 10);
    REQUIRE(plain.size() > 10);
    // Sans guide : traversées verticales (même x aux deux extrémités). Avec guide : non.
    // Au milieu de la colonne : les fils des coins, plus courts, sont moins décalés.
    const auto slant = [](const std::vector<Vec2um>& pts) {
        const std::size_t i = pts.size() / 4 * 2;
        return std::abs(pts[i + 1].x.value - pts[i].x.value);
    };
    CHECK(slant(plain) < 5);
    CHECK(slant(guided) > 500);
}

TEST_CASE("generation: la methode choisie sur l'objet pilote les points", "[satin_strategy]") {
    // Un disque : le squelette le refuse (aucun point), le balayage et l'axe median le couvrent.
    document::AutoSatinParams skeleton;
    const auto none = sg::generate_sequence(project_with("circle", skeleton));
    CHECK((!none.has_value() || top_stitches(*none).empty()));

    for (const auto strategy :
         {document::AutoSatinStrategy::ParallelSweep, document::AutoSatinStrategy::MedialAxis}) {
        INFO(static_cast<int>(strategy));
        document::AutoSatinParams p;
        p.strategy = strategy;
        const auto a = sg::generate_sequence(project_with("circle", p));
        const auto b = sg::generate_sequence(project_with("circle", p));
        REQUIRE(a.has_value());
        REQUIRE(b.has_value());
        CHECK(top_stitches(*a).size() > 50);
        const auto sa = top_stitches(*a);
        const auto sb = top_stitches(*b);
        REQUIRE(sa.size() == sb.size());
        for (std::size_t i = 0; i < sa.size(); ++i) {
            CHECK(sa[i] == sb[i]); // deterministe
        }
    }
}

TEST_CASE("generation: l'angle de balayage explicite oriente les fils", "[satin_strategy]") {
    document::AutoSatinParams p;
    p.strategy = document::AutoSatinStrategy::ParallelSweep;
    p.sweep_angle = Angle{std::numbers::pi / 2.0}; // traversees verticales
    const auto seq = sg::generate_sequence(project_with("rectangle", p));
    REQUIRE(seq.has_value());
    const auto top = top_stitches(*seq);
    REQUIRE(top.size() > 20);
    int vertical = 0;
    for (std::size_t i = 1; i < top.size(); ++i) {
        vertical += top[i].x == top[i - 1].x ? 1 : 0;
    }
    CHECK(vertical > static_cast<int>(top.size()) / 4);
}

TEST_CASE("generation: coins onglet et chevauchement restent dans la forme",
          "[skeleton_satin][corners]") {
    for (const char* shape : {"s", "t", "h", "y", "ring", "E", "trident"}) {
        const auto region = as::make_shape(shape);
        REQUIRE(region.has_value());
        document::AutoSatinParams none;
        const auto base = sg::generate_sequence(project_with(shape, none));
        REQUIRE(base.has_value());
        const double baseOut = max_top_excursion(*base, *region);
        for (const auto mode : {document::SatinCorner::Miter, document::SatinCorner::Overlap}) {
            document::AutoSatinParams params;
            params.corner_mode = mode;
            const auto seq = sg::generate_sequence(project_with(shape, params));
            REQUIRE(seq.has_value());
            const double out = max_top_excursion(*seq, *region);
            const auto before = top_stitches(*base).size();
            const auto after = top_stitches(*seq).size();
            INFO(shape << " mode " << static_cast<int>(mode) << " excursion " << baseOut << " -> "
                       << out << " top " << before << " -> " << after);
            CHECK(out <= baseOut + 100.0);
            // Quelques fils d'éventail en moins, jamais un pan de colonne (avant le correctif du
            // 2026-12-01 : « s » 350 -> 286, « y » 320 -> 252 en onglet).
            CHECK(after * 5 >= before * 4);
        }
    }
}

TEST_CASE("generation: rerouting satin reuses preparation and matches a cold result",
          "[skeleton_satin]") {
    document::AutoSatinParams params;
    params.strategy = document::AutoSatinStrategy::ParallelSweep;
    auto project = project_with("rectangle", params);
    sg::clear_chunk_cache();
    const auto first = sg::generate_sequence(project);
    REQUIRE(first.has_value());
    auto& changed = std::get<document::AutoSatinParams>(project.embroidery_objects.front().params);
    changed.entry_point = Vec2um{{40000}, {0}};
    const auto before = as::skeleton_result_cache_stats();
    const auto rerouted = sg::generate_sequence(project);
    REQUIRE(rerouted.has_value());
    const auto after = as::skeleton_result_cache_stats();
    CHECK(after.hits == before.hits);
    CHECK(after.misses == before.misses);
    sg::clear_chunk_cache();
    const auto cold = sg::generate_sequence(project);
    REQUIRE(cold.has_value());
    REQUIRE(cold->commands.size() == rerouted->commands.size());
    for (std::size_t i = 0; i < cold->commands.size(); ++i) {
        CHECK(cold->commands[i].pos == rerouted->commands[i].pos);
        CHECK(cold->commands[i].type == rerouted->commands[i].type);
        CHECK(cold->commands[i].pass == rerouted->commands[i].pass);
    }
}

// Bande courbe large (5 mm, rayon 10 mm) au contour ondulé de ±0,25 mm, comme un bord issu
// d'une image : la direction des fils suivait chaque ondulation et partait en éventails.
TEST_CASE("generation: bord ondule d'une bande large, fils sans eventail", "[skeleton_satin]") {
    geometry::PathSet region;
    std::vector<Vec2um> inner;
    for (int i = 0; i <= 60; ++i) {
        const double a = std::numbers::pi * (1.0 - i / 60.0);
        const double half = (i % 6 < 3 ? 2625.0 : 2375.0);
        const auto at = [a](double r) {
            return Vec2um{{static_cast<std::int32_t>(r * std::cos(a))},
                          {static_cast<std::int32_t>(r * std::sin(a))}};
        };
        region.outer.nodes.push_back({at(10000.0 + half)});
        inner.push_back(at(10000.0 - half));
    }
    for (auto it = inner.rbegin(); it != inner.rend(); ++it) {
        region.outer.nodes.push_back({*it});
    }

    as::SkeletonSatinParameters params;
    params.measure_coverage = true;
    const auto result = as::generate_skeleton_satin(region, params);
    REQUIRE(result.has_value());
    REQUIRE(result->columns.size() == 1);
    CHECK(result->diagnostics.pieces == 1);
    CHECK(result->diagnostics.fan_chords == 0);
    CHECK(result->diagnostics.coverage_ratio > 0.99);

    const auto& chords = result->columns.front().crossings;
    double worst = 0.0;
    for (std::size_t i = 1; i < chords.size(); ++i) {
        const auto angle = [&](std::size_t k) {
            return std::atan2(static_cast<double>(chords[k].b.y.value - chords[k].a.y.value),
                              static_cast<double>(chords[k].b.x.value - chords[k].a.x.value));
        };
        worst =
            std::max(worst, std::abs(std::remainder(angle(i) - angle(i - 1), std::numbers::pi)));
    }
    // Avant correctif : 14 degrés entre deux fils voisins ; un arc régulier en demande 2.
    CHECK(worst * 180.0 / std::numbers::pi < 8.0);
}
