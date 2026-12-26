// SPDX-License-Identifier: Apache-2.0
// Fermeture des bouts de colonne, commune à toutes les méthodes d'auto-satin.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

#include "openstitch/auto_satin/satin_strategy.hpp"
#include "openstitch/geometry/path.hpp"

using namespace openstitch;
namespace as = openstitch::auto_satin;

namespace {

Vec2um um(std::int32_t x, std::int32_t y) {
    return {Micrometers{x}, Micrometers{y}};
}

geometry::PathSet polygon(const std::vector<Vec2um>& points) {
    geometry::PathSet set;
    set.outer.closed = true;
    for (const Vec2um p : points) {
        set.outer.nodes.push_back({p});
    }
    return set;
}

// Étendue cousue le long de X, toutes colonnes confondues.
std::pair<std::int32_t, std::int32_t> sewn_x(const as::SkeletonSatinResult& r) {
    std::int32_t lo = INT32_MAX;
    std::int32_t hi = INT32_MIN;
    for (const auto& column : r.columns) {
        for (const auto& c : column.crossings) {
            lo = std::min({lo, c.a.x.value, c.b.x.value});
            hi = std::max({hi, c.a.x.value, c.b.x.value});
        }
    }
    return {lo, hi};
}

const auto kBand = polygon({um(0, 0), um(20000, 0), um(20000, 3000), um(0, 3000)});

as::SkeletonSatinParameters bars(bool terminal, std::int32_t from, std::int32_t to) {
    as::SkeletonSatinParameters p;
    p.strategy = as::SatinStrategy::Directional;
    p.bars = {{um(from, 0), um(from, 3000), terminal}, {um(to, 0), um(to, 3000), terminal}};
    return p;
}

} // namespace

TEST_CASE("bouts de colonne : cousus jusqu'au bord, quelle que soit la methode", "[column_ends]") {
    for (const auto strategy : {as::SatinStrategy::Skeleton, as::SatinStrategy::ParallelSweep,
                                as::SatinStrategy::MedialAxis, as::SatinStrategy::Guided}) {
        CAPTURE(as::strategy_id(strategy));
        const auto r = as::generate_satin(strategy, kBand, {});
        REQUIRE(r);
        REQUIRE(r->columns.size() == 1);
        const auto [lo, hi] = sewn_x(*r);
        CHECK(lo >= 0);
        CHECK(lo <= 280); // rayon du fil (0,2 mm) + 0,08 mm
        CHECK(hi >= 19720);
        CHECK(hi <= 20000);
        CHECK(as::measure_result(*r).crossing_pairs == 0);
    }
}

TEST_CASE("bouts de colonne : une pointe est suivie jusqu'au dernier fil possible",
          "[column_ends]") {
    const auto tip = polygon({um(0, 0), um(20000, 1500), um(0, 3000)});
    const auto r = as::generate_satin(as::SatinStrategy::Skeleton, tip, {});
    REQUIRE(r);
    // Largeur 0,3 mm (fil minimal) à x = 18 mm.
    CHECK(sewn_x(*r).second > 17300);
}

TEST_CASE("bouts de colonne : barreau terminal", "[column_ends]") {
    // Au-delà d'un barreau terminal, une vraie zone reste nue...
    const auto far = as::generate_satin(kBand, bars(true, 3000, 17000));
    REQUIRE(far);
    CHECK(sewn_x(*far) == std::pair<std::int32_t, std::int32_t>{3000, 17000});
    // ... mais pas un liseré, qui n'appartient à aucune autre colonne.
    const auto near = as::generate_satin(kBand, bars(true, 600, 19400));
    REQUIRE(near);
    CHECK(sewn_x(*near).first <= 280);
    CHECK(sewn_x(*near).second >= 19720);
}

TEST_CASE("bouts de colonne : un anneau n'a pas de bout", "[column_ends]") {
    auto ring = polygon({um(0, 0), um(16000, 0), um(16000, 16000), um(0, 16000)});
    ring.holes.push_back(
        polygon({um(3000, 3000), um(3000, 13000), um(13000, 13000), um(13000, 3000)}).outer);
    const auto r = as::generate_satin(as::SatinStrategy::Skeleton, ring, {});
    REQUIRE(r);
    REQUIRE(r->columns.size() == 1);
    const auto& c = r->columns.front().crossings;
    CHECK(c.front().a == c.back().a);
    CHECK(c.front().b == c.back().b);
}

TEST_CASE("bouts de colonne : pas de fil partiel au raccord d'un anneau guide", "[column_ends]") {
    const auto circle = [](double radius) {
        std::vector<Vec2um> points;
        for (int k = 0; k < 360; ++k) {
            const double a = k * std::numbers::pi / 180.0;
            points.push_back(um(static_cast<std::int32_t>(std::lround(radius * std::cos(a))),
                                static_cast<std::int32_t>(std::lround(radius * std::sin(a)))));
        }
        return points;
    };
    auto ring = polygon(circle(15000));
    ring.holes.push_back(polygon(circle(6000)).outer);
    auto guide = circle(10500);
    guide.push_back(guide.front());
    as::SkeletonSatinParameters params;
    params.guides.push_back({guide.front(), 0.0, false, guide});
    const auto r = as::generate_satin(as::SatinStrategy::Guided, ring, params);
    REQUIRE(r);
    REQUIRE(r->columns.size() == 1);
    REQUIRE(r->columns.front().crossings.size() > 100);
    for (const auto& c : r->columns.front().crossings) { // chaque fil traverse les 9 mm
        CHECK(std::hypot(c.a.x.value - c.b.x.value, c.a.y.value - c.b.y.value) > 8500.0);
    }
}
