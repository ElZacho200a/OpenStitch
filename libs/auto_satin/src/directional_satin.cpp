// SPDX-License-Identifier: Apache-2.0
#include "openstitch/auto_satin/directional_satin.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "contour_ring.hpp"
#include "coverage.hpp"
#include "openstitch/geometry/path.hpp"
#include "openstitch/geometry/polyline.hpp"
#include "orientation_solver.hpp"

namespace openstitch::auto_satin {
namespace {

using detail::kOnEdgeUm;
using detail::leaves_ring;
using detail::length_um;
using detail::longest_inside;
using detail::make_ring;
using detail::OrientationAnchor;
using detail::OrientationConflict;
using detail::OrientationSolution;
using detail::OrientationSolverParams;
using detail::Ring;
using detail::round_um;
using detail::solve_orientation;

constexpr double kEdgeToleranceUm = 500.0; // extrémité de barreau admise jusqu'à 0,5 mm du bord

// Intersection stricte de deux traversées (2 % de marge aux extrémités, comme le comparateur :
// deux voisines qui partagent un point du bord se touchent sans se croiser).
bool crosses(const SkeletonSatinCrossing& p, const SkeletonSatinCrossing& q) {
    const double x1 = p.a.x.value, y1 = p.a.y.value;
    const double rx = p.b.x.value - x1, ry = p.b.y.value - y1;
    const double x3 = q.a.x.value, y3 = q.a.y.value;
    const double wx = q.b.x.value - x3, wy = q.b.y.value - y3;
    const double den = rx * wy - ry * wx;
    if (std::abs(den) < 1e-9) {
        return false;
    }
    const double t = ((x3 - x1) * wy - (y3 - y1) * wx) / den;
    const double u = ((x3 - x1) * ry - (y3 - y1) * rx) / den;
    return t > 0.02 && t < 0.98 && u > 0.02 && u < 0.98;
}

// `c` est-il un doublon de `kept` : il le croise en restant partout à moins de `reach` de lui ?
bool doubles(const SkeletonSatinCrossing& c, const SkeletonSatinCrossing& kept, double reach) {
    const double dx = static_cast<double>(kept.b.x.value) - kept.a.x.value;
    const double dy = static_cast<double>(kept.b.y.value) - kept.a.y.value;
    const double len = std::max(std::hypot(dx, dy), 1.0);
    const auto away = [&](Vec2um p) {
        return std::abs((static_cast<double>(p.x.value) - kept.a.x.value) * dy -
                        (static_cast<double>(p.y.value) - kept.a.y.value) * dx) /
               len;
    };
    return away(c.a) <= reach && away(c.b) <= reach && crosses(c, kept);
}

SkeletonSatinResult refused(std::string message) {
    SkeletonSatinResult result;
    result.diagnostics.messages.push_back("satin directionnel : " + std::move(message));
    return result;
}

struct Endpoint {
    double s{};
    std::size_t bar{};
    int side{}; // 0 : extrémité `a` donnée, 1 : `b`
};

// Contrainte de correspondance : abscisses sur les rails S et T, et la traversée exacte à émettre
// (barreau), ou rien (pointe d'embout : point calculé).
struct Constraint {
    double us{};
    double ut{};
    std::optional<SkeletonSatinCrossing> exact;
    Vec2um pS{}; // barreau : extrémité sur le rail S
    Vec2um pT{}; // barreau : extrémité sur le rail T
};

// Traversée candidate : abscisses sur les deux rails et extrémités correspondantes. `exact` :
// barreau imposé, jamais déplacé.
struct Station {
    double us{};
    double ut{};
    bool exact{false};
    Vec2um pS{};
    Vec2um pT{};
};

constexpr double kThreadUm = 400.0; // largeur d'un fil à broder cousu
constexpr double kPi = 3.14159265358979323846;
// Demi-fenêtre d'estimation de la vitesse de rotation géométrique (comme l'axe en squelette).
constexpr double kCurvatureWindowUm = 1000.0;
// La borne suit la rotation géométrique là où le rayon qu'elle implique dépasse ce multiple de
// la demi-largeur locale : les fils voisins ne s'y croisent pas avant le bord.
constexpr double kFollowRadiusRatio = 1.5;
// Pas de recherche de l'intersection d'une direction corrigée avec un rail.
constexpr double kRailSearchStepUm = 25.0;
// Écart d'orientation sous lequel une traversée garde sa géométrie (seuil `adjusted` du solveur).
constexpr double kAdjustedRad = 0.05 * kPi / 180.0;

double wrap_half_pi(double a) {
    a = std::fmod(a, kPi);
    if (a > kPi / 2.0) {
        a -= kPi;
    } else if (a <= -kPi / 2.0) {
        a += kPi;
    }
    return a;
}

// Abscisse u de [lo, hi] où la droite (M, d) coupe le rail, la plus proche de `u0`. Aucune racine
// dans la fenêtre : la borne où l'écart est le plus faible, et `clamped` est levé (correction
// partielle, géométrie toujours portée par les deux rails).
template <class Rail>
double intersect_rail(const Rail& rail, double mx, double my, double dx, double dy, double u0,
                      double lo, double hi, bool& clamped) {
    const auto f = [&](double u) {
        const Vec2um p = rail(u);
        return (static_cast<double>(p.x.value) - mx) * dy -
               (static_cast<double>(p.y.value) - my) * dx;
    };
    if (!(lo <= hi)) {
        return u0;
    }
    u0 = std::clamp(u0, lo, hi);
    const double f0 = f(u0);
    if (f0 == 0.0) {
        return u0;
    }
    const auto refine = [&](double a, double fa, double b) {
        for (int it = 0; it < 24; ++it) {
            const double mid = 0.5 * (a + b);
            const double fm = f(mid);
            if ((fm < 0.0) == (fa < 0.0) && fm != 0.0) {
                a = mid;
                fa = fm;
            } else {
                b = mid;
            }
        }
        return 0.5 * (a + b);
    };
    double rightU = u0, rightF = f0, leftU = u0, leftF = f0;
    while (rightU < hi || leftU > lo) {
        std::optional<double> found;
        if (rightU < hi) {
            const double next = std::min(hi, rightU + kRailSearchStepUm);
            const double fn = f(next);
            if ((fn < 0.0) != (rightF < 0.0) || fn == 0.0) {
                found = refine(rightU, rightF, next);
            }
            rightU = next;
            rightF = fn;
        }
        if (leftU > lo) {
            const double next = std::max(lo, leftU - kRailSearchStepUm);
            const double fn = f(next);
            if ((fn < 0.0) != (leftF < 0.0) || fn == 0.0) {
                const double cand = refine(leftU, leftF, next);
                if (!found || u0 - cand < *found - u0) {
                    found = cand;
                }
            }
            leftU = next;
            leftF = fn;
        }
        if (found) {
            return std::clamp(*found, lo, hi);
        }
    }
    clamped = true;
    return std::abs(f(lo)) <= std::abs(f(hi)) ? lo : hi;
}

struct RegularizeReport {
    std::size_t reoriented{0};
    std::size_t clamped{0};
    std::size_t conflicts{0};
    double conflict_rate_deg_per_mm{0.0};
};

// Régularisation commune de l'orientation (SATIN-ORIENT-01) : barreaux = ancres exactes, cible =
// orientation géométrique de l'interpolation des abscisses ; chaque traversée corrigée est ensuite
// RECALCULÉE en recoupant les deux rails par la droite de direction corrigée passant par son
// milieu (jamais un angle sans géométrie). Fenêtre de chaque rail : de la traversée précédente
// (déjà recalculée) à la suivante (géométrique), donc correspondance monotone conservée.
template <class RailS, class RailT>
RegularizeReport regularize_stations(std::vector<Station>& st, const RailS& onS, const RailT& onT,
                                     double loS, double loT, double hiS, double hiT,
                                     double rateDegPerMm, double minLength) {
    RegularizeReport report;
    // Entre le premier et le dernier barreau seulement : au-delà, l'embout converge vers sa
    // pointe et sa géométrie (éventail) est imposée par la forme, pas par une orientation.
    std::size_t first = st.size();
    std::size_t last = 0;
    for (std::size_t i = 0; i < st.size(); ++i) {
        if (st[i].exact) {
            first = std::min(first, i);
            last = i;
        }
    }
    std::vector<std::size_t> idx;
    for (std::size_t i = first; i <= last && i < st.size(); ++i) {
        if (st[i].exact || length_um(st[i].pS, st[i].pT) >= std::max(minLength, 1.0)) {
            idx.push_back(i);
        }
    }
    if (idx.size() < 3) {
        return report;
    }
    const std::size_t n = idx.size();
    std::vector<double> s(n, 0.0);
    std::vector<double> target(n, 0.0);
    std::vector<double> mx(n), my(n), half(n);
    std::vector<OrientationAnchor> anchors;
    for (std::size_t k = 0; k < n; ++k) {
        const Station& c = st[idx[k]];
        mx[k] = (static_cast<double>(c.pS.x.value) + c.pT.x.value) / 2.0;
        my[k] = (static_cast<double>(c.pS.y.value) + c.pT.y.value) / 2.0;
        half[k] = length_um(c.pS, c.pT) / 2.0;
        const double raw = std::atan2(static_cast<double>(c.pT.y.value) - c.pS.y.value,
                                      static_cast<double>(c.pT.x.value) - c.pS.x.value);
        if (k == 0) {
            target[k] = raw;
        } else {
            target[k] = target[k - 1] + wrap_half_pi(raw - target[k - 1]);
            s[k] = s[k - 1] + std::hypot(mx[k] - mx[k - 1], my[k] - my[k - 1]);
        }
        if (c.exact) {
            anchors.push_back({k, target[k], 0.0});
        }
    }
    // Cible interpolée (abscisse bornée aux extrémités) pour estimer la rotation géométrique.
    const auto targetAt = [&](double x) {
        x = std::clamp(x, s.front(), s.back());
        const auto it = std::upper_bound(s.begin(), s.end(), x);
        const std::size_t hiK =
            std::min<std::size_t>(static_cast<std::size_t>(it - s.begin()), n - 1);
        const std::size_t loK = hiK == 0 ? 0 : hiK - 1;
        const double ds = s[hiK] - s[loK];
        const double t = ds > 0.0 ? (x - s[loK]) / ds : 0.0;
        return target[loK] + t * (target[hiK] - target[loK]);
    };
    OrientationSolverParams sp;
    sp.max_rate_rad_per_um = rateDegPerMm * kPi / 180.0 / 1000.0;
    std::vector<double> local(n, sp.max_rate_rad_per_um);
    bool varies = false;
    for (std::size_t k = 0; k < n; ++k) {
        const double a = std::max(s.front(), s[k] - kCurvatureWindowUm);
        const double b = std::min(s.back(), s[k] + kCurvatureWindowUm);
        if (b - a <= 0.0) {
            continue;
        }
        const double omega = std::abs(targetAt(b) - targetAt(a)) / (b - a);
        if (omega > 0.0 && 1.0 / omega > kFollowRadiusRatio * std::max(half[k], 1.0)) {
            local[k] = std::max(local[k], omega * 1.1);
        }
        varies = varies || local[k] != sp.max_rate_rad_per_um;
    }
    if (varies) {
        sp.step_rate_rad_per_um.resize(n);
        for (std::size_t k = 0; k < n; ++k) {
            sp.step_rate_rad_per_um[k] = std::min(local[k], local[k == 0 ? 0 : k - 1]);
        }
    }
    const OrientationSolution sol = solve_orientation(s, target, anchors, sp);
    if (sol.angle.size() != n) {
        return report;
    }
    report.conflicts = sol.conflicts.size();
    for (const OrientationConflict& c : sol.conflicts) {
        report.conflict_rate_deg_per_mm = std::max(
            report.conflict_rate_deg_per_mm, c.required_rate_rad_per_um * 180.0 / kPi * 1000.0);
    }
    std::vector<std::optional<double>> corrected(st.size());
    for (std::size_t k = 0; k < n; ++k) {
        if (!st[idx[k]].exact && std::abs(sol.angle[k] - target[k]) > kAdjustedRad) {
            corrected[idx[k]] = sol.angle[k];
        }
    }
    // Fenêtre de chaque rail : de la traversée précédente (déjà recalculée) au prochain barreau
    // (ou à l'embout). Une traversée non corrigée que la précédente a dépassée est recalculée à
    // son orientation cible, dans la même fenêtre : la correspondance reste monotone.
    std::vector<double> boundS(st.size(), hiS);
    std::vector<double> boundT(st.size(), hiT);
    for (std::size_t i = st.size(); i-- > 0;) {
        if (i + 1 < st.size()) {
            boundS[i] = st[i + 1].exact ? st[i + 1].us : boundS[i + 1];
            boundT[i] = st[i + 1].exact ? st[i + 1].ut : boundT[i + 1];
        }
    }
    for (std::size_t i = 0; i < st.size(); ++i) {
        Station& c = st[i];
        if (!c.exact && !corrected[i] && (c.us < loS || c.ut < loT)) {
            // Dépassée par la précédente : son orientation géométrique, recoupée plus loin.
            corrected[i] = std::atan2(static_cast<double>(c.pT.y.value) - c.pS.y.value,
                                      static_cast<double>(c.pT.x.value) - c.pS.x.value);
        }
        if (corrected[i] && !c.exact) {
            const double cx = (static_cast<double>(c.pS.x.value) + c.pT.x.value) / 2.0;
            const double cy = (static_cast<double>(c.pS.y.value) + c.pT.y.value) / 2.0;
            const double dx = std::cos(*corrected[i]);
            const double dy = std::sin(*corrected[i]);
            bool clamped = false;
            const double us =
                intersect_rail(onS, cx, cy, dx, dy, c.us, loS, std::max(loS, boundS[i]), clamped);
            const double ut =
                intersect_rail(onT, cx, cy, dx, dy, c.ut, loT, std::max(loT, boundT[i]), clamped);
            c.us = us;
            c.ut = ut;
            c.pS = onS(us);
            c.pT = onT(ut);
            ++report.reoriented;
            report.clamped += clamped ? 1 : 0;
        }
        loS = std::max(loS, c.us);
        loT = std::max(loT, c.ut);
    }
    return report;
}

} // namespace

Result<SkeletonSatinResult> generate_directional_satin(const geometry::PathSet& curved,
                                                       const SkeletonSatinParameters& params) {
    if (params.bars.empty()) {
        return refused("aucun barreau ; tracez au moins un barreau d'un bord à l'autre");
    }
    if (!curved.holes.empty()) {
        return refused("forme trouée non prise en charge (trou : découper la forme ou choisir "
                       "une autre méthode)");
    }
    const geometry::PathSet region = geometry::flatten_to_polygon(curved, Micrometers{50});
    const auto ring = make_ring(region.outer);
    if (!ring) {
        return refused("contour vide ou dégénéré");
    }
    const double perimeter = ring->perimeter();

    // 1. Projection des extrémités sur le contour. Un objet peut avoir plusieurs morceaux : un
    //    barreau dont les DEUX extrémités sont loin de ce morceau appartient à un autre et est
    //    laissé de côté ; une seule extrémité loin est un défaut.
    std::vector<DirectionalBar> bars;
    std::vector<Endpoint> ends;
    std::size_t elsewhere = 0;
    for (std::size_t k = 0; k < params.bars.size(); ++k) {
        const auto& bar = params.bars[k];
        const auto pa = ring->project(bar.a);
        const auto pb = ring->project(bar.b);
        const bool nearA = pa.second <= kEdgeToleranceUm;
        const bool nearB = pb.second <= kEdgeToleranceUm;
        if (!nearA && !nearB) {
            ++elsewhere;
            continue;
        }
        if (!nearA || !nearB) {
            return refused("le barreau " + std::to_string(k + 1) +
                           " a une extrémité loin du bord (plus de 0,5 mm)");
        }
        // Barreau qui traverse un vide (concavité, espace entre deux jambages) : il sortirait de
        // la forme ; refus nommé plutôt qu'un échec d'enchaînement incompréhensible.
        const double mx = (static_cast<double>(bar.a.x.value) + bar.b.x.value) / 2.0;
        const double my = (static_cast<double>(bar.a.y.value) + bar.b.y.value) / 2.0;
        if (leaves_ring(*ring, bar.a, bar.b) || !ring->contains(mx, my)) {
            return refused("le barreau " + std::to_string(k + 1) +
                           " traverse un vide (il sort de la forme entre ses deux extrémités)");
        }
        const std::size_t index = bars.size();
        bars.push_back(bar);
        ends.push_back({pa.first, index, 0});
        ends.push_back({pb.first, index, 1});
    }
    if (bars.empty()) {
        return refused(elsewhere > 0 ? "aucun barreau sur ce morceau de la forme"
                                     : "aucun barreau ; tracez au moins un barreau d'un bord "
                                       "à l'autre");
    }
    // total-order-ok: (abscisse, barreau, cote) unique par extremite
    std::sort(ends.begin(), ends.end(), [](const Endpoint& l, const Endpoint& r) {
        return std::tie(l.s, l.bar, l.side) < std::tie(r.s, r.bar, r.side);
    });
    for (std::size_t i = 0; i + 1 < ends.size(); ++i) {
        if (ends[i + 1].s - ends[i].s < 1.0) {
            return refused("deux barreaux partagent une extrémité");
        }
    }
    // Même contrôle à travers l'origine du contour (abscisse 0 = périmètre).
    if (ends.front().s + perimeter - ends.back().s < 1.0) {
        return refused("deux barreaux partagent une extrémité");
    }

    // 2. Motif en échelle : rotation r telle que ends[r+j] et ends[r+2n-1-j] soient le même
    //    barreau pour tout j < n. Le premier r valide (ordre déterministe) est retenu.
    const std::size_t n = bars.size();
    const std::size_t m = 2 * n;
    //    Deux rotations sont valides (r et r + n : les deux sens de la colonne) ; on garde celle
    //    qui commence par le barreau de plus petit indice, indépendante du sommet d'origine du
    //    contour (le sens de couture ne dépend pas de la numérotation des sommets).
    std::optional<std::size_t> rotation;
    for (std::size_t r = 0; r < m; ++r) {
        bool ok = true;
        for (std::size_t j = 0; j < n && ok; ++j) {
            ok = ends[(r + j) % m].bar == ends[(r + m - 1 - j) % m].bar;
        }
        if (ok && (!rotation || ends[r].bar < ends[*rotation].bar ||
                   (ends[r].bar == ends[*rotation].bar && ends[r].side < ends[*rotation].side))) {
            rotation = r;
        }
    }
    if (!rotation) {
        return refused("barreaux croisés ou qui ne s'enchaînent pas en une seule colonne "
                       "(ils doivent se suivre d'un bout à l'autre de la forme)");
    }
    const std::size_t r = *rotation;
    // Rail S : extrémités ends[r..r+n-1], parcourues dans le sens du contour ; rail T : leurs
    // vis-à-vis, parcourus en sens inverse. Bar j (ordre de couture) = ends[r+j].bar.
    const auto sEnd = [&](std::size_t j) { return ends[(r + j) % m]; };
    const auto tEnd = [&](std::size_t j) { return ends[(r + m - 1 - j) % m]; };
    const auto forward = [&](double from, double to) {
        const double d = std::fmod(to - from + perimeter, perimeter);
        return d < 0.0 ? d + perimeter : d;
    };
    const bool startTerminal = bars[sEnd(0).bar].terminal;
    const bool endTerminal = bars[sEnd(n - 1).bar].terminal;
    // Embouts : milieu de l'arc libre entre T1 et S1 (départ) et entre Sn et Tn (arrivée).
    const double capStart = tEnd(0).s + forward(tEnd(0).s, sEnd(0).s) / 2.0;
    const double capEnd = sEnd(n - 1).s + forward(sEnd(n - 1).s, tEnd(n - 1).s) / 2.0;
    const double originS = startTerminal ? sEnd(0).s : capStart;
    const double originT = startTerminal ? tEnd(0).s : capStart;
    const auto onS = [&](double u) { return ring->at(originS + u); };
    const auto onT = [&](double u) { return ring->at(originT - u); };
    const auto alongS = [&](double s) { return forward(originS, s); };
    const auto alongT = [&](double s) { return forward(s, originT); };

    // Bord A = celui qui porte le plus d'extrémités `a` données (à égalité : S).
    std::size_t aOnS = 0;
    for (std::size_t j = 0; j < n; ++j) {
        aOnS += sEnd(j).side == 0 ? 1 : 0;
    }
    const bool sIsA = 2 * aOnS >= n;
    const auto crossing = [&](Vec2um onRailS, Vec2um onRailT) {
        return sIsA ? SkeletonSatinCrossing{onRailS, onRailT}
                    : SkeletonSatinCrossing{onRailT, onRailS};
    };

    std::vector<Constraint> constraints;
    if (!startTerminal) {
        constraints.push_back({0.0, 0.0, std::nullopt, {}, {}});
    }
    for (std::size_t j = 0; j < n; ++j) {
        const auto& bar = bars[sEnd(j).bar];
        // Le barreau est émis tel que donné (exact) ; son extrémité côté S est celle de sEnd(j).
        const Vec2um pS = sEnd(j).side == 0 ? bar.a : bar.b;
        const Vec2um pT = sEnd(j).side == 0 ? bar.b : bar.a;
        constraints.push_back({alongS(sEnd(j).s), alongT(tEnd(j).s), crossing(pS, pT), pS, pT});
    }
    if (!endTerminal) {
        constraints.push_back({alongS(capEnd), alongT(capEnd), std::nullopt, {}, {}});
    }

    // 3. Stations : progression linéaire des abscisses sur les deux rails entre contraintes.
    std::vector<Station> stations;
    const double spacing = std::max(50.0, static_cast<double>(params.spacing.value));
    const double minLength = std::max(0.0, static_cast<double>(params.min_thread_length.value));
    for (std::size_t i = 0; i < constraints.size(); ++i) {
        const auto& c0 = constraints[i];
        if (c0.exact) {
            stations.push_back({c0.us, c0.ut, true, c0.pS, c0.pT});
        }
        // Pointe d'embout : les deux rails y partent du même point, fil de longueur nulle, jamais
        // émis (par construction, pas un défaut).
        if (i + 1 == constraints.size()) {
            break;
        }
        const auto& c1 = constraints[i + 1];
        const double dS = c1.us - c0.us;
        const double dT = c1.ut - c0.ut;
        const auto steps = static_cast<std::size_t>(
            std::max(1.0, std::ceil(std::max(std::abs(dS), std::abs(dT)) / spacing)));
        for (std::size_t k = 1; k < steps; ++k) {
            const double t = static_cast<double>(k) / static_cast<double>(steps);
            const double us = c0.us + t * dS;
            const double ut = c0.ut + t * dT;
            stations.push_back({us, ut, false, onS(us), onT(ut)});
        }
    }

    SkeletonSatinResult result;
    auto& diagnostics = result.diagnostics;
    // 3 bis. Régularisation commune de l'orientation, barreaux en ancres exactes.
    RegularizeReport regularized;
    if (params.directional_max_rate_deg_per_mm > 0.0) {
        regularized =
            regularize_stations(stations, onS, onT, constraints.front().us, constraints.front().ut,
                                constraints.back().us, constraints.back().ut,
                                params.directional_max_rate_deg_per_mm, minLength);
    }

    diagnostics.orientation_adjusted = static_cast<int>(regularized.reoriented);
    diagnostics.orientation_partial = static_cast<int>(regularized.clamped);

    SkeletonSatinColumn column;
    int trimmed = 0;
    int doubled = 0;
    std::vector<bool> fixed; // barreau imposé, par traversée émise
    const double reach = std::max(spacing, kThreadUm);
    const auto emit = [&](SkeletonSatinCrossing c, bool imposed) {
        if (!imposed) {
            // Fil qui survole un creux du contour : arrêté au bord du creux, et compté.
            if (leaves_ring(*ring, c.a, c.b)) {
                if (const auto part = longest_inside(*ring, c.a, c.b)) {
                    c = {part->first, part->second};
                    ++trimmed;
                }
            }
            if (length_um(c.a, c.b) < minLength) {
                ++diagnostics.too_short;
                return;
            }
            // Fil qui longe le contour (embout plat : de la pointe aux coins) : largeur nulle,
            // il ne couvre rien. Écarté comme un fil trop court, pas compté comme défaut. Critère :
            // le quart, le milieu et les trois quarts du fil sont sur le bord (à 0,1 mm près) ; un
            // point sur le bord est ambigu pour un test pair-impair, d'où l'absence de ce test.
            const auto along = [&](double t) {
                return Vec2um{Micrometers{round_um(c.a.x.value + t * (c.b.x.value - c.a.x.value))},
                              Micrometers{round_um(c.a.y.value + t * (c.b.y.value - c.a.y.value))}};
            };
            if (ring->project(along(0.25)).second <= kOnEdgeUm &&
                ring->project(along(0.5)).second <= kOnEdgeUm &&
                ring->project(along(0.75)).second <= kOnEdgeUm) {
                ++diagnostics.too_short;
                return;
            }
        }
        // Le long de la paroi d'un creux, les fils se confondent et se croisent : un doublon ne
        // couvre rien de plus. Un barreau, lui, reste toujours.
        while (!column.crossings.empty() && doubles(c, column.crossings.back(), reach)) {
            if (!imposed) {
                ++doubled;
                return;
            }
            if (fixed.back()) {
                break;
            }
            column.crossings.pop_back();
            fixed.pop_back();
            ++doubled;
        }
        column.crossings.push_back(c);
        fixed.push_back(imposed);
    };
    for (const Station& st : stations) {
        emit(crossing(st.pS, st.pT), st.exact);
    }

    // 4. Contrôle : jamais de correction silencieuse.
    int crossed = 0;
    for (std::size_t i = 0; i < column.crossings.size(); ++i) {
        const auto& c = column.crossings[i];
        const double mx = (static_cast<double>(c.a.x.value) + c.b.x.value) / 2.0;
        const double my = (static_cast<double>(c.a.y.value) + c.b.y.value) / 2.0;
        const Vec2um mid{Micrometers{round_um(mx)}, Micrometers{round_um(my)}};
        if ((!ring->contains(mx, my) && ring->project(mid).second > kOnEdgeUm) ||
            leaves_ring(*ring, c.a, c.b)) {
            ++diagnostics.outside_samples;
        }
        if (i > 0 && crosses(column.crossings[i - 1], c)) {
            ++crossed;
        }
    }
    if (crossed > 0) {
        diagnostics.messages.push_back(
            "satin directionnel : " + std::to_string(crossed) +
            " paire(s) de traversées voisines se croisent (barreaux trop inclinés l'un vers "
            "l'autre ; ajoutez un barreau intermédiaire)");
    }
    if (doubled > 0) {
        diagnostics.messages.push_back("satin directionnel : " + std::to_string(doubled) +
                                       " traversée(s) en double écartée(s) le long d'un creux");
    }
    if (trimmed > 0) {
        diagnostics.messages.push_back("satin directionnel : " + std::to_string(trimmed) +
                                       " traversée(s) arrêtée(s) au bord d'un creux de la forme");
    }
    if (diagnostics.outside_samples > 0) {
        diagnostics.messages.push_back(
            "satin directionnel : " + std::to_string(diagnostics.outside_samples) +
            " traversée(s) sortent de la forme (concavité entre deux barreaux ; ajoutez un "
            "barreau)");
    }
    if (regularized.conflicts > 0) {
        const double rate = regularized.conflict_rate_deg_per_mm;
        diagnostics.messages.push_back(
            "satin directionnel : " + std::to_string(regularized.conflicts) +
            " paire(s) de barreaux imposent une rotation plus rapide que la borne (jusqu'à " +
            (std::isfinite(rate) && rate < 1000.0
                 ? std::to_string(static_cast<int>(std::lround(rate)))
                 : std::string("plus de 1000")) +
            " °/mm) : rotation répartie entre ces barreaux seulement");
    }
    if (elsewhere > 0) {
        diagnostics.messages.push_back("satin directionnel : " + std::to_string(elsewhere) +
                                       " barreau(x) appartiennent à un autre morceau de la forme");
    }
    if (!params.guides.empty()) {
        ++diagnostics.orphan_guides;
        diagnostics.messages.push_back(
            "satin directionnel : " + std::to_string(params.guides.size()) +
            " guide(s) d'orientation sans barreau ignoré(s)");
    }
    for (std::size_t j = 1; j + 1 < n; ++j) {
        if (bars[sEnd(j).bar].terminal) {
            diagnostics.messages.push_back("satin directionnel : un barreau terminal au milieu "
                                           "de la colonne est traité comme un barreau ordinaire");
            break;
        }
    }
    if (startTerminal || endTerminal) {
        diagnostics.messages.push_back("satin directionnel : la zone au-delà d'un barreau "
                                       "terminal n'est pas cousue");
    }
    if (column.crossings.size() < 2) {
        diagnostics.messages.push_back("satin directionnel : moins de deux traversées");
        return result;
    }
    std::vector<Vec2um> axis;
    axis.reserve(column.crossings.size());
    for (const auto& c : column.crossings) {
        axis.push_back(Vec2um{Micrometers{(c.a.x.value + c.b.x.value) / 2},
                              Micrometers{(c.a.y.value + c.b.y.value) / 2}});
    }
    result.columns.push_back(std::move(column));
    result.axes.push_back(std::move(axis));
    diagnostics.pieces = 1;
    if (params.measure_coverage) {
        detail::measure_coverage(region, result);
    }
    return result;
}

} // namespace openstitch::auto_satin
