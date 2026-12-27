// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <vector>

#include "openstitch/document/project.hpp"
#include "openstitch/stitch/sequence.hpp"
#include "openstitch/stitch_generation/finish.hpp"

namespace openstitch::stitch_generation {

// HP-SEQ-009 -- passes de vitesse (`SequenceFinishing::speed`), internes à `finish_sequence`.
// Pures et déterministes. Un point retouché à la main (`Manual`) ou un verrou (`Lock`) n'est
// jamais retiré ni déplacé.

// Avant la recherche des ponts : tracés cachés ou négligeables retirés, îlots réordonnés, points
// alignés réunis. Rend `cmds` tel quel si aucune de ces passes n'est demandée.
[[nodiscard]] std::vector<stitch::StitchCommand>
apply_speed_passes(std::vector<stitch::StitchCommand> cmds, const document::Project& project,
                   const document::SequenceFinishing& finishing, SpeedReport& report);

} // namespace openstitch::stitch_generation
