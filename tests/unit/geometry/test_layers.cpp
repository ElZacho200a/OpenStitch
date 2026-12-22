// SPDX-License-Identifier: Apache-2.0
#include <catch2/catch_test_macros.hpp>

#include <cmath>

#include "openstitch/geometry/boolean.hpp"
#include "openstitch/geometry/layers.hpp"

using namespace openstitch;
using namespace openstitch::geometry;

namespace {

PathSet rect(std::int32_t x0, std::int32_t y0, std::int32_t w, std::int32_t h) {
    Path p;
    p.closed = true;
    for (const auto& [x, y] : {std::pair{x0, y0}, std::pair{x0 + w, y0}, std::pair{x0 + w, y0 + h},
                               std::pair{x0, y0 + h}}) {
        p.nodes.push_back(PathNode{Vec2um{Micrometers{x}, Micrometers{y}}, NodeType::Corner,
                                   std::nullopt, std::nullopt});
    }
    return PathSet{p, {}};
}

PathSet square(std::int32_t x0, std::int32_t y0, std::int32_t side) {
    return rect(x0, y0, side, side);
}

double area(const std::vector<PathSet>& sets) {
    double a = 0.0;
    for (const auto& s : sets) {
        a += path_set_area_um2(s);
    }
    return a;
}

} // namespace

TEST_CASE("flatten_layers keeps an uncovered layer untouched") {
    const auto out = flatten_layers({square(0, 0, 1000), square(5000, 5000, 1000)});
    REQUIRE(out.has_value());
    REQUIRE(out->size() == 2);
    REQUIRE((*out)[0].size() == 1);
    CHECK((*out)[0][0] == square(0, 0, 1000));
    CHECK((*out)[1][0] == square(5000, 5000, 1000));
}

TEST_CASE("flatten_layers removes what upper layers cover") {
    // Fond 10 x 10 mm, carré de 4 mm posé dessus : le fond perd 16 mm².
    const auto out = flatten_layers({square(0, 0, 10000), square(3000, 3000, 4000)});
    REQUIRE(out.has_value());
    CHECK(std::abs(area((*out)[0]) - (100.0 - 16.0) * 1e6) < 1e4);
    CHECK(std::abs(area((*out)[1]) - 16.0 * 1e6) < 1e4);
}

TEST_CASE("flatten_layers hides a fully covered layer") {
    const auto out = flatten_layers({square(2000, 2000, 1000), square(0, 0, 10000)});
    REQUIRE(out.has_value());
    CHECK((*out)[0].empty());
    REQUIRE((*out)[1].size() == 1);
}

TEST_CASE("flatten_layers overlap keeps fabric under the upper edge") {
    LayerFlattenOptions options;
    options.overlap = Micrometers{300};
    const auto out = flatten_layers({square(0, 0, 10000), square(3000, 3000, 4000)}, options);
    REQUIRE(out.has_value());
    // Le dessus n'est retiré qu'après un retrait de 0,3 mm : (4 - 0,6)² = 11,56 mm² en moins.
    CHECK(std::abs(area((*out)[0]) - (100.0 - 11.56) * 1e6) < 2e4);
}

TEST_CASE("flatten_layers overlap leaves no rim of a hidden layer with the same outline") {
    // Cas VectorCraft « overlapping » : le brun est empilé sous le vert, avec le même bord et le
    // même trou à 20 µm près. Il est invisible, sauf à droite où il dépasse de 5 mm.
    const auto ring = [](std::int32_t grow, std::int32_t width) {
        PathSet s = rect(0, 0, width, 10000);
        s.holes.push_back(rect(4000 - grow, 4000 - grow, 2000 + 2 * grow, 2000 + 2 * grow).outer);
        return s;
    };
    LayerFlattenOptions options;
    options.overlap = Micrometers{300};
    const auto hidden = flatten_layers({ring(-20, 10000), ring(0, 10000)}, options);
    REQUIRE(hidden.has_value());
    CHECK((*hidden)[0].empty());

    const auto partly = flatten_layers({ring(-20, 15000), ring(0, 10000)}, options);
    REQUIRE(partly.has_value());
    REQUIRE((*partly)[0].size() == 1);
    CHECK((*partly)[0][0].holes.empty());
    // 5 x 10 mm visibles et 0,3 mm glissés sous le vert.
    CHECK(std::abs(area((*partly)[0]) - 53.0 * 1e6) < 0.2e6);
}

TEST_CASE("flatten_layers drops crumbs below the minimum area") {
    LayerFlattenOptions options;
    options.min_area_um2 = 0.5e6;
    // Il ne reste du fond qu'une bande de 0,2 x 10 mm (2 mm²) puis une de 0,02 x 10 (0,2 mm²).
    const auto out = flatten_layers({square(0, 0, 10000), rect(200, -1000, 9780, 12000)}, options);
    REQUIRE(out.has_value());
    CHECK((*out)[0].size() == 1);
    CHECK(std::abs(area((*out)[0]) - 2.0 * 1e6) < 1e4);
}

TEST_CASE("flatten_layers is deterministic") {
    const std::vector<PathSet> in{square(0, 0, 10000), square(3000, 3000, 4000),
                                  square(2000, 6000, 5000)};
    CHECK(flatten_layers(in).value() == flatten_layers(in).value());
}

TEST_CASE("stroke_path turns an open line into a band with round caps") {
    Path line;
    line.closed = false;
    line.nodes = {PathNode{Vec2um{Micrometers{0}, Micrometers{0}}, NodeType::Corner, std::nullopt,
                           std::nullopt},
                  PathNode{Vec2um{Micrometers{10000}, Micrometers{0}}, NodeType::Corner,
                           std::nullopt, std::nullopt}};
    const auto band = stroke_path(line, Micrometers{2000});
    REQUIRE(band.has_value());
    REQUIRE(band->size() == 1);
    // 10 x 2 mm plus deux demi-disques de 1 mm : 20 + pi mm².
    CHECK(std::abs(area(*band) - (20.0 + 3.14159) * 1e6) < 0.05e6);
    CHECK(stroke_path(line, Micrometers{0}).value().empty());
}

TEST_CASE("difference keeps a clockwise curved cutout round") {
    // Cercle de rayon 8 mm en 4 arcs de Bezier, parcouru dans le sens horaire (comme un cercle SVG
    // une fois l'axe Y retourne) : l'orienter pour Clipper ne doit pas deformer la courbe.
    const std::int32_t k = 4418; // 8 mm x 0,5523
    Path circle;
    circle.closed = true;
    const auto node = [](std::int32_t x, std::int32_t y, std::int32_t ix, std::int32_t iy,
                         std::int32_t ox, std::int32_t oy) {
        return PathNode{Vec2um{Micrometers{x}, Micrometers{y}}, NodeType::Smooth,
                        Vec2um{Micrometers{ix}, Micrometers{iy}},
                        Vec2um{Micrometers{ox}, Micrometers{oy}}};
    };
    circle.nodes = {node(8000, 0, 0, k, 0, -k), node(0, -8000, k, 0, -k, 0),
                    node(-8000, 0, 0, -k, 0, k), node(0, 8000, -k, 0, k, 0)};
    const auto out = difference_polygons({square(-20000, -20000, 40000)}, {PathSet{circle, {}}});
    REQUIRE(out.has_value());
    REQUIRE(out->size() == 1);
    CHECK((*out)[0].holes.size() == 1);
    CHECK(std::abs(area(*out) - (1600.0 - 3.14159 * 64.0) * 1e6) < 1.0e6);
}
