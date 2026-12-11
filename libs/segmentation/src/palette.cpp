// SPDX-License-Identifier: Apache-2.0
#include "openstitch/segmentation/palette.hpp"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <limits>

#include "openstitch/thread_palette/color_distance.hpp"

namespace openstitch::segmentation {

std::optional<PaletteRgb> parse_hex_color(std::string_view text) {
    if (!text.empty() && text.front() == '#') {
        text.remove_prefix(1);
    }
    std::uint32_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value, 16);
    if (text.size() != 6 || error != std::errc{} || end != text.data() + text.size()) {
        return std::nullopt;
    }
    return PaletteRgb{static_cast<std::uint8_t>(value >> 16), static_cast<std::uint8_t>(value >> 8),
                      static_cast<std::uint8_t>(value)};
}

double perceptual_distance(PaletteRgb a, PaletteRgb b) {
    return thread_palette::ciede2000(thread_palette::to_cielab(a), thread_palette::to_cielab(b));
}

PickMatch classify_pick(PaletteRgb color, const std::vector<ColorReference>& references,
                        const PaletteThresholds& thresholds) {
    PickMatch match;
    double best = std::numeric_limits<double>::max();
    for (std::size_t i = 0; i < references.size(); ++i) {
        double d = perceptual_distance(color, references[i].rgb);
        for (const PaletteRgb& s : references[i].samples) {
            d = std::min(d, perceptual_distance(color, s));
        }
        if (d < best) {
            best = d;
            match.index = i;
        }
    }
    if (references.empty()) {
        return match;
    }
    match.distance = best;
    if (best <= thresholds.duplicate) {
        match.kind = PickKind::Duplicate;
    } else if (best <= thresholds.nearby) {
        match.kind = PickKind::Near;
    }
    return match;
}

namespace {

// Rattache un prélèvement : ignoré s'il est déjà connu, s'il s'éloigne trop de l'ANCRE (pas de
// dérive de proche en proche) ou si la référence est pleine.
void attach_sample(ColorReference& reference, PaletteRgb color,
                   const PaletteThresholds& thresholds) {
    if (reference.samples.size() >= kMaxReferenceSamples ||
        perceptual_distance(color, reference.rgb) > thresholds.nearby ||
        perceptual_distance(color, reference.rgb) <= thresholds.sample) {
        return;
    }
    for (const PaletteRgb& s : reference.samples) {
        if (perceptual_distance(color, s) <= thresholds.sample) {
            return;
        }
    }
    reference.samples.push_back(color);
}

} // namespace

PickResult add_pick(std::vector<ColorReference>& references, PaletteRgb color, int max_colors,
                    PickDecision decision, const PaletteThresholds& thresholds) {
    const PickMatch match = classify_pick(color, references, thresholds);
    PickResult result{PickOutcome::Added, match.index, match.distance};
    // Couleur identique à une ancre : jamais deux entrées, même forcée.
    const bool exact = !references.empty() && std::ranges::any_of(references, [&](const auto& r) {
        return r.rgb == color;
    });
    if (exact) {
        for (std::size_t i = 0; i < references.size(); ++i) {
            if (references[i].rgb == color) {
                return {PickOutcome::Duplicate, i, 0.0};
            }
        }
    }
    if (!references.empty()) {
        if (decision == PickDecision::AttachNearest) {
            attach_sample(references[match.index], color, thresholds);
            result.outcome = PickOutcome::Attached;
            return result;
        }
        if (decision == PickDecision::Auto && match.kind == PickKind::Duplicate) {
            attach_sample(references[match.index], color, thresholds);
            result.outcome = PickOutcome::Duplicate;
            return result;
        }
        if (decision == PickDecision::Auto && match.kind == PickKind::Near) {
            result.outcome = PickOutcome::Near;
            return result;
        }
    }
    if (references.size() >= static_cast<std::size_t>(std::max(max_colors, 0))) {
        result.outcome = PickOutcome::Full;
        return result;
    }
    std::uint32_t id = 0;
    for (const auto& r : references) {
        id = std::max(id, r.id);
    }
    references.push_back({id + 1, color, {}});
    result.index = references.size() - 1;
    return result;
}

std::optional<PaletteRgb> sample_color(const image::Image& img, int x, int y, int radius,
                                       std::uint8_t alpha_threshold, double edge_delta_e) {
    if (img.empty() || x < 0 || y < 0 || x >= img.width || y >= img.height) {
        return std::nullopt;
    }
    const auto pixel = [&](int px, int py) {
        return img.rgba.data() +
               (static_cast<std::size_t>(py) * static_cast<std::size_t>(img.width) +
                static_cast<std::size_t>(px)) *
                   4;
    };
    const std::uint8_t* center = pixel(x, y);
    if (center[3] < alpha_threshold) {
        return std::nullopt;
    }
    const PaletteRgb target{center[0], center[1], center[2]};
    const int r = std::clamp(radius, 0, 4);
    std::vector<PaletteRgb> kept;
    for (int py = std::max(0, y - r); py <= std::min(img.height - 1, y + r); ++py) {
        for (int px = std::max(0, x - r); px <= std::min(img.width - 1, x + r); ++px) {
            const std::uint8_t* p = pixel(px, py);
            const PaletteRgb c{p[0], p[1], p[2]};
            if (p[3] >= alpha_threshold && perceptual_distance(target, c) <= edge_delta_e) {
                kept.push_back(c);
            }
        }
    }
    PaletteRgb median{};
    for (std::size_t ch = 0; ch < 3; ++ch) {
        std::vector<std::uint8_t> values;
        values.reserve(kept.size());
        for (const PaletteRgb& c : kept) {
            values.push_back(c[ch]);
        }
        std::ranges::sort(values);
        median[ch] = values[values.size() / 2];
    }
    PaletteRgb best = target;
    int bestDistance = std::numeric_limits<int>::max();
    for (const PaletteRgb& c : kept) {
        const int d =
            std::abs(c[0] - median[0]) + std::abs(c[1] - median[1]) + std::abs(c[2] - median[2]);
        if (d < bestDistance) {
            bestDistance = d;
            best = c;
        }
    }
    return best;
}

} // namespace openstitch::segmentation
