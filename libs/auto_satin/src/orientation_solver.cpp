// SPDX-License-Identifier: Apache-2.0
#include "orientation_solver.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "orientation.hpp"

namespace openstitch::auto_satin::detail {

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kAdjustEpsRad = 0.05 * kPi / 180.0;
// Marge relative ajoutée quand une borne est relevée : l'arrondi ne doit pas laisser un
// intervalle vide là où il vient d'être rendu réalisable.
constexpr double kSlack = 1e-9;

// Ancre ramenée sur une chaîne linéaire : intervalle déroulé [lo, hi] à la station `index`.
struct ChainAnchor {
    std::size_t index{0};
    double lo{0.0};
    double hi{0.0};
    std::size_t source{0}; // indice dans le tableau d'ancres de l'appelant
};

// Problème linéaire : stations s, cible déroulée u, coût de rotation maximal d[i] du pas
// (i−1 → i) (d[0] inutilisé).
struct Chain {
    std::vector<double> s;
    std::vector<double> u;
    std::vector<double> d;
};

// Relève la borne des pas (a, b] pour autoriser `extra` radians de plus. Faux si impossible
// (aucune distance entre les deux stations).
bool raise_span(Chain& c, std::size_t a, std::size_t b, double extra) {
    double total = 0.0;
    for (std::size_t i = a + 1; i <= b; ++i) {
        total += c.d[i];
    }
    const double ds = c.s[b] - c.s[a];
    if (total > 0.0) {
        const double f = (total + extra) / total * (1.0 + kSlack);
        for (std::size_t i = a + 1; i <= b; ++i) {
            c.d[i] *= f;
        }
        return true;
    }
    if (ds > 0.0) {
        for (std::size_t i = a + 1; i <= b; ++i) {
            c.d[i] = extra * (1.0 + kSlack) * (c.s[i] - c.s[i - 1]) / ds;
        }
        return true;
    }
    return false;
}

// Rend les ancres compatibles avec la borne, de proche en proche : chaque ancre doit être
// atteignable depuis l'ensemble des valeurs possibles à l'ancre précédente. Sinon, la borne
// est relevée sur l'intervalle qui les sépare (et seulement là), et le conflit est noté. Une
// ancre à la même abscisse qu'une précédente incompatible est abandonnée (conflit infini).
std::vector<ChainAnchor> reconcile_anchors(Chain& c, std::vector<ChainAnchor> anchors,
                                           std::vector<OrientationConflict>& conflicts) {
    std::vector<ChainAnchor> kept;
    kept.reserve(anchors.size());
    double rLo = 0.0;
    double rHi = 0.0;
    for (const ChainAnchor& a : anchors) {
        if (kept.empty()) {
            kept.push_back(a);
            rLo = a.lo;
            rHi = a.hi;
            continue;
        }
        const ChainAnchor& prev = kept.back();
        double reach = 0.0;
        for (std::size_t i = prev.index + 1; i <= a.index; ++i) {
            reach += c.d[i];
        }
        double lo = std::max(a.lo, rLo - reach);
        double hi = std::min(a.hi, rHi + reach);
        if (lo > hi) {
            const double gap = a.lo > rHi + reach ? a.lo - (rHi + reach) : (rLo - reach) - a.hi;
            const double ds = c.s[a.index] - c.s[prev.index];
            OrientationConflict conflict{prev.source, a.source, kInf};
            if (!raise_span(c, prev.index, a.index, gap)) {
                conflicts.push_back(conflict);
                continue; // même abscisse : l'ancre suivante ne peut être tenue
            }
            conflict.required_rate_rad_per_um = (reach + gap) / ds;
            conflicts.push_back(conflict);
            // Point d'arrivée : le bord de l'ancre le plus proche de l'ensemble atteignable.
            lo = hi = a.lo > rHi ? a.lo : a.hi;
        }
        kept.push_back(a);
        rLo = lo;
        rHi = hi;
    }
    return kept;
}

// Résout une chaîne linéaire : milieu des enveloppes de Lipschitz de la cible, écrêté dans
// l'enveloppe des ancres.
std::vector<double> solve_chain(const Chain& c, const std::vector<ChainAnchor>& anchors) {
    const std::size_t n = c.s.size();
    std::vector<double> up(c.u);
    std::vector<double> lo(c.u);
    for (std::size_t i = 1; i < n; ++i) {
        up[i] = std::min(up[i], up[i - 1] + c.d[i]);
        lo[i] = std::max(lo[i], lo[i - 1] - c.d[i]);
    }
    for (std::size_t i = n - 1; i-- > 0;) {
        up[i] = std::min(up[i], up[i + 1] + c.d[i + 1]);
        lo[i] = std::max(lo[i], lo[i + 1] - c.d[i + 1]);
    }
    std::vector<double> x(n);
    for (std::size_t i = 0; i < n; ++i) {
        x[i] = 0.5 * (up[i] + lo[i]);
    }
    if (anchors.empty()) {
        return x;
    }
    std::vector<double> ue(n, kInf);
    std::vector<double> le(n, -kInf);
    for (const ChainAnchor& a : anchors) {
        ue[a.index] = std::min(ue[a.index], a.hi);
        le[a.index] = std::max(le[a.index], a.lo);
    }
    for (std::size_t i = 1; i < n; ++i) {
        ue[i] = std::min(ue[i], ue[i - 1] + c.d[i]);
        le[i] = std::max(le[i], le[i - 1] - c.d[i]);
    }
    for (std::size_t i = n - 1; i-- > 0;) {
        ue[i] = std::min(ue[i], ue[i + 1] + c.d[i + 1]);
        le[i] = std::max(le[i], le[i + 1] - c.d[i + 1]);
    }
    for (std::size_t i = 0; i < n; ++i) {
        x[i] = std::max(le[i], std::min(x[i], ue[i]));
    }
    return x;
}

double step_rate(const OrientationSolverParams& p, std::size_t i) {
    if (i < p.step_rate_rad_per_um.size()) {
        return std::max(0.0, p.step_rate_rad_per_um[i]);
    }
    return std::max(0.0, p.max_rate_rad_per_um);
}

} // namespace

