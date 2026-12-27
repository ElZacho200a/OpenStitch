// SPDX-License-Identifier: Apache-2.0
// Plan de couleurs (UX-NOVICE-02) : rôles proposés, ordre de couture, couleurs omises ou réunies.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <functional>
#include <variant>

#include "openstitch/autodigitize/colour_plan.hpp"
#include "openstitch/image/image.hpp"

using namespace openstitch;
using namespace openstitch::autodigitize;

namespace {

using Rgb = std::array<std::uint8_t, 3>;
constexpr Rgb kPaper{255, 255, 255};
constexpr Rgb kInk{15, 15, 15};
constexpr Rgb kOrange{240, 140, 30};
constexpr Rgb kGreen{30, 140, 60};

image::Image picture(int w, int h, const std::function<Rgb(int, int)>& colour) {
    image::Image img;
    img.width = w;
    img.height = h;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const Rgb c = colour(x, y);
            img.rgba.insert(img.rgba.end(), {c[0], c[1], c[2], 255});
        }
    }
    return img;
}

// 40 × 30 mm à 0,1 mm/px : deux aplats cernés d'un même contour noir de 1,5 mm, sur du papier.
segmentation::Segmentation cartoon() {
    const auto img = picture(400, 300, [](int x, int y) {
        if (x < 40 || x >= 360 || y < 40 || y >= 260) {
            return kPaper;
        }
        const bool outline = x < 55 || x >= 345 || y < 55 || y >= 245 || (x >= 193 && x < 208);
        return outline ? kInk : x < 193 ? kOrange : kGreen;
    });
    segmentation::SegmentationOptions options;
    options.max_colors = 6;
    auto seg = segmentation::segment(img, options);
    REQUIRE(seg.has_value());
    return *seg;
}

AutoOptions cartoon_options() {
    AutoOptions o;
    o.mm_per_px = Millimeters{0.1};
    o.fill_overlap = Micrometers{400};
    return o;
}

const ColourPlanEntry* entry(const std::vector<ColourPlanEntry>& plan, Rgb rgb) {
    const auto it = std::ranges::find_if(plan, [&](const auto& e) {
        for (int c = 0; c < 3; ++c) {
            if (std::abs(e.choice.rgb[c] - rgb[c]) > 12) {
                return false;
            }
        }
        return true;
    });
    return it == plan.end() ? nullptr : &*it;
}

std::size_t objects_of(const AutoResult& result, Rgb rgb) {
    return static_cast<std::size_t>(
        std::ranges::count_if(result.embroideries, [&](const auto& e) { return e.rgb == rgb; }));
}

} // namespace

TEST_CASE("plan : papier au tissu, aplats remplis, contour au trait") {
    const auto plan = propose_colour_plan(cartoon(), Millimeters{0.1});
    REQUIRE(entry(plan, kPaper));
    REQUIRE(entry(plan, kInk));
    REQUIRE(entry(plan, kOrange));
    REQUIRE(entry(plan, kGreen));
    CHECK(entry(plan, kPaper)->choice.role == ColourRole::Omit);
    CHECK(entry(plan, kInk)->choice.role == ColourRole::Detail);
    CHECK(entry(plan, kOrange)->choice.role == ColourRole::Fill);
    CHECK(entry(plan, kGreen)->choice.role == ColourRole::Fill);
    CHECK(entry(plan, kInk)->stroke_share > 0.9);
}

