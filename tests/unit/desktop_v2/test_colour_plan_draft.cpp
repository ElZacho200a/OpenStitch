// SPDX-License-Identifier: Apache-2.0
// Étape « Couleurs » du mode Simple (UX-NOVICE-02), sans Qt : couleurs retenues, marges, aperçu.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <functional>
#include <span>
#include <stop_token>

#include "colour_plan_draft.hpp"

using namespace openstitch;
using namespace openstitch::desktop_v2;
using autodigitize::ColourRole;

namespace {

using Rgb = std::array<std::uint8_t, 3>;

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

// Un carré bicolore de 100 px au milieu d'une feuille de 300 × 400.
image::Image sheet() {
    return picture(300, 400, [](int x, int y) {
        if (x < 100 || x >= 200 || y < 150 || y >= 250) {
            return Rgb{250, 250, 246};
        }
        return x < 150 ? Rgb{200, 30, 40} : Rgb{30, 60, 200};
    });
}

ColourPlanDraft draftOf(const image::Image& img, int colours) {
    segmentation::SegmentationOptions options;
    options.max_colors = colours;
    auto draft = draftColourPlan(img, Millimeters{0.2}, options, {});
    REQUIRE(draft.has_value());
    return std::move(*draft);
}

std::vector<autodigitize::ColourChoice> choicesOf(const ColourPlanDraft& draft) {
    std::vector<autodigitize::ColourChoice> out;
    for (const auto& e : draft.entries) {
        out.push_back(e.choice);
    }
    return out;
}

int sewn(const ColourPlanDraft& draft) {
    return static_cast<int>(std::ranges::count_if(
        draft.entries, [](const auto& e) { return e.choice.role != ColourRole::Omit; }));
}

} // namespace

TEST_CASE("plan de couleurs : les marges du papier sont mesurees") {
    const auto draft = draftOf(sheet(), 4);
    CHECK(sewn(draft) == 2);
    const auto box = motifWithoutMargins(draft);
    REQUIRE(box.has_value());
    CHECK(box->x >= 90);
    CHECK(box->x <= 100);
    CHECK(box->y >= 140);
    CHECK(box->y <= 150);
    CHECK(box->x + box->w >= 200);
    CHECK(box->x + box->w <= 210);
}

TEST_CASE("plan de couleurs : une image pleine n'est pas recadree") {
    const auto full = picture(200, 200, [](int x, int y) {
        return y < 100 ? (x < 100 ? Rgb{200, 30, 40} : Rgb{30, 160, 60})
                       : (x < 100 ? Rgb{40, 60, 200} : Rgb{240, 220, 40});
    });
    CHECK_FALSE(motifWithoutMargins(draftOf(full, 6)).has_value());
}

TEST_CASE("plan de couleurs : le papier ne prend pas la place d'un fil") {
    // Cinq bandes de couleurs franches sur du papier, cinq fils demandés : toutes sont gardées.
    const std::array<Rgb, 5> bands{
        {{200, 30, 40}, {30, 160, 60}, {40, 60, 200}, {240, 200, 40}, {120, 40, 130}}};
    const auto img = picture(300, 200, [&](int x, int y) {
        return x < 25 || x >= 275 || y < 40 || y >= 160
                   ? Rgb{255, 255, 255}
                   : bands[static_cast<std::size_t>((x - 25) / 50)];
    });
    const auto draft = draftOf(img, 5);
    CHECK(sewn(draft) == 5);
    CHECK(draft.options.max_colors > 5);
}

TEST_CASE("plan de couleurs : apercu, tissu nu et couleur reperee") {
    const auto draft = draftOf(sheet(), 4);
    auto choices = choicesOf(draft);
    const auto at = [&](const std::vector<std::uint8_t>& rgba, int x, int y) {
        return std::span{rgba}.subspan((static_cast<std::size_t>(y) * 300 + x) * 4, 4);
    };
    const auto plain = renderColourPlan(draft.segmentation, choices);
    REQUIRE(plain.size() == 300U * 400U * 4U);
    CHECK(at(plain, 10, 10)[3] == 0);
    CHECK(at(plain, 120, 200)[3] == 255);
    CHECK(at(plain, 120, 200)[0] > 150);

    const auto red = std::ranges::find_if(
        choices, [](const auto& c) { return c.role != ColourRole::Omit && c.rgb[0] > 150; });
    REQUIRE(red != choices.end());
    const auto spotted =
        renderColourPlan(draft.segmentation, choices, static_cast<int>(red - choices.begin()));
    CHECK(at(spotted, 120, 200)[3] == 255);
    CHECK(at(spotted, 180, 200)[3] < 100);

    red->becomes = Rgb{1, 2, 3};
    CHECK(at(renderColourPlan(draft.segmentation, choices), 120, 200)[2] == 3);
    red->role = ColourRole::Omit;
    CHECK(at(renderColourPlan(draft.segmentation, choices), 120, 200)[3] == 0);
}

TEST_CASE("plan de couleurs : annulable") {
    std::stop_source stop;
    stop.request_stop();
    TaskContext task;
    task.stop = stop.get_token();
    CHECK_FALSE(draftColourPlan(sheet(), Millimeters{0.2}, {}, task).has_value());
}
