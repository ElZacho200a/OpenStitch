// SPDX-License-Identifier: Apache-2.0
#include "column_ends.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

#include "chord.hpp"
#include "geometry_detail.hpp"

namespace openstitch::auto_satin::detail {

namespace {

constexpr double kThreadRadius = 200.0; // µm
constexpr double kEndInset = 120.0;     // axe du dernier fil en deçà du bord : bord juste couvert
constexpr double kMinGap = 80.0;        // bout nu plus court : invisible, rien à ajouter
constexpr double kMaxReach = 5000.0;    // au-delà, il manque une colonne, pas un bout
constexpr double kTerminalReach =
    1000.0;                       // liseré derrière un barreau terminal : à personne d'autre
constexpr double kScan = 50.0;    // pas de recherche du bout de la forme
constexpr double kSample = 100.0; // pas de contrôle le long d'un fil
constexpr std::size_t kOwnThreads = 4; // fils du bout, forcément voisins du prolongement

P2 to_p2(Vec2um v) {
    return {static_cast<double>(v.x.value), static_cast<double>(v.y.value)};
}

Vec2um to_um(P2 p) {
    return {Micrometers{static_cast<std::int32_t>(std::lround(p.x))},
            Micrometers{static_cast<std::int32_t>(std::lround(p.y))}};
}

double distance(P2 p, const SkeletonSatinCrossing& c) {
    const P2 a = to_p2(c.a);
    const P2 ab = to_p2(c.b) - a;
    const double n = dot(ab, ab);
    const double t = n > 1e-12 ? std::clamp(dot(p - a, ab) / n, 0.0, 1.0) : 0.0;
    return norm(p - (a + ab * t));
}

class EndCloser {
public:
    EndCloser(const std::vector<Poly>& polys, const std::vector<SkeletonSatinColumn>& columns,
              const SkeletonSatinParameters& params)
        : polys_(polys), columns_(columns), bars_(params.bars),
          spacing_(std::max(50.0, 1.0 * params.spacing.value)),
          minThread_(1.0 * params.min_thread_length.value),
          sewnReach_(std::max(kThreadRadius, spacing_ / 2.0) + 20.0) {}

    // Fils à ajouter après `last`, du plus proche au plus loin. `inner` est son voisin.
    std::vector<SkeletonSatinCrossing> extend(std::size_t column, bool front,
                                              const SkeletonSatinCrossing& last,
                                              const SkeletonSatinCrossing& inner) const {
        const bool terminal =
            std::any_of(bars_.begin(), bars_.end(), [&](const DirectionalBar& bar) {
                return bar.terminal && ((bar.a == last.a && bar.b == last.b) ||
                                        (bar.a == last.b && bar.b == last.a));
            });
        const P2 a = to_p2(last.a);
        const P2 b = to_p2(last.b);
        const double length = norm(b - a);
        if (length < 1.0) {
            return {};
        }
        const P2 u = (b - a) * (1.0 / length);
        P2 n{-u.y, u.x};
        const double side = dot(n, (a + b) * 0.5 - (to_p2(inner.a) + to_p2(inner.b)) * 0.5);
        if (std::abs(side) < 1.0) {
            return {};
        }
        n = n * (side > 0.0 ? 1.0 : -1.0);

        // Bout de la forme : on avance tant qu'un fil nu reste dans le prolongement du précédent.
        std::vector<ChordInterval> runs;
        ChordInterval previous{0.0, length};
        for (double t = kScan; t <= kMaxReach; t += kScan) {
            const auto run = bare_run(column, front, a + n * t, u, previous);
            if (!run || run->length() > 1.6 * length + 1000.0) {
                break;
            }
            runs.push_back(*run);
            previous = *run;
        }
        const double reach = static_cast<double>(runs.size()) * kScan;
        if (reach - kThreadRadius < kMinGap || (terminal && reach > kTerminalReach)) {
            return {};
        }
        const double span = reach - kEndInset;
        const int count = std::max(1, static_cast<int>(std::ceil(span / spacing_ - 0.2)));
        std::vector<SkeletonSatinCrossing> out;
        for (int k = 1; k <= count; ++k) {
            const double t = span * k / count;
            const auto index = static_cast<std::size_t>(std::lround(t / kScan));
            const ChordInterval& near = runs[std::clamp<std::size_t>(index, 1, runs.size()) - 1];
            if (const auto run = bare_run(column, front, a + n * t, u, near)) {
                out.push_back({to_um(a + n * t + u * run->t_lo), to_um(a + n * t + u * run->t_hi)});
            }
        }
        return out;
    }

private:
    [[nodiscard]] bool sewn(std::size_t column, bool front, P2 p) const {
        for (std::size_t c = 0; c < columns_.size(); ++c) {
            const auto& threads = columns_[c].crossings;
            std::size_t first = 0;
            std::size_t last = threads.size();
            if (c == column) {
                const std::size_t own = std::min(kOwnThreads, threads.size());
                (front ? first : last) = front ? own : last - own;
            }
            for (std::size_t i = first; i < last; ++i) {
                const double x0 = std::min(threads[i].a.x.value, threads[i].b.x.value);
                const double x1 = std::max(threads[i].a.x.value, threads[i].b.x.value);
                if (p.x >= x0 - sewnReach_ && p.x <= x1 + sewnReach_ &&
                    distance(p, threads[i]) < sewnReach_) {
                    return true;
                }
            }
        }
        return false;
    }

