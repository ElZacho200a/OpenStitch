// SPDX-License-Identifier: Apache-2.0
#include "openstitch/auto_satin/skeleton_satin.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <iterator>
#include <limits>
#include <list>
#include <map>
#include <mutex>
#include <numbers>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>

#include "axis.hpp"
#include "axis_sampler.hpp"
#include "chord.hpp"
#include "coverage.hpp"
#include "geometry_detail.hpp"
#include "medial_axis.hpp"
#include "openstitch/auto_satin/directional_satin.hpp"
#include "openstitch/auto_satin/graph_cleanup.hpp"
#include "openstitch/auto_satin/guided_satin.hpp"
#include "openstitch/auto_satin/medial_axis_satin.hpp"
#include "openstitch/auto_satin/parallel_sweep.hpp"
#include "openstitch/geometry/moments.hpp"
#include "openstitch/geometry/polyline.hpp"
#include "openstitch/geometry/simplify.hpp"
#include "orientation.hpp"

namespace openstitch::auto_satin {

namespace {

using detail::Axis;
using detail::AxisParams;
using detail::ChordInterval;
using detail::OrientationKeys;
using detail::P2;
using detail::Poly;
using detail::SamplerContext;
using detail::SamplerParams;

P2 to_p2(Vec2um v) {
    return {static_cast<double>(v.x.value), static_cast<double>(v.y.value)};
}

Vec2um to_um(P2 p) {
    return Vec2um{Micrometers{static_cast<std::int32_t>(std::lround(p.x))},
                  Micrometers{static_cast<std::int32_t>(std::lround(p.y))}};
}

// Éventail à la jonction de deux pièces. Un coude coupé en deux pièces perd la rotation
// qui se produit juste à la coupe : la dernière corde de la première pièce et la première
// de la suivante diffèrent de l'angle de virage et le secteur entre elles resterait sans
// fil. On y ajoute des cordes autour du point de coupe, l'angle suivant la rotation de la
// tangente, avec un pas angulaire tel que l'écart au bord extérieur vaut ρ.
std::vector<SkeletonSatinCrossing> junction_fan(const std::vector<Poly>& polys,
                                                const detail::AxisSample& prev,
                                                const detail::AxisSample& next,
                                                const SamplerParams& sp) {
    std::vector<SkeletonSatinCrossing> out;
    constexpr double kPi = 3.14159265358979323846;
    double turn = next.alpha - prev.alpha;
    while (turn > kPi) {
        turn -= 2.0 * kPi;
    }
    while (turn <= -kPi) {
        turn += 2.0 * kPi;
    }
    if (std::abs(turn) < 3.0 * kPi / 180.0) {
        return out;
    }
    const P2 mid{0.5 * (prev.p.x + next.p.x), 0.5 * (prev.p.y + next.p.y)};
    double theta = 0.0;
    int guard = 0;
    while (guard++ < 2000) {
        const double g = prev.g + theta;
        const P2 u{std::cos(g), std::sin(g)};
        const auto chord = chord_through(polys, mid, u, sp.tolerance_um);
        double reach = 500.0;
        if (chord) {
            reach = std::max({-chord->t_lo, chord->t_hi, 200.0});
        }
        theta += std::clamp(sp.spacing_um / reach, 0.005, 0.2) * (turn > 0.0 ? 1.0 : -1.0);
        if (std::abs(theta) >= std::abs(turn)) {
            break;
        }
        const double g2 = prev.g + theta;
        const P2 u2{std::cos(g2), std::sin(g2)};
        const auto c2 = chord_through(polys, mid, u2, sp.tolerance_um);
        if (!c2 || c2->length() < sp.min_chord_um) {
            continue;
        }
        // Seul le côté EXTÉRIEUR du virage est couvert par l'éventail : du côté intérieur,
        // les cordes se croiseraient (centre de rotation) et les cordes régulières des
        // pièces suffisent. La corde part donc d'un léger retrait côté intérieur.
        const double alphaMid = prev.alpha + theta;
        const P2 nLeft{-std::sin(alphaMid), std::cos(alphaMid)};
        const double outerSign = turn > 0.0 ? -1.0 : 1.0; // tourner à gauche : extérieur = droite
        const double along = (u2.x * nLeft.x + u2.y * nLeft.y) * outerSign >= 0.0 ? 1.0 : -1.0;
        const double tOuter = along > 0.0 ? c2->t_hi : -c2->t_lo;
        const double tInner = along > 0.0 ? -c2->t_lo : c2->t_hi;
        constexpr double kOverlap = 150.0;
        const double back = std::min(kOverlap, std::max(tInner, 0.0));
        if (tOuter + back < sp.min_chord_um) {
            continue;
        }
        const P2 dir{u2.x * along, u2.y * along};
        const P2 outerEnd{mid.x + dir.x * tOuter, mid.y + dir.y * tOuter};
        const P2 innerEnd{mid.x - dir.x * back, mid.y - dir.y * back};
        // Convention des traversées : a = côté droit, b = côté gauche de l'axe.
        const bool outerIsRight = outerSign < 0.0;
        out.push_back(outerIsRight ? SkeletonSatinCrossing{to_um(outerEnd), to_um(innerEnd)}
                                   : SkeletonSatinCrossing{to_um(innerEnd), to_um(outerEnd)});
    }
    return out;
}

// Intersection stricte de deux segments [p,p+r] et [q,q+w] : paramètres (t, u) si elle
// existe dans les deux intérieurs, sinon rien.
std::optional<std::pair<double, double>> segment_hit(P2 p, P2 r, P2 q, P2 w) {
    const double den = r.x * w.y - r.y * w.x;
    if (std::abs(den) < 1e-9) {
        return std::nullopt;
    }
    const double t = ((q.x - p.x) * w.y - (q.y - p.y) * w.x) / den;
    const double u = ((q.x - p.x) * r.y - (q.y - p.y) * r.x) / den;
    constexpr double kEps = 1e-6;
    if (t <= kEps || t >= 1.0 - kEps || u <= kEps || u >= 1.0 - kEps) {
        return std::nullopt;
    }
    return std::make_pair(t, u);
}

// Aucune corde ne doit en couper une autre : un croisement est du fil cousu en double
// et un nœud visible. Chaque corde est bornée, depuis son point d'axe, au premier
// croisement rencontré de chaque côté (les deux cordes concernées s'arrêtent au point
// de croisement). Les cordes devenues plus courtes que `min_len` sont retirées.
// Rend le nombre de cordes raccourcies.
int trim_crossings(std::vector<SkeletonSatinCrossing>& chords, const std::vector<P2>& axisPoints,
                   double min_len, double min_sep, bool closedRing) {
    const std::size_t n = chords.size();
    // Au-delà, la passe (quadratique, itérée) coûterait plus qu'elle ne vaut : une colonne de
    // plus de 6000 cordes (≈ 2,4 m de bord à 0,4 mm) n'a pas de cas d'usage.
    constexpr std::size_t kMaxChordsForTrim = 6000;
    if (n < 3 || n > kMaxChordsForTrim) {
        return 0;
    }
    // Chaque corde passe par son échantillon d'axe : on le retrouve comme l'intersection
    // de la corde avec la polyligne d'axe (milieu de corde à défaut, bouts prolongés).
    std::vector<P2> a(n), d(n), origin(n);
    std::vector<double> originT(n, 0.5);
    for (std::size_t i = 0; i < n; ++i) {
        a[i] = to_p2(chords[i].a);
        d[i] = to_p2(chords[i].b) - a[i];
        double best = 0.5;
        bool found = false;
        for (std::size_t k = 0; k + 1 < axisPoints.size(); ++k) {
            const P2 q = axisPoints[k];
            const P2 w = axisPoints[k + 1] - q;
            const double den = d[i].x * w.y - d[i].y * w.x;
            if (std::abs(den) < 1e-9) {
                continue;
            }
            const double t = ((q.x - a[i].x) * w.y - (q.y - a[i].y) * w.x) / den;
            const double u = ((q.x - a[i].x) * d[i].y - (q.y - a[i].y) * d[i].x) / den;
            if (t >= 0.0 && t <= 1.0 && u >= 0.0 && u <= 1.0) {
                best = t;
                found = true;
                break;
            }
        }
        originT[i] = found ? best : 0.5;
        origin[i] = a[i] + d[i] * originT[i];
    }
    std::vector<double> lo(n, 0.0), hi(n, 1.0); // bornes de t gardées
    std::vector<double> len(n);
    for (std::size_t i = 0; i < n; ++i) {
        len[i] = std::hypot(d[i].x, d[i].y);
    }
    // À chaque croisement, une seule des deux cordes est raccourcie : celle qui s'étend le
    // plus loin de son point d'axe avant de croiser (la corde qui déborde). L'autre reste
    // entière, donc elle continue de couvrir la zone ; on itère car raccourcir une corde
    // peut en libérer une autre.
    for (int round = 0; round < 40; ++round) {
        std::vector<double> nlo = lo, nhi = hi;
        bool any = false;
        for (std::size_t i = 0; i < n; ++i) {
            const P2 pi = a[i] + d[i] * lo[i];
            const P2 ri = d[i] * (hi[i] - lo[i]);
            const double minx = std::min(pi.x, pi.x + ri.x), maxx = std::max(pi.x, pi.x + ri.x);
            const double miny = std::min(pi.y, pi.y + ri.y), maxy = std::max(pi.y, pi.y + ri.y);
            for (std::size_t j = i + 1; j < n; ++j) {
                if (closedRing && (j == n - 1 && i == 0)) {
                    continue; // la clôture duplique la première corde
                }
                const P2 pj = a[j] + d[j] * lo[j];
                const P2 rj = d[j] * (hi[j] - lo[j]);
                if (std::min(pj.x, pj.x + rj.x) > maxx || std::max(pj.x, pj.x + rj.x) < minx ||
                    std::min(pj.y, pj.y + rj.y) > maxy || std::max(pj.y, pj.y + rj.y) < miny) {
                    continue;
                }
                const auto hit = segment_hit(pi, ri, pj, rj);
                if (!hit) {
                    continue;
                }
                const double ti = lo[i] + hit->first * (hi[i] - lo[i]);
                const double tj = lo[j] + hit->second * (hi[j] - lo[j]);
                const double di = std::abs(ti - originT[i]) * len[i];
                const double dj = std::abs(tj - originT[j]) * len[j];
                const bool victimI = di >= dj;
                const std::size_t v = victimI ? i : j;
                const double tv = victimI ? ti : tj;
                if (tv > originT[v]) {
                    nhi[v] = std::min(nhi[v], tv);
                } else {
                    nlo[v] = std::max(nlo[v], tv);
                }
                any = true;
            }
        }
        if (!any) {
            break;
        }
        lo = std::move(nlo);
        hi = std::move(nhi);
    }
    int trimmed = 0;
    std::vector<SkeletonSatinCrossing> kept;
    kept.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        if (lo[i] > 0.0 || hi[i] < 1.0) {
            ++trimmed;
        }
        const P2 na = a[i] + d[i] * lo[i];
        const P2 nb = a[i] + d[i] * hi[i];
        const double keptLen = std::hypot(nb.x - na.x, nb.y - na.y);
        if (keptLen < min_len) {
            continue;
        }
        kept.push_back(
            {lo[i] > 0.0 ? to_um(na) : chords[i].a, hi[i] < 1.0 ? to_um(nb) : chords[i].b});
    }
    chords = std::move(kept);
    // Deux cordes quasi confondues (recouvrement de cellules, pièces voisines) ne servent
    // qu'à coudre deux fois au même endroit : la plus courte est retirée. Un arrondi au
    // micromètre les ferait sinon se croiser sous un angle infime.
    const auto lineDist = [](P2 p, P2 q0, P2 q1) {
        const P2 w = q1 - q0;
        const double L = std::hypot(w.x, w.y);
        return L < 1e-9 ? std::hypot(p.x - q0.x, p.y - q0.y)
                        : std::abs((p.x - q0.x) * w.y - (p.y - q0.y) * w.x) / L;
    };
    std::vector<char> drop(chords.size(), 0);
    for (std::size_t i = 0; i < chords.size(); ++i) {
        if (drop[i]) {
            continue;
        }
        for (std::size_t j = i + 1; j < chords.size() && j <= i + 4; ++j) {
            if (drop[j]) {
                continue;
            }
            const P2 ai = to_p2(chords[i].a), bi = to_p2(chords[i].b);
            const P2 aj = to_p2(chords[j].a), bj = to_p2(chords[j].b);
            const double li = std::hypot(bi.x - ai.x, bi.y - ai.y);
            const double lj = std::hypot(bj.x - aj.x, bj.y - aj.y);
            const bool jShorter = lj <= li;
            const P2 s0 = jShorter ? aj : ai, s1 = jShorter ? bj : bi;
            const P2 l0 = jShorter ? ai : aj, l1 = jShorter ? bi : bj;
            if (lineDist(s0, l0, l1) < min_sep && lineDist(s1, l0, l1) < min_sep) {
                drop[jShorter ? j : i] = 1;
                if (!jShorter) {
                    break;
                }
            }
        }
    }
    std::vector<SkeletonSatinCrossing> unique;
    unique.reserve(chords.size());
    for (std::size_t i = 0; i < chords.size(); ++i) {
        if (!drop[i]) {
            unique.push_back(chords[i]);
        }
    }
    chords = std::move(unique);
    return trimmed;
}

// Chaîne d'arêtes du squelette entre deux nœuds qui ne sont pas des
// continuations : les nœuds de degré 2 ne sont pas des coupures.
struct Chain {
    std::vector<P2> points;
    std::vector<double> radii;
    bool free_start{false}; // le début est une extrémité libre (prolongée jusqu'au bord)
    bool free_end{false};
    bool closed{false}; // cycle sans extrémité (anneau) : axe périodique
};

std::vector<Chain> build_chains(const SkeletonGraph& g, SkeletonSatinDiagnostics& diag) {
    std::vector<Chain> chains;
    const std::size_t nodeCount = g.nodes.size();
    std::map<std::uint32_t, std::size_t> index;
    for (std::size_t i = 0; i < nodeCount; ++i) {
        index[g.nodes[i].id] = i;
    }
    // Arêtes incidentes à chaque nœud : (indice d'arête, vrai si le nœud est son `from`).
    std::vector<std::vector<std::pair<std::size_t, bool>>> incident(nodeCount);
    for (std::size_t e = 0; e < g.edges.size(); ++e) {
        incident[index.at(g.edges[e].from)].push_back({e, true});
        incident[index.at(g.edges[e].to)].push_back({e, false});
    }
    std::vector<char> used(g.edges.size(), 0);

    const auto append = [&](Chain& c, const SkeletonEdge& e, bool forward, bool skipFirst) {
        std::vector<P2> pts;
        std::vector<double> rad;
        pts.reserve(e.centerline.size());
        for (std::size_t i = 0; i < e.centerline.size(); ++i) {
            pts.push_back(to_p2(e.centerline[i]));
            rad.push_back(i < e.local_radii_um.size() ? e.local_radii_um[i] : 0.0);
        }
        if (!forward) {
            std::reverse(pts.begin(), pts.end());
            std::reverse(rad.begin(), rad.end());
        }
        const std::size_t from = skipFirst && !pts.empty() ? 1 : 0;
        c.points.insert(c.points.end(), pts.begin() + static_cast<std::ptrdiff_t>(from), pts.end());
        c.radii.insert(c.radii.end(), rad.begin() + static_cast<std::ptrdiff_t>(from), rad.end());
    };

    for (std::size_t n = 0; n < nodeCount; ++n) {
        const SkeletonNodeType type = g.nodes[n].type;
        if (type == SkeletonNodeType::Isolated) {
            diag.messages.push_back(
                "region compacte (noeud isole) : non eligible a l'auto-satin par squelette");
            continue;
        }
        if (type == SkeletonNodeType::Continuation) {
            continue;
        }
        for (const auto& [ei, atFrom] : incident[n]) {
            if (used[ei]) {
                continue;
            }
            used[ei] = 1;
            Chain c;
            c.free_start = type == SkeletonNodeType::Endpoint;
            append(c, g.edges[ei], atFrom, false);
            std::size_t cur = index.at(atFrom ? g.edges[ei].to : g.edges[ei].from);
            while (g.nodes[cur].type == SkeletonNodeType::Continuation) {
                bool found = false;
                for (const auto& [ej, atFromJ] : incident[cur]) {
                    if (used[ej]) {
                        continue;
                    }
                    used[ej] = 1;
                    append(c, g.edges[ej], atFromJ, true);
                    cur = index.at(atFromJ ? g.edges[ej].to : g.edges[ej].from);
                    found = true;
                    break;
                }
                if (!found) {
                    break;
                }
            }
            c.free_end = g.nodes[cur].type == SkeletonNodeType::Endpoint;
            chains.push_back(std::move(c));
        }
    }
    return chains;
}

// Longueur dont le bout `pts.back()` s'est couché vers un coin convexe : sur ce tronçon le rayon
// inscrit tombe presque à zéro, aussi vite que vers un coin (sinus du demi-angle >= 0,55). Quand
// l'amincissement n'a gardé qu'un des deux rayons d'un bout carré, il n'y a pas de fourche à
// élaguer et l'axe finit en crochet : jusqu'à 0,97 mm hors de la ligne médiane d'un rectangle de
// 2 mm tourné de 7°, avec un rayon local faux sur tout le crochet. Rend le nombre de points à ôter.
std::size_t corner_hook_points(const std::vector<P2>& pts, const std::vector<double>& radii) {
    constexpr double kCornerSlope = 0.55;
    constexpr double kEndRadiusRatio = 0.35; // comme l'élagage des rayons de coin
    if (pts.size() < 4 || radii.size() != pts.size()) {
        return 0;
    }
    const std::size_t last = pts.size() - 1;
    // Départ du crochet : le point où l'excès du rayon sur la pente d'un coin est maximal. Le long
    // du crochet l'excès croît (pente de 0,71 pour un coin droit), sur le tronc il décroît.
    std::size_t top = last;
    double excess = 0.0;
    double widest = radii[last];
    for (std::size_t i = last; i-- > 0;) {
        const double chord = detail::norm(pts[last] - pts[i]);
        widest = std::max(widest, radii[i]);
        if (chord > 3.0 * widest) {
            break;
        }
        const double e = radii[i] - radii[last] - kCornerSlope * chord;
        if (e > excess) {
            excess = e;
            top = i;
        }
    }
    if (top == last || radii[last] > kEndRadiusRatio * radii[top] || excess < 0.05 * radii[top]) {
        return 0;
    }
    // Il doit rester un vrai axe : au moins un rayon de long.
    double rest = 0.0;
    for (std::size_t i = 0; i < top; ++i) {
        rest += detail::norm(pts[i + 1] - pts[i]);
    }
    return rest >= radii[top] ? last - top : 0;
}

void trim_corner_hooks(std::vector<Chain>& chains) {
    for (Chain& c : chains) {
        if (c.closed) {
            continue;
        }
        const auto trim_back = [&]() {
            const std::size_t n = corner_hook_points(c.points, c.radii);
            c.points.resize(c.points.size() - n);
            c.radii.resize(c.radii.size() - n);
        };
        if (c.free_end) {
            trim_back();
        }
        if (c.free_start) {
            std::reverse(c.points.begin(), c.points.end());
            std::reverse(c.radii.begin(), c.radii.end());
            trim_back();
            std::reverse(c.points.begin(), c.points.end());
            std::reverse(c.radii.begin(), c.radii.end());
        }
    }
}

// Un trou plus petit qu'un fil (diagonale de sa boîte <= 0,4 mm) ne peut pas être laissé ouvert
// par une broderie, mais il suffit à dédoubler l'axe : une bande percée d'un trou de 0,2 mm
// devenait quatre colonnes. Il est ignoré par le moteur ; la couverture se mesure sur la forme
// d'origine. Rend le nombre de trous ôtés.
constexpr double kPinholeUm = 400.0;

int drop_pinholes(geometry::PathSet& region) {
    return static_cast<int>(std::erase_if(region.holes, [](const geometry::Path& hole) {
        if (hole.nodes.empty()) {
            return true;
        }
        const geometry::Path flat = geometry::flatten_to_polygon(hole, Micrometers{20});
        P2 lo = to_p2(flat.nodes.front().pos), hi = lo;
        for (const auto& n : flat.nodes) {
            const P2 q = to_p2(n.pos);
            lo = {std::min(lo.x, q.x), std::min(lo.y, q.y)};
            hi = {std::max(hi.x, q.x), std::max(hi.y, q.y)};
        }
        return detail::norm(hi - lo) <= kPinholeUm;
    }));
}

// Axe synthétique d'une région compacte (squelette réduit à un point) : segment
// droit porté par l'axe principal d'inertie, centré sur le centroïde, restreint à
// la corde intérieure qui le contient et raccourci de 5 % à chaque bout (les bouts
// sont libres : le sampler les prolonge jusqu'au bord). Le rayon en chaque point
// est la demi-corde perpendiculaire. nullopt si la région est dégénérée.
std::optional<Chain> synthetic_compact_chain(const geometry::PathSet& region,
                                             const std::vector<Poly>& polys) {
    // Centroïde (extérieur moins trous, formule de l'aire signée).
    double area = 0.0;
    double cx = 0.0;
    double cy = 0.0;
    for (std::size_t k = 0; k < polys.size(); ++k) {
        const Poly& poly = polys[k];
        double a2 = 0.0;
        double px = 0.0;
        double py = 0.0;
        for (std::size_t i = 0; i < poly.size(); ++i) {
            const P2 p = poly[i];
            const P2 q = poly[(i + 1) % poly.size()];
            const double cross = p.x * q.y - q.x * p.y;
            a2 += cross;
            px += (p.x + q.x) * cross;
            py += (p.y + q.y) * cross;
        }
        const double sign = k == 0 ? 1.0 : -1.0;
        const double orient = a2 < 0.0 ? -1.0 : 1.0; // contour horaire ou anti-horaire
        area += sign * std::abs(a2) / 2.0;
        cx += sign * orient * px / 6.0;
        cy += sign * orient * py / 6.0;
    }
    if (!(area > 0.0)) {
        return std::nullopt;
    }
    const P2 center{cx / area, cy / area};

    double angle = 0.0; // quasi isotrope : axe sans sens stable, horizontal par convention
    if (const auto pa = geometry::principal_axis({region}); pa && pa->anisotropy > 1.3) {
        angle = pa->angle.radians;
    }
    const P2 u{std::cos(angle), std::sin(angle)};
    const P2 n{-u.y, u.x};

    const auto interval = detail::chord_through(polys, center, u, 200.0);
    if (!interval || interval->length() < 600.0) {
        return std::nullopt;
    }
    const double margin = 0.05 * interval->length();
    const double lo = interval->t_lo + margin;
    const double hi = interval->t_hi - margin;
    Chain chain;
    chain.free_start = true;
    chain.free_end = true;
    constexpr double kStep = 100.0;
    const int steps = std::max(2, static_cast<int>(std::ceil((hi - lo) / kStep)));
    for (int i = 0; i <= steps; ++i) {
        const double t = lo + (hi - lo) * i / steps;
        const P2 p = center + u * t;
        chain.points.push_back(p);
        const auto perp = detail::chord_through(polys, p, n, 200.0);
        chain.radii.push_back(perp ? 0.5 * perp->length() : 0.0);
    }
    return chain;
}

// Composantes du squelette BRUT que le graphe n'a pas tracées : un cycle pur n'a
// aucun noeud, et `build_skeleton_graph` exclut le retour au pixel d'origine, donc
// une boucle J->J est perdue. On ne récupère que (a) un cycle fermé, ou (b) un arc
// dont les DEUX bouts touchent le graphe existant. Une composante à bout libre est
// une épine déjà élaguée par `prune_graph`, à ne pas faire revenir.
std::vector<Chain> recover_cycles(const AutoSatinDebug& dbg, const SkeletonGraph& graph,
                                  const std::vector<Chain>& chains) {
    std::vector<Chain> out;
    const RasterMask& sk = dbg.skeleton;
    const DistanceField& dist = dbg.distance;
    const int w = sk.width;
    const int h = sk.height;
    if (w <= 0 || h <= 0) {
        return out;
    }
    const auto idx = [&](int x, int y) {
        return static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
               static_cast<std::size_t>(x);
    };
    const auto col_of = [&](P2 q) {
        return static_cast<int>(
            std::lround((q.x - sk.transform.min_x_um) / sk.transform.pixel_size_um));
    };
    const auto row_of = [&](P2 q) {
        return static_cast<int>(
            std::lround((sk.transform.max_y_um - q.y) / sk.transform.pixel_size_um));
    };
    std::vector<char> covered(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 0);
    const auto mark = [&](P2 q) {
        const int cx = col_of(q);
        const int cy = row_of(q);
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                const int x = cx + dx;
                const int y = cy + dy;
                if (x >= 0 && y >= 0 && x < w && y < h) {
                    covered[idx(x, y)] = 1;
                }
            }
        }
    };
    for (const Chain& c : chains) {
        for (const P2& q : c.points) {
            mark(q);
        }
    }
    for (const SkeletonNode& n : graph.nodes) {
        mark(to_p2(n.position));
    }
    const auto touches_covered = [&](int x, int y) {
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                const int nx = x + dx;
                const int ny = y + dy;
                if (nx >= 0 && ny >= 0 && nx < w && ny < h && covered[idx(nx, ny)]) {
                    return true;
                }
            }
        }
        return false;
    };
    // Voisinage 8, 4-voisins d'abord (ordre fixe : déterminisme).
    constexpr int kDx[8] = {1, 0, -1, 0, 1, -1, -1, 1};
    constexpr int kDy[8] = {0, 1, 0, -1, 1, 1, -1, -1};

    std::vector<char> seen(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 0);
    std::vector<int> compGrid(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), -1);
    const std::function<std::size_t(int, int)> idxFn = [&](int px, int py) { return idx(px, py); };
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if (!sk.at(x, y) || covered[idx(x, y)] || seen[idx(x, y)]) {
                continue;
            }
            // Composante connexe des pixels de squelette non couverts.
            std::vector<std::pair<int, int>> comp{{x, y}};
            seen[idx(x, y)] = 1;
            for (std::size_t qi = 0; qi < comp.size(); ++qi) {
                for (int k = 0; k < 8; ++k) {
                    const int nx = comp[qi].first + kDx[k];
                    const int ny = comp[qi].second + kDy[k];
                    if (sk.at(nx, ny) && !covered[idx(nx, ny)] && !seen[idx(nx, ny)]) {
                        seen[idx(nx, ny)] = 1;
                        comp.push_back({nx, ny});
                    }
                }
            }
            if (comp.size() < 12) {
                continue; // bruit
            }
            // Index pixel -> rang dans la composante : accès en O(1) (le balayage linéaire
            // rendait l'étape quadratique sur un grand anneau). Remis à -1 en sortie.
            for (std::size_t i = 0; i < comp.size(); ++i) {
                compGrid[idx(comp[i].first, comp[i].second)] = static_cast<int>(i);
            }
            struct GridReset {
                std::vector<int>& grid;
                const std::vector<std::pair<int, int>>& pixels;
                const std::function<std::size_t(int, int)>& index;
                ~GridReset() {
                    for (const auto& q : pixels) {
                        grid[index(q.first, q.second)] = -1;
                    }
                }
            } gridReset{compGrid, comp, idxFn};
            const auto compIndex = [&](int px, int py) -> int {
                if (px < 0 || py < 0 || px >= w || py >= h) {
                    return -1;
                }
                return compGrid[idx(px, py)];
            };
            // Extrémités : pixels n'ayant qu'un voisin dans la composante.
            std::vector<std::pair<int, int>> ends;
            for (const auto& q : comp) {
                int nb = 0;
                for (int k = 0; k < 8; ++k) {
                    nb += compIndex(q.first + kDx[k], q.second + kDy[k]) >= 0 ? 1 : 0;
                }
                if (nb <= 1) {
                    ends.push_back(q);
                }
            }
            const bool closedLoop = ends.empty();
            if (!closedLoop) {
                const bool ok = ends.size() == 2 &&
                                touches_covered(ends[0].first, ends[0].second) &&
                                touches_covered(ends[1].first, ends[1].second);
                if (!ok) {
                    continue; // épine élaguée, ou forme non reconnue
                }
            }
            // Parcours ordonné depuis une extrémité (arc) ou le premier pixel (cycle).
            std::vector<char> walked(comp.size(), 0);
            std::pair<int, int> cur = closedLoop ? comp.front() : ends.front();
            Chain chain;
            chain.closed = closedLoop;
            while (true) {
                const int ci = compIndex(cur.first, cur.second);
                walked[static_cast<std::size_t>(ci)] = 1;
                chain.points.push_back(to_p2(sk.transform.to_um(static_cast<double>(cur.first),
                                                                static_cast<double>(cur.second))));
                chain.radii.push_back(static_cast<double>(dist.at(cur.first, cur.second)));
                bool advanced = false;
                for (int k = 0; k < 8; ++k) {
                    const int nx = cur.first + kDx[k];
                    const int ny = cur.second + kDy[k];
                    const int ni = compIndex(nx, ny);
                    if (ni >= 0 && !walked[static_cast<std::size_t>(ni)]) {
                        cur = {nx, ny};
                        advanced = true;
                        break;
                    }
                }
                if (!advanced) {
                    break;
                }
            }
            if (chain.points.size() >= 12) {
                out.push_back(std::move(chain));
            }
        }
    }
    return out;
}

