// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <utility>
#include <vector>

#include "openstitch/autodigitize/autodigitize.hpp"
#include "openstitch/core/ids.hpp"
#include "openstitch/core/units.hpp"
#include "openstitch/document/project.hpp"
#include "openstitch/geometry/path.hpp"

namespace openstitch::autodigitize {

// Angle d'un tatami posé à la main, avec la même règle que l'auto-numérisation : axe principal de
// la forme (`isotropic_fill_angle` si elle est quasi ronde ou carrée), écarté d'au moins
// `min_neighbor_fill_angle_gap` des tatamis qui la touchent. Déterministe : aucun tirage.

// Orientation `natural` (radians) écartée au mieux des orientations `placed`, dans [0, pi).
[[nodiscard]] double separate_fill_angle(double natural, const std::vector<double>& placed,
                                         const AutoOptions& options);

// Deux formes se touchent : recouvrement, inclusion ou écart d'au plus ~0,5 mm.
[[nodiscard]] bool shapes_touch(const std::vector<geometry::PathSet>& a,
                                const std::vector<geometry::PathSet>& b);

// Angle d'une forme parmi les tatamis visibles du projet. `shape_id` : objet vectoriel de la forme,
// dont les propres broderies ne comptent pas comme voisines.
[[nodiscard]] Angle fill_angle_for(const document::Project& project,
                                   const std::vector<geometry::PathSet>& shape, ObjectId shape_id,
                                   const AutoOptions& options = {});

// Angles d'un lot d'objets de broderie, les plus grands d'abord (ce sont les petits qui cèdent).
// Les angles actuels du lot sont ignorés ; ceux des autres tatamis voisins sont respectés. Les
// objets inconnus ou sans contour sont omis.
[[nodiscard]] std::vector<std::pair<ObjectId, Angle>>
plan_fill_angles(const document::Project& project, const std::vector<ObjectId>& targets,
                 const AutoOptions& options = {});

} // namespace openstitch::autodigitize