OrientationSolution solve_orientation(std::span<const double> s_um,
                                      std::span<const double> target_rad,
                                      std::span<const OrientationAnchor> anchors,
                                      const OrientationSolverParams& params) {
    OrientationSolution out;
    const std::size_t n = s_um.size();
    if (n == 0 || target_rad.size() != n) {
        return out;
    }
    const bool periodic = params.periodic && params.period_um > 0.0 && n >= 2;
    const double period = periodic ? params.period_um : 0.0;

    // Déroulement modulo π le long de s.
    std::vector<double> u(n);
    u[0] = target_rad[0];
    for (std::size_t i = 1; i < n; ++i) {
        u[i] = u[i - 1] + wrap_half_pi(target_rad[i] - u[i - 1]);
    }
    double winding = 0.0;
    if (periodic) {
        const double close = u[n - 1] + wrap_half_pi(target_rad[0] - u[n - 1]);
        winding = kPi * std::round((close - u[0]) / kPi);
    }
    out.winding_rad = winding;

    // Coût de rotation maximal de chaque pas d'une période (d[0] : pas de couture si fermé).
    std::vector<double> d(n, 0.0);
    for (std::size_t i = 1; i < n; ++i) {
        d[i] = step_rate(params, i) * std::max(0.0, s_um[i] - s_um[i - 1]);
    }
    if (periodic) {
        d[0] = step_rate(params, 0) * std::max(0.0, s_um[0] + period - s_um[n - 1]);
        double total = 0.0;
        for (double v : d) {
            total += v;
        }
        if (std::abs(winding) > total) {
            out.winding_exceeds_rate = true;
            if (total > 0.0) {
                const double f = std::abs(winding) / total * (1.0 + kSlack);
                for (double& v : d) {
                    v *= f;
                }
            } else {
                for (std::size_t i = 0; i < n; ++i) {
                    const double ds =
                        i == 0 ? s_um[0] + period - s_um[n - 1] : s_um[i] - s_um[i - 1];
                    d[i] = std::abs(winding) * (1.0 + kSlack) * std::max(0.0, ds) / period;
                }
            }
        }
    }

    // Ancres valides, triées par station (ordre d'entrée conservé à égalité).
    std::vector<ChainAnchor> base;
    base.reserve(anchors.size());
    for (std::size_t k = 0; k < anchors.size(); ++k) {
        const OrientationAnchor& a = anchors[k];
        if (a.index >= n) {
            continue;
        }
        const double centre = u[a.index] + wrap_half_pi(a.angle - u[a.index]);
        const double tol = std::max(0.0, a.tolerance);
        base.push_back({a.index, centre - tol, centre + tol, k});
    }
    std::stable_sort(base.begin(), base.end(),
                     [](const ChainAnchor& x, const ChainAnchor& y) { return x.index < y.index; });

    // Chaîne linéaire : la période seule, ou trois périodes déroulées pour un axe fermé (la
    // période du milieu voit ses voisines à au plus une période de chaque côté, ce qui suffit
    // dès que l'enroulement ne dépasse pas la borne).
    const std::size_t copies = periodic ? 3 : 1;
    Chain chain;
    chain.s.resize(n * copies);
    chain.u.resize(n * copies);
    chain.d.resize(n * copies, 0.0);
    std::vector<ChainAnchor> chainAnchors;
    chainAnchors.reserve(base.size() * copies);
    for (std::size_t c = 0; c < copies; ++c) {
        const double shift = periodic ? static_cast<double>(c) - 1.0 : 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            const std::size_t k = c * n + i;
            chain.s[k] = s_um[i] + shift * period;
            chain.u[k] = u[i] + shift * winding;
            chain.d[k] = (k == 0) ? 0.0 : d[i];
        }
        for (const ChainAnchor& a : base) {
            chainAnchors.push_back(
                {c * n + a.index, a.lo + shift * winding, a.hi + shift * winding, a.source});
        }
    }
    std::vector<OrientationConflict> conflicts;
    const auto kept = reconcile_anchors(chain, std::move(chainAnchors), conflicts);
    const std::vector<double> x = solve_chain(chain, kept);

    const std::size_t offset = periodic ? n : 0;
    out.angle.assign(x.begin() + static_cast<std::ptrdiff_t>(offset),
                     x.begin() + static_cast<std::ptrdiff_t>(offset + n));

    // Conflits : une seule fois par paire d'ancres (les trois copies d'un axe fermé répètent les
    // mêmes), vitesse requise maximale retenue.
    for (const OrientationConflict& cf : conflicts) {
        auto it = std::find_if(out.conflicts.begin(), out.conflicts.end(), [&](const auto& e) {
            return e.first_anchor == cf.first_anchor && e.second_anchor == cf.second_anchor;
        });
        if (it == out.conflicts.end()) {
            out.conflicts.push_back(cf);
        } else {
            it->required_rate_rad_per_um =
                std::max(it->required_rate_rad_per_um, cf.required_rate_rad_per_um);
        }
    }

    for (std::size_t i = 0; i < n; ++i) {
        const double dev = std::abs(out.angle[i] - u[i]);
        out.max_deviation_rad = std::max(out.max_deviation_rad, dev);
        if (dev > kAdjustEpsRad) {
            ++out.adjusted;
        }
    }
    const auto rate = [&](double a0, double a1, double ds) {
        if (ds > 1e-9) {
            out.max_rate_rad_per_um = std::max(out.max_rate_rad_per_um, std::abs(a1 - a0) / ds);
        }
    };
    for (std::size_t i = 1; i < n; ++i) {
        rate(out.angle[i - 1], out.angle[i], s_um[i] - s_um[i - 1]);
    }
    if (periodic) {
        const double seamDs = s_um[0] + period - s_um[n - 1];
        rate(out.angle[n - 1], out.angle[0] + winding, seamDs);
        // Axe fermé avec ancres incompatibles : chaque copie de la période relève sa borne
        // séparément, la couture peut donc dépasser la borne permise. Jamais en silence : le
        // dépassement est rendu comme un conflit (dernière ancre → première ancre).
        if (!out.conflicts.empty() && seamDs > 1e-9) {
            const double seamRate = std::abs(out.angle[0] + winding - out.angle[n - 1]) / seamDs;
            const double allowed = d[0] / seamDs;
            if (seamRate > allowed * (1.0 + 1e-6) + 1e-12) {
                out.conflicts.push_back({base.back().source, base.front().source, seamRate});
            }
        }
    }
    return out;
}

