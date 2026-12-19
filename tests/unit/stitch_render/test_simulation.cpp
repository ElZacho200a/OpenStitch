// SPDX-License-Identifier: Apache-2.0
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>

#include "openstitch/stitch_render/simulation.hpp"

using namespace openstitch;
using namespace openstitch::stitch_render;

namespace {

stitch::StitchCommand cmd(stitch::CommandType type, std::uint64_t src) {
    stitch::StitchCommand c;
    c.type = type;
    c.source = ObjectId{src};
    return c;
}

// 0..2 objet 1, 3 coupe, 4..5 objet 2, 6 changement de couleur, 7..8 objet 3, 9 fin.
stitch::StitchSequence sample() {
    using T = stitch::CommandType;
    stitch::StitchSequence s;
    s.commands = {cmd(T::Stitch, 1), cmd(T::Stitch, 1), cmd(T::Stitch, 1),      cmd(T::Trim, 1),
                  cmd(T::Stitch, 2), cmd(T::Stitch, 2), cmd(T::ColorChange, 2), cmd(T::Stitch, 3),
                  cmd(T::Stitch, 3), cmd(T::End, 3)};
    return s;
}

} // namespace

TEST_CASE("simulation index lists object and color starts", "[simulation]") {
    const auto idx = build_simulation_index(sample());
    CHECK(idx.color_starts == std::vector<int>{0, 6});
    CHECK(idx.object_starts == std::vector<int>{0, 4, 7});
}

TEST_CASE("simulation step target moves by stitch object and color", "[simulation]") {
    const auto seq = sample();
    const auto idx = build_simulation_index(seq);
    const auto n = seq.commands.size();
    CHECK(simulation_step_target(idx, n, 0, SimulationUnit::Stitch, -1) == 0);
    CHECK(simulation_step_target(idx, n, 9, SimulationUnit::Stitch, +1) == 9);
    CHECK(simulation_step_target(idx, n, 3, SimulationUnit::Stitch, +1) == 4);
    CHECK(simulation_step_target(idx, n, 1, SimulationUnit::Object, +1) == 4);
    CHECK(simulation_step_target(idx, n, 4, SimulationUnit::Object, +1) == 7);
    CHECK(simulation_step_target(idx, n, 8, SimulationUnit::Object, +1) == 9);
    CHECK(simulation_step_target(idx, n, 5, SimulationUnit::Object, -1) == 4);
    CHECK(simulation_step_target(idx, n, 4, SimulationUnit::Object, -1) == 0);
    CHECK(simulation_step_target(idx, n, 2, SimulationUnit::Color, +1) == 6);
    CHECK(simulation_step_target(idx, n, 8, SimulationUnit::Color, -1) == 6);
    CHECK(simulation_step_target(idx, n, 6, SimulationUnit::Color, -1) == 0);
}

TEST_CASE("simulation elapsed minutes follow the production hypotheses", "[simulation]") {
    const auto seq = sample();
    SimulationTiming t;
    t.stitches_per_minute = 600.0;
    t.color_change_seconds = 30.0;
    t.trim_seconds = 6.0;
    CHECK(simulation_elapsed_minutes(seq, -1, t) == Catch::Approx(0.0));
    const auto timeline = stitch::estimate_timing(seq, t);
    CHECK(simulation_elapsed_minutes(seq, 2, t) ==
          Catch::Approx(timeline.elapsed_seconds(3) / 60.0));
    CHECK(simulation_elapsed_minutes(seq, 3, t) - simulation_elapsed_minutes(seq, 2, t) ==
          Catch::Approx(0.1));
    CHECK(simulation_elapsed_minutes(seq, 99, t) ==
          Catch::Approx(timeline.totals.seconds() / 60.0));
    CHECK(timeline.totals.stitch_seconds > 7.0 / 10.0);
    CHECK(simulation_machine_steps_per_second(t) == Catch::Approx(10.0));
    CHECK(simulation_color_rank(build_simulation_index(seq), 8) == 2);
}

TEST_CASE("machine timing distinguishes cuts, jump lengths and real interruptions",
          "[simulation]") {
    using T = stitch::CommandType;
    const auto movement = [](T type, int x, std::uint64_t source = 1) {
        auto c = cmd(type, source);
        c.pos.x.value = x;
        return c;
    };
    stitch::StitchSequence continuous, fragmented;
    for (int i = 0; i < 80; ++i) {
        continuous.commands.push_back(movement(T::Stitch, i * 1000, i < 40 ? 1 : 2));
        if (i == 40)
            fragmented.commands.push_back(movement(T::Trim, 39'000));
        fragmented.commands.push_back(continuous.commands.back());
    }
    const auto a = stitch::estimate_timing(continuous);
    const auto b = stitch::estimate_timing(fragmented);
    CHECK(b.totals.stitch_seconds > a.totals.stitch_seconds);
    CHECK(b.totals.trim_seconds == Catch::Approx(5.0));
    CHECK(b.totals.seconds() > a.totals.seconds() + 5.0);
    CHECK(a.command_seconds(0) > a.command_seconds(35));
    CHECK(a.command_seconds(79) > a.command_seconds(35));
    CHECK(a.command_seconds(40) == Catch::Approx(a.command_seconds(39)));

    stitch::StitchSequence jumps;
    jumps.commands = {movement(T::Jump, 1000),    movement(T::Jump, 101'000),
                      movement(T::Trim, 101'000), movement(T::ColorChange, 101'000),
                      movement(T::Stop, 101'000), movement(T::End, 101'000)};
    const auto j = stitch::estimate_timing(jumps);
    CHECK(j.command_seconds(0) == Catch::Approx(2.0 * std::sqrt(1.0 / 500.0)));
    CHECK(j.command_seconds(1) == Catch::Approx(1.2));
    CHECK(j.command_seconds(2) == Catch::Approx(5.0));
    CHECK(j.command_seconds(3) == Catch::Approx(30.0));
    CHECK(j.totals.manual_stops == 1);
    CHECK(j.command_seconds(4) == 0.0);
    CHECK(j.elapsed_seconds(100) == Catch::Approx(j.totals.seconds()));
    CHECK(stitch::estimate_timing({}).totals.seconds() == 0.0);
}

TEST_CASE("machine timing limits long and reversing stitches", "[simulation]") {
    using T = stitch::CommandType;
    stitch::MachineTiming t;
    t.stitches_per_minute = 1200;
    t.acceleration_points = 0;
    t.deceleration_points = 0;
    t.sewing_frame_mm_s = 100;
    t.turn_acceleration_mm_s2 = 1000;
    stitch::StitchSequence seq;
    auto c = cmd(T::Stitch, 1);
    c.pos.x.value = 20'000;
    seq.commands.push_back(c);
    c.pos.x.value = 0;
    seq.commands.push_back(c);
    c.pos.x.value = 1000;
    seq.commands.push_back(c);
    const auto timeline = stitch::estimate_timing(seq, t);
    CHECK(timeline.command_seconds(0) >= 0.2 - 1e-9);
    CHECK(timeline.command_seconds(1) >= 0.2 - 1e-9);
    CHECK(timeline.command_seconds(2) > 0.05);
    for (std::size_t i = 1; i < timeline.prefix_seconds.size(); ++i)
        CHECK(timeline.prefix_seconds[i] >= timeline.prefix_seconds[i - 1]);
}
