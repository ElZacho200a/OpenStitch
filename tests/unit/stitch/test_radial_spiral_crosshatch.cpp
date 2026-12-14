// SPDX-License-Identifier: Apache-2.0
// Remplissages radial, en spirale et croise (HP-STI-008 / 009 / 014).
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

#include "../../../libs/stitch_generation/src/fill_geometry.hpp"
#include "openstitch/stitch_generation/crosshatch_fill.hpp"
#include "openstitch/stitch_generation/radial_fill.hpp"
#include "openstitch/stitch_generation/spiral_fill.hpp"

using namespace openstitch;
using namespace openstitch::stitch_generation;

namespace {

Vec2um um(double xMm, double yMm) {
    return Vec2um{Micrometers{static_cast<std::int32_t>(std::lround(xMm * 1000.0))},
                  Micrometers{static_cast<std::int32_t>(std::lround(yMm * 1000.0))}};
}

geometry::Path polygon(const std::vector<Vec2um>& pts) {
    geometry::Path p;
    p.closed = true;
    for (const Vec2um v : pts) {
        p.nodes.push_back({v, geometry::NodeType::Corner, {}, {}});
    }
    return p;
}

geometry::PathSet square(double side) {
    return geometry::PathSet{polygon({um(0, 0), um(side, 0), um(side, side), um(0, side)}), {}};
}

// Carre avec un trou central de 10 mm de cote.
geometry::PathSet square_with_hole() {
    geometry::PathSet set = square(30);
    set.holes.push_back(polygon({um(10, 10), um(10, 20), um(20, 20), um(20, 10)}));
    return set;
}

double dist_um(const FillStitch& a, const FillStitch& b) {
    return std::hypot(double(a.pos.x.value) - double(b.pos.x.value),
                      double(a.pos.y.value) - double(b.pos.y.value));
}

bool inside_box(const FillStitch& s, double side) {
    const double lim = side * 1000.0;
    return s.pos.x.value >= 0 && s.pos.y.value >= 0 && s.pos.x.value <= lim && s.pos.y.value <= lim;
}

bool in_hole(const FillStitch& s) {
    return s.pos.x.value > 10'050 && s.pos.x.value < 19'950 && s.pos.y.value > 10'050 &&
           s.pos.y.value < 19'950;
}

} // namespace

TEST_CASE("strip routing: reversing a second run removes its jump and preserves penetrations") {
    const std::vector<FillStitch> raw{{um(1, 1)},       {um(5, 1)}, {um(9, 1)},
                                      {um(1, 2), true}, {um(5, 2)}, {um(9, 2)}};
    const auto routed =
        openstitch::stitch_generation::detail::route_parts(square(10), 4'000.0, raw, 1'400.0);
    REQUIRE(routed.size() == raw.size());
    for (std::size_t k = 0; k < raw.size(); ++k) {
        CHECK_FALSE(routed[k].jump);
        CHECK(routed[k].pos == raw[k < 3 ? k : 8 - k].pos);
    }
}

