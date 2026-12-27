// SPDX-License-Identifier: Apache-2.0
#include "openstitch/stitch_analysis/satin_visual.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

#include "openstitch/geometry/polyline.hpp"

namespace openstitch::stitch_analysis {
namespace {

constexpr double kThreadRadius = 0.2;  // mm, comme toutes les longueurs de ce fichier
constexpr double kBreakDeg = 25.0;     // cassure : plus de 25° d'écart...
constexpr double kBreakDistance = 0.5; // ... à 0,5 mm de distance
constexpr std::size_t kFanThreads =
    12;                              // fils consécutifs qui peuvent tourner ensemble sans cassure
constexpr double kObliqueDeg = 30.0; // sous 30°, la dent du bord dépasse 1,7 espacement
constexpr double kEdgeReach = 0.3; // extrémité plus loin du bord : intérieure (couture, jonction)
constexpr double kSmallArea = 10.0; // mm² : en dessous, grille deux fois plus fine
constexpr double kDeg = 180.0 / std::numbers::pi;

struct Pt {
    double x{0.0};
    double y{0.0};
    bool operator==(const Pt&) const = default;
};
struct Seg {
    Pt a;
    Pt b;
};

Pt to_mm(Vec2um v) {
    return {v.x.value / 1000.0, v.y.value / 1000.0};
}

double length(const Seg& s) {
    return std::hypot(s.b.x - s.a.x, s.b.y - s.a.y);
}

double distance(Pt p, const Seg& s) {
    const double dx = s.b.x - s.a.x;
    const double dy = s.b.y - s.a.y;
    const double n = dx * dx + dy * dy;
    const double t =
        n == 0.0 ? 0.0 : std::clamp(((p.x - s.a.x) * dx + (p.y - s.a.y) * dy) / n, 0.0, 1.0);
    return std::hypot(p.x - s.a.x - t * dx, p.y - s.a.y - t * dy);
}

double edge_distance(Pt p, const std::vector<Seg>& edges) {
    double best = std::numeric_limits<double>::infinity();
    for (const auto& e : edges) {
        best = std::min(best, distance(p, e));
    }
    return best;
}

bool inside(Pt p, const std::vector<Seg>& edges) {
    bool hit = false;
    for (const auto& e : edges) {
        if ((e.a.y > p.y) != (e.b.y > p.y) &&
            p.x < e.a.x + (p.y - e.a.y) * (e.b.x - e.a.x) / (e.b.y - e.a.y)) {
            hit = !hit;
        }
    }
    return hit;
}

// Changement de cap (0 à 180°) entre deux points de couture.
double turn_deg(const Seg& a, const Seg& b) {
    const double d =
        std::atan2(b.b.y - b.a.y, b.b.x - b.a.x) - std::atan2(a.b.y - a.a.y, a.b.x - a.a.x);
    return std::abs(std::atan2(std::sin(d), std::cos(d))) * kDeg;
}

// Traversées du zigzag, un fil fractionné comptant pour un seul. Points d'arrêt (aller et retour
// exacts) et liaisons (sans demi-tour) écartés.
std::vector<Seg> crossings(const std::vector<stitch::StitchCommand>& commands) {
    std::vector<Seg> threads;
    std::vector<char> joined; // suit le précédent sans saut
    const stitch::StitchCommand* previous = nullptr;
    for (const auto& c : commands) {
        const bool top =
            c.type == stitch::CommandType::Stitch && c.pass == stitch::StitchPass::TopStitch;
        if (top && previous != nullptr && previous->pos != c.pos) {
            const Seg s{to_mm(previous->pos), to_mm(c.pos)};
            const bool follows = !threads.empty() && threads.back().b == s.a;
            if (follows && turn_deg(threads.back(), s) < 3.0) {
                threads.back().b = s.b;
            } else {
                threads.push_back(s);
                joined.push_back(follows ? 1 : 0);
            }
        }
        // Le premier fil part du point d'arrêt cousu juste avant lui.
        const bool needle = c.type == stitch::CommandType::Stitch;
        previous = needle && (top || c.pass == stitch::StitchPass::Lock) ? &c : nullptr;
    }
    std::vector<char> lock(threads.size(), 0);
    for (std::size_t i = 0; i + 1 < threads.size(); ++i) {
        if (joined[i + 1] != 0 && threads[i].a == threads[i + 1].b) {
            lock[i] = lock[i + 1] = 1;
        }
    }
    std::vector<char> crossing(threads.size(), 0);
    for (std::size_t i = 0; i + 1 < threads.size(); ++i) {
        // Un demi-tour contre un point d'arrêt ne fait pas une traversée.
        if (joined[i + 1] != 0 && lock[i] == 0 && lock[i + 1] == 0 &&
            turn_deg(threads[i], threads[i + 1]) > 100.0) {
            crossing[i] = crossing[i + 1] = 1;
        }
    }
    std::vector<Seg> out;
    for (std::size_t i = 0; i < threads.size(); ++i) {
        // Colonne d'un seul fil, entre deux sauts : pas de demi-tour, mais un fil bien visible.
        const bool alone = joined[i] == 0 && (i + 1 == threads.size() || joined[i + 1] == 0);
        if (crossing[i] != 0 || (alone && threads.size() > 1)) {
            out.push_back(threads[i]);
        }
    }
    return out;
}

// Direction sans sens : angle doublé, pour moyenner modulo 180°.
Pt axis(const Seg& s) {
    const double a = 2.0 * std::atan2(s.b.y - s.a.y, s.b.x - s.a.x);
    return {std::cos(a), std::sin(a)};
}

// L'aller et le retour du zigzag diffèrent de atan(pas/largeur), ce qui n'est pas une cassure :
// pondération 1-2-1 le long de la colonne, sans franchir un saut.
std::vector<Pt> directions(const std::vector<Seg>& threads) {
    std::vector<Pt> out;
    out.reserve(threads.size());
    for (std::size_t i = 0; i < threads.size(); ++i) {
        const bool before = i > 0 && threads[i - 1].b == threads[i].a;
        const bool after = i + 1 < threads.size() && threads[i + 1].a == threads[i].b;
        const double w = before && after ? 1.0 : 2.0;
        const Pt own = axis(threads[i]);
        Pt sum{2.0 * own.x, 2.0 * own.y};
        for (const auto& [use, k] : {std::pair{before, i - 1}, std::pair{after, i + 1}}) {
            if (use) {
                const Pt near = axis(threads[k]);
                sum.x += w * near.x;
                sum.y += w * near.y;
            }
        }
        const double norm = std::max(std::hypot(sum.x, sum.y), 1e-12);
        out.push_back({sum.x / norm, sum.y / norm});
    }
    return out;
}

// Échantillonnage régulier de la forme : épaisseur de fil et dernier fil cousu (celui qu'on voit).
struct Grid {
    double x0{0.0};
    double y0{0.0};
    double step{0.1};
    int nx{0};
    int ny{0};
    std::vector<char> in;
    std::vector<int> count;
    std::vector<int> top;

