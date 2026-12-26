// SPDX-License-Identifier: Apache-2.0
// HP-SEQ-009 -- parcours et regroupement de couleurs sous contraintes de superposition.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <numeric>
#include <random>
#include <vector>

#include "openstitch/optimization/path_plan.hpp"

using namespace openstitch;
using namespace openstitch::optimization;

namespace {

Vec2um pt(std::int32_t x, std::int32_t y) {
    return Vec2um{Micrometers{x}, Micrometers{y}};
}

bool respects(const std::vector<std::size_t>& order,
              const std::vector<std::vector<std::size_t>>& preds) {
    std::vector<std::size_t> pos(order.size());
    for (std::size_t k = 0; k < order.size(); ++k) {
        pos[order[k]] = k;
    }
    for (std::size_t i = 0; i < preds.size(); ++i) {
        for (const std::size_t a : preds[i]) {
            if (pos[a] > pos[i]) {
                return false;
            }
        }
    }
    return true;
}

std::vector<std::size_t> nodes_of(const std::vector<PathStep>& steps) {
    std::vector<std::size_t> out;
    for (const auto& s : steps) {
        out.push_back(s.node);
    }
    return out;
}

bool is_permutation(std::vector<std::size_t> order, std::size_t n) {
    std::vector<std::size_t> all(n);
    std::iota(all.begin(), all.end(), std::size_t{0});
    std::sort(order.begin(), order.end());
    return order == all;
}

// Tirage portable (les distributions de <random> varient selon la bibliothèque).
std::int32_t draw(std::mt19937& rng, std::int32_t max) {
    return static_cast<std::int32_t>(rng() % static_cast<std::uint32_t>(max));
}

} // namespace

TEST_CASE("path plan : contraintes, jamais plus cher, deterministe, proche de l'optimum",
          "[path_plan]") {
    std::mt19937 rng(7);
    double planned = 0.0;
    double optimal = 0.0;
    for (int round = 0; round < 60; ++round) {
        PathProblem p;
        const std::size_t n = 2 + rng() % 5; // au plus 6 : force brute possible
        for (std::size_t i = 0; i < n; ++i) {
            p.nodes.push_back({pt(draw(rng, 100'000), draw(rng, 100'000)),
                               pt(draw(rng, 100'000), draw(rng, 100'000)), rng() % 2 == 0});
        }
        p.preds.resize(n);
        for (std::size_t i = 1; i < n; ++i) {
            for (std::size_t a = 0; a < i; ++a) {
                if (rng() % 5 == 0) {
                    p.preds[i].push_back(a);
                }
            }
        }
        if (rng() % 2 == 0) {
            p.before = pt(0, 0);
        }
        if (rng() % 2 == 0) {
            p.after = pt(100'000, 100'000);
        }
        p.trim_threshold_um = 3'000;
        const auto steps = plan_path(p);
        const auto order = nodes_of(steps);
        REQUIRE(is_permutation(order, n));
        CHECK(respects(order, p.preds));
        CHECK(plan_path(p) == steps);
        for (const auto& s : steps) {
            CHECK((!s.reversed || p.nodes[s.node].reversible));
        }
        std::vector<PathStep> original(n);
        for (std::size_t i = 0; i < n; ++i) {
            original[i] = {i, false};
        }
        const double cost = path_cost(p, steps);
        CHECK(cost <= path_cost(p, original) + 1e-6);

        // Force brute : toutes les permutations et tous les sens.
        double best = path_cost(p, original);
        std::vector<std::size_t> perm(n);
        std::iota(perm.begin(), perm.end(), std::size_t{0});
        do {
            if (!respects(perm, p.preds)) {
                continue;
            }
            for (std::size_t mask = 0; mask < (std::size_t{1} << n); ++mask) {
                std::vector<PathStep> cand(n);
                bool ok = true;
                for (std::size_t k = 0; k < n; ++k) {
                    const bool rev = ((mask >> k) & 1U) != 0;
                    ok = ok && (!rev || p.nodes[perm[k]].reversible);
                    cand[k] = {perm[k], rev};
                }
                if (ok) {
                    best = std::min(best, path_cost(p, cand));
                }
            }
        } while (std::next_permutation(perm.begin(), perm.end()));
        CHECK(cost >= best - 1e-6);
        planned += cost;
        optimal += best;
    }
    CHECK(planned <= optimal * 1.05);
}

TEST_CASE("path plan : grand motif sous contraintes", "[path_plan]") {
    std::mt19937 rng(11);
    PathProblem p;
    constexpr std::size_t kCount = 300;
    for (std::size_t i = 0; i < kCount; ++i) {
        const auto x = draw(rng, 100'000);
        const auto y = draw(rng, 100'000);
        p.nodes.push_back({pt(x, y), pt(x + 1'000, y), true});
    }
    p.preds.resize(kCount);
    for (std::size_t i = 1; i < kCount; ++i) {
        if (rng() % 3 == 0) {
            p.preds[i].push_back(rng() % i);
        }
    }
    const auto steps = plan_path(p);
    std::vector<PathStep> original(kCount);
    for (std::size_t i = 0; i < kCount; ++i) {
        original[i] = {i, false};
    }
    CHECK(respects(nodes_of(steps), p.preds));
    p.trim_penalty_um = 0.0;
    CHECK(path_cost(p, steps) < 0.5 * path_cost(p, original));
}

TEST_CASE("group colors : moins de fils, jamais une superposition inversee", "[path_plan]") {
    // Rouge, bleu, rouge, bleu sans contact : deux blocs suffisent.
    CHECK(group_colors({0, 1, 0, 1}, {{}, {}, {}, {}}) == std::vector<std::size_t>{0, 2, 1, 3});
    // Rouge, bleu dessus, rouge par-dessus : trois blocs restent nécessaires.
    CHECK(group_colors({0, 1, 0, 1}, {{}, {0}, {1}, {}}) == std::vector<std::size_t>{0, 1, 3, 2});
    // Le bleu est déjà sur la machine.
    CHECK(group_colors({0, 1}, {{}, {}}, 1) == std::vector<std::size_t>{1, 0});
    // Rien à gagner : l'ordre d'origine.
    CHECK(group_colors({0, 1, 2}, {{}, {}, {}}) == std::vector<std::size_t>{0, 1, 2});

    std::mt19937 rng(3);
    const auto blocks = [](const std::vector<std::size_t>& order,
                           const std::vector<std::size_t>& color) {
        std::size_t count = 1;
        for (std::size_t k = 1; k < order.size(); ++k) {
            count += color[order[k]] != color[order[k - 1]] ? 1 : 0;
        }
        return count;
    };
    for (int round = 0; round < 80; ++round) {
        const std::size_t n = 3 + rng() % 40;
        std::vector<std::size_t> color(n);
        std::vector<std::vector<std::size_t>> preds(n);
        for (std::size_t i = 0; i < n; ++i) {
            color[i] = rng() % 5;
            for (std::size_t a = 0; a < i; ++a) {
                if (rng() % 12 == 0) {
                    preds[i].push_back(a);
                }
            }
        }
        std::vector<std::size_t> original(n);
        std::iota(original.begin(), original.end(), std::size_t{0});
        const auto order = group_colors(color, preds);
        REQUIRE(is_permutation(order, n));
        CHECK(respects(order, preds));
        CHECK(blocks(order, color) <= blocks(original, color));
        CHECK(group_colors(color, preds) == order);
    }
}
