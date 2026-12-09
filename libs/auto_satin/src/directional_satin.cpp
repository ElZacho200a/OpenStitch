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

#include "coverage.hpp"
#include "openstitch/geometry/path.hpp"
#include "openstitch/geometry/polyline.hpp"
#include "orientation_solver.hpp"

namespace openstitch::auto_satin {
namespace {

using detail::OrientationAnchor;
using detail::OrientationConflict;
using detail::OrientationSolution;
using detail::OrientationSolverParams;
using detail::solve_orientation;

constexpr double kEdgeToleranceUm = 500.0; // extrémité de barreau admise jusqu'à 0,5 mm du bord
constexpr double kOnEdgeUm = 100.0;        // milieu de fil à moins de 0,1 mm du bord : sur le bord

std::int32_t round_um(double v) {
    constexpr double kMax = static_cast<double>(std::numeric_limits<std::int32_t>::max());
    constexpr double kMin = static_cast<double>(std::numeric_limits<std::int32_t>::min());
    return static_cast<std::int32_t>(std::lround(std::clamp(v, kMin, kMax)));
}

// Contour extérieur aplati, parcouru dans le sens trigonométrique (déterminisme), avec ses
// abscisses curvilignes cumulées (`cumulative[i]` = longueur jusqu'au sommet i ; le dernier
// élément est le périmètre, fermeture comprise).
struct Ring {
    std::vector<Vec2um> pts;
    std::vector<double> cumulative;
    [[nodiscard]] double perimeter() const { return cumulative.back(); }

    [[nodiscard]] Vec2um at(double s) const {
        const double p = perimeter();
        s = std::fmod(s, p);
        if (s < 0.0) {
            s += p;
        }
        const auto it = std::upper_bound(cumulative.begin(), cumulative.end(), s);
        const std::size_t i = std::min<std::size_t>(
            static_cast<std::size_t>(std::max<std::ptrdiff_t>(it - cumulative.begin() - 1, 0)),
            pts.size() - 1);
        const Vec2um a = pts[i];
        const Vec2um b = pts[(i + 1) % pts.size()];
        const double len = cumulative[i + 1] - cumulative[i];
        const double t = len > 0.0 ? (s - cumulative[i]) / len : 0.0;
        return Vec2um{Micrometers{round_um(a.x.value + t * (b.x.value - a.x.value))},
                      Micrometers{round_um(a.y.value + t * (b.y.value - a.y.value))}};
    }

    // Abscisse du point du contour le plus proche de `p`, et sa distance.
    [[nodiscard]] std::pair<double, double> project(Vec2um p) const {
        double bestS = 0.0;
        double bestD = std::numeric_limits<double>::infinity();
        for (std::size_t i = 0; i < pts.size(); ++i) {
            const Vec2um a = pts[i];
            const Vec2um b = pts[(i + 1) % pts.size()];
            const double dx = static_cast<double>(b.x.value) - a.x.value;
            const double dy = static_cast<double>(b.y.value) - a.y.value;
            const double len2 = dx * dx + dy * dy;
            double t = len2 > 0.0 ? ((static_cast<double>(p.x.value) - a.x.value) * dx +
                                     (static_cast<double>(p.y.value) - a.y.value) * dy) /
                                        len2
                                  : 0.0;
            t = std::clamp(t, 0.0, 1.0);
            const double qx = a.x.value + t * dx;
            const double qy = a.y.value + t * dy;
            const double d = std::hypot(p.x.value - qx, p.y.value - qy);
            if (d < bestD) {
                bestD = d;
                bestS = cumulative[i] + t * std::sqrt(len2);
            }
        }
        return {bestS, bestD};
    }

