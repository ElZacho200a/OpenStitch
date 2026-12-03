// SPDX-License-Identifier: Apache-2.0
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <tuple>
#include <vector>

#include "openstitch/vectorization/vectorize.hpp"

using namespace openstitch;

namespace {

// Segmentation synthétique : quelques labels en taches (disques, bandes,
// anneaux) + bruit ; les régions touchent souvent les bords de l'image.
segmentation::Segmentation noisy_segmentation(int w, int h, std::uint32_t seed) {
    segmentation::Segmentation seg;
    seg.width = w;
    seg.height = h;
    seg.labels.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 0);
    std::uint32_t state = seed;
    const auto next = [&state] {
        state = state * 1664525u + 1013904223u;
        return state >> 8;
    };
    constexpr std::uint32_t kLabels = 6;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const int ring = static_cast<int>(std::hypot(x - w / 2, y - h / 3)) / 6;
            std::uint32_t l = static_cast<std::uint32_t>(((x / 9) + ring) % kLabels) + 1;
            if (next() % 11 == 0) {
                l = next() % (kLabels + 1); // bruit, y compris fond (0)
            }
            seg.labels[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
                       static_cast<std::size_t>(x)] = l;
        }
    }
    for (std::uint32_t l = 1; l <= kLabels; ++l) {
        segmentation::Region r;
        r.id = RegionId{l};
        r.pixel_count =
            static_cast<std::size_t>(std::count(seg.labels.begin(), seg.labels.end(), l));
        seg.region_slots.push_back(r);
    }
    return seg;
}

void check_same(const Result<std::vector<geometry::PathSet>>& a,
                const Result<std::vector<geometry::PathSet>>& b) {
    REQUIRE(a.has_value() == b.has_value());
    if (a) {
        CHECK(*a == *b);
    } else {
        CHECK(a.error().category == b.error().category);
        CHECK(a.error().message == b.error().message);
    }
}

} // namespace

TEST_CASE("Vectorisation indexee et parallele sur masques bruites", "[vectorization][perf]") {
    for (const auto [w, h, seed] :
         {std::tuple{40, 30, 3u}, std::tuple{97, 61, 11u}, std::tuple{150, 120, 29u}}) {
        const auto seg = noisy_segmentation(w, h, seed);
        const vectorization::RegionPixelIndex index(seg);
        std::vector<RegionId> ids;
        for (const auto& slot : seg.region_slots) {
            ids.push_back(slot->id);
        }
        for (const double mmPerPx : {25.4 / 96.0, 0.1}) {
            const vectorization::VectorizeOptions opts{Millimeters{mmPerPx}, Micrometers{200}};
            const auto batch = vectorization::vectorize_regions(seg, ids, opts);
            REQUIRE(batch.size() == ids.size());
            for (std::size_t i = 0; i < ids.size(); ++i) {
                INFO("image " << w << "x" << h << " label " << ids[i].value << " mm/px "
                              << mmPerPx);
                const auto one = vectorization::vectorize_region(seg, ids[i], opts);
                REQUIRE(one.has_value());
                check_same(one, vectorization::vectorize_region(seg, ids[i], opts, {}, index));
                check_same(one, batch[i]);
            }
        }
    }
}

TEST_CASE("vectorize_region (boite englobante) : region collee aux quatre bords de l'image",
          "[vectorization][perf]") {
    // Cadre de 2 px et tache centrale : la boîte englobante est l'image entière.
    segmentation::Segmentation seg;
    seg.width = 20;
    seg.height = 16;
    seg.labels.assign(20 * 16, 0);
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 20; ++x) {
            const bool frame = x < 2 || y < 2 || x >= 18 || y >= 14;
            const bool blob = x >= 7 && x < 13 && y >= 6 && y < 10;
            seg.labels[static_cast<std::size_t>(y) * 20 + static_cast<std::size_t>(x)] =
                frame || blob ? 1u : 2u;
        }
    }
    for (std::uint32_t l = 1; l <= 2; ++l) {
        segmentation::Region r;
        r.id = RegionId{l};
        seg.region_slots.push_back(r);
    }
    const vectorization::VectorizeOptions opts{Millimeters{0.5}, Micrometers{200}};
    const vectorization::RegionPixelIndex index(seg);
    check_same(vectorization::vectorize_region(seg, RegionId{1}, opts),
               vectorization::vectorize_region(seg, RegionId{1}, opts, {}, index));
    check_same(vectorization::vectorize_region(seg, RegionId{2}, opts),
               vectorization::vectorize_region(seg, RegionId{2}, opts, {}, index));
}

