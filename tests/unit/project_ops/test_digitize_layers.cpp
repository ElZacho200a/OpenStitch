// SPDX-License-Identifier: Apache-2.0
// Numérisation par calques (SEG-ENTITY-01 L7) : chaque calque raster devient un calque du document
// numérisé seul ; l'ordre des calques est l'ordre de couture.
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "openstitch/project_ops/factory.hpp"
#include "openstitch/project_ops/inspect.hpp"

using namespace openstitch;
namespace po = openstitch::project_ops;

namespace {

constexpr int kW = 240;
constexpr int kH = 160;
using Rgb = std::array<std::uint8_t, 3>;

struct Rect {
    int x0, y0, x1, y1;
    [[nodiscard]] bool has(int x, int y) const { return x >= x0 && x < x1 && y >= y0 && y < y1; }
};

// Scène : fond blanc, un rectangle bleu (reste), un objet rouge percé d'un trou blanc.
const Rect kBlue{20, 20, 90, 140};
const Rect kObject{120, 30, 220, 130};
const Rect kHole{160, 65, 180, 95};
constexpr Rgb kWhite{255, 255, 255};
constexpr Rgb kBlueRgb{30, 60, 200};
constexpr Rgb kRed{210, 30, 30};

image::Image layer(bool object) {
    image::Image img;
    img.width = kW;
    img.height = kH;
    img.source_had_alpha = true;
    img.rgba.assign(static_cast<std::size_t>(kW * kH * 4), 0);
    for (int y = 0; y < kH; ++y) {
        for (int x = 0; x < kW; ++x) {
            const bool inObject = kObject.has(x, y);
            if (inObject != object) {
                continue; // transparent : pixel de l'autre calque
            }
            const Rgb rgb =
                object ? (kHole.has(x, y) ? kWhite : kRed) : (kBlue.has(x, y) ? kBlueRgb : kWhite);
            const auto i = static_cast<std::size_t>((y * kW + x) * 4);
            img.rgba[i] = rgb[0];
            img.rgba[i + 1] = rgb[1];
            img.rgba[i + 2] = rgb[2];
            img.rgba[i + 3] = 255;
        }
    }
    return img;
}

std::vector<po::LayerImage> scene(std::string objectName = "objet") {
    return {{"reste", layer(false), true}, {std::move(objectName), layer(true), true}};
}

po::DigitizeSettings settings() {
    po::DigitizeSettings s;
    s.dpi = 60.0; // 240 px = 101,6 mm
    return s;
}

document::Project empty() {
    auto created = po::create_empty_project({});
    REQUIRE(created);
    return std::move(*created);
}

} // namespace

TEST_CASE("digitize layers gives one document calque per raster layer, sewn in order",
          "[project_ops][layers]") {
    auto project = empty();
    const auto report = po::digitize_layers_into(project, scene(), settings());
    REQUIRE(report);
    REQUIRE(report->layers.size() == 2);
    REQUIRE(project.calques.size() == 2);
    REQUIRE(project.image_sources.size() == 2);
    CHECK(project.calques[0].name == "reste");
    CHECK(project.calques[1].name == "objet");
    CHECK(report->layers[0].background_skipped); // fond blanc laissé en tissu
    CHECK_FALSE(report->layers[1].background_skipped);
    CHECK(report->layers[0].embroidery_objects > 0);
    CHECK(report->layers[1].embroidery_objects > 0);

    // Chaque forme appartient au calque (et à l'image) dont elle vient.
    std::set<std::uint64_t> calqueIds;
    for (const auto& shape : project.vector_objects) {
        CHECK(shape.calque == shape.source_image);
        calqueIds.insert(shape.calque.value);
    }
    CHECK(calqueIds ==
          std::set<std::uint64_t>{project.calques[0].id.value, project.calques[1].id.value});

    // Ordre de couture : tout le calque du fond, puis tout l'objet.
    const auto order = project.sewingOrder();
    std::size_t lastRank = 0;
    for (const auto index : order) {
        const auto rank = project.calqueRankOf(project.embroidery_objects[index]);
        CHECK(rank >= lastRank);
        lastRank = rank;
    }
    CHECK(lastRank == 1);
}

TEST_CASE("digitize layers keeps the skipped background colour as fabric inside objects",
          "[project_ops][layers]") {
    auto project = empty();
    const auto report = po::digitize_layers_into(project, scene(), settings());
    REQUIRE(report);
    // Le trou blanc de l'objet a la couleur du fond ignoré : rendu transparent, jamais cousu.
    const auto holePx = static_cast<std::size_t>((kHole.x1 - kHole.x0) * (kHole.y1 - kHole.y0));
    CHECK(report->layers[1].background_cleared_px == holePx);
    for (const auto& shape : project.vector_objects) {
        CHECK(shape.rgb != kWhite);
    }
}

TEST_CASE("digitize layers reads a mode tag at the end of a layer name", "[project_ops][layers]") {
    auto project = empty();
    const auto report = po::digitize_layers_into(project, scene("objet [contours]"), settings());
    REQUIRE(report);
    CHECK(report->layers[0].mode == "shapes");
    CHECK(report->layers[1].mode == "contours");
    CHECK(report->layers[1].name == "objet");
    CHECK(project.calques[1].name == "objet");
}

TEST_CASE("digitize layers is deterministic", "[project_ops][layers]") {
    auto a = empty();
    auto b = empty();
    REQUIRE(po::digitize_layers_into(a, scene(), settings()));
    REQUIRE(po::digitize_layers_into(b, scene(), settings()));
    const auto ja = po::inspect_project_json(a);
    const auto jb = po::inspect_project_json(b);
    REQUIRE(ja);
    REQUIRE(jb);
    CHECK(*ja == *jb);
}

TEST_CASE("digitize layers refuses bad input without touching the project",
          "[project_ops][layers]") {
    SECTION("layers of different sizes") {
        auto project = empty();
        auto layers = scene();
        layers[1].image.width = kW / 2;
        layers[1].image.rgba.resize(static_cast<std::size_t>(kW / 2 * kH * 4));
        CHECK_FALSE(po::digitize_layers_into(project, std::move(layers), settings()));
        CHECK(project.calques.empty());
    }
    SECTION("unsupported mode") {
        auto project = empty();
        auto s = settings();
        s.mode = "blend";
        CHECK_FALSE(po::digitize_layers_into(project, scene(), s));
        CHECK(project.calques.empty());
    }
    SECTION("project already digitized") {
        auto project = empty();
        REQUIRE(po::digitize_layers_into(project, scene(), settings()));
        const auto calques = project.calques.size();
        CHECK_FALSE(po::digitize_layers_into(project, scene(), settings()));
        CHECK(project.calques.size() == calques);
    }
    SECTION("no layer") {
        auto project = empty();
        CHECK_FALSE(po::digitize_layers_into(project, {}, settings()));
    }
}