OrientationField::OrientationField(std::vector<double> s_um, std::vector<double> angle,
                                   bool periodic, double period_um, double winding_rad)
    : s_(std::move(s_um)), angle_(std::move(angle)), periodic_(periodic && period_um > 0.0),
      period_(period_um), winding_(winding_rad) {
    if (s_.size() != angle_.size()) {
        s_.clear();
        angle_.clear();
    }
}

double OrientationField::at(double s) const {
    if (s_.empty()) {
        return 0.0;
    }
    const double first = s_.front();
    const double last = s_.back();
    if (periodic_) {
        double r = std::fmod(s - first, period_);
        if (r < 0.0) {
            r += period_;
        }
        s = first + r;
        if (s >= last) {
            const double span = first + period_ - last;
            const double f = span > 1e-12 ? (s - last) / span : 0.0;
            return angle_.back() + (angle_.front() + winding_ - angle_.back()) * f;
        }
    } else {
        if (s <= first) {
            return angle_.front();
        }
        if (s >= last) {
            return angle_.back();
        }
    }
    const auto it = std::upper_bound(s_.begin(), s_.end(), s);
    const auto hi = static_cast<std::size_t>(it - s_.begin());
    if (hi == 0) {
        return angle_.front();
    }
    const std::size_t lo = hi - 1;
    if (hi >= s_.size()) {
        return angle_.back();
    }
    const double span = s_[hi] - s_[lo];
    const double f = span > 1e-12 ? (s - s_[lo]) / span : 0.0;
    return angle_[lo] + (angle_[hi] - angle_[lo]) * f;
}

} // namespace openstitch::auto_satin::detail
