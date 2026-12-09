// SPDX-License-Identifier: Apache-2.0
#include "openstitch/commands/satin_guide_follow.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <variant>

#include "openstitch/geometry/polyline.hpp"

namespace openstitch::commands {
namespace {

constexpr Micrometers kFlatten{50}; // aplatissement des courbes de Bézier du contour (0,05 mm)

std::int32_t round_um(double v) {
    constexpr double kMax = static_cast<double>(std::numeric_limits<std::int32_t>::max());
    constexpr double kMin = static_cast<double>(std::numeric_limits<std::int32_t>::min());
    return static_cast<std::int32_t>(std::lround(std::clamp(v, kMin, kMax)));
}

double bar_direction(Vec2um a, Vec2um b) {
    double v = std::fmod(std::atan2(static_cast<double>(b.y.value - a.y.value),
                                    static_cast<double>(b.x.value - a.x.value)),
                         std::numbers::pi);
    if (v < 0.0) {
        v += std::numbers::pi;
    }
    return v >= std::numbers::pi ? 0.0 : v;
}

bool has_bar(const document::AutoSatinParams& params) {
    return std::any_of(params.guides.begin(), params.guides.end(),
                       [](const document::AutoSatinGuide& g) { return g.bar_end.has_value(); });
}

} // namespace

std::vector<SatinRegionPiece> flatten_satin_region(const std::vector<geometry::PathSet>& region) {
    std::vector<SatinRegionPiece> pieces;
    pieces.reserve(region.size());
    for (const geometry::PathSet& set : region) {
        const geometry::PathSet flat = geometry::flatten_to_polygon(set, kFlatten);
        SatinRegionPiece piece;
        auto add = [&](const geometry::Path& path) {
            SatinRing ring;
            ring.reserve(path.nodes.size());
            for (const auto& node : path.nodes) {
                if (ring.empty() || ring.back() != node.pos) {
                    ring.push_back(node.pos);
                }
            }
            if (ring.size() >= 2 && ring.front() == ring.back()) {
                ring.pop_back();
            }
            if (ring.size() >= 3) {
                piece.rings.push_back(std::move(ring));
            }
        };
        add(flat.outer);
        for (const auto& hole : flat.holes) {
            add(hole);
        }
        pieces.push_back(std::move(piece));
    }
    return pieces;
}

bool satin_piece_contains(const SatinRegionPiece& piece, double x, double y) {
    bool in = false;
    for (const SatinRing& ring : piece.rings) {
        const std::size_t n = ring.size();
        for (std::size_t i = 0, j = n - 1; i < n; j = i++) {
            const double xi = ring[i].x.value;
            const double yi = ring[i].y.value;
            const double xj = ring[j].x.value;
            const double yj = ring[j].y.value;
            if ((yi > y) != (yj > y) && x < (xj - xi) * (y - yi) / (yj - yi) + xi) {
                in = !in;
            }
        }
    }
    return in;
}

SatinEdgePoint nearest_satin_edge(const std::vector<SatinRegionPiece>& pieces, Vec2um p) {
    SatinEdgePoint best;
    const double px = p.x.value;
    const double py = p.y.value;
    for (std::size_t k = 0; k < pieces.size(); ++k) {
        for (const SatinRing& ring : pieces[k].rings) {
            const std::size_t n = ring.size();
            for (std::size_t i = 0; i < n; ++i) {
                const Vec2um a = ring[i];
                const Vec2um b = ring[(i + 1) % n];
                const double ax = a.x.value;
                const double ay = a.y.value;
                const double dx = static_cast<double>(b.x.value) - ax;
                const double dy = static_cast<double>(b.y.value) - ay;
                const double len2 = dx * dx + dy * dy;
                double t = len2 > 0.0 ? ((px - ax) * dx + (py - ay) * dy) / len2 : 0.0;
                t = std::clamp(t, 0.0, 1.0);
                const double qx = ax + t * dx;
                const double qy = ay + t * dy;
                const double d = std::hypot(px - qx, py - qy);
                if (d < best.distance) {
                    best.distance = d;
                    best.point = Vec2um{Micrometers{round_um(qx)}, Micrometers{round_um(qy)}};
                    best.piece = k;
                }
            }
        }
    }
    return best;
}

SatinGuideReassociation reassociate_satin_bars(const document::AutoSatinParams& params,
                                               const std::vector<geometry::PathSet>& region,
                                               Micrometers tolerance) {
    SatinGuideReassociation out{params, {}, {}};
    const auto pieces = flatten_satin_region(region);
    const double limit = static_cast<double>(tolerance.value);
    for (document::AutoSatinGuide& g : out.params.guides) {
        if (!g.bar_end) {
            continue;
        }
        const SatinEdgePoint na = nearest_satin_edge(pieces, g.anchor);
        const SatinEdgePoint nb = nearest_satin_edge(pieces, *g.bar_end);
        const std::uint32_t id = g.id.value_or(0U);
        const double length = std::hypot(static_cast<double>(nb.point.x.value) - na.point.x.value,
                                         static_cast<double>(nb.point.y.value) - na.point.y.value);
        if (na.distance > limit || nb.distance > limit || na.piece != nb.piece ||
            length < static_cast<double>(kSatinBarMinLength.value)) {
            out.invalidated.push_back(id);
            continue;
        }
        if (na.point == g.anchor && nb.point == *g.bar_end) {
            continue;
        }
        // Barreau normalisé (comme project_ops::make_satin_dir_bar) : identité, provenance et
        // terminalité conservées ; angle = direction A → B modulo π, absolu, sans courbe.
        g.anchor = na.point;
        g.bar_end = nb.point;
        g.angle = Angle{bar_direction(na.point, nb.point)};
        g.absolute = true;
        g.path.clear();
        out.moved.push_back(id);
    }
    return out;
}

std::string describe_satin_guide_follow(const std::vector<SatinGuideFollowReport>& reports) {
    std::size_t invalid = 0;
    std::size_t objects = 0;
    for (const auto& r : reports) {
        invalid += r.invalidated.size();
        objects += r.invalidated.empty() ? 0 : 1;
    }
    if (invalid == 0) {
        return {};
    }
    return std::to_string(invalid) + " barreau(x) de satin directionnel sur " +
           std::to_string(objects) +
           " objet(s) sont trop loin du nouveau contour (plus de 1 mm) : laissés tels quels, à "
           "replacer (la génération les signale).";
}

void SatinGuideFollower::follow(document::Project& project, ObjectId vector) {
    const auto* source = project.findObject(vector);
    if (source == nullptr) {
        return;
    }
    const std::vector<geometry::PathSet> region = source->paths;
    for (auto& emb : project.embroidery_objects) {
        if (emb.source_vector != vector) {
            continue;
        }
        auto* params = std::get_if<document::AutoSatinParams>(&emb.params);
        if (params == nullptr || !has_bar(*params)) {
            continue;
        }
        SatinGuideReassociation r = reassociate_satin_bars(*params, region);
        if (!r.moved.empty() || !r.invalidated.empty()) {
            reports_.push_back({emb.id, r.moved, r.invalidated});
        }
        if (r.params != *params) {
            before_.emplace_back(emb.id, *params);
            *params = std::move(r.params);
        }
    }
}

void SatinGuideFollower::restore(document::Project& project) {
    for (auto it = before_.rbegin(); it != before_.rend(); ++it) {
        if (auto* emb = project.findEmbroidery(it->first)) {
            if (auto* params = std::get_if<document::AutoSatinParams>(&emb->params)) {
                *params = it->second;
            }
        }
    }
    before_.clear();
    reports_.clear();
}

} // namespace openstitch::commands
