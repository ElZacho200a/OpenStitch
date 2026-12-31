// SPDX-License-Identifier: Apache-2.0
#include "openstitch/core/parse_number.hpp"

#ifdef __APPLE__
#include <cmath>
#include <cstdlib>
#include <string>
#include <system_error>
#include <xlocale.h>

namespace openstitch {

std::from_chars_result parse_double(const char* first, const char* last, double& value) {
    const auto digit = [last](const char* p) { return p != last && *p >= '0' && *p <= '9'; };
    const char* p = first;
    if (p != last && *p == '-') {
        ++p;
    }
    bool digits = false;
    bool nonzero = false;
    const auto mantissa = [&] {
        for (; digit(p); ++p) {
            digits = true;
            nonzero = nonzero || *p != '0';
        }
    };
    mantissa();
    if (p != last && *p == '.') {
        const char* dot = p;
        ++p;
        mantissa();
        if (!digits) {
            p = dot;
        }
    }
    if (!digits) {
        return {first, std::errc::invalid_argument};
    }
    if (p != last && (*p == 'e' || *p == 'E')) {
        const char* e = p + 1;
        if (e != last && (*e == '+' || *e == '-')) {
            ++e;
        }
        if (digit(e)) { // « 1e » sans chiffre : l'exposant n'est pas consommé
            for (p = e; digit(p); ++p) {
            }
        }
    }
    static const locale_t c_locale = newlocale(LC_ALL_MASK, "C", nullptr);
    const double parsed = strtod_l(std::string(first, p).c_str(), nullptr, c_locale);
    if (std::isinf(parsed) || (parsed == 0.0 && nonzero)) {
        return {p, std::errc::result_out_of_range};
    }
    value = parsed;
    return {p, std::errc{}};
}

} // namespace openstitch
#endif
