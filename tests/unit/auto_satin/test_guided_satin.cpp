// SPDX-License-Identifier: Apache-2.0
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

#include "openstitch/auto_satin/satin_strategy.hpp"
#include "openstitch/auto_satin/shapes.hpp"

namespace as = openstitch::auto_satin;

namespace {

openstitch::Vec2um pt(std::int32_t x, std::int32_t y) {
    return {{x}, {y}};
}

bool same(const as::SkeletonSatinResult& a, const as::SkeletonSatinResult& b) {
    if (a.columns.size() != b.columns.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.columns.size(); ++i) {
        const auto& aa = a.columns[i].crossings;
        const auto& bb = b.columns[i].crossings;
        if (aa.size() != bb.size()) {
            return false;
        }
        for (std::size_t k = 0; k < aa.size(); ++k) {
            if (!(aa[k].a == bb[k].a) || !(aa[k].b == bb[k].b)) {
                return false;
            }
        }
    }
    return true;
}
} // namespace

TEST_CASE("guided satin: available as a fourth independent strategy", "[guided_satin]") {
    const auto strategies = as::available_strategies();
    REQUIRE(strategies.size() == 4);
    CHECK(strategies.back() == as::SatinStrategy::Guided);
    CHECK(as::strategy_id(as::SatinStrategy::Guided) == "guided_satin");

    const auto region = as::make_shape("rectangle");
    REQUIRE(region.has_value());
    as::SkeletonSatinParameters params;
    params.strategy = as::SatinStrategy::Guided;
    const auto result = as::generate_satin(*region, params);
    REQUIRE(result.has_value());
    CHECK_FALSE(result->columns.empty());
    CHECK(result->axes.size() == result->columns.size());
    for (const auto& col : result->columns) {
        CHECK(col.crossings.size() >= 2);
    }
}

TEST_CASE("guided satin: user curve changes crossings and remains deterministic",
          "[guided_satin]") {
    const auto region = as::make_shape("rectangle");
    REQUIRE(region.has_value());
    std::int32_t xmin = INT32_MAX, xmax = INT32_MIN, ymin = INT32_MAX, ymax = INT32_MIN;
    for (const auto& node : region->outer.nodes) {
        xmin = std::min(xmin, node.pos.x.value);
        xmax = std::max(xmax, node.pos.x.value);
        ymin = std::min(ymin, node.pos.y.value);
        ymax = std::max(ymax, node.pos.y.value);
    }
    REQUIRE(xmin < xmax);
    REQUIRE(ymin < ymax);
    const std::int32_t cx = xmin + (xmax - xmin) / 2;
    const std::int32_t cy = ymin + (ymax - ymin) / 2;
    const std::int32_t dx = (xmax - xmin) / 5;
    const std::int32_t dy = (ymax - ymin) / 8;
    as::SkeletonSatinParameters params;
    params.strategy = as::SatinStrategy::Guided;
    as::SkeletonSatinGuide guide;
    guide.anchor = pt(cx - dx, cy);
    guide.absolute = true;
    guide.path = {pt(cx - dx, cy), pt(cx, cy + dy), pt(cx + dx, cy)};
    params.guides.push_back(guide);

    const auto first = as::generate_satin(*region, params);
    const auto second = as::generate_satin(*region, params);
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    CHECK(same(*first, *second));
    CHECK_FALSE(first->columns.empty());
    CHECK(first->diagnostics.orphan_guides == 0);

    const auto automatic = as::generate_satin(as::SatinStrategy::Guided, *region, {});
    REQUIRE(automatic.has_value());
    CHECK_FALSE(same(*first, *automatic));
}

TEST_CASE("guided satin: a curve outside region cannot bridge the empty area", "[guided_satin]") {
    const auto region = as::make_shape("rectangle");
    REQUIRE(region.has_value());
    as::SkeletonSatinParameters params;
    params.strategy = as::SatinStrategy::Guided;
    as::SkeletonSatinGuide guide;
    guide.anchor = pt(1'000'000, 1'000'000);
    guide.path = {pt(1'000'000, 1'000'000), pt(1'005'000, 1'000'000)};
    params.guides.push_back(guide);
    const auto result = as::generate_satin(*region, params);
    REQUIRE(result.has_value());
    CHECK(result->columns.empty());
    CHECK(result->diagnostics.outside_samples > 0);
}

TEST_CASE("guided satin: automatic preview covers a curved ribbon", "[guided_satin]") {
    const auto region = as::make_shape("ribbon");
    REQUIRE(region.has_value());
    as::SkeletonSatinParameters params;
    params.measure_coverage = true;
    const auto result = as::generate_satin(as::SatinStrategy::Guided, *region, params);
    REQUIRE(result.has_value());
    REQUIRE(result->diagnostics.coverage_measured);
    CHECK(result->columns.size() == 1);
    CHECK(result->diagnostics.coverage_ratio > 0.95);
    CHECK(as::measure_result(*result).crossing_pairs == 0);

    const auto again = as::generate_satin(as::SatinStrategy::Guided, *region, params);
    REQUIRE(again.has_value());
    CHECK(same(*result, *again));
}

