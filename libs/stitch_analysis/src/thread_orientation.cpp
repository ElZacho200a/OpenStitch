// SPDX-License-Identifier: Apache-2.0
#include "openstitch/stitch_analysis/thread_orientation.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>
#include <utility>

namespace openstitch::stitch_analysis {
namespace {

constexpr double kPi = std::numbers::pi;
constexpr double kDeg = 180.0 / kPi;

struct Thread {
    Vec2um start{};
    Vec2um end{};
};

double length(Vec2um a, Vec2um b) {
    return std::hypot(static_cast<double>(b.x.value) - a.x.value,
                      static_cast<double>(b.y.value) - a.y.value);
}

double heading(Vec2um a, Vec2um b) {
    return std::atan2(static_cast<double>(b.y.value) - a.y.value,
                      static_cast<double>(b.x.value) - a.x.value);
}

// Écart absolu entre deux orientations de fil, modulo 180°, dans [0 ; 90°].
double orientation_delta_deg(const Thread& a, const Thread& b) {
    double d = std::fmod(std::abs(heading(a.start, a.end) - heading(b.start, b.end)), kPi);
    if (d > kPi / 2.0) {
        d = kPi - d;
    }
    return d * kDeg;
}

// Écart absolu entre deux caps orientés (sens compris), dans [0 ; 180°].
double heading_delta_deg(double a, double b) {
    double d = std::fmod(std::abs(a - b), 2.0 * kPi);
    if (d > kPi) {
        d = 2.0 * kPi - d;
    }
    return d * kDeg;
}

Vec2um midpoint(const Thread& t) {
    return Vec2um{Micrometers{(t.start.x.value + t.end.x.value) / 2},
                  Micrometers{(t.start.y.value + t.end.y.value) / 2}};
}

// Percentile par rang le plus proche (déterministe, pas d'interpolation).
double percentile(std::vector<double> values, double p) {
    if (values.empty()) {
        return 0.0;
    }
    std::sort(values.begin(), values.end());
    const auto rank = static_cast<std::size_t>(std::ceil(p * static_cast<double>(values.size())));
    return values[std::clamp<std::size_t>(rank, 1, values.size()) - 1];
}

class Accumulator {
public:
    explicit Accumulator(const ThreadOrientationOptions& options) : options_(options) {}

    // Segment cousu de la couche supérieure, consécutif au précédent.
    void segment(Vec2um a, Vec2um b) {
        if (a == b) {
            return;
        }
        if (current_ && current_->end == a &&
            heading_delta_deg(heading(current_->start, current_->end), heading(a, b)) <=
                options_.collinear_tolerance_deg) {
            current_->end = b; // fil fractionné : même fil
            return;
        }
        close_thread();
        current_ = Thread{a, b};
    }

    // Interruption (saut, coupe, autre passe…) : clôt le fil et la chaîne en cours.
    void interrupt() {
        close_thread();
        close_chain();
    }

    ThreadOrientationMetrics finish() {
        interrupt();
        ThreadOrientationMetrics m;
        m.threads = threads_;
        m.chains = chains_;
        m.comparisons = per_thread_.size();
        if (!per_thread_.empty()) {
            m.max_deg_per_thread = *std::max_element(per_thread_.begin(), per_thread_.end());
            m.p95_deg_per_thread = percentile(per_thread_, 0.95);
        }
        if (!per_mm_.empty()) {
            m.max_deg_per_mm = *std::max_element(per_mm_.begin(), per_mm_.end());
            m.p95_deg_per_mm = percentile(per_mm_, 0.95);
        }
        m.over_threshold = over_threshold_;
        return m;
    }

private:
    void close_thread() {
        if (!current_) {
            return;
        }
        const Thread t = *current_;
        current_.reset();
        if (length(t.start, t.end) < static_cast<double>(options_.min_thread_length.value)) {
            close_chain(); // fil trop court : il rompt la continuité mesurable
            return;
        }
        ++threads_;
        chain_.push_back(t);
    }

    void close_chain() {
        if (chain_.size() >= 3) {
            ++chains_;
            for (std::size_t i = 0; i + 2 < chain_.size(); ++i) {
                const double delta = orientation_delta_deg(chain_[i], chain_[i + 2]);
                per_thread_.push_back(delta);
                const double advance = length(midpoint(chain_[i]), midpoint(chain_[i + 2]));
                if (advance >= static_cast<double>(options_.min_advance.value)) {
                    const double rate = delta / (advance / 1000.0);
                    per_mm_.push_back(rate);
                    if (rate > options_.rate_threshold_deg_per_mm) {
                        ++over_threshold_;
                    }
                }
            }
        }
        chain_.clear();
    }

    const ThreadOrientationOptions& options_;
    std::optional<Thread> current_;
    std::vector<Thread> chain_;
    std::vector<double> per_thread_;
    std::vector<double> per_mm_;
    std::size_t threads_{0};
    std::size_t chains_{0};
    std::size_t over_threshold_{0};
};

} // namespace

ThreadOrientationMetrics thread_orientation(const std::vector<stitch::StitchCommand>& commands,
                                            const ThreadOrientationOptions& options) {
    Accumulator acc(options);
    std::optional<Vec2um> previous;
    for (const auto& c : commands) {
        const bool top =
            c.type == stitch::CommandType::Stitch && c.pass == stitch::StitchPass::TopStitch;
        if (!top) {
            acc.interrupt();
            // Un point d'une autre passe reste la position de l'aiguille, mais ne commence pas
            // de fil de satin ; un saut ou une coupe non plus.
            previous.reset();
            continue;
        }
        if (previous) {
            acc.segment(*previous, c.pos);
        }
        previous = c.pos;
    }
    return acc.finish();
}

std::map<std::uint64_t, ThreadOrientationMetrics>
thread_orientation_by_object(const stitch::StitchSequence& sequence,
                             const ThreadOrientationOptions& options) {
    std::map<std::uint64_t, std::vector<stitch::StitchCommand>> per_object;
    std::optional<std::uint64_t> last_source;
    for (const auto& c : sequence.commands) {
        const std::optional<std::uint64_t> source =
            c.source.valid() ? std::optional<std::uint64_t>{c.source.value} : std::nullopt;
        if (source && source != last_source) {
            // Reprise d'un objet après un autre (ou après une commande sans source) : jamais un
            // fil entre deux points qui n'étaient pas consécutifs dans la séquence réelle.
            stitch::StitchCommand gap = c;
            gap.type = stitch::CommandType::Jump;
            per_object[*source].push_back(gap);
        }
        last_source = source;
        if (source) {
            per_object[*source].push_back(c);
        }
    }
    std::map<std::uint64_t, ThreadOrientationMetrics> out;
    for (const auto& [id, commands] : per_object) {
        out.emplace(id, thread_orientation(commands, options));
    }
    return out;
}

} // namespace openstitch::stitch_analysis
