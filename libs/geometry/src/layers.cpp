// SPDX-License-Identifier: Apache-2.0
#include "openstitch/geometry/layers.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>

#include "openstitch/geometry/boolean.hpp"
#include "openstitch/geometry/offset.hpp"

namespace openstitch::geometry {
namespace {

struct Box {
    std::int64_t min_x{std::numeric_limits<std::int64_t>::max()};
    std::int64_t min_y{std::numeric_limits<std::int64_t>::max()};
    std::int64_t max_x{std::numeric_limits<std::int64_t>::min()};
    std::int64_t max_y{std::numeric_limits<std::int64_t>::min()};

    void add(std::int64_t x, std::int64_t y) {
        min_x = std::min(min_x, x);
        min_y = std::min(min_y, y);
        max_x = std::max(max_x, x);
        max_y = std::max(max_y, y);
    }
    [[nodiscard]] bool empty() const { return min_x > max_x; }
    [[nodiscard]] bool overlaps(const Box& o) const {
        return !empty() && !o.empty() && min_x <= o.max_x && o.min_x <= max_x && min_y <= o.max_y &&
               o.min_y <= max_y;
    }
    void merge(const Box& o) {
        if (!o.empty()) {
            add(o.min_x, o.min_y);
            add(o.max_x, o.max_y);
        }
    }
};

// Boîte conservatrice : une courbe de Bézier reste dans l'enveloppe de ses points de contrôle
// (sommets et extrémités des tangentes).
Box box_of(const Path& path) {
    Box b;
    for (const auto& n : path.nodes) {
        const std::int64_t x = n.pos.x.value;
        const std::int64_t y = n.pos.y.value;
        b.add(x, y);
        if (n.tan_in) {
            b.add(x + n.tan_in->x.value, y + n.tan_in->y.value);
        }
        if (n.tan_out) {
            b.add(x + n.tan_out->x.value, y + n.tan_out->y.value);
        }
    }
    return b;
}

Box box_of(const PathSet& set) {
    return box_of(set.outer); // les trous sont à l'intérieur de l'extérieur
}

// Largeur sous laquelle une partie visible n'est qu'un écart d'arrondi entre deux bords communs.
constexpr Micrometers kSliverWidth{100};

// Garde de `piece` (calque découpé avec recouvrement) ce qui touche une partie réellement visible
// de `layer`. Sans cela, un calque caché dont le bord suit celui du dessus laisse tout du long un
// liseré de la largeur du recouvrement, cousu dans la mauvaise couleur.
Result<std::vector<PathSet>> keep_near_visible(const PathSet& layer, std::vector<PathSet> piece,
                                               const std::vector<PathSet>& above,
                                               Micrometers overlap) {
    auto seen = difference_polygons({layer}, above);
    if (!seen) {
        return std::unexpected(seen.error());
    }
    const Micrometers half{kSliverWidth.value / 2};
    std::vector<PathSet> reach;
    for (const auto& part : *seen) {
        auto core = inset_path_set(part, half);
        if (!core) {
            return std::unexpected(core.error());
        }
        for (const auto& c : *core) {
            auto grown =
                inset_path_set(c, Micrometers{-(half.value + overlap.value + kSliverWidth.value)});
            if (!grown) {
                return std::unexpected(grown.error());
            }
            reach.insert(reach.end(), grown->begin(), grown->end());
        }
    }
    if (reach.empty()) {
        return std::vector<PathSet>{};
    }
    auto merged = union_polygons(reach);
    if (!merged) {
        return std::unexpected(merged.error());
    }
    return intersect_polygons(piece, *merged);
}

} // namespace

Result<std::vector<std::vector<PathSet>>> flatten_layers(const std::vector<PathSet>& layers,
                                                         const LayerFlattenOptions& options) {
    std::vector<std::vector<PathSet>> visible(layers.size());
    // Union (érodée de `overlap`) des calques déjà traités, c'est-à-dire de tout ce qui est
    // au-dessus du calque courant ; parcours du haut vers le bas.
    std::vector<PathSet> covered;
    std::vector<PathSet> above; // les mêmes, bord exact ; seulement utile avec un recouvrement
    Box coveredBox;
    for (std::size_t k = layers.size(); k-- > 0;) {
        const PathSet& layer = layers[k];
        const Box box = box_of(layer);
        if (box.overlaps(coveredBox)) {
            auto cut = difference_polygons({layer}, covered);
            if (!cut) {
                return std::unexpected(cut.error());
            }
            if (options.overlap.value > 0) {
                cut = keep_near_visible(layer, std::move(*cut), above, options.overlap);
                if (!cut) {
                    return std::unexpected(cut.error());
                }
            }
            visible[k] = std::move(*cut);
        } else {
            visible[k] = {layer};
        }
        if (options.min_area_um2 > 0.0) {
            std::erase_if(visible[k], [&](const PathSet& s) {
                return path_set_area_um2(s) < options.min_area_um2;
            });
        }

        std::vector<PathSet> cover;
        if (options.overlap.value > 0) {
            auto shrunk = inset_path_set(layer, options.overlap);
            if (!shrunk) {
                return std::unexpected(shrunk.error());
            }
            cover = std::move(*shrunk);
            above.push_back(layer);
            auto merged = union_polygons(above);
            if (!merged) {
                return std::unexpected(merged.error());
            }
            above = std::move(*merged);
        } else {
            cover = {layer};
        }
        if (cover.empty()) {
            continue;
        }
        if (covered.empty()) {
            covered = std::move(cover);
        } else {
            covered.insert(covered.end(), cover.begin(), cover.end());
            auto merged = union_polygons(covered);
            if (!merged) {
                return std::unexpected(merged.error());
            }
            covered = std::move(*merged);
        }
        coveredBox.merge(box);
    }
    return visible;
}

} // namespace openstitch::geometry
