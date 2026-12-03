// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <optional>
#include <string_view>

#include "openstitch/lettering/lettering.hpp"

namespace openstitch::project_ops {

struct TextPreview {
    Vec2um origin;
    std::string font_family;
    lettering::TextLayout layout;
};

// Same partial updates as add_text / set_text. Only computes outlines, without
// touching the project, allocating document IDs or generating embroidery.
[[nodiscard]] Result<TextPreview> preview_text(const document::Project& project,
                                               std::optional<ObjectId> id,
                                               std::string_view updates);

} // namespace openstitch::project_ops
