// SPDX-License-Identifier: Apache-2.0
// Tests analytiques du solveur commun d'orientation des satins (SATIN-ORIENT-01 L2) :
// borne de vitesse de rotation, ancres exactes, conflits rendus, modulo pi, axe ferme,
// inversion du parcours, pas non uniforme, determinisme.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

#include "axis.hpp"
#include "axis_sampler.hpp"
#include "orientation.hpp"
#include "orientation_solver.hpp"

using namespace openstitch::auto_satin::detail;
using Catch::Approx;

namespace {

constexpr double kDeg = std::numbers::pi / 180.0;
constexpr double kRate15 = 15.0 * kDeg / 1000.0; // 15 deg/mm en rad/um

std::vector<double> grid(double length_um, double step_um) {
    std::vector<double> s;
    for (double v = 0.0; v <= length_um + 1e-9; v += step_um) {
        s.push_back(v);
    }
    return s;
}

// Plus grande vitesse |dx/ds| entre stations voisines (rad/um).
double max_rate(const std::vector<double>& s, const std::vector<double>& x) {
    double r = 0.0;
    for (std::size_t i = 1; i < s.size(); ++i) {
        if (s[i] - s[i - 1] > 1e-9) {
            r = std::max(r, std::abs(x[i] - x[i - 1]) / (s[i] - s[i - 1]));
        }
    }
    return r;
}

OrientationSolverParams rate(double r) {
    OrientationSolverParams p;
    p.max_rate_rad_per_um = r;
    return p;
}

} // namespace

TEST_CASE("orientation solver: straight noisy axis becomes a stable plateau",
          "[auto_satin][orientation_solver]") {
    const auto s = grid(20000.0, 100.0);
    std::vector<double> t(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        // Bruit deterministe de +/- 6 deg a 0,2 mm de periode (60 deg/mm) autour de 90 deg.
        t[i] = 90.0 * kDeg + ((i % 2 == 0) ? 6.0 : -6.0) * kDeg;
    }
    const auto sol = solve_orientation(s, t, {}, rate(kRate15));
    REQUIRE(sol.angle.size() == s.size());
    CHECK(max_rate(s, sol.angle) <= kRate15 * (1.0 + 1e-9));
    CHECK(sol.max_rate_rad_per_um <= kRate15 * (1.0 + 1e-9));
    // Le milieu des enveloppes ramene le bruit sur sa valeur moyenne, loin des bouts.
    for (std::size_t i = 10; i + 10 < s.size(); ++i) {
        CHECK(sol.angle[i] == Approx(90.0 * kDeg).margin(1.0 * kDeg));
    }
    CHECK(sol.conflicts.empty());
}

TEST_CASE("orientation solver: a slow curve is returned unchanged",
          "[auto_satin][orientation_solver]") {
    const auto s = grid(10000.0, 100.0);
    std::vector<double> t(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        t[i] = 10.0 * kDeg + 8.0 * kDeg * s[i] / 1000.0 + 3.0 * kDeg * std::sin(s[i] / 2000.0);
    }
    const auto sol = solve_orientation(s, t, {}, rate(kRate15));
    for (std::size_t i = 0; i < s.size(); ++i) {
        CHECK(sol.angle[i] == Approx(t[i]).margin(1e-9));
    }
    CHECK(sol.adjusted == 0);
}

