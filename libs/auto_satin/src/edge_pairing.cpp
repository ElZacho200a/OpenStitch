// SPDX-License-Identifier: Apache-2.0
#include "openstitch/auto_satin/edge_pairing.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

#include "contour_ring.hpp"
#include "openstitch/auto_satin/directional_satin.hpp"
#include "openstitch/auto_satin/satin_strategy.hpp"
#include "openstitch/geometry/polyline.hpp"

namespace openstitch::auto_satin {
namespace {

using detail::leaves_ring;
using detail::length_um;
using detail::make_ring;
using detail::Ring;

constexpr std::size_t kContourSamples = 96; // recherche des bouts
constexpr std::size_t kProbes = 24;         // traversées sondées par couple de bouts
constexpr std::size_t kCandidates = 6;      // couples de bouts appariés pour de bon
constexpr std::size_t kCoarseSamples = 64;  // points par côté, choix des bouts
constexpr std::size_t kFineSamples = 160;   // points par côté, appariement retenu
constexpr double kOutsideFactor = 8.0;      // coût d'une traversée hors de la forme (recherche)
constexpr double kOutsideCostUm = 6'000.0;  // même coût, en longueur (appariement)
constexpr double kMinPerimeterUm = 3'000.0;
constexpr double kMaxOutsideShare = 0.25; // au-delà, la forme n'est pas UNE colonne
constexpr int kRefinePasses = 12;
constexpr std::array<double, 5> kSmoothUm{0.0, 500.0, 1'000.0, 2'000.0, 3'500.0};
// Un côté qui attend l'autre (angle rentrant) avance quand même un peu : les barreaux restent
// strictement ordonnés des deux côtés, jamais deux fils au même trou.
constexpr double kShear = 0.06;
constexpr double kFollowUm = 350.0; // écart admis entre la correspondance et son tracé simplifié

using Pair = std::pair<std::size_t, std::size_t>;

bool inside_or_on(const Ring& ring, Vec2um a, Vec2um b) {
    const Vec2um mid{Micrometers{(a.x.value + b.x.value) / 2},
                     Micrometers{(a.y.value + b.y.value) / 2}};
    return ring.contains(mid.x.value, mid.y.value) || ring.project(mid).second <= detail::kOnEdgeUm;
}

bool visible(const Ring& ring, Vec2um a, Vec2um b) {
    return !leaves_ring(ring, a, b) && inside_or_on(ring, a, b);
}

// Traversée appariée : abscisses parcourues sur les deux côtés depuis le bout de départ.
struct Rung {
    double sa{};
    double sb{};
    Vec2um a{};
    Vec2um b{};
    bool inside{false};
};

// Appariement monotone des deux côtés entre deux bouts.
struct Pairing {
    double score{std::numeric_limits<double>::infinity()};
    double start{};
    double length_a{};
    std::vector<Rung> rungs;
};

Pairing pair_sides(const Ring& ring, double start, double lengthA, std::size_t samples) {
    Pairing out;
    out.start = start;
    out.length_a = lengthA;
    const std::size_t n = samples + 1;
    const double lengthB = ring.perimeter() - lengthA;
    const auto at = [&](std::size_t k) {
        return static_cast<double>(k) / static_cast<double>(samples);
    };
    std::vector<Vec2um> a;
    std::vector<Vec2um> b;
    for (std::size_t k = 0; k < n; ++k) {
        a.push_back(ring.at(start + at(k) * lengthA));
        b.push_back(ring.at(start - at(k) * lengthB));
    }
    constexpr double inf = std::numeric_limits<double>::infinity();
    std::vector<double> total(n * n, inf);
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = 0; j < n; ++j) {
            const double cost =
                length_um(a[i], b[j]) + (visible(ring, a[i], b[j]) ? 0.0 : kOutsideCostUm);
            double before = i == 0 && j == 0 ? 0.0 : inf;
            if (i > 0 && j > 0) {
                before = std::min(before, total[(i - 1) * n + j - 1]);
            }
            if (i > 0) {
                before = std::min(before, total[(i - 1) * n + j]);
            }
            if (j > 0) {
                before = std::min(before, total[i * n + j - 1]);
            }
            total[i * n + j] = cost + before;
        }
    }
    std::vector<std::pair<std::size_t, std::size_t>> path{{n - 1, n - 1}};
    while (path.back() != std::pair<std::size_t, std::size_t>{0, 0}) {
        // À coût égal, la diagonale : les deux côtés avancent ensemble.
        auto [i, j] = path.back();
        const double both = i > 0 && j > 0 ? total[(i - 1) * n + j - 1] : inf;
        const double onlyA = i > 0 ? total[(i - 1) * n + j] : inf;
        const double onlyB = j > 0 ? total[i * n + j - 1] : inf;
        if (both <= onlyA && both <= onlyB) {
            path.emplace_back(i - 1, j - 1);
        } else if (onlyA <= onlyB) {
            path.emplace_back(i - 1, j);
        } else {
            path.emplace_back(i, j - 1);
        }
    }
    std::reverse(path.begin(), path.end());
    out.score = total.back() / static_cast<double>(path.size());
    for (const auto& [i, j] : path) {
        const double ta = (1.0 - kShear) * at(i) + kShear * at(j);
        const double tb = (1.0 - kShear) * at(j) + kShear * at(i);
        Rung r{ta * lengthA, tb * lengthB, {}, {}, false};
        r.a = ring.at(start + r.sa);
        r.b = ring.at(start - r.sb);
        r.inside = visible(ring, r.a, r.b);
        out.rungs.push_back(r);
    }
    return out;
}

// Sommets du tracé simplifié (Douglas-Peucker) de la correspondance : là où elle change d'allure.
std::vector<std::size_t> bends(const std::vector<Rung>& r, double tolerance) {
    std::vector<char> keep(r.size(), 0);
    keep.front() = 1;
    keep.back() = 1;
    std::vector<Pair> todo{{0, r.size() - 1}};
    while (!todo.empty()) {
        const auto [lo, hi] = todo.back();
        todo.pop_back();
        const double dx = r[hi].sa - r[lo].sa;
        const double dy = r[hi].sb - r[lo].sb;
        const double len = std::max(std::hypot(dx, dy), 1.0);
        double worst = tolerance;
        std::size_t at = lo;
        for (std::size_t k = lo + 1; k < hi; ++k) {
            const double d = std::abs((r[k].sa - r[lo].sa) * dy - (r[k].sb - r[lo].sb) * dx) / len;
            if (d > worst) {
                worst = d;
                at = k;
            }
        }
        if (at != lo) {
            keep[at] = 1;
            todo.emplace_back(lo, at);
            todo.emplace_back(at, hi);
        }
    }
    std::vector<std::size_t> out;
    for (std::size_t k = 0; k < r.size(); ++k) {
        if (keep[k] != 0) {
            out.push_back(k);
        }
    }
    return out;
}

// Couples de bouts prometteurs, du meilleur au moins bon, distincts entre eux.
std::vector<Pair> tip_candidates(const Ring& ring) {
    constexpr std::size_t n = kContourSamples;
    std::vector<Vec2um> pts;
    for (std::size_t i = 0; i < n; ++i) {
        pts.push_back(ring.at(ring.perimeter() * static_cast<double>(i) / static_cast<double>(n)));
    }
    std::vector<double> cost(n * n, 0.0);
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = i + 1; j < n; ++j) {
            const double c = length_um(pts[i], pts[j]) *
                             (inside_or_on(ring, pts[i], pts[j]) ? 1.0 : kOutsideFactor);
            cost[i * n + j] = c;
            cost[j * n + i] = c;
        }
    }
    std::vector<std::tuple<double, std::size_t, std::size_t>> all; // coût, départ, échantillons A
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = i + n / 8; j < n && j - i <= n - n / 8; ++j) {
            const double la = static_cast<double>(j - i);
            const double lb = static_cast<double>(n) - la;
            double sum = 0.0;
            for (std::size_t k = 1; k < kProbes; ++k) {
                const double t = static_cast<double>(k) / static_cast<double>(kProbes);
                const auto a = (i + static_cast<std::size_t>(std::lround(t * la))) % n;
                const auto b = (i + n - static_cast<std::size_t>(std::lround(t * lb))) % n;
                sum += cost[a * n + b];
            }
            all.emplace_back(sum, i, j - i);
        }
    }
    // total-order-ok: (cout, depart, longueur) unique par couple
    std::sort(all.begin(), all.end());
    std::vector<Pair> kept;
    for (const auto& [score, i, la] : all) {
        const bool close = std::any_of(kept.begin(), kept.end(), [&](const Pair& k) {
            const std::size_t gap = i > k.first ? i - k.first : k.first - i;
            const std::size_t len = la > k.second ? la - k.second : k.second - la;
            return std::min(gap, n - gap) + len <= 5;
        });
        if (!close) {
            kept.emplace_back(i, la);
        }
        if (kept.size() == kCandidates) {
            break;
        }
    }
    return kept;
}

