// SPDX-License-Identifier: Apache-2.0
#include "openstitch/auto_satin/parallel_sweep.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "chord.hpp"
#include "coverage.hpp"
#include "geometry_detail.hpp"
#include "openstitch/geometry/moments.hpp"
#include "openstitch/geometry/polyline.hpp"

namespace openstitch::auto_satin {

namespace {

using detail::ChordInterval;
using detail::P2;

constexpr double kMinOverlapUm = 1.0; // recouvrement minimal pour relier deux intervalles

Vec2um to_um(P2 p) {
    return Vec2um{Micrometers{static_cast<std::int32_t>(std::lround(p.x))},
                  Micrometers{static_cast<std::int32_t>(std::lround(p.y))}};
}

// Angle des traversées : explicite, ou perpendiculaire à l'axe principal d'inertie quand la
// forme est assez allongée (les fils traversent sa largeur), horizontal sinon.
double sweep_angle(const geometry::PathSet& region, const SkeletonSatinParameters& params) {
    if (!params.sweep_auto_angle) {
        return params.sweep_angle_rad;
    }
    if (const auto pa = geometry::principal_axis({region}); pa && pa->anisotropy > 1.3) {
        return pa->angle.radians + std::numbers::pi / 2.0;
    }
    return 0.0;
}

// Fixed-angle scan conversion. Each edge enters/leaves the active set once.
// Half-open intervals match line_intervals: a vertex is counted only on its
// lower sweep side. Coordinates are projected once, not for every row.
class ActiveEdges {
public:
    ActiveEdges(const std::vector<detail::Poly>& polys, P2 u, P2 n) : u_(u), n_(n) {
        for (const auto& poly : polys) {
            for (std::size_t i = 0; i < poly.size(); ++i) {
                const P2 a = poly[i];
                const P2 b = poly[(i + 1) % poly.size()];
                const double sa = detail::dot(a, n);
                const double sb = detail::dot(b, n);
                edges_.push_back({std::min(sa, sb), std::max(sa, sb), a, b});
            }
        }
        // total-order-ok: equal starts are indiscernable after sorting intersections.
        std::stable_sort(edges_.begin(), edges_.end(),
                         [](const Edge& a, const Edge& b) { return a.lo < b.lo; });
        active_.reserve(edges_.size());
    }

