// SPDX-License-Identifier: Apache-2.0
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <vector>

#include "openstitch/stitch_generation/tatami.hpp"

using namespace openstitch;

// L'index d'arêtes du tatami (bandes en y, rejets rapides) doit répondre exactement comme un
// parcours de toutes les arêtes : ce fichier refait le test sans index ni raccourci.
namespace {

struct P {
    double x;
    double y;
};
using Ring = std::vector<P>;

double dist2(P p, P c, P d) {
    const double dx = d.x - c.x;
    const double dy = d.y - c.y;
    const double len2 = dx * dx + dy * dy;
    double t = len2 < 1e-12 ? 0.0 : ((p.x - c.x) * dx + (p.y - c.y) * dy) / len2;
    t = std::clamp(t, 0.0, 1.0);
    const double fx = p.x - (c.x + t * dx);
    const double fy = p.y - (c.y + t * dy);
    return fx * fx + fy * fy;
}

template <typename F> void each_edge(const std::vector<Ring>& rings, F f) {
    for (std::size_t r = 0; r < rings.size(); ++r) {
        for (std::size_t k = 0; k < rings[r].size(); ++k) {
            f(rings[r][k], rings[r][(k + 1) % rings[r].size()], r);
        }
    }
}

bool inside(const std::vector<Ring>& rings, P p) {
    std::vector<char> odd(rings.size(), 0);
    bool on = false;
    each_edge(rings, [&](P b, P a, std::size_t r) {
        on = on || dist2(p, b, a) < 1e-4;
        if (((a.y > p.y) != (b.y > p.y)) && (p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x)) {
            odd[r] = static_cast<char>(!odd[r]);
        }
    });
    return on ||
           (odd[0] != 0 && std::none_of(odd.begin() + 1, odd.end(), [](char c) { return c; }));
}

bool stays_inside(const std::vector<Ring>& rings, P a, P b, double tol) {
    const double abx = b.x - a.x;
    const double aby = b.y - a.y;
    const double len = std::sqrt(abx * abx + aby * aby);
    if (len < 1e-6) {
        return inside(rings, a);
    }
    std::vector<double> ts{0.0, 1.0};
    each_edge(rings, [&](P c, P d, std::size_t) {
        const double dcx = d.x - c.x;
        const double dcy = d.y - c.y;
        const double denom = abx * dcy - aby * dcx;
        if (std::abs(denom) < 1e-9 * len * std::sqrt(dcx * dcx + dcy * dcy)) {
            return;
        }
        const double t = ((c.x - a.x) * dcy - (c.y - a.y) * dcx) / denom;
        const double s = ((c.x - a.x) * aby - (c.y - a.y) * abx) / denom;
        if (t > 1e-9 && t < 1.0 - 1e-9 && s >= -1e-9 && s <= 1.0 + 1e-9) {
            ts.push_back(t);
        }
    });
    std::sort(ts.begin(), ts.end());
    const auto near = [&](double t) {
        bool found = false;
        each_edge(rings, [&](P c, P d, std::size_t) {
            found = found || dist2({a.x + abx * t, a.y + aby * t}, c, d) <= tol * tol;
        });
        return found;
    };
    for (std::size_t i = 0; i + 1 < ts.size(); ++i) {
        const double tm = (ts[i] + ts[i + 1]) / 2.0;
        if (inside(rings, {a.x + abx * tm, a.y + aby * tm})) {
            continue;
        }
        if (tol <= 0.0) {
            return false;
        }
        for (const double f : {0.25, 0.5, 0.75}) {
            if (!near(ts[i] + (ts[i + 1] - ts[i]) * f)) {
                return false;
            }
        }
    }
    return true;
}

Vec2um um(double x, double y) {
    return {Micrometers{static_cast<std::int32_t>(std::lround(x))},
            Micrometers{static_cast<std::int32_t>(std::lround(y))}};
}

// Contour en étoile bruité ; `step` arrondit les sommets pour obtenir des arêtes horizontales,
// verticales et des sommets alignés avec les segments testés.
geometry::Path noisy_ring(std::mt19937& rng, double cx, double cy, double radius, int n,
                          double noise, double step) {
    geometry::Path path;
    path.closed = true;
    for (int i = 0; i < n; ++i) {
        const double angle = 2.0 * 3.14159265358979 * i / n;
        const double r = radius * (1.0 - noise * (static_cast<double>(rng() % 1000) / 1000.0));
        geometry::PathNode node;
        node.pos = um(std::round((cx + r * std::cos(angle)) / step) * step,
                      std::round((cy + r * std::sin(angle)) / step) * step);
        path.nodes.push_back(node);
    }
    return path;
}

} // namespace

TEST_CASE("RegionSegmentTester answers like an exhaustive scan of every edge") {
    std::mt19937 rng(20261223);
    std::size_t differences = 0;
    std::size_t kept = 0;
    std::size_t total = 0;
    for (const int n : {3, 12, 90, 700}) {
        for (const double step : {1.0, 500.0}) {
            geometry::PathSet region;
            region.outer = noisy_ring(rng, 0, 0, 20000, n, 0.35, step);
            region.holes.push_back(
                noisy_ring(rng, 4000, 3000, 2500, std::max(4, n / 4), 0.3, step));
            region.holes.push_back(
                noisy_ring(rng, -5000, -2000, 3000, std::max(4, n / 3), 0.3, step));
            std::vector<Ring> rings;
            const auto add = [&rings](const geometry::Path& path) {
                Ring ring;
                for (const auto& node : path.nodes) {
                    ring.push_back({static_cast<double>(node.pos.x.value),
                                    static_cast<double>(node.pos.y.value)});
                }
                rings.push_back(std::move(ring));
            };
            add(region.outer);
            add(region.holes[0]);
            add(region.holes[1]);
            const stitch_generation::RegionSegmentTester tester(region);
            const auto coord = [&](int range) {
                const double v =
                    static_cast<double>(rng() % static_cast<unsigned>(2 * range)) - range;
                return std::round(v / step) * step;
            };
            for (int i = 0; i < 1500; ++i) {
                P a{coord(21000), coord(21000)};
                if (i % 5 == 0) { // départ exactement sur un sommet
                    const Ring& ring = rings[rng() % rings.size()];
                    a = ring[rng() % ring.size()];
                }
                const int reach = i % 3 == 0 ? 21000 : 1500;
                P b{a.x + coord(reach), a.y + coord(reach)};
                if (i % 7 == 0) {
                    b.y = a.y;
                } else if (i % 11 == 0) {
                    b.x = a.x;
                } else if (i % 97 == 0) {
                    b = a;
                }
                for (const double tol : {0.0, 150.0}) {
                    const bool got = tester.stays_inside(
                        um(a.x, a.y), um(b.x, b.y), Micrometers{static_cast<std::int32_t>(tol)});
                    differences += got != stays_inside(rings, a, b, tol) ? 1 : 0;
                    kept += got ? 1 : 0;
                    ++total;
                }
            }
        }
    }
    CHECK(differences == 0);
    CHECK(total == 24000);
    CHECK(kept > total / 10); // les deux réponses sont bien exercées
    CHECK(kept < total * 9 / 10);
}