bool crosses(const SkeletonSatinCrossing& p, const SkeletonSatinCrossing& q) {
    const auto side = [](Vec2um a, Vec2um b, Vec2um c) {
        return (static_cast<double>(b.x.value) - a.x.value) *
                   (static_cast<double>(c.y.value) - a.y.value) -
               (static_cast<double>(b.y.value) - a.y.value) *
                   (static_cast<double>(c.x.value) - a.x.value);
    };
    return side(p.a, p.b, q.a) * side(p.a, p.b, q.b) < 0.0 &&
           side(q.a, q.b, p.a) * side(q.a, q.b, p.b) < 0.0;
}

// Correspondance étalée : moyenne glissante des deux abscisses sur `window` parcourus de part et
// d'autre (bouts tenus). Reste monotone.
Pairing smoothed(const Ring& ring, Pairing p, double window) {
    const std::size_t n = p.rungs.size();
    if (window <= 0.0 || n < 3) {
        return p;
    }
    const std::vector<Rung> from = p.rungs;
    std::size_t lo = 0;
    std::size_t hi = 0;
    const auto along = [&](std::size_t k) { return 0.5 * (from[k].sa + from[k].sb); };
    for (std::size_t k = 0; k < n; ++k) {
        // Fenêtre symétrique, réduite près des bouts : ils ne bougent pas.
        const double half = std::min({window, along(k) - along(0), along(n - 1) - along(k)});
        while (along(lo) < along(k) - half) {
            ++lo;
        }
        hi = std::max(hi, k);
        while (hi + 1 < n && along(hi + 1) <= along(k) + half) {
            ++hi;
        }
        double sa = 0.0;
        double sb = 0.0;
        for (std::size_t q = lo; q <= hi; ++q) {
            sa += from[q].sa;
            sb += from[q].sb;
        }
        Rung& r = p.rungs[k];
        r.sa = sa / static_cast<double>(hi - lo + 1);
        r.sb = sb / static_cast<double>(hi - lo + 1);
    }
    for (std::size_t k = 0; k < n; ++k) {
        Rung& r = p.rungs[k];
        if (k > 0) { // arrondis : jamais de recul
            r.sa = std::max(r.sa, p.rungs[k - 1].sa);
            r.sb = std::max(r.sb, p.rungs[k - 1].sb);
        }
        r.a = ring.at(p.start + r.sa);
        r.b = ring.at(p.start - r.sb);
        r.inside = visible(ring, r.a, r.b);
    }
    return p;
}

