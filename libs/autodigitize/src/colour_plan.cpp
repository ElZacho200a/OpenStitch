// SPDX-License-Identifier: Apache-2.0
#include "openstitch/autodigitize/colour_plan.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <set>
#include <string>
#include <utility>

#include "contour_chains.hpp"
#include "openstitch/autodigitize/contour_network.hpp"
#include "openstitch/autodigitize/contour_objects.hpp"
#include "openstitch/autodigitize/contour_route.hpp"
#include "openstitch/segmentation/stroke_split.hpp"
#include "openstitch/stitch_generation/border_satin.hpp"

namespace openstitch::autodigitize {

namespace {

using Rgb = std::array<std::uint8_t, 3>;

// Sous cette largeur, un satin perce le tissu au lieu de le couvrir : point droit.
constexpr double kMinSatinStrokeUm = 950.0;
// Sous cette largeur, un seul passage de fil (0,4 mm) suffit ; au-dessus, point triple.
constexpr double kTripleRunUm = 350.0;
// Un trou plus fin qu'un fil disparaît sous la couture.
constexpr double kThreadMm = 0.4;
// Niveau de détail des lignes centrales : lettres et petites boucles de 1 à 2 mm gardées.
constexpr double kStrokeDetail = 0.85;
// Une couleur dont au moins la moitié est dessinée au trait est proposée en « trait ». Une couleur
// sombre suffit à moins : le noir d'un dessin sert à la fois aux contours et aux aplats.
constexpr double kDetailShare = 0.5;
constexpr double kDarkDetailShare = 0.12;
constexpr double kDarkLightness = 35.0;
// Écart au fond (ΔE76) sous lequel une couleur se confond avec lui.
constexpr double kNearBackground = 7.0;
// Écart (ΔE76) sous lequel deux teintes se cousent avec le même fil.
constexpr double kSameThread = 8.0;
// Largeur maximale d'un liseré d'adoucissement, et aire sous laquelle une couleur ne se coud pas.
constexpr double kBlendWidthMm = 0.25;
constexpr double kMinColourMm2 = 1.0;

segmentation::StrokeSplitOptions split_options(double mm_per_px) {
    const double px = 1.0 / std::max(1e-6, mm_per_px);
    segmentation::StrokeSplitOptions o;
    o.max_width_px = std::max(2.0, kStrokeMaxWidthMm * px);
    o.wide_width_px = std::max(2.0, kStrokeWideMm * px);
    o.min_length_px = std::max(2.0, kStrokeMinLengthMm * px);
    o.min_hole_width_px = kThreadMm * px;
    return o;
}

std::set<std::uint32_t> outer_labels(const segmentation::Segmentation& seg) {
    std::set<std::uint32_t> out;
    for (const RegionId id : segmentation::border_touching_regions(seg)) {
        out.insert(static_cast<std::uint32_t>(id.value));
    }
    return out;
}

double local_scale(const detail::ContourChain& chain, double mean_half, Vec2um at) {
    double best = 1e30;
    double half = mean_half;
    for (std::size_t i = 0; i < chain.pts.size() && i < chain.half_width_um.size(); ++i) {
        const double dx = chain.pts[i].x.value - at.x.value;
        const double dy = chain.pts[i].y.value - at.y.value;
        if (const double d = dx * dx + dy * dy; d < best) {
            best = d;
            half = chain.half_width_um[i];
        }
    }
    // Une jonction élargit artificiellement le trait : jamais plus de 1,3 fois la moyenne.
    return std::clamp(half / std::max(1.0, mean_half), 0.45, 1.3);
}

double chain_length(const detail::ContourChain& chain) {
    double sum = 0.0;
    for (std::size_t i = 1; i < chain.pts.size(); ++i) {
        sum += std::hypot(chain.pts[i].x.value - chain.pts[i - 1].x.value,
                          chain.pts[i].y.value - chain.pts[i - 1].y.value);
    }
    return sum;
}

// Demi-largeur moyenne pondérée par la longueur : les sommets serrés d'une jonction ne la gonflent
// pas.
double mean_half_width(const detail::ContourChain& chain) {
    double sum = 0.0;
    double length = 0.0;
    for (std::size_t i = 1; i < chain.pts.size() && i < chain.half_width_um.size(); ++i) {
        const double l = std::hypot(chain.pts[i].x.value - chain.pts[i - 1].x.value,
                                    chain.pts[i].y.value - chain.pts[i - 1].y.value);
        sum += l * (chain.half_width_um[i] + chain.half_width_um[i - 1]) / 2.0;
        length += l;
    }
    return length > 0.0 ? sum / length : 0.0;
}

// Points intermédiaires tous les `step` : la largeur du satin suit celle du trait entre deux
// sommets de la ligne simplifiée, et les bouts effilés le restent.
detail::ContourChain resampled(const detail::ContourChain& in, double step) {
    detail::ContourChain out;
    out.closed = in.closed;
    const std::size_t n = in.pts.size();
    for (std::size_t i = 0; i < n; ++i) {
        out.pts.push_back(in.pts[i]);
        out.half_width_um.push_back(in.half_width_um[i]);
        if (i + 1 == n && !in.closed) {
            break;
        }
        const std::size_t j = (i + 1) % n;
        const double dx = in.pts[j].x.value - in.pts[i].x.value;
        const double dy = in.pts[j].y.value - in.pts[i].y.value;
        const int parts = static_cast<int>(std::hypot(dx, dy) / step);
        for (int k = 1; k < parts; ++k) {
            const double t = static_cast<double>(k) / parts;
            out.pts.push_back(
                {Micrometers{static_cast<std::int32_t>(std::lround(in.pts[i].x.value + t * dx))},
                 Micrometers{static_cast<std::int32_t>(std::lround(in.pts[i].y.value + t * dy))}});
            out.half_width_um.push_back(in.half_width_um[i] +
                                        t * (in.half_width_um[j] - in.half_width_um[i]));
        }
    }
    return out;
}

// La ligne centrale s'arrête à une demi-largeur du bout du trait, et au milieu du trait qu'elle
// rejoint : prolongée d'autant, la colonne atteint le bout et recouvre la jonction.
void extend_ends(detail::ContourChain& chain, double mean_half) {
    if (chain.closed || chain.pts.size() < 2) {
        return;
    }
    const auto extend = [&](std::size_t end, std::size_t before) {
        const double dx = chain.pts[end].x.value - chain.pts[before].x.value;
        const double dy = chain.pts[end].y.value - chain.pts[before].y.value;
        const double d = std::hypot(dx, dy);
        if (d < 1.0) {
            return;
        }
        const double by = std::min(chain.half_width_um[end], mean_half);
        chain.pts[end] = {Micrometers{static_cast<std::int32_t>(
                              std::lround(chain.pts[end].x.value + dx / d * by))},
                          Micrometers{static_cast<std::int32_t>(
                              std::lround(chain.pts[end].y.value + dy / d * by))}};
    };
    extend(0, 1);
    extend(chain.pts.size() - 1, chain.pts.size() - 2);
}

geometry::PathSet line_path(const std::vector<Vec2um>& pts, bool closed) {
    geometry::PathSet set;
    set.outer.closed = closed;
    for (const Vec2um p : pts) {
        set.outer.nodes.push_back({p, geometry::NodeType::Corner, std::nullopt, std::nullopt});
    }
    return set;
}

// Satin le long du trait, à sa largeur. Largeur régulière : satin de bordure réglable dans
// l'inspecteur. Largeur variable : barreaux ajustés un à un à la largeur locale.
std::optional<document::SatinParams> stroke_satin(const detail::ContourChain& chain,
                                                  double mean_half) {
    document::BorderSatinSpec spec;
    spec.width = Micrometers{static_cast<std::int32_t>(std::lround(2.0 * mean_half))};
    spec.corner = document::BorderCorner::Round;
    const auto fine = resampled(chain, 1000.0);
    const auto uniform = [&] {
        for (const double h : chain.half_width_um) {
            if (std::abs(h - mean_half) > 0.2 * mean_half) {
                return false;
            }
        }
        return true;
    }();
    const auto path = line_path(uniform ? chain.pts : fine.pts, chain.closed).outer;
    auto satin = stitch_generation::border_satin_from_path(path, spec);
    if (!satin) {
        return satin;
    }
    satin->pull_mode = document::PullMode::Auto;
    satin->short_stitch = document::SatinShortStitch::SingleInset;
    if (uniform) {
        return satin;
    }
    satin->border.reset();
    satin->continuous = true; // rails qui convergent : un trait effilé n'est pas une rupture
    satin->rail_a.nodes.clear();
    satin->rail_b.nodes.clear();
    const auto add = [](geometry::Path& rail, Vec2um p) {
        if (rail.nodes.empty() || rail.nodes.back().pos != p) {
            rail.nodes.push_back({p, geometry::NodeType::Corner, std::nullopt, std::nullopt});
        }
    };
    for (auto& rung : satin->rungs) {
        const double mx = (static_cast<double>(rung.a.x.value) + rung.b.x.value) / 2.0;
        const double my = (static_cast<double>(rung.a.y.value) + rung.b.y.value) / 2.0;
        const auto um = [](double v) {
            return Micrometers{static_cast<std::int32_t>(std::lround(v))};
        };
        const double s = local_scale(fine, mean_half, {um(mx), um(my)});
        rung.a = {um(mx + (rung.a.x.value - mx) * s), um(my + (rung.a.y.value - my) * s)};
        rung.b = {um(mx + (rung.b.x.value - mx) * s), um(my + (rung.b.y.value - my) * s)};
        add(satin->rail_a, rung.a);
        add(satin->rail_b, rung.b);
    }
    if (chain.closed) {
        satin->rail_a.nodes.push_back(satin->rail_a.nodes.front());
        satin->rail_b.nodes.push_back(satin->rail_b.nodes.front());
    }
    if (satin->rail_a.nodes.size() < 2 || satin->rail_b.nodes.size() < 2) {
        return std::nullopt;
    }
    return satin;
}

struct StrokeLayer {
    Rgb rgb{};
    segmentation::Segmentation seg; // une région : les pixels de trait de cette couleur
    std::optional<RegionId> source; // région d'origine, pour rattacher les objets à l'image
};

// Objets d'une couleur de traits, ajoutés à la suite de `out`.
void append_strokes(const StrokeLayer& layer, IdGenerator<ObjectId>& ids,
                    const AutoOptions& options, AutoResult& out, ColourPlanMetrics& metrics) {
    ContourOptions co;
    co.mm_per_px = options.mm_per_px;
    co.detail = kStrokeDetail;
    const auto network = analyze_contours(layer.seg, co);
    if (!network) {
        out.warnings.push_back("Traits non analysables : " + network.error().message);
        return;
    }
    std::size_t counter = 0;
    const auto emit = [&](std::vector<geometry::PathSet> paths, document::StitchParams params,
                          const std::string& kind) {
        document::VectorObject vec;
        vec.id = ids.next();
        vec.name = "Trait " + std::to_string(++counter);
        vec.rgb = layer.rgb;
        vec.source_region = layer.source;
        vec.paths = std::move(paths);
        document::EmbroideryObject emb;
        emb.id = ids.next();
        emb.name = kind + " " + vec.name;
        emb.source_vector = vec.id;
        emb.rgb = layer.rgb;
        emb.intent = document::EmbroideryIntent::AutoChoice;
        emb.params = std::move(params);
        out.vectors.push_back(std::move(vec));
        out.embroideries.push_back(std::move(emb));
        ++metrics.stroke_objects;
    };
    for (const ContourComponent& comp : network->components) {
        // Un trait entier est satin ou ligne, selon sa largeur moyenne : décider tronçon par
        // tronçon hacherait un trait dont la largeur hésite autour du seuil. Satin d'abord, puis
        // les lignes fines du même réseau : elles partent des traits épais.
        std::vector<std::size_t> every(comp.segments.size());
        std::iota(every.begin(), every.end(), std::size_t{0});
        std::vector<std::size_t> triple;
        std::vector<std::size_t> single;
        for (auto& chain : detail::assemble_chains(comp, every)) {
            const double half = mean_half_width(chain);
            if (2.0 * half < kMinSatinStrokeUm) {
                auto& runs = 2.0 * half >= kTripleRunUm ? triple : single;
                runs.insert(runs.end(), chain.segs.begin(), chain.segs.end());
                continue;
            }
            // Ergot plus court que large, accroché à un trait : déjà couvert par ce trait.
            // Un pont entre deux jonctions, lui, se garde : sans lui un anneau serait coupé.
            const bool spur = std::ranges::any_of(chain.segs, [&](std::size_t s) {
                const auto free = [&](std::int32_t node) {
                    return node >= 0 && comp.nodes[static_cast<std::size_t>(node)].degree <= 1;
                };
                return free(comp.segments[s].start_node) || free(comp.segments[s].end_node);
            });
            if (chain.pts.size() < 2 ||
                (spur && comp.segments.size() > 1 && chain_length(chain) < 2.2 * half)) {
                continue;
            }
            extend_ends(chain, half);
            if (auto satin = stroke_satin(chain, half)) {
                emit({line_path(chain.pts, chain.closed)}, std::move(*satin), "Satin");
                ++metrics.satin_strokes;
            }
        }
        std::ranges::sort(triple);
        std::ranges::sort(single);
        for (const auto* runs : {&triple, &single}) {
            if (runs->empty()) {
                continue;
            }
            std::vector<geometry::PathSet> paths;
            for (const auto& trail :
                 route_single_path(comp, *runs, {co.trim_threshold, co.max_retrace})) {
                if (trail.points.size() >= 2) {
                    paths.push_back(line_path(trail.points, trail.closed));
                }
            }
            if (paths.empty()) {
                continue;
            }
            document::RunningStitchParams rp;
            rp.repeats = runs == &triple ? 3 : 1;
            rp.stitch_length = Micrometers{2'000};
            rp.chord_tolerance = Micrometers{100};
            emit(std::move(paths), rp, "Ligne");
            ++metrics.running_strokes;
        }
    }
}

void merge_close_colours(segmentation::Segmentation& seg) {
    std::map<Rgb, std::size_t> pixels;
    for (const auto& slot : seg.region_slots) {
        if (slot) {
            pixels[slot->rgb] += slot->pixel_count;
        }
    }
    std::vector<std::pair<Rgb, std::size_t>> byArea(pixels.begin(), pixels.end());
    std::ranges::stable_sort(byArea,
                             [](const auto& a, const auto& b) { return a.second > b.second; });
    const auto candidate = segmentation::background_candidate(seg);
    std::vector<Rgb> kept;
    std::map<Rgb, Rgb> into;
    for (const auto& [rgb, count] : byArea) {
        if (!(candidate && candidate->recommended && rgb == candidate->rgb)) {
            const auto same = std::ranges::find_if(kept, [&, c = rgb](const Rgb& k) {
                return segmentation::cielab_delta_e(c, k) < kSameThread;
            });
            if (same != kept.end()) {
                into.emplace(rgb, *same);
                continue;
            }
            kept.push_back(rgb);
        }
    }
    if (into.empty()) {
        return;
    }
    for (auto& slot : seg.region_slots) {
        if (slot) {
            if (const auto it = into.find(slot->rgb); it != into.end()) {
                slot->rgb = it->second;
            }
        }
    }
    segmentation::merge_same_colour_neighbours(seg);
}

} // namespace

void simplify_colours(segmentation::Segmentation& seg, Millimeters mm_per_px) {
    merge_close_colours(seg);
    const double mm = std::max(1e-6, mm_per_px.value);
    // Deux passes : le premier liseré retiré en découvre parfois un second, plus foncé.
    for (int pass = 0; pass < 2; ++pass) {
        if (segmentation::dissolve_edge_blends(seg, std::max(3.0, kBlendWidthMm / mm)) == 0) {
            break;
        }
        segmentation::merge_same_colour_neighbours(seg);
    }
    std::map<Rgb, std::size_t> pixels;
    for (const auto& slot : seg.region_slots) {
        if (slot) {
            pixels[slot->rgb] += slot->pixel_count;
        }
    }
    std::vector<char> rare(seg.labels.size(), 0);
    bool any = false;
    for (std::size_t i = 0; i < seg.labels.size(); ++i) {
        const auto l = seg.labels[i];
        if (l != 0 &&
            static_cast<double>(pixels[seg.region_slots[l - 1]->rgb]) * mm * mm < kMinColourMm2) {
            rare[i] = 1;
            any = true;
        }
    }
    if (any && pixels.size() > 1) {
        segmentation::fill_under_strokes(seg, rare);
        segmentation::merge_same_colour_neighbours(seg);
    }
}

std::vector<ColourPlanEntry> propose_colour_plan(const segmentation::Segmentation& seg,
                                                 Millimeters mm_per_px) {
    std::map<Rgb, std::size_t> pixels;
    for (const auto& slot : seg.region_slots) {
        if (slot) {
            pixels[slot->rgb] += slot->pixel_count;
        }
    }
    const double total = std::max<double>(1.0, static_cast<double>(seg.labels.size()));
    std::optional<Rgb> background;
    if (const auto candidate = segmentation::background_candidate(seg);
        candidate && candidate->recommended && pixels.size() > 1) {
        background = candidate->rgb;
    }
    std::vector<ColourPlanEntry> out;
    std::vector<ColourPlanEntry> near;
    for (const auto& [rgb, count] : pixels) {
        if (background && rgb == *background) {
            continue;
        }
        ColourPlanEntry e;
        e.choice.rgb = rgb;
        e.share = static_cast<double>(count) / total;
        // Papier jauni, ombre d'un fond photographié : presque la couleur du tissu, donc le tissu.
        if (background && segmentation::cielab_delta_e(rgb, *background) < kNearBackground) {
            e.choice.role = ColourRole::Omit;
            near.push_back(e);
            continue;
        }
        const auto split = segmentation::split_strokes(seg, rgb, split_options(mm_per_px.value));
        e.stroke_share = split.colour_pixels == 0 ? 0.0
                                                  : static_cast<double>(split.stroke_pixels) /
                                                        static_cast<double>(split.colour_pixels);
        const double needed =
            segmentation::cielab_lightness(rgb) <= kDarkLightness ? kDarkDetailShare : kDetailShare;
        e.choice.role = e.stroke_share >= needed ? ColourRole::Detail : ColourRole::Fill;
        out.push_back(e);
    }
    std::ranges::stable_sort(
        out, [](const ColourPlanEntry& a, const ColourPlanEntry& b) { return a.share > b.share; });
    if (background) {
        out.insert(out.end(), near.begin(), near.end());
        const auto outer = outer_labels(seg);
        std::size_t inside = 0;
        for (std::size_t s = 0; s < seg.region_slots.size(); ++s) {
            const auto& slot = seg.region_slots[s];
            if (slot && slot->rgb == *background &&
                !outer.contains(static_cast<std::uint32_t>(s + 1))) {
                inside += slot->pixel_count;
            }
        }
        // Tissu enfermé dans le motif : pas brodé non plus par défaut, mais proposé à part.
        if (inside > 0) {
            out.push_back({{*background, ColourScope::Inner, ColourRole::Omit, std::nullopt},
                           static_cast<double>(inside) / total,
                           0.0});
        }
        out.push_back({{*background, ColourScope::Outer, ColourRole::Omit, std::nullopt},
                       static_cast<double>(pixels[*background] - inside) / total,
                       0.0});
    }
    return out;
}

Result<AutoResult> auto_digitize_colour_plan(const segmentation::Segmentation& source,
                                             IdGenerator<ObjectId>& ids, const AutoOptions& options,
                                             const std::vector<ColourChoice>& choices,
                                             ColourPlanMetrics* metrics) {
    segmentation::Segmentation input = source;
    simplify_colours(input, options.mm_per_px);
    std::vector<ColourChoice> plan;
    for (const auto& e : propose_colour_plan(input, options.mm_per_px)) {
        ColourChoice c = e.choice;
        for (const auto& wanted : choices) {
            if (wanted.rgb == c.rgb &&
                (wanted.scope == ColourScope::All || wanted.scope == c.scope)) {
                c.role = wanted.role;
                c.becomes = wanted.becomes;
            }
        }
        plan.push_back(c);
    }
    segmentation::Segmentation seg = input;
    const auto outer = outer_labels(input);
    std::map<Rgb, RegionId> origin; // couleur cousue -> une région d'origine
    std::map<Rgb, ColourRole> role;
    std::vector<char> omitted(seg.region_slots.size() + 1, 0);
    for (std::size_t s = 0; s < seg.region_slots.size(); ++s) {
        auto& slot = seg.region_slots[s];
        if (!slot) {
            continue;
        }
        const bool touches = outer.contains(static_cast<std::uint32_t>(s + 1));
        for (const auto& c : plan) {
            if (c.rgb != input.region_slots[s]->rgb ||
                (c.scope == ColourScope::Outer && !touches) ||
                (c.scope == ColourScope::Inner && touches)) {
                continue;
            }
            if (c.role == ColourRole::Omit) {
                omitted[s + 1] = 1;
                slot.reset();
                break;
            }
            slot->rgb = c.becomes.value_or(c.rgb);
            // Deux couleurs réunies : un rôle « trait » l'emporte, il garde aussi les aplats.
            auto& r = role.try_emplace(slot->rgb, c.role).first->second;
            r = c.role == ColourRole::Detail ? ColourRole::Detail : r;
            origin.try_emplace(slot->rgb, slot->id);
            break;
        }
    }
    for (auto& l : seg.labels) {
        l = omitted[l] != 0 ? 0 : l;
    }
    segmentation::merge_same_colour_neighbours(seg);

    // Traits, des couleurs claires aux sombres : un contour noir se coud en dernier.
    std::vector<StrokeLayer> layers;
    std::vector<char> all(seg.labels.size(), 0);
    bool anyStroke = false;
    for (const auto& [rgb, r] : role) {
        if (r != ColourRole::Detail) {
            continue;
        }
        auto split = segmentation::split_strokes(seg, rgb, split_options(options.mm_per_px.value));
        if (split.stroke_pixels == 0) {
            continue;
        }
        StrokeLayer layer;
        layer.rgb = rgb;
        layer.source = origin.at(rgb);
        layer.seg.width = seg.width;
        layer.seg.height = seg.height;
        layer.seg.labels.assign(seg.labels.size(), 0);
        for (std::size_t i = 0; i < split.strokes.size(); ++i) {
            if (split.strokes[i] != 0) {
                layer.seg.labels[i] = 1;
                all[i] = 1;
            }
        }
        layer.seg.region_slots.push_back(
            segmentation::Region{RegionId{1}, rgb, split.stroke_pixels});
        layers.push_back(std::move(layer));
        anyStroke = true;
    }
    std::ranges::stable_sort(layers, [](const StrokeLayer& a, const StrokeLayer& b) {
        return segmentation::cielab_lightness(a.rgb) > segmentation::cielab_lightness(b.rgb);
    });
    if (anyStroke) {
        segmentation::fill_under_strokes(seg, all);
        segmentation::merge_same_colour_neighbours(seg);
    }

    AutoResult out;
    ColourPlanMetrics m;
    if (std::ranges::any_of(seg.region_slots, [](const auto& s) { return s.has_value(); })) {
        AutoOptions fills = options;
        fills.skip_largest_region = false; // le fond est déjà retiré par le plan
        fills.overlap_under_later = true;
        auto filled = auto_digitize(seg, ids, fills);
        if (!filled && layers.empty()) {
            return filled;
        }
        if (filled) {
            out = std::move(*filled);
        }
    }
    // Aucun aplat ne se coud après un trait, il le cacherait. Ceux de la première couleur de traits
    // finissent les aplats : un seul fil à enfiler pour les deux.
    if (!layers.empty()) {
        std::stable_partition(out.embroideries.begin(), out.embroideries.end(),
                              [&](const auto& e) { return e.rgb != layers.front().rgb; });
    }
    for (const auto& layer : layers) {
        append_strokes(layer, ids, options, out, m);
    }
    if (out.embroideries.empty()) {
        return fail(ErrorCategory::OperationImpossible, "Aucune zone à broder",
                    "Toutes les couleurs sont ignorées, ou leurs zones sont trop petites.");
    }
    if (metrics != nullptr) {
        *metrics = m;
    }
    return out;
}

} // namespace openstitch::autodigitize
