// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

#include "openstitch/core/parse_number.hpp"

namespace openstitch::desktop_v2 {

inline std::optional<double> parseMachineNumber(std::string_view text) {
    const auto start = text.find_first_not_of(" \t\n\r\f\v");
    if (start == std::string_view::npos) {
        return std::nullopt;
    }
    text.remove_prefix(start);
    if (text.front() == '+') {
        text.remove_prefix(1);
        if (text.empty() || text.front() == '-') {
            return std::nullopt;
        }
    }
    double value;
    const auto end = text.data() + text.size();
    const auto result = openstitch::parse_double(text.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end || !std::isfinite(value)) {
        return std::nullopt;
    }
    return value;
}

inline std::optional<double> parseStoredNumber(std::string_view text) {
    const auto comma = text.find(',');
    if (comma == std::string_view::npos) {
        return parseMachineNumber(text);
    }
    // Previous versions could save settings with a locale-dependent decimal separator.
    std::string normalized(text);
    normalized[comma] = '.';
    return parseMachineNumber(normalized);
}

} // namespace openstitch::desktop_v2