TEST_CASE("orientation solver: a 90 degree turn too short is spread symmetrically",
          "[auto_satin][orientation_solver]") {
    // Rupture brutale de 0 a 90 deg a s = 10 mm : la borne exige au moins 6 mm a 15 deg/mm.
    const auto s = grid(20000.0, 100.0);
    std::vector<double> t(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        t[i] = s[i] < 10000.0 ? 0.0 : 90.0 * kDeg;
    }
    const auto sol = solve_orientation(s, t, {}, rate(kRate15));
    CHECK(max_rate(s, sol.angle) <= kRate15 * (1.0 + 1e-9));
    // Transition anticipee : la rotation commence avant la rupture et finit apres.
    const auto at = [&](double v) { return sol.angle[static_cast<std::size_t>(v / 100.0)]; };
    CHECK(at(4000.0) == Approx(0.0).margin(1e-9));
    CHECK(at(7000.0) > 1.0 * kDeg);
    CHECK(at(13000.0) < 89.0 * kDeg);
    CHECK(at(16000.0) == Approx(90.0 * kDeg).margin(1e-9));
    // Ecart maximal minimal : la moitie du saut.
    CHECK(sol.max_deviation_rad == Approx(45.0 * kDeg).margin(1.0 * kDeg));
}

TEST_CASE("orientation solver: 179 then 1 degree is a 2 degree change, not 178",
          "[auto_satin][orientation_solver]") {
    const auto s = grid(5000.0, 100.0);
    std::vector<double> t(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        t[i] = (i < s.size() / 2 ? 179.0 : 1.0) * kDeg;
    }
    const auto sol = solve_orientation(s, t, {}, rate(kRate15));
    // 2 deg en un pas de 0,1 mm (20 deg/mm) : seul ce pas est etale, sur moins de 0,2 mm.
    CHECK(sol.max_deviation_rad <= 1.0 * kDeg + 1e-9);
    for (std::size_t i = 0; i < s.size(); ++i) {
        CHECK(std::abs(wrap_half_pi(sol.angle[i] - t[i])) <= 1.0 * kDeg + 1e-9);
    }
    CHECK(max_rate(s, sol.angle) <= kRate15 * (1.0 + 1e-9));
}

TEST_CASE("orientation solver: exact anchors are honoured and keep the bound",
          "[auto_satin][orientation_solver]") {
    const auto s = grid(20000.0, 100.0);
    const std::vector<double> t(s.size(), 90.0 * kDeg);
    // Guide a 60 deg a 10 mm : atteignable (30 deg en 2 mm a 15 deg/mm).
    const std::vector<OrientationAnchor> anchors{{100, 60.0 * kDeg, 0.0}};
    const auto sol = solve_orientation(s, t, anchors, rate(kRate15));
    CHECK(sol.angle[100] == Approx(60.0 * kDeg).margin(1e-12));
    CHECK(max_rate(s, sol.angle) <= kRate15 * (1.0 + 1e-9));
    CHECK(sol.conflicts.empty());
    CHECK(sol.angle[0] == Approx(90.0 * kDeg).margin(1e-9));
    CHECK(sol.angle[200] == Approx(90.0 * kDeg).margin(1e-9));
}

TEST_CASE("orientation solver: incompatible anchors are reported, never silently violated",
          "[auto_satin][orientation_solver]") {
    const auto s = grid(10000.0, 100.0);
    const std::vector<double> t(s.size(), 0.0);
    // 0 deg a 4 mm puis 80 deg a 5 mm : 80 deg/mm requis entre les deux guides.
    const std::vector<OrientationAnchor> anchors{{40, 0.0, 0.0}, {50, 80.0 * kDeg, 0.0}};
    const auto sol = solve_orientation(s, t, anchors, rate(kRate15));
    REQUIRE(sol.conflicts.size() == 1);
    CHECK(sol.conflicts[0].first_anchor == 0);
    CHECK(sol.conflicts[0].second_anchor == 1);
    CHECK(sol.conflicts[0].required_rate_rad_per_um * 1000.0 / kDeg == Approx(80.0).epsilon(1e-6));
    // Les deux guides sont tenus exactement ; la borne n'est relevee qu'entre eux.
    CHECK(sol.angle[40] == Approx(0.0).margin(1e-9));
    CHECK(sol.angle[50] == Approx(80.0 * kDeg).margin(1e-9));
    for (std::size_t i = 1; i < s.size(); ++i) {
        const double r = std::abs(sol.angle[i] - sol.angle[i - 1]) / 100.0;
        if (i <= 40 || i > 50) {
            CHECK(r <= kRate15 * (1.0 + 1e-9));
        }
    }
    CHECK(sol.max_rate_rad_per_um * 1000.0 / kDeg == Approx(80.0).epsilon(1e-6));
}

