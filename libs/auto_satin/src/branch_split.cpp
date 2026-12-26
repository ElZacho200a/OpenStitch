// SPDX-License-Identifier: Apache-2.0
#include "openstitch/auto_satin/branch_split.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <optional>
#include <utility>
#include <vector>

#include "geometry_detail.hpp"
#include "openstitch/auto_satin/auto_satin.hpp"
#include "openstitch/auto_satin/skeleton_satin.hpp"
#include "openstitch/geometry/boolean.hpp"
#include "openstitch/geometry/cut.hpp"

namespace openstitch::auto_satin {

namespace {

using detail::P2;

constexpr double kMinPiece = 5.0e5; // µm² : une branche plus petite ne fait pas une colonne

P2 to_p2(Vec2um v) {
    return {static_cast<double>(v.x.value), static_cast<double>(v.y.value)};
}

Vec2um to_um(P2 p) {
    return {Micrometers{static_cast<std::int32_t>(std::lround(p.x))},
            Micrometers{static_cast<std::int32_t>(std::lround(p.y))}};
}

// Départ d'une branche : direction en quittant la jonction, et coupe au bord du tronc.
struct Branch {
    P2 direction{};
    P2 at{};
    double reach{0.0};
};

std::optional<Branch> leave(const SkeletonEdge& edge, bool from_start, double junction_radius) {
    std::vector<Vec2um> line = edge.centerline;
    std::vector<double> radii = edge.local_radii_um;
    if (!from_start) {
        std::reverse(line.begin(), line.end());
        std::reverse(radii.begin(), radii.end());
    }
    const P2 origin = to_p2(line.front());
    double walked = 0.0;
    for (std::size_t i = 1; i < line.size() && i < radii.size(); ++i) {
        const P2 a = to_p2(line[i - 1]);
        const P2 b = to_p2(line[i]);
        walked += norm(b - a);
        if (walked < junction_radius) {
            continue;
        }
        if (edge.length_um - walked < radii[i]) {
            return std::nullopt; // branche avalée par la jonction
        }
        const P2 away = b - origin;
        const double length = norm(away);
        if (length < 1.0) {
            return std::nullopt;
        }
        return Branch{away * (1.0 / length), b, 1.5 * radii[i] + 200.0};
    }
    return std::nullopt;
}

} // namespace

std::vector<geometry::PathSet> split_branches(const geometry::PathSet& region) {
    std::vector<geometry::PathSet> pieces{region};
    const auto analysis = analyze_region(region, stable_skeleton_analysis());
    if (!analysis) {
        return pieces;
    }
    const auto& graph = analysis->debug.graph;
    for (const auto& node : graph.nodes) {
        std::vector<Branch> branches;
        for (const auto& edge : graph.edges) {
            for (const bool start : {true, false}) {
                if ((start ? edge.from : edge.to) == node.id) {
                    if (auto branch = leave(edge, start, node.local_radius_um)) {
                        branches.push_back(*branch);
                    }
                }
            }
        }
        if (branches.size() < 3) {
            continue;
        }
        std::pair<std::size_t, std::size_t> trunk{0, 1};
        double straightest = 1.0;
        for (std::size_t i = 0; i < branches.size(); ++i) {
            for (std::size_t j = i + 1; j < branches.size(); ++j) {
                const double c = dot(branches[i].direction, branches[j].direction);
                if (c < straightest) {
                    straightest = c;
                    trunk = {i, j};
                }
            }
        }
        for (std::size_t i = 0; i < branches.size(); ++i) {
            if (i == trunk.first || i == trunk.second) {
                continue;
            }
            const Branch& b = branches[i];
            const P2 across{-b.direction.y * 50.0, b.direction.x * 50.0};
            std::vector<geometry::PathSet> next;
            for (const auto& piece : pieces) {
                auto cut = geometry::cut_path_set_bounded(piece, to_um(b.at - across),
                                                          to_um(b.at + across), b.reach);
                const bool usable =
                    cut && std::all_of(cut->begin(), cut->end(), [](const geometry::PathSet& p) {
                        return geometry::path_set_area_um2(p) >= kMinPiece;
                    });
                if (usable) {
                    std::move(cut->begin(), cut->end(), std::back_inserter(next));
                } else {
                    next.push_back(piece);
                }
            }
            pieces = std::move(next);
        }
    }
    return pieces;
}

} // namespace openstitch::auto_satin