TEST_CASE("RegionPixelIndex : chemin indexe identique au balayage", "[vectorization][perf]") {
    const auto seg = noisy_segmentation(97, 61, 11u);
    const vectorization::RegionPixelIndex index(seg);
    const vectorization::VectorizeOptions opts{Millimeters{0.2}, Micrometers{200}};
    for (const auto& slot : seg.region_slots) {
        INFO("label " << slot->id.value);
        check_same(vectorization::vectorize_region(seg, slot->id, opts, TaskContext{}, index),
                   vectorization::vectorize_region(seg, slot->id, opts));
    }
    const std::vector<RegionId> ids{RegionId{1}, RegionId{3}, RegionId{6}, RegionId{99}};
    const auto batch = vectorization::vectorize_regions(seg, ids, opts);
    REQUIRE(batch.size() == ids.size());
    for (std::size_t i = 0; i < ids.size(); ++i) {
        check_same(batch[i], vectorization::vectorize_region(seg, ids[i], opts));
    }
}

TEST_CASE("HP-PERF-024 : mesure 300 regions sur 10 Mpx", "[vectorization][perf]") {
    // Grille 20 x 15 = 300 disques sur 3200 x 3120 px (10 Mpx), fond = label 0.
    constexpr int w = 3200;
    constexpr int h = 3120;
    constexpr int cols = 20;
    constexpr int rows = 15;
    segmentation::Segmentation seg;
    seg.width = w;
    seg.height = h;
    seg.labels.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 0);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const int cx = x / (w / cols);
            const int cy = y / (h / rows);
            if (cx >= cols || cy >= rows) {
                continue;
            }
            const int dx = x - (cx * (w / cols) + (w / cols) / 2);
            const int dy = y - (cy * (h / rows) + (h / rows) / 2);
            if (dx * dx + dy * dy < 60 * 60) {
                seg.labels[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
                           static_cast<std::size_t>(x)] =
                    static_cast<std::uint32_t>(cy * cols + cx + 1);
            }
        }
    }
    std::vector<RegionId> ids;
    for (std::uint32_t l = 1; l <= cols * rows; ++l) {
        segmentation::Region r;
        r.id = RegionId{l};
        seg.region_slots.push_back(r);
        ids.push_back(RegionId{l});
    }
    const vectorization::VectorizeOptions opts{Millimeters{0.1}, Micrometers{200}};
    using Clock = std::chrono::steady_clock;
    const auto t0 = Clock::now();
    std::vector<Result<std::vector<geometry::PathSet>>> old;
    for (const RegionId id : ids) {
        old.push_back(vectorization::vectorize_region(seg, id, opts));
    }
    const auto t1 = Clock::now();
    const vectorization::RegionPixelIndex index(seg);
    std::vector<Result<std::vector<geometry::PathSet>>> indexed;
    for (const RegionId id : ids) {
        indexed.push_back(vectorization::vectorize_region(seg, id, opts, TaskContext{}, index));
    }
    const auto t2 = Clock::now();
    const auto par = vectorization::vectorize_regions(seg, ids, opts);
    const auto t3 = Clock::now();
    for (std::size_t i = 0; i < ids.size(); ++i) {
        check_same(old[i], indexed[i]);
        check_same(old[i], par[i]);
    }
    const auto ms = [](auto a, auto b) {
        return std::chrono::duration<double, std::milli>(b - a).count();
    };
    WARN("300 regions / 10 Mpx : balayage par region " << ms(t0, t1) << " ms, index (serie) "
                                                       << ms(t1, t2) << " ms, vectorize_regions "
                                                       << ms(t2, t3) << " ms");
}
