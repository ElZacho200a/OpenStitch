// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <vector>

#include "openstitch/geometry/path.hpp"

namespace openstitch::auto_satin {

// Découpe une forme ramifiée à ses jonctions : les deux branches les mieux alignées restent d'un
// seul tenant (le tronc), chaque autre branche devient un morceau qui vient buter contre lui.
// Coupes de 20 µm, invisibles une fois cousues. La forme inchangée, seule, si elle n'a pas de
// jonction exploitable. Déterministe.
[[nodiscard]] std::vector<geometry::PathSet> split_branches(const geometry::PathSet& region);

} // namespace openstitch::auto_satin