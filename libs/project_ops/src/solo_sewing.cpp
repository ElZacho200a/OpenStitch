// SPDX-License-Identifier: Apache-2.0
#include "solo_sewing.hpp"

#include <utility>

#include "openstitch/stitch_generation/overrides.hpp"

namespace openstitch::project_ops::detail {

document::VectorObject with_contour(document::VectorObject shape,
                                    const std::optional<std::vector<geometry::PathSet>>& contour) {
    if (contour) {
        shape.paths = *contour;
    }
    return shape;
}

document::Project solo_project(const document::Project& project, document::VectorObject shape) {
    document::Project solo;
    solo.finishing = project.finishing;
    solo.fabric = project.fabric;
    solo.vector_objects.push_back(std::move(shape));
    return solo;
}

std::vector<stitch::StitchCommand> sew_solo(const document::Project& project,
                                            const document::VectorObject& shape,
                                            const document::StitchParams& params) {
    document::Project solo = solo_project(project, shape);
    document::EmbroideryObject object;
    object.id = shape.id;
    object.source_vector = shape.id;
    object.params = params;
    solo.embroidery_objects.push_back(std::move(object));
    const auto sequence = stitch_generation::effective_sequence(solo);
    if (!sequence) {
        return {};
    }
    auto commands = stitch::commands_by_object(*sequence);
    const auto it = commands.find(shape.id.value);
    return it == commands.end() ? std::vector<stitch::StitchCommand>{} : std::move(it->second);
}

} // namespace openstitch::project_ops::detail
