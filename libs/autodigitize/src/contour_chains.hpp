// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <vector>

#include "openstitch/autodigitize/contour_network.hpp"

namespace openstitch::autodigitize::detail {

struct ContourChain {
    std::vector<Vec2um> pts;
    std::vector<double> half_width_um; // demi-largeur locale, parallèle à `pts`
    std::vector<std::size_t> segs;     // segments enchaînés (indices dans la composante)
    bool closed{false};
};

// Enchaîne des segments en polylignes maximales : à un nœud de degré 2 on continue toujours ; à une
// jonction on apparie les branches les plus alignées (un X donne deux lignes traversantes).
[[nodiscard]] std::vector<ContourChain> assemble_chains(const ContourComponent& comp,
                                                        const std::vector<std::size_t>& segs);

} // namespace openstitch::autodigitize::detail
