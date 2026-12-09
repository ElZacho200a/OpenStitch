// SPDX-License-Identifier: Apache-2.0
// SATIN-RECETTE-01 L0 : orientation des fils réellement émis (cas analytiques).
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <vector>

#include "openstitch/stitch_analysis/thread_orientation.hpp"

using namespace openstitch;
namespace sa = openstitch::stitch_analysis;
using stitch::CommandType;
using stitch::StitchCommand;
using stitch::StitchPass;

namespace {

constexpr double kPi = std::numbers::pi;
constexpr double kDegPerRad = 180.0 / kPi;

StitchCommand at(double x, double y, StitchPass pass = StitchPass::TopStitch,
                 CommandType type = CommandType::Stitch, std::uint64_t source = 1) {
    return StitchCommand{Vec2um{Micrometers{static_cast<std::int32_t>(std::lround(x))},
                                Micrometers{static_cast<std::int32_t>(std::lround(y))}},
                         type, ObjectId{source}, pass};
}

// Colonne droite horizontale : rail A en y = 0, rail B en y = width, pas `spacing` en x.
std::vector<StitchCommand> straight(int stations, double width, double spacing) {
    std::vector<StitchCommand> out;
    for (int i = 0; i < stations; ++i) {
        const double x = i * spacing;
        out.push_back(at(x, (i % 2 == 0) ? 0.0 : width));
    }
    return out;
}

// Éventail autour de l'origine : fils radiaux de r1 à r2, angle croissant de `step` rad par
// station, alternant intérieur/extérieur.
std::vector<StitchCommand> fan(int stations, double r1, double r2, double step) {
    std::vector<StitchCommand> out;
    for (int i = 0; i < stations; ++i) {
        const double a = i * step;
        const double r = (i % 2 == 0) ? r1 : r2;
        out.push_back(at(r * std::cos(a), r * std::sin(a)));
    }
    return out;
}

} // namespace