    const std::vector<ChordInterval>& row(double s) {
        // Conservative broad phase: exact half-open predicate below.
        constexpr double eps = 1e-5; // micrometres, below model resolution
        std::erase_if(active_, [&](std::size_t i) { return edges_[i].hi < s - eps; });
        while (next_ < edges_.size() && edges_[next_].lo <= s + eps) {
            if (edges_[next_].hi >= s - eps) {
                active_.push_back(next_);
            }
            ++next_;
        }
        hits_.clear();
        const P2 base = n_ * s;
        const auto side = [&](P2 p) {
            const P2 d = p - base;
            return u_.x * d.y - u_.y * d.x;
        };
        for (const auto i : active_) {
            const auto& e = edges_[i];
            const double sa = side(e.a);
            const double sb = side(e.b);
            if ((sa > 0.0) == (sb > 0.0)) {
                continue;
            }
            const P2 q = e.a + (e.b - e.a) * (sa / (sa - sb));
            hits_.push_back(detail::dot(u_, q - base));
        }
        // total-order-ok: scalar intersections
        std::sort(hits_.begin(), hits_.end());
        intervals_.clear();
        for (std::size_t i = 0; i + 1 < hits_.size(); i += 2) {
            if (hits_[i + 1] - hits_[i] > 1e-9) {
                intervals_.push_back({hits_[i], hits_[i + 1]});
            }
        }
        return intervals_;
    }

private:
    struct Edge {
        double lo;
        double hi;
        P2 a;
        P2 b;
    };
    P2 u_;
    P2 n_;
    std::vector<Edge> edges_;
    std::vector<std::size_t> active_;
    std::vector<double> hits_;
    std::vector<ChordInterval> intervals_;
    std::size_t next_{0};
};

struct Band {
    std::vector<SkeletonSatinCrossing> crossings;
    std::vector<Vec2um> axis;
};

// Un intervalle intérieur d'une droite, avec ses extrémités et ses bornes dans la coordonnée
// COMMUNE `u0` : deux droites d'angles différents ne partagent pas le paramètre `t`.
struct SweepInterval {
    ChordInterval chord;
    double lo{0.0};
    double hi{0.0};
    P2 a{};
    P2 b{};
};

double overlap(const SweepInterval& a, const SweepInterval& b) {
    return std::min(a.hi, b.hi) - std::max(a.lo, b.lo);
}

// Écart maximal d'une droite à l'angle de référence : au-delà, les droites ne progressent plus
// le long de la forme (60° = espacement doublé pour garder la densité).
constexpr double kMaxDeviationRad = std::numbers::pi / 3.0;
// Part de `spacing / demi-étendue` dont l'angle peut varier d'une droite à la suivante : au-delà,
// deux droites voisines se couperaient à l'intérieur de la forme.
constexpr double kSlewFactor = 0.25;

// Ramène un écart d'angle (modulo π) dans ]-π/2, π/2] ; ±90° exact tourne dans le sens positif
// (même règle que le squelette).
double wrap_half_pi(double d) {
    return d - std::numbers::pi * std::ceil(d / std::numbers::pi - 0.5);
}

// Guide projeté sur l'axe de balayage : position `s` et écart d'angle à la référence.
struct GuideStop {
    double s{0.0};
    double dev{0.0};
};

// Écart d'angle interpolé linéairement entre guides ; constant avant le premier et après le
// dernier. Les écarts sont déjà bornés à ±60° : l'interpolation directe est l'arc le plus court.
double field_deviation(const std::vector<GuideStop>& stops, double s) {
    if (stops.empty()) {
        return 0.0;
    }
    if (s <= stops.front().s) {
        return stops.front().dev;
    }
    if (s >= stops.back().s) {
        return stops.back().dev;
    }
    for (std::size_t i = 1; i < stops.size(); ++i) {
        if (s <= stops[i].s) {
            const double span = stops[i].s - stops[i - 1].s;
            if (!(span > 0.0)) {
                return stops[i].dev;
            }
            const double w = (s - stops[i - 1].s) / span;
            return stops[i - 1].dev + w * (stops[i].dev - stops[i - 1].dev);
        }
    }
    return stops.back().dev;
}

} // namespace

Result<SkeletonSatinResult> generate_parallel_sweep(const geometry::PathSet& curved,
                                                    const SkeletonSatinParameters& params) {
    // Les courbes sont aplaties (50 µm, comme la génération de points) : la région est ensuite
    // un polygone, quelle que soit l'origine de l'appelant (aperçu, API, export).
    const geometry::PathSet region = geometry::flatten_to_polygon(curved, Micrometers{50});
    SkeletonSatinResult result;
    auto& diag = result.diagnostics;
    // Région vide ou dégénérée : aucun guide ne peut s'appliquer. Recalculé plus bas sinon.
    diag.orphan_guides = static_cast<int>(params.guides.size());

    const std::vector<detail::Poly> polys = detail::region_polys(region);
    if (polys.empty()) {
        diag.messages.push_back("région vide : aucune traversée");
        return result;
    }
    const double spacing = std::max(50.0, static_cast<double>(params.spacing.value));
    const double minThread = static_cast<double>(params.min_thread_length.value);

    const double angle = sweep_angle(region, params);
    const P2 u{std::cos(angle), std::sin(angle)}; // direction des traversées
    const P2 n{-u.y, u.x};                        // direction du balayage

    double smin = 0.0;
    double smax = 0.0;
    bool first = true;
    for (const auto& p : polys.front()) { // l'extérieur borne la région
        const double s = detail::dot(p, n);
        smin = first ? s : std::min(smin, s);
        smax = first ? s : std::max(smax, s);
        first = false;
    }
    const double range = smax - smin;
    if (!(range > 0.0)) {
        diag.messages.push_back("région dégénérée : aucune traversée");
        return result;
    }

    // Guides : chacun fixe l'angle des fils à sa position le long de l'axe de balayage. Un guide
    // dont l'ancre sort de l'étendue de la forme est orphelin (signalé, ignoré).
    P2 centre{0.0, 0.0};
    for (const auto& p : polys.front()) {
        centre = centre + p;
    }
    centre = centre * (1.0 / static_cast<double>(polys.front().size()));
    double halfExtent = spacing; // demi-étendue le long des fils, bornant le taux de rotation
    for (const auto& p : polys.front()) {
        halfExtent = std::max(halfExtent, std::abs(detail::dot(p - centre, u)));
    }
    std::vector<GuideStop> stops;
    diag.orphan_guides = 0;
    const auto project = [&](Vec2um pt) {
        return detail::dot(P2{static_cast<double>(pt.x.value), static_cast<double>(pt.y.value)}, n);
    };
    for (const auto& g : params.guides) {
        // Guide droit : un seul arrêt (ancre + angle). Guide en courbe : un arrêt par sommet, dont
        // l'angle absolu des fils est perpendiculaire à la tangente du tracé en ce sommet (moyenne
        // des deux segments voisins, modulo π) ; les sommets hors de l'étendue de la forme sont
        // ignorés un à un.
        std::vector<std::pair<Vec2um, double>> samples; // (position, angle en radians)
        std::vector<Vec2um> pts;
        for (const Vec2um& pt : g.path) {
            if (pts.empty() || pts.back() != pt) {
                pts.push_back(pt);
            }
        }
        bool absolute = g.absolute;
        if (pts.size() >= 2) {
            absolute = true;
            const auto seg = [&](std::size_t i) {
                return std::atan2(static_cast<double>(pts[i + 1].y.value - pts[i].y.value),
                                  static_cast<double>(pts[i + 1].x.value - pts[i].x.value));
            };
            for (std::size_t i = 0; i < pts.size(); ++i) {
                double a = 0.0;
                if (i == 0) {
                    a = seg(0);
                } else if (i + 1 == pts.size()) {
                    a = seg(i - 1);
                } else {
                    const double a0 = seg(i - 1);
                    const double a1 = seg(i);
                    a = 0.5 * std::atan2(std::sin(2.0 * a0) + std::sin(2.0 * a1),
                                         std::cos(2.0 * a0) + std::cos(2.0 * a1));
                }
                samples.emplace_back(pts[i], a + std::numbers::pi / 2.0);
            }
        } else {
            samples.emplace_back(g.anchor, g.angle_rad);
        }
        int kept = 0;
        for (const auto& [pt, rawAngle] : samples) {
            const double sPos = project(pt);
            if (sPos < smin - spacing || sPos > smax + spacing) {
                continue;
            }
            ++kept;
            const double raw = wrap_half_pi(absolute ? rawAngle - angle : rawAngle);
            const double dev = std::clamp(raw, -kMaxDeviationRad, kMaxDeviationRad);
            if (dev != raw) {
                ++diag.clamped_angle;
            }
            stops.push_back({sPos, dev});
        }
        if (kept == 0) {
            ++diag.orphan_guides;
        }
    }
    std::stable_sort(stops.begin(), stops.end(),
                     [](const GuideStop& a, const GuideStop& b) { return a.s < b.s; });
    if (diag.orphan_guides > 0) {
        diag.messages.push_back("balayage parallèle : " + std::to_string(diag.orphan_guides) +
                                " guide(s) hors de la forme ignoré(s)");
    }

    // Positions `s` des droites et écart d'angle de chacune. Sans guide : espacement constant
    // ajusté à l'étendue. Au moins deux stations pour une région plus courte que le pas :
    // une seule station serait ensuite supprimée, même si sa largeur est brodable.
    // Sous 0,2 mm, ne pas forcer deux stations sous-résolution DST.
    std::vector<double> lineS;
    std::vector<double> lineDev;
    if (stops.empty()) {
        const int minimumLines = range >= 200.0 ? 2 : 1;
        const int lines = std::max(minimumLines, static_cast<int>(std::ceil(range / spacing)));
        const double step = range / lines; // espacement réel, un peu inférieur à `spacing`
        lineS.reserve(static_cast<std::size_t>(lines));
        for (int k = 0; k < lines; ++k) {
            lineS.push_back(smin + (k + 0.5) * step);
        }
        lineDev.assign(lineS.size(), 0.0);
    } else {
        // L'espacement perpendiculaire aux fils vaut `pas · cos(écart)` : le pas le long de
        // l'axe est donc agrandi de 1/cos pour garder la densité. Les droites sont réparties
        // à égalité sur l'intégrale de cos(écart)/spacing.
        const int samples =
            std::clamp(static_cast<int>(std::ceil(range / (spacing / 4.0))), 1, 200000);
        const double h = range / samples;
        std::vector<double> cumulative(static_cast<std::size_t>(samples) + 1, 0.0);
        for (int j = 0; j < samples; ++j) {
            const double dev = field_deviation(stops, smin + (j + 0.5) * h);
            cumulative[static_cast<std::size_t>(j) + 1] =
                cumulative[static_cast<std::size_t>(j)] + h * std::cos(dev) / spacing;
        }
        const double total = cumulative.back();
        const int minimumLines = range >= 200.0 ? 2 : 1;
        const int lines = std::max(minimumLines, static_cast<int>(std::ceil(total)));
        lineS.reserve(static_cast<std::size_t>(lines));
        lineDev.reserve(static_cast<std::size_t>(lines));
        std::size_t j = 0;
        for (int k = 0; k < lines; ++k) {
            const double target = (k + 0.5) * total / lines;
            while (j + 1 < static_cast<std::size_t>(samples) && cumulative[j + 1] < target) {
                ++j;
            }
            const double span = cumulative[j + 1] - cumulative[j];
            const double w = span > 0.0 ? (target - cumulative[j]) / span : 0.0;
            const double s = smin + (static_cast<double>(j) + std::clamp(w, 0.0, 1.0)) * h;
            lineS.push_back(s);
            lineDev.push_back(field_deviation(stops, s));
        }
        // Taux de rotation borné (aller puis retour) : deux droites voisines ne se coupent pas
        // à l'intérieur de la forme. Un guide peut donc n'être atteint qu'en partie.
        const double slew = kSlewFactor * spacing / halfExtent;
        const std::vector<double> wanted = lineDev;
        for (std::size_t k = 1; k < lineDev.size(); ++k) {
            lineDev[k] = lineDev[k - 1] + std::clamp(lineDev[k] - lineDev[k - 1], -slew, slew);
        }
        for (std::size_t k = lineDev.size(); k-- > 1;) {
            lineDev[k - 1] = lineDev[k] + std::clamp(lineDev[k - 1] - lineDev[k], -slew, slew);
        }
        for (std::size_t k = 0; k < lineDev.size(); ++k) {
            if (std::abs(lineDev[k] - wanted[k]) > 1e-9) {
                ++diag.clamped_angle;
            }
        }
    }

    // Rotating guides retain the general intersection path.
    std::optional<ActiveEdges> activeEdges;
    if (stops.empty()) {
        activeEdges.emplace(polys, u, n);
    }
    std::vector<Band> bands;
    std::vector<SweepInterval> prev;
    std::vector<int> prevBand;
    for (std::size_t k = 0; k < lineS.size(); ++k) {
        const double s = lineS[k];
        // Sans guide : droite perpendiculaire au balayage (historique). Avec guides : droite qui
        // passe par l'axe de balayage (centre de la forme) et pivote selon l'écart d'angle.
        const P2 base = stops.empty() ? n * s : centre + n * (s - detail::dot(centre, n));
        const double theta = angle + lineDev[k];
        const P2 dir = stops.empty() ? u : P2{std::cos(theta), std::sin(theta)};
        std::vector<SweepInterval> cur;
        std::vector<ChordInterval> general;
        if (!activeEdges) {
            general = detail::line_intervals(polys, base, dir);
        }
        const auto& intervals = activeEdges ? activeEdges->row(s) : general;
        cur.reserve(intervals.size());
        for (const auto& iv : intervals) {
            if (iv.length() < minThread) {
                ++diag.too_short;
                continue;
            }
            SweepInterval si;
            si.chord = iv;
            si.a = base + dir * iv.t_lo;
            si.b = base + dir * iv.t_hi;
            if (stops.empty()) {
                si.lo = iv.t_lo;
                si.hi = iv.t_hi;
            } else {
                const double ca = detail::dot(si.a, u);
                const double cb = detail::dot(si.b, u);
                si.lo = std::min(ca, cb);
                si.hi = std::max(ca, cb);
            }
            cur.push_back(si);
        }
        // Appariement un à un avec la ligne précédente ; toute division ou fusion ferme les
        // bandes concernées et ouvre de nouvelles bandes (pas de couture à travers le vide).
        std::vector<int> prevLinks(prev.size(), 0);
        std::vector<int> curLinks(cur.size(), 0);
        std::vector<int> curMatch(cur.size(), -1);
        // Both interval lists are ordered and disjoint along u. Walk them
        // together instead of testing every pair (important for combs/holes).
        std::size_t ip = 0;
        std::size_t ic = 0;
        while (ip < prev.size() && ic < cur.size()) {
            if (overlap(prev[ip], cur[ic]) > kMinOverlapUm) {
                ++prevLinks[ip];
                ++curLinks[ic];
                curMatch[ic] = static_cast<int>(ip);
            }
            if (prev[ip].hi < cur[ic].hi) {
                ++ip;
            } else if (cur[ic].hi < prev[ip].hi) {
                ++ic;
            } else {
                ++ip;
                ++ic;
            }
        }
        std::vector<int> curBand(cur.size(), -1);
        for (std::size_t j = 0; j < cur.size(); ++j) {
            const int i = curMatch[j];
            if (i >= 0 && curLinks[j] == 1 && prevLinks[static_cast<std::size_t>(i)] == 1) {
                curBand[j] = prevBand[static_cast<std::size_t>(i)];
            } else {
                curBand[j] = static_cast<int>(bands.size());
                bands.emplace_back();
            }
            Band& band = bands[static_cast<std::size_t>(curBand[j])];
            const P2 a = cur[j].a;
            const P2 b = cur[j].b;
            band.crossings.push_back({to_um(a), to_um(b)});
            band.axis.push_back(to_um((a + b) * 0.5));
        }
        prev = std::move(cur);
        prevBand = std::move(curBand);
    }

    int singles = 0;
    for (auto& band : bands) {
        if (band.crossings.size() == 1) {
            // A split/merge may isolate a perfectly valid traversal. Keep it
            // as its own sewing pass instead of linking across a hole.
            ++singles;
            if (lineS.size() < 2) {
                continue; // global extent below the existing minimum
            }
        }
        SkeletonSatinColumn column;
        column.crossings = std::move(band.crossings);
        result.columns.push_back(std::move(column));
        result.axes.push_back(std::move(band.axis));
    }
    diag.pieces = static_cast<int>(result.columns.size());
    if (singles > 0) {
        diag.messages.push_back("balayage parallèle : " + std::to_string(singles) +
                                (lineS.size() < 2 ? " bande(s) d'un seul fil ignorée(s)"
                                                  : " traversée(s) isolée(s) conservée(s)"));
    }
    if (result.columns.empty()) {
        diag.messages.push_back("balayage parallèle : aucune bande continue");
    }
    if (params.measure_coverage) {
        detail::measure_coverage(region, result);
    }
    return result;
}

} // namespace openstitch::auto_satin
