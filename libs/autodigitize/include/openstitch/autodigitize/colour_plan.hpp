// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "openstitch/autodigitize/autodigitize.hpp"

namespace openstitch::autodigitize {

// Plan de couleurs (UX-NOVICE-02) : numériser une image en décidant, couleur par couleur, si elle
// se remplit, se dessine au trait ou ne se brode pas. C'est le déroulé habituel des logiciels de
// broderie : réduire les couleurs, dire ce que chacune devient, puis créer.
enum class ColourRole : std::uint8_t {
    Fill,   // surfaces remplies, cousues sous les traits
    Detail, // les parties fines sont cousues par-dessus, en suivant leur ligne centrale ; les
            // parties larges de la même couleur (corps d'un chat noir) restent remplies
    Omit,   // pas brodée : le tissu reste visible
};

// Une couleur de fond compte double : ce qui touche le pourtour de l'image est le tissu, ce qui est
// enfermé dans le motif (le corps d'un canard blanc) est souvent une vraie zone.
enum class ColourScope : std::uint8_t { All, Outer, Inner };

struct ColourChoice {
    std::array<std::uint8_t, 3> rgb{}; // couleur de la segmentation
    ColourScope scope{ColourScope::All};
    ColourRole role{ColourRole::Fill};
    // Couleur cousue à la place ; égale à une autre couleur du plan : les deux sont réunies.
    std::optional<std::array<std::uint8_t, 3>> becomes;

    bool operator==(const ColourChoice&) const = default;
};

struct ColourPlanEntry {
    ColourChoice choice;      // rôle proposé
    double share{0.0};        // part de l'image (0..1)
    double stroke_share{0.0}; // part de cette couleur dessinée au trait (0..1)
};

// Largeurs mesurées sur des dessins au trait de 100 mm : contours de 0,4 à 3,5 mm.
inline constexpr double kStrokeMaxWidthMm = 4.0;
inline constexpr double kStrokeWideMm = 2.0;
inline constexpr double kStrokeMinLengthMm = 1.0;

// Réunit les teintes qu'un même fil rendrait (deux bordeaux voisins sur un seul trait) : la plus
// étendue l'emporte. Le fond garde sa teinte. Retire aussi les liserés d'adoucissement et les
// couleurs trop rares pour un point. À appliquer avant de montrer le plan ;
// `auto_digitize_colour_plan` le fait aussi, sur la même segmentation brute. Déterministe.
void simplify_colours(segmentation::Segmentation& seg, Millimeters mm_per_px);

// Couleurs de la segmentation et rôle proposé pour chacune, les plus étendues d'abord (le fond en
// dernier). Déterministe.
[[nodiscard]] std::vector<ColourPlanEntry>
propose_colour_plan(const segmentation::Segmentation& seg, Millimeters mm_per_px);

struct ColourPlanMetrics {
    std::size_t stroke_objects{0};
    std::size_t satin_strokes{0};
    std::size_t running_strokes{0};
};

// Numérise selon le plan. Une couleur absente de `choices` prend le rôle proposé. Les remplissages
// passent sous les traits (jusqu'au milieu) et sous leurs voisins cousus après eux. Chaque trait
// est un satin de bordure à sa largeur mesurée, ou un point droit s'il est trop fin pour un satin.
[[nodiscard]] Result<AutoResult> auto_digitize_colour_plan(const segmentation::Segmentation& seg,
                                                           IdGenerator<ObjectId>& ids,
                                                           const AutoOptions& options,
                                                           const std::vector<ColourChoice>& choices,
                                                           ColourPlanMetrics* metrics = nullptr);

} // namespace openstitch::autodigitize
