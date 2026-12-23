// SPDX-License-Identifier: Apache-2.0
// Qualité des axes du satin (squelette raster et axe médian vectoriel) : un cas par défaut mesuré
// puis corrigé le 2026-12-23. Les cas 01 à 09 échouaient sur le moteur précédent ; la valeur
// d'alors est notée à côté du seuil. Le cas 10 garde le déterminisme des raccourcis de calcul. Ce
// sont des seuils géométriques, pas une validation textile.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

#include "openstitch/auto_satin/satin_strategy.hpp"
#include "openstitch/auto_satin/shapes.hpp"

namespace as = openstitch::auto_satin;
using openstitch::Micrometers;
using openstitch::Vec2um;
using openstitch::geometry::Path;
using openstitch::geometry::PathNode;
using openstitch::geometry::PathSet;

namespace {

using Points = std::vector<std::pair<double, double>>;
constexpr auto kSkeleton = as::SatinStrategy::Skeleton;
constexpr auto kMedial = as::SatinStrategy::MedialAxis;

Path path(const Points& pts) {
    Path p;
    p.closed = true;
    for (const auto& [x, y] : pts) {
        PathNode n;
        n.pos = Vec2um{Micrometers{static_cast<std::int32_t>(std::lround(x))},
                       Micrometers{static_cast<std::int32_t>(std::lround(y))}};
        p.nodes.push_back(n);
    }
    return p;
}

PathSet region(const Points& outer, const std::vector<Points>& holes = {}) {
    PathSet s;
    s.outer = path(outer);
    for (const auto& h : holes) {
        Path p = path(h);
        std::reverse(p.nodes.begin(), p.nodes.end());
        s.holes.push_back(p);
    }
    return s;
}

Points rect(double x0, double y0, double x1, double y1) {
    return {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
}

Points circle(double r) {
    Points v;
    for (int i = 0; i < 96; ++i) {
        const double a = 2.0 * std::numbers::pi * i / 96;
        v.push_back({r * std::cos(a), r * std::sin(a)});
    }
    return v;
}

Points rotated(Points v, double a) {
    for (auto& [x, y] : v) {
        const double rx = x * std::cos(a) - y * std::sin(a);
        const double ry = x * std::sin(a) + y * std::cos(a);
        x = rx;
        y = ry;
    }
    return v;
}

// Croix de 30 mm, bras de 3 mm ; le bras droit est décalé de `shift` vers le haut.
Points cross(double shift) {
    return {{-15000, -1500},       {-1500, -1500},        {-1500, -15000},
            {1500, -15000},        {1500, -1500 + shift}, {15000, -1500 + shift},
            {15000, 1500 + shift}, {1500, 1500 + shift},  {1500, 15000},
            {-1500, 15000},        {-1500, 1500},         {-15000, 1500}};
}

as::SkeletonSatinResult run(as::SatinStrategy strategy, const PathSet& r,
                            std::vector<as::SkeletonSatinGuide> guides = {}) {
    as::SkeletonSatinParameters p;
    p.measure_coverage = true;
    p.guides = std::move(guides);
    const auto result = as::generate_satin(strategy, r, p);
    REQUIRE(result.has_value());
    CHECK(as::measure_result(*result).crossing_pairs == 0);
    return *result;
}

double distance(Vec2um a, Vec2um b) {
    return std::hypot(static_cast<double>(a.x.value - b.x.value),
                      static_cast<double>(a.y.value - b.y.value));
}

// Plus petit et plus grand écart entre traversées voisines (au bord le plus écarté).
std::pair<double, double> gaps(const as::SkeletonSatinResult& r) {
    double lo = 1e9, hi = 0.0;
    for (const auto& c : r.columns) {
        for (std::size_t i = 0; i + 1 < c.crossings.size(); ++i) {
            const double g = std::max(distance(c.crossings[i].a, c.crossings[i + 1].a),
                                      distance(c.crossings[i].b, c.crossings[i + 1].b));
            lo = std::min(lo, g);
            hi = std::max(hi, g);
        }
    }
    return {lo, hi};
}

int micro_columns(const as::SkeletonSatinResult& r) {
    return static_cast<int>(std::count_if(r.columns.begin(), r.columns.end(),
                                          [](const auto& c) { return c.crossings.size() < 4; }));
}

} // namespace

TEST_CASE("axe 01: une croix inclinee garde sa jonction et ses quatre bras", "[axis_quality]") {
    for (const double a : {0.1, 0.2, 0.3, 0.4}) {
        INFO("angle " << a);
        const auto r = run(kSkeleton, region(rotated(cross(0), a)));
        CHECK(r.columns.size() == 4);                // avant : 2 chaines coudees a 0,3 rad
        CHECK(r.diagnostics.trimmed_crossings == 0); // avant : 21
        CHECK(r.diagnostics.coverage_ratio >= 0.993);
    }
}

TEST_CASE("axe 02: deux jonctions presque confondues n'en font qu'une", "[axis_quality]") {
    for (const auto strategy : {kSkeleton, kMedial}) {
        const auto r = run(strategy, region(cross(300)));
        CHECK(r.columns.size() == 4); // avant : 5, dont une micro-colonne
        CHECK(micro_columns(r) == 0);
    }
    const auto star = run(kSkeleton, *as::make_shape("star5"));
    CHECK(star.columns.size() == 5); // avant : 7
    CHECK(micro_columns(star) == 0); // avant : 2
    // Des bras franchement decales restent deux jonctions distinctes.
    CHECK(run(kSkeleton, region(cross(1500))).columns.size() == 5);
}

TEST_CASE("axe 03: l'amincissement ne ronge plus un bras large et court", "[axis_quality]") {
    const auto r = run(kSkeleton, *as::make_shape("deep_channel"));
    CHECK(r.diagnostics.coverage_ratio >= 0.97); // avant : 0,648
}

TEST_CASE("axe 04: l'axe raster reste au centre jusqu'au bout", "[axis_quality]") {
    // Rectangle de 30 x 2,03 mm tourne : le bout de l'axe se couchait vers un coin.
    for (const double deg : {7.0, 22.5}) {
        INFO("degres " << deg);
        const double a = deg * std::numbers::pi / 180.0;
        const auto r = run(kSkeleton, region(rotated(rect(-15000, -1015, 15000, 1015), a)));
        double worst = 0.0;
        for (const auto& axis : r.axes) {
            for (const auto& p : axis) {
                worst =
                    std::max(worst, std::abs(-p.x.value * std::sin(a) + p.y.value * std::cos(a)));
            }
        }
        CHECK(worst < 100.0); // avant : 750 et 490 µm
    }
}

TEST_CASE("axe 05: un guide n'agit que sur sa branche", "[axis_quality]") {
    const auto tee = region({{-15000, 0},
                             {-2000, 0},
                             {-2000, -20000},
                             {2000, -20000},
                             {2000, 0},
                             {15000, 0},
                             {15000, 4000},
                             {-15000, 4000}});
    const as::SkeletonSatinGuide on_stem{Vec2um{Micrometers{0}, Micrometers{-600}}, 0.5, false};
    for (const auto strategy : {kSkeleton, kMedial}) {
        const auto r = run(strategy, tee, {on_stem});
        int bars = 0;
        int stems = 0;
        for (const auto& c : r.columns) {
            const auto& m = c.crossings[c.crossings.size() / 2];
            const double angle = std::atan2(static_cast<double>(m.b.y.value - m.a.y.value),
                                            static_cast<double>(m.b.x.value - m.a.x.value));
            const double cy = 0.5 * (m.a.y.value + m.b.y.value);
            if (cy > 0.0) {
                ++bars; // barre : les traversees restent verticales (avant : 118,6 degres)
                CHECK(std::abs(std::cos(angle)) < 0.03);
            } else {
                ++stems; // fut : incline de 0,5 rad par le guide
                CHECK(std::abs(std::abs(std::sin(angle)) - std::sin(0.5)) < 0.03);
            }
        }
        CHECK(bars == 2);
        CHECK(stems == 1);
    }
}

TEST_CASE("axe 06: un trou plus petit qu'un fil ne dedouble pas la colonne", "[axis_quality]") {
    const auto pierced = [](double half) {
        return region(rect(0, 0, 30000, 4000),
                      {rect(15000 - half, 2000 - half, 15000 + half, 2000 + half)});
    };
    for (const auto strategy : {kSkeleton, kMedial}) {
        CHECK(run(strategy, pierced(100)).columns.size() == 1); // avant : 4
        CHECK(run(strategy, pierced(500)).columns.size() == 4); // un vrai trou reste contourne
    }
}

TEST_CASE("axe 07: medial, un contact ou une boucle minuscule est repare", "[axis_quality]") {
    // Boucle de 20 µm au milieu d'un bord : refus du contour entier avant.
    const auto loop = run(kMedial, region({{0, 0},
                                           {20000, 0},
                                           {20000, 4000},
                                           {10010, 4000},
                                           {9990, 4020},
                                           {10010, 4020},
                                           {9990, 4000},
                                           {0, 4000}}));
    CHECK(loop.columns.size() == 1);
    CHECK(loop.diagnostics.coverage_ratio >= 0.99);
    // Sommet pose sur une arete : les deux morceaux sont brodes.
    const auto touch = run(kMedial, region({{0, 0},
                                            {20000, 0},
                                            {20000, 8000},
                                            {10000, 8000},
                                            {10000, 3000},
                                            {9000, 3000},
                                            {9000, 8000},
                                            {4000, 3000},
                                            {4000, 0},
                                            {3000, 3000},
                                            {0, 3000}}));
    CHECK(touch.columns.size() >= 2);
    CHECK(touch.diagnostics.coverage_ratio >= 0.90);
    // Un vrai croisement reste refuse, avec la premiere paire de segments fautive.
    const auto bowtie =
        as::generate_satin(kMedial, region({{0, 0}, {10000, 10000}, {10000, 0}, {0, 10000}}), {});
    REQUIRE_FALSE(bowtie.has_value());
    CHECK(bowtie.error().message.find("segments 0 et 2") != std::string::npos);
}

TEST_CASE("axe 08: medial, un contour tres detaille donne un axe simple", "[axis_quality]") {
    // Bande de 4 mm ondulee de 20 µm (contour issu d'une image).
    const auto band = [](int n) {
        Points v;
        const int half = n / 2;
        for (int i = 0; i < half; ++i) {
            const double x = 60000.0 * i / (half - 1);
            v.push_back({x, -2000 + 3000 * std::sin(x / 9000) + 20 * std::sin(i * 1.7)});
        }
        for (int i = half - 1; i >= 0; --i) {
            const double x = 60000.0 * i / (half - 1);
            v.push_back({x, 2000 + 3000 * std::sin(x / 9000) + 20 * std::sin(i * 2.3)});
        }
        return region(v);
    };
    for (const int n : {2000, 5000, 16000}) { // avant : 7 colonnes, 63 colonnes, refus
        INFO("points " << n);
        const auto r = run(kMedial, band(n));
        CHECK(r.columns.size() == 1);
        CHECK(r.diagnostics.coverage_ratio >= 0.98);
    }
}

TEST_CASE("axe 09: le reste de fin de colonne est reparti", "[axis_quality]") {
    for (const auto strategy : {kSkeleton, kMedial}) {
        for (const double length : {20000.0, 20130.0, 20210.0, 20300.0}) {
            INFO("longueur " << length);
            const auto [lo, hi] = gaps(run(strategy, region(rect(0, 0, length, 4000))));
            CHECK(lo >= 380.0); // avant : 150 a 300 µm (fil double)
            CHECK(hi <= 420.0); // avant : jusqu'a 510 µm (jour)
        }
        for (const double radius : {4000.0, 5300.0, 6100.0, 7700.0}) {
            INFO("rayon " << radius);
            const auto [lo, hi] =
                gaps(run(strategy, region(circle(radius), {circle(radius - 2500)})));
            CHECK(lo >= 380.0); // couture de l'anneau, avant : 320
            CHECK(hi <= 420.0); // avant : 494
        }
    }
}

TEST_CASE("axe 10: resultats identiques d'un appel a l'autre", "[axis_quality]") {
    // Les raccourcis de calcul (longueur sure dans une cellule, balayage des conflits) ne
    // dependent d'aucun etat garde d'un appel a l'autre.
    for (const auto strategy : {kSkeleton, kMedial}) {
        for (const char* name : {"two_holes", "star5", "comb", "deep_recursive"}) {
            INFO(name);
            const auto a = run(strategy, *as::make_shape(name));
            // Guide hors de portee : sans effet, mais autre cle, donc un vrai recalcul et non la
            // memoire des resultats.
            const as::SkeletonSatinGuide far{Vec2um{Micrometers{900'000}, Micrometers{900'000}},
                                             0.5, false};
            const auto b = run(strategy, *as::make_shape(name), {far});
            CHECK(b.diagnostics.orphan_guides == 1);
            REQUIRE(a.columns.size() == b.columns.size());
            for (std::size_t i = 0; i < a.columns.size(); ++i) {
                REQUIRE(a.columns[i].crossings.size() == b.columns[i].crossings.size());
                bool same = true;
                for (std::size_t k = 0; k < a.columns[i].crossings.size(); ++k) {
                    same = same && a.columns[i].crossings[k].a == b.columns[i].crossings[k].a &&
                           a.columns[i].crossings[k].b == b.columns[i].crossings[k].b;
                }
                CHECK(same);
            }
        }
    }
}