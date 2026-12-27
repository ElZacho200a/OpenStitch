// SPDX-License-Identifier: Apache-2.0
// SATIN-DIR-01 L2 : satin directionnel à barreaux imposés (correspondance monotone).
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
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
    const auto r = generate_satin(SatinStrategy::Directional, band(),
                                  with({{pt(10'000, 0), pt(10'000, 4'000)}}));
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
    const auto r = generate_satin(
        SatinStrategy::Directional, band(),
        with({{pt(4'000, 0), pt(6'000, 4'000)}, {pt(16'000, 0), pt(14'000, 4'000)}}));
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
    const auto ok = generate_satin(
        SatinStrategy::Directional, band(),
        with({{pt(5'000, 0), pt(5'000, 4'000)}, {pt(15'000, 0), pt(15'000, 4'000)}}));
    const auto flipped = generate_satin(
        SatinStrategy::Directional, band(),
        with({{pt(5'000, 0), pt(5'000, 4'000)}, {pt(15'000, 4'000), pt(15'000, 0)}}));
    REQUIRE(ok.has_value());
    REQUIRE(flipped.has_value());
    REQUIRE(flipped->columns.size() == 1);
    CHECK(ok->columns.front().crossings.size() == flipped->columns.front().crossings.size());
    check_clean(*flipped, band());
}

TEST_CASE("directional satin: U shape with bars in legs and bottom", "[directional_satin]") {
    const auto u = u_shape();
    const auto r = generate_satin(SatinStrategy::Directional, u,
                                  with({{pt(0, 15'000), pt(4'000, 15'000)},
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
    const auto r = generate_satin(SatinStrategy::Directional, band(), with({a, b}));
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

TEST_CASE("directional satin: a thread over a notch stops at its edge", "[directional_satin]") {
    // Bande de 4 mm au bord haut creusé d'une encoche de 2 mm entre deux barreaux obliques : les
    // fils interpolés la survolaient.
    geometry::PathSet s;
    s.outer = ring({{0, 0},
                    {20'000, 0},
                    {20'000, 4'000},
                    {12'000, 4'000},
                    {12'000, 2'000},
                    {8'000, 2'000},
                    {8'000, 4'000},
                    {0, 4'000}});
    const auto r = generate_satin(
        SatinStrategy::Directional, s,
        with({{pt(3'000, 0), pt(6'000, 4'000)}, {pt(16'000, 0), pt(18'000, 4'000)}}));
    REQUIRE(r);
    REQUIRE(r->columns.size() == 1);
    CHECK(r->diagnostics.outside_samples == 0);
    CHECK(std::any_of(r->diagnostics.messages.begin(), r->diagnostics.messages.end(),
                      [](const std::string& m) { return m.find("creux") != std::string::npos; }));
    CHECK(has_crossing(*r, pt(3'000, 0), pt(6'000, 4'000))); // les barreaux restent entiers
    CHECK(has_crossing(*r, pt(16'000, 0), pt(18'000, 4'000)));
}

TEST_CASE("directional satin: inadmissible inputs are refused by name", "[directional_satin]") {
    const auto refusedWith = [](const geometry::PathSet& region, std::vector<DirectionalBar> bars) {
        const auto r = generate_satin(SatinStrategy::Directional, region, with(std::move(bars)));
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
    // Barreau qui traverse le vide entre les deux jambages du U.
    CHECK(refusedWith(u_shape(),
                      {{pt(0, 15'000), pt(4'000, 15'000)}, {pt(4'000, 10'000), pt(16'000, 10'000)}})
              .find("traverse un vide") != std::string::npos);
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
    const auto a = generate_satin(SatinStrategy::Directional, band(), params);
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
    const auto a = generate_satin(SatinStrategy::Directional, band(), params);
    const auto b = generate_satin(SatinStrategy::Directional, rotated, params);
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
    const auto given = generate_satin(
        SatinStrategy::Directional, band(),
        with({{pt(5'000, 0), pt(5'000, 4'000)}, {pt(15'000, 0), pt(15'000, 4'000)}}));
    // Majorité inversée : le bord A change, la géométrie non.
    const auto reversed = generate_satin(
        SatinStrategy::Directional, band(),
        with({{pt(5'000, 4'000), pt(5'000, 0)}, {pt(15'000, 4'000), pt(15'000, 0)}}));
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
    const auto r =
        generate_satin(SatinStrategy::Directional, band(),
                       with({{pt(0, 0), pt(5'000, 4'000)}, {pt(0, 0), pt(10'000, 4'000)}}));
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
    const auto r = generate_satin(SatinStrategy::Directional, band(), params);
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
    const auto alone = generate_satin(SatinStrategy::Directional, band(),
                                      with({{pt(50'000, 0), pt(50'000, 4'000)}}));
    REQUIRE(alone.has_value());
    CHECK(alone->columns.empty());
    CHECK(alone->diagnostics.messages.front().find("ce morceau") != std::string::npos);
}

// ---------------------------------------------------------------------------------------------
// Régularisation commune de l'orientation (SATIN-ORIENT-01 branché dans le satin directionnel).
namespace {

// Secteur d'anneau polygonal (rayons en µm, angles en degrés, sens trigonométrique).
geometry::PathSet annulus_sector(double r0, double r1, double a0, double a1, int steps) {
    geometry::PathSet s;
    s.outer.closed = true;
    const auto add = [&](double r, double deg) {
        geometry::PathNode n;
        const double a = deg * std::numbers::pi / 180.0;
        n.pos = pt(static_cast<std::int32_t>(std::lround(r * std::cos(a))),
                   static_cast<std::int32_t>(std::lround(r * std::sin(a))));
        s.outer.nodes.push_back(n);
    };
    for (int i = 0; i <= steps; ++i) {
        add(r1, a0 + (a1 - a0) * i / steps);
    }
    for (int i = steps; i >= 0; --i) {
        add(r0, a0 + (a1 - a0) * i / steps);
    }
    return s;
}

DirectionalBar radial_bar(double r0, double r1, double deg) {
    const double a = deg * std::numbers::pi / 180.0;
    return {pt(static_cast<std::int32_t>(std::lround(r0 * std::cos(a))),
               static_cast<std::int32_t>(std::lround(r0 * std::sin(a)))),
            pt(static_cast<std::int32_t>(std::lround(r1 * std::cos(a))),
               static_cast<std::int32_t>(std::lround(r1 * std::sin(a)))),
            false};
}

// Bande qui s'affine de 6 mm à 2 mm sur 20 mm (changement de largeur).
geometry::PathSet taper() {
    geometry::PathSet s;
    s.outer = ring({{0, 0}, {20'000, 2'000}, {20'000, 4'000}, {0, 6'000}});
    return s;
}

struct OrientationStats {
    double max_rate_deg_per_mm{0.0}; // plus forte rotation entre traversées voisines
    double p95_rate_deg_per_mm{0.0};
    std::size_t count{0};
};

// Rotation entre traversées voisines (°/mm de déplacement du milieu), fils de plus de 1 mm
// seulement (les pointes d'embout tournent par construction).
OrientationStats orientation_stats(const SkeletonSatinResult& r) {
    OrientationStats out;
    std::vector<double> rates;
    const auto& cs = r.columns.front().crossings;
    for (std::size_t i = 1; i < cs.size(); ++i) {
        const auto len = [](const SkeletonSatinCrossing& c) {
            return std::hypot(double(c.b.x.value - c.a.x.value), double(c.b.y.value - c.a.y.value));
        };
        if (len(cs[i]) < 1'000.0 || len(cs[i - 1]) < 1'000.0) {
            continue;
        }
        double d = angle_mod_pi(cs[i]) - angle_mod_pi(cs[i - 1]);
        d = std::remainder(d, std::numbers::pi);
        const double mx0 = (cs[i - 1].a.x.value + cs[i - 1].b.x.value) / 2.0;
        const double my0 = (cs[i - 1].a.y.value + cs[i - 1].b.y.value) / 2.0;
        const double mx1 = (cs[i].a.x.value + cs[i].b.x.value) / 2.0;
        const double my1 = (cs[i].a.y.value + cs[i].b.y.value) / 2.0;
        const double ds = std::hypot(mx1 - mx0, my1 - my0);
        if (ds < 50.0) {
            continue;
        }
        rates.push_back(std::abs(d) * 180.0 / std::numbers::pi / (ds / 1000.0));
    }
    std::sort(rates.begin(), rates.end());
    out.count = rates.size();
    if (!rates.empty()) {
        out.max_rate_deg_per_mm = rates.back();
        out.p95_rate_deg_per_mm = rates[std::min(rates.size() - 1, rates.size() * 95 / 100)];
    }
    return out;
}

struct Case {
    const char* name;
    geometry::PathSet region;
    std::vector<DirectionalBar> bars;
};

std::vector<Case> regularization_cases() {
    std::vector<Case> cases;
    cases.push_back({"band_slanted",
                     band(),
                     {{pt(4'000, 0), pt(6'000, 4'000)}, {pt(16'000, 0), pt(14'000, 4'000)}}});
    cases.push_back({"band_one_bar", band(), {{pt(10'000, 0), pt(10'000, 4'000)}}});
    cases.push_back({"u_three_bars",
                     u_shape(),
                     {{pt(0, 15'000), pt(4'000, 15'000)},
                      {pt(10'000, 0), pt(10'000, 4'000)},
                      {pt(16'000, 15'000), pt(20'000, 15'000)}}});
    cases.push_back({"arc_three_bars",
                     annulus_sector(10'000, 14'000, 0, 180, 72),
                     {radial_bar(10'000, 14'000, 30), radial_bar(10'000, 14'000, 90),
                      radial_bar(10'000, 14'000, 150)}});
    cases.push_back({"taper_two_bars",
                     taper(),
                     {{pt(3'000, 300), pt(3'000, 5'700)}, {pt(17'000, 1'700), pt(17'000, 4'300)}}});
    geometry::PathSet wide;
    wide.outer = ring({{0, 0}, {30'000, 0}, {30'000, 8'000}, {0, 8'000}});
    cases.push_back({"wide_fast_rotation",
                     wide,
                     {{pt(10'000, 0), pt(6'000, 8'000)}, {pt(10'500, 0), pt(18'500, 8'000)}}});
    return cases;
}

SkeletonSatinParameters with_rate(std::vector<DirectionalBar> bars, double rate) {
    auto p = with(std::move(bars));
    p.directional_max_rate_deg_per_mm = rate;
    p.measure_coverage = true;
    return p;
}

} // namespace

TEST_CASE("directional satin: regularization keeps bars exact, monotone and uncrossed",
          "[directional_satin][orientation]") {
    for (const auto& c : regularization_cases()) {
        INFO(c.name);
        const auto r =
            generate_satin(SatinStrategy::Directional, c.region, with_rate(c.bars, 12.0));
        REQUIRE(r.has_value());
        REQUIRE(r->columns.size() == 1);
        for (const auto& b : c.bars) {
            CHECK(has_crossing(*r, b.a, b.b));
        }
        const auto& cs = r->columns.front().crossings;
        for (std::size_t i = 1; i < cs.size(); ++i) {
            INFO(i);
            CHECK_FALSE(cross(cs[i - 1], cs[i]));
        }
        CHECK(r->diagnostics.outside_samples == 0);
    }
}

TEST_CASE("directional satin: regularization never worsens rotation nor coverage",
          "[directional_satin][orientation]") {
    for (const auto& c : regularization_cases()) {
        INFO(c.name);
        const auto before =
            generate_satin(SatinStrategy::Directional, c.region, with_rate(c.bars, 0.0));
        const auto after =
            generate_satin(SatinStrategy::Directional, c.region, with_rate(c.bars, 12.0));
        REQUIRE(before.has_value());
        REQUIRE(after.has_value());
        REQUIRE(before->columns.size() == 1);
        REQUIRE(after->columns.size() == 1);
        CHECK(before->diagnostics.orientation_adjusted == 0);
        const auto sb = orientation_stats(*before);
        const auto sa = orientation_stats(*after);
        INFO("max " << sb.max_rate_deg_per_mm << " -> " << sa.max_rate_deg_per_mm << " p95 "
                    << sb.p95_rate_deg_per_mm << " -> " << sa.p95_rate_deg_per_mm << " coverage "
                    << before->diagnostics.coverage_ratio << " -> "
                    << after->diagnostics.coverage_ratio << " crossings "
                    << before->columns.front().crossings.size() << " -> "
                    << after->columns.front().crossings.size() << " adjusted "
                    << after->diagnostics.orientation_adjusted << " partial "
                    << after->diagnostics.orientation_partial);
        CHECK(sa.max_rate_deg_per_mm <= sb.max_rate_deg_per_mm + 0.5);
        CHECK(after->diagnostics.coverage_ratio >= before->diagnostics.coverage_ratio - 0.005);
    }
}

TEST_CASE("directional satin: fast rotation between two bars is spread and re-intersected",
          "[directional_satin][orientation]") {
    // Bande de 8 mm : 116,6° puis 45° en 6,5 mm (11 °/mm en moyenne, sous la borne de 12), mais
    // l'interpolation géométrique concentre la rotation au milieu (13 °/mm). Le solveur l'étale ;
    // chaque traversée corrigée est recalculée sur les deux rails.
    geometry::PathSet wide;
    wide.outer = ring({{0, 0}, {30'000, 0}, {30'000, 8'000}, {0, 8'000}});
    const std::vector<DirectionalBar> bars{{pt(10'000, 0), pt(6'000, 8'000)},
                                           {pt(10'500, 0), pt(18'500, 8'000)}};
    const auto before = generate_satin(SatinStrategy::Directional, wide, with_rate(bars, 0.0));
    const auto after = generate_satin(SatinStrategy::Directional, wide, with_rate(bars, 12.0));
    REQUIRE(before.has_value());
    REQUIRE(after.has_value());
    REQUIRE(after->columns.size() == 1);
    CHECK(after->diagnostics.orientation_adjusted > 0);
    for (const auto& b : bars) {
        CHECK(has_crossing(*after, b.a, b.b));
    }
    const auto& cs = after->columns.front().crossings;
    for (std::size_t i = 1; i < cs.size(); ++i) {
        INFO(i);
        CHECK_FALSE(cross(cs[i - 1], cs[i]));
        // Correspondance monotone : chaque extrémité avance sur son bord (bas : y = 0).
        const auto& p = cs[i - 1];
        const auto& q = cs[i];
        const auto bottom = [](const SkeletonSatinCrossing& c) {
            return c.a.y.value < c.b.y.value ? c.a : c.b;
        };
        const auto top = [](const SkeletonSatinCrossing& c) {
            return c.a.y.value < c.b.y.value ? c.b : c.a;
        };
        if (bottom(p).y.value == 0 && bottom(q).y.value == 0) {
            CHECK(bottom(q).x.value >= bottom(p).x.value);
        }
        if (top(p).y.value == 8'000 && top(q).y.value == 8'000) {
            CHECK(top(q).x.value >= top(p).x.value);
        }
    }
    CHECK(after->diagnostics.outside_samples == 0);
    // Entre les barreaux (fils de plus de 6 mm : hors embouts), la rotation maximale baisse.
    const auto between = [](const SkeletonSatinResult& r) {
        double worst = 0.0;
        const auto& c = r.columns.front().crossings;
        for (std::size_t i = 1; i < c.size(); ++i) {
            const auto len = [](const SkeletonSatinCrossing& x) {
                return std::hypot(double(x.b.x.value - x.a.x.value),
                                  double(x.b.y.value - x.a.y.value));
            };
            if (len(c[i]) < 8'000.0 || len(c[i - 1]) < 8'000.0) {
                continue;
            }
            const double d = std::abs(
                std::remainder(angle_mod_pi(c[i]) - angle_mod_pi(c[i - 1]), std::numbers::pi));
            const double ds = std::hypot(
                (c[i].a.x.value + c[i].b.x.value - c[i - 1].a.x.value - c[i - 1].b.x.value) / 2.0,
                (c[i].a.y.value + c[i].b.y.value - c[i - 1].a.y.value - c[i - 1].b.y.value) / 2.0);
            if (ds > 50.0) {
                worst = std::max(worst, d * 180.0 / std::numbers::pi / (ds / 1000.0));
            }
        }
        return worst;
    };
    INFO("between bars: " << between(*before) << " -> " << between(*after) << " deg/mm");
    CHECK(between(*after) < between(*before));
    CHECK(after->diagnostics.coverage_ratio >= before->diagnostics.coverage_ratio - 0.005);
}

TEST_CASE("directional satin: regularized output is deterministic", "[directional_satin]") {
    for (const auto& c : regularization_cases()) {
        INFO(c.name);
        const auto a =
            generate_satin(SatinStrategy::Directional, c.region, with_rate(c.bars, 12.0));
        const auto b =
            generate_satin(SatinStrategy::Directional, c.region, with_rate(c.bars, 12.0));
        REQUIRE(a.has_value());
        REQUIRE(b.has_value());
        REQUIRE(a->columns.front().crossings.size() == b->columns.front().crossings.size());
        for (std::size_t i = 0; i < a->columns.front().crossings.size(); ++i) {
            CHECK(a->columns.front().crossings[i].a == b->columns.front().crossings[i].a);
            CHECK(a->columns.front().crossings[i].b == b->columns.front().crossings[i].b);
        }
    }
}

TEST_CASE("directional satin: bars closer than the rate allows are reported as a conflict",
          "[directional_satin][orientation]") {
    // 45° puis 135° à 4 mm : 22,5 °/mm requis, borne 12 °/mm. Les barreaux restent exacts.
    const std::vector<DirectionalBar> bars{{pt(6'000, 0), pt(10'000, 4'000)},
                                           {pt(14'000, 0), pt(10'100, 4'000)}};
    const auto r = generate_satin(SatinStrategy::Directional, band(), with_rate(bars, 12.0));
    REQUIRE(r.has_value());
    REQUIRE(r->columns.size() == 1);
    for (const auto& b : bars) {
        CHECK(has_crossing(*r, b.a, b.b));
    }
    std::string all;
    for (const auto& m : r->diagnostics.messages) {
        all += m + "\n";
    }
    INFO(all);
    CHECK(all.find("rotation plus rapide que la borne") != std::string::npos);
}

TEST_CASE("directional satin: regularization measurements", "[.measure][directional_satin]") {
    for (const auto& c : regularization_cases()) {
        const auto before =
            generate_satin(SatinStrategy::Directional, c.region, with_rate(c.bars, 0.0));
        const auto after =
            generate_satin(SatinStrategy::Directional, c.region, with_rate(c.bars, 12.0));
        const auto sb = orientation_stats(*before);
        const auto sa = orientation_stats(*after);
        WARN(c.name << ": max " << sb.max_rate_deg_per_mm << " -> " << sa.max_rate_deg_per_mm
                    << " deg/mm, p95 " << sb.p95_rate_deg_per_mm << " -> " << sa.p95_rate_deg_per_mm
                    << ", coverage " << before->diagnostics.coverage_ratio << " -> "
                    << after->diagnostics.coverage_ratio << ", crossings "
                    << before->columns.front().crossings.size() << " -> "
                    << after->columns.front().crossings.size() << ", adjusted "
                    << after->diagnostics.orientation_adjusted << ", partial "
                    << after->diagnostics.orientation_partial);
    }
}
