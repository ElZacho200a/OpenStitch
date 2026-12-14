// SPDX-License-Identifier: Apache-2.0
// SEG-PALETTE-01 : segmentation guidee par des couleurs epinglees.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <set>
#include <vector>

#include "openstitch/segmentation/segmentation.hpp"

using namespace openstitch;
using namespace openstitch::segmentation;

namespace {

image::Image canvas(int w, int h, PaletteRgb rgb) {
    image::Image img;
    img.width = w;
    img.height = h;
    img.rgba.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4, 255);
    for (std::size_t i = 0; i + 3 < img.rgba.size(); i += 4) {
        std::copy(rgb.begin(), rgb.end(), img.rgba.begin() + static_cast<std::ptrdiff_t>(i));
    }
    return img;
}

void fill(image::Image& img, int x0, int y0, int x1, int y1, PaletteRgb rgb, std::uint8_t a = 255) {
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            const auto i = (static_cast<std::size_t>(y) * static_cast<std::size_t>(img.width) +
                            static_cast<std::size_t>(x)) *
                           4;
            std::copy(rgb.begin(), rgb.end(), img.rgba.begin() + static_cast<std::ptrdiff_t>(i));
            img.rgba[i + 3] = a;
        }
    }
}

constexpr PaletteRgb kRed{220, 30, 30};
constexpr PaletteRgb kGreen{30, 200, 30};
constexpr PaletteRgb kBlue{30, 30, 220};
constexpr PaletteRgb kYellow{230, 220, 40};

image::Image four_bands() {
    auto img = canvas(40, 10, kRed);
    fill(img, 10, 0, 20, 10, kGreen);
    fill(img, 20, 0, 30, 10, kBlue);
    fill(img, 30, 0, 40, 10, kYellow);
    return img;
}

std::set<PaletteRgb> colours(const Segmentation& seg) {
    std::set<PaletteRgb> out;
    for (const auto& r : seg.region_slots) {
        if (r) {
            out.insert(r->rgb);
        }
    }
    return out;
}

ColorReference ref(std::uint32_t id, PaletteRgb rgb) {
    return ColorReference{id, rgb, {}};
}

} // namespace

TEST_CASE("palette: pinned colours are kept exactly and completed up to the budget") {
    const auto img = four_bands();
    SegmentationOptions options{.max_colors = 4, .min_region_px = 1};
    options.references = {ref(1, {216, 34, 34})}; // proche du rouge, pas identique
    const auto seg = segment(img, options);
    REQUIRE(seg);
    const auto found = colours(*seg);
    CHECK(found.size() == 4);
    CHECK(found.contains(PaletteRgb{216, 34, 34}));
    CHECK_FALSE(found.contains(kRed));
}

TEST_CASE("palette: no automatic colour duplicates a pinned one") {
    const auto img = four_bands();
    SegmentationOptions options{.max_colors = 8, .min_region_px = 1};
    options.references = {ref(1, kRed), ref(2, kGreen)};
    const auto seg = segment(img, options);
    REQUIRE(seg);
    const auto found = colours(*seg);
    CHECK(found.size() == 4); // N est un plafond : pas de nuance inventee
    for (const PaletteRgb& c : found) {
        if (c != kRed && c != kGreen) {
            CHECK(perceptual_distance(c, kRed) > PaletteThresholds{}.duplicate);
            CHECK(perceptual_distance(c, kGreen) > PaletteThresholds{}.duplicate);
        }
    }
}

TEST_CASE("palette: a full palette imposes its colours only") {
    const auto img = four_bands();
    SegmentationOptions options{.max_colors = 2, .min_region_px = 1};
    options.references = {ref(1, kRed), ref(2, kBlue)};
    const auto seg = segment(img, options);
    REQUIRE(seg);
    CHECK(colours(*seg) == std::set<PaletteRgb>{kRed, kBlue});
}

TEST_CASE("palette: more pins than the budget is refused") {
    SegmentationOptions options{.max_colors = 2};
    options.references = {ref(1, kRed), ref(2, kBlue), ref(3, kGreen)};
    CHECK_FALSE(segment(four_bands(), options));
}

TEST_CASE("palette: a rare pinned detail survives the cleanup") {
    auto img = canvas(60, 60, {240, 240, 240});
    fill(img, 20, 20, 23, 23, kRed); // 9 px, sous le seuil de 16
    SegmentationOptions options{.max_colors = 2, .min_region_px = 16};
    options.references = {ref(1, kRed)};
    const auto guided = segment(img, options);
    REQUIRE(guided);
    CHECK(colours(*guided).contains(kRed));
}

