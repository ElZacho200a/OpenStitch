// SPDX-License-Identifier: Apache-2.0
// Plan de couleurs (UX-NOVICE-02) : séparer les traits des surfaces, retirer les liserés d'image.
#include <catch2/catch_test_macros.hpp>
#include <functional>

#include "openstitch/segmentation/stroke_split.hpp"

using namespace openstitch;
using namespace openstitch::segmentation;

namespace {

using Rgb = std::array<std::uint8_t, 3>;
constexpr Rgb kWhite{255, 255, 255};
constexpr Rgb kBlack{10, 10, 10};
constexpr Rgb kRed{200, 20, 20};

// Une région par valeur renvoyée (1, 2, 3...), 0 = aucune.
Segmentation make(int w, int h, const std::vector<Rgb>& colours,
                  const std::function<std::uint32_t(int, int)>& label) {
    Segmentation seg;
    seg.width = w;
    seg.height = h;
    for (std::size_t i = 0; i < colours.size(); ++i) {
        Region region;
        region.id = RegionId{i + 1};
        region.rgb = colours[i];
        seg.region_slots.push_back(region);
    }
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const auto l = label(x, y);
            seg.labels.push_back(l);
            if (l != 0) {
                ++seg.region_slots[l - 1]->pixel_count;
            }
        }
    }
    return seg;
}

StrokeSplitOptions options() {
    StrokeSplitOptions o;
    o.max_width_px = 20;
    o.wide_width_px = 12;
    o.min_length_px = 8;
    return o;
}

} // namespace

TEST_CASE("traits : une ligne est un trait, un carre plein n'en est pas un") {
    const auto seg = make(200, 100, {kWhite, kBlack, kBlack}, [](int x, int y) -> std::uint32_t {
        if (y >= 10 && y < 15 && x >= 10 && x < 190) {
            return 2;
        }
        return x >= 60 && x < 110 && y >= 40 && y < 90 ? 3 : 1;
    });
    const auto split = split_strokes(seg, kBlack, options());
    REQUIRE(split.strokes.size() == seg.labels.size());
    CHECK(split.colour_pixels == 180U * 5U + 50U * 50U);
    CHECK(split.strokes[12 * 200 + 100] != 0);
    CHECK(split.strokes[65 * 200 + 85] == 0);
    CHECK(split.strokes[41 * 200 + 61] == 0); // coin du carré : pas une miette de trait
    CHECK(split.strokes[80 * 200 + 5] == 0);
}

TEST_CASE("traits : le trait qui sort d'une surface est pris, pas la surface") {
    const auto seg = make(200, 100, {kWhite, kBlack}, [](int x, int y) -> std::uint32_t {
        const bool body = x >= 10 && x < 70 && y >= 20 && y < 80;
        const bool tail = x >= 70 && x < 190 && y >= 47 && y < 53;
        return body || tail ? 2 : 1;
    });
    const auto split = split_strokes(seg, kBlack, options());
    REQUIRE(!split.strokes.empty());
    CHECK(split.strokes[50 * 200 + 150] != 0);
    CHECK(split.strokes[50 * 200 + 40] == 0);
}

TEST_CASE("traits : sous un trait retire, les deux surfaces se rejoignent au milieu") {
    auto seg = make(100, 40, {kWhite, kBlack, kRed}, [](int x, int) -> std::uint32_t {
        return x < 45 ? 1 : x < 55 ? 2 : 3;
    });
    std::vector<char> strokes(seg.labels.size(), 0);
    for (std::size_t i = 0; i < strokes.size(); ++i) {
        strokes[i] = seg.labels[i] == 2;
    }
    fill_under_strokes(seg, strokes);
    CHECK(seg.labels[20 * 100 + 46] == 1);
    CHECK(seg.labels[20 * 100 + 53] == 3);
    CHECK(!seg.region_slots[1]);
    REQUIRE(seg.region_slots[0]);
    REQUIRE(seg.region_slots[2]);
    CHECK(seg.region_slots[0]->pixel_count + seg.region_slots[2]->pixel_count == 4000U);
}

TEST_CASE("lisere : une bande melange de ses voisines disparait, un vrai trait reste") {
    const auto band = [](Rgb middle, int width) {
        return make(100, 40, {kWhite, middle, kRed}, [width](int x, int) -> std::uint32_t {
            return x < 50 ? 1 : x < 50 + width ? 2 : 3;
        });
    };
    const Rgb blend{228, 138, 138}; // à mi-chemin entre le blanc et le rouge
    auto soft = band(blend, 2);
    CHECK(dissolve_edge_blends(soft, 4.0) == 1U);
    CHECK(!soft.region_slots[1]);

    auto wide = band(blend, 20); // une vraie zone rose
    CHECK(dissolve_edge_blends(wide, 4.0) == 0U);
    auto outline = band(kBlack, 2); // un contour noir n'est pas un mélange
    CHECK(dissolve_edge_blends(outline, 4.0) == 0U);
    CHECK(outline.region_slots[1]);
}

TEST_CASE("voisines de meme couleur : reunies seulement si elles se touchent") {
    auto seg = make(90, 10, {kRed, kRed, kWhite, kRed}, [](int x, int) -> std::uint32_t {
        return x < 20 ? 1 : x < 40 ? 2 : x < 60 ? 3 : 4;
    });
    CHECK(merge_same_colour_neighbours(seg) == 1U);
    REQUIRE(seg.region_slots[0]);
    CHECK(seg.region_slots[0]->pixel_count == 400U);
    CHECK(!seg.region_slots[1]);
    CHECK(seg.region_slots[3]);
}

TEST_CASE("plan de couleurs : une segmentation vide ne casse rien") {
    Segmentation empty;
    CHECK(split_strokes(empty, kBlack, options()).strokes.empty());
    CHECK(dissolve_edge_blends(empty, 4.0) == 0U);
    CHECK(merge_same_colour_neighbours(empty) == 0U);
}
