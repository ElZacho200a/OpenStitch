// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#include "openstitch/stitch/sequence.hpp"

namespace openstitch::stitch {

// Generic, deliberately uncalibrated machine model. Distances in mm, times in seconds.
// Color change is incremental (explicit trims are charged separately).
struct MachineTiming {
    double stitches_per_minute{700.0};
    double color_change_seconds{30.0};
    double trim_seconds{5.0};
    double jump_seconds{0.0}; // optional extra settling time per jump command
    double entry_spm{300.0};
    double acceleration_points{10.0};
    double deceleration_points{8.0};
    double sewing_frame_mm_s{100.0};
    double jump_frame_mm_s{100.0};
    double jump_acceleration_mm_s2{500.0};
    double turn_acceleration_mm_s2{2500.0};
};

struct TimingTotals {
    double stitch_seconds{};
    double jump_seconds{};
    double trim_seconds{};
    double color_change_seconds{};
    std::size_t manual_stops{};
    [[nodiscard]] double seconds() const {
        return stitch_seconds + jump_seconds + trim_seconds + color_change_seconds;
    }
};

struct TimingTimeline {
    // prefix_seconds[0] = 0, prefix_seconds[i+1] = time after command i.
    std::vector<double> prefix_seconds;
    TimingTotals totals;
    [[nodiscard]] double elapsed_seconds(std::size_t command_count) const {
        return prefix_seconds.empty()
                   ? 0.0
                   : prefix_seconds[std::min(command_count, prefix_seconds.size() - 1)];
    }
    [[nodiscard]] double command_seconds(std::size_t i) const {
        return i < prefix_seconds.size() && prefix_seconds.size() - i > 1
                   ? prefix_seconds[i + 1] - prefix_seconds[i]
                   : 0.0;
    }
};

namespace timing_detail {
inline double positive(double x, double fallback) {
    return std::isfinite(x) && x > 0.0 ? x : fallback;
}
inline double nonnegative(double x) {
    return std::isfinite(x) && x > 0.0 ? x : 0.0;
}
struct Delta {
    double x{}, y{};
};
inline Delta delta(Vec2um from, Vec2um to) {
    return {(static_cast<double>(to.x.value) - static_cast<double>(from.x.value)) / 1000.0,
            (static_cast<double>(to.y.value) - static_cast<double>(from.y.value)) / 1000.0};
}
inline double length(Delta d) {
    return std::hypot(d.x, d.y);
}

// Rest-to-rest triangular or trapezoidal travel.
inline double travel_seconds(double d, double v, double a) {
    if (d <= 0.0)
        return 0.0;
    const double threshold = v * v / a;
    return d <= threshold ? 2.0 * std::sqrt(d / a) : d / v + v / a;
}
} // namespace timing_detail

// O(N), two directional sewing passes plus a prefix sum. Only real interruptions
// break a sewing run: source/pass changes alone do not. Unknown operator waits
// are counted separately, not silently estimated. The first movement starts at
// the design origin. Explicit control commands do not move the frame.
[[nodiscard]] inline TimingTimeline estimate_timing(const StitchSequence& sequence,
                                                    const MachineTiming& timing = {}) {
    using namespace timing_detail;
    const auto& cmds = sequence.commands;
    const auto n = cmds.size();
    TimingTimeline result;
    result.prefix_seconds.resize(n + 1, 0.0);
    const double nominal = positive(timing.stitches_per_minute, 700.0) / 60.0;
    const double entry = std::min(nominal, positive(timing.entry_spm, 300.0) / 60.0);
    const double accel = nonnegative(timing.acceleration_points);
    const double decel = nonnegative(timing.deceleration_points);
    const double up = accel > 0.0 ? (nominal - entry) / accel : nominal;
    const double down = decel > 0.0 ? (nominal - entry) / decel : nominal;
    const double sew_v = positive(timing.sewing_frame_mm_s, 100.0);
    const double jump_v = positive(timing.jump_frame_mm_s, 100.0);
    const double jump_a = positive(timing.jump_acceleration_mm_s2, 500.0);
    const double turn_a = positive(timing.turn_acceleration_mm_s2, 2500.0);
    std::vector<double> rates(n, 0.0);
    Vec2um prev{};
    Delta last{};
    double last_rate = nominal;
    bool sewing = false;
    for (std::size_t i = 0; i < n; ++i) {
        const auto& c = cmds[i];
        if (c.type == CommandType::End)
            break;
        if (c.type == CommandType::Stitch) {
            const Delta d = delta(prev, c.pos);
            prev = c.pos;
            const double dist = length(d);
            double cap = dist > 0.0 ? std::min(nominal, sew_v / dist) : nominal;
            if (sewing) {
                // Approximate acceleration needed to change frame velocity in one stitch period.
                const double change = length({d.x - last.x, d.y - last.y});
                if (change > 0.0)
                    cap = std::min(cap, std::sqrt(turn_a / change));
            }
            rates[i] = std::min(cap, sewing ? last_rate + up : (accel > 0.0 ? entry : nominal));
            last = d;
            last_rate = rates[i];
            sewing = true;
        } else {
            if (c.type == CommandType::Jump)
                prev = c.pos;
            sewing = false;
        }
    }
    sewing = false;
    last_rate = nominal;
    for (std::size_t i = n; i-- > 0;) {
        if (rates[i] > 0.0) {
            rates[i] =
                std::min(rates[i], sewing ? last_rate + down : (decel > 0.0 ? entry : nominal));
            last_rate = rates[i];
            sewing = true;
        } else {
            sewing = false;
        }
    }
    prev = {};
    bool ended = false;
    for (std::size_t i = 0; i < n; ++i) {
        double seconds = 0.0;
        const auto& c = cmds[i];
        if (!ended)
            switch (c.type) {
            case CommandType::Stitch:
                if (rates[i] > 0.0)
                    seconds = 1.0 / rates[i];
                result.totals.stitch_seconds += seconds;
                prev = c.pos;
                break;
            case CommandType::Jump:
                seconds = travel_seconds(length(delta(prev, c.pos)), jump_v, jump_a) +
                          nonnegative(timing.jump_seconds);
                result.totals.jump_seconds += seconds;
                prev = c.pos;
                break;
            case CommandType::Trim:
                seconds = nonnegative(timing.trim_seconds);
                result.totals.trim_seconds += seconds;
                break;
            case CommandType::ColorChange:
                seconds = nonnegative(timing.color_change_seconds);
                result.totals.color_change_seconds += seconds;
                break;
            case CommandType::Stop:
                ++result.totals.manual_stops;
                break;
            case CommandType::End:
                ended = true;
                break;
            }
        result.prefix_seconds[i + 1] = result.prefix_seconds[i] + seconds;
    }
    return result;
}

} // namespace openstitch::stitch
