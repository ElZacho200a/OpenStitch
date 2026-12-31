// SPDX-License-Identifier: Apache-2.0
#include <catch2/catch_test_macros.hpp>

#include <string_view>
#include <system_error>

#include "openstitch/core/parse_number.hpp"

namespace {

struct Parsed {
    double value;
    std::size_t consumed;
    std::errc ec;
};

Parsed parse(std::string_view text) {
    double value = -7.0; // témoin : inchangé en cas d'erreur
    const auto r = openstitch::parse_double(text.data(), text.data() + text.size(), value);
    return {value, static_cast<std::size_t>(r.ptr - text.data()), r.ec};
}

} // namespace

TEST_CASE("parse_double accepts the same decimals on every platform", "[core][number]") {
    CHECK(parse("0.4").value == 0.4);
    CHECK(parse("-12.5").value == -12.5);
    CHECK(parse(".5").value == 0.5);
    CHECK(parse("5.").consumed == 2);
    CHECK(parse("1.25e-3").value == 1.25e-3);
    CHECK(parse("0").ec == std::errc{});
    CHECK(parse("0.1").value == 0.1);
}

TEST_CASE("parse_double stops at the first foreign character", "[core][number]") {
    CHECK(parse("1,5").consumed == 1);
    CHECK(parse("3mm").consumed == 1);
    CHECK(parse("2e").consumed == 1);
    CHECK(parse("0x10").consumed == 1);
}

TEST_CASE("parse_double refuses what from_chars refuses", "[core][number]") {
    for (const std::string_view text : {"", " 1", "+1", "-", ".", "e5", "abc"}) {
        const auto r = parse(text);
        CHECK(r.ec == std::errc::invalid_argument);
        CHECK(r.value == -7.0);
    }
    CHECK(parse("1e999").ec == std::errc::result_out_of_range);
}
