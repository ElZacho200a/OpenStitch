// SPDX-License-Identifier: Apache-2.0
#include "openstitch/auto_satin/branch_split.hpp"

#include <algorithm>
#include <cstddef>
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
using detail::to_p2;

constexpr double kMinPiece = 5.0e5; // µm² : une branche plus petite ne fait pas une colonne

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

std::vector<Branch> branches_at(const SkeletonGraph& graph, const SkeletonNode& node) {
    std::vector<Branch> out;
    const auto add = [&](const SkeletonEdge& edge, bool from_start) {
        if (const auto branch = leave(edge, from_start, node.local_radius_um)) {
            out.push_back(*branch);
        }
    };
    for (const auto& edge : graph.edges) {
        if (edge.from == node.id) {
            add(edge, true);
        }
        if (edge.to == node.id) {
            add(edge, false);
        }
    }
    return out;
}

// Retire le tronc : les deux branches les plus alignées, qui se cousent d'un seul tenant.
void drop_trunk(std::vector<Branch>& branches) {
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
    branches.erase(branches.begin() + static_cast<std::ptrdiff_t>(trunk.second));
    branches.erase(branches.begin() + static_cast<std::ptrdiff_t>(trunk.first));
}

// Coupe chaque morceau au pied de la branche ; intact si un bout serait trop petit.
std::vector<geometry::PathSet> cut_at(const Branch& branch,
                                      const std::vector<geometry::PathSet>& pieces) {
    const P2 across{-branch.direction.y * 50.0, branch.direction.x * 50.0};
    const auto large = [](const geometry::PathSet& p) {
        return geometry::path_set_area_um2(p) >= kMinPiece;
    };
    std::vector<geometry::PathSet> out;
    for (const auto& piece : pieces) {
        auto cut = geometry::cut_path_set_bounded(piece, to_um(branch.at - across),
                                                  to_um(branch.at + across), branch.reach);
        if (cut && std::all_of(cut->begin(), cut->end(), large)) {
            std::move(cut->begin(), cut->end(), std::back_inserter(out));
        } else {
            out.push_back(piece);
        }
    }
    return out;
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
        auto branches = branches_at(graph, node);
        if (branches.size() < 3) {
            continue;
        }
        drop_trunk(branches);
        for (const auto& branch : branches) {
            pieces = cut_at(branch, pieces);
        }
    }
    return pieces;
}

} // namespace openstitch::auto_satin
