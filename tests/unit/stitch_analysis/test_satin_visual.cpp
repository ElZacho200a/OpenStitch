// SPDX-License-Identifier: Apache-2.0
// SATIN-RECETTE-01 : chaque défaut visuel est fabriqué, puis doit être le seul relevé.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <functional>
#include <numbers>
#include <string_view>
#include <vector>

#include "openstitch/stitch_analysis/satin_visual.hpp"

using namespace openstitch;
namespace sa = openstitch::stitch_analysis;
using Catch::Approx;
using stitch::CommandType;
using stitch::StitchCommand;
using stitch::StitchPass;
using Defects = std::vector<std::string_view>;
using Commands = std::vector<StitchCommand>;

namespace {

struct Mm {
    double x;
    double y;
};

Vec2um um(Mm p) {
    return {Micrometers{static_cast<std::int32_t>(std::lround(p.x * 1000.0))},
            Micrometers{static_cast<std::int32_t>(std::lround(p.y * 1000.0))}};
}

void sew(Commands& out, const std::vector<Mm>& points, StitchPass pass = StitchPass::TopStitch) {
    out.push_back({um(points.front()), CommandType::Jump, ObjectId{1}, pass});
    for (const Mm p : points) {
        out.push_back({um(p), CommandType::Stitch, ObjectId{1}, pass});
    }
}

// Zigzag vertical de `from` à `to`, bords donnés en fonction de x.
Commands band(
    double from, double to, double step = 0.4,
    const std::function<double(double)>& high = [](double) { return 4.0; },
    const std::function<double(double)>& low = [](double) { return 0.0; }) {
    std::vector<Mm> points;
    const int n = static_cast<int>(std::lround((to - from) / step));
    for (int k = 0; k <= n; ++k) {
        const double x = from + step * k;
        points.push_back({x, low(x)});
        points.push_back({x, high(x)});
    }
    Commands out;
    sew(out, points);
    return out;
}

Commands operator+(Commands a, const Commands& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

geometry::Path ring(const std::vector<Mm>& points) {
    geometry::Path path;
    path.closed = true;
    for (const Mm p : points) {
        path.nodes.push_back({um(p)});
    }
    return path;
}

std::vector<geometry::PathSet> shape(const std::vector<Mm>& outer) {
    return {geometry::PathSet{ring(outer), {}}};
}

const auto kRect = shape({{0, 0}, {20, 0}, {20, 4}, {0, 4}});

} // namespace

TEST_CASE("Satin visuel : une bande propre n'a aucun defaut", "[satin-visual]") {
    const auto m = sa::satin_visual(band(0, 20), kRect);
    REQUIRE(m);
    CHECK(sa::satin_defects(*m).empty());
    CHECK(sa::satin_severity(*m) == 0.0);
    CHECK(m->gap_mm < 0.05);
    CHECK(m->spill_mm < 1e-6);
    CHECK(m->break_ratio == 0.0);
    CHECK(m->density_peak < 1.15);
}

TEST_CASE("Satin visuel : un bout nu est un trou de profondeur connue", "[satin-visual]") {
    const auto m = sa::satin_visual(band(0, 19.2), kRect); // 0,8 mm nu, moins le rayon du fil
    REQUIRE(m);
    CHECK(m->gap_mm == Approx(0.6).margin(0.01));
    CHECK(sa::satin_defects(*m) == Defects{"gap_mm"});
    CHECK(sa::satin_severity(*m) == Approx(3.0).margin(0.05));

    // Même mesure quelle que soit l'orientation de la forme.
    const auto turn = [](Vec2um v) {
        const double a = 33.0 * std::numbers::pi / 180.0;
        const double x = v.x.value;
        const double y = v.y.value;
        return um({(x * std::cos(a) - y * std::sin(a)) / 1000.0,
                   (x * std::sin(a) + y * std::cos(a)) / 1000.0});
    };
    auto commands = band(0, 19.2);
    for (auto& c : commands) {
        c.pos = turn(c.pos);
    }
    auto turned = kRect;
    for (auto& n : turned.front().outer.nodes) {
        n.pos = turn(n.pos);
    }
    const auto r = sa::satin_visual(commands, turned);
    REQUIRE(r);
    CHECK(r->gap_mm == Approx(0.6).margin(0.01));
    CHECK(sa::satin_defects(*r) == Defects{"gap_mm"});
}

TEST_CASE("Satin visuel : un disque cousu droit est un satin parfait", "[satin-visual]") {
    for (const double radius : {1.0, 2.0, 5.0}) {
        CAPTURE(radius);
        std::vector<Mm> outline;
        for (int k = 0; k < 96; ++k) {
            const double a = k * std::numbers::pi / 48.0;
            outline.push_back({radius * std::cos(a), radius * std::sin(a)});
        }
        const auto half = [radius](double x) { return std::sqrt(radius * radius - x * x); };
        const auto m = sa::satin_visual(
            band(0.2 - radius, radius - 0.2, 0.4, half, [&](double x) { return -half(x); }),
            shape(outline));
        REQUIRE(m);
        CHECK(sa::satin_defects(*m).empty());
    }
}

TEST_CASE("Satin visuel : une pointe plus fine que le fil n'est pas un trou", "[satin-visual]") {
    const auto tip = [](double end) {
        return *sa::satin_visual(band(
                                     0, end, 0.4, [](double x) { return 1 - x / 10; },
                                     [](double x) { return x / 10 - 1; }),
                                 shape({{0, -1}, {10, 0}, {0, 1}}));
    };
    CHECK(tip(8.0).gap_mm <= 0.2);
    CHECK(tip(6.8).gap_mm > 0.2);
}

TEST_CASE("Satin visuel : debord, cassure, paquet et fil couche", "[satin-visual]") {
    const auto wide = sa::satin_visual(band(0, 20, 0.4, [](double) { return 4.5; }), kRect);
    REQUIRE(wide);
    CHECK(wide->spill_mm == Approx(0.5).margin(0.01));
    CHECK(sa::satin_defects(*wide) == Defects{"spill_mm"});

    std::vector<Mm> across; // seconde moitié cousue en travers de la première
    for (int k = 0; k <= 10; ++k) {
        across.push_back({10.0, 0.4 * k});
        across.push_back({20.0, 0.4 * k});
    }
    Commands blocks = band(0, 10);
    sew(blocks, across);
    const auto broken = sa::satin_visual(blocks, kRect);
    REQUIRE(broken);
    CHECK(broken->break_ratio > 0.02);

    const auto packed = sa::satin_visual(band(0, 8) + band(8.1, 12, 0.1) + band(12.4, 20), kRect);
    REQUIRE(packed);
    CHECK(packed->density_peak > 2.0);
    CHECK(sa::satin_defects(*packed) == Defects{"density_peak"});

    std::vector<Mm> lying;
    for (double x = 0; x <= 12; x += 0.8) {
        lying.push_back({x, 0.0});
        lying.push_back({x + 8.0, 4.0});
    }
    Commands slanted;
    sew(slanted, lying);
    const auto oblique = sa::satin_visual(slanted, kRect);
    REQUIRE(oblique);
    CHECK(oblique->oblique_ratio > 0.8);
}

TEST_CASE("Satin visuel : l'aller-retour d'un zigzag etroit n'est pas une cassure",
          "[satin-visual]") {
    // 1 mm de large : aller et retour à 22° l'un de l'autre, reflet pourtant uniforme.
    const auto m = sa::satin_visual(band(0, 10, 0.4, [](double) { return 1.0; }),
                                    shape({{0, 0}, {10, 0}, {10, 1}, {0, 1}}));
    REQUIRE(m);
    CHECK(m->break_ratio == 0.0);
}

TEST_CASE("Satin visuel : une colonne d'un seul fil couvre le tissu", "[satin-visual]") {
    // Bande cousue jusqu'à x = 19,2 mm, puis un fil isolé, après un saut, au bord.
    Commands sewn = band(0, 19.2);
    CHECK(sa::satin_visual(sewn, kRect)->gap_mm > 0.5);
    sew(sewn, {{19.7, 0.0}, {19.7, 4.0}});
    const auto m = sa::satin_visual(sewn, kRect);
    REQUIRE(m);
    CHECK(m->gap_mm < 0.2);
    CHECK(sa::satin_defects(*m).empty());
}

TEST_CASE("Satin visuel : un anneau serre tourne sans casser", "[satin-visual]") {
    // Rayon intérieur 0,5 mm : à 0,5 mm de distance, les fils ont déjà tourné de plus de 25°.
    std::vector<Mm> outer;
    std::vector<Mm> inner;
    std::vector<Mm> threads;
    constexpr int kSteps = 32;
    for (int k = 0; k <= kSteps; ++k) {
        const double a = 2.0 * std::numbers::pi * k / kSteps;
        const Mm in{0.5 * std::cos(a), 0.5 * std::sin(a)};
        const Mm out{2.0 * std::cos(a), 2.0 * std::sin(a)};
        threads.push_back(in);
        threads.push_back(out);
        if (k < kSteps) {
            inner.push_back(in);
            outer.push_back(out);
        }
    }
    auto region = shape(outer);
    region.front().holes.push_back(ring(inner));
    Commands turning;
    sew(turning, threads);
    const auto m = sa::satin_visual(turning, region);
    REQUIRE(m);
    CHECK(m->break_ratio < 0.01);

    // Cousu d'un seul tenant, un changement brusque de direction reste une cassure.
    std::vector<Mm> bend;
    for (int k = 0; k <= 25; ++k) {
        bend.push_back({0.4 * k, 0.0});
        bend.push_back({0.4 * k, 4.0});
    }
    for (int k = 0; k <= 10; ++k) {
        bend.push_back({10.4, 0.4 * k});
        bend.push_back({20.0, 0.4 * k});
    }
    Commands sharp;
    sew(sharp, bend);
    const auto broken = sa::satin_visual(sharp, kRect);
    REQUIRE(broken);
    CHECK(broken->break_ratio > 0.02);
}

TEST_CASE("Satin visuel : points d'arret, sous-couche et fil fractionne", "[satin-visual]") {
    Commands noisy;
    sew(noisy, {{0, 2}, {10, 2}, {20, 2.1}}, StitchPass::Underlay);
    sew(noisy, {{0, 2}, {0.8, 2}, {0, 2}, {0.8, 2}, {0, 2}});
    std::vector<Mm> split;
    for (int k = 0; k <= 50; ++k) {
        const double x = 0.4 * k;
        split.insert(split.end(), {{x, 0.0}, {x, 2.5}, {x, 4.0}});
    }
    sew(noisy, split);
    CHECK(sa::satin_visual(noisy, kRect) == sa::satin_visual(band(0, 20), kRect));
}

TEST_CASE("Satin visuel : le fil qui part d'un point d'arret compte", "[satin-visual]") {
    // Finition du projet : arrêt inséré après le premier point, sur le trajet du premier fil.
    auto commands = band(0, 20);
    const auto lock = [](double y) {
        return StitchCommand{um({0.0, y}), CommandType::Stitch, ObjectId{1}, StitchPass::Lock};
    };
    commands.insert(commands.begin() + 2, {lock(0.8), lock(0.0), lock(0.8), lock(0.0)});
    CHECK(sa::satin_visual(commands, kRect) == sa::satin_visual(band(0, 20), kRect));
}

TEST_CASE("Satin visuel : un trou de la forme n'est pas un trou du satin", "[satin-visual]") {
    auto holed = kRect;
    holed.front().holes.push_back(ring({{9, 1}, {9, 3}, {11, 3}, {11, 1}}));
    const auto around = band(0, 9) + band(11, 20) + band(9, 11, 0.4, [](double) { return 1.0; }) +
                        band(9, 11, 0.4, [](double) { return 4.0; }, [](double) { return 3.0; });
    const auto m = sa::satin_visual(around, holed);
    REQUIRE(m);
    CHECK(m->gap_mm < 0.05);
}

TEST_CASE("Satin visuel : rien a mesurer", "[satin-visual]") {
    CHECK_FALSE(sa::satin_visual({}, kRect));
    CHECK_FALSE(sa::satin_visual(band(0, 20), {}));
}

TEST_CASE("trou d'un remplissage en rangees, qui n'a pas de traversees de zigzag") {
    const auto area = shape({{0, 0}, {8, 0}, {8, 4}, {0, 4}});
    const auto rows = [](double skip_from, double skip_to) {
        std::vector<Mm> points;
        bool right = true;
        for (double y = 0.2; y < 4.0; y += 0.4) {
            if (y > skip_from && y < skip_to) {
                continue;
            }
            points.push_back({right ? 0.2 : 7.8, y});
            points.push_back({right ? 7.8 : 0.2, y});
            right = !right;
        }
        Commands out;
        sew(out, points);
        return out;
    };
    const auto full = sa::bare_gap_mm(rows(9, 9), area);
    const auto holed = sa::bare_gap_mm(rows(1.5, 2.5), area);
    REQUIRE((full && holed));
    CHECK(*full < 0.1);
    CHECK(*holed > 0.4); // deux ou trois rangees sautees
    CHECK_FALSE(sa::bare_gap_mm({}, area));
}
