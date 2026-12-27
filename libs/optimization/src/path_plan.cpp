// SPDX-License-Identifier: Apache-2.0
#include "openstitch/optimization/path_plan.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <numeric>

namespace openstitch::optimization {

namespace {

constexpr double kEps = 1e-6;
constexpr std::size_t kMaxPasses = 40;
constexpr std::size_t kMaxSegment = 3; // Or-opt : nœuds déplacés ensemble, au plus
constexpr std::size_t kBeam = 48;

// État de la recherche locale : ordre courant, positions, et coût d'un lien en temps constant.
class Search {
public:
    Search(const PathProblem& p, std::vector<PathStep> order)
        : p_(p), order_(std::move(order)), pos_(p.nodes.size()), succs_(p.nodes.size()) {
        for (std::size_t i = 0; i < p_.preds.size(); ++i) {
            for (const std::size_t a : p_.preds[i]) {
                succs_[a].push_back(i);
            }
        }
        reindex(0, order_.size());
    }

    [[nodiscard]] const std::vector<PathStep>& order() const { return order_; }

    void run() {
        std::size_t budget = p_.budget;
        for (std::size_t pass = 0; pass < kMaxPasses && budget > 0; ++pass) {
            const bool a = or_opt(budget);
            const bool b = two_opt(budget);
            const bool c = flips(budget);
            if (!a && !b && !c) {
                break;
            }
        }
    }

private:
    [[nodiscard]] double link(Vec2um a, Vec2um b) const {
        const double d = length_um(b - a);
        return d + (d > p_.trim_threshold_um ? p_.trim_penalty_um : 0.0);
    }
    [[nodiscard]] Vec2um in(const PathStep& s) const {
        const PathNode& n = p_.nodes[s.node];
        return s.reversed ? n.end : n.start;
    }
    [[nodiscard]] Vec2um out(const PathStep& s) const {
        const PathNode& n = p_.nodes[s.node];
        return s.reversed ? n.start : n.end;
    }
    // Coût d'un lien entre la sortie de la position `a` (-1 : ancre de départ) et `to`.
    [[nodiscard]] double from_pos(std::ptrdiff_t a, Vec2um to) const {
        if (a < 0) {
            return p_.before ? link(*p_.before, to) : 0.0;
        }
        return link(out(order_[static_cast<std::size_t>(a)]), to);
    }
    [[nodiscard]] double to_pos(Vec2um from, std::size_t b) const {
        if (b >= order_.size()) {
            return p_.after ? link(from, *p_.after) : 0.0;
        }
        return link(from, in(order_[b]));
    }
    [[nodiscard]] double between(std::ptrdiff_t a, std::size_t b) const {
        if (a < 0) {
            return p_.before && b < order_.size() ? link(*p_.before, in(order_[b])) : 0.0;
        }
        return to_pos(out(order_[static_cast<std::size_t>(a)]), b);
    }
    void reindex(std::size_t lo, std::size_t hi) {
        for (std::size_t k = lo; k < hi; ++k) {
            pos_[order_[k].node] = k;
        }
    }
    [[nodiscard]] const std::vector<std::size_t>& preds(std::size_t node) const {
        static const std::vector<std::size_t> kNone;
        return node < p_.preds.size() ? p_.preds[node] : kNone;
    }

    // Vrai si le segment [i, j) peut être retourné : nœuds réversibles, sans contrainte entre eux.
    [[nodiscard]] bool can_reverse(std::size_t i, std::size_t j) const {
        for (std::size_t k = i; k < j; ++k) {
            const std::size_t node = order_[k].node;
            if (!p_.nodes[node].reversible) {
                return false;
            }
            for (const std::size_t a : preds(node)) {
                if (pos_[a] >= i && pos_[a] < j) {
                    return false;
                }
            }
        }
        return true;
    }

