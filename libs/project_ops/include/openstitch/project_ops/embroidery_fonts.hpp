// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "openstitch/core/error.hpp"
#include "openstitch/core/ids.hpp"
#include "openstitch/core/units.hpp"
#include "openstitch/document/project.hpp"

namespace openstitch::project_ops {

// Enregistrer des objets du projet comme UNE lettre d'une police de broderie `.osfont`
// (HP-TXT-002). Le fichier est créé s'il n'existe pas ; une lettre déjà présente est remplacée.
struct FontGlyphRequest {
    std::filesystem::path font;
    std::string character;          // un seul caractère, UTF-8
    std::vector<ObjectId> objects;  // formes ou broderies ; vide = tout le projet
    Micrometers cap_height{10'000}; // hauteur de capitale à laquelle la lettre est dessinée ici
    std::optional<Micrometers> baseline; // ordonnée de la ligne de base ; absent = bas des objets
    std::optional<Micrometers> bearing;  // blanc de chaque côté ; absent = 8 % de la capitale
    std::optional<Micrometers> advance;  // chasse ; absente = largeur + deux blancs
    // Fiche de la police, à la création ; ensuite, une valeur non vide remplace l'ancienne.
    std::string name;
    std::string author;
    std::string license;
};

struct FontGlyphReport {
    bool created_font{false};
    bool replaced{false};
    std::string font_name;
    std::size_t glyphs{0};            // lettres de la police après l'enregistrement
    std::size_t objects{0};           // objets de broderie de la lettre
    std::size_t dropped_overrides{0}; // objets dont les retouches de points n'ont pas été gardées
    Micrometers advance{};
};

// Ne modifie pas le projet. Refus (message clair) : caractère absent ou multiple, sélection sans
// point à coudre, fondu multicolore, fichier existant qui n'est pas une police de broderie.
[[nodiscard]] Result<FontGlyphReport> save_font_glyph(const document::Project& project,
                                                      const FontGlyphRequest& request);

struct FontInfo {
    std::string name;
    std::string author;
    std::string license;
    std::string description;
    std::string characters; // UTF-8, dans l'ordre des codes
    std::size_t glyphs{0};
    std::size_t kerning_pairs{0};
    Micrometers cap_height{};
    Micrometers min_cap_height{}; // 0 = non précisé
    Micrometers max_cap_height{};
};
[[nodiscard]] Result<FontInfo> embroidery_font_info(const std::filesystem::path& font);

// Dossier des polices de broderie de l'utilisateur : `OPENSTITCH_USER_FONTS_DIR`, sinon le dossier
// de données du système. Vide si aucun n'est connu. N'est pas créé ici.
[[nodiscard]] std::filesystem::path user_fonts_dir();

} // namespace openstitch::project_ops
