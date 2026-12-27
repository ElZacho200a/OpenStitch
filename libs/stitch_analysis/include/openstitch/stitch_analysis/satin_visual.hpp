// SPDX-License-Identifier: Apache-2.0
#pragma once

// Mesures visuelles d'un satin (SATIN-RECETTE-01) : ce que l'œil voit et que la couverture cache.
//
// La couverture est une moyenne de surface : un trou de 0,5 mm au bout d'une colonne n'y pèse
// presque rien. Ces mesures cherchent le pire endroit, sur les points réellement émis. Elles
// servent à comparer deux méthodes et à repérer un satin à reprendre ; ce n'est pas une recette
// textile (fil = trait de 0,4 mm, sans tirage ni gonflement).

#include <array>
#include <optional>
#include <string_view>
#include <vector>

#include "openstitch/geometry/path.hpp"
#include "openstitch/stitch/sequence.hpp"

namespace openstitch::stitch_analysis {

struct SatinVisual {
    double gap_mm{0.0};        // profondeur du plus grand trou, là où un fil tient
    double spill_mm{0.0};      // plus grande sortie de l'axe du fil hors du contour
    double break_ratio{0.0};   // part de surface où la direction du fil casse (reflet)
    double density_peak{0.0};  // 95e centile / médiane de l'épaisseur de fil sur 1 mm
    double oblique_ratio{0.0}; // part des extrémités couchées sur le bord (< 30°)

    bool operator==(const SatinVisual&) const = default;
};

// Une mesure, son nom public et son seuil de défaut, par ordre d'importance visuelle.
struct SatinVisualLimit {
    std::string_view name;
    double SatinVisual::*value;
    double limit;
};
// Seuils provisoires, à caler sur un essai brodé. Débord : une compensation de tirage courante en
// demande déjà 0,25 mm. Densité : un satin radial parfait donne déjà 1,4 dans un virage serré.
// Fils couchés : un disque cousu droit, satin parfait, en a 13 % (arc à moins de 30° des fils).
inline constexpr std::array<SatinVisualLimit, 5> kSatinVisualLimits{{
    {"gap_mm", &SatinVisual::gap_mm, 0.2},
    {"spill_mm", &SatinVisual::spill_mm, 0.3},
    {"break_ratio", &SatinVisual::break_ratio, 0.01},
    {"density_peak", &SatinVisual::density_peak, 1.5},
    {"oblique_ratio", &SatinVisual::oblique_ratio, 0.15},
}};

// Mesure UN objet (commandes dans l'ordre de couture). Absent sans traversée ou sans surface.
[[nodiscard]] std::optional<SatinVisual>
satin_visual(const std::vector<stitch::StitchCommand>& commands,
             const std::vector<geometry::PathSet>& shape);

// Profondeur du plus grand trou (comme `gap_mm`) sous TOUS les fils de la couche supérieure, pour
// un point quelconque : les rangées d'un tatami ne sont pas des traversées de zigzag.
[[nodiscard]] std::optional<double> bare_gap_mm(const std::vector<stitch::StitchCommand>& commands,
                                                const std::vector<geometry::PathSet>& shape);

[[nodiscard]] std::vector<std::string_view> satin_defects(const SatinVisual& visual);

// Gravité pour comparer deux satins de la même forme : 0 sans défaut, sinon un point par défaut
// plus son dépassement relatif du seuil.
[[nodiscard]] double satin_severity(const SatinVisual& visual);

} // namespace openstitch::stitch_analysis