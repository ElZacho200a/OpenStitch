// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <optional>
#include <vector>

#include "openstitch/document/project.hpp"
#include "openstitch/stitch/sequence.hpp"

namespace openstitch::project_ops::detail {

// La forme, avec cet autre contour s'il y en a un.
[[nodiscard]] document::VectorObject
with_contour(document::VectorObject shape,
             const std::optional<std::vector<geometry::PathSet>>& contour);

// Projet réduit à une forme, avec les finitions et le tissu du projet.
[[nodiscard]] document::Project solo_project(const document::Project& project,
                                             document::VectorObject shape);

// Points que donnerait la forme, cousue seule avec ces réglages. Vide si rien n'est cousu.
[[nodiscard]] std::vector<stitch::StitchCommand> sew_solo(const document::Project& project,
                                                          const document::VectorObject& shape,
                                                          const document::StitchParams& params);

} // namespace openstitch::project_ops::detail