TEST_CASE("orientation solver: anchor tolerance absorbs a conflict",
          "[auto_satin][orientation_solver]") {
    const auto s = grid(10000.0, 100.0);
    const std::vector<double> t(s.size(), 0.0);
    // 40 deg en 1 mm, mais +/- 15 deg de tolerance de chaque cote : 10 deg suffisent.
    const std::vector<OrientationAnchor> anchors{{40, 0.0, 15.0 * kDeg},
                                                 {50, 40.0 * kDeg, 15.0 * kDeg}};
    const auto sol = solve_orientation(s, t, anchors, rate(kRate15));
    CHECK(sol.conflicts.empty());
    CHECK(max_rate(s, sol.angle) <= kRate15 * (1.0 + 1e-9));
    CHECK(std::abs(sol.angle[40]) <= 15.0 * kDeg + 1e-9);
    CHECK(std::abs(sol.angle[50] - 40.0 * kDeg) <= 15.0 * kDeg + 1e-9);
}

TEST_CASE("orientation solver: reversing the path gives the mirrored solution",
          "[auto_satin][orientation_solver]") {
    // Pas non uniforme et cible quelconque.
    std::vector<double> s{0.0};
    for (int i = 1; i < 300; ++i) {
        s.push_back(s.back() + 40.0 + 70.0 * ((i * 37) % 11) / 10.0);
    }
    std::vector<double> t(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        t[i] = std::sin(s[i] / 900.0) * 1.2 + ((i * 13) % 7 == 0 ? 0.4 : 0.0);
    }
    const std::vector<OrientationAnchor> anchors{{120, 0.3, 0.0}};
    const auto fwd = solve_orientation(s, t, anchors, rate(kRate15));
    std::vector<double> sr(s.size());
    std::vector<double> tr(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        sr[i] = s.back() - s[s.size() - 1 - i];
        tr[i] = t[s.size() - 1 - i];
    }
    const std::vector<OrientationAnchor> ranchors{{s.size() - 1 - 120, 0.3, 0.0}};
    const auto rev = solve_orientation(sr, tr, ranchors, rate(kRate15));
    for (std::size_t i = 0; i < s.size(); ++i) {
        CHECK(fwd.angle[i] == Approx(rev.angle[s.size() - 1 - i]).margin(1e-9));
    }
    CHECK(max_rate(s, fwd.angle) <= kRate15 * (1.0 + 1e-9));
}

TEST_CASE("orientation solver: closed loop keeps its winding and a seamless bound",
          "[auto_satin][orientation_solver]") {
    // Anneau de rayon 12 mm : la perpendiculaire tourne de 360 deg sur 75,4 mm (4,8 deg/mm),
    // plus un saut parasite de 40 deg sur une station.
    const double period = 2.0 * std::numbers::pi * 12000.0;
    std::vector<double> s;
    std::vector<double> t;
    const int n = 754;
    for (int i = 0; i < n; ++i) {
        s.push_back(period * i / n);
        const double a = 2.0 * std::numbers::pi * i / n + std::numbers::pi / 2.0;
        t.push_back(std::remainder(a + (i == 300 ? 40.0 * kDeg : 0.0), std::numbers::pi));
    }
    OrientationSolverParams p = rate(kRate15);
    p.periodic = true;
    p.period_um = period;
    const auto sol = solve_orientation(s, t, {}, p);
    CHECK(sol.winding_rad == Approx(2.0 * std::numbers::pi).margin(1e-9));
    CHECK_FALSE(sol.winding_exceeds_rate);
    CHECK(sol.max_rate_rad_per_um <= kRate15 * (1.0 + 1e-9));
    // Couture : la derniere station rejoint la premiere (decalee d'un tour) a la borne pres.
    const double seam = std::abs(sol.angle.front() + sol.winding_rad - sol.angle.back());
    CHECK(seam <= kRate15 * (period - s.back()) * (1.0 + 1e-9));
    // Loin du saut, l'orientation est celle de la cible.
    CHECK(std::abs(wrap_half_pi(sol.angle[100] - t[100])) < 1e-9);
    const OrientationField field(s, sol.angle, true, period, sol.winding_rad);
    CHECK(std::abs(wrap_half_pi(field.at(s[100] + period) - t[100])) < 1e-9);
    CHECK(std::abs(wrap_half_pi(field.at(s[100] - 3.0 * period) - t[100])) < 1e-9);
}