TEST_CASE("palette: attached samples classify their pixels to the reference") {
    auto img = canvas(30, 10, kRed);
    fill(img, 10, 0, 20, 10, {170, 30, 30});
    fill(img, 20, 0, 30, 10, kBlue);
    SegmentationOptions options{.max_colors = 3, .min_region_px = 1};
    options.references = {ref(1, kRed)};
    options.references[0].samples = {{170, 30, 30}};
    const auto seg = segment(img, options);
    REQUIRE(seg);
    CHECK(seg->labels[0] == seg->labels[15]);
}

TEST_CASE("palette: guided segmentation is deterministic and respects transparency") {
    auto img = four_bands();
    fill(img, 0, 0, 40, 2, kGreen, 0);
    SegmentationOptions options{.max_colors = 3, .min_region_px = 1, .smoothing_radius_px = 1};
    options.references = {ref(1, kBlue)};
    const auto a = segment(img, options);
    const auto b = segment(img, options);
    REQUIRE(a);
    REQUIRE(b);
    CHECK(a->labels == b->labels);
    CHECK(a->labels[0] == 0);
    CHECK(colours(*a).size() <= 3);
}

TEST_CASE("palette: no reference keeps the automatic path") {
    const auto img = four_bands();
    const SegmentationOptions plain{.max_colors = 4, .min_region_px = 1};
    SegmentationOptions empty = plain;
    empty.references.clear();
    const auto a = segment(img, plain);
    const auto b = segment(img, empty);
    REQUIRE(a);
    REQUIRE(b);
    CHECK(a->labels == b->labels);
}

TEST_CASE("palette: finalize keeps pinned colours and averages otherwise") {
    auto img = canvas(20, 10, {200, 0, 0});
    fill(img, 0, 0, 20, 5, {210, 0, 0});
    SegmentationOptions options{.max_colors = 2, .min_region_px = 1};
    options.references = {ref(1, {205, 0, 0}), ref(2, kBlue)};
    auto seg = segment(img, options);
    REQUIRE(seg);
    finalize_region_colors(*seg, img, options);
    CHECK(colours(*seg) == std::set<PaletteRgb>{{205, 0, 0}});
}

TEST_CASE("palette: picking classifies duplicates near shades and new colours") {
    std::vector<ColorReference> refs;
    CHECK(add_pick(refs, kRed, 3).outcome == PickOutcome::Added);
    for (int i = 0; i < 20; ++i) {
        const PaletteRgb noisy{static_cast<std::uint8_t>(220 + i % 3), 30, 30};
        CHECK(add_pick(refs, noisy, 3).outcome == PickOutcome::Duplicate);
    }
    CHECK(refs.size() == 1);
    CHECK(refs[0].samples.size() <= kMaxReferenceSamples);

    const PaletteRgb shade{200, 30, 30};
    REQUIRE(classify_pick(shade, refs).kind == PickKind::Near);
    CHECK(add_pick(refs, shade, 3).outcome == PickOutcome::Near);
    CHECK(refs.size() == 1);
    CHECK(add_pick(refs, shade, 3, PickDecision::KeepSeparate).outcome == PickOutcome::Added);
    CHECK(add_pick(refs, shade, 3, PickDecision::KeepSeparate).outcome == PickOutcome::Duplicate);
    CHECK(add_pick(refs, kBlue, 3).outcome == PickOutcome::Added);
    CHECK(add_pick(refs, kGreen, 3).outcome == PickOutcome::Full);
    REQUIRE(refs.size() == 3);
    CHECK(refs[0].rgb == kRed); // l'ancre ne bouge jamais
    CHECK(refs[2].id == 3);
}

TEST_CASE("palette: attaching a far colour never drags the reference") {
    std::vector<ColorReference> refs{ref(1, kRed)};
    CHECK(add_pick(refs, kBlue, 4, PickDecision::AttachNearest).outcome == PickOutcome::Attached);
    CHECK(refs[0].samples.empty());
}

TEST_CASE("palette: sampling stays on the clicked side of an edge") {
    auto img = canvas(10, 10, kRed);
    fill(img, 5, 0, 10, 10, kBlue);
    fill(img, 0, 0, 1, 1, kRed, 0);
    CHECK(sample_color(img, 4, 5, 2) == kRed);
    CHECK(sample_color(img, 5, 5, 2) == kBlue);
    CHECK_FALSE(sample_color(img, 0, 0));
    CHECK_FALSE(sample_color(img, -1, 3));
    CHECK_FALSE(sample_color(img, 10, 3));
}
