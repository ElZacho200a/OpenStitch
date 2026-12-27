// SPDX-License-Identifier: Apache-2.0
#include "colour_plan_draft.hpp"

#include <algorithm>
#include <cstddef>

namespace openstitch::desktop_v2 {

namespace {

using autodigitize::ColourRole;
using autodigitize::ColourScope;

int sewnColours(const std::vector<autodigitize::ColourPlanEntry>& entries) {
    return static_cast<int>(std::ranges::count_if(
        entries, [](const auto& e) { return e.choice.role != ColourRole::Omit; }));
}

// Entrée du plan qui décide de chaque région (-1 : aucune), indexée par étiquette.
std::vector<int> entryOfLabel(const segmentation::Segmentation& seg,
                              const std::vector<autodigitize::ColourChoice>& choices) {
    std::vector<char> outer(seg.region_slots.size() + 1, 0);
    for (const RegionId id : segmentation::border_touching_regions(seg)) {
        if (id.value < outer.size()) {
            outer[id.value] = 1;
        }
    }
    std::vector<int> out(seg.region_slots.size() + 1, -1);
    for (std::size_t s = 0; s < seg.region_slots.size(); ++s) {
        if (!seg.region_slots[s]) {
            continue;
        }
        for (std::size_t c = 0; c < choices.size(); ++c) {
            const auto& choice = choices[c];
            if (choice.rgb == seg.region_slots[s]->rgb &&
                (choice.scope == ColourScope::All ||
                 (choice.scope == ColourScope::Outer) == (outer[s + 1] != 0))) {
                out[s + 1] = static_cast<int>(c);
                break;
            }
        }
    }
    return out;
}

} // namespace

Result<ColourPlanDraft> draftColourPlan(const image::Image& image, Millimeters mm_per_px,
                                        const segmentation::SegmentationOptions& options,
                                        const TaskContext& task) {
    ColourPlanDraft best;
    segmentation::SegmentationOptions tried = options;
    for (int attempt = 0; attempt < 3; ++attempt) {
        if (task.cancelled()) {
            return cancelled_error();
        }
        auto seg = segmentation::segment(image, tried);
        if (!seg) {
            return std::unexpected(seg.error());
        }
        autodigitize::simplify_colours(*seg, mm_per_px);
        auto entries = autodigitize::propose_colour_plan(*seg, mm_per_px);
        const int sewn = sewnColours(entries);
        if (attempt > 0 && (sewn > options.max_colors || sewn <= sewnColours(best.entries))) {
            break; // trop de couleurs, ou aucune de plus : l'essai précédent reste
        }
        best = {std::move(*seg), std::move(entries), tried};
        if (sewn >= options.max_colors) {
            break;
        }
        tried.max_colors = std::min(64, tried.max_colors + options.max_colors - sewn);
    }
    if (task.cancelled()) {
        return cancelled_error();
    }
    return best;
}

std::optional<MotifBox> motifWithoutMargins(const ColourPlanDraft& draft) {
    const auto& seg = draft.segmentation;
    std::vector<autodigitize::ColourChoice> choices;
    for (const auto& e : draft.entries) {
        choices.push_back(e.choice);
    }
    const auto entry = entryOfLabel(seg, choices);
    std::vector<int> rows(static_cast<std::size_t>(std::max(0, seg.height)), 0);
    std::vector<int> columns(static_cast<std::size_t>(std::max(0, seg.width)), 0);
    for (int y = 0; y < seg.height; ++y) {
        for (int x = 0; x < seg.width; ++x) {
            const auto label = seg.labels[static_cast<std::size_t>(y) * seg.width + x];
            const int e = label == 0 ? -1 : entry[label];
            if (e >= 0 && choices[static_cast<std::size_t>(e)].role != ColourRole::Omit) {
                ++rows[static_cast<std::size_t>(y)];
                ++columns[static_cast<std::size_t>(x)];
            }
        }
    }
    const auto span = [](const std::vector<int>& counts) {
        const auto used = [](int n) { return n > 0; };
        const auto first = std::ranges::find_if(counts, used);
        const auto last = std::find_if(counts.rbegin(), counts.rend(), used);
        return first == counts.end() ? std::pair{0, 0}
                                     : std::pair{static_cast<int>(first - counts.begin()),
                                                 static_cast<int>(counts.rend() - last)};
    };
    auto [x0, x1] = span(columns);
    auto [y0, y1] = span(rows);
    if (x1 <= x0 || y1 <= y0) {
        return std::nullopt;
    }
    // Un liseré de fond est gardé : il sert à reconnaître le tissu.
    const int air = std::max(4, std::max(x1 - x0, y1 - y0) / 50);
    x0 = std::max(0, x0 - air);
    y0 = std::max(0, y0 - air);
    x1 = std::min(seg.width, x1 + air);
    y1 = std::min(seg.height, y1 + air);
    const double kept =
        static_cast<double>(x1 - x0) * (y1 - y0) / (static_cast<double>(seg.width) * seg.height);
    if (kept > 0.85 || x1 - x0 < 16 || y1 - y0 < 16) {
        return std::nullopt;
    }
    return MotifBox{x0, y0, x1 - x0, y1 - y0};
}

std::vector<std::uint8_t> renderColourPlan(const segmentation::Segmentation& seg,
                                           const std::vector<autodigitize::ColourChoice>& choices,
                                           int highlight) {
    const auto entry = entryOfLabel(seg, choices);
    std::vector<std::array<std::uint8_t, 4>> paint(entry.size(), {0, 0, 0, 0});
    for (std::size_t l = 1; l < entry.size(); ++l) {
        if (entry[l] < 0) {
            continue;
        }
        const auto& choice = choices[static_cast<std::size_t>(entry[l])];
        const bool shown = entry[l] == highlight;
        if (choice.role == ColourRole::Omit && !shown) {
            continue; // le tissu ; survolée, sa couleur apparaît pour qu'on la situe
        }
        const auto rgb = choice.becomes.value_or(choice.rgb);
        const std::uint8_t alpha = highlight < 0 || shown ? 255 : 50;
        paint[l] = {rgb[0], rgb[1], rgb[2], alpha};
    }
    std::vector<std::uint8_t> out(seg.labels.size() * 4);
    for (std::size_t i = 0; i < seg.labels.size(); ++i) {
        std::ranges::copy(paint[seg.labels[i]], out.begin() + static_cast<std::ptrdiff_t>(i * 4));
    }
    return out;
}

} // namespace openstitch::desktop_v2