TEST_CASE("orientation solver: closed loop whose winding exceeds the bound is flagged",
          "[auto_satin][orientation_solver]") {
    // Cercle de rayon 1 mm : 57 deg/mm en moyenne, au-dela de 15 deg/mm.
    const double period = 2.0 * std::numbers::pi * 1000.0;
    std::vector<double> s;
    std::vector<double> t;
    for (int i = 0; i < 63; ++i) {
        s.push_back(period * i / 63);
        t.push_back(std::remainder(2.0 * std::numbers::pi * i / 63, std::numbers::pi));
    }
    OrientationSolverParams p = rate(kRate15);
    p.periodic = true;
    p.period_um = period;
    const auto sol = solve_orientation(s, t, {}, p);
    CHECK(sol.winding_exceeds_rate);
    CHECK(std::abs(sol.winding_rad) == Approx(2.0 * std::numbers::pi).margin(1e-9));
}

TEST_CASE("orientation solver: width-dependent step rate is respected",
          "[auto_satin][orientation_solver]") {
    const auto s = grid(10000.0, 100.0);
    std::vector<double> t(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        t[i] = s[i] < 5000.0 ? 0.0 : 30.0 * kDeg;
    }
    OrientationSolverParams p = rate(kRate15);
    p.step_rate_rad_per_um.assign(s.size(), kRate15 / 3.0); // colonne large : 5 deg/mm
    const auto sol = solve_orientation(s, t, {}, p);
    CHECK(max_rate(s, sol.angle) <= kRate15 / 3.0 * (1.0 + 1e-9));
}

TEST_CASE("orientation solver: deterministic and degenerate inputs",
          "[auto_satin][orientation_solver]") {
    const auto s = grid(3000.0, 70.0);
    std::vector<double> t(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        t[i] = std::fmod(static_cast<double>(i * 7919 % 101) * 0.031, std::numbers::pi);
    }
    const std::vector<OrientationAnchor> anchors{{5, 1.0, 0.0}, {30, 2.5, 0.1}};
    const auto a = solve_orientation(s, t, anchors, rate(kRate15));
    const auto b = solve_orientation(s, t, anchors, rate(kRate15));
    CHECK(a.angle == b.angle);
    CHECK(a.conflicts.size() == b.conflicts.size());

    CHECK(solve_orientation({}, {}, {}, rate(kRate15)).angle.empty());
    const std::vector<double> one{0.0};
    const std::vector<double> oneT{0.7};
    CHECK(solve_orientation(one, oneT, {}, rate(kRate15)).angle == oneT);
    // Deux ancres incompatibles a la meme station : la seconde est abandonnee, conflit infini.
    const std::vector<OrientationAnchor> same{{3, 0.0, 0.0}, {3, 1.0, 0.0}};
    const auto c = solve_orientation(s, t, same, rate(kRate15));
    REQUIRE(c.conflicts.size() == 1);
    CHECK(std::isinf(c.conflicts[0].required_rate_rad_per_um));
    CHECK(wrap_half_pi(c.angle[3]) == Approx(0.0).margin(1e-12));
}

