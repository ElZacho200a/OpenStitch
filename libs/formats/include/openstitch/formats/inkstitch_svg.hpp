// SPDX-License-Identifier: Apache-2.0
// Lecture des lettres d'une police Ink/Stitch (HP-TXT-015) : un SVG dont chaque calque
// « GlyphLayer-X » contient les tracés numérisés de la lettre X, avec leurs réglages de couture en
// attributs. Ici, lecture seule : la conversion en objets OpenStitch est dans `project_ops`.
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openstitch/core/error.hpp"
#include "openstitch/geometry/path.hpp"

namespace openstitch::formats {

// Unité des chasses et du crénage d'Ink/Stitch : le pixel CSS (1/96 de pouce).
inline constexpr double kInkstitchUnitMm = 25.4 / 96.0;

struct InkstitchShape {
    std::string id;
    // Sous-tracés dans l'ordre du fichier, ouverts ou fermés (rails et barreaux d'un satin
    // compris).
    std::vector<geometry::Path> subpaths;
    std::vector<geometry::PathSet> regions; // surfaces (extérieur + trous) si `fill` est présent
    std::optional<std::array<std::uint8_t, 3>> fill;   // absent : pas de remplissage
    std::optional<std::array<std::uint8_t, 3>> stroke; // absent : pas de trait
    Micrometers stroke_width{0};
    // Attributs de couture, sans préfixe : `satin_column`, `zigzag_spacing_mm`, `angle`...
    std::map<std::string, std::string, std::less<>> settings;
    std::optional<Vec2um> start_point; // symboles « point de départ / d'arrivée » reliés au tracé
    std::optional<Vec2um> end_point;
    bool trim_after{false};
    bool clipped{false}; // découpé par un clip-path : la forme visible est plus petite

    [[nodiscard]] std::string setting(std::string_view name) const; // "" si absent
    [[nodiscard]] bool flag(std::string_view name, bool fallback) const;
    // Premier nombre de la valeur (certains réglages en acceptent plusieurs).
    [[nodiscard]] double number(std::string_view name, double fallback) const;
};

struct InkstitchLayer {
    std::string label; // sans « GlyphLayer- » : un caractère, ou un nom de forme contextuelle
    std::vector<InkstitchShape> shapes;
};

// Repère : µm, Y vers le haut, origine à l'abscisse 0 du dessin sur la ligne de base.
struct InkstitchGlyphs {
    std::vector<InkstitchLayer> layers;
    bool has_baseline{false}; // repère « baseline » présent ; sinon le haut de la page fait foi
    std::vector<std::string> warnings;
};

[[nodiscard]] Result<InkstitchGlyphs> decode_inkstitch_glyphs(std::span<const std::uint8_t> bytes);
[[nodiscard]] Result<InkstitchGlyphs> read_inkstitch_glyphs(const std::filesystem::path& path);

} // namespace openstitch::formats
