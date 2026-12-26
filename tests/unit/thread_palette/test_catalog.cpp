// SPDX-License-Identifier: Apache-2.0
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

#include "openstitch/thread_palette/catalog.hpp"

using namespace openstitch::thread_palette;

TEST_CASE("all_charts returns at least one chart") {
    REQUIRE(!all_charts().empty());
}

TEST_CASE("all_charts order is stable across two calls") {
    const auto first = all_charts();
    const auto second = all_charts();
    REQUIRE(first.size() == second.size());
    for (std::size_t i = 0; i < first.size(); ++i) {
        CHECK(first[i].chart_id == second[i].chart_id);
    }
}

TEST_CASE("every ThreadChart has a non-empty source_note") {
    for (const ThreadChart& chart : all_charts()) {
        CHECK(!chart.source_note.empty());
    }
}

// Aucune donnée de fabricant inventée ne doit être livrée : une couleur ou une référence fausse
// ferait acheter la mauvaise bobine. Les cartes de marques s'importent (CSV/JSON).
TEST_CASE("no manufacturer chart is shipped, only the generic one") {
    const auto charts = all_charts();
    REQUIRE(charts.size() == 1);
    CHECK(charts[0].chart_id == "generic");
    CHECK(find_chart("madeira_polyneon") == nullptr);
    CHECK(find_chart("isacord_40") == nullptr);
    CHECK_FALSE(find_by_code("madeira_polyneon", "1919").has_value());
}

TEST_CASE("find_chart resolves a known chart_id") {
    const ThreadChart* chart = find_chart("generic");
    REQUIRE(chart != nullptr);
    CHECK(chart->chart_id == "generic");
    CHECK(!chart->threads.empty());
}

TEST_CASE("find_chart returns nullptr for an unknown chart_id") {
    CHECK(find_chart("does_not_exist") == nullptr);
}

TEST_CASE("find_by_code resolves a known generic thread") {
    const auto thread = find_by_code("generic", "G06");
    REQUIRE(thread.has_value());
    CHECK(thread->key.chart_id == "generic");
    CHECK(thread->key.code == "G06");
    CHECK(!thread->name.empty());
}

TEST_CASE("find_by_code returns empty optional for an unknown code") {
    CHECK_FALSE(find_by_code("generic", "9999999").has_value());
    CHECK_FALSE(find_by_code("does_not_exist", "G06").has_value());
}

TEST_CASE("search_by_name is case insensitive and matches substrings") {
    const auto lower = search_by_name("rouge");
    const auto upper = search_by_name("ROUGE");
    const auto mixed = search_by_name("RoUgE");
    REQUIRE(!lower.empty());
    CHECK(lower.size() == upper.size());
    CHECK(lower.size() == mixed.size());
    for (const Thread& t : lower) {
        std::string lowered_name = t.name;
        std::transform(lowered_name.begin(), lowered_name.end(), lowered_name.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        CHECK(lowered_name.find("rouge") != std::string::npos);
    }
}

TEST_CASE("search_by_name returns results in registry order") {
    const auto results = search_by_name("e"); // large substring, matches many entries
    REQUIRE(results.size() > 1);

    // Reconstruit l'ordre attendu en balayant le registre dans l'ordre et
    // compare : search_by_name ne doit pas re-trier.
    std::vector<ThreadKey> expected_order;
    for (const ThreadChart& chart : all_charts()) {
        for (const Thread& thread : chart.threads) {
            std::string lowered_name = thread.name;
            std::transform(lowered_name.begin(), lowered_name.end(), lowered_name.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (lowered_name.find('e') != std::string::npos) {
                expected_order.push_back(thread.key);
            }
        }
    }

    REQUIRE(results.size() == expected_order.size());
    for (std::size_t i = 0; i < results.size(); ++i) {
        CHECK(results[i].key == expected_order[i]);
    }
}