double wrap_pi(double a) {
    return std::remainder(a, 2.0 * std::numbers::pi);
}

// Abscisses de coupe d'un axe aux coudes : changement de cap mesuré sur une
// fenêtre ±W, au-dessus du seuil, séparés d'au moins W. Quand le coin entier tient
// dans la fenêtre, la mesure forme un PLATEAU (égal à l'angle du coin) : on coupe
// au CENTRE du plateau, pas à son premier point -- couper W trop tôt fait démarrer
// le morceau suivant dans la partie droite du bras, avec une tangente fausse.
std::vector<double> bend_cuts(const Axis& axis, double window, double threshold_rad) {
    std::vector<double> cuts;
    const double length = axis.length();
    if (length < 3.0 * window) {
        return cuts;
    }
    constexpr double kStep = 100.0;
    constexpr double kPlateauTol = 0.02;        // rad
    std::vector<std::pair<double, double>> run; // (s, changement de cap)
    const auto flush = [&]() {
        if (run.empty()) {
            return;
        }
        double best = 0.0;
        for (const auto& [s, d] : run) {
            best = std::max(best, d);
        }
        double first = run.front().first;
        double last = run.back().first;
        bool seen = false;
        for (const auto& [s, d] : run) {
            if (d >= best - kPlateauTol) {
                if (!seen) {
                    first = s;
                    seen = true;
                }
                last = s;
            }
        }
        const double cut = 0.5 * (first + last);
        if (cuts.empty() || cut - cuts.back() >= window) {
            cuts.push_back(cut);
        }
        run.clear();
    };
    for (double s = window; s <= length - window + 1e-9; s += kStep) {
        const double d = std::abs(wrap_pi(axis.alpha(s + window) - axis.alpha(s - window)));
        if (d >= threshold_rad) {
            run.push_back({s, d});
        } else {
            flush();
        }
    }
    flush();
    return cuts;
}