    [[nodiscard]] bool contains(double x, double y) const {
        bool in = false;
        const std::size_t n = pts.size();
        for (std::size_t i = 0, j = n - 1; i < n; j = i++) {
            const double xi = pts[i].x.value, yi = pts[i].y.value;
            const double xj = pts[j].x.value, yj = pts[j].y.value;
            if ((yi > y) != (yj > y) && x < (xj - xi) * (y - yi) / (yj - yi) + xi) {
                in = !in;
            }
        }
        return in;
    }
};

std::optional<Ring> make_ring(const geometry::Path& outer) {
    Ring ring;
    for (const auto& node : outer.nodes) {
        if (ring.pts.empty() || ring.pts.back() != node.pos) {
            ring.pts.push_back(node.pos);
        }
    }
    if (ring.pts.size() >= 2 && ring.pts.front() == ring.pts.back()) {
        ring.pts.pop_back();
    }
    if (ring.pts.size() < 3) {
        return std::nullopt;
    }
    double area = 0.0;
    for (std::size_t i = 0; i < ring.pts.size(); ++i) {
        const Vec2um a = ring.pts[i];
        const Vec2um b = ring.pts[(i + 1) % ring.pts.size()];
        area +=
            static_cast<double>(a.x.value) * b.y.value - static_cast<double>(b.x.value) * a.y.value;
    }
    if (area < 0.0) {
        std::reverse(ring.pts.begin(), ring.pts.end());
    }
    ring.cumulative.assign(1, 0.0);
    for (std::size_t i = 0; i < ring.pts.size(); ++i) {
        const Vec2um a = ring.pts[i];
        const Vec2um b = ring.pts[(i + 1) % ring.pts.size()];
        ring.cumulative.push_back(ring.cumulative.back() +
                                  std::hypot(static_cast<double>(b.x.value) - a.x.value,
                                             static_cast<double>(b.y.value) - a.y.value));
    }
    if (ring.perimeter() <= 0.0) {
        return std::nullopt;
    }
    return ring;
}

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

double length_um(Vec2um a, Vec2um b) {
    return std::hypot(static_cast<double>(b.x.value) - a.x.value,
                      static_cast<double>(b.y.value) - a.y.value);
}

// Le fil coupe-t-il le contour loin de ses extrémités (il sort de la forme puis y rentre) ?
bool leaves_ring(const Ring& ring, const SkeletonSatinCrossing& c) {
    const double length = length_um(c.a, c.b);
    if (length <= 2.0 * kOnEdgeUm) {
        return false;
    }
    const double rx = static_cast<double>(c.b.x.value) - c.a.x.value;
    const double ry = static_cast<double>(c.b.y.value) - c.a.y.value;
    for (std::size_t i = 0; i < ring.pts.size(); ++i) {
        const Vec2um p = ring.pts[i];
        const Vec2um q = ring.pts[(i + 1) % ring.pts.size()];
        const double sx = static_cast<double>(q.x.value) - p.x.value;
        const double sy = static_cast<double>(q.y.value) - p.y.value;
        const double den = rx * sy - ry * sx;
        if (std::abs(den) < 1e-9) {
            continue;
        }
        const double wx = static_cast<double>(p.x.value) - c.a.x.value;
        const double wy = static_cast<double>(p.y.value) - c.a.y.value;
        const double t = (wx * sy - wy * sx) / den; // le long du fil
        const double u = (wx * ry - wy * rx) / den; // le long du segment de contour
        if (u >= 0.0 && u <= 1.0 && t * length > kOnEdgeUm && (1.0 - t) * length > kOnEdgeUm) {
            return true;
        }
    }
    return false;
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
        if (leaves_ring(*ring, SkeletonSatinCrossing{bar.a, bar.b}) || !ring->contains(mx, my)) {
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
    const auto emit = [&](const SkeletonSatinCrossing& c, bool imposed) {
        if (!imposed) {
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
        column.crossings.push_back(c);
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
            leaves_ring(*ring, c)) {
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
    if (diagnostics.outside_samples > 0) {
        diagnostics.messages.push_back(
            "satin directionnel : " + std::to_string(diagnostics.outside_samples) +
            " traversée(s) sortent de la forme (concavité entre deux barreaux ; ajoutez un "
            "barreau)");
    }
    if (regularized.conflicts > 0) {
        const double r = regularized.conflict_rate_deg_per_mm;
        diagnostics.messages.push_back(
            "satin directionnel : " + std::to_string(regularized.conflicts) +
            " paire(s) de barreaux imposent une rotation plus rapide que la borne (jusqu'à " +
            (std::isfinite(r) && r < 1000.0 ? std::to_string(static_cast<int>(std::lround(r)))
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
