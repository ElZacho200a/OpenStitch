// SPDX-License-Identifier: Apache-2.0
// En-tête interne à libs/auto_satin : méthode squelette seule, sans mémoire ni traitement commun.
#pragma once

#include "openstitch/auto_satin/skeleton_satin.hpp"

namespace openstitch::auto_satin {

[[nodiscard]] Result<SkeletonSatinResult>
generate_skeleton_columns(const geometry::PathSet& region, const SkeletonSatinParameters& params);

} // namespace openstitch::auto_satin
