// SPDX-License-Identifier: Apache-2.0
#include "openstitch/stitch_generation/spiral_fill.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <utility>
#include <vector>

#include "fill_geometry.hpp"
#include "pull_grow.hpp"

namespace openstitch::stitch_generation {

namespace {

constexpr double kMaxStepRad = 0.35;
constexpr std::size_t kMaxSamples = 3'000'000; // garde-fou (région démesurée, espacement mini)
constexpr double kMinSegmentUm = 100.0;

// Garde-fou seulement : le routage indexé en grille reste quasi linéaire bien au-delà.
constexpr std::size_t kMaxRoutedRuns = 1'000'000;
constexpr double kMaxBridgeUm = 5'000.0; // Limiter les traversées cousues, surtout sur tissu fin.

using FillStitches = std::vector<FillStitch>;

} // namespace

namespace detail {

FillStitches route_parts(const geometry::PathSet& region, double maxLen, FillStitches raw) {
    struct Run {
        std::size_t begin;
        std::size_t end; // exclusif
    };
    std::vector<Run> runs;
    for (std::size_t i = 0; i < raw.size(); ++i) {
        if (i == 0 || raw[i].jump) {
            runs.push_back({i, i + 1});
        } else {
            runs.back().end = i + 1;
        }
    }
    // Une spirale convexe est déjà continue ; pas de bruit.
    if (runs.size() < 4 || runs.size() > kMaxRoutedRuns) {
        return raw;
    }

    // Choix glouton : la portion la plus proche dont la liaison reste dans la région (à moins
    // de `bridge`), sinon la plus proche tout court (saut). Départage total par (distance², rang
    // de portion, sens) : même ordre que l'ancien balayage quadratique, donc même résultat ;
    // l'index en grille des extrémités le rend quasi linéaire (formes à milliers de fragments :
    // grands remplissages radiaux ou en spirale sur une forme à bras).
    struct Choice {
        double distance2 = std::numeric_limits<double>::infinity();
        std::size_t run = 0;
        bool reverse = false;
        bool found = false;
    };
    const auto before = [](const Choice& a, const Choice& b) {
        if (a.distance2 != b.distance2) {
            return a.distance2 < b.distance2;
        }
        if (a.run != b.run) {
            return a.run < b.run;
        }
        return !a.reverse && b.reverse;
    };
    const auto distance2 = [](Vec2um a, Vec2um b) {
        const double dx = double(a.x.value) - double(b.x.value);
        const double dy = double(a.y.value) - double(b.y.value);
        return dx * dx + dy * dy;
    };
    const auto point = [](Vec2um v) { return detail::P2{double(v.x.value), double(v.y.value)}; };
    const double bridge = std::min(kMaxBridgeUm, 2.0 * maxLen);
    const double bridge2 = bridge * bridge;
    const RegionSegmentTester tester(region);
    detail::FillEmitter output(region, maxLen, 0.0);
    std::vector<bool> used(runs.size(), false);

    // Extrémité `2·j + sens` : début (sens 0) ou fin (sens 1, portion parcourue à l'envers).
    const auto end_pos = [&](std::size_t e) {
        const Run& r = runs[e / 2];
        return raw[e % 2 == 0 ? r.begin : r.end - 1].pos;
    };
    std::int64_t x0 = std::numeric_limits<std::int64_t>::max();
    std::int64_t y0 = x0;
    std::int64_t x1 = std::numeric_limits<std::int64_t>::min();
    std::int64_t y1 = x1;
    for (std::size_t e = 2; e < 2 * runs.size(); ++e) {
        const Vec2um p = end_pos(e);
        x0 = std::min<std::int64_t>(x0, p.x.value);
        y0 = std::min<std::int64_t>(y0, p.y.value);
        x1 = std::max<std::int64_t>(x1, p.x.value);
        y1 = std::max<std::int64_t>(y1, p.y.value);
    }
    double cell = std::max(250.0, 0.5 * bridge);
    while ((double(x1 - x0) / cell + 1.0) * (double(y1 - y0) / cell + 1.0) > 4.0e6) {
        cell *= 2.0;
    }
    // Cellule d'une coordonnée, bornée à la grille (la position courante peut en sortir).
    const auto cell_of = [&](std::int64_t v, std::int64_t origin, std::int64_t size) {
        const auto c = static_cast<std::int64_t>(std::floor(double(v - origin) / cell));
        return std::clamp<std::int64_t>(c, -1, size);
    };
    const std::int64_t gw = static_cast<std::int64_t>(std::floor(double(x1 - x0) / cell)) + 1;
    const std::int64_t gh = static_cast<std::int64_t>(std::floor(double(y1 - y0) / cell)) + 1;
    std::vector<std::vector<std::uint32_t>> grid(static_cast<std::size_t>(gw * gh));
    for (std::size_t e = 2; e < 2 * runs.size(); ++e) {
        const Vec2um p = end_pos(e);
        const std::int64_t gx = cell_of(p.x.value, x0, gw);
        const std::int64_t gy = cell_of(p.y.value, y0, gh);
        grid[static_cast<std::size_t>(gy * gw + gx)].push_back(static_cast<std::uint32_t>(e));
    }
    // Visite les extrémités libres des cellules à distance de Tchebychev `k` de (cx, cy) ; les
    // extrémités des portions déjà cousues sont retirées au passage.
    const auto visit_ring = [&](std::int64_t cx, std::int64_t cy, std::int64_t k, auto&& f) {
        for (std::int64_t gy = cy - k; gy <= cy + k; ++gy) {
            if (gy < 0 || gy >= gh) {
                continue;
            }
            const bool edgeRow = gy == cy - k || gy == cy + k;
            const std::int64_t stride = edgeRow || k == 0 ? 1 : 2 * k;
            for (std::int64_t gx = cx - k; gx <= cx + k; gx += stride) {
                if (gx < 0 || gx >= gw) {
                    continue;
                }
                auto& bucket = grid[static_cast<std::size_t>(gy * gw + gx)];
                std::erase_if(bucket, [&](std::uint32_t e) { return used[e / 2]; });
                for (const std::uint32_t e : bucket) {
                    f(e);
                }
            }
        }
    };
    const auto bridgeRings = static_cast<std::int64_t>(std::ceil(bridge / cell));
    const std::int64_t maxRings = std::max(gw, gh) + 2;
    std::vector<Choice> close;

    const auto append = [&](const Run& run, bool reversed, bool jump) {
        const std::size_t start = reversed ? run.end - 1 : run.begin;
        if (jump) {
            output.jump_to(point(raw[start].pos));
        } else if (output.empty()) {
            output.start_at(point(raw[start].pos));
        } else {
            // Déjà validé avec tolérance de frontière de 25 µm : le linker
            // générique (strict) rejetterait à tort un rognage arrondi au bord.
            output.line_to(point(raw[start].pos));
        }
        if (reversed) {
            for (std::size_t i = run.end - 1; i-- > run.begin;) {
                output.line_to(point(raw[i].pos));
            }
        } else {
            for (std::size_t i = run.begin + 1; i < run.end; ++i) {
                output.line_to(point(raw[i].pos));
            }
        }
    };

    // Conserver le départ au centre : seules les portions suivantes sont réordonnées.
    append(runs.front(), false, false);
    used.front() = true;
    Vec2um current = raw[runs.front().end - 1].pos;

    for (std::size_t remaining = 1; remaining < runs.size(); ++remaining) {
        Choice nearest;
        Choice inside;
        const std::int64_t cx = cell_of(current.x.value, x0, gw);
        const std::int64_t cy = cell_of(current.y.value, y0, gh);
        const auto consider = [&](std::uint32_t e) {
            const Choice c{distance2(current, end_pos(e)), e / 2, e % 2 == 1, true};
            if (!nearest.found || before(c, nearest)) {
                nearest = c;
            }
            if (c.distance2 <= bridge2) {
                close.push_back(c);
            }
        };
        // Candidats de proximité, testés dans l'ordre : la première liaison intérieure gagne.
        close.clear();
        std::int64_t k = 0;
        for (; k <= bridgeRings; ++k) {
            visit_ring(cx, cy, k, consider);
        }
        // total-order-ok: cle (distance2, portion, sens) unique par extremite
        std::sort(close.begin(), close.end(), before);
        for (const Choice& c : close) {
            const Vec2um target = raw[c.reverse ? runs[c.run].end - 1 : runs[c.run].begin].pos;
            if (tester.stays_inside(current, target, Micrometers{25})) {
                inside = c;
                break;
            }
        }
        if (!inside.found) {
            // Plus proche tout court : anneau suivant tant qu'il peut contenir une extrémité
            // plus proche ou à égalité (une cellule de l'anneau k est à plus de (k-1)·cell).
            for (; k <= maxRings; ++k) {
                const double bound = double(k - 1) * cell;
                if (nearest.found && nearest.distance2 < bound * bound) {
                    break;
                }
                visit_ring(cx, cy, k, consider);
            }
        }
        const Choice best = inside.found ? inside : nearest;
        if (!best.found) {
            break;
        }
        append(runs[best.run], best.reverse, !inside.found);
        used[best.run] = true;
        current = raw[best.reverse ? runs[best.run].begin : runs[best.run].end - 1].pos;
    }

    std::vector<FillStitch> routed = output.take();
    const auto jumps = [](const std::vector<FillStitch>& stitches) {
        return std::count_if(stitches.begin(), stitches.end(),
                             [](const FillStitch& s) { return s.jump; });
    };
    // Ne jamais dégrader un motif dont le parcours initial serait déjà meilleur.
    return jumps(routed) < jumps(raw) ? std::move(routed) : std::move(raw);
}

} // namespace detail

std::vector<FillStitch> fill_spiral(const geometry::PathSet& baseRegion,
                                    const document::SpiralFillParams& params) {
    using namespace detail;
    // HP-STI-033 : le contour est agrandi de pull_compensation (0 = region inchangee).
    const geometry::PathSet region = grown_for_pull(baseRegion, params.pull_compensation);
    const double spacing = std::clamp(double(params.row_spacing.value), 100.0, 10'000.0);
    const double maxLen = std::clamp(double(params.stitch_length.value), 1'000.0, 7'000.0);
    const double minLen = std::clamp(double(params.min_length.value), 0.0, maxLen);

    const Polar frame = polar_frame(region, params.center);
    if (frame.radius <= 1.0 || region.outer.nodes.size() < 3) {
        return {};
    }
    constexpr double kTwoPi = 2.0 * std::numbers::pi;
    const double b = spacing / kTwoPi; // r = b·θ
    const double dir = params.clockwise ? -1.0 : 1.0;
    const auto at = [&](double theta) {
        const double r = b * theta;
        return P2{frame.center.x + r * std::cos(dir * theta),
                  frame.center.y + r * std::sin(dir * theta)};
    };

    FillEmitter emit(region, maxLen, 0.0);
    double theta = 0.0;
    P2 prev = at(0.0);
    P2 lastSewn = prev; // dernier point émis le long de la spirale (pour `min_length`)
    bool open = false;  // la corde précédente se terminait dans la région (pas de rupture)
    std::size_t samples = 0;
    while (b * theta <= frame.radius && samples++ < kMaxSamples) {
        const double r = b * theta;
        const double step = std::min(maxLen / std::hypot(std::max(r, b), b), kMaxStepRad);
        const double nextTheta = theta + step;
        P2 next = at(nextTheta);
        const bool last = b * nextTheta > frame.radius;
        // Points trop proches du dernier point cousu : la corde est repoussée (sauf dernier).
        if (!last && std::hypot(next.x - lastSewn.x, next.y - lastSewn.y) < minLen) {
            theta = nextTheta;
            continue;
        }
        const auto spans = inside_intervals(region, prev, next);
        if (spans.empty()) {
            open = false;
        }
        for (const auto& [t0, t1] : spans) {
            const P2 a = lerp(prev, next, t0);
            const P2 e = lerp(prev, next, t1);
            if (std::hypot(e.x - a.x, e.y - a.y) < kMinSegmentUm && !(open && t0 <= 1e-9)) {
                open = false; // éclat trop court : ignoré
                continue;
            }
            if (!(open && t0 <= 1e-9)) {
                emit.start_at(a);
            }
            emit.line_to(e);
            open = t1 >= 1.0 - 1e-9;
        }
        lastSewn = next;
        prev = next;
        theta = nextTheta;
    }
    return route_parts(region, maxLen, emit.take());
}

} // namespace openstitch::stitch_generation