constexpr double kBendWindowFloorUm = 600.0;
// Demi-fenêtre de lissage de la direction des fils, en rayons moyens de la colonne.
constexpr double kDirectionWindowRadii = 2.0;
// Solveur commun d'orientation (SATIN-ORIENT-01 L2) : vitesse maximale de rotation des traversées
// le long de l'axe, et borne κ/r plus stricte là où la colonne est large (r = rayon inscrit).
// Le lissage ci-dessus ôte le bruit de l'axe ; le solveur borne ensuite ce qui reste (bouts
// crochus, guides) et répartit les rotations brusques de part et d'autre.
constexpr double kOrientationMaxRateDegPerMm = 12.0;
constexpr double kOrientationConvergeFactor = 0.0;

// Un coin franc concentre son virage sur une demi-largeur ; une courbe, même serrée, l'étale.
// La direction est d'abord lissée à la même échelle pour ignorer l'ondulation du bord.
bool has_sharp_corner(const Axis& axis, double mean_radius) {
    constexpr double kCornerRad = 70.0 * std::numbers::pi / 180.0;
    Axis probe = axis;
    probe.smooth_direction(0.5 * mean_radius);
    return !bend_cuts(probe, std::max(kBendWindowFloorUm, 0.5 * mean_radius), kCornerRad).empty();
}

