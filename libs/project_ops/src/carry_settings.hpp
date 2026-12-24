// SPDX-License-Identifier: Apache-2.0
// Réglages qui suivent un objet quand son type de points change : l'écart entre fils et la
// compensation du tirage. Sans cela, convertir un tatami réglé à 0,25 mm en satin revenait en
// silence à 0,40 mm sans compensation, et le tissu réapparaissait entre les fils.
#pragma once

#include <optional>
#include <type_traits>
#include <variant>

#include "openstitch/core/units.hpp"
#include "openstitch/document/embroidery_object.hpp"

namespace openstitch::project_ops::detail {

struct CarriedSettings {
    std::optional<Micrometers> spacing;
    std::optional<document::PullMode> pull_mode;
    std::optional<Micrometers> pull_compensation;
};

// Écart « densité » d'un type de points, ou `nullptr` s'il n'en a pas d'équivalent. Le croisé en
// est exclu : son écart est celui d'UNE couche volontairement aérée (1,5 mm).
template <class P> auto density_spacing(P& params) -> decltype(&params.pull_compensation) {
    using T = std::remove_const_t<P>;
    if constexpr (std::is_same_v<T, document::CrosshatchFillParams>) {
        return nullptr;
    } else if constexpr (std::is_same_v<T, document::AutoSatinParams>) {
        return &params.spacing;
    } else if constexpr (std::is_same_v<T, document::SatinParams>) {
        return &params.density;
    } else if constexpr (requires { params.row_spacing; }) {
        return &params.row_spacing;
    } else {
        return nullptr;
    }
}

// Seuls les réglages DIFFÉRENTS du défaut de leur type sont repris : un réglage jamais touché
// laisse le nouveau type à ses propres défauts.
inline CarriedSettings carried_settings(const document::StitchParams& from) {
    return std::visit(
        [](const auto& p) {
            CarriedSettings out;
            using P = std::remove_cvref_t<decltype(p)>;
            if constexpr (requires {
                              p.pull_mode;
                              p.pull_compensation;
                          }) {
                const P defaults{};
                const auto* spacing = density_spacing(p);
                if (spacing != nullptr && *spacing != *density_spacing(defaults)) {
                    out.spacing = *spacing;
                }
                if (p.pull_mode != defaults.pull_mode) {
                    out.pull_mode = p.pull_mode;
                }
                if (p.pull_compensation != defaults.pull_compensation) {
                    out.pull_compensation = p.pull_compensation;
                }
            }
            return out;
        },
        from);
}

inline void apply_carried(const CarriedSettings& carried, document::StitchParams& to) {
    std::visit(
        [&](auto& p) {
            if constexpr (requires {
                              p.pull_mode;
                              p.pull_compensation;
                          }) {
                if (auto* spacing = density_spacing(p); spacing != nullptr && carried.spacing) {
                    *spacing = *carried.spacing;
                }
                p.pull_mode = carried.pull_mode.value_or(p.pull_mode);
                p.pull_compensation = carried.pull_compensation.value_or(p.pull_compensation);
            }
        },
        to);
}

} // namespace openstitch::project_ops::detail