TEST_CASE("axis sampler: regularized orientation bounds the chord rotation",
          "[auto_satin][orientation_solver]") {
    // Bande droite de 4 mm dont l'axe porte un crochet de 30 deg sur 0,6 mm : sans
    // regularisation, les cordes suivent le crochet ; avec, la rotation reste sous la borne.
    const Poly band{{0.0, -2000.0}, {20000.0, -2000.0}, {20000.0, 2000.0}, {0.0, 2000.0}};
    std::vector<P2> raw;
    for (double x = 1000.0; x <= 19000.0; x += 50.0) {
        const double y = (x > 9700.0 && x < 10300.0) ? (x - 9700.0) * 0.577 : 0.0;
        raw.push_back({x, x >= 10300.0 ? 0.0 : y});
    }
    AxisParams ap;
    ap.smooth_passes = 0;
    const Axis axis = Axis::build(raw, ap);
    REQUIRE_FALSE(axis.empty());
    SamplerParams sp;
    sp.max_rate_deg_per_mm = 15.0;
    const auto out = sample_axis(axis, {band}, OrientationKeys{}, sp);
    REQUIRE(out.samples.size() > 10);
    double worst = 0.0;
    for (std::size_t i = 1; i < out.samples.size(); ++i) {
        const auto& p = out.samples[i - 1];
        const auto& q = out.samples[i];
        const double ds = q.s - p.s;
        if (ds > 1.0) {
            worst = std::max(worst, std::abs(wrap_half_pi(q.g - p.g)) / ds);
        }
    }
    CHECK(worst <= kRate15 * 1.02);
    CHECK(out.diagnostics.orientation_adjusted > 0);
    CHECK(out.diagnostics.orientation_conflicts == 0);

    SamplerParams off;
    const auto raw_out = sample_axis(axis, {band}, OrientationKeys{}, off);
    double rawWorst = 0.0;
    for (std::size_t i = 1; i < raw_out.samples.size(); ++i) {
        const auto& p = raw_out.samples[i - 1];
        const auto& q = raw_out.samples[i];
        if (q.s - p.s > 1.0) {
            rawWorst = std::max(rawWorst, std::abs(wrap_half_pi(q.g - p.g)) / (q.s - p.s));
        }
    }
    CHECK(rawWorst > kRate15 * 1.5);
}

// --- Corrections de relecture (PR d'integration satin) ---------------------------------------

TEST_CASE("orientation solver: closed loop with conflicting anchors never hides the seam",
          "[auto_satin][orientation_solver]") {
    // Anneau ; deux ancres exactes incompatibles juste avant et juste apres la couture.
    const double period = 40000.0;
    std::vector<double> s;
    std::vector<double> t;
    const int n = 400;
    for (int i = 0; i < n; ++i) {
        s.push_back(period * i / n);
        t.push_back(0.0);
    }
    OrientationSolverParams p = rate(kRate15);
    p.periodic = true;
    p.period_um = period;
    const std::vector<OrientationAnchor> anchors{{2, 80.0 * kDeg, 0.0}, {n - 3, 0.0, 0.0}};
    const auto sol = solve_orientation(s, t, anchors, p);
    REQUIRE_FALSE(sol.conflicts.empty());
    const double seamDs = period - s.back();
    const double seamRate =
        std::abs(sol.angle.front() + sol.winding_rad - sol.angle.back()) / seamDs;
    if (seamRate > kRate15 * (1.0 + 1e-6)) {
        double reported = 0.0;
        for (const auto& c : sol.conflicts) {
            reported = std::max(reported, c.required_rate_rad_per_um);
        }
        CHECK(reported >= seamRate * (1.0 - 1e-6));
    }
    CHECK(std::abs(wrap_half_pi(sol.angle[2] - 80.0 * kDeg)) < 1e-9);
    CHECK(std::abs(wrap_half_pi(sol.angle[n - 3])) < 1e-9);
}