// Arbre de boîtes sur les segments consécutifs d'une polyligne de cellule : chaque nœud couvre
// une plage de segments et leur boîte englobante. Le rognage aux cellules mesure des centaines
// de distances point-polyligne par traversée, sur des axes échantillonnés tous les 50 µm (jusqu'à
// plusieurs milliers de points) : une requête ne visite que les nœuds assez proches.
struct SegmentNode {
    P2 min{};
    P2 max{};
    std::uint32_t first{0}; // segments [first, last) : de pts[i] à pts[i + 1]
    std::uint32_t last{0};
    std::int32_t left{-1}; // enfants (-1 : feuille)
    std::int32_t right{-1};
};
constexpr std::size_t kSegmentsPerLeaf = 8;
// Marge (µm) avant d'écarter un nœud : la distance calculée à un segment de la boîte ne peut
// pas lui être inférieure de plus d'un arrondi, très en deçà ; les résultats restent exacts.
constexpr double kBoxSlack = 1e-6;

std::int32_t build_segment_tree(const std::vector<P2>& pts, std::size_t first, std::size_t last,
                                std::vector<SegmentNode>& out) {
    SegmentNode node;
    node.first = static_cast<std::uint32_t>(first);
    node.last = static_cast<std::uint32_t>(last);
    node.min = node.max = pts[first];
    for (std::size_t i = first + 1; i <= last; ++i) {
        node.min = {std::min(node.min.x, pts[i].x), std::min(node.min.y, pts[i].y)};
        node.max = {std::max(node.max.x, pts[i].x), std::max(node.max.y, pts[i].y)};
    }
    const auto index = static_cast<std::int32_t>(out.size());
    out.push_back(node);
    if (last - first > kSegmentsPerLeaf) {
        const std::size_t mid = first + (last - first) / 2;
        const std::int32_t l = build_segment_tree(pts, first, mid, out);
        const std::int32_t r = build_segment_tree(pts, mid, last, out);
        out[static_cast<std::size_t>(index)].left = l;
        out[static_cast<std::size_t>(index)].right = r;
    }
    return index;
}

std::vector<SegmentNode> segment_tree(const std::vector<P2>& pts) {
    std::vector<SegmentNode> nodes;
    if (pts.size() >= 2) {
        nodes.reserve(2 * (pts.size() / kSegmentsPerLeaf + 1));
        build_segment_tree(pts, 0, pts.size() - 1, nodes);
    }
    return nodes;
}

double distance_to_box(P2 lo, P2 hi, P2 q) {
    const double dx = std::max({lo.x - q.x, 0.0, q.x - hi.x});
    const double dy = std::max({lo.y - q.y, 0.0, q.y - hi.y});
    return std::hypot(dx, dy);
}

double box_distance2(P2 lo, P2 hi, P2 q) {
    const double dx = std::max({lo.x - q.x, 0.0, q.x - hi.x});
    const double dy = std::max({lo.y - q.y, 0.0, q.y - hi.y});
    return dx * dx + dy * dy;
}

// Vrai si la boîte est à plus de `limit` (+ marge) de q ; sans racine (filtre rapide).
bool box_beyond(P2 lo, P2 hi, P2 q, double limit) {
    const double r = limit + kBoxSlack;
    return box_distance2(lo, hi, q) > r * r;
}

double distance_to_segment(const std::vector<P2>& pts, std::size_t i, P2 q) {
    const P2 ab = pts[i + 1] - pts[i];
    const double len2 = detail::dot(ab, ab);
    const double t = len2 > 1e-12 ? std::clamp(detail::dot(q - pts[i], ab) / len2, 0.0, 1.0) : 0.0;
    return detail::norm(q - (pts[i] + ab * t));
}

// Morceau de colonne entre deux coudes, support d'une cellule.
struct Piece {
    Axis axis;
    std::size_t chain{0};
    double chain_offset{0.0};
    bool extend_start{false};
    bool extend_end{false};
    std::vector<P2> site;          // polyligne de la cellule
    std::vector<SegmentNode> tree; // arbre de boîtes de `site`, cf. segment_tree
    P2 bbox_min{};
    P2 bbox_max{};
};

void nearest_in_tree(const Piece& p, std::int32_t index, P2 q, double& best, std::size_t& hint) {
    const SegmentNode& node = p.tree[static_cast<std::size_t>(index)];
    if (box_beyond(node.min, node.max, q, best)) {
        return;
    }
    if (node.left < 0) {
        for (std::size_t i = node.first; i < node.last; ++i) {
            const double d = distance_to_segment(p.site, i, q);
            if (d < best) {
                best = d;
                hint = i;
            }
        }
        return;
    }
    // Le côté le plus proche d'abord : sa borne écarte plus souvent l'autre.
    const SegmentNode& l = p.tree[static_cast<std::size_t>(node.left)];
    const SegmentNode& r = p.tree[static_cast<std::size_t>(node.right)];
    const bool leftFirst = box_distance2(l.min, l.max, q) <= box_distance2(r.min, r.max, q);
    nearest_in_tree(p, leftFirst ? node.left : node.right, q, best, hint);
    nearest_in_tree(p, leftFirst ? node.right : node.left, q, best, hint);
}

// Distance de q à la polyligne `p.site` (minimum sur ses segments). Le minimum ne dépend pas
// de l'ordre de parcours, et un nœud écarté est prouvé plus loin que le meilleur déjà trouvé :
// même valeur qu'un parcours complet. `hint` (segment le plus proche au dernier appel) donne
// d'emblée une bonne borne, les points testés avançant de 40 µm le long d'une corde.
double distance_to_site(const Piece& p, P2 q, std::size_t& hint) {
    double best = std::numeric_limits<double>::max();
    if (p.tree.empty()) {
        return best;
    }
    if (hint + 1 < p.site.size()) {
        best = distance_to_segment(p.site, hint, q);
    }
    nearest_in_tree(p, 0, q, best, hint);
    return best;
}

bool within_in_tree(const Piece& p, std::int32_t index, P2 q, double limit) {
    const SegmentNode& node = p.tree[static_cast<std::size_t>(index)];
    if (box_beyond(node.min, node.max, q, limit)) {
        return false;
    }
    if (node.left < 0) {
        for (std::size_t i = node.first; i < node.last; ++i) {
            if (distance_to_segment(p.site, i, q) < limit) {
                return true;
            }
        }
        return false;
    }
    return within_in_tree(p, node.left, q, limit) || within_in_tree(p, node.right, q, limit);
}