TEST_CASE("guided satin: a sparse curved guide keeps a continuous ribbon", "[guided_satin]") {
    const auto region = as::make_shape("ribbon");
    REQUIRE(region.has_value());
    as::SkeletonSatinGuide guide;
    for (int i = 0; i <= 8; ++i) {
        const double angle = std::numbers::pi * (0.15 + 0.70 * i / 8.0);
        guide.path.push_back(
            pt(static_cast<std::int32_t>(std::lround(20'000 + 18'000 * std::cos(angle))),
               static_cast<std::int32_t>(std::lround(18'000 * std::sin(angle)))));
    }
    as::SkeletonSatinParameters params;
    params.measure_coverage = true;
    params.guides.push_back(std::move(guide));
    const auto result = as::generate_satin(as::SatinStrategy::Guided, *region, params);
    REQUIRE(result.has_value());
    REQUIRE(result->diagnostics.coverage_measured);
    CHECK(result->columns.size() == 1);
    CHECK(result->diagnostics.coverage_ratio > 0.95);
    CHECK(as::measure_result(*result).crossing_pairs == 0);
}

TEST_CASE("guided satin: straight short guide covers an acute bevel with exact caps",
          "[guided_satin]") {
    openstitch::geometry::PathSet region;
    region.outer.closed = true;
    for (const auto p : {pt(0, 0), pt(8000, 0), pt(12000, 2000), pt(0, 2000)}) {
        region.outer.nodes.push_back({p, openstitch::geometry::NodeType::Corner, {}, {}});
    }
    as::SkeletonSatinParameters params;
    as::SkeletonSatinGuide guide;
    guide.path = {pt(2000, 1000), pt(6000, 1000)};
    params.guides.push_back(guide);
    params.measure_coverage = true;
    const auto r = as::generate_satin(as::SatinStrategy::Guided, region, params);
    REQUIRE(r.has_value());
    REQUIRE(r->columns.size() == 1);
    const auto& c = r->columns.front().crossings;
    REQUIRE(c.size() >= 2);
    CHECK(c.front().a == pt(0, 0));
    CHECK(c.front().b == pt(0, 2000));
    CHECK(c.back().a == pt(8000, 0));
    CHECK(c.back().b == pt(12000, 2000));
    for (std::size_t i = 1; i < c.size(); ++i) {
        CHECK(c[i].a.x.value > c[i - 1].a.x.value);
        CHECK(c[i].b.x.value > c[i - 1].b.x.value);
        CHECK(c[i].a.x.value - c[i - 1].a.x.value >= 100);
        CHECK(c[i].b.x.value - c[i - 1].b.x.value <= 401);
    }
    REQUIRE(r->diagnostics.coverage_measured);
    CHECK(r->diagnostics.coverage_ratio > 0.98);
    CHECK(as::measure_result(*r).crossing_pairs == 0);
    std::reverse(guide.path.begin(), guide.path.end());
    params.guides = {guide};
    const auto rev = as::generate_satin(as::SatinStrategy::Guided, region, params);
    REQUIRE(rev.has_value());
    REQUIRE(rev->columns.size() == 1);
    CHECK(rev->columns.front().crossings.front().a == pt(12000, 2000));
    CHECK(rev->columns.front().crossings.back().a == pt(0, 2000));
}

TEST_CASE("guided satin: a tilted guide still orients the threads of a rectangle",
          "[guided_satin]") {
    openstitch::geometry::PathSet region;
    region.outer.closed = true;
    for (const auto p :
         {pt(-20000, -10000), pt(20000, -10000), pt(20000, 10000), pt(-20000, 10000)}) {
        region.outer.nodes.push_back({p, openstitch::geometry::NodeType::Corner, {}, {}});
    }
    const auto sew = [&](openstitch::Vec2um from, openstitch::Vec2um to) {
        as::SkeletonSatinParameters params;
        as::SkeletonSatinGuide guide;
        guide.path = {from, to};
        params.guides.push_back(guide);
        const auto r = as::generate_satin(as::SatinStrategy::Guided, region, params);
        REQUIRE(r.has_value());
        REQUIRE(r->columns.size() == 1);
        REQUIRE(r->columns.front().crossings.size() > 2);
        const auto& middle = r->columns.front().crossings[r->columns.front().crossings.size() / 2];
        return middle.b.x.value - middle.a.x.value;
    };
    // Guide horizontal : fils verticaux. Guide incline : fils inclines d'autant.
    CHECK(std::abs(sew(pt(-14000, 0), pt(14000, 0))) <= 2);
    CHECK(std::abs(sew(pt(-14000, -1000), pt(14000, 1000))) > 500);
}