    // Plus long morceau nu de la droite p + t·u, dans l'intervalle intérieur qui prolonge
    // `previous`. Absent si la forme s'arrête, ou si ce qui reste est trop court pour un fil.
    [[nodiscard]] std::optional<ChordInterval> bare_run(std::size_t column, bool front, P2 p, P2 u,
                                                        const ChordInterval& previous) const {
        std::optional<ChordInterval> chord;
        double best = 1.0;
        for (const auto& iv : line_intervals(polys_, p, u)) {
            const double common =
                std::min(iv.t_hi, previous.t_hi) - std::max(iv.t_lo, previous.t_lo);
            if (common > best) {
                best = common;
                chord = iv;
            }
        }
        if (!chord || chord->length() < minThread_) {
            return std::nullopt;
        }
        const int steps = std::max(1, static_cast<int>(std::ceil(chord->length() / kSample)));
        const double step = chord->length() / steps;
        ChordInterval longest;
        std::optional<double> start;
        for (int k = 0; k <= steps; ++k) {
            const double t = chord->t_lo + (std::min(k, steps - 1) + 0.5) * step;
            const bool bare = k < steps && !sewn(column, front, p + u * t);
            if (bare && !start) {
                start = chord->t_lo + k * step;
            } else if (!bare && start) {
                const double end = chord->t_lo + k * step;
                if (end - *start > longest.length()) {
                    longest = {*start, end};
                }
                start.reset();
            }
        }
        if (longest.length() < minThread_) {
            return std::nullopt;
        }
        return longest;
    }

    const std::vector<Poly>& polys_;
    const std::vector<SkeletonSatinColumn>& columns_;
    const std::vector<DirectionalBar>& bars_;
    double spacing_;
    double minThread_;
    double sewnReach_; // plus près d'un fil que cela : déjà cousu
};

// Anneau : le dernier fil rejoint le premier, exactement ou à un espacement près. Rien n'est nu.
bool closed_ring(const std::vector<SkeletonSatinCrossing>& threads, double spacing) {
    constexpr std::size_t kShortest = 5; // moins de fils : une colonne courte, pas un anneau
    const auto& first = threads.front();
    const auto& last = threads.back();
    if (first.a == last.a && first.b == last.b) {
        return true;
    }
    const auto apart = [](Vec2um p, Vec2um q) { return norm(to_p2(p) - to_p2(q)); };
    return threads.size() >= kShortest && apart(first.a, last.a) <= 1.5 * spacing &&
           apart(first.b, last.b) <= 1.5 * spacing;
}

} // namespace

void close_column_ends(const geometry::PathSet& region, const SkeletonSatinParameters& params,
                       SkeletonSatinResult& result) {
    const auto polys = region_polys(region);
    const EndCloser closer(polys, result.columns, params);
    for (std::size_t i = 0; i < result.columns.size(); ++i) {
        auto& threads = result.columns[i].crossings;
        if (threads.size() < 2 || closed_ring(threads, 1.0 * params.spacing.value)) {
            continue; // fil isolé (aucune direction d'avance) ou anneau fermé
        }
        const auto after = closer.extend(i, false, threads.back(), threads[threads.size() - 2]);
        threads.insert(threads.end(), after.begin(), after.end());
        const auto before = closer.extend(i, true, threads.front(), threads[1]);
        threads.insert(threads.begin(), before.rbegin(), before.rend());
    }
}

} // namespace openstitch::auto_satin::detail