// Vrai si un segment de `p.site` est strictement à moins de `limit` de q (même résultat que
// « distance à p.site < limit »).
bool site_within(const Piece& p, P2 q, double limit) {
    return !p.tree.empty() && within_in_tree(p, 0, q, limit);
}

double distance_to_bbox(const Piece& p, P2 q) {
    return distance_to_box(p.bbox_min, p.bbox_max, q);
}

// Vrai si une cellule parmi `candidates` (morceaux autres que celui de q) est strictement plus
// proche de q que `limit`.
bool other_cell_closer(const std::vector<Piece>& pieces, const std::vector<std::size_t>& candidates,
                       P2 q, double limit) {
    if (!(limit > 0.0)) {
        return false; // aucune distance n'est < limit <= 0 (le test ci-dessous écarte tout)
    }
    for (const std::size_t k : candidates) {
        // Filtre sans racine d'abord : il n'écarte que des morceaux que le test exact écarte.
        if (box_beyond(pieces[k].bbox_min, pieces[k].bbox_max, q, limit) ||
            distance_to_bbox(pieces[k], q) >= limit) {
            continue;
        }
        if (site_within(pieces[k], q, limit)) {
            return true;
        }
    }
    return false;
}

// Écrête la corde `raw` (le long de p + t·u) à la cellule du morceau `own` :
// ensemble des points dont le morceau le plus proche est `own`, élargi de `bias`
// (recouvrement entre cellules voisines).
std::optional<ChordInterval> clip_to_cell(const std::vector<Piece>& pieces, std::size_t own, P2 p,
                                          P2 u, const ChordInterval& raw, double bias) {
    constexpr double kStep = 40.0;
    constexpr int kRefine = 10;
    std::size_t hint = 0; // segment le plus proche au dernier point testé
    // Morceaux qui peuvent compter pour cette corde. Tous les points testés sont sur le segment
    // p + t·u, t dans [-tb, tf] ; en chacun, la distance à sa propre cellule vaut au plus
    // d(p) + |t| (inégalité triangulaire), donc la limite d - bias au plus `reach`. Un morceau
    // dont la boîte est plus loin que `reach` de la boîte de ce segment serait écarté à chaque
    // point par le test exact : on ne le parcourt pas. Même résultat, beaucoup moins de boîtes.
    const double tf = std::max(0.0, raw.t_hi);
    const double tb = std::max(0.0, -raw.t_lo);
    const P2 qa = p + u * tf;
    const P2 qb = p + u * -tb;
    const P2 lo{std::min({p.x, qa.x, qb.x}), std::min({p.y, qa.y, qb.y})};
    const P2 hi{std::max({p.x, qa.x, qb.x}), std::max({p.y, qa.y, qb.y})};
    const double d0 = distance_to_site(pieces[own], p, hint);
    const double reach = d0 + std::max(tf, tb) - bias + 1e-3; // marge d'arrondi (µm)
    thread_local std::vector<std::size_t> candidates;
    candidates.clear();
    if (reach > 0.0) {
        for (std::size_t k = 0; k < pieces.size(); ++k) {
            if (k == own) {
                continue;
            }
            const double gx =
                std::max({pieces[k].bbox_min.x - hi.x, 0.0, lo.x - pieces[k].bbox_max.x});
            const double gy =
                std::max({pieces[k].bbox_min.y - hi.y, 0.0, lo.y - pieces[k].bbox_max.y});
            if (gx * gx + gy * gy <= reach * reach) {
                candidates.push_back(k);
            }
        }
    }
    const auto inside = [&](double t) {
        const P2 q = p + u * t;
        const double d = distance_to_site(pieces[own], q, hint);
        return !other_cell_closer(pieces, candidates, q, d - bias);
    };
    if (candidates.empty()) {
        return ChordInterval{-tb, tf}; // aucune cellule voisine à portée
    }
    // Verdict au point t et longueur sur laquelle la corde reste à coup sûr dans la cellule.
    // L'avance g de sa propre cellule sur la plus proche des autres varie au plus de 2 par unité
    // de longueur (différence de deux distances, 1-lipschitziennes) : elle garantit g / 2. Les
    // points de la marche ainsi couverts ne sont pas testés, les autres le sont à la même abscisse
    // qu'un pas à pas complet : résultat identique, plusieurs fois moins de distances.
    struct Margin {
        bool inside{false};
        double sure{0.0};
    };
    const auto margin = [&](double t, double wanted) {
        const P2 q = p + u * t;
        const double own_limit = distance_to_site(pieces[own], q, hint) - bias;
        double nearest = own_limit + 2.0 * wanted + 1.0; // inutile de chercher plus loin
        for (const std::size_t k : candidates) {
            if (!pieces[k].tree.empty()) {
                std::size_t unused = 0;
                nearest_in_tree(pieces[k], 0, q, nearest, unused);
            }
        }
        return Margin{!(nearest < own_limit), 0.5 * (nearest - own_limit) - 1e-3};
    };
    const Margin start = margin(0.0, std::max(tf, tb));
    if (!start.inside) {
        return std::nullopt;
    }
    const auto limit = [&](double dir, double tmax) {
        double t = 0.0;
        double sure = start.sure;
        while (t < tmax) {
            const double nt = std::min(t + kStep, tmax);
            if (nt >= sure) {
                const Margin m = margin(dir * nt, tmax - nt);
                if (!m.inside) {
                    double lo = t;
                    double hi = nt;
                    for (int i = 0; i < kRefine; ++i) {
                        const double mid = 0.5 * (lo + hi);
                        (inside(dir * mid) ? lo : hi) = mid;
                    }
                    return lo;
                }
                sure = nt + m.sure;
            }
            t = nt;
        }
        return tmax;
    };
    const double fwd = limit(1.0, tf);
    const double bwd = limit(-1.0, tb);
    return ChordInterval{-bwd, fwd};
}
// Plus proche abscisse de l'axe pour un point (projection sur la polyligne).
std::pair<double, double> project_on_axis(const Axis& axis, P2 q) {
    const auto& pts = axis.points();
    double bestDist = std::numeric_limits<double>::max();
    double bestS = 0.0;
    double cum = 0.0;
    for (std::size_t i = 0; i + 1 < pts.size(); ++i) {
        const P2 ab = pts[i + 1] - pts[i];
        const double len = detail::norm(ab);
        const double len2 = len * len;
        const double t =
            len2 > 1e-12 ? std::clamp(detail::dot(q - pts[i], ab) / len2, 0.0, 1.0) : 0.0;
        const double d = detail::norm(q - (pts[i] + ab * t));
        if (d < bestDist) {
            bestDist = d;
            bestS = cum + t * len;
        }
        cum += len;
    }
    return {bestS, bestDist};
}

} // namespace

Result<SkeletonSatinResult> generate_skeleton_satin_uncached(const geometry::PathSet& region,
                                                             const SkeletonSatinParameters& params);

namespace {

// Clé EXACTE d'une génération : tous les nœuds (positions, types, tangentes) de
// l'extérieur et des trous, et tous les paramètres. Comparée intégralement : aucune
// collision de hachage possible, donc un résultat en cache est identique octet pour octet
// à un recalcul.
using CacheKey = std::vector<std::int64_t>;

void push_path(CacheKey& key, const geometry::Path& path) {
    key.push_back(path.closed ? 1 : 0);
    key.push_back(static_cast<std::int64_t>(path.nodes.size()));
    for (const auto& n : path.nodes) {
        key.push_back(n.pos.x.value);
        key.push_back(n.pos.y.value);
        key.push_back(static_cast<std::int64_t>(n.type));
        for (const auto& t : {n.tan_in, n.tan_out}) {
            key.push_back(t ? 1 : 0);
            key.push_back(t ? t->x.value : 0);
            key.push_back(t ? t->y.value : 0);
        }
    }
}

CacheKey make_key(const geometry::PathSet& region, const SkeletonSatinParameters& p) {
    CacheKey key;
    push_path(key, region.outer);
    key.push_back(static_cast<std::int64_t>(region.holes.size()));
    for (const auto& h : region.holes) {
        push_path(key, h);
    }
    const auto bits = [](double v) { return std::bit_cast<std::int64_t>(v); };
    const auto& a = p.analysis;
    key.insert(key.end(),
               {a.raster.pixel_size.value, a.raster.max_dimension, a.raster.margin_px,
                a.raster.keep_diagonal_tips ? 1 : 0, a.cleanup.minimum_branch_length.value,
                bits(a.cleanup.minimum_length_to_radius_ratio), a.cleanup.maximum_iterations,
                a.cleanup.max_protrusion.value, bits(a.cleanup.max_protrusion_to_radius),
                bits(a.cleanup.corner_ray_slope), a.thresholds.min_satin_width.value,
                a.thresholds.max_satin_width.value, bits(a.thresholds.min_elongation),
                p.compact_axis ? 1 : 0, p.spacing.value, p.min_thread_length.value,
                p.cell_overlap.value, bits(p.bend_threshold_deg)});
    key.push_back(static_cast<std::int64_t>(p.strategy));
    key.push_back(p.sweep_auto_angle ? 1 : 0);
    key.push_back(bits(p.sweep_angle_rad));
    key.push_back(static_cast<std::int64_t>(p.guides.size()));
    for (const auto& g : p.guides) {
        key.insert(key.end(),
                   {g.anchor.x.value, g.anchor.y.value, bits(g.angle_rad), g.absolute ? 1 : 0});
        key.push_back(static_cast<std::int64_t>(g.path.size()));
        for (const auto& pt : g.path) {
            key.insert(key.end(), {pt.x.value, pt.y.value});
        }
    }
    key.push_back(static_cast<std::int64_t>(p.bars.size()));
    for (const auto& bar : p.bars) {
        key.insert(key.end(), {bar.a.x.value, bar.a.y.value, bar.b.x.value, bar.b.y.value,
                               bar.terminal ? 1 : 0});
    }
    return key;
}

// Empreinte 64 bits (FNV-1a) de la clé : sert SEULEMENT à trouver les candidats ; l'égalité est
// toujours confirmée sur la clé entière (aucune collision possible sur le résultat).
std::uint64_t key_hash(const CacheKey& key) {
    std::uint64_t h = 1469598103934665603ULL;
    for (const std::int64_t v : key) {
        h ^= static_cast<std::uint64_t>(v);
        h *= 1099511628211ULL;
    }
    return h;
}

// Taille approximative (octets) d'un résultat mémorisé : sert au budget du cache.
std::size_t result_bytes(const SkeletonSatinResult& r) {
    std::size_t bytes = sizeof(SkeletonSatinResult);
    for (const auto& c : r.columns) {
        bytes += sizeof(c) + c.crossings.capacity() * sizeof(SkeletonSatinCrossing);
    }
    for (const auto& a : r.axes) {
        bytes += sizeof(a) + a.capacity() * sizeof(Vec2um);
    }
    for (const auto& m : r.diagnostics.messages) {
        bytes += sizeof(m) + m.capacity();
    }
    return bytes;
}

// Mémoire bornée (LRU) partagée par la génération de points, l'aperçu, le résumé de
// l'inspecteur et la couche de guides : une modification qui ne change pas la forme ou ses
// paramètres ne relance plus le squelette (~7 ms par objet en Release, jusqu'à 100-300 ms sur
// une forme complexe).
//
// Borne en OCTETS, pas en nombre d'entrées : avec 128 entrées, un projet de plus de 128 auto-satin
// parcourait ses objets dans l'ordre et chaque objet évincait celui qu'on relirait 128 pas plus
// tard (balayage séquentiel d'un LRU trop petit : 0 succès, 1,9 s à chaque modification sur un
// projet de 275 auto-satin). Les entrées sont retrouvées par empreinte, pas par balayage.
struct ResultCache {
    struct Entry {
        CacheKey key;
        std::uint64_t hash{0};
        std::size_t bytes{0};
        SkeletonSatinResult value; // couverture mesurée ou non selon `value.diagnostics`
    };
    using List = std::list<Entry>;
    std::mutex mutex;
    List entries; // le plus récent en tête
    std::unordered_multimap<std::uint64_t, List::iterator> index;
    std::size_t total_bytes{0};
    std::size_t hits{0};
    std::size_t misses{0};
    static constexpr std::size_t kCapacityBytes = 192U * 1024U * 1024U;
    // Une entrée seule plus grosse que la moitié du budget n'est pas mémorisée.
    static constexpr std::size_t kMaxEntryBytes = kCapacityBytes / 2U;

