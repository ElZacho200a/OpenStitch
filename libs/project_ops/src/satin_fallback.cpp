// SPDX-License-Identifier: Apache-2.0
// Formes auxquelles le satin ne convient pas : quel autre point proposer.
#include <algorithm>
#include <limits>
#include <numbers>
#include <optional>

#include "carry_settings.hpp"
#include "openstitch/project_ops/auto_satin_service.hpp"
#include "solo_sewing.hpp"

namespace openstitch::project_ops {

namespace {

constexpr double kGapLimit = stitch_analysis::kSatinVisualLimits.front().limit;

double bare_mm(const document::Project& project, const document::VectorObject& shape,
               const document::StitchParams& params) {
    return stitch_analysis::bare_gap_mm(detail::sew_solo(project, shape, params), shape.paths)
        .value_or(std::numeric_limits<double>::infinity());
}

// Tatami jusqu'au bord, dans l'angle qui laisse le moins de tissu nu. Absent s'il laisse un trou
// plus grand que celui du satin.
std::optional<document::StitchParams> covering_tatami(const document::Project& project,
                                                      const document::VectorObject& shape,
                                                      const document::AutoSatinParams& satin,
                                                      double satin_gap_mm) {
    document::StitchParams base = document::TatamiParams{};
    detail::apply_carried(detail::carried_settings(satin), base);
    auto tatami = std::get<document::TatamiParams>(base);
    tatami.inset = Micrometers{0}; // des branches de 1 mm disparaîtraient sous le retrait
    std::optional<document::StitchParams> best;
    double least = std::numeric_limits<double>::infinity();
    for (const double quarter : {0.0, 1.0, 2.0, 3.0}) {
        tatami.angle = Angle{quarter * std::numbers::pi / 4.0};
        if (const double bare = bare_mm(project, shape, tatami); bare < least) {
            least = bare;
            best = tatami;
        }
    }
    return least <= std::max(kGapLimit, satin_gap_mm) ? best : std::nullopt;
}

} // namespace

std::optional<SatinFallback> plan_satin_fallback(const document::Project& project,
                                                 const document::EmbroideryObject& object,
                                                 const AutoSatinPlan* better) {
    const auto* current = std::get_if<document::AutoSatinParams>(&object.params);
    const auto* shape = project.findObject(object.source_vector);
    if (current == nullptr || shape == nullptr) {
        return std::nullopt;
    }
    const auto& params = better != nullptr ? better->params : *current;
    const auto sewn =
        detail::with_contour(*shape, better != nullptr ? better->restored_contour : std::nullopt);
    const auto commands = detail::sew_solo(project, sewn, params);
    const bool empty = std::none_of(commands.begin(), commands.end(), [](const auto& c) {
        return c.type == stitch::CommandType::Stitch && c.pass == stitch::StitchPass::TopStitch;
    });
    if (empty) {
        // Un filet est couvert par son seul contour ; un disque, non.
        const document::StitchParams outline = document::RunningStitchParams{};
        const bool fillet = bare_mm(project, *shape, outline) <= kGapLimit;
        return SatinFallback{true, fillet ? std::optional(outline)
                                          : covering_tatami(project, *shape, params, kGapLimit)};
    }
    const auto look = satin_look(commands, sewn.paths, params);
    const auto& limits = stitch_analysis::kSatinVisualLimits;
    const bool poor = look && std::any_of(limits.begin(), limits.end(), [&](const auto& m) {
                          return (*look).*m.value > 2.0 * m.limit;
                      });
    if (!poor || is_hand_guided(params)) {
        return std::nullopt;
    }
    return SatinFallback{false, covering_tatami(project, *shape, params, look->gap_mm)};
}

} // namespace openstitch::project_ops
