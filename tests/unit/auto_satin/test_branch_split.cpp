// SPDX-License-Identifier: Apache-2.0
// Decoupe d'une forme ramifiee a ses jonctions.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

#include "openstitch/auto_satin/branch_split.hpp"
#include "openstitch/geometry/boolean.hpp"

using namespace openstitch;
namespace as = openstitch::auto_satin;

namespace {

geometry::PathSet polygon(const std::vector<std::pair<std::int32_t, std::int32_t>>& points) {
    geometry::PathSet set;
    set.outer.closed = true;
    for (const auto& [x, y] : points) {
        set.outer.nodes.push_back({{Micrometers{x}, Micrometers{y}}});
    }
    return set;
}

// Barre de 20 x 2 mm, jambe de 2 x 10 mm au milieu.
const auto kTee = polygon({{0, 10000},
                           {9000, 10000},
                           {9000, 0},
                           {11000, 0},
                           {11000, 10000},
                           {20000, 10000},
                           {20000, 12000},
                           {0, 12000}});

} // namespace

TEST_CASE("decoupe : la jambe d'un T se detache, la barre reste entiere", "[branch_split]") {
    auto pieces = as::split_branches(kTee);
    REQUIRE(pieces.size() == 2);
    std::sort(pieces.begin(), pieces.end(), [](const auto& a, const auto& b) {
        return geometry::path_set_area_um2(a) > geometry::path_set_area_um2(b);
    });
    const auto [left, right] =
        std::minmax_element(pieces[0].outer.nodes.begin(), pieces[0].outer.nodes.end(),
                            [](const auto& a, const auto& b) { return a.pos.x < b.pos.x; });
    CHECK(left->pos.x.value == 0);
    CHECK(right->pos.x.value == 20000);
    const double total =
        geometry::path_set_area_um2(pieces[0]) + geometry::path_set_area_um2(pieces[1]);
    const double lost = geometry::path_set_area_um2(kTee) - total;
    CHECK(lost > 0.0);
    CHECK(lost < 0.1e6); // coupe de 20 um sur 2 mm
    CHECK(as::split_branches(kTee) == as::split_branches(kTee));
}

TEST_CASE("decoupe : une bande sans jonction ne change pas", "[branch_split]") {
    const auto band = polygon({{0, 0}, {20000, 0}, {20000, 3000}, {0, 3000}});
    CHECK(as::split_branches(band) == std::vector<geometry::PathSet>{band});
}
