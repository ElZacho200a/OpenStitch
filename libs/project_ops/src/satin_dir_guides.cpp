// SPDX-License-Identifier: Apache-2.0
#include "openstitch/project_ops/satin_dir_guides.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <utility>
#include <variant>

#include "openstitch/auto_satin/satin_strategy.hpp"
#include "openstitch/auto_satin/skeleton_satin.hpp"
#include "openstitch/commands/project_commands.hpp"
#include "openstitch/geometry/polyline.hpp"
#include "openstitch/stitch_generation/auto_satin_engine.hpp"

namespace openstitch::project_ops {
namespace {

using document::AutoSatinGuide;
using document::AutoSatinParams;

// Écart angulaire toléré entre `angle` et la direction du barreau.
constexpr double kAngleEpsilon = 1e-6;

double wrap_half_turn(double radians) {
    double v = std::fmod(radians, std::numbers::pi);
    if (v < 0.0) {
        v += std::numbers::pi;
    }
    return v >= std::numbers::pi ? 0.0 : v;
}

double bar_direction(Vec2um a, Vec2um b) {
    return wrap_half_turn(std::atan2(static_cast<double>(b.y.value - a.y.value),
                                     static_cast<double>(b.x.value - a.x.value)));
}

double distance(Vec2um a, Vec2um b) {
    const double dx = static_cast<double>(b.x.value) - a.x.value;
    const double dy = static_cast<double>(b.y.value) - a.y.value;
    return std::hypot(dx, dy);
}

std::int32_t round_um(double v) {
    constexpr double kMax = static_cast<double>(std::numeric_limits<std::int32_t>::max());
    constexpr double kMin = static_cast<double>(std::numeric_limits<std::int32_t>::min());
    return static_cast<std::int32_t>(std::lround(std::clamp(v, kMin, kMax)));
}

std::unexpected<Error> unknown_guide(std::uint32_t id) {
    return fail_coded(ErrorCategory::UserInput, "E_SATIN_DIR_GUIDE_UNKNOWN",
                      "Aucun guide directionnel ne porte l'identifiant " + std::to_string(id) + ".",
                      "Relire les guides de l'objet ; l'identifiant a pu être supprimé.");
}

// Index du BARREAU portant `id`, ou absent.
std::optional<std::size_t> find_bar(const AutoSatinParams& params, std::uint32_t id) {
    for (std::size_t i = 0; i < params.guides.size(); ++i) {
        const AutoSatinGuide& g = params.guides[i];
        if (g.bar_end && g.id == id) {
            return i;
        }
    }
    return std::nullopt;
}

// --- Géométrie de la région ------------------------------------------------------------------

using Piece = commands::SatinRegionPiece;
using Ring = commands::SatinRing;
using Nearest = commands::SatinEdgePoint;

std::vector<Piece> flatten_region(const std::vector<geometry::PathSet>& region) {
    return commands::flatten_satin_region(region);
}

bool inside(const Piece& piece, double x, double y) {
    return commands::satin_piece_contains(piece, x, y);
}

Nearest nearest_on_edge(const std::vector<Piece>& pieces, Vec2um p) {
    return commands::nearest_satin_edge(pieces, p);
}

// Intersection propre (intérieurs des deux segments) en arithmétique entière exacte. Les
// contacts aux extrémités et les recouvrements colinéaires ne comptent pas.
int orient(Vec2um a, Vec2um b, Vec2um c) {
    const std::int64_t v =
        static_cast<std::int64_t>(b.x.value - a.x.value) * (c.y.value - a.y.value) -
        static_cast<std::int64_t>(b.y.value - a.y.value) * (c.x.value - a.x.value);
    return (v > 0) - (v < 0);
}

bool segments_cross(Vec2um a, Vec2um b, Vec2um c, Vec2um d) {
    const int o1 = orient(a, b, c);
    const int o2 = orient(a, b, d);
    const int o3 = orient(c, d, a);
    const int o4 = orient(c, d, b);
    return o1 * o2 < 0 && o3 * o4 < 0;
}

// Le barreau [a, b] sort-il de son morceau ? Il le fait s'il coupe un anneau loin de ses
// extrémités (traversée d'un vide ou d'une concavité), ou si son milieu est dehors.
bool bar_leaves_piece(const Piece& piece, Vec2um a, Vec2um b, double tolerance) {
    const double length = distance(a, b);
    for (const Ring& ring : piece.rings) {
        const std::size_t n = ring.size();
        for (std::size_t i = 0; i < n; ++i) {
            const Vec2um c = ring[i];
            const Vec2um d = ring[(i + 1) % n];
            if (!segments_cross(a, b, c, d)) {
                continue;
            }
            // Position de l'intersection le long du barreau.
            const double rx = static_cast<double>(b.x.value) - a.x.value;
            const double ry = static_cast<double>(b.y.value) - a.y.value;
            const double sx = static_cast<double>(d.x.value) - c.x.value;
            const double sy = static_cast<double>(d.y.value) - c.y.value;
            const double denom = rx * sy - ry * sx;
            if (denom == 0.0) {
                continue;
            }
            const double t = ((static_cast<double>(c.x.value) - a.x.value) * sy -
                              (static_cast<double>(c.y.value) - a.y.value) * sx) /
                             denom;
            const double along = t * length;
            if (along > tolerance && along < length - tolerance) {
                return true;
            }
        }
    }
    const double mx = (static_cast<double>(a.x.value) + b.x.value) / 2.0;
    const double my = (static_cast<double>(a.y.value) + b.y.value) / 2.0;
    return !inside(piece, mx, my);
}

} // namespace

bool is_guide_bar(const AutoSatinGuide& guide) {
    return guide.bar_end.has_value();
}

std::optional<std::uint32_t> next_satin_dir_guide_id(const AutoSatinParams& params) {
    std::optional<std::uint32_t> highest;
    for (const AutoSatinGuide& g : params.guides) {
        if (g.id && (!highest || *g.id > *highest)) {
            highest = g.id;
        }
    }
    if (!highest) {
        return 1U;
    }
    if (*highest == std::numeric_limits<std::uint32_t>::max()) {
        return std::nullopt;
    }
    return *highest + 1U;
}

Result<void> assign_satin_dir_guide_ids(std::vector<AutoSatinGuide>& guides) {
    std::uint32_t next = 1U;
    for (std::size_t i = 0; i < guides.size(); ++i) {
        if (!guides[i].id) {
            continue;
        }
        for (std::size_t j = 0; j < i; ++j) {
            if (guides[j].id == guides[i].id) {
                return fail_coded(ErrorCategory::UserInput, "E_SATIN_DIR_GUIDE_DUPLICATE_ID",
                                  "Deux guides portent le même identifiant.",
                                  "Donner un identifiant distinct à chaque guide, ou l'omettre.");
            }
        }
        if (*guides[i].id == std::numeric_limits<std::uint32_t>::max()) {
            return fail_coded(ErrorCategory::UserInput, "E_SATIN_DIR_GUIDE_ID_EXHAUSTED",
                              "Identifiant de guide hors plage.",
                              "Utiliser un identifiant plus petit, ou l'omettre.");
        }
        next = std::max(next, *guides[i].id + 1U);
    }
    for (auto& guide : guides) {
        if (guide.bar_end && !guide.id) {
            if (next == std::numeric_limits<std::uint32_t>::max()) {
                return fail_coded(ErrorCategory::OperationImpossible,
                                  "E_SATIN_DIR_GUIDE_ID_EXHAUSTED",
                                  "Plus aucun identifiant de guide disponible.",
                                  "Utiliser des identifiants plus petits.");
            }
            guide.id = next++;
        }
    }
    return {};
}

Result<AutoSatinGuide> make_satin_dir_bar(Vec2um edge_a, Vec2um edge_b, std::uint32_t id,
                                          document::GuideOrigin origin, bool terminal) {
    if (distance(edge_a, edge_b) < static_cast<double>(kMinGuideBarLength.value)) {
        return fail_coded(ErrorCategory::UserInput, "E_SATIN_DIR_GUIDE_DEGENERATE",
                          "Le guide directionnel est trop court (moins de 0,1 mm).",
                          "Tracer le guide d'un bord de la forme à l'autre.");
    }
    AutoSatinGuide guide;
    guide.anchor = edge_a;
    guide.bar_end = edge_b;
    guide.angle = Angle{bar_direction(edge_a, edge_b)};
    guide.absolute = true;
    guide.id = id;
    guide.origin = origin;
    guide.terminal = terminal;
    return guide;
}

Result<AutoSatinParams> add_satin_dir_guide(const AutoSatinParams& params, Vec2um edge_a,
                                            Vec2um edge_b, document::GuideOrigin origin,
                                            bool terminal, std::uint32_t* out_id) {
    if (params.guides.size() >= kMaxSatinDirGuides) {
        return fail_coded(ErrorCategory::OperationImpossible, "E_SATIN_DIR_GUIDE_LIMIT",
                          "Cet objet porte déjà le nombre maximal de guides (64).",
                          "Supprimer un guide avant d'en ajouter un autre.");
    }
    const auto id = next_satin_dir_guide_id(params);
    if (!id) {
        return fail_coded(ErrorCategory::OperationImpossible, "E_SATIN_DIR_GUIDE_ID_EXHAUSTED",
                          "Plus aucun identifiant de guide disponible pour cet objet.",
                          "Recréer l'objet satin pour repartir d'identifiants neufs.");
    }
    auto bar = make_satin_dir_bar(edge_a, edge_b, *id, origin, terminal);
    if (!bar) {
        return std::unexpected(bar.error());
    }
    AutoSatinParams out = params;
    out.guides.push_back(std::move(*bar));
    if (out_id != nullptr) {
        *out_id = *id;
    }
    return out;
}

Result<AutoSatinParams> move_satin_dir_guide(const AutoSatinParams& params, std::uint32_t id,
                                             Vec2um edge_a, Vec2um edge_b) {
    const auto index = find_bar(params, id);
    if (!index) {
        return unknown_guide(id);
    }
    const AutoSatinGuide& old = params.guides[*index];
    auto bar = make_satin_dir_bar(edge_a, edge_b, id, document::GuideOrigin::Manual, old.terminal);
    if (!bar) {
        return std::unexpected(bar.error());
    }
    AutoSatinParams out = params;
    out.guides[*index] = std::move(*bar);
    return out;
}

Result<AutoSatinParams> reverse_satin_dir_guide(const AutoSatinParams& params, std::uint32_t id) {
    const auto index = find_bar(params, id);
    if (!index) {
        return unknown_guide(id);
    }
    AutoSatinParams out = params;
    AutoSatinGuide& g = out.guides[*index];
    std::swap(g.anchor, *g.bar_end);
    // Même droite : l'angle modulo π est inchangé, mais on le recalcule pour rester exact.
    g.angle = Angle{bar_direction(g.anchor, *g.bar_end)};
    return out;
}

Result<AutoSatinParams> set_satin_dir_guide_terminal(const AutoSatinParams& params,
                                                     std::uint32_t id, bool terminal) {
    const auto index = find_bar(params, id);
    if (!index) {
        return unknown_guide(id);
    }
    AutoSatinParams out = params;
    out.guides[*index].terminal = terminal;
    return out;
}

Result<AutoSatinParams> remove_satin_dir_guide(const AutoSatinParams& params, std::uint32_t id) {
    const auto index = find_bar(params, id);
    if (!index) {
        return unknown_guide(id);
    }
    AutoSatinParams out = params;
    out.guides.erase(out.guides.begin() + static_cast<std::ptrdiff_t>(*index));
    return out;
}

std::string_view to_string(SatinDirGuideIssueCode code) {
    switch (code) {
    case SatinDirGuideIssueCode::MissingId:
        return "missing_id";
    case SatinDirGuideIssueCode::DuplicateId:
        return "duplicate_id";
    case SatinDirGuideIssueCode::Degenerate:
        return "degenerate";
    case SatinDirGuideIssueCode::Inconsistent:
        return "inconsistent";
    case SatinDirGuideIssueCode::Crossing:
        return "crossing";
    case SatinDirGuideIssueCode::OffEdge:
        return "off_edge";
    case SatinDirGuideIssueCode::OutsideRegion:
        return "outside_region";
    case SatinDirGuideIssueCode::SplitRegion:
        return "split_region";
    }
    return "unknown";
}

std::vector<SatinDirGuideIssue>
validate_satin_dir_guides(const AutoSatinParams& params,
                          const std::vector<geometry::PathSet>& region,
                          Micrometers edge_tolerance) {
    std::vector<SatinDirGuideIssue> issues;
    const auto& guides = params.guides;
    auto add = [&](SatinDirGuideIssueCode code, std::size_t index, std::optional<std::size_t> other,
                   Vec2um where, std::string message) {
        issues.push_back(
            SatinDirGuideIssue{code, index, guides[index].id, other, where, std::move(message)});
    };

    // Aplatie une seule fois pour tout le jeu de guides.
    const auto pieces = flatten_region(region);
    const double tolerance = static_cast<double>(edge_tolerance.value);
    for (std::size_t i = 0; i < guides.size(); ++i) {
        const AutoSatinGuide& g = guides[i];
        if (g.id) {
            for (std::size_t j = 0; j < i; ++j) {
                if (guides[j].id == g.id) {
                    add(SatinDirGuideIssueCode::DuplicateId, i, j, g.anchor,
                        "Deux guides portent le même identifiant.");
                    break;
                }
            }
        }
        if (!g.bar_end) {
            continue;
        }
        const Vec2um a = g.anchor;
        const Vec2um b = *g.bar_end;
        if (!g.id) {
            add(SatinDirGuideIssueCode::MissingId, i, std::nullopt, a,
                "Guide directionnel sans identifiant.");
        }
        if (distance(a, b) < static_cast<double>(kMinGuideBarLength.value)) {
            add(SatinDirGuideIssueCode::Degenerate, i, std::nullopt, a,
                "Guide directionnel trop court (moins de 0,1 mm).");
            continue;
        }
        double delta = std::abs(wrap_half_turn(g.angle.radians) - bar_direction(a, b));
        delta = std::min(delta, std::numbers::pi - delta);
        if (!g.absolute || !g.path.empty() || delta > kAngleEpsilon) {
            add(SatinDirGuideIssueCode::Inconsistent, i, std::nullopt, a,
                "Angle du guide en désaccord avec ses extrémités.");
        }
        for (std::size_t j = 0; j < i; ++j) {
            const AutoSatinGuide& o = guides[j];
            if (o.bar_end && segments_cross(a, b, o.anchor, *o.bar_end)) {
                const Vec2um mid{Micrometers{(a.x.value + b.x.value) / 2},
                                 Micrometers{(a.y.value + b.y.value) / 2}};
                add(SatinDirGuideIssueCode::Crossing, i, j, mid,
                    "Deux guides directionnels se croisent.");
            }
        }
        if (region.empty()) {
            continue;
        }
        const Nearest na = nearest_on_edge(pieces, a);
        const Nearest nb = nearest_on_edge(pieces, b);
        bool on_edge = true;
        if (na.distance > tolerance) {
            add(SatinDirGuideIssueCode::OffEdge, i, std::nullopt, a,
                "L'extrémité A du guide n'est pas sur un bord de la forme.");
            on_edge = false;
        }
        if (nb.distance > tolerance) {
            add(SatinDirGuideIssueCode::OffEdge, i, std::nullopt, b,
                "L'extrémité B du guide n'est pas sur un bord de la forme.");
            on_edge = false;
        }
        if (!on_edge) {
            continue;
        }
        if (na.piece != nb.piece) {
            add(SatinDirGuideIssueCode::SplitRegion, i, std::nullopt, a,
                "Les extrémités du guide sont sur deux morceaux différents de la forme.");
            continue;
        }
        if (bar_leaves_piece(pieces[na.piece], a, b, tolerance)) {
            const Vec2um mid{Micrometers{(a.x.value + b.x.value) / 2},
                             Micrometers{(a.y.value + b.y.value) / 2}};
            add(SatinDirGuideIssueCode::OutsideRegion, i, std::nullopt, mid,
                "Le guide traverse un vide ou sort de la forme.");
        }
    }
    std::stable_sort(issues.begin(), issues.end(), [](const auto& l, const auto& r) {
        return l.index != r.index ? l.index < r.index : l.code < r.code;
    });
    return issues;
}

SatinDirReassociation reassociate_satin_dir_guides(const AutoSatinParams& params,
                                                   const std::vector<geometry::PathSet>& region,
                                                   Micrometers tolerance) {
    return commands::reassociate_satin_bars(params, region, tolerance);
}

std::optional<Vec2um> snap_to_satin_dir_edge(const std::vector<geometry::PathSet>& region, Vec2um p,
                                             Micrometers tolerance) {
    const Nearest n = nearest_on_edge(flatten_region(region), p);
    if (n.distance > static_cast<double>(tolerance.value)) {
        return std::nullopt;
    }
    return n.point;
}

Result<AutoSatinParams> migrate_satin_dir_guide(const AutoSatinParams& params,
                                                std::size_t guide_index,
                                                const std::vector<geometry::PathSet>& region) {
    if (guide_index >= params.guides.size()) {
        return fail_coded(ErrorCategory::UserInput, "E_SATIN_DIR_GUIDE_UNKNOWN",
                          "Aucun guide à cet index.", "Relire la liste des guides de l'objet.");
    }
    const AutoSatinGuide& g = params.guides[guide_index];
    if (g.bar_end) {
        return fail_coded(ErrorCategory::UserInput, "E_SATIN_DIR_GUIDE_ALREADY_BAR",
                          "Ce guide est déjà un guide directionnel bord à bord.", "Rien à faire.");
    }
    if (!g.path.empty()) {
        return fail_coded(ErrorCategory::OperationImpossible, "E_SATIN_DIR_GUIDE_CURVED",
                          "Un guide en courbe ne se convertit pas en guide bord à bord.",
                          "Tracer un nouveau guide directionnel d'un bord à l'autre.");
    }
    if (!g.absolute) {
        return fail_coded(ErrorCategory::OperationImpossible, "E_SATIN_DIR_GUIDE_RELATIVE",
                          "Un guide relatif dépend de l'axe calculé par le moteur et ne se "
                          "convertit pas seul en guide bord à bord.",
                          "Passer le guide en angle absolu, ou tracer un nouveau guide.");
    }
    const auto pieces = flatten_region(region);
    const double ax = g.anchor.x.value;
    const double ay = g.anchor.y.value;
    const std::size_t no_piece = pieces.size();
    std::size_t owner = no_piece;
    for (std::size_t k = 0; k < pieces.size(); ++k) {
        if (inside(pieces[k], ax, ay)) {
            owner = k;
            break;
        }
    }
    if (owner == no_piece) {
        return fail_coded(ErrorCategory::OperationImpossible, "E_SATIN_DIR_GUIDE_OUTSIDE",
                          "L'ancre du guide est hors de la forme.",
                          "Déplacer le guide dans la forme avant de le convertir.");
    }
    const double ux = std::cos(g.angle.radians);
    const double uy = std::sin(g.angle.radians);
    double best_neg = -std::numeric_limits<double>::infinity();
    double best_pos = std::numeric_limits<double>::infinity();
    for (const Ring& ring : pieces[owner].rings) {
        const std::size_t n = ring.size();
        for (std::size_t i = 0; i < n; ++i) {
            const double cx = ring[i].x.value;
            const double cy = ring[i].y.value;
            const double sx = static_cast<double>(ring[(i + 1) % n].x.value) - cx;
            const double sy = static_cast<double>(ring[(i + 1) % n].y.value) - cy;
            const double denom = ux * sy - uy * sx;
            if (std::abs(denom) < 1e-12) {
                continue;
            }
            // Droite : anchor + s·u ; segment : c + t·seg, t ∈ [0, 1].
            const double s = ((cx - ax) * sy - (cy - ay) * sx) / denom;
            const double t = ((cx - ax) * uy - (cy - ay) * ux) / denom;
            if (t < 0.0 || t > 1.0) {
                continue;
            }
            if (s < 0.0 && s > best_neg) {
                best_neg = s;
            } else if (s >= 0.0 && s < best_pos) {
                best_pos = s;
            }
        }
    }
    if (!std::isfinite(best_neg) || !std::isfinite(best_pos)) {
        return fail_coded(ErrorCategory::OperationImpossible, "E_SATIN_DIR_GUIDE_NO_EDGE",
                          "La direction du guide ne rencontre pas les deux bords de la forme.",
                          "Tracer un nouveau guide directionnel d'un bord à l'autre.");
    }
    const Vec2um a{Micrometers{round_um(ax + best_neg * ux)},
                   Micrometers{round_um(ay + best_neg * uy)}};
    const Vec2um b{Micrometers{round_um(ax + best_pos * ux)},
                   Micrometers{round_um(ay + best_pos * uy)}};
    const auto id = next_satin_dir_guide_id(params);
    if (!id) {
        return fail_coded(ErrorCategory::OperationImpossible, "E_SATIN_DIR_GUIDE_ID_EXHAUSTED",
                          "Plus aucun identifiant de guide disponible pour cet objet.",
                          "Recréer l'objet satin pour repartir d'identifiants neufs.");
    }
    auto bar = make_satin_dir_bar(a, b, *id, g.origin, false);
    if (!bar) {
        return std::unexpected(bar.error());
    }
    AutoSatinParams out = params;
    out.guides[guide_index] = std::move(*bar);
    return out;
}

Result<AutoSatinParams> satin_dir_guide_params(const document::Project& project,
                                               ObjectId embroidery) {
    const auto* obj = project.findEmbroidery(embroidery);
    if (obj == nullptr) {
        return fail_coded(ErrorCategory::UserInput, "E_SATIN_DIR_OBJECT_UNKNOWN",
                          "Objet de broderie introuvable.", "Vérifier l'identifiant de l'objet.");
    }
    const auto* params = std::get_if<AutoSatinParams>(&obj->params);
    if (params == nullptr) {
        return fail_coded(ErrorCategory::UserInput, "E_SATIN_DIR_NOT_AUTO_SATIN",
                          "Les guides directionnels ne s'appliquent qu'à un satin de région "
                          "(auto-satin).",
                          "Convertir d'abord la région en satin.");
    }
    return *params;
}

Result<std::vector<geometry::PathSet>> satin_dir_guide_region(const document::Project& project,
                                                              ObjectId embroidery) {
    auto params = satin_dir_guide_params(project, embroidery);
    if (!params) {
        return std::unexpected(params.error());
    }
    const auto* obj = project.findEmbroidery(embroidery);
    const auto* vector = project.findObject(obj->source_vector);
    if (vector == nullptr || vector->paths.empty()) {
        return fail_coded(ErrorCategory::OperationImpossible, "E_SATIN_DIR_NO_SOURCE",
                          "La forme source de ce satin a disparu.",
                          "Recréer le satin depuis une forme vectorielle.");
    }
    return vector->paths;
}

Result<AutoSatinParams> propose_satin_dir_bars(const document::Project& project,
                                               ObjectId embroidery, Micrometers spacing) {
    auto params = satin_dir_guide_params(project, embroidery);
    if (!params) {
        return std::unexpected(params.error());
    }
    auto region = satin_dir_guide_region(project, embroidery);
    if (!region) {
        return std::unexpected(region.error());
    }
    if (std::any_of(params->guides.begin(), params->guides.end(), is_guide_bar)) {
        return fail_coded(ErrorCategory::UserInput, "E_SATIN_DIR_BARS_EXIST",
                          "Cet objet a déjà des barreaux directionnels.",
                          "Les éditer, ou les retirer avant d'en proposer.");
    }
    // Calcul actuel : squelette, sans guides ni barreaux (seule la forme compte ici).
    AutoSatinParams base = *params;
    base.strategy = document::AutoSatinStrategy::Skeleton;
    base.guides.clear();
    const auto engine = stitch_generation::auto_satin_engine(base);
    const std::vector<auto_satin::SkeletonSatinCrossing>* best = nullptr;
    std::vector<auto_satin::SkeletonSatinResult> keep;
    keep.reserve(region->size());
    for (const auto& set : *region) {
        auto res =
            auto_satin::generate_satin(geometry::flatten_to_polygon(set, Micrometers{50}), engine);
        if (!res) {
            continue;
        }
        keep.push_back(std::move(*res));
    }
    for (const auto& result : keep) {
        for (const auto& column : result.columns) {
            if (best == nullptr || column.crossings.size() > best->size()) {
                best = &column.crossings;
            }
        }
    }
    if (best == nullptr || best->size() < 2) {
        return fail_coded(ErrorCategory::OperationImpossible, "E_SATIN_DIR_NO_BARS",
                          "Aucune traversée exploitable à proposer pour cette forme.",
                          "Tracer les barreaux à la main.");
    }
    // Abscisse le long de la colonne (milieux des traversées) pour espacer les barreaux.
    const auto& c = *best;
    std::vector<double> along(c.size(), 0.0);
    for (std::size_t i = 1; i < c.size(); ++i) {
        const double mx0 = (static_cast<double>(c[i - 1].a.x.value) + c[i - 1].b.x.value) / 2.0;
        const double my0 = (static_cast<double>(c[i - 1].a.y.value) + c[i - 1].b.y.value) / 2.0;
        const double mx1 = (static_cast<double>(c[i].a.x.value) + c[i].b.x.value) / 2.0;
        const double my1 = (static_cast<double>(c[i].a.y.value) + c[i].b.y.value) / 2.0;
        along[i] = along[i - 1] + std::hypot(mx1 - mx0, my1 - my0);
    }
    const double step = static_cast<double>(std::max(spacing.value, 500));
    const std::size_t wanted =
        std::clamp<std::size_t>(static_cast<std::size_t>(std::llround(along.back() / step)) + 1U,
                                2U, std::min<std::size_t>(c.size(), kMaxSatinDirGuides));
    AutoSatinParams out = base;
    out.strategy = params->strategy; // la méthode n'est pas modifiée par la proposition
    out.guides = params->guides;
    std::size_t last = c.size(); // indices déjà pris : jamais deux fois la même traversée
    for (std::size_t k = 0; k < wanted; ++k) {
        const std::size_t index = (k * (c.size() - 1U)) / (wanted - 1U);
        if (index == last) {
            continue;
        }
        auto next =
            add_satin_dir_guide(out, c[index].a, c[index].b, document::GuideOrigin::Automatic);
        if (!next || !validate_satin_dir_guides(*next, *region).empty()) {
            continue; // traversée en défaut : écartée, les autres restent proposées
        }
        out = std::move(*next);
        last = index;
    }
    if (!std::any_of(out.guides.begin(), out.guides.end(), is_guide_bar)) {
        return fail_coded(ErrorCategory::OperationImpossible, "E_SATIN_DIR_NO_BARS",
                          "Aucune traversée exploitable à proposer pour cette forme.",
                          "Tracer les barreaux à la main.");
    }
    return out;
}

std::unique_ptr<commands::ICommand>
make_satin_dir_guides_command(ObjectId embroidery, AutoSatinParams params, std::string label) {
    // Même commande que l'inspecteur et le canevas : no-op si l'objet n'est plus un auto-satin,
    // annulation exacte, pas de fusion (un geste = un pas), segmentation non relancée.
    return std::make_unique<commands::EditAutoSatinCommand>(embroidery, std::move(params),
                                                            std::move(label));
}

} // namespace openstitch::project_ops
