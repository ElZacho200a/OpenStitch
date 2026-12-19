// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "openstitch/core/error.hpp"
#include "openstitch/geometry/path.hpp"

namespace openstitch::formats {

// Import de dessin vectoriel SVG comme objets vectoriels éditables --
// permet de sauter entièrement l'image/la segmentation/la vectorisation
// quand l'utilisateur possède déjà le tracé (Illustrator/Inkscape/export
// CAO), demande explicite utilisateur (2026-09-11 : "évite la
// segmentation"). Portée "basique mais solide" (analyse préalable,
// jamais l'ensemble de la spécification SVG) :
//
//   - Éléments de forme : <path> (grammaire de commandes complète : M/L/H/V/
//     C/S/Q/T/A/Z, absolu/relatif, répétition implicite), <rect>, <circle>,
//     <ellipse>, <line>, <polyline>, <polygon>.
//   - <use> (href interne vers un élément ou un <symbol>, x/y), <defs> non rendu, display:none
//     par attribut ou `style` (HP-FMT-014).
//   - <use> (href interne vers un élément ou un <symbol>, x/y), <defs> non rendu, display:none
//     par attribut ou `style` (HP-FMT-014).
//   - <g> et transformations composées (translate/scale/rotate/matrix/
//     skewX/skewY), imbrication quelconque.
//   - Courbes cubiques/quadratiques converties EXACTEMENT en tan_in/tan_out
//     (`geometry::PathNode` supporte déjà nativement ce modèle -- aucune
//     perte). Arcs elliptiques (A) et cercles/ellipses aplatis en arcs de
//     Bézier cubiques standards (approximation visuelle usuelle, jamais un
//     arc paramétrique natif -- `geometry::Path` n'en a pas).
//   - Trous : les sous-chemins d'un même élément sont reconstruits en
//     hiérarchie extérieur/trous via `geometry::clean_to_path_sets`
//     (réutilisé tel quel, jamais réimplémenté) -- couvre le cas courant
//     (un <path> avec plusieurs sous-tracés, orientations opposées),
//     PAS la détection de trou entre éléments <path> distincts qui se
//     chevauchent (hors de portée "basique").
//   - Unités/taille physique : dérivée directement des attributs `width`/
//     `height`/`viewBox` de la racine <svg> (mm/cm/in/pt/pc explicites, ou
//     96 px/pouce par défaut si sans unité -- valeur normative CSS/SVG,
//     jamais une supposition arbitraire). Contenu centré sur l'origine du
//     canevas (cohérent avec `Vec2um` : "origine au centre du canevas").
//
// Couleurs : `styles` donne le remplissage et le trait de chaque forme (dégradé = moyenne de ses
// arrêts), l'opacité cumulée, l'ordre du peintre et le groupe <g> englobant.
//
// Diagnostiqué EXPLICITEMENT (jamais ignoré en silence, contrairement au
// décodeur DXF) mais non rendu : <text>, filtres, `clip-path`,
// motifs (`pattern`), styles CSS externes/imbriqués au-delà
// de `fill`/`stroke` inline basique. Chaque diagnostic nomme l'élément et
// sa position dans le document.
// Apparence d'une forme importée (une par élément de `objects`, même indice). Résolue avec
// l'héritage SVG (<g>, <use>, attribut ou `style`) : remplissage et trait en aplat ; un dégradé
// donne la moyenne de ses arrêts (OpenStitch brode des aplats). Les opacités cumulées sont
// rendues telles quelles : c'est à l'appelant de décider qu'un voile ne devient pas un objet.
struct SvgShapeStyle {
    std::optional<std::array<std::uint8_t, 3>> fill;   // absent : `fill="none"` ou illisible
    std::optional<std::array<std::uint8_t, 3>> stroke; // absent : pas de trait
    Micrometers stroke_width{0}; // épaisseur du trait, transformations comprises
    double fill_opacity{1.0};    // opacity x fill-opacity cumulées
    double stroke_opacity{1.0};  // opacity x stroke-opacity cumulées
    std::size_t layer{0};        // rang de l'élément dans l'ordre du peintre (0 = fond)
    std::string group;           // id du <g> englobant le plus proche ("" sinon)
    std::string element_id;      // id de l'élément lui-même ("" sinon)
};

struct SvgImportResult {
    // Un groupe par élément de forme top-level rencontré (après aplatissement
    // des <g>) -- peut contenir plusieurs PathSet si l'élément se sépare en
    // morceaux disjoints une fois nettoyé (`clean_to_path_sets`).
    std::vector<geometry::PathSet> objects;
    // Apparence de chaque objet (même taille et même ordre que `objects`).
    std::vector<SvgShapeStyle> styles;
    // Taille physique de la vue du document (viewBox, ou boîte du contenu à défaut), centrée sur
    // l'origine comme les objets : ce qui en sort est hors du dessin visible.
    Micrometers view_width{0};
    Micrometers view_height{0};
    // Fonctionnalités rencontrées mais non prises en charge -- JAMAIS un
    // échec de l'import global (§ tolérance, même principe que le décodeur
    // DXF), mais toujours signalé explicitement à l'appelant.
    std::vector<std::string> warnings;
};

[[nodiscard]] Result<SvgImportResult> decode_svg(std::span<const std::uint8_t> bytes);
[[nodiscard]] Result<SvgImportResult> read_svg_file(const std::filesystem::path& path);

} // namespace openstitch::formats
