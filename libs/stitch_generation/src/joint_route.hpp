// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "openstitch/stitch_generation/finish.hpp"

namespace openstitch::stitch_generation {

struct JointPlan {
    std::vector<stitch::StitchCommand> commands;
    std::size_t changed{};
    std::size_t regenerated{};
};

// A trial only. Its coverage and cut count must be recomputed after assembly.
JointPlan plan_joint_routes(const std::vector<stitch::StitchCommand>& commands,
                            const document::Project& project, const document::SequenceFinishing& f);

stitch::StitchSequence tatami_trial(const document::VectorObject& source,
                                    const document::EmbroideryObject& object,
                                    const document::TatamiParams& params);

} // namespace openstitch::stitch_generation