namespace {

// Demi-anneau : colonne de 1,5 mm de large autour d'un arc de rayon 2 mm.
Poly half_ring(double r_in, double r_out) {
    Poly poly;
    for (int k = 0; k <= 60; ++k) {
        const double a = std::numbers::pi * k / 60.0;
        poly.push_back({r_out * std::cos(a), r_out * std::sin(a)});
    }
    for (int k = 60; k >= 0; --k) {
        const double a = std::numbers::pi * k / 60.0;
        poly.push_back({r_in * std::cos(a), r_in * std::sin(a)});
    }
    return poly;
}

double worst_perpendicular_gap_deg(const SamplerResult& out) {
    double worst = 0.0;
    for (const auto& q : out.samples) {
        // Sur l'arc, la perpendiculaire a l'axe est radiale : |sin(g - alpha)| = 1.
        const double d = std::abs(std::abs(std::sin(q.g - q.alpha)) - 1.0);
        worst = std::max(worst, std::acos(std::clamp(1.0 - d, -1.0, 1.0)) / kDeg);
    }
    return worst;
}

} // namespace

TEST_CASE("axis sampler: a tight but valid arc keeps perpendicular threads",
          "[auto_satin][orientation_solver]") {
    // Rayon de courbure 2 mm > 1,5 x demi-largeur (0,75 mm) : la perpendiculaire est valide et
    // tourne a 28,6 deg/mm, au-dela de la borne de 12 deg/mm. La borne suit alors la courbure.
    const Poly ring = half_ring(1250.0, 2750.0);
    std::vector<P2> raw;
    for (int k = 4; k <= 56; ++k) {
        const double a = std::numbers::pi * k / 60.0;
        raw.push_back({2000.0 * std::cos(a), 2000.0 * std::sin(a)});
    }
    AxisParams ap;
    ap.smooth_passes = 0;
    const Axis axis = Axis::build(raw, ap);
    REQUIRE_FALSE(axis.empty());
    SamplerParams sp;
    sp.max_rate_deg_per_mm = 12.0;
    const auto follow = sample_axis(axis, {ring}, OrientationKeys{}, sp);
    REQUIRE(follow.samples.size() > 5);
    CHECK(worst_perpendicular_gap_deg(follow) < 8.0);

    // Borne absolue (ancien comportement) : les fils ne suivent plus la perpendiculaire.
    sp.follow_curve_radius_ratio = 0.0;
    const auto rigid = sample_axis(axis, {ring}, OrientationKeys{}, sp);
    CHECK(worst_perpendicular_gap_deg(rigid) > worst_perpendicular_gap_deg(follow) + 5.0);
}

TEST_CASE("axis sampler: two guides at the same abscissa are a declared conflict",
          "[auto_satin][orientation_solver]") {
    const Poly band{{0.0, -2000.0}, {20000.0, -2000.0}, {20000.0, 2000.0}, {0.0, 2000.0}};
    std::vector<P2> raw;
    for (double x = 1000.0; x <= 19000.0; x += 100.0) {
        raw.push_back({x, 0.0});
    }
    AxisParams ap;
    ap.smooth_passes = 0;
    const Axis axis = Axis::build(raw, ap);
    REQUIRE_FALSE(axis.empty());
    OrientationKeys keys;
    keys.keys.push_back({9000.0, true, 80.0 * kDeg});
    keys.keys.push_back({9000.0, true, 100.0 * kDeg});
    keys.alpha = {0.0, 0.0};
    SamplerParams sp;
    sp.max_rate_deg_per_mm = 12.0;
    const auto out = sample_axis(axis, {band}, keys, sp);
    CHECK(out.diagnostics.orientation_conflicts >= 1);
    CHECK(std::isinf(out.diagnostics.orientation_conflict_rate_deg_per_mm));
}