    [[nodiscard]] bool has(int i, int j) const {
        return i >= 0 && j >= 0 && i < nx && j < ny && in[at(i, j)] != 0;
    }
    [[nodiscard]] std::size_t at(int i, int j) const {
        return static_cast<std::size_t>(j) * static_cast<std::size_t>(nx) +
               static_cast<std::size_t>(i);
    }
    [[nodiscard]] Pt point(int i, int j) const { return {x0 + i * step, y0 + j * step}; }
};

Grid make_grid(const std::vector<Seg>& edges, double step) {
    Pt lo{edges.front().a};
    Pt hi{lo};
    for (const auto& e : edges) {
        lo = {std::min(lo.x, e.a.x), std::min(lo.y, e.a.y)};
        hi = {std::max(hi.x, e.a.x), std::max(hi.y, e.a.y)};
    }
    // Décalage irrégulier : une grille alignée sur les fils tomberait pile sur leurs bords.
    Grid g{lo.x + 0.4137 * step, lo.y + 0.3871 * step, step};
    g.nx = std::max(0, static_cast<int>((hi.x - g.x0) / step) + 1);
    g.ny = std::max(0, static_cast<int>((hi.y - g.y0) / step) + 1);
    const std::size_t n = static_cast<std::size_t>(g.nx) * static_cast<std::size_t>(g.ny);
    g.in.assign(n, 0);
    g.count.assign(n, 0);
    g.top.assign(n, -1);
    std::vector<double> xs;
    for (int j = 0; j < g.ny; ++j) {
        const double y = g.y0 + j * step;
        xs.clear();
        for (const auto& e : edges) {
            if ((e.a.y > y) != (e.b.y > y)) {
                xs.push_back(e.a.x + (y - e.a.y) * (e.b.x - e.a.x) / (e.b.y - e.a.y));
            }
        }
        std::sort(xs.begin(), xs.end());
        for (std::size_t k = 0; k + 1 < xs.size(); k += 2) {
            const int from = std::max(0, static_cast<int>(std::ceil((xs[k] - g.x0) / step)));
            const int to =
                std::min(g.nx - 1, static_cast<int>(std::floor((xs[k + 1] - g.x0) / step)));
            for (int i = from; i <= to; ++i) {
                g.in[g.at(i, j)] = 1;
            }
        }
    }
    return g;
}

void lay_threads(Grid& g, const std::vector<Seg>& threads) {
    for (std::size_t index = 0; index < threads.size(); ++index) {
        const Seg& s = threads[index];
        const auto [xmin, xmax] = std::minmax(s.a.x, s.b.x);
        const auto [ymin, ymax] = std::minmax(s.a.y, s.b.y);
        const auto cell = [&](double v, double origin) { return (v - origin) / g.step; };
        const int j0 = std::max(0, static_cast<int>(std::ceil(cell(ymin - kThreadRadius, g.y0))));
        const int j1 =
            std::min(g.ny - 1, static_cast<int>(std::floor(cell(ymax + kThreadRadius, g.y0))));
        const double dy = s.b.y - s.a.y;
        for (int j = j0; j <= j1; ++j) {
            double lo = xmin - kThreadRadius;
            double hi = xmax + kThreadRadius;
            if (std::abs(dy) > 1e-9) { // seule la tranche proche de la droite est parcourue
                const double mid = s.a.x + (g.y0 + j * g.step - s.a.y) * (s.b.x - s.a.x) / dy;
                const double half = kThreadRadius * length(s) / std::abs(dy) + kThreadRadius;
                lo = std::max(lo, mid - half);
                hi = std::min(hi, mid + half);
            }
            const int i0 = std::max(0, static_cast<int>(std::ceil(cell(lo, g.x0))));
            const int i1 = std::min(g.nx - 1, static_cast<int>(std::floor(cell(hi, g.x0))));
            for (int i = i0; i <= i1; ++i) {
                if (g.has(i, j) && distance(g.point(i, j), s) <= kThreadRadius) {
                    ++g.count[g.at(i, j)];
                    g.top[g.at(i, j)] = static_cast<int>(index);
                }
            }
        }
    }
}

// Profondeur du plus grand trou : point le plus loin du bord d'un fil, parmi ceux qu'un fil peut
// couvrir sans sortir de la forme (une pointe plus fine que le fil n'est pas un trou).
double gap(const Grid& g, const std::vector<Seg>& threads, const std::vector<Seg>& edges) {
    std::vector<Pt> points;
    for (int j = 0; j < g.ny; ++j) {
        for (int i = 0; i < g.nx; ++i) {
            if (g.has(i, j) && g.top[g.at(i, j)] < 0) {
                points.push_back(g.point(i, j));
            }
        }
    }
    for (const auto& e : edges) {
        const int n = std::max(1, static_cast<int>(std::ceil(length(e) / g.step)));
        for (int k = 0; k < n; ++k) {
            points.push_back({e.a.x + (e.b.x - e.a.x) * k / n, e.a.y + (e.b.y - e.a.y) * k / n});
        }
    }
    std::vector<signed char> deep(g.in.size(), -1); // un fil centré ici reste dans la forme
    const int span = static_cast<int>(std::ceil(kThreadRadius / g.step)) + 1;
    const auto fits = [&](Pt p) {
        const int ci = static_cast<int>(std::lround((p.x - g.x0) / g.step));
        const int cj = static_cast<int>(std::lround((p.y - g.y0) / g.step));
        for (int j = cj - span; j <= cj + span; ++j) {
            for (int i = ci - span; i <= ci + span; ++i) {
                const Pt q = g.point(i, j);
                if (!g.has(i, j) ||
                    std::hypot(q.x - p.x, q.y - p.y) > kThreadRadius + g.step / 2.0) {
                    continue;
                }
                auto& known = deep[g.at(i, j)];
                if (known < 0) {
                    known = edge_distance(q, edges) >= kThreadRadius - g.step / 2.0 ? 1 : 0;
                }
                if (known == 1) {
                    return true;
                }
            }
        }
        return false;
    };
    double worst = 0.0;
    for (const Pt p : points) {
        double best = std::numeric_limits<double>::infinity();
        for (const auto& s : threads) {
            // Boîte d'abord : la plupart des fils ne peuvent pas être plus proches.
            const double bx =
                std::max({std::min(s.a.x, s.b.x) - p.x, p.x - std::max(s.a.x, s.b.x), 0.0});
            const double by =
                std::max({std::min(s.a.y, s.b.y) - p.y, p.y - std::max(s.a.y, s.b.y), 0.0});
            if (bx * bx + by * by >= best * best) {
                continue;
            }
            best = std::min(best, distance(p, s));
            if (best - kThreadRadius <= worst) {
                break;
            }
        }
        if (best - kThreadRadius > worst && fits(p)) {
            worst = best - kThreadRadius;
        }
    }
    return worst;
}

double spill(const std::vector<Seg>& threads, const std::vector<Seg>& edges) {
    double worst = 0.0;
    for (const auto& s : threads) {
        const int n = std::max(1, static_cast<int>(std::ceil(length(s) / 0.1)));
        for (int k = 0; k <= n; ++k) {
            const Pt p{s.a.x + (s.b.x - s.a.x) * k / n, s.a.y + (s.b.y - s.a.y) * k / n};
            if (!inside(p, edges)) {
                worst = std::max(worst, edge_distance(p, edges));
            }
        }
    }
    return worst;
}

// Virage régulier : suite de fils d'un seul tenant dont chacun s'écarte peu du précédent. Un anneau
// serré tourne, il ne casse pas.
struct Turn {
    std::size_t first{0};
    std::size_t last{0};
    bool closed{false}; // anneau : le dernier fil rejoint le premier
};

std::vector<Turn> smooth_turns(const std::vector<Seg>& threads, const std::vector<Pt>& direction) {
    const double limit = std::cos(2.0 * kBreakDeg / kDeg);
    const auto close = [&](std::size_t a, std::size_t b) {
        return direction[a].x * direction[b].x + direction[a].y * direction[b].y >= limit;
    };
    std::vector<Turn> out(threads.size());
    for (std::size_t i = 0; i < threads.size();) {
        Turn turn{i, i};
        while (turn.last + 1 < threads.size() && threads[turn.last].b == threads[turn.last + 1].a &&
               close(turn.last, turn.last + 1)) {
            ++turn.last;
        }
        const std::size_t count = turn.last - turn.first + 1;
        turn.closed = count > 2 * kFanThreads && close(turn.first, turn.last) &&
                      distance(threads[turn.last].b, threads[turn.first]) < kBreakDistance;
        std::fill_n(out.begin() + static_cast<std::ptrdiff_t>(i), count, turn);
        i = turn.last + 1;
    }
    return out;
}

// Deux fils voisins dans un même virage régulier.
bool turn_together(const std::vector<Turn>& turns, std::size_t a, std::size_t b) {
    const Turn& turn = turns[a];
    if (b < turn.first || b > turn.last) {
        return false;
    }
    const std::size_t apart = a < b ? b - a : a - b;
    return apart <= kFanThreads ||
           (turn.closed && turn.last - turn.first + 1 - apart <= kFanThreads);
}

double break_ratio(const Grid& g, const std::vector<Seg>& threads,
                   const std::vector<Pt>& direction) {
    const auto turns = smooth_turns(threads, direction);
    const int reach = static_cast<int>(std::lround(kBreakDistance / g.step));
    const double limit = std::cos(2.0 * kBreakDeg / kDeg);
    std::size_t sewn = 0;
    std::size_t broken = 0;
    for (int j = 0; j < g.ny; ++j) {
        for (int i = 0; i < g.nx; ++i) {
            const int a = g.top[g.at(i, j)];
            if (a < 0) {
                continue;
            }
            ++sewn;
            const auto breaks = [&](int oi, int oj) {
                if (!g.has(oi, oj)) {
                    return false;
                }
                const int b = g.top[g.at(oi, oj)];
                if (b < 0 || turn_together(turns, static_cast<std::size_t>(a),
                                           static_cast<std::size_t>(b))) {
                    return false;
                }
                const Pt u = direction[static_cast<std::size_t>(a)];
                const Pt v = direction[static_cast<std::size_t>(b)];
                return u.x * v.x + u.y * v.y < limit;
            };
            broken += breaks(i + reach, j) || breaks(i, j + reach) ? 1U : 0U;
        }
    }
    return sewn == 0 ? 0.0 : static_cast<double>(broken) / static_cast<double>(sewn);
}

// Moyenne glissante de 1 mm sur les seuls échantillons intérieurs (pas d'effet de bord).
double density_peak(const Grid& g) {
    const int half = static_cast<int>(std::lround(0.5 / g.step));
    std::vector<int> sum(g.in.size(), 0);
    std::vector<int> hits(g.in.size(), 0);
    for (int j = 0; j < g.ny; ++j) {
        for (int i = 0; i < g.nx; ++i) {
            for (int k = i - half; k <= i + half && g.has(i, j); ++k) {
                if (g.has(k, j)) {
                    sum[g.at(i, j)] += g.count[g.at(k, j)];
                    ++hits[g.at(i, j)];
                }
            }
        }
    }
    std::vector<double> smooth;
    for (int j = 0; j < g.ny; ++j) {
        for (int i = 0; i < g.nx; ++i) {
            if (!g.has(i, j)) {
                continue;
            }
            int total = 0;
            int n = 0;
            for (int k = std::max(0, j - half); k <= std::min(g.ny - 1, j + half); ++k) {
                total += sum[g.at(i, k)];
                n += hits[g.at(i, k)];
            }
            smooth.push_back(static_cast<double>(total) / n);
        }
    }
    std::sort(smooth.begin(), smooth.end());
    const double median = smooth[smooth.size() / 2];
    const auto rank = static_cast<std::size_t>(0.95 * static_cast<double>(smooth.size()));
    return median > 0.0 ? smooth[std::min(smooth.size() - 1, rank)] / median : 0.0;
}

// Près d'un angle du contour, le côté le plus favorable compte : pas de faux positif. Le premier et
// le dernier fil d'une colonne longent forcément le bout de la forme : ignorés.
double oblique_ratio(const std::vector<Seg>& threads, const std::vector<Pt>& direction,
                     const std::vector<Seg>& edges) {
    std::size_t total = 0;
    std::size_t low = 0;
    for (std::size_t i = 1; i + 1 < threads.size(); ++i) {
        if (threads[i - 1].b != threads[i].a || threads[i].b != threads[i + 1].a) {
            continue;
        }
        for (const Pt p : {threads[i].a, threads[i].b}) {
            const double closest = edge_distance(p, edges);
            if (closest > kEdgeReach) {
                continue;
            }
            double best = 0.0;
            for (const auto& e : edges) {
                if (distance(p, e) <= closest + 0.15) {
                    const Pt along = axis(e);
                    const double dot = direction[i].x * along.x + direction[i].y * along.y;
                    best = std::max(best, std::acos(std::clamp(dot, -1.0, 1.0)) * kDeg / 2.0);
                }
            }
            ++total;
            low += best < kObliqueDeg ? 1U : 0U;
        }
    }
    return total == 0 ? 0.0 : static_cast<double>(low) / static_cast<double>(total);
}

struct Outline {
    std::vector<Seg> edges;
    double area{0.0}; // mm²
};

Outline outline_of(const std::vector<geometry::PathSet>& shape) {
    Outline out;
    for (const auto& raw : shape) {
        const auto set = geometry::flatten_to_polygon(raw, Micrometers{50});
        const auto add = [&](const geometry::Path& ring, double sign) {
            double twice = 0.0;
            for (std::size_t i = 0; i < ring.nodes.size(); ++i) {
                const Pt a = to_mm(ring.nodes[i].pos);
                const Pt b = to_mm(ring.nodes[(i + 1) % ring.nodes.size()].pos);
                twice += a.x * b.y - b.x * a.y;
                if (a != b) {
                    out.edges.push_back({a, b});
                }
            }
            out.area += sign * std::abs(twice) / 2.0;
        };
        add(set.outer, 1.0);
        for (const auto& hole : set.holes) {
            add(hole, -1.0);
        }
    }
    return out;
}

std::optional<Grid> grid_of(const Outline& outline) {
    if (outline.edges.empty()) {
        return std::nullopt;
    }
    Grid grid = make_grid(outline.edges, outline.area < kSmallArea ? 0.05 : 0.1);
    const bool any = std::find(grid.in.begin(), grid.in.end(), 1) != grid.in.end();
    return any ? std::optional(std::move(grid)) : std::nullopt;
}

} // namespace

std::optional<SatinVisual> satin_visual(const std::vector<stitch::StitchCommand>& commands,
                                        const std::vector<geometry::PathSet>& shape) {
    const auto outline = outline_of(shape);
    const auto& edges = outline.edges;
    const auto threads = crossings(commands);
    auto grid = grid_of(outline);
    if (threads.empty() || !grid) {
        return std::nullopt;
    }
    const auto direction = directions(threads);
    lay_threads(*grid, threads);
    return SatinVisual{gap(*grid, threads, edges), spill(threads, edges),
                       break_ratio(*grid, threads, direction), density_peak(*grid),
                       oblique_ratio(threads, direction, edges)};
}

std::optional<double> bare_gap_mm(const std::vector<stitch::StitchCommand>& commands,
                                  const std::vector<geometry::PathSet>& shape) {
    std::vector<Seg> threads;
    const stitch::StitchCommand* previous = nullptr;
    for (const auto& c : commands) {
        const bool top =
            c.type == stitch::CommandType::Stitch && c.pass == stitch::StitchPass::TopStitch;
        if (top && previous != nullptr && previous->pos != c.pos) {
            threads.push_back({to_mm(previous->pos), to_mm(c.pos)});
        }
        previous = top ? &c : nullptr;
    }
    const auto outline = outline_of(shape);
    auto grid = grid_of(outline);
    if (threads.empty() || !grid) {
        return std::nullopt;
    }
    lay_threads(*grid, threads);
    return gap(*grid, threads, outline.edges);
}

std::vector<std::string_view> satin_defects(const SatinVisual& visual) {
    std::vector<std::string_view> out;
    for (const auto& m : kSatinVisualLimits) {
        if (visual.*m.value > m.limit) {
            out.push_back(m.name);
        }
    }
    return out;
}

double satin_severity(const SatinVisual& visual) {
    double out = 0.0;
    for (const auto& m : kSatinVisualLimits) {
        out += visual.*m.value > m.limit ? visual.*m.value / m.limit : 0.0;
    }
    return out;
}

} // namespace openstitch::stitch_analysis