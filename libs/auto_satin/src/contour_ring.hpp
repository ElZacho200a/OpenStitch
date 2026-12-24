// SPDX-License-Identifier: Apache-2.0
#pragma once

// Contour fermé parcouru par abscisse curviligne, partagé par le satin directionnel et
// l'appariement des bords. En-tête interne.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

#include "openstitch/core/units.hpp"
#include "openstitch/geometry/path.hpp"

namespace openstitch::auto_satin::detail {

inline constexpr double kOnEdgeUm = 100.0; // à moins de 0,1 mm du bord : sur le bord

inline std::int32_t round_um(double v) {
    constexpr double kMax = static_cast<double>(std::numeric_limits<std::int32_t>::max());
    constexpr double kMin = static_cast<double>(std::numeric_limits<std::int32_t>::min());
    return static_cast<std::int32_t>(std::lround(std::clamp(v, kMin, kMax)));
}

// Contour extérieur aplati, parcouru dans le sens trigonométrique (déterminisme), avec ses
// abscisses curvilignes cumulées (`cumulative[i]` = longueur jusqu'au sommet i ; le dernier
// élément est le périmètre, fermeture comprise).
struct Ring {
    std::vector<Vec2um> pts;
    std::vector<double> cumulative;
    [[nodiscard]] double perimeter() const { return cumulative.back(); }

    [[nodiscard]] Vec2um at(double s) const {
        const double p = perimeter();
        s = std::fmod(s, p);
        if (s < 0.0) {
            s += p;
        }
        const auto it = std::upper_bound(cumulative.begin(), cumulative.end(), s);
        const std::size_t i = std::min<std::size_t>(
            static_cast<std::size_t>(std::max<std::ptrdiff_t>(it - cumulative.begin() - 1, 0)),
            pts.size() - 1);
        const Vec2um a = pts[i];
        const Vec2um b = pts[(i + 1) % pts.size()];
        const double len = cumulative[i + 1] - cumulative[i];
        const double t = len > 0.0 ? (s - cumulative[i]) / len : 0.0;
        return Vec2um{Micrometers{round_um(a.x.value + t * (b.x.value - a.x.value))},
                      Micrometers{round_um(a.y.value + t * (b.y.value - a.y.value))}};
    }

    // Abscisse du point du contour le plus proche de `p`, et sa distance.
    [[nodiscard]] std::pair<double, double> project(Vec2um p) const {
        double bestS = 0.0;
        double bestD = std::numeric_limits<double>::infinity();
        for (std::size_t i = 0; i < pts.size(); ++i) {
            const Vec2um a = pts[i];
            const Vec2um b = pts[(i + 1) % pts.size()];
            const double dx = static_cast<double>(b.x.value) - a.x.value;
            const double dy = static_cast<double>(b.y.value) - a.y.value;
            const double len2 = dx * dx + dy * dy;
            double t = len2 > 0.0 ? ((static_cast<double>(p.x.value) - a.x.value) * dx +
                                     (static_cast<double>(p.y.value) - a.y.value) * dy) /
                                        len2
                                  : 0.0;
            t = std::clamp(t, 0.0, 1.0);
            const double qx = a.x.value + t * dx;
            const double qy = a.y.value + t * dy;
            const double d = std::hypot(p.x.value - qx, p.y.value - qy);
            if (d < bestD) {
                bestD = d;
                bestS = cumulative[i] + t * std::sqrt(len2);
            }
        }
        return {bestS, bestD};
    }

