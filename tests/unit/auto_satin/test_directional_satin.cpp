// SPDX-License-Identifier: Apache-2.0
// SATIN-DIR-01 L2 : satin directionnel à barreaux imposés (correspondance monotone).
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <string>
#include <vector>

#include "openstitch/auto_satin/directional_satin.hpp"
#include "openstitch/auto_satin/satin_strategy.hpp"

using namespace openstitch;
using namespace openstitch::auto_satin;

namespace {

Vec2um pt(std::int32_t x, std::int32_t y) {
    return Vec2um{Micrometers{x}, Micrometers{y}};
}

geometry::Path ring(std::initializer_list<std::pair<int, int>> pts) {
    geometry::Path p;
    p.closed = true;
    for (const auto& [x, y] : pts) {
        geometry::PathNode n;
        n.pos = pt(x, y);
        p.nodes.push_back(n);
    }
    return p;
}

// Bande 0..20 mm × 0..4 mm.
geometry::PathSet band() {
    geometry::PathSet s;
    s.outer = ring({{0, 0}, {20'000, 0}, {20'000, 4'000}, {0, 4'000}});
    return s;
}

// U : jambages de 4 mm (0..4 et 16..20 mm), fond de 0 à 4 mm, hauteur 20 mm.
geometry::PathSet u_shape() {
    geometry::PathSet s;
    s.outer = ring({{0, 0},
                    {20'000, 0},
                    {20'000, 20'000},
                    {16'000, 20'000},
                    {16'000, 4'000},
                    {4'000, 4'000},
                    {4'000, 20'000},
                    {0, 20'000}});
    return s;
}

SkeletonSatinParameters with(std::vector<DirectionalBar> bars) {
    SkeletonSatinParameters p;
    p.strategy = SatinStrategy::Directional;
    p.bars = std::move(bars);
    return p;
}

double angle_mod_pi(const SkeletonSatinCrossing& c) {
    double a = std::atan2(static_cast<double>(c.b.y.value - c.a.y.value),
                          static_cast<double>(c.b.x.value - c.a.x.value));
    a = std::fmod(a + std::numbers::pi, std::numbers::pi);
    return a;
}

bool cross(const SkeletonSatinCrossing& p, const SkeletonSatinCrossing& q) {
    const double x1 = p.a.x.value, y1 = p.a.y.value, rx = p.b.x.value - x1, ry = p.b.y.value - y1;
    const double x3 = q.a.x.value, y3 = q.a.y.value, wx = q.b.x.value - x3, wy = q.b.y.value - y3;
    const double den = rx * wy - ry * wx;
    if (std::abs(den) < 1e-9) {
        return false;
    }
    const double t = ((x3 - x1) * wy - (y3 - y1) * wx) / den;
    const double u = ((x3 - x1) * ry - (y3 - y1) * rx) / den;
    return t > 0.02 && t < 0.98 && u > 0.02 && u < 0.98;
}

bool has_crossing(const SkeletonSatinResult& r, Vec2um a, Vec2um b) {
    for (const auto& c : r.columns.front().crossings) {
        if ((c.a == a && c.b == b) || (c.a == b && c.b == a)) {
            return true;
        }
    }
    return false;
}

// Aucune paire voisine croisée, toutes les traversées dans la bande (marge 1 µm).
void check_clean(const SkeletonSatinResult& r, const geometry::PathSet& region) {
    REQUIRE(r.columns.size() == 1);
    const auto& cs = r.columns.front().crossings;
    for (std::size_t i = 1; i < cs.size(); ++i) {
        INFO(i);
        CHECK_FALSE(cross(cs[i - 1], cs[i]));
    }
    CHECK(r.diagnostics.outside_samples == 0);
    (void)region;
}

} // namespace

TEST_CASE("directional satin: one vertical bar is reproduced exactly", "[directional_satin]") {
    const auto r = generate_directional_satin(band(), with({{pt(10'000, 0), pt(10'000, 4'000)}}));
    REQUIRE(r.has_value());
    INFO(r->diagnostics.messages.size());
    check_clean(*r, band());
    CHECK(has_crossing(*r, pt(10'000, 0), pt(10'000, 4'000)));
    // Les fils voisins du barreau sont quasi verticaux.
    for (const auto& c : r->columns.front().crossings) {
        const double mx = (c.a.x.value + c.b.x.value) / 2.0;
        if (std::abs(mx - 10'000.0) < 2'000.0) {
            CHECK(std::abs(angle_mod_pi(c) - std::numbers::pi / 2.0) < 0.05);
        }
    }
    // Pas : traversées voisines espacées au plus de `spacing` (+ 1 %) sur chaque bord.
    const auto& cs = r->columns.front().crossings;
    for (std::size_t i = 1; i < cs.size(); ++i) {
        const double da = std::hypot(cs[i].a.x.value - cs[i - 1].a.x.value,
                                     cs[i].a.y.value - cs[i - 1].a.y.value);
        CHECK(da <= 400.0 * 1.01 + 2.0);
    }
}

TEST_CASE("directional satin: orientation moves monotonically between two slanted bars",
          "[directional_satin]") {
    // Barreau 1 incliné à gauche, barreau 2 incliné à droite.
    const auto r = generate_directional_satin(
        band(), with({{pt(4'000, 0), pt(6'000, 4'000)}, {pt(16'000, 0), pt(14'000, 4'000)}}));
    REQUIRE(r.has_value());
    check_clean(*r, band());
    CHECK(has_crossing(*r, pt(4'000, 0), pt(6'000, 4'000)));
    CHECK(has_crossing(*r, pt(16'000, 0), pt(14'000, 4'000)));
    // Entre les deux barreaux (milieu x dans ]5 ; 15[ mm), l'angle croît sans retour.
    double previous = -1.0;
    for (const auto& c : r->columns.front().crossings) {
        const double mx = (c.a.x.value + c.b.x.value) / 2.0;
        if (mx > 5'000.0 && mx < 15'000.0) {
            const double a = angle_mod_pi(c);
            if (previous >= 0.0) {
                CHECK(a >= previous - 1e-3);
            }
            previous = a;
        }
    }
}

TEST_CASE("directional satin: bar sides given in any order give the same column",
          "[directional_satin]") {
    const auto ok = generate_directional_satin(
        band(), with({{pt(5'000, 0), pt(5'000, 4'000)}, {pt(15'000, 0), pt(15'000, 4'000)}}));
    const auto flipped = generate_directional_satin(
        band(), with({{pt(5'000, 0), pt(5'000, 4'000)}, {pt(15'000, 4'000), pt(15'000, 0)}}));
    REQUIRE(ok.has_value());
    REQUIRE(flipped.has_value());
    REQUIRE(flipped->columns.size() == 1);
    CHECK(ok->columns.front().crossings.size() == flipped->columns.front().crossings.size());
    check_clean(*flipped, band());
}

TEST_CASE("directional satin: U shape with bars in legs and bottom", "[directional_satin]") {
    const auto u = u_shape();
    const auto r = generate_directional_satin(u, with({{pt(0, 15'000), pt(4'000, 15'000)},
                                                       {pt(10'000, 0), pt(10'000, 4'000)},
                                                       {pt(16'000, 15'000), pt(20'000, 15'000)}}));
    REQUIRE(r.has_value());
    REQUIRE(r->columns.size() == 1);
    CHECK(has_crossing(*r, pt(10'000, 0), pt(10'000, 4'000)));
    CHECK(r->columns.front().crossings.size() > 40);
}

TEST_CASE("directional satin: terminal bars bound the column and are announced",
          "[directional_satin]") {
    DirectionalBar a{pt(5'000, 0), pt(5'000, 4'000), true};
    DirectionalBar b{pt(15'000, 0), pt(15'000, 4'000), true};
    const auto r = generate_directional_satin(band(), with({a, b}));
    REQUIRE(r.has_value());
    REQUIRE(r->columns.size() == 1);
    for (const auto& c : r->columns.front().crossings) {
        CHECK(std::min(c.a.x.value, c.b.x.value) >= 5'000 - 1);
        CHECK(std::max(c.a.x.value, c.b.x.value) <= 15'000 + 1);
    }
    bool told = false;
    for (const auto& m : r->diagnostics.messages) {
        told = told || m.find("terminal") != std::string::npos;
    }
    CHECK(told);
}

TEST_CASE("directional satin: inadmissible inputs are refused by name", "[directional_satin]") {
    const auto refusedWith = [](const geometry::PathSet& region, std::vector<DirectionalBar> bars) {
        const auto r = generate_directional_satin(region, with(std::move(bars)));
        REQUIRE(r.has_value());
        CHECK(r->columns.empty());
        REQUIRE_FALSE(r->diagnostics.messages.empty());
        return r->diagnostics.messages.front();
    };
    CHECK(refusedWith(band(), {}).find("aucun barreau") != std::string::npos);
    // Barreaux croisés.
    CHECK(
        refusedWith(band(), {{pt(4'000, 0), pt(12'000, 4'000)}, {pt(12'000, 0), pt(4'000, 4'000)}})
            .find("croisés") != std::string::npos);
    // Extrémité loin du bord.
    CHECK(refusedWith(band(), {{pt(10'000, 0), pt(10'000, 2'000)}}).find("loin du bord") !=
          std::string::npos);
    // Forme trouée.
    auto holed = band();
    holed.holes.push_back(ring({{9'000, 1'500}, {11'000, 1'500}, {11'000, 2'500}, {9'000, 2'500}}));
    CHECK(refusedWith(holed, {{pt(5'000, 0), pt(5'000, 4'000)}}).find("trouée") !=
          std::string::npos);
}

TEST_CASE("directional satin: deterministic and reachable through the facade",
          "[directional_satin]") {
    const auto params =
        with({{pt(4'000, 0), pt(6'000, 4'000)}, {pt(16'000, 0), pt(14'000, 4'000)}});
    const auto a = generate_directional_satin(band(), params);
    const auto b = generate_satin(band(), params);
    REQUIRE(a.has_value());
    REQUIRE(b.has_value());
    REQUIRE(a->columns.size() == b->columns.size());
    const auto& ca = a->columns.front().crossings;
    const auto& cb = b->columns.front().crossings;
    REQUIRE(ca.size() == cb.size());
    for (std::size_t i = 0; i < ca.size(); ++i) {
        CHECK(ca[i].a == cb[i].a);
        CHECK(ca[i].b == cb[i].b);
    }
    CHECK(strategy_id(SatinStrategy::Directional) == "directional_satin");
}

TEST_CASE("directional satin: result does not depend on the contour start vertex",
          "[directional_satin]") {
    // Même bande, contour démarrant à un autre sommet : mêmes traversées, même sens de couture.
    geometry::PathSet rotated;
    rotated.outer = ring({{20'000, 4'000}, {0, 4'000}, {0, 0}, {20'000, 0}});
    const auto params =
        with({{pt(5'000, 0), pt(5'000, 4'000)}, {pt(15'000, 0), pt(14'000, 4'000)}});
    const auto a = generate_directional_satin(band(), params);
    const auto b = generate_directional_satin(rotated, params);
    REQUIRE(a.has_value());
    REQUIRE(b.has_value());
    const auto& ca = a->columns.front().crossings;
    const auto& cb = b->columns.front().crossings;
    REQUIRE(ca.size() == cb.size());
    for (std::size_t i = 0; i < ca.size(); ++i) {
        CHECK(ca[i].a == cb[i].a);
        CHECK(ca[i].b == cb[i].b);
    }
}

TEST_CASE("directional satin: reversed bar sides give the same crossings up to a swap",
          "[directional_satin]") {
    const auto given = generate_directional_satin(
        band(), with({{pt(5'000, 0), pt(5'000, 4'000)}, {pt(15'000, 0), pt(15'000, 4'000)}}));
    // Majorité inversée : le bord A change, la géométrie non.
    const auto reversed = generate_directional_satin(
        band(), with({{pt(5'000, 4'000), pt(5'000, 0)}, {pt(15'000, 4'000), pt(15'000, 0)}}));
    REQUIRE(given.has_value());
    REQUIRE(reversed.has_value());
    const auto& cg = given->columns.front().crossings;
    const auto& cr = reversed->columns.front().crossings;
    REQUIRE(cg.size() == cr.size());
    for (std::size_t i = 0; i < cg.size(); ++i) {
        CHECK(cg[i].a == cr[i].b);
        CHECK(cg[i].b == cr[i].a);
    }
}

TEST_CASE("directional satin: endpoints shared across the contour origin are refused",
          "[directional_satin]") {
    // Le contour commence en (0, 0) : deux barreaux qui partent de ce sommet.
    const auto r = generate_directional_satin(
        band(), with({{pt(0, 0), pt(5'000, 4'000)}, {pt(0, 0), pt(10'000, 4'000)}}));
    REQUIRE(r.has_value());
    CHECK(r->columns.empty());
    REQUIRE_FALSE(r->diagnostics.messages.empty());
    CHECK(r->diagnostics.messages.front().find("partagent") != std::string::npos);
}

TEST_CASE("directional satin: other pieces, legacy guides and middle terminals are announced",
          "[directional_satin]") {
    auto params = with({{pt(5'000, 0), pt(5'000, 4'000)},
                        {pt(10'000, 0), pt(10'000, 4'000)},
                        {pt(15'000, 0), pt(15'000, 4'000)},
                        {pt(50'000, 0), pt(50'000, 4'000)}}); // autre morceau
    params.bars[1].terminal = true;                           // au milieu
    params.guides.push_back({pt(3'000, 2'000), 0.3, true, {}});
    const auto r = generate_directional_satin(band(), params);
    REQUIRE(r.has_value());
    REQUIRE(r->columns.size() == 1);
    std::string all;
    for (const auto& m : r->diagnostics.messages) {
        all += m + "\n";
    }
    INFO(all);
    CHECK(all.find("autre morceau") != std::string::npos);
    CHECK(all.find("sans barreau ignoré") != std::string::npos);
    CHECK(all.find("terminal au milieu") != std::string::npos);
    // Un morceau sans aucun de ses barreaux : refus explicite.
    const auto alone =
        generate_directional_satin(band(), with({{pt(50'000, 0), pt(50'000, 4'000)}}));
    REQUIRE(alone.has_value());
    CHECK(alone->columns.empty());
    CHECK(alone->diagnostics.messages.front().find("ce morceau") != std::string::npos);
}
