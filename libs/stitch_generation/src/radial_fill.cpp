// SPDX-License-Identifier: Apache-2.0
#include "openstitch/stitch_generation/radial_fill.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <utility>
#include <vector>

#include "fill_geometry.hpp"
#include "pull_grow.hpp"

namespace openstitch::stitch_generation {

namespace {

constexpr int kMaxLevelBits = 15; // au plus 32 768 rayons
constexpr double kMinSegmentUm = 200.0;
constexpr double kMaxBridgeUm = 5'000.0;         // liaison cousue entre deux bandes, au plus
constexpr std::size_t kMaxOrderedStrips = 4'000; // au-delà : bandes dans l'ordre du balayage

// Portion d'un rayon : distances au centre [s0 ; s1] le long de la direction `dir`.
struct RayRun {
    detail::P2 dir;
    double s0;
    double s1;
};

// Bande : portions de rayons successifs qui se recouvrent radialement, c'est-à-dire un bras de
// la forme balayé rayon après rayon. Elle est cousue d'un seul tenant, en aller-retour.
struct Strip {
    std::vector<std::size_t> runs; // indices des portions, dans l'ordre angulaire
    bool open = true;
};

} // namespace

std::vector<FillStitch> fill_radial(const geometry::PathSet& region,
                                    const document::RadialFillParams& params) {
    using namespace detail;
    const double spacing = std::clamp(double(params.row_spacing.value), 100.0, 10'000.0);
    const double maxLen = std::clamp(double(params.stitch_length.value), 1'000.0, 7'000.0);
    const double minLen = std::clamp(double(params.min_length.value), 0.0, maxLen);

    const Polar frame = polar_frame(region, params.center);
    if (frame.radius <= 1.0 || region.outer.nodes.size() < 3) {
        return {};
    }
    constexpr double kTwoPi = 2.0 * std::numbers::pi;
    // N = 2^m rayons : l'écart d'arc à la périphérie est <= spacing.
    const double wanted = std::ceil(kTwoPi * frame.radius / spacing);
    int m = 2;
    while (m < kMaxLevelBits && double(std::uint32_t{1} << m) < wanted) {
        ++m;
    }
    const std::uint32_t total = std::uint32_t{1} << m;

    // HP-STI-033 : chaque rayon est prolonge de pull au-dela du contour (dans l'axe du rayon).
    const double pull = double(clamp_pull(params.pull_compensation));
    const geometry::PathSet linkRegion = grown_for_pull(region, params.pull_compensation);

    // 1. Balayage angulaire. Chaque portion de rayon prolonge la bande ouverte qu'elle recouvre
    //    le plus (radialement). Une bande que le rayon traverse sans la prolonger est close (le
    //    bras s'arrête, ou rejoint une autre bande) ; une portion orpheline ouvre une bande.
    //    Forme étoilée par rapport au centre : une seule bande, l'ordre historique des rayons.
    std::vector<RayRun> all;
    std::vector<Strip> strips;
    std::vector<std::size_t> open; // bandes ouvertes
    struct Pair {
        double overlap;
        std::size_t strip;
        std::size_t run;
    };
    std::vector<Pair> pairs;
    std::vector<std::pair<std::size_t, std::size_t>> chosen; // (bande, portion)
    for (std::uint32_t i = 0; i < total; ++i) {
        // Niveau du rayon : 0 pour i = 0, sinon m - ctz(i) (les rayons de niveau c sont au nombre
        // de 2^c, d'écart angulaire 2π/2^c). Le niveau c démarre au rayon où l'écart de la
        // famille des niveaux <= c atteint `spacing` : 2^(c-1)·spacing / 2π.
        const int level = i == 0 ? 0 : m - std::countr_zero(i);
        const double startRadius =
            level == 0 ? 0.0 : spacing * double(std::uint32_t{1} << (level - 1)) / kTwoPi;
        if (startRadius >= frame.radius) {
            continue;
        }
        const double angle = kTwoPi * double(i) / double(total);
        const P2 dir{std::cos(angle), std::sin(angle)};
        const P2 far{frame.center.x + dir.x * frame.radius, frame.center.y + dir.y * frame.radius};
        const std::size_t first = all.size();
        for (const auto& [t0, t1] : inside_intervals(region, frame.center, far)) {
            // Pas de prolongement du cote du centre (t0 = 0) ni au rayon de depart du niveau.
            const double rawS0 = t0 * frame.radius - (t0 > 0.0 ? pull : 0.0);
            const double s0 = std::max(rawS0, startRadius);
            const double s1 = t1 * frame.radius + (t1 < 1.0 ? pull : 0.0);
            if (s1 - s0 >= kMinSegmentUm) {
                all.push_back({dir, s0, s1});
            }
        }
        pairs.clear();
        for (const std::size_t s : open) {
            const RayRun& last = all[strips[s].runs.back()];
            for (std::size_t r = first; r < all.size(); ++r) {
                const double overlap = std::min(last.s1, all[r].s1) - std::max(last.s0, all[r].s0);
                if (overlap > 0.0) {
                    pairs.push_back({overlap, s, r});
                }
            }
        }
        // total-order-ok: cle (recouvrement, bande, portion), bande et portion uniques
        std::sort(pairs.begin(), pairs.end(), [](const Pair& a, const Pair& b) {
            if (a.overlap != b.overlap) {
                return a.overlap > b.overlap;
            }
            return a.strip != b.strip ? a.strip < b.strip : a.run < b.run;
        });
        std::vector<bool> runTaken(all.size() - first, false);
        chosen.clear();
        for (const Pair& p : pairs) {
            const bool stripTaken = std::any_of(chosen.begin(), chosen.end(),
                                                [&](const auto& c) { return c.first == p.strip; });
            if (!stripTaken && !runTaken[p.run - first]) {
                runTaken[p.run - first] = true;
                chosen.emplace_back(p.strip, p.run);
            }
        }
        for (const std::size_t s : open) {
            const bool extended = std::any_of(chosen.begin(), chosen.end(),
                                              [&](const auto& c) { return c.first == s; });
            // Le rayon passe par la dernière portion de la bande sans la prolonger : close.
            if (!extended && all[strips[s].runs.back()].s1 > startRadius) {
                strips[s].open = false;
            }
        }
        for (const auto& [s, r] : chosen) {
            strips[s].runs.push_back(r);
        }
        std::erase_if(open, [&](std::size_t s) { return !strips[s].open; });
        for (std::size_t r = first; r < all.size(); ++r) {
            if (!runTaken[r - first]) {
                open.push_back(strips.size());
                strips.push_back({{r}, true});
            }
        }
    }
    if (strips.empty()) {
        return {};
    }

    // 2. Couture des bandes, chacune d'un seul tenant en aller-retour. Départ au centre (première
    //    bande, premier rayon vers l'extérieur), puis la bande dont un départ possible (sens de
    //    parcours des rayons, sens du premier rayon) est le plus proche de l'aiguille. Entre deux
    //    bandes, une liaison courte est cousue si elle reste dans la région ; sinon c'est un saut,
    //    que le linker de génération cache ou coupe.
    const auto at = [&](const RayRun& r, double s) {
        return P2{frame.center.x + r.dir.x * s, frame.center.y + r.dir.y * s};
    };
    const auto run_of = [&](const Strip& st, bool reversed, std::size_t k) -> const RayRun& {
        return all[st.runs[reversed ? st.runs.size() - 1 - k : k]];
    };
    const auto start_of = [&](const Strip& st, bool reversed, bool outward) {
        const RayRun& r = run_of(st, reversed, 0);
        return at(r, outward ? r.s0 : r.s1);
    };
    const double bridge = std::min(kMaxBridgeUm, 2.0 * maxLen);
    FillEmitter emit(linkRegion, maxLen, minLen);
    const RegionSegmentTester tester(linkRegion);
    std::vector<bool> done(strips.size(), false);
    P2 cur{};
    // Rejoint le départ d'une portion. Liaison courte cousue avec la même tolérance de bord
    // (25 µm) que le routeur de la spirale : entre deux rayons voisins, la corde d'un bord
    // concave déborde à peine et ne doit pas devenir un saut. Au-delà, l'émetteur décide
    // (liaison strictement intérieure, sinon saut).
    const auto reach = [&](P2 p) {
        if (!emit.empty() && std::hypot(p.x - cur.x, p.y - cur.y) <= bridge &&
            tester.stays_inside(to_um(cur), to_um(p), Micrometers{25})) {
            emit.line_to(p);
        } else {
            emit.start_at(p);
        }
    };
    // Départ candidat : bande, variante (bit 1 : bande parcourue à rebours ; bit 0 : premier
    // rayon vers le centre), distance² à l'aiguille.
    struct Cand {
        double d2;
        std::size_t strip;
        int variant;
    };
    const auto before = [](const Cand& a, const Cand& b) {
        if (a.d2 != b.d2) {
            return a.d2 < b.d2;
        }
        return a.strip != b.strip ? a.strip < b.strip : a.variant < b.variant;
    };
    std::vector<Cand> close;
    std::size_t next = 0;
    bool reversed = false;
    bool outward = true;
    for (std::size_t count = 0; count < strips.size(); ++count) {
        if (count > 0) {
            // Départ joignable par une liaison intérieure courte d'abord (cousue, ni saut ni
            // coupe), sinon le plus proche ; départage par (distance², bande, variante).
            Cand pick{std::numeric_limits<double>::infinity(), 0, 0};
            close.clear();
            for (std::size_t s = 0; s < strips.size(); ++s) {
                if (done[s]) {
                    continue;
                }
                for (int v = 0; v != 4; ++v) {
                    const P2 p = start_of(strips[s], (v & 2) != 0, (v & 1) == 0);
                    const Cand c{(p.x - cur.x) * (p.x - cur.x) + (p.y - cur.y) * (p.y - cur.y), s,
                                 v};
                    if (before(c, pick)) {
                        pick = c;
                    }
                    if (c.d2 <= bridge * bridge) {
                        close.push_back(c);
                    }
                }
                if (strips.size() > kMaxOrderedStrips) {
                    break; // garde-fou : ordre du balayage, seul le sens est choisi
                }
            }
            // total-order-ok: cle (distance2, bande, variante) unique
            std::sort(close.begin(), close.end(), before);
            for (const Cand& c : close) {
                const P2 p = start_of(strips[c.strip], (c.variant & 2) != 0, (c.variant & 1) == 0);
                if (tester.stays_inside(to_um(cur), to_um(p), Micrometers{25})) {
                    pick = c;
                    break;
                }
            }
            next = pick.strip;
            reversed = (pick.variant & 2) != 0;
            outward = (pick.variant & 1) == 0;
            const P2 from = start_of(strips[next], reversed, outward);
            if (std::hypot(from.x - cur.x, from.y - cur.y) > bridge) {
                emit.jump_to(from);
            }
        }
        const Strip& st = strips[next];
        for (std::size_t k = 0; k < st.runs.size(); ++k) {
            const RayRun& r = run_of(st, reversed, k);
            reach(at(r, outward ? r.s0 : r.s1));
            cur = at(r, outward ? r.s1 : r.s0);
            emit.line_to(cur);
            outward = !outward;
        }
        done[next] = true;
    }
    return route_parts(linkRegion, maxLen, emit.take(), kStripBridgeUm);
}

} // namespace openstitch::stitch_generation
