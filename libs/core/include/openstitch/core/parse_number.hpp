// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <charconv>

namespace openstitch {

// std::from_chars pour un double (notation décimale, point quel que soit le réglage régional).
// La bibliothèque standard d'Apple ne propose que les entiers : repli sur strtod_l en locale « C »,
// avec la même grammaire (ni espace, ni « + » initial, ni hexadécimal). Seule différence : « inf »
// et « nan » y sont refusés.
#ifdef __APPLE__
std::from_chars_result parse_double(const char* first, const char* last, double& value);
#else
inline std::from_chars_result parse_double(const char* first, const char* last, double& value) {
    return std::from_chars(first, last, value);
}
#endif

} // namespace openstitch