TEST_CASE("thread orientation: straight column has zero rotation", "[thread_orientation]") {
    const auto m = sa::thread_orientation(straight(40, 4'000.0, 400.0));
    CHECK(m.threads == 39);
    CHECK(m.chains == 1);
    CHECK(m.comparisons == 37);
    CHECK(m.max_deg_per_thread == Catch::Approx(0.0).margin(1e-9));
    CHECK(m.max_deg_per_mm == Catch::Approx(0.0).margin(1e-9));
    CHECK(m.over_threshold == 0);
}

TEST_CASE("thread orientation: fan rotation matches the analytic rate", "[thread_orientation]") {
    // Pas angulaire 1° par station ; fil i comparé au fil i + 2 : 2° d'écart. Les milieux des
    // fils sont au rayon moyen 5 mm, distants de 2 * 5 * sin(1°) ≈ 0,1745 mm : ≈ 11,46°/mm.
    const double step = kPi / 180.0;
    const auto m = sa::thread_orientation(fan(60, 3'000.0, 7'000.0, step));
    CHECK(m.max_deg_per_thread == Catch::Approx(2.0).margin(0.05));
    CHECK(m.p95_deg_per_thread == Catch::Approx(2.0).margin(0.05));
    const double expected = 2.0 / (2.0 * 5.0 * std::sin(step));
    CHECK(m.p95_deg_per_mm == Catch::Approx(expected).epsilon(0.01));
    CHECK(m.over_threshold == 0);

    // Sur un éventail, la vitesse vaut 1 / rayon (indépendante du pas angulaire) : au rayon
    // moyen 2 mm, ≈ 28,6°/mm, au-delà du seuil de 15°/mm.
    const auto fast = sa::thread_orientation(fan(60, 1'000.0, 3'000.0, step));
    CHECK(fast.p95_deg_per_mm == Catch::Approx(kDegPerRad / 2.0).epsilon(0.03));
    CHECK(fast.p95_deg_per_mm > 15.0);
    CHECK(fast.over_threshold == fast.comparisons);
}

TEST_CASE("thread orientation: angles wrap modulo 180 degrees", "[thread_orientation]") {
    // Fils à 179° puis 1° : 2° d'écart, pas 178°.
    std::vector<StitchCommand> c;
    const double r = 4'000.0;
    for (int i = 0; i < 6; ++i) {
        const double a = (i < 3 ? 179.0 : 181.0) * kPi / 180.0;
        const double x = i * 300.0;
        // Fil centré en (x, 0) orienté selon a ; alternance aller/retour.
        const double s = (i % 2 == 0) ? 1.0 : -1.0;
        c.push_back(at(x - s * r * std::cos(a) / 2.0, -s * r * std::sin(a) / 2.0));
        c.push_back(at(x + s * r * std::cos(a) / 2.0, s * r * std::sin(a) / 2.0));
    }
    const auto m = sa::thread_orientation(c);
    CHECK(m.max_deg_per_thread < 10.0);
}

TEST_CASE("thread orientation: split stitches count as one thread", "[thread_orientation]") {
    // Chaque fil de 8 mm est fractionné en deux segments colinéaires.
    const auto plain_points = straight(11, 8'000.0, 400.0);
    std::vector<StitchCommand> c;
    for (std::size_t i = 0; i < plain_points.size(); ++i) {
        if (i > 0) {
            const auto& a = plain_points[i - 1].pos;
            const auto& b = plain_points[i].pos;
            c.push_back(at((a.x.value + b.x.value) / 2.0, (a.y.value + b.y.value) / 2.0));
        }
        c.push_back(plain_points[i]);
    }
    const auto split = sa::thread_orientation(c);
    const auto plain = sa::thread_orientation(straight(11, 8'000.0, 400.0));
    CHECK(split.threads == plain.threads);
    CHECK(split.max_deg_per_thread == Catch::Approx(plain.max_deg_per_thread).margin(0.5));
}

TEST_CASE("thread orientation: jumps, other passes and short threads break chains",
          "[thread_orientation]") {
    auto c = straight(10, 4'000.0, 400.0);
    // Une sous-couche au milieu, puis une reprise à 90° : pas de comparaison à travers.
    c.push_back(at(4'000.0, 2'000.0, StitchPass::Underlay));
    for (int i = 0; i < 10; ++i) {
        c.push_back(at(10'000.0 + ((i % 2 == 0) ? 0.0 : 4'000.0), i * 400.0));
    }
    const auto m = sa::thread_orientation(c);
    CHECK(m.chains == 2);
    CHECK(m.max_deg_per_thread == Catch::Approx(0.0).margin(1e-9));

    auto j = straight(10, 4'000.0, 400.0);
    j.push_back(at(0.0, 0.0, StitchPass::TopStitch, CommandType::Jump));
    CHECK(sa::thread_orientation(j).chains == 1);

    // Fils de 0,45 mm (sous le seuil de 0,5 mm) : aucune chaîne mesurable.
    CHECK(sa::thread_orientation(straight(20, 200.0, 400.0)).comparisons == 0);
}

TEST_CASE("thread orientation: per object split never joins interleaved objects",
          "[thread_orientation]") {
    stitch::StitchSequence seq;
    for (int i = 0; i < 6; ++i) {
        seq.commands.push_back(at(i * 400.0, (i % 2 == 0) ? 0.0 : 4'000.0));
    }
    // Objet 2 entre deux moitiés de l'objet 1 : la seconde moitié repart à 90°.
    seq.commands.push_back(at(50'000.0, 0.0, StitchPass::TopStitch, CommandType::Stitch, 2));
    seq.commands.push_back(at(51'000.0, 0.0, StitchPass::TopStitch, CommandType::Stitch, 2));
    for (int i = 0; i < 6; ++i) {
        seq.commands.push_back(at(10'000.0 + ((i % 2 == 0) ? 0.0 : 4'000.0), i * 400.0));
    }
    const auto by = sa::thread_orientation_by_object(seq);
    REQUIRE(by.count(1) == 1);
    CHECK(by.at(1).chains == 2);
    CHECK(by.at(1).max_deg_per_thread == Catch::Approx(0.0).margin(1e-9));
    REQUIRE(by.count(2) == 1);
    CHECK(by.at(2).comparisons == 0);
}

TEST_CASE("thread orientation: result is deterministic", "[thread_orientation]") {
    const auto c = fan(80, 2'000.0, 6'000.0, 0.03);
    CHECK(sa::thread_orientation(c) == sa::thread_orientation(c));
}
