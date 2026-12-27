// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <vector>

#include "openstitch/auto_satin/skeleton_satin.hpp"

namespace openstitch::auto_satin {

// Barreaux perpendiculaires à l'axe principal de la forme, lissé et prolongé jusqu'aux bords : les
// fils tournent avec la forme sans s'arrêter aux dents ni aux branches latérales. À donner à
// `generate_directional_satin`, comme ceux de `pair_edges`, pour les formes que l'appariement ne
// sait pas lire. `smoothing` : portée du lissage, en largeurs locales. Vide si la forme n'a pas
// d'axe (disque). Déterministe.
[[nodiscard]] std::vector<DirectionalBar> axis_bars(const geometry::PathSet& region,
                                                    double smoothing);

} // namespace openstitch::auto_satin
