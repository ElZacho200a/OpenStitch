// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "openstitch/image/image.hpp"

// SEG-PALETTE-01 : segmentation guidée. L'utilisateur épingle des couleurs (« références ») ; le
// moteur les garde telles quelles et complète jusqu'à `max_colors` avec des couleurs
// automatiques qui ne les doublonnent pas.
namespace openstitch::segmentation {

using PaletteRgb = std::array<std::uint8_t, 3>;

inline constexpr std::size_t kMaxReferenceSamples = 8;

struct ColorReference {
    std::uint32_t id{0}; // stable : jamais renuméroté quand on en retire une autre
    PaletteRgb rgb{};    // couleur d'ancrage : c'est la couleur de sortie, jamais déplacée
    // Autres prélèvements rattachés à cette référence : leurs pixels lui sont affectés.
    std::vector<PaletteRgb> samples;

    bool operator==(const ColorReference&) const = default;
};

// Palette d'une segmentation appliquée (enregistrée dans le projet).
struct SegmentationPalette {
    int max_colors{8};
    std::vector<ColorReference> references;

    bool operator==(const SegmentationPalette&) const = default;
};

// Seuils CIEDE2000. `duplicate` <= `nearby`. Valeurs provisoires, à calibrer sur des images
// réelles (docs/source/segmentation.md).
struct PaletteThresholds {
    double duplicate{3.0}; // même couleur : ne consomme pas de place
    double nearby{8.0};    // nuance proche : l'utilisateur tranche
    double sample{1.0};    // en dessous : prélèvement déjà connu, non conservé
};

// « #RRGGBB » ou « RRGGBB » ; nullopt sinon.
[[nodiscard]] std::optional<PaletteRgb> parse_hex_color(std::string_view text);

// Écart perceptuel CIEDE2000 entre deux couleurs sRGB 8 bits.
[[nodiscard]] double perceptual_distance(PaletteRgb a, PaletteRgb b);

enum class PickKind { New, Duplicate, Near };

struct PickMatch {
    PickKind kind{PickKind::New};
    std::size_t index{0}; // référence la plus proche (si kind != New)
    double distance{0.0};
};

// Compare un prélèvement aux références (ancres et prélèvements rattachés). Égalité : la
// référence de plus petit indice.
[[nodiscard]] PickMatch classify_pick(PaletteRgb color,
                                      const std::vector<ColorReference>& references,
                                      const PaletteThresholds& thresholds = {});

enum class PickDecision {
    Auto,          // doublon : rien de neuf ; proche : rien n'est modifié ; sinon nouvelle
    KeepSeparate,  // nouvelle référence même si proche ou doublon
    AttachNearest, // rattache à la référence la plus proche
};

enum class PickOutcome { Added, Duplicate, Near, Attached, Full };

struct PickResult {
    PickOutcome outcome{PickOutcome::Added};
    std::size_t index{0}; // référence concernée (sans objet pour Full)
    double distance{0.0};
};

// Applique un prélèvement à la palette. `Full` : `max_colors` références déjà épinglées, rien
// n'est modifié (jamais de remplacement silencieux).
PickResult add_pick(std::vector<ColorReference>& references, PaletteRgb color, int max_colors,
                    PickDecision decision = PickDecision::Auto,
                    const PaletteThresholds& thresholds = {});

// Prélèvement robuste autour de (x, y) : pixels opaques du carré de rayon `radius` (0..4) du
// même côté d'un contour que le pixel visé (écart <= `edge_delta_e`) ; renvoie le pixel réel
// le plus proche de leur médiane. nullopt : hors image ou pixel transparent.
[[nodiscard]] std::optional<PaletteRgb> sample_color(const image::Image& img, int x, int y,
                                                     int radius = 1,
                                                     std::uint8_t alpha_threshold = 128,
                                                     double edge_delta_e = 10.0);

} // namespace openstitch::segmentation
