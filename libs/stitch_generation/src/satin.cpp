// SPDX-License-Identifier: Apache-2.0
#include "openstitch/stitch_generation/satin.hpp"

#include "openstitch/geometry/polyline.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>

namespace openstitch::stitch_generation {

namespace {

struct PointD {
    double x{0.0};
    double y{0.0};
};

PointD toD(Vec2um p) {
    return {static_cast<double>(p.x.value), static_cast<double>(p.y.value)};
}

Vec2um toUm(PointD p) {
    return Vec2um{Micrometers{static_cast<std::int32_t>(std::lround(p.x))},
                  Micrometers{static_cast<std::int32_t>(std::lround(p.y))}};
}

double dist(PointD a, PointD b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}

// Longueurs cumulées d'une polyligne.
std::vector<double> cumulative(const std::vector<PointD>& pts) {
    std::vector<double> cum(pts.size(), 0.0);
    for (std::size_t i = 1; i < pts.size(); ++i) {
        cum[i] = cum[i - 1] + dist(pts[i - 1], pts[i]);
    }
    return cum;
}

// Point à l'abscisse curviligne `s` le long de la polyligne.
PointD point_at(const std::vector<PointD>& pts, const std::vector<double>& cum, double s) {
    if (pts.empty()) {
        return {};
    }
    if (s <= 0.0) {
        return pts.front();
    }
    if (s >= cum.back()) {
        return pts.back();
    }
    const auto it = std::upper_bound(cum.begin(), cum.end(), s);
    const std::size_t i = static_cast<std::size_t>(it - cum.begin());
    const double segLen = cum[i] - cum[i - 1];
    const double t = segLen > 0.0 ? (s - cum[i - 1]) / segLen : 0.0;
    return {pts[i - 1].x + t * (pts[i].x - pts[i - 1].x),
            pts[i - 1].y + t * (pts[i].y - pts[i - 1].y)};
}

// Aplatit `path` avant de le convertir en points de travail : un rail
// paramétrique (§ refonte auto-satin) est une courbe de Bézier ÉPARSE
// (quelques `PathNode` à tangentes `tan_in`/`tan_out`), jamais une
// polyligne dense — la lire nœud par nœud sans passer par
// `geometry::flatten` ignorerait purement et simplement la courbure et
// reconnecterait les poignées de contrôle par des cordes. Un rail SANS
// tangente (legacy, `rails_from_contour`, saisie manuelle) traverse
// `flatten` inchangé (chaque segment reste une droite), donc ce changement
// est un sur-ensemble strict du comportement précédent.
constexpr Micrometers kRailFlattenTolerance{30}; // 0,03 mm : sous la résolution DST (0,1 mm)

std::vector<PointD> to_points(const geometry::Path& path) {
    const auto flat = geometry::flatten(path, kRailFlattenTolerance);
    std::vector<PointD> pts;
    pts.reserve(flat.points.size());
    for (const auto& p : flat.points) {
        pts.push_back(toD(p));
    }
    return pts;
}

// Contrat de fill_satin/fill_satin_columns : les deux rails doivent être
// orientés dans le même sens (bout 0 <-> bout 0, bout N <-> bout N). Fourni
// tête-bêche, `ladder_correspondence` produit un nœud papillon (chaque fil
// tend vers la diagonale opposée, croisements en O(n²)) au lieu d'un ruban.
// `rails_from_contour` et `auto_satin::build_satin_columns` garantissent déjà
// ce sens ; ce recalage protège les appelants futurs (import, script, saisie
// manuelle) qui ne le garantiraient pas. Heuristique bon marché plutôt qu'une
// garantie géométrique générale : les deux bouts d'un ruban valide sont par
// construction proches d'un côté ou de l'autre, donc comparer les deux
// appariements bout-à-bout possibles suffit à détecter l'inversion.
bool opposite_orientation(const std::vector<PointD>& a, const std::vector<PointD>& b) {
    const double sameOrder = dist(a.front(), b.front()) + dist(a.back(), b.back());
    const double reversed = dist(a.front(), b.back()) + dist(a.back(), b.front());
    return reversed < sameOrder;
}

// Applique la compensation de tirage : éloigne a de b (et inversement) de
// `comp` micromètres le long de leur médiatrice.
std::pair<PointD, PointD> compensate(PointD a, PointD b, double comp) {
    if (comp == 0.0) {
        return {a, b};
    }
    const double d = dist(a, b);
    if (d < 1e-6) {
        return {a, b};
    }
    const double ux = (a.x - b.x) / d;
    const double uy = (a.y - b.y) / d;
    return {{a.x + ux * comp, a.y + uy * comp}, {b.x - ux * comp, b.y - uy * comp}};
}

// Abscisse curviligne du point de `pts` le plus proche de P (projection).
double project_arclen(const std::vector<PointD>& pts, const std::vector<double>& cum, PointD P) {
    double best = 1e30;
    double bestS = 0.0;
    for (std::size_t i = 0; i + 1 < pts.size(); ++i) {
        const double sx = pts[i + 1].x - pts[i].x;
        const double sy = pts[i + 1].y - pts[i].y;
        const double segLen2 = sx * sx + sy * sy;
        double t = 0.0;
        if (segLen2 > 1e-9) {
            t = ((P.x - pts[i].x) * sx + (P.y - pts[i].y) * sy) / segLen2;
            t = std::clamp(t, 0.0, 1.0);
        }
        const PointD proj{pts[i].x + t * sx, pts[i].y + t * sy};
        const double dd = dist(P, proj);
        if (dd < best) {
            best = dd;
            bestS = cum[i] + t * std::sqrt(segLen2);
        }
    }
    return bestS;
}

// Hachage déterministe (splitmix64) -> [0,1). Aucun aléa non reproductible.
double jitter01(std::uint64_t x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    x = x ^ (x >> 31);
    return static_cast<double>(x >> 11) / static_cast<double>(1ull << 53);
}

PointD lerpP(PointD a, PointD b, double t) {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
}
PointD midP(PointD a, PointD b) {
    return {(a.x + b.x) / 2.0, (a.y + b.y) / 2.0};
}

// --- Correspondance locale rail A <-> rail B (appariement, cf. audit satin) ---
//
// Défaut corrigé ici : l'ancien code appariait les deux rails par la MÊME
// fraction d'abscisse curviligne appliquée indépendamment à chacun (ou, avec
// barreaux, la même fraction `u` sur tout un intervalle entre deux barreaux).
// Dès que les deux rails ont des longueurs/courbures différentes dans un
// virage, cette hypothèse de proportionnalité est fausse : les fils cessent
// d'être localement perpendiculaires au ruban (éventails, quasi-croisements,
// densité visuelle irrégulière). Remplacé par une correspondance "ladder"
// (triangulation de bande par diagonale la plus courte, technique classique
// indépendante de tout logiciel de broderie) : monotone par construction (les
// indices n'avancent jamais en arrière -> jamais d'inversion/croisement
// structurel), stable aux différences d'échantillonnage des deux rails,
// O(nA + nB) par intervalle (linéaire).

double cross2(PointD o, PointD a, PointD b) {
    return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
}

// Intersection PROPRE de deux segments (croisement transversal strict).
bool segments_cross_strict(PointD a, PointD b, PointD c, PointD d) {
    const double o1 = cross2(a, b, c);
    const double o2 = cross2(a, b, d);
    const double o3 = cross2(c, d, a);
    const double o4 = cross2(c, d, b);
    return (o1 > 0) != (o2 > 0) && (o3 > 0) != (o4 > 0) && o1 != 0 && o2 != 0 && o3 != 0 && o4 != 0;
}

// Un point de correspondance locale rail A <-> rail B (une "diagonale").
struct CorrespondencePoint {
    double sa{0.0};
    double sb{0.0};
    PointD pa{};
    PointD pb{};
};

// Grille d'abscisses entre s0 et s1, résolution bornée par `maxStep` : donne à
// l'algorithme de correspondance assez de détail même si les sommets d'origine
// du rail sont épars (rail dessiné à la main, contour simplifié).
std::vector<double> fine_s_grid(double s0, double s1, double maxStep) {
    const double len = s1 - s0;
    if (len <= 1e-9) {
        return {s0, s1};
    }
    const int n = std::max(1, static_cast<int>(std::ceil(len / std::max(1e-6, maxStep))));
    std::vector<double> ss;
    ss.reserve(static_cast<std::size_t>(n) + 1);
    for (int i = 0; i <= n; ++i) {
        ss.push_back(s0 + len * static_cast<double>(i) / n);
    }
    return ss;
}

// Correspondance locale monotone entre deux rails sur un intervalle borné par
// deux ancres EXACTES (barreaux ou extrémités de colonne). À chaque pas,
// avance sur le rail dont le prochain sommet forme la diagonale la plus
// courte avec le point courant de l'autre rail (ties : alterne, pour ne pas
// épuiser un rail avant l'autre sur un cas symétrique). Garde-fou : si
// l'avance choisie croiserait la diagonale précédente, tente l'autre côté.
std::vector<CorrespondencePoint>
ladder_correspondence(const std::vector<PointD>& a, const std::vector<double>& cumA, double sa0,
                      PointD pa0, double sa1, PointD pa1, const std::vector<PointD>& b,
                      const std::vector<double>& cumB, double sb0, PointD pb0, double sb1,
                      PointD pb1, double maxStep) {
    const auto ssa = fine_s_grid(sa0, sa1, maxStep);
    const auto ssb = fine_s_grid(sb0, sb1, maxStep);
    std::vector<PointD> chainA(ssa.size());
    std::vector<PointD> chainB(ssb.size());
    for (std::size_t i = 0; i < ssa.size(); ++i) {
        chainA[i] = (i == 0) ? pa0 : (i + 1 == ssa.size() ? pa1 : point_at(a, cumA, ssa[i]));
    }
    for (std::size_t i = 0; i < ssb.size(); ++i) {
        chainB[i] = (i == 0) ? pb0 : (i + 1 == ssb.size() ? pb1 : point_at(b, cumB, ssb[i]));
    }
    const std::size_t lastA = chainA.size() - 1;
    const std::size_t lastB = chainB.size() - 1;
    std::vector<CorrespondencePoint> out;
    out.reserve(lastA + lastB + 1);
    out.push_back({ssa[0], ssb[0], chainA[0], chainB[0]});
    std::size_t ia = 0;
    std::size_t ib = 0;
    bool lastWasA = true;
    while (ia < lastA || ib < lastB) {
        const bool canA = ia < lastA;
        const bool canB = ib < lastB;
        bool advanceA;
        if (canA && canB) {
            const double diagA = dist(chainA[ia + 1], chainB[ib]);
            const double diagB = dist(chainA[ia], chainB[ib + 1]);
            const double eps = 1e-6 * std::max({1.0, diagA, diagB});
            advanceA = std::abs(diagA - diagB) < eps ? !lastWasA : diagA < diagB;
            const CorrespondencePoint& prev = out.back();
            if (advanceA && segments_cross_strict(prev.pa, prev.pb, chainA[ia + 1], chainB[ib]) &&
                !segments_cross_strict(prev.pa, prev.pb, chainA[ia], chainB[ib + 1])) {
                advanceA = false;
            } else if (!advanceA &&
                       segments_cross_strict(prev.pa, prev.pb, chainA[ia], chainB[ib + 1]) &&
                       !segments_cross_strict(prev.pa, prev.pb, chainA[ia + 1], chainB[ib])) {
                advanceA = true;
            }
        } else {
            advanceA = canA;
        }
        if (advanceA) {
            ++ia;
        } else {
            ++ib;
        }
        lastWasA = advanceA;
        out.push_back({ssa[ia], ssb[ib], chainA[ia], chainB[ib]});
    }
    return out;
}

// Ré-échantillonne une correspondance locale par pas fixe le long de sa ligne
// médiane (~perpendiculaire aux fils) : (sa, sb) sont interpolés dans le PAS
// LOCAL du ladder qui encadre la cible, jamais sur tout l'intervalle -> erreur
// bornée par la résolution du ladder (maxStep), pas par la longueur totale de
// l'intervalle. `ladder` doit contenir au moins un point.
std::vector<CorrespondencePoint>
resample_by_medial_spacing(const std::vector<CorrespondencePoint>& ladder,
                           const std::vector<PointD>& a, const std::vector<double>& cumA,
                           const std::vector<PointD>& b, const std::vector<double>& cumB,
                           double spacing) {
    std::vector<double> cumM(ladder.size(), 0.0);
    for (std::size_t i = 1; i < ladder.size(); ++i) {
        cumM[i] = cumM[i - 1] +
                  dist(midP(ladder[i - 1].pa, ladder[i - 1].pb), midP(ladder[i].pa, ladder[i].pb));
    }
    const double total = cumM.back();
    const int n = std::max(1, static_cast<int>(std::lround(total / spacing)));
    const double step = total / n;
    std::vector<CorrespondencePoint> out;
    out.reserve(static_cast<std::size_t>(n) + 1);
    out.push_back(ladder.front());
    for (int jj = 1; jj < n; ++jj) {
        const double target = jj * step;
        const auto it = std::lower_bound(cumM.begin(), cumM.end(), target);
        const std::size_t idx =
            std::min<std::size_t>(static_cast<std::size_t>(it - cumM.begin()), ladder.size() - 1);
        const std::size_t lo = idx == 0 ? 0 : idx - 1;
        const double segLen = cumM[idx] - cumM[lo];
        const double f = segLen > 1e-9 ? (target - cumM[lo]) / segLen : 0.0;
        const double sa = ladder[lo].sa + (ladder[idx].sa - ladder[lo].sa) * f;
        const double sb = ladder[lo].sb + (ladder[idx].sb - ladder[lo].sb) * f;
        out.push_back({sa, sb, point_at(a, cumA, sa), point_at(b, cumB, sb)});
    }
    out.push_back(ladder.back());
    return out;
}

// A straight pair of rails with a slanted cap is not a shortest-diagonal
// problem: the greedy ladder exhausts the shorter rail before the other.
// Interpolate both arclengths together, keeping the cap as an exact anchor.
// Restrict this to straight, similarly directed intervals; curved rails
// continue to use the local ladder.
std::vector<CorrespondencePoint>
bevel_stations(const std::vector<PointD>& a, const std::vector<double>& cumA, double sa0,
               PointD pa0, double sa1, PointD pa1, const std::vector<PointD>& b,
               const std::vector<double>& cumB, double sb0, PointD pb0, double sb1, PointD pb1,
               double spacing) {
    const double la = sa1 - sa0, lb = sb1 - sb0;
    const double da = dist(pa0, pa1), db = dist(pb0, pb1);
    if (la <= 1.0 || lb <= 1.0 || da <= 1.0 || db <= 1.0) {
        return {};
    }
    if (std::abs(la - da) > 1.0 || std::abs(lb - db) > 1.0) {
        return {};
    }
    // Length equality alone can miss a shallow bow. Keep the general
    // arclength sampler for curved rails; the affine fast path is bounded
    // to vertices within one micrometre of the straight chord.
    const auto straight = [](const std::vector<PointD>& rail, const std::vector<double>& cum,
                             double s0, double s1, PointD p0, PointD p1) {
        const double length = dist(p0, p1);
        auto it = std::upper_bound(cum.begin(), cum.end(), s0);
        for (; it != cum.end() && *it < s1; ++it) {
            const auto& p = rail[static_cast<std::size_t>(it - cum.begin())];
            if (std::abs(cross2(p0, p1, p)) > length) {
                return false;
            }
        }
        return true;
    };
    if (!straight(a, cumA, sa0, sa1, pa0, pa1) || !straight(b, cumB, sb0, sb1, pb0, pb1)) {
        return {};
    }
    const PointD u{(pa1.x - pa0.x) / da, (pa1.y - pa0.y) / da};
    const PointD v{(pb1.x - pb0.x) / db, (pb1.y - pb0.y) / db};
    if (u.x * v.x + u.y * v.y < 0.94) {
        return {};
    }
    const auto skew = [&](PointD pa, PointD pb) {
        const double w = dist(pa, pb);
        return w > 1.0 ? std::abs((pb.x - pa.x) * u.x + (pb.y - pa.y) * u.y) / w : 0.0;
    };
    if (std::max(skew(pa0, pb0), skew(pa1, pb1)) < 0.17) {
        return {};
    }
    // Opposite-side endpoints must keep their order; a twisted or collapsed
    // interval is not a valid ribbon.
    const double side0 = u.x * (pb0.y - pa0.y) - u.y * (pb0.x - pa0.x);
    const double side1 = u.x * (pb1.y - pa1.y) - u.y * (pb1.x - pa1.x);
    if (side0 * side1 <= 0.0 || segments_cross_strict(pa0, pb0, pa1, pb1)) {
        return {};
    }
    const double wanted = std::ceil(std::max(la, lb) / spacing);
    const double allowed = std::floor(std::min(la, lb) / std::min(100.0, spacing));
    if (wanted > 100000.0 || allowed < 1.0) {
        return {};
    }
    const int count = static_cast<int>(std::max(1.0, std::min(wanted, allowed)));
    std::vector<CorrespondencePoint> out;
    out.reserve(static_cast<std::size_t>(count) + 1);
    for (int i = 0; i <= count; ++i) {
        const double t = static_cast<double>(i) / count;
        const double sa = sa0 + la * t, sb = sb0 + lb * t;
        const PointD pa = i == count ? pa1 : lerpP(pa0, pa1, t);
        const PointD pb = i == count ? pb1 : lerpP(pb0, pb1, t);
        out.push_back({sa, sb, pa, pb});
    }
    return out;
}

// Fil satin : deux extrémités + drapeau « barreau » (ne pas retirer/altérer).
struct Thread {
    PointD a;
    PointD b;
    bool anchor{false};
    bool dropped{false};
    bool jump_before{false}; // atteint par un saut, pas un point continu depuis le fil précédent
};

// Écart directionnel entre deux barreaux consécutifs, PAR MILLIMÈTRE
// PARCOURU : au-delà de `kJumpDegPerMm` entre les deux vecteurs d'avance
// rail A / rail B, RAPPORTÉ à la distance moyenne parcourue, la colonne ne se
// comporte plus comme un ruban sur cet intervalle -- les deux rails divergent
// trop BRUTALEMENT (coude serré sur une courte distance, jonction mal
// placée : cf. audit lettres) pour qu'une interpolation continue ait un sens
// géométrique, même si l'angle brut reste modéré.
//
// L'angle brut SEUL s'est révélé un mauvais discriminant (2026-08-13, après
// deux itérations sur des cas réels) : un virage LÉGITIME et progressif (rail
// intérieur droit et court, rail extérieur en long détour -- cas de test
// dédié « virage ») peut présenter un angle bout-à-bout de ~55°, comparable
// à un vrai défaut à ~68,5° (extrémité de colonne touchant une jonction,
// barreau large de 3,3 mm juste après un barreau étroit de 1,6 mm, à peine
// 1,5 mm plus loin) -- la fenêtre de seuil sûre entre les deux était trop
// étroite (quelques degrés) pour être fiable. Ce qui distingue réellement les
// deux cas : le RAPPORT angle/distance. Le virage légitime étale son virage
// sur ~14 mm (≈4°/mm) ; les deux défauts réels observés concentrent un angle
// comparable sur seulement 3,7 mm (≈24°/mm) et 1,5 mm (≈45°/mm) -- plus d'un
// ordre de grandeur d'écart, une marge bien plus sûre qu'un seuil d'angle
// brut. `kJumpMinSpan` (µm) évite de déclencher sur du bruit sous-résolution
// entre deux barreaux quasi confondus (distance -> écart angulaire non
// significatif, pas franchement un ruban rompu).
constexpr double kJumpMinSpan = 800.0;
constexpr double kJumpDegPerMm = 10.0;

bool non_ribbon_interval(PointD a0, PointD a1, PointD b0, PointD b1) {
    const double dirAx = a1.x - a0.x, dirAy = a1.y - a0.y;
    const double dirBx = b1.x - b0.x, dirBy = b1.y - b0.y;
    const double lenA = std::hypot(dirAx, dirAy);
    const double lenB = std::hypot(dirBx, dirBy);
    if (lenA < kJumpMinSpan || lenB < kJumpMinSpan) {
        return false;
    }
    const double cosTheta = std::clamp((dirAx * dirBx + dirAy * dirBy) / (lenA * lenB), -1.0, 1.0);
    const double angleDeg = std::acos(cosTheta) * 180.0 / std::numbers::pi;
    const double avgSpanMm = (lenA + lenB) / 2.0 / 1000.0;
    return angleDeg > kJumpDegPerMm * avgSpanMm;
}

// Profil de réduction de largeur d'une terminaison (0 = point, 1 = pleine
// largeur), sur `len` fils depuis le bout.
double cap_factor(SatinCapType type, int stepsFromEnd, int len) {
    if (len <= 0 || stepsFromEnd >= len) {
        return 1.0;
    }
    const double u = static_cast<double>(stepsFromEnd) / static_cast<double>(len); // 0 au bout
    constexpr double kMin = 0.18; // jamais 0 : évite d'empiler sur un point unique
    switch (type) {
    case SatinCapType::Tapered:
        return kMin + (1.0 - kMin) * u; // linéaire -> pointe
    case SatinCapType::Rounded:
        return kMin + (1.0 - kMin) * std::sin(u * std::acos(-1.0) / 2.0); // arrondi
    default:
        return 1.0; // Flat : inchangé
    }
}

// Facteur du pas selon la largeur locale (HP-ENG-003) : 1 à 4 mm, 1,25 (plus lâche) à 2 mm et
// moins, 0,8 (plus serré) à 6 mm et plus, linéaire entre les deux.
double auto_spacing_factor(double widthUm) {
    return std::clamp(1.0 + (4'000.0 - widthUm) * 0.125 / 1'000.0, 0.8, 1.25);
}

// Rééchantillonne les fils entre deux fils « forcés » (barreaux, sauts, fils d'éventail à
// avance nulle, premier et dernier) au pas `density * auto_spacing_factor(largeur)`. Les fils
// forcés sont conservés tels quels ; les fils intermédiaires sont interpolés linéairement.
void apply_auto_spacing(std::vector<Thread>& threads, double density) {
    const std::size_t n = threads.size();
    if (n < 3) {
        return;
    }
    std::vector<double> cum(n, 0.0);
    for (std::size_t i = 1; i < n; ++i) {
        cum[i] = cum[i - 1] +
                 dist(midP(threads[i].a, threads[i].b), midP(threads[i - 1].a, threads[i - 1].b));
    }
    const auto forced = [&](std::size_t i) {
        if (i == 0 || i + 1 == n || threads[i].anchor || threads[i].jump_before) {
            return true;
        }
        return cum[i] - cum[i - 1] < 1e-6 || cum[i + 1] - cum[i] < 1e-6;
    };
    std::vector<Thread> out;
    out.reserve(n);
    out.push_back(threads[0]);
    std::size_t start = 0;
    for (std::size_t e = 1; e < n; ++e) {
        if (!forced(e)) {
            continue;
        }
        if (!threads[e].jump_before && cum[e] - cum[start] > 1e-6) {
            double pos = cum[start];
            std::size_t j = start;
            while (true) {
                const double w = dist(threads[j].a, threads[j].b);
                const double s = density * auto_spacing_factor(w);
                pos += s;
                if (cum[e] - pos < 0.5 * s) {
                    break;
                }
                while (j + 1 < e && cum[j + 1] <= pos) {
                    ++j;
                }
                const double span = cum[j + 1] - cum[j];
                const double t = span > 1e-9 ? std::clamp((pos - cum[j]) / span, 0.0, 1.0) : 0.0;
                Thread th;
                th.a = lerpP(threads[j].a, threads[j + 1].a, t);
                th.b = lerpP(threads[j].b, threads[j + 1].b, t);
                out.push_back(th);
            }
        }
        out.push_back(threads[e]);
        start = e;
    }
    threads = std::move(out);
}

// Distance entre deux segments (0 s'ils se croisent).
double segment_distance(PointD a, PointD b, PointD c, PointD d) {
    if (segments_cross_strict(a, b, c, d)) {
        return 0.0;
    }
    const auto toSeg = [](PointD p, PointD s0, PointD s1) {
        const double dx = s1.x - s0.x;
        const double dy = s1.y - s0.y;
        const double l2 = dx * dx + dy * dy;
        const double t =
            l2 > 0.0 ? std::clamp(((p.x - s0.x) * dx + (p.y - s0.y) * dy) / l2, 0.0, 1.0) : 0.0;
        return dist(p, {s0.x + t * dx, s0.y + t * dy});
    };
    return std::min({toSeg(a, c, d), toSeg(b, c, d), toSeg(c, a, b), toSeg(d, a, b)});
}

// Coins vifs (HP-ENG-005). Un coin est un cap de l'axe (ligne des milieux) qui change de plus de
// `corner_angle_deg` sur une fenêtre de la demi-largeur locale. Dans la fenêtre de largeur
// totale autour du coin, les fils « d'éventail » contigus à la bissectrice (non perpendiculaires
// à la branche voisine et empilés sur la bissectrice) sont retirés (onglet : on garde le fil en
// bissectrice ; chevauchement : on le retire aussi), ou la colonne est coupée par un saut (coupe).
// Les barreaux et les sauts ne sont jamais touchés.
void apply_corners(std::vector<Thread>& threads, const SatinConfig& config) {
    const std::size_t n = threads.size();
    if (config.corner_mode == SatinCornerMode::None || n < 6) {
        return;
    }
    std::vector<PointD> mids(n);
    std::vector<double> cum(n, 0.0);
    for (std::size_t i = 0; i < n; ++i) {
        mids[i] = midP(threads[i].a, threads[i].b);
        if (i > 0) {
            cum[i] = cum[i - 1] + dist(mids[i], mids[i - 1]);
        }
    }
    const double thr = config.corner_angle_deg * std::numbers::pi / 180.0;
    std::vector<double> ang(n, 0.0);
    std::vector<PointD> h1(n);
    std::vector<PointD> h2(n);
    for (std::size_t i = 1; i + 1 < n; ++i) {
        if (threads[i].jump_before) {
            continue;
        }
        const double w = dist(threads[i].a, threads[i].b);
        const double reach = std::max(w * 0.5, 300.0);
        std::size_t j = i;
        while (j > 0 && cum[i] - cum[j] < reach) {
            --j;
        }
        std::size_t k = i;
        while (k + 1 < n && cum[k] - cum[i] < reach) {
            ++k;
        }
        if (cum[i] - cum[j] < reach || cum[k] - cum[i] < reach) {
            continue;
        }
        const PointD v1{mids[i].x - mids[j].x, mids[i].y - mids[j].y};
        const PointD v2{mids[k].x - mids[i].x, mids[k].y - mids[i].y};
        const double n1 = std::hypot(v1.x, v1.y);
        const double n2 = std::hypot(v2.x, v2.y);
        if (n1 < 1e-6 || n2 < 1e-6) {
            continue;
        }
        h1[i] = {v1.x / n1, v1.y / n1};
        h2[i] = {v2.x / n2, v2.y / n2};
        ang[i] = std::acos(std::clamp(h1[i].x * h2[i].x + h1[i].y * h2[i].y, -1.0, 1.0));
    }
    std::vector<bool> remove(n, false);
    std::size_t i = 1;
    while (i + 1 < n) {
        if (ang[i] < thr) {
            ++i;
            continue;
        }
        std::size_t last = i;
        while (last + 2 < n && ang[last + 1] >= thr) {
            ++last;
        }
        double best = 0.0;
        for (std::size_t q = i; q <= last; ++q) {
            best = std::max(best, ang[q]);
        }
        // Parmi les fils de cap maximal, celui qui est le plus proche de la bissectrice (le plus
        // perpendiculaire au cap moyen) ; à égalité, le premier : déterministe.
        std::size_t c = i;
        double bestScore = 2.0;
        for (std::size_t q = i; q <= last; ++q) {
            if (ang[q] < best - 1e-9) {
                continue;
            }
            const double hx = h1[q].x + h2[q].x;
            const double hy = h1[q].y + h2[q].y;
            const double hn = std::hypot(hx, hy);
            const double tl = dist(threads[q].a, threads[q].b);
            double score = 1.0;
            if (hn > 1e-6 && tl > 1e-6) {
                score = std::abs(((threads[q].b.x - threads[q].a.x) * hx +
                                  (threads[q].b.y - threads[q].a.y) * hy) /
                                 (hn * tl));
            }
            if (score < bestScore - 1e-9) {
                bestScore = score;
                c = q;
            }
        }
        if (config.corner_mode == SatinCornerMode::Cut) {
            threads[c + 1].jump_before = true;
        } else {
            // Un fil d'éventail est retiré s'il s'empile sur la bissectrice `c` (il la croise ou
            // l'approche à moins d'un demi-pas) sans être perpendiculaire à sa branche. On ne
            // retire que des fils CONTIGUS à `c`, en s'arrêtant au premier fil gardé, à un barreau
            // ou à un saut. Sans ces deux conditions, sur l'auto-satin du lettrage (défaut du
            // 2026-12-01), un coin pris au cœur d'un éventail de jonction (fil `c` de 3,3 mm dans
            // un « t » de 10 mm, caps h1/h2 faussés par l'éventail) retirait tous les fils de
            // fût à moins de 3,3 mm : la lettre perdait un pan entier et la liaison restante
            // traversait hors de la forme.
            const double radius = dist(threads[c].a, threads[c].b);
            const double pile =
                0.5 * static_cast<double>(std::max<std::int32_t>(1, config.density.value));
            constexpr double kFanSin = 0.17; // ~10 degrés d'écart à la perpendiculaire
            if (config.corner_mode == SatinCornerMode::Overlap && !threads[c].anchor &&
                !threads[c].jump_before) {
                remove[c] = true;
            }
            const auto fan = [&](std::size_t q) {
                if (q == 0 || q + 1 >= n || threads[q].anchor || threads[q].jump_before ||
                    std::abs(cum[q] - cum[c]) > radius) {
                    return false;
                }
                const double len = dist(threads[q].a, threads[q].b);
                if (len < 1e-6) {
                    return false;
                }
                const PointD tv{(threads[q].b.x - threads[q].a.x) / len,
                                (threads[q].b.y - threads[q].a.y) / len};
                const PointD& h = q < c ? h1[c] : h2[c];
                return std::abs(tv.x * h.x + tv.y * h.y) > kFanSin &&
                       segment_distance(threads[q].a, threads[q].b, threads[c].a, threads[c].b) <=
                           pile;
            };
            for (std::size_t q = c; q > 0 && !threads[q].jump_before && fan(q - 1); --q) {
                remove[q - 1] = true;
            }
            for (std::size_t q = c + 1; fan(q); ++q) {
                remove[q] = true;
            }
        }
        i = last + 1;
    }
    std::vector<Thread> out;
    out.reserve(n);
    for (std::size_t q = 0; q < n; ++q) {
        if (!remove[q]) {
            out.push_back(threads[q]);
        }
    }
    threads = std::move(out);
}

} // namespace

std::vector<SatinStation> satin_stations(const geometry::Path& rail_a, const geometry::Path& rail_b,
                                         const std::vector<SatinRungSeg>& rungs,
                                         Micrometers density, bool continuous) {
    std::vector<SatinStation> stations;
    const auto a = to_points(rail_a);
    auto b = to_points(rail_b);
    if (a.size() < 2 || b.size() < 2) {
        return stations;
    }
    if (!continuous && opposite_orientation(a, b)) {
        std::reverse(b.begin(), b.end());
    }
    const auto cumA = cumulative(a);
    const auto cumB = cumulative(b);
    const double dens = static_cast<double>(std::max<std::int32_t>(1, density.value));

    // Ancres = barreaux projetés sur les deux rails (abscisses curvilignes).
    // Un barreau est une station transversale, pas un élément de séquence :
    // `rungs` n'est pas garanti trié par l'appelant (édition manuelle future,
    // import). Trié ici par station projetée AVANT le filtre anti-croisement
    // -- sans ce tri, un rung placé en tête de vecteur mais loin le long de la
    // colonne verrouillait `anchors.back()` et faisait rejeter silencieusement
    // tous les rungs suivants (repli sur `fill_satin` sans barreaux, alors que
    // la doc promet des barreaux toujours traversés exactement).
    //
    // Après tri, deux ancres gardées doivent avancer d'au moins `anchorMinGap`
    // (la moitié du pas de densité) sur LES DEUX rails, pas juste `> 0` : un écart
    // non nul mais minuscule (barreaux quasi-dupliqués, ou dupliqués après
    // arrondi micromètre) crée un intervalle dégénéré entre deux ancres —
    // aucun point ré-échantillonné n'y trouve place
    // (resample_by_medial_spacing replie alors sur les deux seules bornes), et
    // les deux fils-ancres consécutifs qui l'encadrent se retrouvent soudés
    // sans le filtrage habituel de `ladder_correspondence` (le garde-fou anti-
    // croisement n'agit qu'À L'INTÉRIEUR d'un intervalle, jamais entre deux
    // intervalles adjacents). Si ce point dégénéré tombe près d'un virage
    // serré, les deux fils-ancres peuvent alors se croiser (reproduit par le
    // test "barreau dupliqué/quasi-dupliqué"). Fusionner (garder le premier
    // rencontré après tri, donc le plus proche du début de colonne) élimine
    // la cause plutôt que le symptôme.
    struct Anchor {
        double sa{0.0};
        double sb{0.0};
        PointD pa{};
        PointD pb{};
    };
    std::vector<Anchor> anchors;
    anchors.reserve(rungs.size());
    for (const auto& r : rungs) {
        Anchor an;
        an.pa = toD(r.first);
        an.pb = toD(r.second);
        an.sa = project_arclen(a, cumA, an.pa);
        an.sb = project_arclen(b, cumB, an.pb);
        anchors.push_back(an);
    }
    std::stable_sort(anchors.begin(), anchors.end(),
                     [](const Anchor& x, const Anchor& y) { return x.sa + x.sb < y.sa + y.sb; });
    const double anchorMinGap = dens * 0.5;
    std::vector<Anchor> kept;
    kept.reserve(anchors.size());
    for (const auto& an : anchors) {
        if (kept.empty() ||
            (an.sa > kept.back().sa + anchorMinGap && an.sb > kept.back().sb + anchorMinGap)) {
            kept.push_back(an);
        }
    }
    anchors = std::move(kept);
    if (anchors.size() < 2) {
        return {};
    }

    // Stations : correspondance locale monotone (ladder, voir plus haut) entre
    // barreaux consécutifs, ré-échantillonnée par pas fixe sur la ligne
    // médiane (≈ perpendiculaire aux fils). Remplace l'ancienne interpolation
    // par fraction d'abscisse UNIQUE sur tout l'intervalle (source
    // d'éventails/quasi-croisements en virage).
    const double maxStep = std::clamp(dens / 4.0, 100.0, 500.0);
    stations.push_back({toUm(anchors.front().pa), toUm(anchors.front().pb), true, false});
    for (std::size_t k = 0; k + 1 < anchors.size(); ++k) {
        const Anchor& a0 = anchors[k];
        const Anchor& a1 = anchors[k + 1];
        if (!continuous && non_ribbon_interval(a0.pa, a1.pa, a0.pb, a1.pb)) {
            // Saut : aucune station intermédiaire n'a de sens géométrique sur
            // cet intervalle (les deux rails divergent trop pour former un
            // ruban) -- le barreau suivant devient le point de reprise.
            stations.push_back({toUm(a1.pa), toUm(a1.pb), true, true});
            continue;
        }
        auto resampled = bevel_stations(a, cumA, a0.sa, a0.pa, a1.sa, a1.pa, b, cumB, a0.sb, a0.pb,
                                        a1.sb, a1.pb, dens);
        if (resampled.empty()) {
            const auto ladder = ladder_correspondence(a, cumA, a0.sa, a0.pa, a1.sa, a1.pa, b, cumB,
                                                      a0.sb, a0.pb, a1.sb, a1.pb, maxStep);
            resampled = resample_by_medial_spacing(ladder, a, cumA, b, cumB, dens);
        }
        for (std::size_t j = 1; j + 1 < resampled.size(); ++j) {
            stations.push_back({toUm(resampled[j].pa), toUm(resampled[j].pb), false, false});
        }
        stations.push_back({toUm(a1.pa), toUm(a1.pb), true, false}); // barreau traversé exactement
    }
    return stations;
}

// Bord irrégulier (HP-STI-022) : raccourcit côté A et/ou B de chaque fil d'une longueur issue d'un
// hash entier de (graine, indice, côté) dans [0 ; amplitude], sans jamais laisser moins de 0,4 mm.
void apply_jagged(std::vector<Thread>& threads, const SatinConfig& config) {
    if (config.jagged == SatinJaggedMode::None) {
        return;
    }
    constexpr double kMinWidth = 400.0;
    const double amp =
        std::clamp(static_cast<double>(config.jagged_amplitude.value), 200.0, 6'000.0);
    const bool doA =
        config.jagged == SatinJaggedMode::SideA || config.jagged == SatinJaggedMode::Both;
    const bool doB =
        config.jagged == SatinJaggedMode::SideB || config.jagged == SatinJaggedMode::Both;
    for (std::size_t i = 0; i < threads.size(); ++i) {
        auto& t = threads[i];
        const double w = dist(t.a, t.b);
        if (w <= kMinWidth) {
            continue;
        }
        double room = w - kMinWidth;
        const auto key = [&](std::uint64_t side) {
            return (static_cast<std::uint64_t>(config.jagged_seed) << 33) ^
                   (static_cast<std::uint64_t>(i) << 1) ^ side;
        };
        double cutA = doA ? jitter01(key(0)) * amp : 0.0;
        double cutB = doB ? jitter01(key(1)) * amp : 0.0;
        if (cutA + cutB > room) {
            const double f = room / (cutA + cutB);
            cutA *= f;
            cutB *= f;
        }
        const PointD a0 = t.a;
        const PointD b0 = t.b;
        t.a = lerpP(a0, b0, cutA / w);
        t.b = lerpP(b0, a0, cutB / w);
    }
}

SatinResult finish_satin_stations(const std::vector<SatinStation>& stations,
                                  const SatinConfig& config) {
    SatinResult result;
    if (stations.empty()) {
        return result;
    }
    const double comp = static_cast<double>(config.pull_compensation.value);
    const double density = static_cast<double>(std::max<std::int32_t>(1, config.density.value));
    std::vector<Thread> threads;
    threads.reserve(stations.size());
    for (const auto& st : stations) {
        threads.push_back({toD(st.a), toD(st.b), st.anchor, false, st.jump_before});
    }
    // Coins vifs puis espacement automatique (HP-ENG-005, HP-ENG-003) : inchangés si désactivés.
    if (!config.preserve_sweep_rows) {
        apply_corners(threads, config);
        if (config.auto_spacing) {
            apply_auto_spacing(threads, density);
        }
    } else if (config.corner_mode == SatinCornerMode::Cut) {
        // Explicit cuts are safe: they do not erase or move any row.
        apply_corners(threads, config);
    }
    apply_jagged(threads, config);
    const int nThreads = static_cast<int>(threads.size());

    // --- Terminaisons (§9) : réduit la largeur des fils aux deux bouts. ---
    for (int i = 0; i < nThreads; ++i) {
        const double fStart = cap_factor(config.cap_start, i, config.cap_length);
        const double fEnd = cap_factor(config.cap_end, nThreads - 1 - i, config.cap_length);
        const double f = std::min(fStart, fEnd);
        if (f < 1.0) {
            const PointD m = midP(threads[static_cast<std::size_t>(i)].a,
                                  threads[static_cast<std::size_t>(i)].b);
            threads[static_cast<std::size_t>(i)].a =
                lerpP(m, threads[static_cast<std::size_t>(i)].a, f);
            threads[static_cast<std::size_t>(i)].b =
                lerpP(m, threads[static_cast<std::size_t>(i)].b, f);
        }
    }

    // --- Points courts (§7) : dans un virage serré, le rail intérieur reçoit
    // des pénétrations rentrées (inset), ou est allégé (remove/redistribute). ---
    if (config.short_stitch != ShortStitchMode::Disabled && nThreads > 1) {
        const double minGap = static_cast<double>(config.short_stitch_min_gap.value);
        const int levels = std::max(1, config.short_stitch_levels);
        bool prevDropped = false;
        // MultiLevel : avance cumulée, à chaque profondeur, depuis le dernier fil qui l'a atteinte,
        // comptée sur les fils entiers et non sur les fils déjà rentrés.
        const bool staged = config.short_stitch == ShortStitchMode::MultiLevelInset;
        PointD wholeA = threads.front().a;
        PointD wholeB = threads.front().b;
        std::vector<double> since(static_cast<std::size_t>(levels) + 1, 0.0);
        bool sinceOnA = false;
        for (int i = 1; i < nThreads; ++i) {
            auto& t = threads[static_cast<std::size_t>(i)];
            auto& p = threads[static_cast<std::size_t>(i - 1)];
            const double advA = dist(t.a, staged ? wholeA : p.a);
            const double advB = dist(t.b, staged ? wholeB : p.b);
            wholeA = t.a;
            wholeB = t.b;
            const double lo = std::min(advA, advB);
            const double hi = std::max(advA, advB);
            const bool tight = hi > 1e-6 && (lo / hi) < config.short_stitch_curvature;
            if (!tight || lo >= minGap || t.anchor) {
                prevDropped = false;
                std::fill(since.begin(), since.end(), 0.0);
                continue;
            }
            const bool innerIsA = advA < advB;
            if (config.short_stitch == ShortStitchMode::RemoveAndRedistribute) {
                if (config.preserve_sweep_rows) {
                    // A missing full-width row leaves a visible gap at the
                    // outer rail. Shorten only the crowded inner penetration.
                    const PointD m = midP(t.a, t.b);
                    if (innerIsA) {
                        t.a = lerpP(t.a, m, config.short_stitch_inset);
                    } else {
                        t.b = lerpP(t.b, m, config.short_stitch_inset);
                    }
                    continue;
                }
                // Retire un fil serré sur deux (jamais deux d'affilée, jamais un
                // barreau) : le voisin couvre.
                if (!prevDropped) {
                    t.dropped = true;
                    prevDropped = true;
                } else {
                    prevDropped = false;
                }
                continue;
            }
            double frac = config.short_stitch_inset;
            if (staged) {
                // Chaque fil va aussi près du bord intérieur que la place le permet : moins le
                // virage laisse de place, moins de fils atteignent le bord.
                if (innerIsA != sinceOnA) {
                    std::fill(since.begin(), since.end(), 0.0);
                    sinceOnA = innerIsA;
                }
                const auto depth = [&](std::size_t level) {
                    return config.multi_level_inset * static_cast<double>(level) / levels;
                };
                std::size_t reached = since.size() - 1;
                for (std::size_t level = since.size(); level-- > 0;) {
                    since[level] += lo + (hi - lo) * depth(level) / 2.0;
                    reached = since[level] >= minGap ? level : reached;
                }
                std::fill(since.begin() + static_cast<std::ptrdiff_t>(reached), since.end(), 0.0);
                frac = depth(reached);
            }
            const PointD m = midP(t.a, t.b);
            if (innerIsA) {
                t.a = lerpP(t.a, m, frac);
            } else {
                t.b = lerpP(t.b, m, frac);
            }
            prevDropped = false;
        }
    }

    // --- Push (§11) : étend/rétracte la colonne aux extrémités le long de l'axe. ---
    const auto shiftEnd = [&](int idx, int nb, double amount) {
        if (amount == 0.0 || idx < 0 || nb < 0 || idx >= nThreads || nb >= nThreads) {
            return;
        }
        auto& t = threads[static_cast<std::size_t>(idx)];
        const PointD mi = midP(t.a, t.b);
        const PointD mn =
            midP(threads[static_cast<std::size_t>(nb)].a, threads[static_cast<std::size_t>(nb)].b);
        const double n = dist(mi, mn);
        if (n < 1e-6) {
            return;
        }
        // Une rétraction (amount < 0) ne doit jamais dépasser la station
        // voisine : au-delà, le premier (ou dernier) fil de la colonne se
        // retrouverait de l'AUTRE côté de son voisin, inversant leur ordre le
        // long de l'axe et produisant un point auto-croisé en tout début/fin
        // de colonne — défaut trouvé par revue (contrairement à la
        // compensation pull, bornée par `pull_max`, push n'avait aucune
        // borne). Une extension (amount > 0) reste volontairement non bornée :
        // elle éloigne le fil de la colonne sans jamais croiser un autre point.
        const double clamped = std::max(amount, -(n - 1.0));
        const PointD d{(mi.x - mn.x) / n * clamped, (mi.y - mn.y) / n * clamped};
        t.a = {t.a.x + d.x, t.a.y + d.y};
        t.b = {t.b.x + d.x, t.b.y + d.y};
    };
    shiftEnd(0, 1, static_cast<double>(config.push_start.value));
    shiftEnd(nThreads - 1, nThreads - 2, static_cast<double>(config.push_end.value));

    // Milieux + retrait aux extrémités (pour center/edge underlay).
    std::vector<PointD> mids(static_cast<std::size_t>(nThreads));
    for (int i = 0; i < nThreads; ++i) {
        mids[static_cast<std::size_t>(i)] =
            midP(threads[static_cast<std::size_t>(i)].a, threads[static_cast<std::size_t>(i)].b);
    }
    std::vector<double> cumMid(static_cast<std::size_t>(nThreads), 0.0);
    for (int i = 1; i < nThreads; ++i) {
        cumMid[static_cast<std::size_t>(i)] =
            cumMid[static_cast<std::size_t>(i - 1)] +
            dist(mids[static_cast<std::size_t>(i)], mids[static_cast<std::size_t>(i - 1)]);
    }
    const double totalMid = cumMid.back();
    const double retract = static_cast<double>(config.underlay_end_retract.value);
    const auto keepEnd = [&](int i) {
        return nThreads <= 2 || (cumMid[static_cast<std::size_t>(i)] >= retract &&
                                 cumMid[static_cast<std::size_t>(i)] <= totalMid - retract);
    };

    // --- Sous-couches (§10) : passes distinctes, ordre center -> edge -> zigzag. ---
    if (config.center_underlay) {
        // Ré-échantillonnée à `underlay_spacing`, PAS à la densité du zigzag
        // principal (`density`, généralement 4-5x plus fine) : la sous-couche
        // centrale se contentait jusqu'ici de reprendre le milieu de CHAQUE
        // fil du zigzag (`mids`, un point tous les `density`), produisant des
        // points d'environ 0,3-0,4 mm au lieu des ~2 mm attendus (défaut
        // trouvé en usage réel : avertissements `point-court` systématiques
        // sur la sous-couche de tout satin auto-généré, `underlay_spacing`
        // étant silencieusement ignoré par ce chemin alors qu'il est
        // implémenté et utilisé par `fill_satin`, cf. juste plus bas).
        const double spacing =
            static_cast<double>(std::max<std::int32_t>(1, config.underlay_spacing.value));
        const double lo = nThreads <= 2 ? 0.0 : retract;
        const double hi = nThreads <= 2 ? totalMid : std::max(lo, totalMid - retract);
        SatinPass center;
        if (hi - lo > 1e-6) {
            const int n = std::max(1, static_cast<int>(std::lround((hi - lo) / spacing)));
            for (int k = 0; k <= n; ++k) {
                const double target = lo + (hi - lo) * static_cast<double>(k) / n;
                center.points.push_back(toUm(point_at(mids, cumMid, target)));
            }
        }
        if (center.points.size() >= 2)
            result.underlays.push_back(std::move(center));
    }
    if (config.underlay_edge) {
        SatinPass ea;
        SatinPass eb;
        for (int i = 0; i < nThreads; ++i) {
            if (!keepEnd(i))
                continue;
            const auto& t = threads[static_cast<std::size_t>(i)];
            const double half = dist(t.a, t.b) * 0.5;
            const double ins =
                std::min(static_cast<double>(config.underlay_edge_inset.value), half * 0.9);
            const double f = half > 1e-6 ? ins / (2.0 * half) : 0.0; // fraction a->b
            ea.points.push_back(toUm(lerpP(t.a, t.b, f)));
            eb.points.push_back(toUm(lerpP(t.b, t.a, f)));
        }
        if (ea.points.size() >= 2)
            result.underlays.push_back(std::move(ea));
        if (eb.points.size() >= 2)
            result.underlays.push_back(std::move(eb));
    }
    if (config.underlay_zigzag && nThreads >= 2) {
        const double zs =
            static_cast<double>(std::max<std::int32_t>(1, config.underlay_zigzag_spacing.value));
        const int stride = std::max(1, static_cast<int>(std::lround(zs / density)));
        const double wf = std::clamp(config.underlay_zigzag_width, 0.1, 1.0);
        SatinPass zz;
        for (int i = 0; i < nThreads; i += stride) {
            const PointD m = mids[static_cast<std::size_t>(i)];
            zz.points.push_back(toUm(lerpP(m, threads[static_cast<std::size_t>(i)].a, wf)));
            zz.points.push_back(toUm(lerpP(m, threads[static_cast<std::size_t>(i)].b, wf)));
        }
        if (zz.points.size() >= 2)
            result.underlays.push_back(std::move(zz));
    }

    // --- Émission couche supérieure : zigzag + split + compensation asym. ---
    const double maxLen =
        static_cast<double>(std::max<std::int32_t>(1, config.max_stitch_length.value));
    const double pmax = static_cast<double>(config.pull_max.value);
    // Compensation adaptative : profil station par station sur la géométrie FINALE des fils
    // (après terminaisons, points courts et push), calculé une fois avant l'émission.
    std::vector<SatinPullSample> adaptive;
    if (config.adaptive_pull) {
        std::vector<SatinPullInput> in;
        in.reserve(threads.size());
        for (const auto& t : threads) {
            in.push_back({t.a.x, t.a.y, t.b.x, t.b.y, t.jump_before});
        }
        adaptive = adaptive_satin_pull(in, config.adaptive_model, pmax);
        result.pull_profile = adaptive;
    }
    int emitted = 0;
    PointD prevB{0.0, 0.0};
    for (int i = 0; i < nThreads; ++i) {
        const auto& t = threads[static_cast<std::size_t>(i)];
        if (t.dropped) {
            continue;
        }
        if (t.jump_before) {
            result.jump_before.push_back(result.satin.size());
        }
        PointD pa = t.a;
        PointD pb = t.b;
        const double w = dist(pa, pb);
        result.max_width_um = std::max(result.max_width_um, w);
        // Pull latérale : base symétrique (pull_compensation) + fixe + proportionnelle par côté.
        const double baseA =
            config.adaptive_pull ? adaptive[static_cast<std::size_t>(i)].left_um : comp;
        const double baseB =
            config.adaptive_pull ? adaptive[static_cast<std::size_t>(i)].right_um : comp;
        const double offA =
            std::clamp(baseA + config.pull_left.value + config.pull_left_prop * w, 0.0, pmax);
        const double offB =
            std::clamp(baseB + config.pull_right.value + config.pull_right_prop * w, 0.0, pmax);
        if (w > 1e-6) {
            const double ux = (pa.x - pb.x) / w;
            const double uy = (pa.y - pb.y) / w;
            pa = {pa.x + ux * offA, pa.y + uy * offA};
            pb = {pb.x - ux * offB, pb.y - uy * offB};
        }
        // Trajet retour B_{i-1} -> A_i : un point de fil à part entière, fractionné
        // comme les traversées quand l'option est active.
        if (config.split_connecting_throws && config.split_stitch != SplitStitchMode::Disabled &&
            emitted > 0 && !t.jump_before) {
            const double back = dist(prevB, pa);
            if (back > maxLen) {
                const double segLen =
                    config.split_length.value > 0
                        ? std::min(maxLen, static_cast<double>(config.split_length.value))
                        : maxLen;
                const int nback = std::max(1, static_cast<int>(std::ceil(back / segLen)) - 1);
                for (int s = 1; s <= nback; ++s) {
                    double frac = static_cast<double>(s) / (nback + 1);
                    const double amp = 0.35 / (nback + 1);
                    if (config.split_stitch == SplitStitchMode::Staggered) {
                        frac += (emitted % 2 == 0 ? -amp : amp); // opposé à la traversée
                    } else if (config.split_stitch == SplitStitchMode::DeterministicJitter) {
                        const std::uint64_t h = config.split_seed * 1000003ull +
                                                static_cast<std::uint64_t>(emitted) * 97ull +
                                                static_cast<std::uint64_t>(s) + 50021ull;
                        frac += (jitter01(h) * 2.0 - 1.0) * amp;
                    }
                    frac = std::clamp(frac, 0.05, 0.95);
                    result.satin.push_back(toUm(lerpP(prevB, pa, frac)));
                }
            }
        }
        result.satin.push_back(toUm(pa));
        const double len = dist(pa, pb);
        if (config.split_stitch != SplitStitchMode::Disabled && len > maxLen) {
            const double segLen =
                config.split_length.value > 0
                    ? std::min(maxLen, static_cast<double>(config.split_length.value))
                    : maxLen;
            const int nsplit = std::max(1, static_cast<int>(std::ceil(len / segLen)) - 1);
            const bool wideThrow =
                w > static_cast<double>(config.wide_throw_width.value) && i > 0 && i + 1 < nThreads;
            PointD tangent{0.0, 0.0};
            double wideOffset = 0.0;
            if (wideThrow) {
                const PointD prevMid = mids[static_cast<std::size_t>(i - 1)];
                const PointD nextMid = mids[static_cast<std::size_t>(i + 1)];
                const double tn = dist(prevMid, nextMid);
                if (tn > 1e-6) {
                    tangent = {(nextMid.x - prevMid.x) / tn, (nextMid.y - prevMid.y) / tn};
                    const double advancePrev = cumMid[static_cast<std::size_t>(i)] -
                                               cumMid[static_cast<std::size_t>(i - 1)];
                    const double advanceNext = cumMid[static_cast<std::size_t>(i + 1)] -
                                               cumMid[static_cast<std::size_t>(i)];
                    const double amp =
                        std::max(0.0, config.wide_throw_zigzag_amplitude) * (w * 0.5);
                    wideOffset = std::min(amp, 0.4 * std::min(advancePrev, advanceNext));
                }
            }
            for (int s = 1; s <= nsplit; ++s) {
                double frac = static_cast<double>(s) / (nsplit + 1);
                const double amp = 0.35 / (nsplit + 1);
                if (config.split_stitch == SplitStitchMode::Staggered) {
                    frac += (emitted % 2 == 0 ? amp : -amp);
                } else if (config.split_stitch == SplitStitchMode::DeterministicJitter) {
                    const std::uint64_t h = config.split_seed * 1000003ull +
                                            static_cast<std::uint64_t>(emitted) * 97ull +
                                            static_cast<std::uint64_t>(s);
                    frac += (jitter01(h) * 2.0 - 1.0) * amp;
                }
                frac = std::clamp(frac, 0.05, 0.95);
                PointD splitPoint = lerpP(pa, pb, frac);
                if (wideOffset > 0.0) {
                    const double sign = ((emitted + s) % 2 == 0) ? 1.0 : -1.0;
                    splitPoint = {splitPoint.x + tangent.x * wideOffset * sign,
                                  splitPoint.y + tangent.y * wideOffset * sign};
                }
                result.satin.push_back(toUm(splitPoint));
            }
        }
        result.satin.push_back(toUm(pb));
        if (config.track_stations) {
            result.station_ends.push_back(result.satin.size());
        }
        prevB = pb;
        ++emitted;
    }
    return result;
}

SatinResult fill_satin_columns(const geometry::Path& rail_a, const geometry::Path& rail_b,
                               const std::vector<SatinRungSeg>& rungs, const SatinConfig& config) {
    if (rungs.size() < 2) {
        return fill_satin(rail_a, rail_b, config); // satin manuel / legacy
    }
    const auto stations = satin_stations(rail_a, rail_b, rungs, config.density, config.continuous);
    if (stations.size() < 2) {
        return fill_satin(rail_a, rail_b, config);
    }
    return finish_satin_stations(stations, config);
}

SatinResult fill_satin(const geometry::Path& rail_a, const geometry::Path& rail_b,
                       const SatinConfig& config) {
    SatinResult result;
    const auto a = to_points(rail_a);
    auto b = to_points(rail_b);
    if (a.size() < 2 || b.size() < 2) {
        return result;
    }
    if (opposite_orientation(a, b)) {
        std::reverse(b.begin(), b.end());
    }
    const auto cumA = cumulative(a);
    const auto cumB = cumulative(b);
    const double lenA = cumA.back();
    const double lenB = cumB.back();
    const double density = static_cast<double>(std::max<std::int32_t>(1, config.density.value));
    const double comp = static_cast<double>(config.pull_compensation.value);

    // Correspondance locale monotone (ladder, cf. fill_satin_columns) sur tout
    // le rail : remplace l'ancien appariement par fraction d'abscisse
    // identique sur les deux rails (source d'éventails/croisements dès que les
    // rails divergent en longueur ou en courbure, p. ex. virage/coude).
    const double maxStep = std::clamp(density / 4.0, 100.0, 500.0);
    auto resampled = bevel_stations(a, cumA, 0.0, a.front(), lenA, a.back(), b, cumB, 0.0,
                                    b.front(), lenB, b.back(), density);
    std::vector<CorrespondencePoint> ladder;
    if (resampled.empty() || config.center_underlay) {
        ladder = ladder_correspondence(a, cumA, 0.0, a.front(), lenA, a.back(), b, cumB, 0.0,
                                       b.front(), lenB, b.back(), maxStep);
    }

    // Sous-couche : point droit sur l'axe central (aller simple, pas grossier).
    if (config.center_underlay) {
        const double uspace =
            static_cast<double>(std::max<std::int32_t>(1, config.underlay_spacing.value));
        auto underlay = bevel_stations(a, cumA, 0.0, a.front(), lenA, a.back(), b, cumB, 0.0,
                                       b.front(), lenB, b.back(), uspace);
        if (underlay.empty()) {
            underlay = resample_by_medial_spacing(ladder, a, cumA, b, cumB, uspace);
        }
        SatinPass center;
        center.points.reserve(underlay.size());
        for (const auto& cp : underlay) {
            center.points.push_back(toUm(midP(cp.pa, cp.pb)));
        }
        result.underlays.push_back(std::move(center));
    }

    // Satin : zigzag A0, B0, B1, A1, A2, B2, … en avançant sur la correspondance.
    if (resampled.empty()) {
        resampled = resample_by_medial_spacing(ladder, a, cumA, b, cumB, density);
    }
    result.satin.reserve(resampled.size() * 2);
    // Compensation adaptative (`PullMode::Adaptive`) : profil local sur les stations du ruban.
    if (config.adaptive_pull) {
        std::vector<SatinPullInput> in;
        in.reserve(resampled.size());
        for (const auto& cp : resampled) {
            in.push_back({cp.pa.x, cp.pa.y, cp.pb.x, cp.pb.y, false});
        }
        result.pull_profile = adaptive_satin_pull(in, config.adaptive_model,
                                                  static_cast<double>(config.pull_max.value));
    }
    for (std::size_t i = 0; i < resampled.size(); ++i) {
        PointD pa = resampled[i].pa;
        PointD pb = resampled[i].pb;
        result.max_width_um = std::max(result.max_width_um, dist(pa, pb));
        if (config.adaptive_pull) {
            const double w = dist(pa, pb);
            if (w > 1e-6) {
                const double ux = (pa.x - pb.x) / w;
                const double uy = (pa.y - pb.y) / w;
                const SatinPullSample& p = result.pull_profile[i];
                pa = {pa.x + ux * p.left_um, pa.y + uy * p.left_um};
                pb = {pb.x - ux * p.right_um, pb.y - uy * p.right_um};
            }
        } else {
            std::tie(pa, pb) = compensate(pa, pb, comp);
        }
        // Alternance du bord de départ pour former le zigzag.
        if (i % 2 == 0) {
            result.satin.push_back(toUm(pa));
            result.satin.push_back(toUm(pb));
        } else {
            result.satin.push_back(toUm(pb));
            result.satin.push_back(toUm(pa));
        }
        if (config.track_stations) {
            result.station_ends.push_back(result.satin.size());
        }
    }
    return result;
}

std::vector<SatinRungSeg> default_rungs(const geometry::Path& rail_a, const geometry::Path& rail_b,
                                        Micrometers spacing) {
    std::vector<SatinRungSeg> out;
    const auto a = to_points(rail_a);
    auto b = to_points(rail_b);
    if (a.size() < 2 || b.size() < 2) {
        return out;
    }
    if (opposite_orientation(a, b)) {
        std::reverse(b.begin(), b.end());
    }
    const auto cumA = cumulative(a);
    const auto cumB = cumulative(b);
    const double lenA = cumA.back();
    const double lenB = cumB.back();
    const double sp = static_cast<double>(std::max<std::int32_t>(1, spacing.value));
    const double maxStep = std::clamp(sp / 4.0, 100.0, 500.0);
    auto resampled = bevel_stations(a, cumA, 0.0, a.front(), lenA, a.back(), b, cumB, 0.0,
                                    b.front(), lenB, b.back(), sp);
    if (resampled.empty()) {
        const auto ladder = ladder_correspondence(a, cumA, 0.0, a.front(), lenA, a.back(), b, cumB,
                                                  0.0, b.front(), lenB, b.back(), maxStep);
        resampled = resample_by_medial_spacing(ladder, a, cumA, b, cumB, sp);
    }
    out.reserve(resampled.size());
    for (const auto& cp : resampled) {
        out.emplace_back(toUm(cp.pa), toUm(cp.pb));
    }
    return out;
}

std::optional<std::pair<geometry::Path, geometry::Path>>
rails_from_contour(const geometry::Path& contour) {
    // The extrema must index the SAME geometry later used to build the rails.
    // A Bezier contour can flatten to many more points than original PathNodes;
    // indexing contour.nodes with a flattened index was out of bounds.
    const auto flat = geometry::flatten(contour, kRailFlattenTolerance);
    const auto& pts = flat.points;
    if (pts.size() < 4) {
        return std::nullopt;
    }

    // The diameter of a point set is attained by two vertices of its convex
    // hull. Monotone chain + rotating calipers: O(n log n) time, O(n) space,
    // instead of testing every pair (O(n^2)) on dense segmented contours.
    std::vector<std::size_t> sorted(pts.size());
    std::iota(sorted.begin(), sorted.end(), std::size_t{0});
    const auto lessPoint = [&](std::size_t a, std::size_t b) {
        if (pts[a].x.value != pts[b].x.value) {
            return pts[a].x.value < pts[b].x.value;
        }
        if (pts[a].y.value != pts[b].y.value) {
            return pts[a].y.value < pts[b].y.value;
        }
        return a < b; // deterministic choice for duplicate coordinates
    };
    std::sort(sorted.begin(), sorted.end(), lessPoint);
    const auto samePoint = [&](std::size_t a, std::size_t b) { return pts[a] == pts[b]; };
    sorted.erase(std::unique(sorted.begin(), sorted.end(), samePoint), sorted.end());
    if (sorted.size() < 2) {
        return std::nullopt;
    }

    const auto cross = [&](std::size_t a, std::size_t b, std::size_t c) {
        const long double abx = static_cast<long double>(pts[b].x.value) - pts[a].x.value;
        const long double aby = static_cast<long double>(pts[b].y.value) - pts[a].y.value;
        const long double acx = static_cast<long double>(pts[c].x.value) - pts[a].x.value;
        const long double acy = static_cast<long double>(pts[c].y.value) - pts[a].y.value;
        return abx * acy - aby * acx;
    };
    std::vector<std::size_t> hull;
    hull.reserve(sorted.size() * 2);
    for (const std::size_t i : sorted) {
        while (hull.size() >= 2 && cross(hull[hull.size() - 2], hull.back(), i) <= 0.0L) {
            hull.pop_back();
        }
        hull.push_back(i);
    }
    const std::size_t lowerSize = hull.size();
    for (std::size_t k = sorted.size() - 1; k-- > 0;) {
        const std::size_t i = sorted[k];
        while (hull.size() > lowerSize && cross(hull[hull.size() - 2], hull.back(), i) <= 0.0L) {
            hull.pop_back();
        }
        hull.push_back(i);
    }
    hull.pop_back(); // duplicated first hull vertex
    if (hull.size() < 2) {
        return std::nullopt;
    }

    const auto distanceSquared = [&](std::size_t a, std::size_t b) {
        const long double dx = static_cast<long double>(pts[a].x.value) - pts[b].x.value;
        const long double dy = static_cast<long double>(pts[a].y.value) - pts[b].y.value;
        return dx * dx + dy * dy;
    };
    std::size_t iEnd0 = 0;
    std::size_t iEnd1 = 0;
    long double best = -1.0L;
    const auto consider = [&](std::size_t a, std::size_t b) {
        const auto lo = std::min(a, b);
        const auto hi = std::max(a, b);
        const long double d2 = distanceSquared(lo, hi);
        if (d2 > best || (d2 == best && std::pair{lo, hi} < std::pair{iEnd0, iEnd1})) {
            best = d2;
            iEnd0 = lo;
            iEnd1 = hi;
        }
    };
    std::size_t j = 1;
    const std::size_t h = hull.size();
    for (std::size_t i = 0; i < h; ++i) {
        const std::size_t next = (i + 1) % h;
        const auto area = [&](std::size_t k) {
            return std::abs(cross(hull[i], hull[next], hull[k]));
        };
        while (area((j + 1) % h) > area(j)) {
            j = (j + 1) % h;
        }
        consider(hull[i], hull[j]);
        consider(hull[next], hull[j]);
        // With parallel edges, both antipodal candidates may be tied in area.
        // Include the next one so the diameter and tie-breaking stay exact.
        if (area((j + 1) % h) == area(j)) {
            consider(hull[i], hull[(j + 1) % h]);
            consider(hull[next], hull[(j + 1) % h]);
        }
    }
    if (best <= 0.0L) {
        return std::nullopt;
    }

    geometry::Path railA;
    geometry::Path railB;
    railA.closed = false;
    railB.closed = false;
    railA.nodes.reserve(iEnd0 < iEnd1 ? iEnd1 - iEnd0 + 1 : 2);
    railB.nodes.reserve(pts.size() - (iEnd1 - iEnd0) + 1);
    const auto append = [&](geometry::Path& rail, std::size_t idx) {
        rail.nodes.push_back({pts[idx], geometry::NodeType::Corner, std::nullopt, std::nullopt});
    };
    for (std::size_t i = iEnd0; i != iEnd1; i = (i + 1) % pts.size()) {
        append(railA, i);
    }
    append(railA, iEnd1);
    for (std::size_t i = iEnd1; i != iEnd0; i = (i + 1) % pts.size()) {
        append(railB, i);
    }
    append(railB, iEnd0);
    std::reverse(railB.nodes.begin(), railB.nodes.end());
    return std::pair{std::move(railA), std::move(railB)};
}

} // namespace openstitch::stitch_generation
