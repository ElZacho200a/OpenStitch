// SPDX-License-Identifier: Apache-2.0
// Barreaux automatiques par appariement des bords : une bande crénelée reste un seul satin.
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <utility>
#include <vector>

#include "openstitch/auto_satin/directional_satin.hpp"
#include "openstitch/auto_satin/edge_pairing.hpp"
#include "openstitch/auto_satin/satin_strategy.hpp"

using namespace openstitch;
using namespace openstitch::auto_satin;

namespace {

geometry::PathSet shape(const std::vector<std::pair<double, double>>& mm) {
    geometry::PathSet s;
    s.outer.closed = true;
    for (const auto& [x, y] : mm) {
        geometry::PathNode n;
        n.pos = Vec2um{Micrometers{static_cast<std::int32_t>(std::lround(x * 1000.0))},
                       Micrometers{static_cast<std::int32_t>(std::lround(y * 1000.0))}};
        s.outer.nodes.push_back(n);
    }
    return s;
}

// Bande de 40 mm crénelée sur ses deux bords : 4 mm de large, 6,5 mm aux dents.
geometry::PathSet toothed_band() {
    std::vector<std::pair<double, double>> p;
    for (int k = 0; k < 5; ++k) {
        const double x = k * 8.0;
        p.insert(p.end(), {{x, 0.0}, {x + 4.0, 0.0}, {x + 5.0, 1.25}, {x + 7.0, 1.25}});
    }
    p.emplace_back(40.0, 0.0);
    p.emplace_back(40.0, 6.5);
    for (int k = 4; k >= 0; --k) {
        const double x = k * 8.0;
        p.insert(p.end(), {{x + 7.0, 5.25}, {x + 5.0, 5.25}, {x + 4.0, 6.5}, {x, 6.5}});
    }
    return shape(p);
}

SkeletonSatinResult sew(const geometry::PathSet& region, const std::vector<DirectionalBar>& bars) {
    SkeletonSatinParameters p;
    p.strategy = SatinStrategy::Directional;
    p.bars = bars;
    p.measure_coverage = true;
    auto r = generate_satin(SatinStrategy::Directional, region, p);
    REQUIRE(r);
    return *r;
}

} // namespace

TEST_CASE("edge pairing: a toothed band is sewn as one column", "[edge_pairing]") {
    const auto region = toothed_band();
    const auto bars = pair_edges(region, {});
    REQUIRE(bars.size() >= 2);
    CHECK(bars.size() <= kMaxPairedBars);
    const auto r = sew(region, bars);
    REQUIRE(r.columns.size() == 1);
    CHECK(r.diagnostics.outside_samples == 0);
    CHECK(r.diagnostics.coverage_ratio > 0.95);
    CHECK(measure_result(r).crossing_pairs == 0);
}

TEST_CASE("edge pairing: a curved band turns with its edges", "[edge_pairing]") {
    std::vector<std::pair<double, double>> p;
    constexpr double pi = 3.14159265358979323846;
    for (int i = 0; i <= 40; ++i) {
        p.emplace_back(20.0 * std::cos(pi * i / 40.0), 20.0 * std::sin(pi * i / 40.0));
    }
    for (int i = 40; i >= 0; --i) {
        p.emplace_back(16.0 * std::cos(pi * i / 40.0), 16.0 * std::sin(pi * i / 40.0));
    }
    const auto region = shape(p);
    const auto r = sew(region, pair_edges(region, {}));
    REQUIRE(r.columns.size() == 1);
    CHECK(r.diagnostics.outside_samples == 0);
    CHECK(r.diagnostics.coverage_ratio > 0.95);
    CHECK(measure_result(r).max_crossing_mm < 6.0); // en travers de la bande, pas le long
}

TEST_CASE("edge pairing: shapes that are not one column give no bar", "[edge_pairing]") {
    auto holed = toothed_band();
    holed.holes.push_back(shape({{10, 2}, {12, 2}, {12, 4}, {10, 4}}).outer);
    CHECK(pair_edges(holed, {}).empty());
    CHECK(pair_edges({}, {}).empty());
    CHECK(pair_edges(shape({{0, 0}, {0.3, 0}, {0.3, 0.3}}), {}).empty());
}

TEST_CASE("edge pairing: the result is deterministic", "[edge_pairing]") {
    const auto region = toothed_band();
    CHECK(pair_edges(region, {}) == pair_edges(region, {}));
}
