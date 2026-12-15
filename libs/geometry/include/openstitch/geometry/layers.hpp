// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <vector>

#include "openstitch/core/error.hpp"
#include "openstitch/core/units.hpp"
#include "openstitch/geometry/path.hpp"

namespace openstitch::geometry {

struct LayerFlattenOptions {
    // Recouvrement conservé sous les calques supérieurs : la forme du dessus n'est retirée de
    // celle du dessous qu'après un retrait de `overlap` (0 = découpe bord à bord). Les brodeurs
    // gardent 0,2-0,4 mm pour qu'aucun jour n'apparaisse entre deux couleurs sur le tissu.
    Micrometers overlap{0};
    // Morceaux visibles plus petits que cette aire (µm²) écartés : miettes de découpe.
    double min_area_um2{0.0};
};

// Aplatissement par ordre du peintre : `layers[0]` est le fond, le dernier est dessus. Rend, pour
// chaque calque, ses parties VISIBLES (moins l'union des calques supérieurs), dans le même ordre.
// Un calque que rien ne recouvre est rendu tel quel, courbes comprises ; un calque recouvert
// passe par Clipper2 (polygones). Un calque entièrement caché rend une liste vide. Déterministe.
[[nodiscard]] Result<std::vector<std::vector<PathSet>>>
flatten_layers(const std::vector<PathSet>& layers, const LayerFlattenOptions& options = {});

} // namespace openstitch::geometry
