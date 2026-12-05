// SPDX-License-Identifier: Apache-2.0
#include "openstitch/auto_satin/guided_satin.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "chord.hpp"
#include "coverage.hpp"
#include "geometry_detail.hpp"
#include "openstitch/auto_satin/medial_axis_satin.hpp"
#include "openstitch/geometry/moments.hpp"
#include "openstitch/geometry/polyline.hpp"

namespace openstitch::auto_satin {
namespace {

using detail::P2;
using Path = std::vector<P2>;

P2 point(Vec2um p) {
    return {static_cast<double>(p.x.value), static_cast<double>(p.y.value)};
}

Vec2um to_um(P2 p) {
    return {{static_cast<std::int32_t>(std::lround(p.x))},
            {static_cast<std::int32_t>(std::lround(p.y))}};
}

double cross(P2 a, P2 b) {
    return a.x * b.y - a.y * b.x;
}

bool crosses(P2 a, P2 b, P2 c, P2 d) {
    // Proper intersection only: shared boundary endpoints are not crossings.
    const double abC = cross(b - a, c - a), abD = cross(b - a, d - a);
    const double cdA = cross(d - c, a - c), cdB = cross(d - c, b - c);
    return ((abC > 0 && abD < 0) || (abC < 0 && abD > 0)) &&
           ((cdA > 0 && cdB < 0) || (cdA < 0 && cdB > 0));
}

Path clean(const std::vector<Vec2um>& source) {
    Path p;
    for (const Vec2um v : source) {
        const P2 next = point(v);
        if (p.empty() || detail::norm(next - p.back()) > 1.0) {
            p.push_back(next);
        }
    }
    return p;
}

Path automatic_axis(const geometry::PathSet& region, const std::vector<detail::Poly>& polys) {
    if (polys.empty() || polys.front().size() < 3) {
        return {};
    }
    double angle = 0.0;
    if (const auto principal = geometry::principal_axis({region})) {
        angle = principal->angle.radians;
    }
    const P2 u{std::cos(angle), std::sin(angle)};
    P2 centre{};
    for (const auto p : polys.front()) {
        centre = centre + p;
    }
    centre = centre * (1.0 / static_cast<double>(polys.front().size()));
    double lo = std::numeric_limits<double>::max();
    double hi = -lo;
    for (const auto p : polys.front()) {
        const double s = detail::dot(p - centre, u);
        lo = std::min(lo, s);
        hi = std::max(hi, s);
    }
    return hi - lo >= 1.0 ? Path{centre + u * lo, centre + u * hi} : Path{};
}

struct Station {
    P2 pos{};
    P2 tangent{};
};

std::vector<Station> stations(const Path& path, double spacing) {
    std::vector<double> lengths{0.0};
    std::vector<P2> directions;
    for (std::size_t i = 1; i < path.size(); ++i) {
        const P2 delta = path[i] - path[i - 1];
        const double length = detail::norm(delta);
        lengths.push_back(lengths.back() + length);
        directions.push_back(delta * (1.0 / length));
    }
    if (lengths.size() < 2 || lengths.back() < spacing * 0.5) {
        return {};
    }
    const double total = lengths.back();
    // Interpolate the turn between vertex tangents instead of pivoting all at
    // once at each polyline vertex. Keep the guide positions and the sewing pitch.
    const bool closed = path.size() > 3 && detail::norm(path.front() - path.back()) <= 1.0;
    const P2 seam = closed ? (directions.back() + directions.front()) * 0.5 : P2{};
    std::vector<P2> tangents{closed ? seam : directions.front()};
    for (std::size_t i = 1; i < directions.size(); ++i) {
        tangents.push_back((directions[i - 1] + directions[i]) * 0.5);
    }
    tangents.push_back(closed ? seam : directions.back());

    // Hard cap protects interactive editing from huge/repeated guide paths.
    const std::size_t count = std::min<std::size_t>(
        100000, std::max<std::size_t>(2, static_cast<std::size_t>(std::ceil(total / spacing))));
    std::vector<Station> out;
    out.reserve(count);
    std::size_t segment = 1;
    for (std::size_t i = 0; i < count; ++i) {
        const double s = (static_cast<double>(i) + 0.5) * total / count;
        while (segment + 1 < lengths.size() && lengths[segment] < s) {
            ++segment;
        }
        const double span = lengths[segment] - lengths[segment - 1];
        if (span <= 1e-9) {
            continue;
        }
        const double t = std::clamp((s - lengths[segment - 1]) / span, 0.0, 1.0);
        const P2 direction = tangents[segment - 1] * (1.0 - t) + tangents[segment] * t;
        const double norm = detail::norm(direction);
        const P2 tangent = norm > 1e-9 ? direction * (1.0 / norm) : directions[segment - 1];
        out.push_back({path[segment - 1] + (path[segment] - path[segment - 1]) * t, tangent});
    }
    return out;
}

// Straight guides in a convex four-sided ribbon admit an exact terminal
// construction. Infer opposite rails, not a diameter of the polygon. This
// is deliberately conservative: curved guides, holes and ambiguous contours
// keep the general station sampler.
bool straight_ribbon_caps(const std::vector<detail::Poly>& polys, const Path& path, double spacing,
                          double minWidth, SkeletonSatinResult& result) {
    if (polys.size() != 1 || path.size() < 2) {
        return false;
    }
    const auto& ring = polys.front();
    if (ring.size() != 4 &&
        !(ring.size() == 5 && detail::norm(ring.front() - ring.back()) <= 1.0)) {
        return false;
    }
    const P2 delta = path.back() - path.front();
    const double length = detail::norm(delta);
    if (length <= 1.0) {
        return false;
    }
    const P2 u = delta * (1.0 / length);
    for (const P2 p : path) {
        if (std::abs(cross(u, p - path.front())) > 1.0 ||
            (!detail::in_region(polys, p) && detail::distance_to_polys(polys, p) > 1.0)) {
            return false;
        }
    }
    if (!detail::in_region(polys, (path.front() + path.back()) * 0.5)) {
        return false;
    }
    const double winding = cross(ring[1] - ring[0], ring[2] - ring[1]);
    if (std::abs(winding) < 1.0) {
        return false;
    }
    for (std::size_t i = 0; i < 4; ++i) {
        const P2 edge = ring[(i + 1) % 4] - ring[i];
        const P2 next = ring[(i + 2) % 4] - ring[(i + 1) % 4];
        const double turn = cross(edge, next);
        if (turn * winding <= 0.0) {
            return false;
        }
    }
    // Try both pairs of opposite sides and both directions. The rails must
    // advance along the guide and be approximately parallel to it.
    double best = -1.0;
    P2 a0{}, a1{}, b0{}, b1{};
    for (std::size_t i = 0; i < 4; ++i) {
        const P2 aa0 = ring[i], aa1 = ring[(i + 1) % 4];
        const P2 bb0 = ring[(i + 3) % 4], bb1 = ring[(i + 2) % 4];
        const double la = detail::norm(aa1 - aa0), lb = detail::norm(bb1 - bb0);
        if (la <= 1.0 || lb <= 1.0) {
            continue;
        }
        const double ca = detail::dot(aa1 - aa0, u) / la;
        const double cb = detail::dot(bb1 - bb0, u) / lb;
        if (std::min(ca, cb) < 0.94) {
            continue;
        }
        const double score = ca + cb;
        if (score > best) {
            best = score;
            a0 = aa0;
            a1 = aa1;
            b0 = bb0;
            b1 = bb1;
        }
    }
    if (best < 0.0) {
        return false;
    }
    // Réservé aux extrémités en biseau (plus de 10 degrés). Sur un quasi-rectangle, la
    // construction bord à bord ignorerait le tracé : incliner ou déplacer le guide doit
    // continuer à orienter les fils.
    const P2 rails =
        (a1 - a0) * (1.0 / detail::norm(a1 - a0)) + (b1 - b0) * (1.0 / detail::norm(b1 - b0));
    const auto obliqueness = [&](P2 cap) {
        const double size = detail::norm(cap) * detail::norm(rails);
        return size > 0.0 ? std::abs(detail::dot(cap, rails)) / size : 0.0;
    };
    constexpr double kBevelSine = 0.1736; // sin(10 degrés)
    if (std::max(obliqueness(b0 - a0), obliqueness(b1 - a1)) < kBevelSine) {
        return false;
    }
    const P2 normal{-u.y, u.x};
    if (detail::dot(b0 - a0, normal) < 0.0) {
        std::swap(a0, b0);
        std::swap(a1, b1);
    }
    const double la = detail::norm(a1 - a0), lb = detail::norm(b1 - b0);
    // Exact caps plus monotone arclength advance on both straight rails.
    // Avoid squeezing several penetrations into the same short edge.
    const double wanted = std::ceil(std::max(la, lb) / spacing);
    const double allowed = std::floor(std::min(la, lb) / std::min(100.0, spacing));
    if (wanted > 100000.0 || allowed < 1.0) {
        return false;
    }
    const auto count = static_cast<std::size_t>(std::max(1.0, std::min(wanted, allowed)));
    SkeletonSatinColumn column;
    std::vector<Vec2um> axis;
    column.crossings.reserve(count + 1);
    axis.reserve(count + 1);
    for (std::size_t i = 0; i <= count; ++i) {
        const double t = static_cast<double>(i) / count;
        const P2 a = a0 + (a1 - a0) * t;
        const P2 b = b0 + (b1 - b0) * t;
        if (detail::norm(b - a) < minWidth) {
            return false;
        }
        const auto qa = to_um(a), qb = to_um(b);
        if (!column.crossings.empty() &&
            (qa == column.crossings.back().a || qb == column.crossings.back().b)) {
            return false;
        }
        column.crossings.push_back({qa, qb});
        axis.push_back(to_um((a + b) * 0.5));
    }
    result.columns.push_back(std::move(column));
    result.axes.push_back(std::move(axis));
    result.diagnostics.pieces = 1;
    if (wanted > allowed) {
        result.diagnostics.messages.push_back(
            "satin guide : espacement terminal augmente pour limiter les penetrations rapprochees");
    }
    return true;
}

} // namespace

Result<SkeletonSatinResult> generate_guided_satin(const geometry::PathSet& curved,
                                                  const SkeletonSatinParameters& params) {
    const geometry::PathSet region = geometry::flatten_to_polygon(curved, Micrometers{50});
    const auto polygons = detail::region_polys(region);
    SkeletonSatinResult result;
    auto& diagnostics = result.diagnostics;
    if (polygons.empty()) {
        diagnostics.messages.push_back("satin guidé : contour vide");
        return result;
    }

    std::vector<Path> guidePaths;
    for (const auto& g : params.guides) {
        const Path p = clean(g.path);
        if (p.size() >= 2) {
            guidePaths.push_back(p);
        } else {
            ++diagnostics.orphan_guides;
        }
    }
    if (guidePaths.empty()) {
        auto axis = automatic_axis(region, polygons);
        if (axis.size() == 2) {
            const P2 delta = axis.back() - axis.front();
            const auto intervals =
                detail::line_intervals(polygons, axis.front(), delta * (1.0 / detail::norm(delta)));
            if (intervals.size() != 1) {
                // A straight axis in a curved band or an annulus runs through
                // empty space. Bootstrap with the contour's medial construction.
                auto seedParams = params;
                seedParams.guides.clear();
                auto seed = generate_medial_axis_satin(region, seedParams);
                if (seed && !seed->columns.empty()) {
                    seed->diagnostics.orphan_guides += diagnostics.orphan_guides;
                    seed->diagnostics.messages.push_back(
                        "satin guidé : départ sur l'axe médian ; tracez un guide pour le modifier");
                    return seed;
                }
            }
        }
        guidePaths.push_back(std::move(axis));
        diagnostics.messages.push_back("satin guidé : axe initial automatique ; tracez un guide "
                                       "courbe pour piloter les points");
    }

    const double spacing = std::max(50.0, static_cast<double>(params.spacing.value));
    const double minWidth = std::max(0.0, static_cast<double>(params.min_thread_length.value));
    if (guidePaths.size() == 1 &&
        straight_ribbon_caps(polygons, guidePaths.front(), spacing, minWidth, result)) {
        if (params.measure_coverage) {
            detail::measure_coverage(region, result);
        }
        return result;
    }
    int singles = 0;
    int intersections = 0;

    for (const auto& path : guidePaths) {
        SkeletonSatinColumn col;
        std::vector<Vec2um> axis;
        std::vector<std::pair<P2, P2>> recent;
        const auto finish = [&]() {
            if (col.crossings.size() >= 2) {
                result.columns.push_back(std::move(col));
                result.axes.push_back(std::move(axis));
            } else if (!col.crossings.empty()) {
                ++singles;
            }
            col = {};
            axis.clear();
            recent.clear();
        };

        for (const Station& s : stations(path, spacing)) {
            if (!detail::in_region(polygons, s.pos)) {
                ++diagnostics.outside_samples;
                finish();
                continue;
            }
            const P2 normal{-s.tangent.y, s.tangent.x};
            // Always select the interval containing the guide, never bridge a hole
            // or an adjacent lobe with a different interval on the same line.
            const auto chord = detail::chord_through(polygons, s.pos, normal, 0.0);
            if (!chord || chord->length() < minWidth) {
                ++diagnostics.too_short;
                finish();
                continue;
            }
            const P2 a = s.pos + normal * chord->t_lo;
            const P2 b = s.pos + normal * chord->t_hi;
            bool collision = false;
            // Check several prior stations, not just the immediately previous
            // one: a sharply turning path can fold back over an older chord.
            for (const auto& old : recent) {
                if (crosses(old.first, old.second, a, b)) {
                    collision = true;
                    break;
                }
            }
            if (collision) {
                ++intersections;
                finish();
                // The colliding station is discarded to preserve a non-crossing column.
                continue;
            }
            col.crossings.push_back({to_um(a), to_um(b)});
            axis.push_back(to_um(s.pos));
            recent.push_back({a, b});
            if (recent.size() > 12) {
                recent.erase(recent.begin());
            }
        }
        finish();
    }

    diagnostics.pieces = static_cast<int>(result.columns.size());
    if (singles) {
        diagnostics.messages.push_back("satin guidé : " + std::to_string(singles) +
                                       " bande(s) isolée(s) ignorée(s)");
    }
    if (intersections) {
        diagnostics.messages.push_back("satin guidé : " + std::to_string(intersections) +
                                       " traversée(s) croisées rejetée(s) ; adoucissez le guide");
    }
    if (result.columns.empty()) {
        diagnostics.messages.push_back("satin guidé : aucune colonne continue ; vérifiez le tracé");
    }
    if (params.measure_coverage) {
        detail::measure_coverage(region, result);
    }
    return result;
}

} // namespace openstitch::auto_satin
