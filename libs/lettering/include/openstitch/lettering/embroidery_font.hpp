// SPDX-License-Identifier: Apache-2.0
// Police de BRODERIE (HP-TXT-002) : chaque lettre est une petite numérisation (colonnes satin,
// remplissages, points droits, dans leur ordre de couture), et non un simple contour à numériser.
// Format ouvert `.osfont` (JSON). Voir docs/source/lettering.md.
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "openstitch/core/error.hpp"
#include "openstitch/core/units.hpp"
#include "openstitch/document/object_fragment.hpp"

namespace openstitch::lettering {

// Lettre numérisée, en µm à la hauteur de conception de la police. Origine = début de la chasse
// sur la ligne de base, Y vers le haut. `objects.embroideries` est dans l'ordre de couture.
struct EmbroideryGlyph {
    Micrometers advance{};
    document::ObjectFragment objects;
};

struct EmbroideryFont {
    std::string name;
    std::string author;
    std::string license;
    std::string description;
    Micrometers cap_height{10'000}; // hauteur de capitale à laquelle les lettres sont numérisées
    // Tailles conseillées par l'auteur (0 = non précisé). Hors plage : avertissement, pas un refus.
    Micrometers min_cap_height{0};
    Micrometers max_cap_height{0};
    Micrometers space_advance{0}; // chasse de l'espace (0 = 35 % de la hauteur de capitale)
    std::map<std::pair<char32_t, char32_t>, Micrometers> kerning;
    std::map<char32_t, EmbroideryGlyph> glyphs;

    // Caractère réellement utilisé pour `code_point` : lui-même, sinon l'autre casse (beaucoup de
    // polices de broderie n'ont que des capitales) ; 0 s'il n'y a rien.
    [[nodiscard]] char32_t resolve(char32_t code_point) const;
    [[nodiscard]] const EmbroideryGlyph* find(char32_t code_point) const;
    [[nodiscard]] Micrometers space() const;
};

inline constexpr const char* kEmbroideryFontExtension = ".osfont";

// Vrai si le contenu est du JSON (une police TrueType/OpenType ne commence jamais par « { »).
[[nodiscard]] bool looks_like_embroidery_font(std::string_view bytes);

// Ne lève jamais d'exception ; un fichier abîmé donne une erreur qui nomme la lettre en cause.
[[nodiscard]] Result<EmbroideryFont> parse_embroidery_font(std::string_view json);
// Déterministe : même police, même texte.
[[nodiscard]] std::string embroidery_font_to_json(const EmbroideryFont& font);

// Lecture avec cache (chemin, date, taille) : l'aperçu d'un texte relit la police à chaque frappe.
[[nodiscard]] Result<std::shared_ptr<const EmbroideryFont>>
load_embroidery_font(const std::filesystem::path& path);
// Fiche seule (nom, licence, tailles), sans les lettres ni le crénage : le menu des polices en lit
// des dizaines, dont certaines pèsent plusieurs mégaoctets.
[[nodiscard]] Result<EmbroideryFont> read_embroidery_font_header(const std::filesystem::path& path);
// Écriture atomique (fichier temporaire puis renommage).
[[nodiscard]] Result<void> save_embroidery_font(const std::filesystem::path& path,
                                                const EmbroideryFont& font);

} // namespace openstitch::lettering
