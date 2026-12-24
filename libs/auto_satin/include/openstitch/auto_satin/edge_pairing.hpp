// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <vector>

#include "openstitch/auto_satin/skeleton_satin.hpp"

namespace openstitch::auto_satin {

// Barreaux automatiques par APPARIEMENT DES BORDS : la forme est lue comme UNE colonne dont les
// deux côtés du contour sont mis en correspondance, sans ligne centrale. Une bande crénelée, que
// le squelette découpe à chaque dent, reste ainsi un seul satin.
//
// 1. Deux bouts sont cherchés sur le contour : ceux pour lesquels les traversées entre les deux
//    côtés sont les plus courtes sans sortir de la forme.
// 2. Les deux côtés sont appariés dans l'ordre (programmation dynamique, correspondance
//    monotone) ; une traversée qui sort de la forme coûte cher.
// 3. Quelques traversées appariées deviennent des barreaux ; d'autres sont ajoutées là où le
//    satin directionnel obtenu sort de la forme ou se croise.
//
// Rend les barreaux à donner à `generate_directional_satin` (au plus `kMaxPairedBars`), ou rien :
// forme trouée, trop petite, ou qui ne se lit pas comme une seule colonne. Déterministe.
inline constexpr std::size_t kMaxPairedBars = 64;

[[nodiscard]] std::vector<DirectionalBar> pair_edges(const geometry::PathSet& region,
                                                     const SkeletonSatinParameters& params);

} // namespace openstitch::auto_satin
