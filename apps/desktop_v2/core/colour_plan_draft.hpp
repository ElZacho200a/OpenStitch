// SPDX-License-Identifier: Apache-2.0
#pragma once

// Desktop V2 -- plan de couleurs AVANT création (UX-NOVICE-02) : l'image réduite à quelques
// couleurs, et ce que chacune deviendra (remplie, dessinée au trait, non brodée). Ne touche jamais
// le document. Sans Qt.

#include <cstdint>
#include <optional>
#include <vector>

#include "openstitch/autodigitize/colour_plan.hpp"
#include "openstitch/core/error.hpp"
#include "openstitch/core/task_control.hpp"
#include "openstitch/core/units.hpp"
#include "openstitch/image/image.hpp"
#include "openstitch/segmentation/segmentation.hpp"

namespace openstitch::desktop_v2 {

struct ColourPlanDraft {
    segmentation::Segmentation segmentation; // teintes voisines déjà réunies
    std::vector<autodigitize::ColourPlanEntry> entries;
    // Réglages à redonner tels quels à la numérisation pour retrouver ces couleurs.
    segmentation::SegmentationOptions options;
};

// Vise `options.max_colors` couleurs BRODÉES : le papier et les teintes jumelles n'en prennent pas
// une place, sinon une fleur crème disparaît au profit de deux nuances du fond.
[[nodiscard]] Result<ColourPlanDraft>
draftColourPlan(const image::Image& image, Millimeters mm_per_px,
                const segmentation::SegmentationOptions& options, const TaskContext& task);

struct MotifBox {
    int x{0}, y{0}, w{0}, h{0};
    bool operator==(const MotifBox&) const = default;
};

// Rectangle de ce qui sera brodé, avec un peu d'air ; nullopt si l'image n'a pas de marges qui
// vaillent un recadrage (moins de 15 % de surface perdue) ou si rien n'est brodé.
[[nodiscard]] std::optional<MotifBox> motifWithoutMargins(const ColourPlanDraft& draft);

// Aperçu RGBA du plan : couleurs cousues, transparent là où le tissu reste nu. `highlight` : rang
// d'une entrée à montrer seule, les autres estompées (-1 : aucune).
[[nodiscard]] std::vector<std::uint8_t>
renderColourPlan(const segmentation::Segmentation& seg,
                 const std::vector<autodigitize::ColourChoice>& choices, int highlight = -1);

} // namespace openstitch::desktop_v2
