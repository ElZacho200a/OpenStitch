// SPDX-License-Identifier: Apache-2.0
// En-tête interne à libs/auto_satin : fermeture des bouts de colonne, commune aux méthodes.
#pragma once

#include "openstitch/auto_satin/skeleton_satin.hpp"
#include "openstitch/geometry/path.hpp"

namespace openstitch::auto_satin::detail {

// Prolonge chaque colonne jusqu'au bout de la forme, par des fils parallèles à son dernier fil :
// selon la méthode, le bout restait nu sur un espacement ou plus. N'ajoute rien sur ce qui est
// déjà cousu (jonction, colonne voisine) ni à un anneau fermé ; au-delà d'un barreau terminal, seul
// un liseré de moins de 1 mm est cousu.
// `region` est un polygone (courbes déjà aplaties).
void close_column_ends(const geometry::PathSet& region, const SkeletonSatinParameters& params,
                       SkeletonSatinResult& result);

} // namespace openstitch::auto_satin::detail