// Barreaux tirés d'une correspondance, et ce que vaut le satin obtenu (plus bas = mieux).
struct Attempt {
    std::vector<DirectionalBar> bars;
    double penalty{std::numeric_limits<double>::infinity()};
};

Attempt bars_along(const geometry::PathSet& region, const Ring& ring, const Pairing& pairing,
                   const SkeletonSatinParameters& params) {
    Attempt out;
    // Traversées utilisables : hors des bouts, dans la forme, assez longues.
    const double lengthB = ring.perimeter() - pairing.length_a;
    const double minWidth = std::max(100.0, static_cast<double>(params.min_thread_length.value));
    std::vector<Rung> usable;
    std::size_t core = 0;
    for (const Rung& r : pairing.rungs) {
        if (std::min(r.sa, r.sb) < minWidth ||
            std::min(pairing.length_a - r.sa, lengthB - r.sb) < minWidth) {
            continue;
        }
        ++core;
        if (r.inside && length_um(r.a, r.b) >= minWidth) {
            usable.push_back(r);
        }
    }
    if (usable.size() < 4 ||
        static_cast<double>(core - usable.size()) > kMaxOutsideShare * static_cast<double>(core)) {
        return out;
    }
    // Barreaux aux changements d'allure de la correspondance ; tracé plus lâche s'il y en a trop.
    std::vector<std::size_t> chosen;
    for (double tolerance = kFollowUm; chosen.empty() || chosen.size() > kMaxPairedBars / 2;
         tolerance *= 1.5) {
        chosen = bends(usable, tolerance);
    }
    const auto as_bars = [&](const std::vector<std::size_t>& picks) {
        std::vector<DirectionalBar> bars;
        for (const std::size_t k : picks) {
            bars.push_back({usable[k].a, usable[k].b, false});
        }
        return bars;
    };

    // Affinage : là où le satin obtenu sort de la forme ou se croise, la traversée appariée la
    // plus proche devient un barreau de plus. Un ajout n'est gardé que s'il réduit les défauts.
    SkeletonSatinParameters engine = params;
    engine.strategy = SatinStrategy::Directional;
    engine.guides.clear();
    engine.measure_coverage = false;
    const auto faults = [&](const std::vector<std::size_t>& picks) {
        std::vector<Vec2um> where;
        engine.bars = as_bars(picks);
        const auto result = generate_directional_satin(region, engine);
        if (!result || result->columns.empty()) {
            return std::optional<std::vector<Vec2um>>{};
        }
        const auto& c = result->columns.front().crossings;
        for (std::size_t k = 0; k < c.size(); ++k) {
            if (!visible(ring, c[k].a, c[k].b) || (k > 0 && crosses(c[k - 1], c[k]))) {
                where.push_back(Vec2um{Micrometers{(c[k].a.x.value + c[k].b.x.value) / 2},
                                       Micrometers{(c[k].a.y.value + c[k].b.y.value) / 2}});
            }
        }
        return std::optional{std::move(where)};
    };
    auto current = faults(chosen);
    if (!current) {
        return out;
    }
    for (int pass = 0; pass < kRefinePasses && !current->empty(); ++pass) {
        bool improved = false;
        // Un essai par défaut, du milieu de la série vers ses bords : le pire est au centre.
        for (std::size_t k = 0; k < current->size() && !improved; ++k) {
            const std::size_t half = current->size() / 2;
            const std::size_t index =
                (half + (k % 2 == 0 ? k / 2 : current->size() - (k + 1) / 2)) % current->size();
            const Vec2um at = (*current)[index];
            std::optional<std::size_t> add;
            double nearest = std::numeric_limits<double>::infinity();
            for (std::size_t u = 0; u < usable.size(); ++u) {
                const double x =
                    (static_cast<double>(usable[u].a.x.value) + usable[u].b.x.value) / 2.0;
                const double y =
                    (static_cast<double>(usable[u].a.y.value) + usable[u].b.y.value) / 2.0;
                const double d = std::hypot(x - at.x.value, y - at.y.value);
                if (d < nearest && !std::binary_search(chosen.begin(), chosen.end(), u)) {
                    nearest = d;
                    add = u;
                }
            }
            if (!add || chosen.size() >= kMaxPairedBars) {
                continue;
            }
            auto trial = chosen;
            trial.insert(std::upper_bound(trial.begin(), trial.end(), *add), *add);
            auto after = faults(trial);
            if (after && after->size() < current->size()) {
                chosen = std::move(trial);
                current = std::move(after);
                improved = true;
            }
        }
        if (!improved) {
            break;
        }
    }
    engine.bars = as_bars(chosen);
    if (const auto sewn = generate_directional_satin(region, engine)) {
        const SatinMetrics m = measure_result(*sewn);
        out.penalty = 2.0 * m.crossing_pairs + 100.0 * m.pinched_ratio + 100.0 * m.slant_ratio +
                      2.0 * static_cast<double>(current->size());
        out.bars = engine.bars;
    }
    return out;
}

} // namespace