TEST_CASE("strip routing: a narrow hole and an overlong bridge both retain the jump") {
    const std::vector<FillStitch> raw{{um(1, 4)}, {um(4.5, 4)}, {um(5.5, 4), true}, {um(9, 4)}};
    auto region = square(10);
    using openstitch::stitch_generation::detail::route_parts;
    CHECK(route_parts(region, 4'000.0, raw, 900.0) == raw);
    region.holes.push_back(polygon({um(4.8, 2), um(4.8, 8), um(5.2, 8), um(5.2, 2)}));
    CHECK(route_parts(region, 4'000.0, raw, 1'400.0) == raw);
}

TEST_CASE("radial fill: rays stay inside the region and respect the stitch length") {
    document::RadialFillParams p;
    const auto stitches = fill_radial(square(20), p);
    REQUIRE(stitches.size() > 200);
    for (std::size_t i = 0; i < stitches.size(); ++i) {
        CHECK(inside_box(stitches[i], 20.0));
        if (i > 0 && !stitches[i].jump) {
            CHECK(dist_um(stitches[i - 1], stitches[i]) <= 3'000.0 + 1.0);
        }
    }
}

TEST_CASE("radial fill: density near the periphery stays constant") {
    document::RadialFillParams p;
    const auto stitches = fill_radial(square(20), p);
    // Pas de trou noir : chaque cellule de 4 mm du bord contient des points.
    int near_edge = 0;
    int near_centre = 0;
    for (const FillStitch& s : stitches) {
        const double dx = s.pos.x.value / 1000.0 - 10.0;
        const double dy = s.pos.y.value / 1000.0 - 10.0;
        const double r = std::hypot(dx, dy);
        if (r > 8.0 && r < 9.0) {
            ++near_edge;
        } else if (r < 1.0) {
            ++near_centre;
        }
    }
    CHECK(near_edge > 0);
    // Les rayons ne s'entassent pas au centre : moins de points par mm^2 qu'une couture
    // naive de tous les rayons, qui en mettrait N/(2*pi*r) fois plus.
    CHECK(near_centre < near_edge);
}

TEST_CASE("radial fill: never sews across a hole and is deterministic") {
    document::RadialFillParams p;
    p.center = um(15, 15); // centre dans le trou
    const auto a = fill_radial(square_with_hole(), p);
    const auto b = fill_radial(square_with_hole(), p);
    REQUIRE(!a.empty());
    CHECK(a == b);
    for (const FillStitch& s : a) {
        CHECK_FALSE(in_hole(s));
    }
}

TEST_CASE("radial fill: degenerate regions give no stitches") {
    CHECK(fill_radial(geometry::PathSet{}, document::RadialFillParams{}).empty());
}

TEST_CASE("spiral fill: one continuous stitched path inside a convex region") {
    document::SpiralFillParams p;
    const auto stitches = fill_spiral(square(20), p);
    REQUIRE(stitches.size() > 200);
    int jumps = 0;
    for (std::size_t i = 0; i < stitches.size(); ++i) {
        CHECK(inside_box(stitches[i], 20.0));
        if (stitches[i].jump) {
            ++jumps;
        } else if (i > 0) {
            CHECK(dist_um(stitches[i - 1], stitches[i]) <= 3'000.0 + 1.0);
        }
    }
    // Dans le carre la spirale est rognee aux coins : au plus quelques sauts de rentree.
    CHECK(jumps <= 2);
    // Le premier point est au centre, les suivants s'en eloignent globalement.
    CHECK(std::hypot(stitches.front().pos.x.value / 1000.0 - 10.0,
                     stitches.front().pos.y.value / 1000.0 - 10.0) < 1.0);
}

TEST_CASE("spiral fill: turn spacing matches the row spacing") {
    document::SpiralFillParams p;
    p.row_spacing = Micrometers{1'000};
    const auto stitches = fill_spiral(square(30), p);
    // Le long de l'axe +x depuis le centre, deux franchissements successifs sont espaces de 1 mm.
    std::vector<double> crossings;
    for (std::size_t i = 1; i < stitches.size(); ++i) {
        const double x0 = stitches[i - 1].pos.x.value / 1000.0 - 15.0;
        const double y0 = stitches[i - 1].pos.y.value / 1000.0 - 15.0;
        const double y1 = stitches[i].pos.y.value / 1000.0 - 15.0;
        const double x1 = stitches[i].pos.x.value / 1000.0 - 15.0;
        if (!stitches[i].jump && y0 < 0.0 && y1 >= 0.0) {
            // abscisse du franchissement de l'axe (interpolee sur la corde), pas du point d'arrivee
            const double xc = x0 + (x1 - x0) * (0.0 - y0) / (y1 - y0);
            // Au-dela de 14 mm la spirale est rognee par le bord du carre (demi-cote 15 mm).
            if (xc > 0.0 && xc < 14.0) {
                crossings.push_back(xc);
            }
        }
    }
    REQUIRE(crossings.size() > 4);
    for (std::size_t i = 3; i + 1 < crossings.size(); ++i) {
        CHECK(std::abs((crossings[i + 1] - crossings[i]) - 1.0) < 0.35);
    }
}

TEST_CASE("spiral fill: holes are skipped and the clockwise flag mirrors the path") {
    document::SpiralFillParams p;
    p.center = um(15, 15);
    const auto ccw = fill_spiral(square_with_hole(), p);
    REQUIRE(!ccw.empty());
    for (const FillStitch& s : ccw) {
        CHECK_FALSE(in_hole(s));
    }
    p.clockwise = true;
    const auto cw = fill_spiral(square_with_hole(), p);
    REQUIRE(!cw.empty());
    CHECK(ccw != cw);
    CHECK(fill_spiral(square_with_hole(), p) == cw); // deterministe
}

// Les liaisons cousues du nouveau routeur doivent rester dans la région : une
// forme en U ne doit jamais être traversée par un faux raccord, même si deux
// morceaux de la spirale sont spatialement proches à travers le vide.
TEST_CASE("spiral fill: fragment routing never stitches across a concavity") {
    std::vector<Vec2um> points;
    points.push_back(um(-35, -25));
    points.push_back(um(35, -25));
    points.push_back(um(35, 25));
    points.push_back(um(25, 25));
    points.push_back(um(25, -10));
    points.push_back(um(-25, -10));
    points.push_back(um(-25, 25));
    points.push_back(um(-35, 25));
    const geometry::PathSet u{polygon(points), {}};
    document::SpiralFillParams p;
    p.center = um(0, 0);
    p.row_spacing = Micrometers{400};
    p.inset = Micrometers{0};
    const auto stitches = fill_spiral(u, p);
    REQUIRE(stitches.size() > 100);
    CHECK(fill_spiral(u, p) == stitches); // routage déterministe
    const RegionSegmentTester inside(u);
    std::size_t jumps = 0;
    for (std::size_t i = 1; i < stitches.size(); ++i) {
        if (stitches[i].jump) {
            ++jumps;
        } else {
            const Vec2um from = stitches[i - 1].pos;
            const Vec2um to = stitches[i].pos;
            CHECK(inside.stays_inside(from, to, Micrometers{25}));
            CHECK(dist_um(stitches[i - 1], stitches[i]) <= 3'000.0 + 1.0);
        }
    }
    CHECK(jumps > 0); // les traversées de l'espace vide restent des sauts
}

namespace {

// Peigne : barre de base de 5 mm et `teeth` dents de `tooth` mm de large et `height` mm de haut,
// séparées par `tooth` mm de vide. Chaque rayon ou tour de spirale traverse plusieurs dents.
geometry::PathSet comb(int teeth, double tooth, double height) {
    std::vector<Vec2um> pts;
    pts.push_back(um(0, 0));
    const double width = (2 * teeth - 1) * tooth;
    pts.push_back(um(width, 0));
    for (int t = teeth - 1; t >= 0; --t) {
        const double x0 = 2 * t * tooth;
        pts.push_back(um(x0 + tooth, height));
        pts.push_back(um(x0, height));
        if (t > 0) {
            pts.push_back(um(x0, 5));
            pts.push_back(um(x0 - tooth, 5));
        }
    }
    // Retour au départ par le bord gauche (la première dent descend jusqu'à la base).
    return geometry::PathSet{polygon(pts), {}};
}

struct LinkStats {
    std::size_t jumps = 0;
    bool inside = true;
    bool short_enough = true;
};

LinkStats link_stats(const geometry::PathSet& region, const std::vector<FillStitch>& stitches) {
    const RegionSegmentTester tester(region);
    LinkStats s;
    for (std::size_t i = 1; i < stitches.size(); ++i) {
        if (stitches[i].jump) {
            ++s.jumps;
            continue;
        }
        s.inside =
            s.inside && tester.stays_inside(stitches[i - 1].pos, stitches[i].pos, Micrometers{25});
        s.short_enough = s.short_enough && dist_um(stitches[i - 1], stitches[i]) <= 3'001.0;
    }
    return s;
}

} // namespace

// Coupes du radial : avant le balayage en bandes, chaque rayon qui traversait plusieurs dents
// sautait d'une dent à l'autre à l'aller puis au retour (des centaines de sauts sur ce peigne).
TEST_CASE("radial fill: a ray crossing several arms does not jump between them on every ray") {
    const geometry::PathSet region = comb(6, 4.0, 30.0);
    document::RadialFillParams p;
    p.inset = Micrometers{0};
    const auto stitches = fill_radial(region, p);
    REQUIRE(stitches.size() > 500);
    CHECK(fill_radial(region, p) == stitches); // balayage déterministe
    const LinkStats s = link_stats(region, stitches);
    INFO("sauts : " << s.jumps);
    CHECK(s.jumps <= 30);
    CHECK(s.inside);
    CHECK(s.short_enough);
}

// Longueur (mm) des longs brins cousus (>= 1,5 mm) qui s'écartent de plus de 25° de la direction
// attendue autour du centre (cx, cy) en mm : radiale, ou tangentielle pour la spirale. Ce sont
// les liaisons d'un bout de bras à un autre, posées sur du déjà cousu ; les courts allers-retours
// entre rayons ou tours voisins ne comptent pas.
double off_direction_mm(const std::vector<FillStitch>& stitches, double cxMm, double cyMm,
                        bool tangential) {
    double off = 0.0;
    for (std::size_t i = 1; i < stitches.size(); ++i) {
        if (stitches[i].jump) {
            continue;
        }
        const double ax = stitches[i - 1].pos.x.value;
        const double ay = stitches[i - 1].pos.y.value;
        const double bx = stitches[i].pos.x.value;
        const double by = stitches[i].pos.y.value;
        const double len = std::hypot(bx - ax, by - ay);
        const double expected =
            std::atan2(0.5 * (ay + by) - cyMm * 1000.0, 0.5 * (ax + bx) - cxMm * 1000.0) +
            (tangential ? 0.5 * std::numbers::pi : 0.0);
        double dev = std::fmod(std::abs(std::atan2(by - ay, bx - ax) - expected), std::numbers::pi);
        dev = std::min(dev, std::numbers::pi - dev);
        if (len >= 1'500.0 && dev > 25.0 * std::numbers::pi / 180.0) {
            off += len;
        }
    }
    return off / 1000.0;
}

// Liaisons visibles du radial : chaque dent est cousue d'un seul tenant, rayon après rayon.
TEST_CASE("radial fill: each arm is sewn in one sweep with little off-ray thread") {
    const geometry::PathSet region = comb(6, 4.0, 30.0);
    document::RadialFillParams p;
    p.inset = Micrometers{0};
    p.center = um(10.0, -10.0); // sous le peigne : chaque rayon traverse plusieurs dents
    const auto stitches = fill_radial(region, p);
    REQUIRE(stitches.size() > 500);
    const double off = off_direction_mm(stitches, 10.0, -10.0, false);
    INFO("hors rayon : " << off << " mm");
    CHECK(off < 10.0); // 14 mm avec le seul routage glouton, 6,4 mm en bandes
}

// Coupes de la spirale : au-delà de 2 048 portions, l'ancien routeur quadratique renonçait et
// chaque traversée de dent devenait un saut. L'index en grille route toutes les portions.
TEST_CASE("spiral fill: thousands of fragments are still routed arm by arm") {
    const geometry::PathSet region = comb(24, 1.5, 70.0);
    document::SpiralFillParams p;
    p.inset = Micrometers{0};
    p.row_spacing = Micrometers{250};
    const auto stitches = fill_spiral(region, p);
    REQUIRE(stitches.size() > 5'000);
    CHECK(fill_spiral(region, p) == stitches);
    const LinkStats s = link_stats(region, stitches);
    INFO("sauts : " << s.jumps);
    CHECK(s.jumps <= 150);
    CHECK(s.inside);
    CHECK(s.short_enough);
}

// Liaisons visibles de la spirale : chaque dent est cousue d'un seul tenant, tour après tour.
TEST_CASE("spiral fill: each arm is sewn in one sweep with little off-turn thread") {
    const geometry::PathSet region = comb(6, 4.0, 30.0);
    document::SpiralFillParams p;
    p.inset = Micrometers{0};
    p.center = um(10.0, -10.0); // sous le peigne : chaque tour traverse plusieurs dents
    const auto stitches = fill_spiral(region, p);
    REQUIRE(stitches.size() > 500);
    CHECK(fill_spiral(region, p) == stitches);
    const LinkStats s = link_stats(region, stitches);
    CHECK(s.inside);
    CHECK(s.short_enough);
    const double off = off_direction_mm(stitches, 10.0, -10.0, true);
    INFO("hors tour : " << off << " mm, sauts : " << s.jumps);
    CHECK(off < 20.0); // 192 mm avec le seul routage glouton, 0 en bandes
}

TEST_CASE("spiral fill: a 25 um edge tolerance is not a shortcut through blank fabric") {
    const RegionSegmentTester box(square(20));
    const Vec2um inner = um(1, 10);
    CHECK_FALSE(box.stays_inside(um(-0.01, 10), inner));
    CHECK(box.stays_inside(um(-0.01, 10), inner, Micrometers{25}));
    CHECK_FALSE(box.stays_inside(um(-1, 10), inner, Micrometers{25}));
}

TEST_CASE("crosshatch fill: layers add up and stay in the region") {
    document::CrosshatchFillParams two;
    two.layers = 2;
    document::CrosshatchFillParams three = two;
    three.layers = 3;
    const auto a = fill_crosshatch(square(30), two);
    const auto b = fill_crosshatch(square(30), three);
    REQUIRE(a.size() > 50);
    CHECK(b.size() > a.size());
    for (const FillStitch& s : a) {
        CHECK(inside_box(s, 30.0));
    }
    // Un saut (ou une liaison cachee) signale le debut de chaque couche suivante.
    CHECK(std::count_if(a.begin(), a.end(), [](const FillStitch& s) { return s.jump; }) >= 1);
    CHECK(fill_crosshatch(square(30), two) == a);
}

TEST_CASE("crosshatch fill: out of range settings are clamped") {
    document::CrosshatchFillParams p;
    p.layers = 9;
    p.row_spacing = Micrometers{1};
    p.stitch_length = Micrometers{99'999};
    const auto s = fill_crosshatch(square(20), p);
    CHECK(!s.empty());
}

// STCH-CROS-01 L2 : treillis attaché (attaches aux croisements du croisé).
TEST_CASE("crosshatch tie_down: a diagonal tack at every crossing, legacy output as prefix") {
    document::CrosshatchFillParams p;
    p.row_spacing = Micrometers{4'000};
    p.inset = Micrometers{0};
    const auto region = square(20);
    const auto legacy = fill_crosshatch(region, p);
    p.tie_down = Micrometers{1'600};
    const auto tied = fill_crosshatch(region, p);
    REQUIRE(tied.size() > legacy.size());
    CHECK(std::equal(legacy.begin(), legacy.end(), tied.begin()));
    CHECK(fill_crosshatch(region, p) == tied); // deterministic

    // Tack = p -> p + h·u -> p - h·u -> p, u = (1, 1)/√2 for 0° and 90° layers.
    int tacks = 0;
    for (std::size_t i = legacy.size() + 2; i < tied.size(); ++i) {
        const auto& a = tied[i - 2].pos;
        const auto& b = tied[i - 1].pos;
        const auto& c = tied[i].pos;
        if (tied[i - 1].jump || tied[i].jump) {
            continue;
        }
        const int dx = b.x.value - a.x.value;
        const int dy = b.y.value - a.y.value;
        if (std::abs(dx - 566) <= 2 && std::abs(dy - 566) <= 2 &&
            std::abs((c.x.value - b.x.value) + 2 * dx) <= 3 &&
            std::abs((c.y.value - b.y.value) + 2 * dy) <= 3) {
            ++tacks;
            CHECK(a.x.value > 0);
            CHECK(a.x.value < 20'000);
            CHECK(a.y.value > 0);
            CHECK(a.y.value < 20'000);
        }
    }
    CHECK(tacks >= 16); // 4 to 5 rows per layer inside a 20 mm square
    for (std::size_t i = legacy.size(); i < tied.size(); ++i) {
        CHECK_FALSE(tied[i].travel);
    }
}

TEST_CASE("crosshatch tie_down: none below 1 mm row spacing, none when zero") {
    document::CrosshatchFillParams p;
    p.row_spacing = Micrometers{800};
    const auto region = square(10);
    const auto legacy = fill_crosshatch(region, p);
    p.tie_down = Micrometers{1'600};
    CHECK(fill_crosshatch(region, p) == legacy);
}