    [[nodiscard]] bool contains(double x, double y) const {
        bool in = false;
        const std::size_t n = pts.size();
        for (std::size_t i = 0, j = n - 1; i < n; j = i++) {
            const double xi = pts[i].x.value, yi = pts[i].y.value;
            const double xj = pts[j].x.value, yj = pts[j].y.value;
            if ((yi > y) != (yj > y) && x < (xj - xi) * (y - yi) / (yj - yi) + xi) {
                in = !in;
            }
        }
        return in;
    }
};

inline std::optional<Ring> make_ring(const geometry::Path& outer) {
    Ring ring;
    for (const auto& node : outer.nodes) {
        if (ring.pts.empty() || ring.pts.back() != node.pos) {
            ring.pts.push_back(node.pos);
        }
    }
    if (ring.pts.size() >= 2 && ring.pts.front() == ring.pts.back()) {
        ring.pts.pop_back();
    }
    if (ring.pts.size() < 3) {
        return std::nullopt;
    }
    double area = 0.0;
    for (std::size_t i = 0; i < ring.pts.size(); ++i) {
        const Vec2um a = ring.pts[i];
        const Vec2um b = ring.pts[(i + 1) % ring.pts.size()];
        area +=
            static_cast<double>(a.x.value) * b.y.value - static_cast<double>(b.x.value) * a.y.value;
    }
    if (area < 0.0) {
        std::reverse(ring.pts.begin(), ring.pts.end());
    }
    ring.cumulative.assign(1, 0.0);
    for (std::size_t i = 0; i < ring.pts.size(); ++i) {
        const Vec2um a = ring.pts[i];
        const Vec2um b = ring.pts[(i + 1) % ring.pts.size()];
        ring.cumulative.push_back(ring.cumulative.back() +
                                  std::hypot(static_cast<double>(b.x.value) - a.x.value,
                                             static_cast<double>(b.y.value) - a.y.value));
    }
    if (ring.perimeter() <= 0.0) {
        return std::nullopt;
    }
    return ring;
}

inline double length_um(Vec2um a, Vec2um b) {
    return std::hypot(static_cast<double>(b.x.value) - a.x.value,
                      static_cast<double>(b.y.value) - a.y.value);
}

// Morceaux du fil a-b restés dans la forme (abscisses relatives 0..1, dans l'ordre). Frôler le
// bord à moins de `kOnEdgeUm` (escalier de pixels d'un contour segmenté) n'est pas en sortir.
inline std::vector<std::pair<double, double>> inside_parts(const Ring& ring, Vec2um a, Vec2um b) {
    const double rx = static_cast<double>(b.x.value) - a.x.value;
    const double ry = static_cast<double>(b.y.value) - a.y.value;
    std::vector<double> cuts{0.0, 1.0};
    for (std::size_t i = 0; i < ring.pts.size(); ++i) {
        const Vec2um p = ring.pts[i];
        const Vec2um q = ring.pts[(i + 1) % ring.pts.size()];
        const double sx = static_cast<double>(q.x.value) - p.x.value;
        const double sy = static_cast<double>(q.y.value) - p.y.value;
        const double den = rx * sy - ry * sx;
        if (std::abs(den) < 1e-9) {
            continue;
        }
        const double wx = static_cast<double>(p.x.value) - a.x.value;
        const double wy = static_cast<double>(p.y.value) - a.y.value;
        const double t = (wx * sy - wy * sx) / den; // le long du fil
        const double u = (wx * ry - wy * rx) / den; // le long du segment de contour
        if (u >= 0.0 && u <= 1.0 && t > 0.0 && t < 1.0) {
            cuts.push_back(t);
        }
    }
    // total-order-ok: abscisses scalaires
    std::sort(cuts.begin(), cuts.end());
    std::vector<std::pair<double, double>> parts;
    for (std::size_t i = 0; i + 1 < cuts.size(); ++i) {
        const double mid = 0.5 * (cuts[i] + cuts[i + 1]);
        const double x = a.x.value + mid * rx;
        const double y = a.y.value + mid * ry;
        const Vec2um at{Micrometers{round_um(x)}, Micrometers{round_um(y)}};
        if (!ring.contains(x, y) && ring.project(at).second > kOnEdgeUm) {
            continue;
        }
        if (!parts.empty() && parts.back().second == cuts[i]) {
            parts.back().second = cuts[i + 1];
        } else {
            parts.emplace_back(cuts[i], cuts[i + 1]);
        }
    }
    return parts;
}

// Le fil sort-il franchement de la forme entre ses extrémités ?
inline bool leaves_ring(const Ring& ring, Vec2um a, Vec2um b) {
    if (length_um(a, b) <= 2.0 * kOnEdgeUm) {
        return false;
    }
    const auto parts = inside_parts(ring, a, b);
    return parts.size() != 1 || parts.front() != std::pair{0.0, 1.0};
}

// Plus long morceau du fil a-b resté dans la forme : un fil qui survole un creux s'arrête à son
// bord. Absent si aucun morceau n'est dans la forme.
inline std::optional<std::pair<Vec2um, Vec2um>> longest_inside(const Ring& ring, Vec2um a,
                                                               Vec2um b) {
    const auto parts = inside_parts(ring, a, b);
    if (parts.empty()) {
        return std::nullopt;
    }
    const auto best =
        *std::max_element(parts.begin(), parts.end(), [](const auto& l, const auto& r) {
            return l.second - l.first < r.second - r.first;
        });
    const auto at = [&](double t) {
        return Vec2um{
            Micrometers{round_um(a.x.value + t * (static_cast<double>(b.x.value) - a.x.value))},
            Micrometers{round_um(a.y.value + t * (static_cast<double>(b.y.value) - a.y.value))}};
    };
    return std::pair{at(best.first), at(best.second)};
}

} // namespace openstitch::auto_satin::detail