std::vector<DirectionalBar> pair_edges(const geometry::PathSet& curved,
                                       const SkeletonSatinParameters& params) {
    if (!curved.holes.empty()) {
        return {};
    }
    const geometry::PathSet region = geometry::flatten_to_polygon(curved, Micrometers{50});
    const auto ring = make_ring(region.outer);
    if (!ring || ring->perimeter() < kMinPerimeterUm) {
        return {};
    }
    Pairing best;
    const double unit = ring->perimeter() / static_cast<double>(kContourSamples);
    for (const auto& [start, length] : tip_candidates(*ring)) {
        Pairing trial = pair_sides(*ring, static_cast<double>(start) * unit,
                                   static_cast<double>(length) * unit, kCoarseSamples);
        if (trial.score < best.score) {
            best = std::move(trial);
        }
    }
    if (best.rungs.empty()) {
        return {};
    }
    const Pairing fine = pair_sides(*ring, best.start, best.length_a, kFineSamples);
    // Un bord qui attend l'autre fait un éventail ; étaler l'attente l'adoucit, trop l'étaler
    // couche les fils. Le dosage dépend de la forme : le mieux noté est gardé.
    Attempt kept;
    for (const double window : kSmoothUm) {
        Attempt trial = bars_along(region, *ring, smoothed(*ring, fine, window), params);
        if (!trial.bars.empty() && trial.penalty < kept.penalty) {
            kept = std::move(trial);
        }
    }
    return kept.bars;
}

} // namespace openstitch::auto_satin
