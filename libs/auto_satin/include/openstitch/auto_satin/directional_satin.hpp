// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "openstitch/auto_satin/skeleton_satin.hpp"

namespace openstitch::auto_satin {

// Satin directionnel à barreaux manuels (SATIN-DIR-01, lot L2). Les barreaux
// (`SkeletonSatinParameters::bars`) sont des traversées IMPOSÉES, reproduites exactement :
//
// 1. Topologie admissible : une seule pièce sans trou ; chaque extrémité de barreau sur le
//    contour (à 0,5 mm près). Autour du contour, les extrémités doivent se lire a1…an bn…b1
//    (barreaux en échelle, sans croisement) : ce motif fixe l'ordre des barreaux et les deux
//    bords (rails). Le bord A est celui qui porte le plus d'extrémités `a` données.
// 2. Embouts : au-delà d'un barreau d'extrémité non terminal, les deux rails se rejoignent au
//    milieu de l'arc d'embout (les fils rétrécissent jusqu'à la pointe). Un barreau terminal
//    borne la colonne ; la zone au-delà n'est pas cousue et c'est dit.
// 3. Entre deux contraintes consécutives, les abscisses curvilignes progressent linéairement sur
//    les DEUX rails (correspondance monotone par construction) ; le pas suit `spacing` sur le
//    bord le plus long de l'intervalle. Aucune interpolation d'angle indépendante de la
//    géométrie, aucun lissage propre : la régularisation commune relève de SATIN-ORIENT-01.
// 4. Creux du contour : un fil interpolé qui le survole est arrêté à son bord ; un
//    fil qui en croise un autre en se confondant avec lui est écarté. Les deux sont dits. Un
//    barreau n'est jamais raccourci ni écarté.
// 5. Contrôle : traversées consécutives qui se croisent ou milieu hors de la forme sont comptés
//    et nommés dans `diagnostics.messages`, jamais corrigés en silence.
//
// Refus (aucune colonne, message nommé) : aucun barreau, trou ou plusieurs pièces, extrémité
// loin du contour, barreaux croisés ou désordonnés. Déterministe.
[[nodiscard]] Result<SkeletonSatinResult>
generate_directional_satin(const geometry::PathSet& region, const SkeletonSatinParameters& params);

} // namespace openstitch::auto_satin