    void erase_back() {
        auto last = std::prev(entries.end());
        auto range = index.equal_range(last->hash);
        for (auto it = range.first; it != range.second; ++it) {
            if (it->second == last) {
                index.erase(it);
                break;
            }
        }
        total_bytes -= last->bytes;
        entries.pop_back();
    }
};

ResultCache& result_cache() {
    static ResultCache cache;
    return cache;
}

} // namespace

SkeletonResultCacheStats skeleton_result_cache_stats() {
    auto& cache = result_cache();
    const std::lock_guard<std::mutex> lock(cache.mutex);
    return {cache.entries.size(), cache.total_bytes, cache.hits, cache.misses};
}

Result<SkeletonSatinResult> generate_cached_satin(const geometry::PathSet& region,
                                                  const SkeletonSatinParameters& params) {
    CacheKey key = make_key(region, params);
    auto& cache = result_cache();
    {
        const std::lock_guard<std::mutex> lock(cache.mutex);
        const std::uint64_t hash = key_hash(key);
        const auto range = cache.index.equal_range(hash);
        for (auto found = range.first; found != range.second; ++found) {
            const auto it = found->second;
            if (it->key != key) {
                continue;
            }
            ++cache.hits;
            cache.entries.splice(cache.entries.begin(), cache.entries, it);
            auto& entry = cache.entries.front().value;
            // La couverture est un diagnostic ajouté À LA DEMANDE : une entrée sans
            // couverture est complétée (puis conservée), une entrée avec couverture est
            // rendue sans elle à qui n'en veut pas (même résultat qu'un calcul à neuf).
            if (params.measure_coverage && !entry.diagnostics.coverage_measured) {
                if (params.strategy == SatinStrategy::Skeleton) {
                    detail::measure_coverage(region, entry);
                } else {
                    const auto flat = geometry::flatten_to_polygon(region, Micrometers{50});
                    detail::measure_coverage(flat, entry);
                }
            }
            SkeletonSatinResult out = entry;
            if (!params.measure_coverage) {
                out.diagnostics.coverage_measured = false;
                out.diagnostics.coverage_ratio = 0.0;
                out.diagnostics.overlap_ratio = 0.0;
                out.diagnostics.uncovered_area_mm2 = 0.0;
                out.diagnostics.overlap_peak = 0;
                out.diagnostics.uncovered_min = Vec2um{};
                out.diagnostics.uncovered_max = Vec2um{};
            }
            return out;
        }
    }
    {
        const std::lock_guard<std::mutex> lock(cache.mutex);
        ++cache.misses;
    }
    auto computed = [&]() -> Result<SkeletonSatinResult> {
        switch (params.strategy) {
        case SatinStrategy::ParallelSweep:
            return generate_parallel_sweep(region, params);
        case SatinStrategy::MedialAxis:
            return generate_medial_axis_satin(region, params);
        case SatinStrategy::Guided:
            return generate_guided_satin(region, params);
        case SatinStrategy::Directional:
            return generate_directional_satin(region, params);
        case SatinStrategy::Skeleton:
            return generate_skeleton_satin_uncached(region, params);
        }
        return generate_skeleton_satin_uncached(region, params);
    }();
    if (computed) {
        const std::size_t bytes = result_bytes(*computed) + key.capacity() * sizeof(std::int64_t);
        if (bytes <= ResultCache::kMaxEntryBytes) {
            const std::uint64_t hash = key_hash(key);
            const std::lock_guard<std::mutex> lock(cache.mutex);
            cache.entries.push_front({std::move(key), hash, bytes, *computed});
            cache.index.emplace(hash, cache.entries.begin());
            cache.total_bytes += bytes;
            while (cache.total_bytes > ResultCache::kCapacityBytes && cache.entries.size() > 1) {
                cache.erase_back();
            }
        }
    }
    return computed;
}

Result<SkeletonSatinResult> generate_skeleton_satin(const geometry::PathSet& region,
                                                    const SkeletonSatinParameters& params) {
    if (params.strategy == SatinStrategy::Skeleton) {
        return generate_cached_satin(region, params);
    }
    auto skeletonParams = params;
    skeletonParams.strategy = SatinStrategy::Skeleton;
    return generate_cached_satin(region, skeletonParams);
}

namespace {

// Micro-satin : une petite forme pleine peut être brodable en satin sans avoir d'axe
// exploitable. Les régions issues d'une image ont des dizaines de sommets (escalier de pixels,
// courbes) : la compacité se juge sur la surface, pas sur le nombre de sommets.
constexpr double kMicroDiagonalUm = 2000.0; // diagonale de boîte maximale
constexpr double kMicroSolidity = 0.85;     // aire / aire de l'enveloppe convexe
constexpr int kMicroSimplifyUm = 100;       // résolution DST : lisse l'escalier de pixels

double ring_area(const Poly& p) {
    double twice = 0.0;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const P2 a = p[i], b = p[(i + 1) % p.size()];
        twice += a.x * b.y - b.x * a.y;
    }
    return std::abs(twice) / 2.0;
}