    bool or_opt(std::size_t& budget) {
        const std::size_t n = order_.size();
        bool any = false;
        for (std::size_t len = 1; len <= kMaxSegment && len < n; ++len) {
            for (std::size_t i = 0; i + len <= n && budget > 0; ++i) {
                const std::size_t j = i + len;
                // Bornes de déplacement imposées par les contraintes : le segment reste après tous
                // ses prédécesseurs et avant tous ses successeurs.
                std::size_t lo = 0;
                std::size_t hi = n;
                for (std::size_t k = i; k < j; ++k) {
                    for (const std::size_t a : preds(order_[k].node)) {
                        if (pos_[a] < i) {
                            lo = std::max(lo, pos_[a] + 1);
                        }
                    }
                    for (const std::size_t b : succs_[order_[k].node]) {
                        if (pos_[b] >= j) {
                            hi = std::min(hi, pos_[b]);
                        }
                    }
                }
                if (lo >= i && hi <= j) {
                    continue;
                }
                const auto before = static_cast<std::ptrdiff_t>(i) - 1;
                const double removed =
                    between(before, i) + between(static_cast<std::ptrdiff_t>(j) - 1, j);
                const double closed = before < 0 && j >= n ? 0.0 : between(before, j);
                const bool reversible = can_reverse(i, j);
                const Vec2um segIn = in(order_[i]);
                const Vec2um segOut = out(order_[j - 1]);
                double best = -kEps;
                std::size_t bestTo = n + 1;
                bool bestRev = false;
                // `to` : le segment est inséré juste avant l'élément actuellement en position `to`.
                for (std::size_t to = lo; to <= hi && budget > 0; ++to) {
                    if (to >= i && to <= j) {
                        continue;
                    }
                    --budget;
                    const auto prev = static_cast<std::ptrdiff_t>(to) - 1;
                    const double opened = between(prev, to);
                    const double gain0 = closed - removed - opened;
                    const double fwd = gain0 + from_pos(prev, segIn) + to_pos(segOut, to);
                    if (fwd < best) {
                        best = fwd;
                        bestTo = to;
                        bestRev = false;
                    }
                    if (reversible) {
                        const double rev = gain0 + from_pos(prev, segOut) + to_pos(segIn, to);
                        if (rev < best) {
                            best = rev;
                            bestTo = to;
                            bestRev = true;
                        }
                    }
                }
                if (bestTo > n) {
                    continue;
                }
                if (bestRev) {
                    reverse(i, j);
                }
                const auto b = order_.begin();
                const auto at = [&](std::size_t k) { return b + static_cast<std::ptrdiff_t>(k); };
                if (bestTo < i) {
                    std::rotate(at(bestTo), at(i), at(j));
                    reindex(bestTo, j);
                } else {
                    std::rotate(at(i), at(j), at(bestTo));
                    reindex(i, bestTo);
                }
                any = true;
            }
        }
        return any;
    }

    bool two_opt(std::size_t& budget) {
        const std::size_t n = order_.size();
        bool any = false;
        for (std::size_t i = 0; i + 1 < n && budget > 0; ++i) {
            const auto before = static_cast<std::ptrdiff_t>(i) - 1;
            double best = -kEps;
            std::size_t bestEnd = 0;
            for (std::size_t j = i + 1; j <= n && budget > 0; ++j) {
                // Le segment [i, j) gagne l'élément j - 1 : contraintes vérifiées au fur et à
                // mesure.
                const std::size_t node = order_[j - 1].node;
                bool ok = p_.nodes[node].reversible;
                for (const std::size_t a : preds(node)) {
                    ok = ok && pos_[a] < i;
                }
                if (!ok) {
                    break;
                }
                if (j < i + 2) {
                    continue;
                }
                --budget;
                const double delta = from_pos(before, out(order_[j - 1])) +
                                     to_pos(in(order_[i]), j) - between(before, i) -
                                     between(static_cast<std::ptrdiff_t>(j) - 1, j);
                if (delta < best) {
                    best = delta;
                    bestEnd = j;
                }
            }
            if (bestEnd != 0) {
                reverse(i, bestEnd);
                reindex(i, bestEnd);
                any = true;
            }
        }
        return any;
    }

    bool flips(std::size_t& budget) {
        bool any = false;
        for (std::size_t i = 0; i < order_.size() && budget > 0; ++i) {
            if (!p_.nodes[order_[i].node].reversible) {
                continue;
            }
            --budget;
            const auto before = static_cast<std::ptrdiff_t>(i) - 1;
            const Vec2um a = in(order_[i]);
            const Vec2um b = out(order_[i]);
            if (from_pos(before, b) + to_pos(a, i + 1) + kEps <
                from_pos(before, a) + to_pos(b, i + 1)) {
                order_[i].reversed = !order_[i].reversed;
                any = true;
            }
        }
        return any;
    }

    void reverse(std::size_t i, std::size_t j) {
        std::reverse(order_.begin() + static_cast<std::ptrdiff_t>(i),
                     order_.begin() + static_cast<std::ptrdiff_t>(j));
        for (std::size_t k = i; k < j; ++k) {
            order_[k].reversed = !order_[k].reversed;
        }
    }

