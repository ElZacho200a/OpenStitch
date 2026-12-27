// SPDX-License-Identifier: Apache-2.0
#include "openstitch/auto_satin/axis_guide.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

#include "chord.hpp"
#include "geometry_detail.hpp"
#include "openstitch/auto_satin/auto_satin.hpp"
#include "openstitch/auto_satin/skeleton_satin.hpp"
#include "openstitch/geometry/polyline.hpp"

namespace openstitch::auto_satin {

namespace {

using detail::P2;
using detail::to_p2;

constexpr double kStep = 200.0; // µm entre deux points de l'axe

struct Reach {
    std::vector<double> length;                      // plus court chemin depuis le départ
    std::vector<std::optional<std::size_t>> through; // dernière arête empruntée
};

std::size_t index_of(const SkeletonGraph& graph, std::uint32_t id) {
    const auto it = std::find_if(graph.nodes.begin(), graph.nodes.end(),
                                 [&](const SkeletonNode& n) { return n.id == id; });
    return static_cast<std::size_t>(it - graph.nodes.begin());
}

// Bellman-Ford : quelques dizaines d'arêtes, et l'ordre des arêtes départage les égalités.
Reach reach_from(const SkeletonGraph& graph, std::size_t start) {
    Reach out{std::vector<double>(graph.nodes.size(), std::numeric_limits<double>::infinity()),
              std::vector<std::optional<std::size_t>>(graph.nodes.size())};
    out.length[start] = 0.0;
    for (bool changed = true; changed;) {
        changed = false;
        for (std::size_t e = 0; e < graph.edges.size(); ++e) {
            const auto& edge = graph.edges[e];
            const std::size_t a = index_of(graph, edge.from);
            const std::size_t b = index_of(graph, edge.to);
            for (const auto& [from, to] : {std::pair{a, b}, std::pair{b, a}}) {
                if (out.length[from] + edge.length_um < out.length[to] - 1e-6) {
                    out.length[to] = out.length[from] + edge.length_um;
                    out.through[to] = e;
                    changed = true;
                }
            }
        }
    }
    return out;
}

std::size_t farthest(const Reach& reach) {
    std::size_t best = 0;
    double length = -1.0;
    for (std::size_t i = 0; i < reach.length.size(); ++i) {
        if (std::isfinite(reach.length[i]) && reach.length[i] > length) {
            length = reach.length[i];
            best = i;
        }
    }
    return best;
}

struct Axis {
    std::vector<P2> points;
    std::vector<double> radii;
};

// Plus long chemin du squelette.
Axis longest_path(const SkeletonGraph& graph) {
    const auto longest_edge =
        std::max_element(graph.edges.begin(), graph.edges.end(),
                         [](const auto& a, const auto& b) { return a.length_um < b.length_um; });
    const std::size_t end = farthest(reach_from(graph, index_of(graph, longest_edge->from)));
    const Reach reach = reach_from(graph, end);
    Axis axis;
    for (std::size_t node = farthest(reach); reach.through[node];) {
        const auto& edge = graph.edges[*reach.through[node]];
        std::vector<Vec2um> line = edge.centerline;
        std::vector<double> radii = edge.local_radii_um;
        radii.resize(line.size(), radii.empty() ? 0.0 : radii.back());
        const bool forward = index_of(graph, edge.from) == node;
        if (!forward) {
            std::reverse(line.begin(), line.end());
            std::reverse(radii.begin(), radii.end());
        }
        for (std::size_t i = 0; i < line.size(); ++i) {
            axis.points.push_back(to_p2(line[i]));
            axis.radii.push_back(radii[i]);
        }
        node = index_of(graph, forward ? edge.to : edge.from);
    }
    return axis;
}

// Points tous les `kStep`, avec le rayon local.
Axis resample(const Axis& in) {
    Axis out;
    double left = 0.0;
    for (std::size_t i = 1; i < in.points.size(); ++i) {
        const P2 d = in.points[i] - in.points[i - 1];
        const double length = detail::norm(d);
        for (; left <= length && length > 0.0; left += kStep) {
            const double t = left / length;
            out.points.push_back(in.points[i - 1] + d * t);
            out.radii.push_back(in.radii[i - 1] + (in.radii[i] - in.radii[i - 1]) * t);
        }
        left -= length;
    }
    return out;
}

// Prolonge l'axe tout droit jusqu'au bord.
void extend(std::vector<P2>& axis, const std::vector<detail::Poly>& polys, std::size_t back) {
    const P2 tip = axis.back();
    const P2 d = tip - axis[axis.size() - 1 - std::min(back, axis.size() - 1)];
    const double length = detail::norm(d);
    if (length < 1.0) {
        return;
    }
    const P2 u = d * (1.0 / length);
    if (const auto chord = detail::chord_through(polys, tip, u, 0.0); chord && chord->t_hi > 1.0) {
        axis.push_back(tip + u * chord->t_hi);
    }
}

} // namespace

std::vector<DirectionalBar> axis_bars(const geometry::PathSet& curved, double smoothing) {
    const auto region = geometry::flatten_to_polygon(curved, Micrometers{50});
    const auto analysis = analyze_region(region, stable_skeleton_analysis());
    if (!analysis || analysis->debug.graph.edges.empty()) {
        return {};
    }
    const Axis raw = resample(longest_path(analysis->debug.graph));
    const std::size_t n = raw.points.size();
    if (n < 4) {
        return {};
    }
    double radius = 0.0;
    for (const double value : raw.radii) {
        radius += value / static_cast<double>(n);
    }
    const auto span = static_cast<std::ptrdiff_t>(
        std::clamp(2.0 * radius * smoothing / kStep, 1.0, static_cast<double>(n) / 2.0));
    // Moyenne en cloche ; au-delà d'un bout, le point symétrique par rapport à ce bout, pour que
    // l'axe ne raccourcisse pas.
    const auto at = [&](std::ptrdiff_t i) {
        const auto last = static_cast<std::ptrdiff_t>(n) - 1;
        const auto p = [&](std::ptrdiff_t k) {
            return raw.points[static_cast<std::size_t>(std::clamp<std::ptrdiff_t>(k, 0, last))];
        };
        return i < 0 ? p(0) * 2.0 - p(-i) : i > last ? p(last) * 2.0 - p(2 * last - i) : p(i);
    };
    std::vector<P2> axis;
    for (std::ptrdiff_t i = 0; i < static_cast<std::ptrdiff_t>(n); ++i) {
        P2 sum{};
        double weight = 0.0;
        for (std::ptrdiff_t k = -span; k <= span; ++k) {
            const double x = static_cast<double>(k) / static_cast<double>(span + 1);
            const double w = (1.0 - x * x) * (1.0 - x * x);
            sum = sum + at(i + k) * w;
            weight += w;
        }
        axis.push_back(sum * (1.0 / weight));
    }
    const auto polys = detail::region_polys(region);
    const auto back = static_cast<std::size_t>(std::max(1.0, radius / kStep));
    extend(axis, polys, back);
    std::reverse(axis.begin(), axis.end());
    extend(axis, polys, back);
    // Un barreau par demi-largeur ; celui qui croiserait le précédent (virage serré) est sauté.
    const auto stride = static_cast<std::size_t>(std::max(5.0, radius / kStep));
    std::vector<DirectionalBar> out;
    for (std::size_t i = stride / 2 + 1; i + 1 < axis.size(); i += stride) {
        const P2 along = axis[i + 1] - axis[i - 1];
        const double length = detail::norm(along);
        if (length < 1.0) {
            continue;
        }
        const P2 normal{-along.y / length, along.x / length};
        const auto chord = detail::chord_through(polys, axis[i], normal, 0.0);
        if (!chord) {
            continue;
        }
        const P2 a = axis[i] + normal * chord->t_lo;
        const P2 b = axis[i] + normal * chord->t_hi;
        const bool ahead = out.empty() || (detail::dot(a - to_p2(out.back().a), along) > 0.0 &&
                                           detail::dot(b - to_p2(out.back().b), along) > 0.0);
        if (ahead) {
            out.push_back({to_um(a), to_um(b)});
        }
    }
    return out;
}

} // namespace openstitch::auto_satin