// Enveloppe convexe (chaîne monotone d'Andrew).
Poly convex_hull(Poly points) {
    std::sort(points.begin(), points.end(),
              [](P2 a, P2 b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
    Poly hull;
    const auto add = [&](P2 p, std::size_t floor) {
        while (hull.size() >= floor + 2) {
            const P2 d = hull.back() - hull[hull.size() - 2];
            const P2 e = p - hull[hull.size() - 2];
            if (d.x * e.y - d.y * e.x > 0.0) {
                break;
            }
            hull.pop_back();
        }
        hull.push_back(p);
    };
    for (const P2& p : points) {
        add(p, 0);
    }
    const std::size_t lower = hull.size() - 1;
    for (auto it = points.rbegin() + 1; it != points.rend(); ++it) {
        add(*it, lower);
    }
    hull.pop_back();
    return hull;
}

bool is_micro_region(const geometry::PathSet& region) {
    if (!region.holes.empty()) {
        return false;
    }
    const auto flat = geometry::flatten_to_polygon(region.outer, Micrometers{20});
    const auto rings =
        detail::region_polys({geometry::simplify(flat, Micrometers{kMicroSimplifyUm}), {}});
    if (rings.empty()) {
        return false;
    }
    const Poly& p = rings.front();
    P2 lo = p.front(), hi = p.front();
    for (const P2& q : p) {
        lo = {std::min(lo.x, q.x), std::min(lo.y, q.y)};
        hi = {std::max(hi.x, q.x), std::max(hi.y, q.y)};
    }
    if (detail::norm(hi - lo) > kMicroDiagonalUm) {
        return false;
    }
    const double hullArea = ring_area(convex_hull(p));
    return hullArea > 0.0 && ring_area(p) >= kMicroSolidity * hullArea;
}

// Preserve user guides and the minimum thread length. No raster measurement
// on the generation hot path, and no new persisted strategy.
void recover_micro_column(const geometry::PathSet& region, const SkeletonSatinParameters& params,
                          SkeletonSatinResult& result) {
    if (!params.guides.empty() ||
        std::any_of(result.columns.begin(), result.columns.end(),
                    [](const auto& c) { return c.crossings.size() >= 2; }) ||
        !is_micro_region(region)) {
        return;
    }
    auto options = params;
    options.measure_coverage = false;
    options.sweep_auto_angle = true;
    auto candidate = generate_parallel_sweep(region, options);
    if (!candidate || candidate->columns.size() != 1 ||
        candidate->columns.front().crossings.size() < 2) {
        return;
    }
    result.columns = std::move(candidate->columns);
    result.axes = std::move(candidate->axes);
    result.diagnostics.pieces = 1;
    result.diagnostics.messages.clear(); // le refus « sans axe exploitable » ne s'applique plus
    result.diagnostics.messages.push_back(kMicroSatinMessage);
}

// Relance `generate` sur la région privée de ses trous d'épingle ; rien si elle n'en a pas.
std::optional<Result<SkeletonSatinResult>>
without_pinholes(const geometry::PathSet& region, const SkeletonSatinParameters& params,
                 Result<SkeletonSatinResult> (*generate)(const geometry::PathSet&,
                                                         const SkeletonSatinParameters&)) {
    if (region.holes.empty()) {
        return std::nullopt;
    }
    geometry::PathSet filled = region;
    const int dropped = drop_pinholes(filled);
    if (dropped == 0) {
        return std::nullopt;
    }
    auto options = params;
    options.measure_coverage = false;
    auto result = generate(filled, options);
    if (result) {
        result->diagnostics.ignored_pinholes = dropped;
        if (params.measure_coverage) {
            detail::measure_coverage(region, *result);
        }
    }
    return result;
}

// Fin commune des méthodes à axe : à partir des chaînes d'axe (squelette raster ou axe médian
// vectoriel), coupe aux coudes, guides, échantillonnage des traversées, cellules, éventails,
// croisements et couverture. Les chaînes décrivent seulement l'axe et son rayon ; tout le reste
// est identique d'une méthode à l'autre.
Result<SkeletonSatinResult> finish_from_chains(const geometry::PathSet& region,
                                               const SkeletonSatinParameters& params,
                                               std::vector<Chain> chains,
                                               SkeletonSatinResult result) {
    auto& diag = result.diagnostics;
    const std::vector<Poly> polys = detail::region_polys(region);
    trim_corner_hooks(chains);
    if (chains.empty() && params.compact_axis) {
        if (auto synthetic = synthetic_compact_chain(region, polys)) {
            chains.push_back(std::move(*synthetic));
            diag.messages.clear(); // le refus « région compacte » ne s'applique plus
            diag.messages.push_back(
                "region compacte : axe synthetique le long de l'axe principal (cordes paralleles)");
        }
    }
    if (chains.empty() && diag.messages.empty()) {
        diag.messages.push_back("region compacte ou sans axe exploitable (disque, forme peu "
                                "allongee) : non eligible a l'auto-satin par squelette");
    }

    const double bend_rad = params.bend_threshold_deg * std::numbers::pi / 180.0;

    // Axes de chaîne, coupe aux coudes, morceaux.
    std::vector<Axis> chainAxes;
    chainAxes.reserve(chains.size());
    std::vector<Piece> pieces;
    std::vector<std::pair<std::size_t, std::size_t>> chainPieces; // [début, fin) dans pieces
    for (std::size_t ci = 0; ci < chains.size(); ++ci) {
        const Chain& c = chains[ci];
        Axis axis = c.closed ? Axis::build_closed(c.points, AxisParams{})
                             : Axis::build(c.points, AxisParams{});
        const std::size_t first = pieces.size();
        double meanRadius = 0.0;
        for (double r : c.radii) {
            meanRadius += r;
        }
        meanRadius = c.radii.empty() ? 500.0 : meanRadius / static_cast<double>(c.radii.size());
        // Sans coin franc, les fils suivent une direction lissée à l'échelle de la largeur et
        // la colonne reste d'un seul tenant. Un coin franc garde la coupe en onglet.
        const bool corner = !c.closed && has_sharp_corner(axis, meanRadius);
        const double smoothing = corner ? 0.0 : kDirectionWindowRadii * meanRadius;
        axis.smooth_direction(smoothing);
        if (!axis.empty() && c.closed) {
            Piece piece;
            piece.axis = axis;
            piece.chain = ci;
            piece.site = axis.points();
            piece.bbox_min = piece.bbox_max = piece.site.front();
            for (const P2& q : piece.site) {
                piece.bbox_min = {std::min(piece.bbox_min.x, q.x), std::min(piece.bbox_min.y, q.y)};
                piece.bbox_max = {std::max(piece.bbox_max.x, q.x), std::max(piece.bbox_max.y, q.y)};
            }
            pieces.push_back(std::move(piece));
        } else if (!axis.empty()) {
            std::vector<double> bounds{0.0};
            if (corner) {
                for (double cut :
                     bend_cuts(axis, std::max(kBendWindowFloorUm, meanRadius), bend_rad)) {
                    bounds.push_back(cut);
                }
            }
            bounds.push_back(axis.length());
            for (std::size_t b = 0; b + 1 < bounds.size(); ++b) {
                std::vector<P2> raw;
                for (double s = bounds[b]; s < bounds[b + 1]; s += 50.0) {
                    raw.push_back(axis.position(s));
                }
                raw.push_back(axis.position(bounds[b + 1]));
                AxisParams ap;
                ap.smooth_passes = 0;
                Piece piece;
                piece.axis = Axis::build(raw, ap);
                if (piece.axis.empty()) {
                    continue;
                }
                piece.axis.smooth_direction(smoothing);
                piece.chain = ci;
                piece.chain_offset = bounds[b];
                piece.extend_start = b == 0 && c.free_start;
                piece.extend_end = b + 2 == bounds.size() && c.free_end;
                piece.site = piece.axis.points();
                piece.bbox_min = piece.bbox_max = piece.site.front();
                for (const P2& q : piece.site) {
                    piece.bbox_min = {std::min(piece.bbox_min.x, q.x),
                                      std::min(piece.bbox_min.y, q.y)};
                    piece.bbox_max = {std::max(piece.bbox_max.x, q.x),
                                      std::max(piece.bbox_max.y, q.y)};
                }
                pieces.push_back(std::move(piece));
            }
        } else {
            diag.messages.push_back("branche degeneree ignoree");
        }
        chainAxes.push_back(std::move(axis));
        chainPieces.push_back({first, pieces.size()});
    }
    for (Piece& piece : pieces) {
        piece.tree = segment_tree(piece.site);
    }
    diag.pieces = static_cast<int>(pieces.size());

    // Guides : un guide n'agit que sur SA branche, la plus proche (les autres seulement si l'ancre
    // est à égale distance, au cœur d'une jonction). Appliqué à toute chaîne à portée, un guide
    // posé sur le fût d'un T près de la barre inclinait aussi la barre entière.
    constexpr double kGuideTieUm = 50.0;
    std::vector<double> guideNearest(params.guides.size(), std::numeric_limits<double>::max());
    for (const Axis& axis : chainAxes) {
        for (std::size_t gi = 0; !axis.empty() && gi < params.guides.size(); ++gi) {
            guideNearest[gi] = std::min(
                guideNearest[gi], project_on_axis(axis, to_p2(params.guides[gi].anchor)).second);
        }
    }
    std::vector<char> guideUsed(params.guides.size(), 0);
    std::vector<OrientationKeys> chainKeys(chains.size());
    for (std::size_t ci = 0; ci < chains.size(); ++ci) {
        const Axis& axis = chainAxes[ci];
        if (axis.empty()) {
            continue;
        }
        double meanRadius = 500.0;
        if (!chains[ci].radii.empty()) {
            meanRadius = 0.0;
            for (double r : chains[ci].radii) {
                meanRadius += r;
            }
            meanRadius /= static_cast<double>(chains[ci].radii.size());
        }
        const double reach = std::max(2.0 * meanRadius, 1500.0);
        std::vector<std::pair<double, std::size_t>> hits;
        for (std::size_t gi = 0; gi < params.guides.size(); ++gi) {
            const auto [s, d] = project_on_axis(axis, to_p2(params.guides[gi].anchor));
            if (d <= reach && d <= guideNearest[gi] + kGuideTieUm) {
                hits.push_back({s, gi});
                guideUsed[gi] = 1;
            }
        }
        std::stable_sort(hits.begin(), hits.end(),
                         [](const auto& x, const auto& y) { return x.first < y.first; });
        for (const auto& [s, gi] : hits) {
            const auto& gd = params.guides[gi];
            chainKeys[ci].keys.push_back({s, gd.absolute, gd.angle_rad});
            chainKeys[ci].alpha.push_back(axis.alpha(s));
        }
    }
    for (char used : guideUsed) {
        if (!used) {
            ++diag.orphan_guides;
        }
    }

    SamplerParams sp;
    sp.spacing_um = static_cast<double>(params.spacing.value);
    sp.min_chord_um = static_cast<double>(params.min_thread_length.value);
    sp.max_rate_deg_per_mm = kOrientationMaxRateDegPerMm;
    sp.converge_rate_factor = kOrientationConvergeFactor;
    int orientationConflicts = 0;
    double orientationConflictRate = 0.0;
    const double bias = static_cast<double>(params.cell_overlap.value);

    result.columns.reserve(chains.size());
    for (std::size_t ci = 0; ci < chains.size(); ++ci) {
        SkeletonSatinColumn column;
        std::optional<detail::AxisSample> prevLast;
        for (std::size_t pi = chainPieces[ci].first; pi < chainPieces[ci].second; ++pi) {
            const Piece& piece = pieces[pi];
            OrientationKeys keys;
            keys.alpha = chainKeys[ci].alpha;
            for (const auto& k : chainKeys[ci].keys) {
                keys.keys.push_back({k.s - piece.chain_offset, k.absolute, k.value});
            }
            SamplerContext ctx;
            ctx.extend_start = piece.extend_start;
            ctx.extend_end = piece.extend_end;
            if (pieces.size() > 1) {
                ctx.clip = [&pieces, pi, bias](double, P2 p, P2 u, const ChordInterval& raw) {
                    return clip_to_cell(pieces, pi, p, u, raw, bias);
                };
            }
            const auto sampled = detail::sample_axis(piece.axis, polys, keys, sp, ctx);
            diag.outside_samples += sampled.diagnostics.outside_samples;
            diag.too_short += sampled.diagnostics.too_short;
            diag.clamped_angle += sampled.diagnostics.clamped_angle;
            diag.radius_guard_hits += sampled.diagnostics.radius_guard_hits;
            orientationConflicts += sampled.diagnostics.orientation_conflicts;
            orientationConflictRate = std::max(
                orientationConflictRate, sampled.diagnostics.orientation_conflict_rate_deg_per_mm);
            if (prevLast && !sampled.samples.empty()) {
                for (const auto& fc : junction_fan(polys, *prevLast, sampled.samples.front(), sp)) {
                    column.crossings.push_back(fc);
                    ++diag.fan_chords;
                }
            }
            for (const auto& smp : sampled.samples) {
                column.crossings.push_back({to_um(smp.a), to_um(smp.b)});
            }
            if (!sampled.samples.empty()) {
                prevLast = sampled.samples.back();
            }
        }
        if (!column.crossings.empty()) {
            std::vector<Vec2um> axisPts;
            axisPts.reserve(chainAxes[ci].points().size());
            for (const P2& q : chainAxes[ci].points()) {
                axisPts.push_back(to_um(q));
            }
            result.axes.push_back(std::move(axisPts));
            diag.trimmed_crossings +=
                trim_crossings(column.crossings, chainAxes[ci].points(),
                               static_cast<double>(params.min_thread_length.value),
                               0.25 * static_cast<double>(params.spacing.value), chains[ci].closed);
            if (chains[ci].closed && !column.crossings.empty()) {
                column.crossings.push_back(column.crossings.front()); // clôture à la couture
            }
            result.columns.push_back(std::move(column));
        }
    }
    if (orientationConflicts > 0) {
        diag.messages.push_back(
            "guides d'orientation incompatibles avec la vitesse de rotation maximale (" +
            std::to_string(orientationConflicts) + " paire(s), jusqu'a " +
            (std::isfinite(orientationConflictRate) && orientationConflictRate < 1000.0
                 ? std::to_string(static_cast<int>(std::lround(orientationConflictRate)))
                 : std::string("plus de 1000")) +
            " deg/mm requis) : borne relevee entre ces guides seulement");
    }
    recover_micro_column(region, params, result);
    if (params.measure_coverage) {
        detail::measure_coverage(region, result);
    }
    return result;
}

} // namespace

Result<SkeletonSatinResult>
generate_skeleton_satin_uncached(const geometry::PathSet& region,
                                 const SkeletonSatinParameters& params) {
    if (auto without = without_pinholes(region, params, generate_skeleton_satin_uncached)) {
        return std::move(*without);
    }
    SkeletonSatinResult result;
    auto& diag = result.diagnostics;
    if (params.spacing.value < 50) {
        return std::unexpected(
            Error{ErrorCategory::UserInput, "auto-satin : espacement inférieur à 0,05 mm"});
    }

    const auto analysis = analyze_region(region, params.analysis);
    if (!analysis) {
        return std::unexpected(analysis.error());
    }
    // Une silhouette compacte rasterisée peut garder quelques rameaux issus
    // des escaliers de pixels. Ils ne constituent pas un axe de satin : utiliser
    // le verdict géométrique plutôt que la seule présence d'arêtes du graphe.
    const auto principal = geometry::principal_axis({region});
    if (!params.compact_axis && region.holes.empty() && analysis->report.has_ambiguous_direction &&
        principal && principal->anisotropy < 1.3) {
        // A physically usable micro-region may be compact without having a
        // meaningful skeleton. Try the bounded convex fallback before refusing.
        recover_micro_column(region, params, result);
        if (!result.columns.empty()) {
            if (params.measure_coverage) {
                detail::measure_coverage(region, result);
            }
            return result;
        }
        diag.messages.push_back("region compacte : direction du satin ambigue ; choisissez "
                                "un axe compact, un balayage ou un remplissage tatami");
        return result;
    }
    const SkeletonGraph& graph = analysis->debug.graph;
    const std::vector<Poly> polys = detail::region_polys(region);
    if (polys.empty()) {
        return result;
    }

    // Les cycles perdus se cherchent contre le graphe non fusionné : l'arête contractée entre deux
    // jonctions voisines ne doit pas revenir comme un arc oublié.
    SkeletonSatinDiagnostics unmerged;
    auto cycles = recover_cycles(analysis->debug, graph, build_chains(graph, unmerged));
    std::vector<Chain> chains =
        build_chains(merge_close_junctions(compress_continuations(graph)), diag);
    for (auto& c : cycles) {
        chains.push_back(std::move(c));
    }
    return finish_from_chains(region, params, std::move(chains), std::move(result));
}

Result<SkeletonSatinResult> generate_medial_axis_satin(const geometry::PathSet& curved,
                                                       const SkeletonSatinParameters& params) {
    // Les courbes sont aplaties (50 µm, comme la génération de points) : le diagramme de
    // Voronoï ne traite que des segments.
    const geometry::PathSet region = geometry::flatten_to_polygon(curved, Micrometers{50});
    if (auto without = without_pinholes(region, params, generate_medial_axis_satin)) {
        return std::move(*without);
    }
    SkeletonSatinResult result;
    if (params.spacing.value < 50) {
        return std::unexpected(
            Error{ErrorCategory::UserInput, "auto-satin : espacement inférieur à 0,05 mm"});
    }
    if (detail::region_polys(region).empty()) {
        return result;
    }
    auto medial = detail::build_medial_axis_graph(region);
    if (!medial) {
        return std::unexpected(medial.error());
    }
    // Même élagage à erreur bornée que le squelette raster : l'axe médian du polygone est exact
    // mais sensible au bruit du contour (chaque sommet convexe y porte un rameau). Ses branches
    // sont d'abord recousues en arêtes entières, comme celles du squelette raster.
    const GraphCleanupResult cleaned =
        prune_graph(compress_continuations(medial->graph), params.analysis.cleanup);
    std::vector<Chain> chains = build_chains(
        merge_close_junctions(compress_continuations(cleaned.graph)), result.diagnostics);
    for (const auto& loop : medial->loops) {
        Chain chain;
        chain.closed = true;
        for (std::size_t i = 0; i < loop.points.size(); ++i) {
            chain.points.push_back(to_p2(loop.points[i]));
            chain.radii.push_back(loop.radii[i]);
        }
        chains.push_back(std::move(chain));
    }
    return finish_from_chains(region, params, std::move(chains), std::move(result));
}

std::string skeleton_satin_to_svg(const geometry::PathSet& region,
                                  const SkeletonSatinResult& result) {
    double minx = 1e18, miny = 1e18, maxx = -1e18, maxy = -1e18;
    const auto grow = [&](Vec2um v) {
        const double x = v.x.value / 1000.0;
        const double y = -v.y.value / 1000.0;
        minx = std::min(minx, x);
        maxx = std::max(maxx, x);
        miny = std::min(miny, y);
        maxy = std::max(maxy, y);
    };
    for (const auto& n : region.outer.nodes) {
        grow(n.pos);
    }
    if (minx > maxx) {
        return "<svg xmlns=\"http://www.w3.org/2000/svg\"/>\n";
    }
    const auto num = [](double v) {
        char buf[48];
        std::snprintf(buf, sizeof(buf), "%.3f", v);
        return std::string(buf);
    };
    const auto pt = [&](Vec2um v) {
        return num(v.x.value / 1000.0) + "," + num(-v.y.value / 1000.0);
    };
    const double margin = 2.0;
    std::string svg;
    svg += "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"" + num(minx - margin) + " " +
           num(miny - margin) + " " + num(maxx - minx + 2 * margin) + " " +
           num(maxy - miny + 2 * margin) + "\">\n";
    const auto ring = [&](const geometry::Path& path) {
        std::string d;
        for (std::size_t i = 0; i < path.nodes.size(); ++i) {
            d += (i == 0 ? "M" : "L") + pt(path.nodes[i].pos);
        }
        return d + "Z";
    };
    svg += "<path d=\"" + ring(region.outer);
    for (const auto& hole : region.holes) {
        svg += ring(hole);
    }
    svg += "\" fill=\"#f4f6fa\" stroke=\"#8a94a6\" stroke-width=\"0.15\" fill-rule=\"evenodd\"/>\n";
    // Traversées.
    svg += "<path d=\"";
    for (const auto& column : result.columns) {
        for (const auto& c : column.crossings) {
            svg += "M" + pt(c.a) + "L" + pt(c.b);
        }
    }
    svg += "\" fill=\"none\" stroke=\"#2f6fdc\" stroke-width=\"0.06\" stroke-opacity=\"0.7\"/>\n";
    // Zigzag cousu de chaque colonne : A0 B0 A1 B1 ...
    for (const auto& column : result.columns) {
        svg += "<polyline fill=\"none\" stroke=\"#d9472b\" stroke-width=\"0.04\" "
               "stroke-opacity=\"0.5\" points=\"";
        for (const auto& c : column.crossings) {
            svg += pt(c.a) + " " + pt(c.b) + " ";
        }
        svg += "\"/>\n";
    }
    // Axes de référence.
    for (const auto& axis : result.axes) {
        svg += "<polyline fill=\"none\" stroke=\"#1c8a4a\" stroke-width=\"0.12\" "
               "stroke-dasharray=\"0.6 0.4\" points=\"";
        for (const auto& v : axis) {
            svg += pt(v) + " ";
        }
        svg += "\"/>\n";
    }
    svg += "</svg>\n";
    return svg;
}

} // namespace openstitch::auto_satin
