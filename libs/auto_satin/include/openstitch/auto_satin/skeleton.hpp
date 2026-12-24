// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "openstitch/auto_satin/raster.hpp"

namespace openstitch::auto_satin {

// Amincit le masque binaire jusqu'à une largeur d'un pixel (squelette), par
// l'algorithme de Zhang-Suen (méthode publiée classique, réimplémentée).
// Déterministe. Le résultat est un RasterMask (1 = pixel de squelette).
//
// `keep_diagonal_tips` : variante de Lü et Wang (3 voisins au moins pour effacer un pixel). La
// règle d'origine ronge par le bout les diagonales de deux pixels d'épaisseur : le squelette d'un
// bras large et court peut disparaître en entier (`deep_channel`). Faux : Zhang-Suen strict.
[[nodiscard]] RasterMask thin_zhang_suen(const RasterMask& mask, bool keep_diagonal_tips = false);

} // namespace openstitch::auto_satin
