// SPDX-License-Identifier: Apache-2.0
// Import des polices de broderie Ink/Stitch (HP-TXT-015) vers le format `.osfont`.
#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

#include "openstitch/core/error.hpp"
#include "openstitch/core/units.hpp"

namespace openstitch::project_ops {

struct FontImportRequest {
    // Dossier de la police, son `font.json`, ou l'un de ses SVG.
    std::filesystem::path source;
    // Fichier `.osfont` écrit ; vide = `user_fonts_dir()`, sous le nom de la police.
    std::filesystem::path output;
    bool replace{false}; // faux : un fichier déjà présent est gardé tel quel
};

struct FontImportReport {
    std::filesystem::path font;
    std::string name;
    std::string license;
    bool already_present{false}; // rien n'a été écrit : la police était déjà là
    std::size_t glyphs{0};       // lettres converties
    std::size_t skipped{0};      // lettres de la source laissées de côté
    std::string skipped_characters;
    std::size_t objects{0};      // objets de broderie écrits
    std::size_t approximated{0}; // objets convertis avec un point voisin de l'original
    Micrometers cap_height{};
    Micrometers min_cap_height{};
    Micrometers max_cap_height{};
    std::vector<std::string> notes; // ce que l'utilisateur doit savoir, phrases complètes
};

// Vrai si le chemin désigne une police Ink/Stitch (un `font.json` est trouvé à côté).
[[nodiscard]] bool is_inkstitch_font(const std::filesystem::path& source);

// Toutes les polices Ink/Stitch d'un dossier, ou la police elle-même ; ordre alphabétique.
[[nodiscard]] std::vector<std::filesystem::path>
find_inkstitch_fonts(const std::filesystem::path& folder);

// Une lettre dont un seul tracé n'a pas d'équivalent (point de croix, tartan, ondulation...) est
// laissée de côté en entier et nommée dans le rapport : jamais une lettre à moitié cousue.
// Refus si aucune lettre n'est convertible.
[[nodiscard]] Result<FontImportReport> import_inkstitch_font(const FontImportRequest& request);

} // namespace openstitch::project_ops
