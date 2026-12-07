// SPDX-License-Identifier: Apache-2.0
#include "openstitch/autodigitize/fill_angle.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>

#include "openstitch/geometry/boolean.hpp"
#include "openstitch/geometry/moments.hpp"
#include "openstitch/geometry/offset.hpp"

namespace openstitch::autodigitize {

namespace {

// Écart sous lequel deux contours voisins se lisent comme une seule surface.
constexpr std::int32_t kTouchGapUm = 500;

double normalized(double a) {
    a = std::fmod(a, std::numbers::pi);
    return a < 0.0 ? a + std::numbers::pi : a;
}

// Écart entre deux orientations de rangées, modulo pi (dans [0, pi/2]).
double orientation_gap(double a, double b) {
    const double d = std::fmod(std::abs(a - b), std::numbers::pi);
    return std::min(d, std::numbers::pi - d);
}

struct Box {
    std::int64_t min_x{std::numeric_limits<std::int64_t>::max()};
    std::int64_t min_y{std::numeric_limits<std::int64_t>::max()};
    std::int64_t max_x{std::numeric_limits<std::int64_t>::min()};
    std::int64_t max_y{std::numeric_limits<std::int64_t>::min()};
};

// Boîte des nœuds et de leurs poignées : un sur-ensemble de la courbe, suffisant pour écarter.
Box box_of(const std::vector<geometry::PathSet>& sets) {
    Box box;
    const auto add = [&](Vec2um p) {
        box.min_x = std::min<std::int64_t>(box.min_x, p.x.value);
        box.min_y = std::min<std::int64_t>(box.min_y, p.y.value);
        box.max_x = std::max<std::int64_t>(box.max_x, p.x.value);
        box.max_y = std::max<std::int64_t>(box.max_y, p.y.value);
    };
    for (const auto& set : sets) {
        for (const auto& node : set.outer.nodes) {
            add(node.pos);
            if (node.tan_in) {
                add(node.pos + *node.tan_in);
            }
            if (node.tan_out) {
                add(node.pos + *node.tan_out);
            }
        }
    }
    return box;
}

bool boxes_near(const Box& a, const Box& b) {
    return a.min_x <= b.max_x + kTouchGapUm && b.min_x <= a.max_x + kTouchGapUm &&
           a.min_y <= b.max_y + kTouchGapUm && b.min_y <= a.max_y + kTouchGapUm;
}

double natural_angle(const std::vector<geometry::PathSet>& shape, const AutoOptions& options) {
    const auto axis = geometry::principal_axis(shape);
    return normalized(axis && axis->anisotropy >= options.fill_isotropy_ratio
                          ? axis->angle.radians
                          : options.isotropic_fill_angle.radians);
}

} // namespace

double separate_fill_angle(double natural, const std::vector<double>& placed,
                           const AutoOptions& options) {
    const double gap = options.min_neighbor_fill_angle_gap.radians;
    const double step = std::max(1e-3, options.fill_angle_search_step.radians);
    const int maxK = static_cast<int>(std::ceil(std::numbers::pi / 2.0 / step));
    const auto minGap = [&](double a) {
        double m = std::numbers::pi;
        for (const double p : placed) {
            m = std::min(m, orientation_gap(a, p));
        }
        return m;
    };
    // Candidats du plus proche au plus éloigné de l'angle naturel (+pas avant -pas) ; le premier
    // qui respecte l'écart gagne, sinon celui qui maximise l'écart minimal.
    double best = normalized(natural);
    double bestGap = -1.0;
    for (int i = 0; i <= 2 * maxK; ++i) {
        const int m = (i + 1) / 2 * (i % 2 == 1 ? 1 : -1);
        const double cand = normalized(natural + m * step);
        const double g = minGap(cand);
        if (g >= gap - 1e-9) {
            return cand;
        }
        if (g > bestGap + 1e-12) {
            bestGap = g;
            best = cand;
        }
    }
    return best;
}

bool shapes_touch(const std::vector<geometry::PathSet>& a,
                  const std::vector<geometry::PathSet>& b) {
    if (a.empty() || b.empty() || !boxes_near(box_of(a), box_of(b))) {
        return false;
    }
    std::vector<geometry::PathSet> grown;
    for (const auto& set : a) {
        auto out = geometry::inset_path_set(set, Micrometers{-kTouchGapUm});
        if (out && !out->empty()) {
            grown.insert(grown.end(), out->begin(), out->end());
        } else {
            grown.push_back(set);
        }
    }
    const auto common = geometry::intersect_polygons(grown, b);
    return common && !common->empty();
}

std::vector<std::pair<ObjectId, Angle>> plan_fill_angles(const document::Project& project,
                                                         const std::vector<ObjectId>& targets,
                                                         const AutoOptions& options) {
    struct Item {
        ObjectId id;
        const document::VectorObject* shape;
        double area;
    };
    std::vector<Item> items;
    for (const ObjectId id : targets) {
        const auto* emb = project.findEmbroidery(id);
        const auto* shape = emb ? project.findObject(emb->source_vector) : nullptr;
        if (shape == nullptr || shape->paths.empty()) {
            continue;
        }
        const auto axis = geometry::principal_axis(shape->paths);
        items.push_back({id, shape, axis ? axis->area_um2 : 0.0});
    }
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
        return a.area != b.area ? a.area > b.area : a.id.value < b.id.value;
    });

    // Orientations déjà fixées : les tatamis visibles hors du lot.
    std::vector<std::pair<const document::VectorObject*, double>> placed;
    for (const auto& other : project.embroidery_objects) {
        const auto* tatami = std::get_if<document::TatamiParams>(&other.params);
        if (tatami == nullptr || !other.visible ||
            std::find(targets.begin(), targets.end(), other.id) != targets.end()) {
            continue;
        }
        if (const auto* shape = project.findObject(other.source_vector)) {
            placed.emplace_back(shape, normalized(tatami->angle.radians));
        }
    }

    std::vector<std::pair<ObjectId, Angle>> out;
    for (const Item& item : items) {
        std::vector<double> neighbours;
        for (const auto& [shape, angle] : placed) {
            if (shape->id != item.shape->id && shapes_touch(item.shape->paths, shape->paths)) {
                neighbours.push_back(angle);
            }
        }
        const double angle =
            separate_fill_angle(natural_angle(item.shape->paths, options), neighbours, options);
        placed.emplace_back(item.shape, angle);
        out.emplace_back(item.id, Angle{angle});
    }
    return out;
}

Angle fill_angle_for(const document::Project& project, const std::vector<geometry::PathSet>& shape,
                     ObjectId shape_id, const AutoOptions& options) {
    std::vector<double> neighbours;
    for (const auto& other : project.embroidery_objects) {
        const auto* tatami = std::get_if<document::TatamiParams>(&other.params);
        if (tatami == nullptr || !other.visible || other.source_vector == shape_id) {
            continue;
        }
        const auto* neighbour = project.findObject(other.source_vector);
        if (neighbour != nullptr && shapes_touch(shape, neighbour->paths)) {
            neighbours.push_back(normalized(tatami->angle.radians));
        }
    }
    return Angle{separate_fill_angle(natural_angle(shape, options), neighbours, options)};
}

} // namespace openstitch::autodigitize