    const PathProblem& p_;
    std::vector<PathStep> order_;
    std::vector<std::size_t> pos_;
    std::vector<std::vector<std::size_t>> succs_;
};

} // namespace

double path_cost(const PathProblem& problem, const std::vector<PathStep>& order) {
    double cost = 0.0;
    std::optional<Vec2um> at = problem.before;
    const auto add = [&](Vec2um to) {
        if (at) {
            const double d = length_um(to - *at);
            cost += d + (d > problem.trim_threshold_um ? problem.trim_penalty_um : 0.0);
        }
    };
    for (const PathStep& s : order) {
        const PathNode& n = problem.nodes[s.node];
        add(s.reversed ? n.end : n.start);
        at = s.reversed ? n.start : n.end;
    }
    if (problem.after && !order.empty()) {
        add(*problem.after);
    }
    return cost;
}

std::vector<PathStep> plan_path(const PathProblem& problem) {
    const std::size_t n = problem.nodes.size();
    std::vector<PathStep> original(n);
    for (std::size_t i = 0; i < n; ++i) {
        original[i] = {i, false};
    }
    if (n == 0 || (n == 1 && !problem.nodes.front().reversible)) {
        return original;
    }

    // Plus proche voisin parmi les nœuds dont tous les prédécesseurs sont placés.
    std::vector<std::size_t> waiting(n, 0);
    std::vector<std::vector<std::size_t>> succs(n);
    for (std::size_t i = 0; i < problem.preds.size(); ++i) {
        waiting[i] = problem.preds[i].size();
        for (const std::size_t a : problem.preds[i]) {
            succs[a].push_back(i);
        }
    }
    std::vector<std::uint8_t> placed(n, 0);
    std::vector<PathStep> greedy;
    greedy.reserve(n);
    std::optional<Vec2um> at = problem.before;
    for (std::size_t step = 0; step < n; ++step) {
        PathStep best{n, false};
        double bestD = std::numeric_limits<double>::max();
        for (std::size_t i = 0; i < n; ++i) {
            if (placed[i] != 0 || waiting[i] != 0) {
                continue;
            }
            const PathNode& node = problem.nodes[i];
            const double fwd = at ? length_um(node.start - *at) : 0.0;
            if (fwd < bestD) {
                best = {i, false};
                bestD = fwd;
            }
            if (node.reversible && at) {
                const double rev = length_um(node.end - *at);
                if (rev < bestD) {
                    best = {i, true};
                    bestD = rev;
                }
            }
            if (!at) {
                break; // sans ancre : on garde le premier nœud libre
            }
        }
        placed[best.node] = 1;
        for (const std::size_t b : succs[best.node]) {
            --waiting[b];
        }
        greedy.push_back(best);
        const PathNode& node = problem.nodes[best.node];
        at = best.reversed ? node.start : node.end;
    }

    // Recherche locale depuis les deux départs ; à égalité, l'ordre d'origine l'emporte.
    std::vector<PathStep> best = original;
    double bestCost = path_cost(problem, original);
    for (auto* seed : {&original, &greedy}) {
        Search search(problem, *seed);
        search.run();
        const double cost = path_cost(problem, search.order());
        if (cost < bestCost - kEps) {
            bestCost = cost;
            best = search.order();
        }
    }
    return best;
}

std::vector<std::size_t> group_colors(const std::vector<std::size_t>& color,
                                      const std::vector<std::vector<std::size_t>>& preds,
                                      std::optional<std::size_t> previous) {
    const std::size_t n = color.size();
    std::vector<std::size_t> original(n);
    std::iota(original.begin(), original.end(), std::size_t{0});
    if (n < 2) {
        return original;
    }
    std::size_t colors = 0;
    std::size_t originalBlocks = 0;
    std::optional<std::size_t> last = previous;
    for (const std::size_t c : color) {
        colors = std::max(colors, c + 1);
        if (!last || *last != c) {
            ++originalBlocks;
        }
        last = c;
    }

    struct State {
        std::vector<std::uint8_t> placed;
        std::vector<std::size_t> order;
        std::optional<std::size_t> last;
    };
    // Pose tous les nœuds de couleur `c` atteignables. Les prédécesseurs ayant un indice plus
    // petit, un seul passage dans l'ordre croissant suffit.
    const auto sew = [&](State& s, std::size_t c) {
        const std::size_t before = s.order.size();
        for (std::size_t i = 0; i < n; ++i) {
            if (s.placed[i] != 0 || color[i] != c) {
                continue;
            }
            const bool ready =
                i >= preds.size() || std::all_of(preds[i].begin(), preds[i].end(),
                                                 [&](std::size_t a) { return s.placed[a] != 0; });
            if (ready) {
                s.placed[i] = 1;
                s.order.push_back(i);
            }
        }
        s.last = c;
        return s.order.size() > before;
    };

    State first{std::vector<std::uint8_t>(n, 0), {}, previous};
    if (previous && *previous < colors) {
        (void)sew(first, *previous); // couleur déjà enfilée : aucun changement de fil
    }
    std::vector<State> beam{std::move(first)};
    for (std::size_t blocks = 0; blocks < originalBlocks; ++blocks) {
        for (const State& s : beam) {
            if (s.order.size() == n) {
                return blocks < originalBlocks ? s.order : original;
            }
        }
        std::vector<State> next;
        for (const State& s : beam) {
            for (std::size_t c = 0; c < colors; ++c) {
                if (s.last && *s.last == c) {
                    continue;
                }
                State t = s;
                if (!sew(t, c)) {
                    continue;
                }
                // Deux états qui ont posé les mêmes nœuds et finissent sur le même fil sont
                // équivalents pour la suite : le premier trouvé est gardé.
                const bool known = std::any_of(next.begin(), next.end(), [&](const State& o) {
                    return o.last == t.last && o.placed == t.placed;
                });
                if (!known) {
                    next.push_back(std::move(t));
                }
            }
        }
        std::stable_sort(next.begin(), next.end(), [](const State& a, const State& b) {
            return a.order.size() > b.order.size();
        });
        if (next.size() > kBeam) {
            next.resize(kBeam);
        }
        beam = std::move(next);
    }
    return original;
}

} // namespace openstitch::optimization