TEST_CASE("plan : les aplats passent sous les traits, cousus apres eux en satin") {
    IdGenerator<ObjectId> ids;
    ColourPlanMetrics metrics;
    const auto seg = cartoon();
    const auto result = auto_digitize_colour_plan(seg, ids, cartoon_options(), {}, &metrics);
    REQUIRE(result.has_value());
    CHECK(metrics.satin_strokes >= 2U);
    const Rgb ink = entry(propose_colour_plan(seg, Millimeters{0.1}), kInk)->choice.rgb;
    bool strokes = false;
    for (const auto& e : result->embroideries) {
        if (e.rgb == ink) {
            strokes = true;
            CHECK(std::holds_alternative<document::SatinParams>(e.params));
        } else {
            CHECK_FALSE(strokes); // plus un seul aplat après le premier trait
        }
    }
    CHECK(strokes);
    // Les deux aplats se rejoignent au milieu du trait qui les sépare : aucun jour de tissu.
    std::int32_t right = -1'000'000;
    std::int32_t left = 1'000'000;
    for (const auto& v : result->vectors) {
        if (v.rgb == ink) {
            continue;
        }
        for (const auto& set : v.paths) {
            for (const auto& n : set.outer.nodes) {
                (v.rgb[0] > 100 ? right : left) =
                    v.rgb[0] > 100 ? std::max(right, n.pos.x.value) : std::min(left, n.pos.x.value);
            }
        }
    }
    CHECK(right >= left);
}

TEST_CASE("plan : les choix sont suivis") {
    const auto seg = cartoon();
    const auto plan = propose_colour_plan(seg, Millimeters{0.1});
    const Rgb orange = entry(plan, kOrange)->choice.rgb;
    const Rgb green = entry(plan, kGreen)->choice.rgb;

    SECTION("couleur non brodee") {
        IdGenerator<ObjectId> ids;
        const auto r = auto_digitize_colour_plan(
            seg, ids, cartoon_options(), {{orange, ColourScope::All, ColourRole::Omit, {}}});
        REQUIRE(r.has_value());
        CHECK(objects_of(*r, orange) == 0U);
        CHECK(objects_of(*r, green) > 0U);
    }
    SECTION("couleur cousue avec un autre fil") {
        IdGenerator<ObjectId> ids;
        const auto r = auto_digitize_colour_plan(
            seg, ids, cartoon_options(), {{orange, ColourScope::All, ColourRole::Fill, green}});
        REQUIRE(r.has_value());
        CHECK(objects_of(*r, orange) == 0U);
        CHECK(objects_of(*r, green) == 1U); // réunis sous le trait : une seule zone
    }
    SECTION("deux executions donnent le meme resultat") {
        IdGenerator<ObjectId> a;
        IdGenerator<ObjectId> b;
        const auto first = auto_digitize_colour_plan(seg, a, cartoon_options(), {});
        const auto second = auto_digitize_colour_plan(seg, b, cartoon_options(), {});
        REQUIRE(first.has_value());
        REQUIRE(second.has_value());
        REQUIRE(first->vectors.size() == second->vectors.size());
        REQUIRE(first->embroideries.size() == second->embroideries.size());
        for (std::size_t i = 0; i < first->vectors.size(); ++i) {
            CHECK(first->vectors[i].rgb == second->vectors[i].rgb);
            CHECK(first->vectors[i].paths == second->vectors[i].paths);
        }
        for (std::size_t i = 0; i < first->embroideries.size(); ++i) {
            CHECK(first->embroideries[i].rgb == second->embroideries[i].rgb);
            CHECK((first->embroideries[i].params == second->embroideries[i].params));
        }
    }
}

TEST_CASE("plan : deux teintes qu'un meme fil rendrait n'en font qu'une") {
    const auto img = picture(300, 200, [](int x, int y) {
        if (x < 30 || x >= 270 || y < 30 || y >= 170) {
            return kPaper;
        }
        return x < 150 ? Rgb{120, 20, 60} : Rgb{128, 24, 64};
    });
    segmentation::SegmentationOptions options;
    options.max_colors = 6;
    auto seg = segmentation::segment(img, options);
    REQUIRE(seg.has_value());
    simplify_colours(*seg, Millimeters{0.1});
    const auto plan = propose_colour_plan(*seg, Millimeters{0.1});
    CHECK(std::ranges::count_if(
              plan, [](const auto& e) { return e.choice.role != ColourRole::Omit; }) == 1);
}
