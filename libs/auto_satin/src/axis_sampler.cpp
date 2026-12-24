// SPDX-License-Identifier: Apache-2.0
#include "axis_sampler.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

#include "orientation_solver.hpp"

namespace openstitch::auto_satin::detail {

namespace {

// Axe prolongé en ligne droite au-delà de ses extrémités (le squelette de
// Zhang-Suen s'arrête environ un rayon avant le bord d'un bout ouvert).
struct ExtendedAxis {
    const Axis& axis;
    P2 startPoint;
    P2 endPoint;
    P2 startTangent; // unitaire, direction des s croissants
    P2 endTangent;
    double length;

    explicit ExtendedAxis(const Axis& ax)
        : axis(ax), startPoint(ax.position(0.0)), endPoint(ax.position(ax.length())),
          length(ax.length()) {
        const double a0 = ax.alpha(0.0);
        const double a1 = ax.alpha(ax.length());
        startTangent = {std::cos(a0), std::sin(a0)};
        endTangent = {std::cos(a1), std::sin(a1)};
    }

    [[nodiscard]] P2 position(double s) const {
        if (axis.closed()) {
            return axis.position(s);
        }
        if (s < 0.0) {
            return startPoint + startTangent * s;
        }
        if (s > length) {
            return endPoint + endTangent * (s - length);
        }
        return axis.position(s);
    }
    [[nodiscard]] double alpha(double s) const { return axis.alpha(s); }
};

// Longueur dont on peut prolonger le bout depuis `from` dans la direction `dir`
// tant que le point reste dans la région, par pas de 50 µm, plafonnée.
double extension_length(const std::vector<Poly>& polys, P2 from, P2 dir, double cap) {
    constexpr double kStep = 50.0;
    const double r = distance_to_polys(polys, from);
    const double limit = std::min(cap, 3.0 * r + 1000.0);
    // Marge de 1 µm : un point exactement SUR le contour rend la corde
    // colinéaire à une arête et sa longueur indéfinie (parité de la règle
    // demi-ouverte), il ne doit jamais devenir un échantillon.
    constexpr double kBoundaryMargin = 1.0;
    double ext = 0.0;
    for (double d = kStep; d <= limit; d += kStep) {
        const P2 q = from + dir * d;
        if (!in_region(polys, q) || distance_to_polys(polys, q) <= kBoundaryMargin) {
            break;
        }
        ext = d;
    }
    return ext;
}

// Grille de régularisation : pas de 0,1 mm, abscisses des guides insérées exactement (ce
// sont des ancres). `keys` est trié par s croissant.
constexpr double kOrientationGridUm = 100.0;

OrientationField regularized_orientation(const ExtendedAxis& ext, const std::vector<Poly>& polys,
                                         const OrientationKeys& keys, const SamplerParams& prm,
                                         double s_lo, double s_hi, bool closed,
                                         SamplerDiagnostics& diag) {
    const double span = s_hi - s_lo;
    if (!(span > 0.0)) {
        return {};
    }
    const int m = std::max(1, static_cast<int>(std::ceil(span / kOrientationGridUm)));
    std::vector<double> grid;
    grid.reserve(static_cast<std::size_t>(m) + 1);
    for (int k = 0; k < (closed ? m : m + 1); ++k) {
        grid.push_back(s_lo + span * k / m);
    }
    // Fusion avec les abscisses des clés dans l'intervalle ; une station de grille à moins de
    // 1 µm d'une clé est remplacée par celle-ci.
    std::vector<double> s;
    std::vector<char> isKey;
    int duplicateKeys = 0;
    s.reserve(grid.size() + keys.keys.size());
    std::size_t gi = 0;
    for (const AngleKey& key : keys.keys) {
        const bool inside =
            closed ? (key.s >= s_lo && key.s < s_hi) : (key.s >= s_lo && key.s <= s_hi);
        if (!inside) {
            continue;
        }
        while (gi < grid.size() && grid[gi] < key.s - 1.0) {
            s.push_back(grid[gi++]);
            isKey.push_back(0);
        }
        while (gi < grid.size() && grid[gi] <= key.s + 1.0) {
            ++gi;
        }
        if (!s.empty() && isKey.back() && s.back() >= key.s - 1e-9) {
            ++duplicateKeys; // même abscisse : la première fait foi, l'écart est déclaré
            continue;
        }
        s.push_back(key.s);
        isKey.push_back(1);
    }
    while (gi < grid.size()) {
        s.push_back(grid[gi++]);
        isKey.push_back(0);
    }

    const std::size_t n = s.size();
    std::vector<double> target(n);
    std::vector<OrientationAnchor> anchors;
    for (std::size_t i = 0; i < n; ++i) {
        target[i] = orientation_at(keys, s[i], ext.alpha(s[i]));
        if (isKey[i]) {
            anchors.push_back({i, target[i], 0.0});
        }
    }
    OrientationSolverParams sp;
    sp.max_rate_rad_per_um = prm.max_rate_deg_per_mm * kPi / 180.0 / 1000.0;
    sp.periodic = closed;
    sp.period_um = closed ? span : 0.0;
    // Borne locale. La perpendiculaire à l'axe reste une orientation valide tant que le rayon de
    // courbure de l'axe dépasse la demi-largeur (les fils ne se croisent pas avant le bord) :
    // sur un arc, même serré (petites lettres, micro-régions), la borne suit donc la courbure de
    // l'axe au lieu de l'empêcher de tourner. Les coins (rayon plus petit que la largeur) et le
    // bruit restent bornés par `max_rate_deg_per_mm`. `converge_rate_factor` durcit ensuite la
    // borne sur colonne large (désactivé par défaut).
    std::vector<double> local(n, sp.max_rate_rad_per_um);
    bool varies = false;
    for (std::size_t i = 0; i < n; ++i) {
        const double si = std::clamp(s[i], 0.0, ext.length);
        const double r = distance_to_polys(polys, ext.position(si));
        constexpr double kCurvatureWindowUm = 1000.0; // ±1 mm : courbure réelle, bruit moyenné
        const double kappa = std::abs(wrap_half_pi(ext.alpha(si + kCurvatureWindowUm) -
                                                   ext.alpha(si - kCurvatureWindowUm))) /
                             (2.0 * kCurvatureWindowUm);
        if (prm.follow_curve_radius_ratio > 0.0 && kappa > 0.0 &&
            1.0 / kappa > prm.follow_curve_radius_ratio * std::max(r, 1.0)) {
            local[i] = std::max(local[i], kappa * 1.1);
        }
        if (prm.converge_rate_factor > 0.0) {
            local[i] = std::min(local[i], prm.converge_rate_factor / std::max(r, 1.0));
        }
        varies = varies || local[i] != sp.max_rate_rad_per_um;
    }
    if (varies) {
        sp.step_rate_rad_per_um.resize(n);
        for (std::size_t i = 0; i < n; ++i) {
            const std::size_t before = i == 0 ? n - 1 : i - 1;
            sp.step_rate_rad_per_um[i] = std::min(local[i], local[before]);
        }
    }
    const OrientationSolution sol = solve_orientation(s, target, anchors, sp);
    diag.orientation_adjusted += static_cast<int>(sol.adjusted);
    diag.orientation_max_deviation_deg =
        std::max(diag.orientation_max_deviation_deg, sol.max_deviation_rad * 180.0 / kPi);
    diag.orientation_conflicts += static_cast<int>(sol.conflicts.size());
    if (duplicateKeys > 0) {
        // Deux guides à la même abscisse : aucune vitesse finie ne les relie tous les deux.
        diag.orientation_conflicts += duplicateKeys;
        diag.orientation_conflict_rate_deg_per_mm = std::numeric_limits<double>::infinity();
    }
    for (const OrientationConflict& c : sol.conflicts) {
        diag.orientation_conflict_rate_deg_per_mm =
            std::max(diag.orientation_conflict_rate_deg_per_mm,
                     c.required_rate_rad_per_um * 180.0 / kPi * 1000.0);
    }
    return OrientationField(std::move(s), sol.angle, closed, sp.period_um, sol.winding_rad);
}

struct Evaluated {
    AxisSample sample;
    double h_next{0.0};
    bool ok{false};
};

} // namespace

SamplerResult sample_axis(const Axis& axis, const std::vector<Poly>& polys,
                          const OrientationKeys& keys, const SamplerParams& prm,
                          const SamplerContext& ctx) {
    SamplerResult out;
    if (axis.empty() || polys.empty()) {
        return out;
    }
    const ExtendedAxis ext(axis);
    const double h_max = prm.h_max_ratio * prm.spacing_um;
    const double sMin = std::asin(std::clamp(prm.min_sin, 0.0, 0.999));

    const bool closed = axis.closed();
    out.s_begin = (ctx.extend_start && !closed)
                      ? -extension_length(polys, ext.startPoint, ext.startTangent * -1.0,
                                          prm.max_extension_um)
                      : 0.0;
    out.s_end = ext.length +
                ((ctx.extend_end && !closed)
                     ? extension_length(polys, ext.endPoint, ext.endTangent, prm.max_extension_um)
                     : 0.0);

    // Orientation souhaitée régularisée en vitesse de rotation (solveur commun), sur tout
    // l'intervalle échantillonné, bouts prolongés compris. Les cordes sont ensuite recalculées
    // depuis cette orientation : aucune correction d'angle sans réintersection.
    const OrientationField field = prm.max_rate_deg_per_mm > 0.0
                                       ? regularized_orientation(ext, polys, keys, prm, out.s_begin,
                                                                 out.s_end, closed, out.diagnostics)
                                       : OrientationField{};

    // Orientation g(s) avec plancher |sin(g − α)| ≥ min_sin.
    const auto orient = [&](double s, double alpha, bool count) {
        double g = field.empty() ? orientation_at(keys, s, alpha) : field.at(s);
        const double d = wrap_half_pi(g - alpha);
        if (std::abs(std::sin(d)) < prm.min_sin) {
            g = alpha + (d >= 0.0 ? sMin : -sMin);
            if (count) {
                ++out.diagnostics.clamped_angle;
            }
        }
        return g;
    };

    // Dérivée de l'orientation par différence centrée (rad/µm), sur une fenêtre
    // indépendante du pas des traversées.
    const double dsw = 100.0;
    const auto gradient = [&](double s) {
        const double alo = ext.alpha(s - dsw);
        const double ahi = ext.alpha(s + dsw);
        const double glo = orient(s - dsw, alo, false);
        const double ghi = orient(s + dsw, ahi, false);
        return wrap_half_pi(ghi - glo) / (2.0 * dsw);
    };

    const auto evaluate = [&](double s) {
        Evaluated ev;
        const P2 p = ext.position(s);
        const double alpha = ext.alpha(s);
        const double g = orient(s, alpha, true);
        const P2 u{std::cos(g), std::sin(g)};
        auto chord = chord_through(polys, p, u, prm.tolerance_um);
        if (chord && ctx.clip) {
            chord = ctx.clip(s, p, u, *chord);
        }
        if (!chord) {
            ++out.diagnostics.outside_samples;
            return ev;
        }
        // Non-croisement : deux cordes voisines se coupent au centre instantané de rotation
        // de l'orientation, à t* = −σ/g' (σ = sin(α − g)). Du côté intérieur d'un virage
        // serré, une corde qui dépasse ce centre traverse ses voisines (nœud de fils). On
        // la borne là où l'espacement local retombe à `converge_keep` × celui de l'axe :
        // |σ + t·g'| ≥ κ|σ|, soit |t| ≤ (1 − κ)|σ|/|g'| du côté qui converge.
        const double sigma = std::sin(alpha - g);
        const double gp = gradient(s);
        if (std::abs(gp) > 1e-12) {
            const double tLimit = (1.0 - prm.converge_keep) * std::abs(sigma) / std::abs(gp);
            if (sigma * gp < 0.0) { // t > 0 converge
                chord->t_hi = std::min(chord->t_hi, tLimit);
            } else { // t < 0 converge
                chord->t_lo = std::max(chord->t_lo, -tLimit);
            }
            if (chord->t_hi < chord->t_lo) {
                ++out.diagnostics.too_short;
                return ev;
            }
        }
        // Garde de rayon : une corde bien plus longue que le diamètre inscrit
        // traverse un bras sur sa longueur (orientation fausse près d'un coude, ou
        // corde qui rejoint une autre branche). Elle est ÉCRÊTÉE à la borne, jamais
        // laissée à la longueur du bras. Le rayon est mesuré sur l'axe lui-même
        // (pas au point prolongé, proche du bord, qui raccourcirait les bouts).
        const double r = distance_to_polys(polys, ext.position(std::clamp(s, 0.0, ext.length)));
        if (r > 0.0) {
            const double bound = prm.radius_guard * r + prm.tolerance_um;
            if (-chord->t_lo > bound || chord->t_hi > bound) {
                ++out.diagnostics.radius_guard_hits;
                chord = ChordInterval{std::max(chord->t_lo, -bound), std::min(chord->t_hi, bound)};
            }
        }
        const double len = chord->length();
        if (len < prm.min_chord_um) {
            ++out.diagnostics.too_short;
            return ev;
        }
        // Côté droit (−n) / gauche (+n) de l'axe, avec n = (−sin α, cos α).
        const P2 n{-std::sin(alpha), std::cos(alpha)};
        const bool aligned = dot(u, n) >= 0.0;
        const P2 lo = p + u * chord->t_lo;
        const P2 hi = p + u * chord->t_hi;
        ev.sample = {s, p, alpha, g, aligned ? lo : hi, aligned ? hi : lo, len};

        // Pas : l'espacement perpendiculaire à distance t de l'axe vaut
        // h·|σ + t·g'|, avec σ = sin(α − g). On borne l'espacement au bord le
        // plus écarté à ρ.
        const double a = -chord->t_lo;
        const double b = chord->t_hi;
        const double m = std::max(std::abs(sigma - a * gp), std::abs(sigma + b * gp));
        ev.h_next = m > 1e-9 ? std::clamp(prm.spacing_um / m, prm.h_min_um, h_max) : h_max;
        ev.ok = true;
        return ev;
    };

    std::vector<double> steps; // pas voulu après chaque traversée émise
    std::size_t run = 0;       // première traversée de la dernière suite sans échec
    double s = out.s_begin;
    while (true) {
        const Evaluated ev = evaluate(s);
        double h = 0.25 * prm.spacing_um; // échec : petit pas, pour ne pas sauter un coude
        if (ev.ok) {
            out.samples.push_back(ev.sample);
            steps.push_back(ev.h_next);
            h = ev.h_next;
        } else {
            run = out.samples.size();
        }
        if (s >= out.s_end) {
            break;
        }
        double next = s + h;
        if (closed && next > out.s_end - 0.35 * h) {
            break; // s = L est le point de départ : pas de doublon à la couture
        }
        // Fusionne un dernier pas trop court avec la fin pour ne pas créer deux
        // traversées presque confondues au bout.
        if (next > out.s_end - 0.35 * h) {
            next = out.s_end;
        }
        s = next;
    }

    // Reste de fin de colonne. L'axe ne mesure pas un nombre entier de pas : le dernier intervalle
    // valait de 0,35 à 1,35 fois le pas voulu, soit un fil doublé ou un jour visible au bout (et à
    // la couture d'un anneau). L'écart est réparti sur les derniers intervalles, en ajoutant ou en
    // retirant au plus une traversée.
    constexpr std::size_t kSpread = 12;
    const std::size_t count = out.samples.size();
    // Ouvert : la dernière traversée est au bout. Fermé : le bout est la première, non répétée.
    const bool anchored = closed || (count > 0 && out.samples.back().s >= out.s_end);
    const std::size_t interior = closed ? count : count - (count > 0 ? 1 : 0); // hors ancre finale
    if (anchored && interior >= run + 4) {
        std::size_t lastFree = interior - 1; // dernière traversée déplaçable
        double residual = out.s_end - out.samples[lastFree].s - steps[lastFree];
        bool drop = false;
        if (residual < -0.5 * steps[lastFree] && lastFree > run + 3) {
            drop = true; // intervalle trop court : une traversée de moins
            --lastFree;
            residual = out.s_end - out.samples[lastFree].s - steps[lastFree];
        }
        const std::size_t first =
            std::max(run, lastFree + 1 > kSpread ? lastFree + 1 - kSpread : 0);
        const double share = residual / static_cast<double>(lastFree - first + 1);
        const SamplerDiagnostics before = out.diagnostics; // réévaluations non comptées
        std::vector<AxisSample> moved;
        bool ok = std::abs(residual) > 1.0;
        for (std::size_t i = first + 1; ok && i <= lastFree; ++i) {
            const Evaluated ev =
                evaluate(out.samples[i].s + share * static_cast<double>(i - first));
            ok = ev.ok;
            moved.push_back(ev.sample);
        }
        out.diagnostics = before;
        if (ok) {
            std::copy(moved.begin(), moved.end(),
                      out.samples.begin() + static_cast<std::ptrdiff_t>(first + 1));
            if (drop) {
                out.samples.erase(out.samples.begin() + static_cast<std::ptrdiff_t>(lastFree + 1));
            }
        }
    }
    return out;
}

} // namespace openstitch::auto_satin::detail
