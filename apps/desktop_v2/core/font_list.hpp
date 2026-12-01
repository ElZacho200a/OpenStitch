// SPDX-License-Identifier: Apache-2.0
#pragma once

// Desktop V2 -- polices proposées par le dialogue de texte du Studio. Le moteur de lettrage reçoit
// un FICHIER (TTF / OTF / TTC) et un index de visage ; l'utilisateur, lui, choisit un nom
// (« Arial Bold »). Ce service énumère les dossiers de polices sans Qt et sans charger les
// fichiers en entier (lettering::inspect_font_file).

#include <filesystem>
#include <string>
#include <vector>

namespace openstitch::desktop_v2 {

struct FontChoice {
    std::string label; // « Arial Bold » (famille, puis style s'il n'est pas « Regular »)
    std::string file;  // chemin UTF-8 du fichier
    int face{0};       // visage d'une collection .ttc
};

// Dossiers de polices du système et de l'utilisateur, puis le dossier `resources/fonts` livré.
[[nodiscard]] std::vector<std::filesystem::path> defaultFontDirs();

// Polices lisibles de `dirs` (non récursif), triées par libellé puis fichier (déterministe) ; un
// même libellé n'apparaît qu'une fois. Les fichiers illisibles sont ignorés, jamais d'exception.
[[nodiscard]] std::vector<FontChoice> listFonts(const std::vector<std::filesystem::path>& dirs);

// Rang de (file, face) dans `fonts` (chemins comparés sans tenir compte de la casse) ; -1 sinon.
[[nodiscard]] int indexOfFont(const std::vector<FontChoice>& fonts, const std::string& file,
                              int face);

} // namespace openstitch::desktop_v2
