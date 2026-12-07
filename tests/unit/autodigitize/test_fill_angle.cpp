// SPDX-License-Identifier: Apache-2.0
// Angle automatique des tatamis poses a la main.
#include <cmath>
#include <numbers>

#include <catch2/catch_test_macros.hpp>

#include "openstitch/autodigitize/fill_angle.hpp"
#include "openstitch/geometry/primitives.hpp"

using namespace openstitch;

namespace {

ObjectId add_tatami(document::Project& p, int x0, int y0, int x1, int y1) {
    document::VectorObject v;
    v.id = p.object_ids.next();
    v.paths.push_back(
        geometry::PathSet{geometry::rectangle_path(Vec2um{Micrometers{x0}, Micrometers{y0}},
                                                   Vec2um{Micrometers{x1}, Micrometers{y1}}),
                          {}});
    document::EmbroideryObject e;
    e.id = p.object_ids.next();
    e.source_vector = v.id;
    e.params = document::TatamiParams{};
    p.vector_objects.push_back(std::move(v));
    p.embroidery_objects.push_back(std::move(e));
    return p.embroidery_objects.back().id;
}

double degrees(Angle a) {
    return a.radians * 180.0 / std::numbers::pi;
}

double gap(Angle a, Angle b) {
    const double d = std::fmod(std::abs(degrees(a) - degrees(b)), 180.0);
    return std::min(d, 180.0 - d);
}

} // namespace

TEST_CASE("fill angle follows the long axis, 45 degrees for a square", "[autodigitize][angle]") {
    document::Project p;
    const auto wide = add_tatami(p, 0, 0, 40'000, 10'000);
    const auto tall = add_tatami(p, 60'000, 0, 70'000, 40'000);
    const auto square = add_tatami(p, 100'000, 0, 120'000, 20'000);
    const auto plan = autodigitize::plan_fill_angles(p, {wide, tall, square});
    REQUIRE(plan.size() == 3);
    for (const auto& [id, angle] : plan) {
        const double expected = id == wide ? 0.0 : id == tall ? 90.0 : 45.0;
        CHECK(gap(angle, Angle{expected * std::numbers::pi / 180.0}) < 0.5);
    }
}

TEST_CASE("fill angle separates touching tatamis", "[autodigitize][angle]") {
    document::Project p;
    const auto a = add_tatami(p, 0, 0, 20'000, 20'000);
    const auto b = add_tatami(p, 20'000, 0, 40'000, 20'000);
    const auto far = add_tatami(p, 80'000, 0, 100'000, 20'000);
    const auto plan = autodigitize::plan_fill_angles(p, {a, b, far});
    REQUIRE(plan.size() == 3);
    CHECK(gap(plan[0].second, plan[1].second) >= 19.9);
    CHECK(gap(plan[2].second, plan[0].second) < 0.5);
    CHECK(plan == autodigitize::plan_fill_angles(p, {far, b, a}));
}

TEST_CASE("fill angle of a new shape avoids the neighbour already placed",
          "[autodigitize][angle]") {
    document::Project p;
    add_tatami(p, 0, 0, 20'000, 20'000);
    std::get<document::TatamiParams>(p.embroidery_objects[0].params).angle =
        Angle{std::numbers::pi / 4.0};
    const std::vector<geometry::PathSet> shape{geometry::PathSet{
        geometry::rectangle_path(Vec2um{Micrometers{20'000}, Micrometers{0}},
                                 Vec2um{Micrometers{40'000}, Micrometers{20'000}}),
        {}}};
    const auto angle = autodigitize::fill_angle_for(p, shape, ObjectId{999});
    CHECK(gap(angle, Angle{std::numbers::pi / 4.0}) >= 19.9);
}
