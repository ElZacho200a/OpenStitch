// SPDX-License-Identifier: Apache-2.0
#include "openstitch/stitch_generation/directional_fill.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <limits>
#include <memory>
#include <numbers>
#include <utility>

#include "fill_geometry.hpp"
#include "openstitch/auto_satin/auto_satin.hpp"
#include "openstitch/geometry/boolean.hpp"
#include "openstitch/geometry/moments.hpp"
#include "openstitch/geometry/offset.hpp"
#include "openstitch/geometry/polyline.hpp"
#include "openstitch/geometry/primitives.hpp"
#include "openstitch/geometry/simplify.hpp"
#include "openstitch/stitch_generation/adaptive_pull.hpp"
#include "openstitch/stitch_generation/row_mask.hpp"

namespace openstitch::stitch_generation {

namespace {

constexpr double kPi = std::numbers::pi;

// Bornes métier de la longueur de point (µm) : cible bornée à [1 ; 7] mm,
// aucun point plus court que 0,5 mm (y compris aux extrémités de ligne).
constexpr double kMinTarget = 1'000.0;
constexpr double kMaxTarget = 7'000.0;
constexpr double kMinStitch = 500.0;
// Tolérance d'aplatissement des guides/contours (µm).
constexpr Micrometers kFlattenTolerance{50};
// Écart maximal toléré entre une corde (point cousu) et la ligne de courant
// qu'elle approxime ; au-delà, la corde est scindée.
constexpr double kMaxSagitta = 150.0;
// Amplitude maximale de l'ondulation de direction « fait main » (à 100 %).
constexpr double kMaxHandmadeTurn = 6.0 * kPi / 180.0;
// Maille du bruit lissé de direction (µm) : l'ondulation varie à l'échelle
// de quelques millimètres, jamais d'un point à l'autre.
constexpr double kNoiseCell = 5'000.0;

// --- Petite algèbre 2D (µm, double) -----------------------------------------

struct P2 {
    double x{0.0};
    double y{0.0};
};

P2 operator+(P2 a, P2 b) {
    return {a.x + b.x, a.y + b.y};
}
P2 operator-(P2 a, P2 b) {
    return {a.x - b.x, a.y - b.y};
}
P2 operator*(P2 a, double k) {
    return {a.x * k, a.y * k};
}
double dot(P2 a, P2 b) {
    return a.x * b.x + a.y * b.y;
}
double cross(P2 a, P2 b) {
    return a.x * b.y - a.y * b.x;
}
double norm(P2 a) {
    return std::sqrt(dot(a, a));
}
double dist2(P2 a, P2 b) {
    return dot(a - b, a - b);
}
double dist(P2 a, P2 b) {
    return std::sqrt(dist2(a, b));
}
double orient(P2 a, P2 b, P2 c) {
    return cross(b - a, c - a);
}
P2 to_p2(Vec2um v) {
    return {static_cast<double>(v.x.value), static_cast<double>(v.y.value)};
}
Vec2um to_um(P2 p) {
    return Vec2um{Micrometers{static_cast<std::int32_t>(std::lround(p.x))},
                  Micrometers{static_cast<std::int32_t>(std::lround(p.y))}};
}
// Orientation (vecteur unitaire, signe indifférent) -> vecteur sur l'angle
// DOUBLÉ : t et -t donnent le même résultat, ce qui rend l'interpolation
// insensible au sens de parcours des guides.
P2 doubled(P2 t) {
    return {t.x * t.x - t.y * t.y, 2.0 * t.x * t.y};
}
P2 from_angle(double a) {
    return {std::cos(a), std::sin(a)};
}
int posmod(int a, int m) {
    const int r = a % m;
    return r < 0 ? r + m : r;
}

// --- Pseudo-aléatoire à graine fixe (Phase 3) --------------------------------
//
// Jamais `std::uniform_real_distribution` : sa sortie dépend de
// l'implémentation de la bibliothèque standard. Un hachage splitmix64 donne
// la même valeur sur toute plateforme, pour une clé donnée — c'est ce qui
// garantit « même projet, même résultat ».

std::uint64_t splitmix(std::uint64_t x) {
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27U)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31U);
}

// Valeur dans [-1, 1], fonction pure de (graine, a, b, c).
double hash_unit(std::uint32_t seed, std::int64_t a, std::int64_t b, std::int64_t c) {
    std::uint64_t h = splitmix(static_cast<std::uint64_t>(seed));
    h = splitmix(h ^ static_cast<std::uint64_t>(a));
    h = splitmix(h ^ static_cast<std::uint64_t>(b));
    h = splitmix(h ^ static_cast<std::uint64_t>(c));
    const double unit = static_cast<double>(h >> 11U) * (1.0 / 9007199254740992.0); // [0,1)
    return unit * 2.0 - 1.0;
}

// Bruit de valeur lissé (interpolation smoothstep entre des valeurs tirées
// aux nœuds d'un réseau de pas `kNoiseCell`), dans [-1, 1]. Continu : deux
// points voisins reçoivent presque la même perturbation.
double smooth_noise(std::uint32_t seed, P2 p) {
    const double gx = p.x / kNoiseCell;
    const double gy = p.y / kNoiseCell;
    const double fx0 = std::floor(gx);
    const double fy0 = std::floor(gy);
    const auto ix = static_cast<std::int64_t>(fx0);
    const auto iy = static_cast<std::int64_t>(fy0);
    const double tx = gx - fx0;
    const double ty = gy - fy0;
    const double sx = tx * tx * (3.0 - 2.0 * tx);
    const double sy = ty * ty * (3.0 - 2.0 * ty);
    const double v00 = hash_unit(seed, ix, iy, 7);
    const double v10 = hash_unit(seed, ix + 1, iy, 7);
    const double v01 = hash_unit(seed, ix, iy + 1, 7);
    const double v11 = hash_unit(seed, ix + 1, iy + 1, 7);
    const double a = v00 + (v10 - v00) * sx;
    const double b = v01 + (v11 - v01) * sx;
    return a + (b - a) * sy;
}

// --- Polygones -----------------------------------------------------------------

using Poly = std::vector<P2>;

// Aplatit un chemin FERMÉ (courbes comprises) en polygone ; le point de
// fermeture dupliqué éventuel est retiré.
Poly flatten_closed(const geometry::Path& path) {
    geometry::Path closed = path;
    closed.closed = true;
    const auto flat = geometry::flatten(closed, kFlattenTolerance);
    Poly poly;
    poly.reserve(flat.points.size());
    for (const Vec2um& v : flat.points) {
        poly.push_back(to_p2(v));
    }
    if (poly.size() >= 2 && dist2(poly.front(), poly.back()) < 1e-9) {
        poly.pop_back();
    }
    return poly;
}

std::vector<Poly> region_polys(const geometry::PathSet& set) {
    std::vector<Poly> polys;
    auto outer = flatten_closed(set.outer);
    if (outer.size() < 3) {
        return polys;
    }
    polys.push_back(std::move(outer));
    for (const auto& hole : set.holes) {
        auto h = flatten_closed(hole);
        if (h.size() >= 3) {
            polys.push_back(std::move(h));
        }
    }
    return polys;
}

// Aplatit un chemin OUVERT (guide, ligne de rupture).
std::vector<P2> flatten_open(const geometry::Path& path) {
    geometry::Path open = path;
    open.closed = false;
    const auto flat = geometry::flatten(open, kFlattenTolerance);
    std::vector<P2> pts;
    pts.reserve(flat.points.size());
    for (const Vec2um& v : flat.points) {
        if (pts.empty() || dist2(pts.back(), to_p2(v)) > 1e-9) {
            pts.push_back(to_p2(v));
        }
    }
    return pts;
}

struct Edge {
    P2 a;
    P2 b;
};

// Index spatial d'une région (extérieur + trous) : grille régulière dont
// chaque case connaît les arêtes qui la traversent et l'état
// intérieur/extérieur de son CENTRE. Rend exacts et rapides les trois tests
// dont le traçage a besoin des centaines de milliers de fois : point
// intérieur, segment intérieur, bord le plus proche. Les origines de grille
// sont décalées d'une fraction non entière pour qu'un centre de case ne
// tombe jamais exactement sur une arête (coordonnées entières en µm).
class RegionIndex {
public:
    RegionIndex() = default;

    RegionIndex(const std::vector<Poly>& polys, double cell) : cell_(std::max(cell, 50.0)) {
        for (const auto& poly : polys) {
            for (std::size_t i = 0; i < poly.size(); ++i) {
                edges_.push_back({poly[i], poly[(i + 1) % poly.size()]});
            }
        }
        if (edges_.empty()) {
            return;
        }
        double minx = edges_[0].a.x;
        double maxx = minx;
        double miny = edges_[0].a.y;
        double maxy = miny;
        for (const Edge& e : edges_) {
            minx = std::min(minx, e.a.x);
            maxx = std::max(maxx, e.a.x);
            miny = std::min(miny, e.a.y);
            maxy = std::max(maxy, e.a.y);
        }
        ox_ = minx - cell_ - 0.3719;
        oy_ = miny - cell_ - 0.2917;
        nx_ = static_cast<int>(std::ceil((maxx - ox_) / cell_)) + 2;
        ny_ = static_cast<int>(std::ceil((maxy - oy_) / cell_)) + 2;
        cells_.assign(static_cast<std::size_t>(nx_) * static_cast<std::size_t>(ny_), {});
        std::vector<int> touched;
        for (std::size_t k = 0; k < edges_.size(); ++k) {
            touched.clear();
            cells_of_segment(edges_[k].a, edges_[k].b, touched);
            for (const int c : touched) {
                cells_[static_cast<std::size_t>(c)].push_back(static_cast<int>(k));
            }
        }
        // État des centres de case, par balayage horizontal (règle
        // demi-ouverte sur y : un sommet n'est jamais compté deux fois).
        centerInside_.assign(cells_.size(), 0);
        std::vector<double> xs;
        for (int j = 0; j < ny_; ++j) {
            const double yc = oy_ + (j + 0.5) * cell_;
            xs.clear();
            for (const Edge& e : edges_) {
                if ((e.a.y <= yc && e.b.y > yc) || (e.b.y <= yc && e.a.y > yc)) {
                    const double t = (yc - e.a.y) / (e.b.y - e.a.y);
                    xs.push_back(e.a.x + t * (e.b.x - e.a.x));
                }
            }
            // total-order-ok: valeurs scalaires ou entiers : les egalites sont indiscernables
            std::sort(xs.begin(), xs.end());
            std::size_t crossed = 0;
            for (int i = 0; i < nx_; ++i) {
                const double xc = ox_ + (i + 0.5) * cell_;
                while (crossed < xs.size() && xs[crossed] < xc) {
                    ++crossed;
                }
                centerInside_[index(i, j)] = static_cast<char>(crossed % 2 == 1);
            }
        }
    }

    [[nodiscard]] bool empty() const { return edges_.empty(); }
    [[nodiscard]] double min_x() const { return ox_ + cell_; }
    [[nodiscard]] double min_y() const { return oy_ + cell_; }
    [[nodiscard]] double max_x() const { return ox_ + (nx_ - 2) * cell_; }
    [[nodiscard]] double max_y() const { return oy_ + (ny_ - 2) * cell_; }

    // Point dans la région (extérieur moins trous) : parité du centre de sa
    // case, corrigée par les arêtes croisées entre ce centre et le point.
    [[nodiscard]] bool inside(P2 p) const {
        if (edges_.empty()) {
            return false;
        }
        const int i = static_cast<int>(std::floor((p.x - ox_) / cell_));
        const int j = static_cast<int>(std::floor((p.y - oy_) / cell_));
        if (i < 0 || j < 0 || i >= nx_ || j >= ny_) {
            return false;
        }
        const P2 c{ox_ + (i + 0.5) * cell_, oy_ + (j + 0.5) * cell_};
        bool in = centerInside_[index(i, j)] != 0;
        for (const int k : cells_[index(i, j)]) {
            if (crosses(c, p, edges_[static_cast<std::size_t>(k)])) {
                in = !in;
            }
        }
        return in;
    }

    // Le segment [a,b] reste-t-il entièrement dans la région ? Même principe
    // que `connector_invalid` du tatami (découpe à chaque intersection avec
    // une arête, milieu de chaque morceau testé), restreint aux arêtes des
    // cases traversées.
    [[nodiscard]] bool segment_inside(P2 a, P2 b) const {
        const P2 ab = b - a;
        const double abLen = norm(ab);
        if (abLen < 1e-6) {
            return inside(a);
        }
        std::vector<int> touched;
        cells_of_segment(a, b, touched);
        std::vector<int> ids;
        for (const int c : touched) {
            const auto& list = cells_[static_cast<std::size_t>(c)];
            ids.insert(ids.end(), list.begin(), list.end());
        }
        // total-order-ok: valeurs scalaires ou entiers : les egalites sont indiscernables
        std::sort(ids.begin(), ids.end());
        ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
        std::vector<double> ts{0.0, 1.0};
        for (const int k : ids) {
            const Edge& e = edges_[static_cast<std::size_t>(k)];
            const P2 dc = e.b - e.a;
            const double denom = cross(ab, dc);
            if (std::abs(denom) < 1e-9 * abLen * norm(dc)) {
                continue; // parallèle : suivi de bord, pas de découpe
            }
            const double t = cross(e.a - a, dc) / denom;
            const double s = cross(e.a - a, ab) / denom;
            if (t > 1e-9 && t < 1.0 - 1e-9 && s >= -1e-9 && s <= 1.0 + 1e-9) {
                ts.push_back(t);
            }
        }
        // total-order-ok: valeurs scalaires ou entiers : les egalites sont indiscernables
        std::sort(ts.begin(), ts.end());
        for (std::size_t i = 0; i + 1 < ts.size(); ++i) {
            if (!inside(a + ab * ((ts[i] + ts[i + 1]) / 2.0))) {
                return false;
            }
        }
        return true;
    }

    // Bord le plus proche : distance et tangente unitaire. Recherche par
    // anneaux de cases croissants, arrêtée dès qu'aucun anneau plus lointain
    // ne peut contenir mieux (égalité départagée par l'index d'arête).
    [[nodiscard]] std::optional<std::pair<double, P2>> nearest_edge(P2 p) const {
        if (edges_.empty()) {
            return std::nullopt;
        }
        const int ci = std::clamp(static_cast<int>(std::floor((p.x - ox_) / cell_)), 0, nx_ - 1);
        const int cj = std::clamp(static_cast<int>(std::floor((p.y - oy_) / cell_)), 0, ny_ - 1);
        double best = std::numeric_limits<double>::max();
        int bestK = -1;
        const int maxR = std::max(nx_, ny_);
        for (int r = 0; r <= maxR; ++r) {
            if (bestK >= 0 && best <= (r - 1) * cell_) {
                break;
            }
            for (int j = cj - r; j <= cj + r; ++j) {
                for (int i = ci - r; i <= ci + r; ++i) {
                    if (std::max(std::abs(i - ci), std::abs(j - cj)) != r || i < 0 || j < 0 ||
                        i >= nx_ || j >= ny_) {
                        continue;
                    }
                    for (const int k : cells_[index(i, j)]) {
                        const Edge& e = edges_[static_cast<std::size_t>(k)];
                        const double d = point_segment_distance(p, e.a, e.b);
                        if (d < best || (d == best && k < bestK)) {
                            best = d;
                            bestK = k;
                        }
                    }
                }
            }
        }
        if (bestK < 0) {
            return std::nullopt;
        }
        const Edge& e = edges_[static_cast<std::size_t>(bestK)];
        const P2 t = e.b - e.a;
        const double n = norm(t);
        if (n < 1e-9) {
            return std::nullopt;
        }
        return std::make_pair(best, t * (1.0 / n));
    }

    static double point_segment_distance(P2 p, P2 a, P2 b) {
        const P2 ab = b - a;
        const double len2 = dot(ab, ab);
        if (len2 < 1e-12) {
            return dist(p, a);
        }
        const double t = std::clamp(dot(p - a, ab) / len2, 0.0, 1.0);
        return dist(p, a + ab * t);
    }

private:
    [[nodiscard]] std::size_t index(int i, int j) const {
        return static_cast<std::size_t>(j) * static_cast<std::size_t>(nx_) +
               static_cast<std::size_t>(i);
    }

    // Parité demi-ouverte : un sommet exactement sur [c,p] est rangé du côté
    // « <= 0 » pour ses deux arêtes, donc compté une seule fois s'il est
    // réellement traversé, zéro ou deux fois s'il n'est que touché.
    static bool crosses(P2 c, P2 p, const Edge& e) {
        const double o1 = orient(c, p, e.a);
        const double o2 = orient(c, p, e.b);
        if ((o1 > 0.0) == (o2 > 0.0)) {
            return false;
        }
        const double o3 = orient(e.a, e.b, c);
        const double o4 = orient(e.a, e.b, p);
        return (o3 > 0.0) != (o4 > 0.0);
    }

    // Cases traversées par un segment (exact : par bande horizontale de
    // cases, intervalle en x du segment restreint à la bande).
    void cells_of_segment(P2 a, P2 b, std::vector<int>& out) const {
        const double y0 = std::min(a.y, b.y);
        const double y1 = std::max(a.y, b.y);
        const int j0 = std::clamp(static_cast<int>(std::floor((y0 - oy_) / cell_)), 0, ny_ - 1);
        const int j1 = std::clamp(static_cast<int>(std::floor((y1 - oy_) / cell_)), 0, ny_ - 1);
        const double dy = b.y - a.y;
        for (int j = j0; j <= j1; ++j) {
            const double bandLo = std::max(y0, oy_ + j * cell_);
            const double bandHi = std::min(y1, oy_ + (j + 1) * cell_);
            double xa = 0.0;
            double xb = 0.0;
            if (std::abs(dy) < 1e-12) {
                xa = a.x;
                xb = b.x;
            } else {
                const double ta = std::clamp((bandLo - a.y) / dy, 0.0, 1.0);
                const double tb = std::clamp((bandHi - a.y) / dy, 0.0, 1.0);
                xa = a.x + ta * (b.x - a.x);
                xb = a.x + tb * (b.x - a.x);
            }
            const int i0 = std::clamp(
                static_cast<int>(std::floor((std::min(xa, xb) - ox_) / cell_)), 0, nx_ - 1);
            const int i1 = std::clamp(
                static_cast<int>(std::floor((std::max(xa, xb) - ox_) / cell_)), 0, nx_ - 1);
            for (int i = i0; i <= i1; ++i) {
                out.push_back(static_cast<int>(index(i, j)));
            }
        }
    }

    std::vector<Edge> edges_;
    double cell_{500.0};
    double ox_{0.0};
    double oy_{0.0};
    int nx_{0};
    int ny_{0};
    std::vector<std::vector<int>> cells_;
    std::vector<char> centerInside_;
};

// --- Champ de directions -----------------------------------------------------

// Plus proche point d'une polyligne et tangente unitaire du segment porteur.
struct Nearest {
    double d2{std::numeric_limits<double>::max()};
    P2 tangent{1.0, 0.0};
};

Nearest nearest_on_polyline(const std::vector<P2>& pts, P2 p) {
    Nearest best;
    for (std::size_t i = 0; i + 1 < pts.size(); ++i) {
        const P2 a = pts[i];
        const P2 ab = pts[i + 1] - a;
        const double len2 = dot(ab, ab);
        if (len2 < 1e-12) {
            continue;
        }
        const double t = std::clamp(dot(p - a, ab) / len2, 0.0, 1.0);
        const double d2 = dist2(p, a + ab * t);
        if (d2 < best.d2) {
            best.d2 = d2;
            best.tangent = ab * (1.0 / std::sqrt(len2));
        }
    }
    return best;
}

struct FieldConfig {
    double softening{
        400.0}; // adoucissement de la pondération (µm) : pas de singularité sur un guide
    double edgeWeight{0.0};   // [0 ; 1]
    double edgeBand{2'000.0}; // décroissance de l'influence du bord (µm)
    double fallbackAngle{0.0};
    double noiseAmplitude{0.0}; // radians (0 = pas d'ondulation)
    std::uint32_t seed{0};
    // Champ lissé (`DirectionalFillParams::smooth_field`) : diffusion amortie des vecteurs à
    // angle doublé, ancrée près des guides ; adoucit les facettes « tangente du plus proche ».
    bool smooth{false};
};

// Champ d'orientations d'un secteur, échantillonné sur une grille régulière
// (vecteurs unitaires sur l'angle doublé) puis interpolé bilinéairement.
class DirectionField {
public:
    DirectionField() = default;

    DirectionField(const std::vector<std::vector<P2>>& guides, const RegionIndex& edges,
                   const FieldConfig& cfg, P2 lo, P2 hi, double cell)
        : cfg_(cfg), cell_(cell) {
        ox_ = lo.x - 2.0 * cell_;
        oy_ = lo.y - 2.0 * cell_;
        nx_ = static_cast<int>(std::ceil((hi.x - ox_) / cell_)) + 3;
        ny_ = static_cast<int>(std::ceil((hi.y - oy_) / cell_)) + 3;
        const P2 fallback = doubled(from_angle(cfg_.fallbackAngle));
        const double h2 = cfg_.softening * cfg_.softening;
        values_.resize(static_cast<std::size_t>(nx_) * static_cast<std::size_t>(ny_));
        std::vector<char> nearGuide(values_.size(), 0);
        const double fixedD2 = (0.75 * cell_) * (0.75 * cell_);
        for (int j = 0; j < ny_; ++j) {
            for (int i = 0; i < nx_; ++i) {
                const P2 p{ox_ + i * cell_, oy_ + j * cell_};
                P2 base = fallback;
                if (!guides.empty()) {
                    // Pondération inverse au carré de la distance, une
                    // contribution par guide (tangente au point le plus proche).
                    P2 acc{0.0, 0.0};
                    double wsum = 0.0;
                    for (const auto& g : guides) {
                        const Nearest n = nearest_on_polyline(g, p);
                        if (n.d2 == std::numeric_limits<double>::max()) {
                            continue;
                        }
                        if (n.d2 <= fixedD2) {
                            nearGuide[static_cast<std::size_t>(j) * static_cast<std::size_t>(nx_) +
                                      static_cast<std::size_t>(i)] = 1;
                        }
                        const double w = 1.0 / (n.d2 + h2);
                        acc = acc + doubled(n.tangent) * w;
                        wsum += w;
                    }
                    if (wsum > 0.0) {
                        const P2 mean = acc * (1.0 / wsum);
                        const double m = norm(mean);
                        // Guides en désaccord parfait (annulation) : repli sur l'axe.
                        base = m > 1e-6 ? mean * (1.0 / m) : fallback;
                    }
                }
                values_[static_cast<std::size_t>(j) * static_cast<std::size_t>(nx_) +
                        static_cast<std::size_t>(i)] = base;
            }
        }
        if (cfg_.smooth && !guides.empty()) {
            diffuse(nearGuide, edges);
        }
        if (cfg_.edgeWeight > 0.0) {
            for (int j = 0; j < ny_; ++j) {
                for (int i = 0; i < nx_; ++i) {
                    const P2 p{ox_ + i * cell_, oy_ + j * cell_};
                    P2& base = values_[static_cast<std::size_t>(j) * static_cast<std::size_t>(nx_) +
                                       static_cast<std::size_t>(i)];
                    if (const auto e = edges.nearest_edge(p)) {
                        const double alpha = std::clamp(cfg_.edgeWeight, 0.0, 1.0) *
                                             std::exp(-e->first / cfg_.edgeBand);
                        const P2 mixed = base * (1.0 - alpha) + doubled(e->second) * alpha;
                        const double m = norm(mixed);
                        if (m > 1e-6) {
                            base = mixed * (1.0 / m);
                        }
                    }
                }
            }
        }
    }

    // Champ IMPOSÉ (fondu à la frontière, rangées pivotantes) : orientation `angle_at` en chaque
    // nœud de la grille, sans guide, sans bord ni ondulation.
    DirectionField(const DirectionalAngleField& angle_at, P2 lo, P2 hi, double cell) : cell_(cell) {
        ox_ = lo.x - 2.0 * cell_;
        oy_ = lo.y - 2.0 * cell_;
        nx_ = static_cast<int>(std::ceil((hi.x - ox_) / cell_)) + 3;
        ny_ = static_cast<int>(std::ceil((hi.y - oy_) / cell_)) + 3;
        values_.resize(static_cast<std::size_t>(nx_) * static_cast<std::size_t>(ny_));
        for (int j = 0; j < ny_; ++j) {
            for (int i = 0; i < nx_; ++i) {
                const P2 p{ox_ + i * cell_, oy_ + j * cell_};
                const double a = angle_at(to_um(p));
                values_[static_cast<std::size_t>(j) * static_cast<std::size_t>(nx_) +
                        static_cast<std::size_t>(i)] =
                    doubled(from_angle(std::isfinite(a) ? a : 0.0));
            }
        }
    }

    // Orientation unitaire en p (signe arbitraire), ondulation comprise.
    [[nodiscard]] P2 dir(P2 p) const { return from_angle(angle(p)); }

    // Orientation en p, en radians (non normalisée à [0, pi)).
    [[nodiscard]] double angle(P2 p) const {
        const P2 v = doubled_at(p);
        double a = 0.5 * std::atan2(v.y, v.x);
        if (cfg_.noiseAmplitude > 0.0) {
            a += cfg_.noiseAmplitude * smooth_noise(cfg_.seed, p);
        }
        return a;
    }

    // Vecteur doublé interpolé (non ondulé), pour la direction moyenne.
    [[nodiscard]] P2 doubled_at(P2 p) const {
        const double gx = std::clamp((p.x - ox_) / cell_, 0.0, static_cast<double>(nx_ - 1));
        const double gy = std::clamp((p.y - oy_) / cell_, 0.0, static_cast<double>(ny_ - 1));
        const int i = std::min(static_cast<int>(gx), nx_ - 2);
        const int j = std::min(static_cast<int>(gy), ny_ - 2);
        const double tx = gx - i;
        const double ty = gy - j;
        const P2 v00 = at(i, j);
        const P2 v10 = at(i + 1, j);
        const P2 v01 = at(i, j + 1);
        const P2 v11 = at(i + 1, j + 1);
        const P2 v =
            (v00 * (1.0 - tx) + v10 * tx) * (1.0 - ty) + (v01 * (1.0 - tx) + v11 * tx) * ty;
        if (norm(v) < 1e-9) {
            // Point singulier exact : valeur du nœud le plus proche.
            return at(std::min(static_cast<int>(std::lround(gx)), nx_ - 1),
                      std::min(static_cast<int>(std::lround(gy)), ny_ - 1));
        }
        return v;
    }

private:
    // Lissage amorti (équation de Poisson écrantée, Gauss-Seidel sur-relaxé, balayage fixe donc
    // déterministe) du champ historique « tangente du guide le plus proche » : chaque nœud libre
    // minimise |F - F0|^2 + sigma^2 |grad F|^2. Les nœuds proches d'un guide restent EXACTEMENT sur
    // la tangente du guide ; ailleurs seules les discontinuités (frontières entre guides, facettes)
    // sont adoucies, sur une longueur `sigma` proportionnelle à la demi-largeur de la forme : une
    // bande courbe garde son champ, une forme large perd ses facettes. Hors domaine (région +
    // marge de 2 cases) la valeur de départ est conservée. Le système est résolu sur une grille
    // GROSSIÈRE (pas ≈ sigma / 8) puis interpolé bilinéairement : coût borné quelle que soit la
    // taille.
    void diffuse(const std::vector<char>& nearGuide, const RegionIndex& region) {
        const std::size_t count = values_.size();
        const auto fidx = [&](int i, int j) {
            return static_cast<std::size_t>(j) * static_cast<std::size_t>(nx_) +
                   static_cast<std::size_t>(i);
        };
        std::vector<char> in(count, 0);
        for (int j = 0; j < ny_; ++j) {
            for (int i = 0; i < nx_; ++i) {
                in[fidx(i, j)] = region.inside({ox_ + i * cell_, oy_ + j * cell_}) ? 1 : 0;
            }
        }
        // Demi-largeur maximale (rayon du plus grand cercle inscrit), estimée sur ~400 nœuds
        // intérieurs régulièrement répartis (une recherche de bord coûte cher au cœur d'une grande
        // forme : on borne le nombre de requêtes, pas leur taille).
        double rMax = 0.0;
        std::size_t inside = 0;
        for (const char c : in) {
            inside += c != 0 ? 1U : 0U;
        }
        const int probe = std::max(
            1, static_cast<int>(std::ceil(std::sqrt(static_cast<double>(inside) / 400.0))));
        for (int j = 0; j < ny_; j += probe) {
            for (int i = 0; i < nx_; i += probe) {
                if (in[fidx(i, j)]) {
                    if (const auto e = region.nearest_edge({ox_ + i * cell_, oy_ + j * cell_})) {
                        rMax = std::max(rMax, e->first);
                    }
                }
            }
        }
        for (int pass = 0; pass < 2; ++pass) { // dilatation de 2 cases
            std::vector<char> grown = in;
            for (int j = 0; j < ny_; ++j) {
                for (int i = 0; i < nx_; ++i) {
                    if (in[fidx(i, j)]) {
                        for (int dj = -1; dj <= 1; ++dj) {
                            for (int di = -1; di <= 1; ++di) {
                                const int u = i + di;
                                const int v = j + dj;
                                if (u >= 0 && v >= 0 && u < nx_ && v < ny_) {
                                    grown[fidx(u, v)] = 1;
                                }
                            }
                        }
                    }
                }
            }
            in = std::move(grown);
        }
        std::vector<char> state(count, 0); // 0 hors domaine, 1 libre, 2 contraint
        for (std::size_t k = 0; k < count; ++k) {
            state[k] = nearGuide[k] ? 2 : (in[k] ? 1 : 0);
        }

        const double sigma = std::clamp(0.5 * rMax, 1'200.0, 8'000.0);
        const int ratio = std::max(1, static_cast<int>(std::lround(sigma / 8.0 / cell_)));
        const double hc = ratio * cell_;
        const double a = (sigma * sigma) / (hc * hc);
        const int ncx = (nx_ - 1) / ratio + 2;
        const int ncy = (ny_ - 1) / ratio + 2;
        const auto cidx = [&](int I, int J) {
            return static_cast<std::size_t>(J) * static_cast<std::size_t>(ncx) +
                   static_cast<std::size_t>(I);
        };
        const std::size_t ccount = static_cast<std::size_t>(ncx) * static_cast<std::size_t>(ncy);
        std::vector<P2> f0(ccount, P2{0.0, 0.0});
        std::vector<P2> cv(ccount, P2{0.0, 0.0});
        std::vector<char> cstate(ccount, 0);
        const int half = ratio / 2;
        for (int J = 0; J < ncy; ++J) {
            for (int I = 0; I < ncx; ++I) {
                char st = 0;
                const int i0 = I * ratio - half;
                const int j0 = J * ratio - half;
                for (int j = std::max(j0, 0); j < std::min(j0 + ratio, ny_); ++j) {
                    for (int i = std::max(i0, 0); i < std::min(i0 + ratio, nx_); ++i) {
                        st = std::max(st, state[fidx(i, j)]);
                    }
                }
                P2 acc{0.0, 0.0};
                for (int j = std::max(j0, 0); j < std::min(j0 + ratio, ny_); ++j) {
                    for (int i = std::max(i0, 0); i < std::min(i0 + ratio, nx_); ++i) {
                        const char fs = state[fidx(i, j)];
                        if (st == 2 ? fs == 2 : (st == 0 || fs != 0)) {
                            acc = acc + values_[fidx(i, j)];
                        }
                    }
                }
                const double m = norm(acc);
                f0[cidx(I, J)] =
                    m > 1e-9 ? acc * (1.0 / m) : doubled(from_angle(cfg_.fallbackAngle));
                cv[cidx(I, J)] = f0[cidx(I, J)];
                cstate[cidx(I, J)] = st;
            }
        }
        constexpr int kMaxSweeps = 800;
        constexpr double kOmega = 1.7;
        constexpr double kTolerance = 2e-4;
        for (int sweep = 0; sweep < kMaxSweeps; ++sweep) {
            double worst = 0.0;
            for (int J = 0; J < ncy; ++J) {
                for (int I = 0; I < ncx; ++I) {
                    const std::size_t k = cidx(I, J);
                    if (cstate[k] != 1) {
                        continue;
                    }
                    P2 acc{0.0, 0.0};
                    int n = 0;
                    const auto take = [&](int u, int v) {
                        if (u >= 0 && v >= 0 && u < ncx && v < ncy && cstate[cidx(u, v)] != 0) {
                            acc = acc + cv[cidx(u, v)];
                            ++n;
                        }
                    };
                    take(I - 1, J);
                    take(I + 1, J);
                    take(I, J - 1);
                    take(I, J + 1);
                    if (n == 0) {
                        continue;
                    }
                    const P2 target = (f0[k] + acc * a) * (1.0 / (1.0 + a * n));
                    const P2 next = cv[k] + (target - cv[k]) * kOmega;
                    worst = std::max(worst, norm(next - cv[k]));
                    cv[k] = next;
                }
            }
            if (worst < kTolerance) {
                break;
            }
        }
        // Interpolation bilinéaire vers la grille fine (nœuds libres uniquement).
        for (int j = 0; j < ny_; ++j) {
            for (int i = 0; i < nx_; ++i) {
                const std::size_t k = fidx(i, j);
                if (state[k] != 1) {
                    continue;
                }
                const double gx = static_cast<double>(i + half) / ratio;
                const double gy = static_cast<double>(j + half) / ratio;
                const int I = std::clamp(static_cast<int>(gx), 0, ncx - 2);
                const int J = std::clamp(static_cast<int>(gy), 0, ncy - 2);
                const double tx = std::clamp(gx - I, 0.0, 1.0);
                const double ty = std::clamp(gy - J, 0.0, 1.0);
                const P2 v = (cv[cidx(I, J)] * (1.0 - tx) + cv[cidx(I + 1, J)] * tx) * (1.0 - ty) +
                             (cv[cidx(I, J + 1)] * (1.0 - tx) + cv[cidx(I + 1, J + 1)] * tx) * ty;
                const double m = norm(v);
                if (m > 1e-6) {
                    values_[k] = v * (1.0 / m);
                }
            }
        }
    }

    [[nodiscard]] P2 at(int i, int j) const {
        return values_[static_cast<std::size_t>(j) * static_cast<std::size_t>(nx_) +
                       static_cast<std::size_t>(i)];
    }

    FieldConfig cfg_;
    double cell_{500.0};
    double ox_{0.0};
    double oy_{0.0};
    int nx_{0};
    int ny_{0};
    std::vector<P2> values_;
};

// --- Fondu « suit le contour » --------------------------------------------------

// Distance au bord le plus proche (contour extérieur et trous), échantillonnée sur une grille
// régulière puis interpolée : t = d / d_max, 0 au bord, 1 au cœur. Calcul séquentiel et
// déterministe (propagation du germe le plus proche en deux balayages, germes espacés d'une
// demi-case le long des bords), O(cases + germes) au lieu de cases × arêtes.
class ContourDistance {
public:
    explicit ContourDistance(const std::vector<Poly>& polys) {
        double x0 = std::numeric_limits<double>::max();
        double y0 = x0;
        double x1 = std::numeric_limits<double>::lowest();
        double y1 = x1;
        for (const auto& poly : polys) {
            for (const P2 p : poly) {
                x0 = std::min(x0, p.x);
                y0 = std::min(y0, p.y);
                x1 = std::max(x1, p.x);
                y1 = std::max(y1, p.y);
            }
        }
        if (x0 >= x1 || y0 >= y1) {
            return;
        }
        cell_ = std::max(150.0, std::max(x1 - x0, y1 - y0) / 192.0);
        origin_ = {x0 - cell_, y0 - cell_};
        nx_ = static_cast<int>(std::ceil((x1 - x0) / cell_)) + 3;
        ny_ = static_cast<int>(std::ceil((y1 - y0) / cell_)) + 3;
        std::vector<P2> seeds;
        for (const auto& poly : polys) {
            for (std::size_t i = 0; i < poly.size(); ++i) {
                const P2 a = poly[i];
                const P2 b = poly[(i + 1) % poly.size()];
                const int steps =
                    std::max(1, static_cast<int>(std::ceil(norm(b - a) / (0.5 * cell_))));
                for (int k = 0; k < steps; ++k) {
                    seeds.push_back(a + (b - a) * (static_cast<double>(k) / steps));
                }
            }
        }
        const std::size_t count = static_cast<std::size_t>(nx_) * static_cast<std::size_t>(ny_);
        std::vector<int> nearest(count, -1);
        dist_.assign(count, std::numeric_limits<double>::max());
        const auto node = [&](int i, int j) { return origin_ + P2{i * cell_, j * cell_}; };
        const auto offer = [&](int i, int j, int seed) {
            if (i < 0 || j < 0 || i >= nx_ || j >= ny_ || seed < 0) {
                return;
            }
            const std::size_t k = static_cast<std::size_t>(j) * nx_ + i;
            const double d = norm(node(i, j) - seeds[static_cast<std::size_t>(seed)]);
            if (d < dist_[k]) {
                dist_[k] = d;
                nearest[k] = seed;
            }
        };
        for (std::size_t s = 0; s < seeds.size(); ++s) {
            const int i = static_cast<int>(std::floor((seeds[s].x - origin_.x) / cell_));
            const int j = static_cast<int>(std::floor((seeds[s].y - origin_.y) / cell_));
            for (int dj = 0; dj <= 1; ++dj) {
                for (int di = 0; di <= 1; ++di) {
                    offer(i + di, j + dj, static_cast<int>(s));
                }
            }
        }
        const auto seedAt = [&](int i, int j) {
            return i < 0 || j < 0 || i >= nx_ || j >= ny_
                       ? -1
                       : nearest[static_cast<std::size_t>(j) * nx_ + i];
        };
        constexpr std::pair<int, int> kForward[] = {{-1, 0}, {-1, -1}, {0, -1}, {1, -1}};
        constexpr std::pair<int, int> kBackward[] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}};
        for (int pass = 0; pass < 2; ++pass) {
            for (int j = 0; j < ny_; ++j) {
                for (int i = 0; i < nx_; ++i) {
                    for (const auto& [di, dj] : kForward) {
                        offer(i, j, seedAt(i + di, j + dj));
                    }
                }
            }
            for (int j = ny_ - 1; j >= 0; --j) {
                for (int i = nx_ - 1; i >= 0; --i) {
                    for (const auto& [di, dj] : kBackward) {
                        offer(i, j, seedAt(i + di, j + dj));
                    }
                }
            }
        }
        // Plus grande distance INTÉRIEURE (règle pair-impair, une ligne de balayage par rangée).
        double maxInside = 0.0;
        std::vector<double> crossings;
        for (int j = 0; j < ny_; ++j) {
            const double y = origin_.y + j * cell_;
            crossings.clear();
            for (const auto& poly : polys) {
                for (std::size_t i = 0; i < poly.size(); ++i) {
                    const P2 a = poly[i];
                    const P2 b = poly[(i + 1) % poly.size()];
                    if ((a.y <= y) != (b.y <= y)) {
                        crossings.push_back(a.x + (y - a.y) * (b.x - a.x) / (b.y - a.y));
                    }
                }
            }
            std::sort(crossings.begin(), crossings.end());
            for (std::size_t c = 0; c + 1 < crossings.size(); c += 2) {
                const int i0 =
                    std::max(0, static_cast<int>(std::ceil((crossings[c] - origin_.x) / cell_)));
                const int i1 = std::min(
                    nx_ - 1, static_cast<int>(std::floor((crossings[c + 1] - origin_.x) / cell_)));
                for (int i = i0; i <= i1; ++i) {
                    maxInside = std::max(maxInside, dist_[static_cast<std::size_t>(j) * nx_ + i]);
                }
            }
        }
        invMax_ = maxInside > 1.0 ? 1.0 / maxInside : 0.0;
    }

    // Position normalisée [0 ; 1] du point (0 pour une forme dégénérée).
    [[nodiscard]] double at(P2 p) const {
        if (invMax_ == 0.0) {
            return 0.0;
        }
        const double fx = std::clamp((p.x - origin_.x) / cell_, 0.0, nx_ - 1.000001);
        const double fy = std::clamp((p.y - origin_.y) / cell_, 0.0, ny_ - 1.000001);
        const int i = static_cast<int>(fx);
        const int j = static_cast<int>(fy);
        const double sx = fx - i;
        const double sy = fy - j;
        const auto v = [&](int a, int b) { return dist_[static_cast<std::size_t>(b) * nx_ + a]; };
        const double top = v(i, j) + (v(i + 1, j) - v(i, j)) * sx;
        const double bottom = v(i, j + 1) + (v(i + 1, j + 1) - v(i, j + 1)) * sx;
        return std::clamp((top + (bottom - top) * sy) * invMax_, 0.0, 1.0);
    }

private:
    P2 origin_{};
    double cell_{1.0};
    int nx_{0};
    int ny_{0};
    std::vector<double> dist_;
    double invMax_{0.0};
};

// --- Secteurs ------------------------------------------------------------------

struct Sector {
    std::vector<Poly> polys;      // secteur propre (sans chevauchement)
    std::vector<Poly> tracePolys; // zone de traçage (secteur élargi du chevauchement)
    RegionIndex own;
    RegionIndex trace;
    DirectionField field;
};

double clamp_spacing(const document::DirectionalFillParams& p) {
    return static_cast<double>(std::max<std::int32_t>(100, p.row_spacing.value));
}

// Écart entre lignes de couture en tout point : constant, ou interpolé
// le long de l'axe d'un `DensityGradient` (écart ou densité linéaire, constant au-delà des
// extrémités). Le cas uniforme redonne exactement l'ancien `clamp_spacing`.
struct SpacingField {
    static constexpr double kGradientMin = 100.0;
    static constexpr double kGradientMax = 4'000.0;

    double lo{400.0}; // plus petit écart (pas d'intégration, grille)
    double hi{400.0}; // plus grand écart (fenêtre d'auto-proximité)
    P2 origin{};
    P2 axis{};
    double invLen2{0.0};
    double from{400.0};
    double to{400.0};
    bool interpolateDensity{false};
    document::DensityCurve curve{document::DensityCurve::Linear};
    double densityFrom{1.0 / 400.0};
    double densityTo{1.0 / 400.0};
    document::DensityTexture texture{document::DensityTexture::None};
    double textureStrength{0.35};
    std::uint32_t textureSeed{1};
    document::DensityGeometry geometry{document::DensityGeometry::Linear};
    double curveBend{0.0};
    std::vector<document::DensityStop> densityStops;
    // Grille partagée d'un fondu : écart uniforme, les arrêts décrivent la tranche
    // de rangées possédée par la couche (cf. `DensityGradient::shared_rows`).
    bool sharedRows{false};
    // DensityGeometry::Contour : distance au bord, partagée par les copies du champ.
    std::shared_ptr<const ContourDistance> contour;
    // Grille partagée d'un fondu à parts image : tranche lue dans la grille (2 canaux),
    // partagée par les copies du champ (cf. `DensityGradient::slice_grid`).
    std::shared_ptr<const document::WeightGrid> sliceGrid;

    // Canaux 0 et 1 de `sliceGrid` en `p`, interpolés bilinéairement, sur 255. Les couches
    // voisines stockent la même frontière entière (fin de l'une = début de la suivante) et
    // l'interpolation est identique : leurs tranches restent jointives au bit près.
    [[nodiscard]] std::pair<double, double> sampleSlice(P2 p) const {
        const auto& g = *sliceGrid;
        const double cell = static_cast<double>(g.cell.value);
        const double fx = std::clamp((p.x - static_cast<double>(g.origin.x.value)) / cell, 0.0,
                                     static_cast<double>(g.columns - 1));
        const double fy = std::clamp((p.y - static_cast<double>(g.origin.y.value)) / cell, 0.0,
                                     static_cast<double>(g.rows - 1));
        const auto c0 = std::min(static_cast<std::int32_t>(fx), g.columns - 1);
        const auto r0 = std::min(static_cast<std::int32_t>(fy), g.rows - 1);
        const auto c1 = std::min(c0 + 1, g.columns - 1);
        const auto r1 = std::min(r0 + 1, g.rows - 1);
        const double ax = fx - c0;
        const double ay = fy - r0;
        const auto at = [&](std::int32_t c, std::int32_t r, int k) {
            return static_cast<double>(
                g.values[(static_cast<std::size_t>(r) * static_cast<std::size_t>(g.columns) +
                          static_cast<std::size_t>(c)) *
                             g.channels +
                         static_cast<std::size_t>(k)]);
        };
        const auto lerp2 = [&](int k) {
            const double top = at(c0, r0, k) + (at(c1, r0, k) - at(c0, r0, k)) * ax;
            const double bottom = at(c0, r1, k) + (at(c1, r1, k) - at(c0, r1, k)) * ax;
            return top + (bottom - top) * ay;
        };
        return {lerp2(0) / 255.0, lerp2(1) / 255.0};
    }

    // Hash de coordonnées de grille : aucune allocation, état ou RNG global.
    // Un même point donne le même déplacement dans toutes les couches.
    [[nodiscard]] static double hashCell(std::int32_t x, std::int32_t y, std::uint32_t seed) {
        std::uint32_t z = static_cast<std::uint32_t>(x) * 0x9E3779B9u;
        z ^= static_cast<std::uint32_t>(y) * 0x85EBCA6Bu;
        z ^= seed * 0xC2B2AE35u;
        z ^= z >> 16;
        z *= 0x7FEB352Du;
        z ^= z >> 15;
        z *= 0x846CA68Bu;
        z ^= z >> 16;
        return static_cast<double>(z) * (2.0 / 4294967295.0) - 1.0;
    }

    // Irrégularité déterministe dans le domaine du paramètre t :
    // Feathered = bruit lissé de 2 mm ; Stippled = micro-cellules 0,65 mm.
    // Le chemin None reste strictement identique aux anciens calculs.
    [[nodiscard]] double textureAt(P2 p) const {
        if (texture == document::DensityTexture::None || textureStrength <= 0.0)
            return 0.0;
        if (texture == document::DensityTexture::Stippled) {
            const auto ix = static_cast<std::int32_t>(std::floor(p.x / 650.0));
            const auto iy = static_cast<std::int32_t>(std::floor(p.y / 650.0));
            return hashCell(ix, iy, textureSeed) * textureStrength * 0.12;
        }
        const double x = p.x / 2200.0;
        const double y = p.y / 2200.0;
        const auto ix = static_cast<std::int32_t>(std::floor(x));
        const auto iy = static_cast<std::int32_t>(std::floor(y));
        const auto fade = [](double v) { return v * v * (3.0 - 2.0 * v); };
        const double fx = fade(x - ix);
        const double fy = fade(y - iy);
        const double a = hashCell(ix, iy, textureSeed);
        const double b = hashCell(ix + 1, iy, textureSeed);
        const double d = hashCell(ix, iy + 1, textureSeed);
        const double e = hashCell(ix + 1, iy + 1, textureSeed);
        return ((a + (b - a) * fx) * (1.0 - fy) + (d + (e - d) * fx) * fy) * textureStrength * 0.22;
    }

    [[nodiscard]] bool uniform() const {
        return (!weighted() || sharedRows) && (invLen2 == 0.0 || from == to);
    }

    // Remappe t ∈ [0 ; 1] ; monotone, 0 → 0 et 1 → 1 : les écarts restent entre
    // `lo` et `hi`, donc la grille et la fenêtre d'auto-proximité restent valides.
    [[nodiscard]] static double shaped(document::DensityCurve curve, double t) {
        switch (curve) {
        case document::DensityCurve::Smooth:
            return t * t * (3.0 - 2.0 * t);
        case document::DensityCurve::Steep:
            return t * t * t * (t * (6.0 * t - 15.0) + 10.0);
        case document::DensityCurve::EaseIn:
            return t * t;
        case document::DensityCurve::EaseOut:
            return t * (2.0 - t);
        case document::DensityCurve::Convex:
            return t * t * t;
        case document::DensityCurve::Concave: {
            const double u = 1.0 - t;
            return 1.0 - u * u * u;
        }
        case document::DensityCurve::ConvexConcave: {
            if (t <= 0.5) {
                return 4.0 * t * t * t;
            }
            const double u = 1.0 - t;
            return 1.0 - 4.0 * u * u * u;
        }
        case document::DensityCurve::ConcaveConvex: {
            if (t <= 0.5) {
                const double u = 1.0 - 2.0 * t;
                return 0.5 * (1.0 - u * u * u);
            }
            const double u = 2.0 * t - 1.0;
            return 0.5 + 0.5 * u * u * u;
        }
        case document::DensityCurve::Linear:
            break;
        }
        return t;
    }

    [[nodiscard]] double positionAt(P2 p) const {
        if (geometry == document::DensityGeometry::Contour && contour) {
            const double c = std::clamp(contour->at(p) + textureAt(p), 0.0, 1.0);
            return sharedRows ? c : shaped(curve, c);
        }
        if (invLen2 == 0.0) {
            return 0.0;
        }
        const P2 delta = p - origin;
        double t = dot(delta, axis) * invLen2;
        if (geometry == document::DensityGeometry::Radial) {
            t = std::sqrt(dot(delta, delta) * invLen2);
        } else if (geometry == document::DensityGeometry::Spiral) {
            // Onde triangle de période 1 : continue au raccord φ = ±π (un tour décale x de 1).
            const double turns = std::max(0.25, 4.0 * std::abs(curveBend));
            const double phi = std::atan2(cross(axis, delta), dot(axis, delta));
            const double sweep = (phi + std::numbers::pi) / (2.0 * std::numbers::pi);
            const double x =
                turns * std::sqrt(dot(delta, delta) * invLen2) + (curveBend < 0.0 ? -sweep : sweep);
            t = 1.0 - std::abs(2.0 * (x - std::floor(x)) - 1.0);
        } else if (geometry == document::DensityGeometry::Curved) {
            // Parabole transversale légère, indépendante de la résolution raster.
            const double lateral = cross(delta, axis) * invLen2;
            t += curveBend * lateral * lateral;
        }
        const double clamped = std::clamp(t + textureAt(p), 0.0, 1.0);
        // Grille partagée : les profils de transition sont déjà échantillonnés dans les arrêts.
        return sharedRows ? clamped : shaped(curve, clamped);
    }

    // Recherche sur 2..8 arrêts : pas d'allocation par point évalué.
    // Densité modulée (arrêts le long de l'axe, ou part lue dans la grille d'un fondu image).
    [[nodiscard]] bool weighted() const { return !densityStops.empty() || sliceGrid != nullptr; }

    [[nodiscard]] double densityWeight(P2 p) const {
        if (sliceGrid) {
            // Rangées continues (hors grille partagée) : densité = part du fil en `p`.
            const auto [start, end] = sampleSlice(p);
            return std::max(0.0, end - start);
        }
        if (densityStops.empty()) {
            return 1.0;
        }
        const double t = positionAt(p);
        const auto it =
            std::lower_bound(densityStops.begin(), densityStops.end(), t,
                             [](const auto& stop, double v) { return stop.position < v; });
        if (it == densityStops.begin()) {
            return it->weight;
        }
        if (it == densityStops.end()) {
            return densityStops.back().weight;
        }
        const auto& left = *(it - 1);
        const double span = it->position - left.position;
        return left.weight + (it->weight - left.weight) * ((t - left.position) / span);
    }

    // Part de la densité nominale que les couches SUIVANTES du fondu à parts image couvriront
    // en `p` (tranches cumulées de l'arrière vers l'avant : elles occupent [fin ; 1)). 0 hors
    // grille de tranches : on ne sait pas ce qui sera cousu par-dessus.
    [[nodiscard]] double coveredAfter(P2 p) const {
        if (!sliceGrid) {
            return 0.0;
        }
        return std::clamp(1.0 - sampleSlice(p).second, 0.0, 1.0);
    }

    // Même chose en comptant aussi la couche elle-même (tranches [début ; 1)).
    [[nodiscard]] double coveredFromHere(P2 p) const {
        if (!sliceGrid) {
            return 0.0;
        }
        return std::clamp(1.0 - sampleSlice(p).first, 0.0, 1.0);
    }

    [[nodiscard]] bool active(P2 p) const {
        return !weighted() || sharedRows || densityWeight(p) >= 0.025;
    }

    // Tranche [lower ; lower + weight) de la couche à la position de `p`.
    [[nodiscard]] std::pair<double, double> band(P2 p) const {
        if (sliceGrid) {
            const auto [start, end] = sampleSlice(p);
            return {start, std::max(0.0, end - start)};
        }
        if (densityStops.empty()) {
            return {0.0, 1.0};
        }
        const double t = positionAt(p);
        const auto it =
            std::lower_bound(densityStops.begin(), densityStops.end(), t,
                             [](const auto& stop, double v) { return stop.position < v; });
        if (it == densityStops.begin()) {
            return {it->lower, it->weight};
        }
        if (it == densityStops.end()) {
            return {densityStops.back().lower, densityStops.back().weight};
        }
        const auto& left = *(it - 1);
        const double u = (t - left.position) / (it->position - left.position);
        return {left.lower + (it->lower - left.lower) * u,
                left.weight + (it->weight - left.weight) * u};
    }

    // La couche coud-elle, en `p`, la rangée de seuil `threshold` ∈ [0 ; 1) ?
    // Tranches jointives entre couches : exactement une couche par rangée.
    [[nodiscard]] bool owns(P2 p, double threshold) const {
        const auto [lower, weight] = band(p);
        constexpr double kEps = 1e-9;
        return threshold >= lower - kEps && threshold < lower + weight - kEps;
    }

    // Couche qui ne possède pas toutes les rangées partout (sinon : remplissage plein).
    [[nodiscard]] bool partial() const {
        if (sliceGrid) {
            const auto& v = sliceGrid->values;
            for (std::size_t i = 0; i + 1 < v.size(); i += 2) {
                if (v[i] != 0 || v[i + 1] != 255) {
                    return true;
                }
            }
            return false;
        }
        return std::any_of(densityStops.begin(), densityStops.end(), [](const auto& stop) {
            return stop.lower > 1e-9 || stop.weight < 1.0 - 1e-9;
        });
    }

    [[nodiscard]] double at(P2 p) const {
        if (uniform()) {
            return lo;
        }
        if (weighted()) {
            // Les supports presque nuls sont coupés par StreamlineTracer::active.
            // Le plafond garde la grille de séparation et ses rayons bornés.
            return std::clamp(from / std::max(0.1, densityWeight(p)), kGradientMin, kGradientMax);
        }
        const double t = positionAt(p);
        if (interpolateDensity) {
            // Rampes opposées : rho_A(t) + rho_B(t) = rho_from + rho_to.
            return 1.0 / (densityFrom + (densityTo - densityFrom) * t);
        }
        return from + (to - from) * t;
    }

    // Taille de case de la grille de séparation : la moyenne géométrique borne
    // le nombre de cases visitées par requête sans dégrader le cas uniforme.
    [[nodiscard]] double cell() const { return uniform() ? lo : std::sqrt(lo * hi); }
};

SpacingField make_spacing_field(const document::DirectionalFillParams& p,
                                const geometry::PathSet* region = nullptr) {
    SpacingField f;
    if (!p.density_gradient) {
        f.lo = f.hi = f.from = f.to = clamp_spacing(p);
        return f;
    }
    const auto& g = *p.density_gradient;
    const auto bound = [](Micrometers v) {
        return std::clamp(static_cast<double>(v.value), SpacingField::kGradientMin,
                          SpacingField::kGradientMax);
    };
    f.from = bound(g.spacing_from);
    f.to = bound(g.spacing_to);
    f.interpolateDensity = g.interpolate_density;
    f.curve = g.curve;
    f.texture = g.texture;
    f.textureStrength =
        std::isfinite(g.texture_strength) ? std::clamp(g.texture_strength, 0.0, 1.0) : 0.0;
    f.textureSeed = g.texture_seed;
    f.geometry = g.geometry;
    f.curveBend = std::isfinite(g.curve_bend) ? std::clamp(g.curve_bend, -1.0, 1.0) : 0.0;
    f.densityStops = g.density_stops;
    const bool sliceGrid = g.slice_grid && g.slice_grid->valid() && g.slice_grid->channels == 2;
    f.sharedRows = g.shared_rows && (!g.density_stops.empty() || sliceGrid);
    if (sliceGrid) {
        f.sliceGrid = std::make_shared<const document::WeightGrid>(*g.slice_grid);
    }
    f.densityFrom = 1.0 / f.from;
    f.densityTo = 1.0 / f.to;
    f.lo = std::min(f.from, f.to);
    f.hi = std::max(f.from, f.to);
    f.origin = to_p2(g.from);
    f.axis = to_p2(g.to) - f.origin;
    const double len2 = dot(f.axis, f.axis);
    f.invLen2 = len2 > 1.0 ? 1.0 / len2 : 0.0;
    if (g.geometry == document::DensityGeometry::Contour && region != nullptr) {
        f.contour = std::make_shared<const ContourDistance>(region_polys(*region));
    }
    if (f.sharedRows) {
        f.to = f.from; // grille commune : écart uniforme pour toutes les couches
        f.lo = f.hi = f.from;
    } else if (f.weighted()) {
        // Le poids peut s'approcher de zéro : garder un rayon de voisinage
        // borné, et désactiver les zones vides plutôt que semer des fils rares.
        f.lo = f.from;
        f.hi = SpacingField::kGradientMax;
    } else if (f.uniform()) {
        f.lo = f.hi = f.from; // axe dégénéré ou écarts égaux
    }
    return f;
}

double handmade_intensity(const document::DirectionalFillParams& p) {
    return p.handmade ? std::clamp(p.handmade_intensity, 0, 100) / 100.0 : 0.0;
}

// Bande fine (20 µm) le long d'un segment, prolongée de `extA`/`extB` aux
// extrémités : retirée de la région, elle la sépare en secteurs.
geometry::Path band(P2 a, P2 b, double extA, double extB) {
    const P2 d = b - a;
    const double n = norm(d);
    geometry::Path path;
    path.closed = true;
    if (n < 1e-6) {
        return path;
    }
    const P2 u = d * (1.0 / n);
    const P2 v{-u.y * 10.0, u.x * 10.0};
    const P2 a2 = a - u * extA;
    const P2 b2 = b + u * extB;
    for (const P2 q : {a2 + v, b2 + v, b2 - v, a2 - v}) {
        path.nodes.push_back({to_um(q), geometry::NodeType::Corner, {}, {}});
    }
    return path;
}

// Découpe `region` par les lignes de rupture ; chaque morceau est un secteur.
std::vector<geometry::PathSet> split_sectors(const geometry::PathSet& region,
                                             const document::DirectionalFillParams& params) {
    if (params.break_lines.empty()) {
        return {region};
    }
    const double spacing = clamp_spacing(params);
    // Prolongement des extrémités : une rupture tracée « presque » jusqu'au
    // bord la traverse quand même.
    const double ext = std::max(spacing, 1'000.0);
    std::vector<geometry::Path> cutouts;
    for (const auto& line : params.break_lines) {
        const auto pts = flatten_open(line);
        for (std::size_t i = 0; i + 1 < pts.size(); ++i) {
            auto b = band(pts[i], pts[i + 1], i == 0 ? ext : 0.0, i + 2 == pts.size() ? ext : 0.0);
            if (b.nodes.size() == 4) {
                cutouts.push_back(std::move(b));
            }
        }
    }
    if (cutouts.empty()) {
        return {region};
    }
    auto pieces = geometry::subtract_polygons(region, cutouts);
    if (!pieces || pieces->empty()) {
        return {region};
    }
    // Les miettes (plus petites que quelques mailles) ne forment pas un secteur.
    std::vector<geometry::PathSet> out;
    for (auto& piece : *pieces) {
        if (geometry::path_set_area_um2(piece) >= 4.0 * spacing * spacing) {
            out.push_back(std::move(piece));
        }
    }
    return out.empty() ? std::vector<geometry::PathSet>{region} : out;
}

// Morceaux (≥ 2 points) des guides situés dans le secteur. Les guides sont
// d'abord densifiés (pas ≤ 0,5 mm) pour qu'un guide traversant une rupture
// soit coupé au bon endroit.
std::vector<std::vector<P2>> clip_guides(const std::vector<std::vector<P2>>& guides,
                                         const RegionIndex& own) {
    std::vector<std::vector<P2>> out;
    for (const auto& g : guides) {
        std::vector<P2> run;
        for (const P2 p : g) {
            if (own.inside(p)) {
                run.push_back(p);
            } else {
                if (run.size() >= 2) {
                    out.push_back(run);
                }
                run.clear();
            }
        }
        if (run.size() >= 2) {
            out.push_back(std::move(run));
        }
    }
    return out;
}

std::vector<std::vector<P2>> flattened_guides(const document::DirectionalFillParams& params,
                                              bool densify) {
    std::vector<std::vector<P2>> guides;
    for (const auto& guide : params.guides) {
        auto pts = flatten_open(guide);
        if (pts.size() < 2) {
            continue;
        }
        if (densify) {
            // Densification SANS perdre les sommets : chaque segment est
            // subdivisé indépendamment.
            std::vector<P2> dense{pts.front()};
            for (std::size_t i = 0; i + 1 < pts.size(); ++i) {
                const double len = dist(pts[i], pts[i + 1]);
                const int steps = std::max(1, static_cast<int>(std::ceil(len / 500.0)));
                for (int k = 1; k <= steps; ++k) {
                    dense.push_back(pts[i] +
                                    (pts[i + 1] - pts[i]) * (static_cast<double>(k) / steps));
                }
            }
            pts = std::move(dense);
        }
        guides.push_back(std::move(pts));
    }
    return guides;
}

void bounds(const std::vector<Poly>& polys, P2& lo, P2& hi) {
    lo = {std::numeric_limits<double>::max(), std::numeric_limits<double>::max()};
    hi = {std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest()};
    for (const auto& poly : polys) {
        for (const P2 p : poly) {
            lo = {std::min(lo.x, p.x), std::min(lo.y, p.y)};
            hi = {std::max(hi.x, p.x), std::max(hi.y, p.y)};
        }
    }
}

// Construit les secteurs de `region` et leur champ.
std::vector<Sector> build_sectors(const geometry::PathSet& region,
                                  const document::DirectionalFillParams& declared) {
    // Un dégradé de densité ne module l'écart que perpendiculairement aux
    // lignes : des guides courbes qui longent l'axe de couleur écrasent le
    // fondu (lignes parasites). Les guides déclarés sont donc remplacés par un
    // guide droit perpendiculaire à l'axe (sans effet sans dégradé utile).
    auto params = declared;
    align_guides_across_density_gradient(params, {region});
    std::vector<Sector> sectors;
    const double spacing = clamp_spacing(params);
    const double indexCell = std::clamp(spacing, 250.0, 1'000.0);
    const auto pieces = split_sectors(region, params);
    const bool multi = pieces.size() > 1;
    const auto guides = flattened_guides(params, multi);
    const double overlap =
        static_cast<double>(std::max<std::int32_t>(0, params.sector_overlap.value));
    const double intensity = handmade_intensity(params);

    for (const auto& piece : pieces) {
        Sector s;
        s.polys = region_polys(piece);
        if (s.polys.empty()) {
            continue;
        }
        s.own = RegionIndex(s.polys, indexCell);
        // Zone de traçage : le secteur élargi du chevauchement, jamais au-delà
        // de la région d'origine.
        s.tracePolys = s.polys;
        if (multi && overlap > 0.0) {
            if (auto grown = geometry::inset_path_set(
                    piece, Micrometers{-static_cast<std::int32_t>(std::lround(overlap))});
                grown && !grown->empty()) {
                if (auto clipped = geometry::intersect_polygons(*grown, {region});
                    clipped && !clipped->empty()) {
                    s.tracePolys.clear();
                    for (const auto& c : *clipped) {
                        for (auto& poly : region_polys(c)) {
                            s.tracePolys.push_back(std::move(poly));
                        }
                    }
                }
            }
        }
        s.trace = RegionIndex(s.tracePolys, indexCell);

        FieldConfig cfg;
        cfg.softening = spacing;
        cfg.edgeWeight = std::clamp(params.edge_weight, 0.0, 1.0);
        cfg.edgeBand = std::max(2'000.0, 5.0 * spacing);
        cfg.seed = params.seed;
        cfg.smooth = params.smooth_field;
        cfg.noiseAmplitude = intensity * kMaxHandmadeTurn;
        if (const auto axis = geometry::principal_axis({piece})) {
            cfg.fallbackAngle = axis->angle.radians;
        }
        const auto sectorGuides = multi ? clip_guides(guides, s.own) : guides;
        P2 lo;
        P2 hi;
        bounds(s.tracePolys, lo, hi);
        s.field = DirectionField(sectorGuides, s.own, cfg, lo, hi, indexCell);
        sectors.push_back(std::move(s));
    }
    return sectors;
}

// Un seul secteur (la région entière) orienté par un champ imposé.
std::vector<Sector> build_field_sectors(const geometry::PathSet& region,
                                        const document::DirectionalFillParams& params,
                                        const DirectionalAngleField& angle_at) {
    std::vector<Sector> sectors;
    Sector s;
    s.polys = region_polys(region);
    if (s.polys.empty() || !angle_at) {
        return sectors;
    }
    const double indexCell = std::clamp(clamp_spacing(params), 250.0, 1'000.0);
    s.own = RegionIndex(s.polys, indexCell);
    s.tracePolys = s.polys;
    s.trace = RegionIndex(s.tracePolys, indexCell);
    P2 lo;
    P2 hi;
    bounds(s.tracePolys, lo, hi);
    s.field = DirectionField(angle_at, lo, hi, indexCell);
    sectors.push_back(std::move(s));
    return sectors;
}

// --- Lignes de courant (Jobard & Lefer) ---------------------------------------

struct Traced {
    std::vector<P2> pts;
    std::vector<double> u; // coordonnée d'arc alignée sur la ligne mère (décalage des pénétrations)
    int depth{0};          // rang relatif (±1 d'une ligne à sa voisine)
    double seedU{0.0}; // u de la graine (abscisses de la grille relatives à elle)
};

// Grille de séparation : cellule = distance de séparation ; chaque point
// tracé y est rangé avec sa ligne et son abscisse (signée) sur cette ligne.
class SeparationGrid {
public:
    struct Ref {
        int line{-1};
        double s{0.0}; // abscisse signée sur la ligne, relative à sa graine
        P2 p;
    };

    SeparationGrid(P2 lo, P2 hi, double cell) : cell_(cell) {
        ox_ = lo.x - 2.0 * cell_;
        oy_ = lo.y - 2.0 * cell_;
        nx_ = static_cast<int>(std::ceil((hi.x - ox_) / cell_)) + 3;
        ny_ = static_cast<int>(std::ceil((hi.y - oy_) / cell_)) + 3;
        cells_.assign(static_cast<std::size_t>(nx_) * static_cast<std::size_t>(ny_), {});
    }

    void add(P2 p, int line, double s) { cells_[cell_of(p)].push_back({line, s, p}); }

    // Un point d'une AUTRE ligne à moins de r ? (ou de la même ligne, hors de
    // la fenêtre d'abscisse `selfWindow` autour de s : boucle sur elle-même).
    [[nodiscard]] bool too_close(P2 q, double r, int line, double s, double selfWindow) const {
        const double r2 = r * r;
        const int ci = cx(q.x);
        const int cj = cy(q.y);
        const int reach = static_cast<int>(std::ceil(r / cell_));
        for (int j = std::max(0, cj - reach); j <= std::min(ny_ - 1, cj + reach); ++j) {
            for (int i = std::max(0, ci - reach); i <= std::min(nx_ - 1, ci + reach); ++i) {
                for (const Ref& ref : cells_[idx(i, j)]) {
                    if (ref.line == line && std::abs(ref.s - s) <= selfWindow) {
                        continue;
                    }
                    if (dist2(ref.p, q) < r2) {
                        return true;
                    }
                }
            }
        }
        return false;
    }

    // Point tracé le plus proche de q (à moins de rmax), départagé par
    // (ligne, abscisse) pour rester déterministe.
    [[nodiscard]] std::optional<Ref> nearest(P2 q, double rmax) const {
        std::optional<Ref> best;
        double bd = rmax * rmax;
        const int ci = cx(q.x);
        const int cj = cy(q.y);
        const int reach = static_cast<int>(std::ceil(rmax / cell_));
        for (int j = std::max(0, cj - reach); j <= std::min(ny_ - 1, cj + reach); ++j) {
            for (int i = std::max(0, ci - reach); i <= std::min(nx_ - 1, ci + reach); ++i) {
                for (const Ref& ref : cells_[idx(i, j)]) {
                    const double d = dist2(ref.p, q);
                    if (d < bd || (best && d == bd &&
                                   std::pair(ref.line, ref.s) < std::pair(best->line, best->s))) {
                        bd = d;
                        best = ref;
                    }
                }
            }
        }
        return best;
    }

private:
    [[nodiscard]] int cx(double x) const {
        return std::clamp(static_cast<int>(std::floor((x - ox_) / cell_)), 0, nx_ - 1);
    }
    [[nodiscard]] int cy(double y) const {
        return std::clamp(static_cast<int>(std::floor((y - oy_) / cell_)), 0, ny_ - 1);
    }
    [[nodiscard]] std::size_t idx(int i, int j) const {
        return static_cast<std::size_t>(j) * static_cast<std::size_t>(nx_) +
               static_cast<std::size_t>(i);
    }
    [[nodiscard]] std::size_t cell_of(P2 p) const { return idx(cx(p.x), cy(p.y)); }

    double cell_;
    double ox_{0.0};
    double oy_{0.0};
    int nx_{0};
    int ny_{0};
    std::vector<std::vector<Ref>> cells_;
};

class StreamlineTracer {
public:
    StreamlineTracer(const Sector& sector, const SpacingField& spacing, double fillSeed = 0.9)
        : sector_(sector), spacing_(spacing), fillSeed_(fillSeed), step_(0.2 * spacing.lo),
          selfWindow_(3.0 * spacing.hi), grid_(make_grid(sector, spacing.cell())) {
        P2 lo;
        P2 hi;
        bounds(sector.tracePolys, lo, hi);
        lo_ = lo;
        hi_ = hi;
        maxSteps_ = static_cast<int>(4.0 * (hi.x - lo.x + hi.y - lo.y) / step_) + 1'000;
    }

    std::vector<Traced> run() {
        // 1) Graine initiale : point de grille intérieur le plus proche du
        //    centre de la zone (balayage déterministe).
        const P2 center{(lo_.x + hi_.x) / 2.0, (lo_.y + hi_.y) / 2.0};
        const double g = spacing_.cell() / 4.0;
        std::optional<P2> first;
        double bestD = std::numeric_limits<double>::max();
        for (double y = lo_.y + g / 2.0; y < hi_.y; y += g) {
            for (double x = lo_.x + g / 2.0; x < hi_.x; x += g) {
                const P2 c{x, y};
                const double d = dist2(c, center);
                if (d < bestD && spacing_.active(c) && sector_.trace.inside(c)) {
                    bestD = d;
                    first = c;
                }
            }
        }
        if (!first) {
            return {};
        }
        seed_and_propagate(*first, 1.0);

        // 2) Balayage de comblement : tout point de grille resté à plus de
        //    `fillSeed_` (0,9 par défaut) × dsep de toute ligne reçoit une
        //    nouvelle graine — aucune zone vide (convergences, îlots non
        //    atteints par propagation). Écart maximal entre lignes ≈ 2 × fillSeed_.
        for (double y = lo_.y + g / 2.0; y < hi_.y; y += g) {
            for (double x = lo_.x + g / 2.0; x < hi_.x; x += g) {
                seed_and_propagate(P2{x, y}, fillSeed_);
            }
        }
        return std::move(lines_);
    }

private:
    static SeparationGrid make_grid(const Sector& sector, double cell) {
        P2 lo;
        P2 hi;
        bounds(sector.tracePolys, lo, hi);
        return SeparationGrid(lo, hi, cell);
    }

    [[nodiscard]] bool valid_seed(P2 c, double factor) const {
        return spacing_.active(c) && sector_.trace.inside(c) &&
               !grid_.too_close(c, factor * spacing_.at(c), -1, 0.0, 0.0);
    }

    // Graine isolée : hérite de la ligne la plus proche (abscisse, rang,
    // sens) pour garder l'imbrication des pénétrations.
    void seed_and_propagate(P2 c, double factor) {
        if (!valid_seed(c, factor)) {
            return;
        }
        P2 d = sector_.field.dir(c);
        double u0 = 0.0;
        int depth = 0;
        if (const auto ref = grid_.nearest(c, 3.0 * spacing_.at(c))) {
            const Traced& parent = lines_[static_cast<std::size_t>(ref->line)];
            const std::size_t k = index_of(parent, ref->s);
            const P2 t = tangent(parent, k);
            if (dot(d, t) < 0.0) {
                d = d * -1.0;
            }
            u0 = parent.u[k];
            depth = parent.depth + (cross(t, c - parent.pts[k]) >= 0.0 ? 1 : -1);
        }
        std::deque<int> queue;
        queue.push_back(trace(c, d, u0, depth));
        while (!queue.empty()) {
            const int id = queue.front();
            queue.pop_front();
            // Copie : `lines_` grandit pendant la propagation.
            const Traced parent = lines_[static_cast<std::size_t>(id)];
            double nextU = std::numeric_limits<double>::lowest();
            for (std::size_t k = 0; k < parent.pts.size(); ++k) {
                if (parent.u[k] < nextU) {
                    continue;
                }
                const double local = spacing_.at(parent.pts[k]);
                nextU = parent.u[k] + 0.5 * local;
                const P2 t = tangent(parent, k);
                const P2 n{-t.y, t.x};
                for (const int side : {1, -1}) {
                    const P2 cand = parent.pts[k] + n * (side * local);
                    if (!valid_seed(cand, 0.99)) {
                        continue;
                    }
                    P2 dir = sector_.field.dir(cand);
                    if (dot(dir, t) < 0.0) {
                        dir = dir * -1.0;
                    }
                    queue.push_back(trace(cand, dir, parent.u[k], parent.depth + side));
                }
            }
        }
    }

    static P2 tangent(const Traced& line, std::size_t k) {
        const std::size_t a = k == 0 ? 0 : k - 1;
        const std::size_t b = std::min(k + 1, line.pts.size() - 1);
        const P2 t = line.pts[b] - line.pts[a];
        const double n = norm(t);
        return n > 1e-9 ? t * (1.0 / n) : P2{1.0, 0.0};
    }

    // Index du point de `line` dont l'abscisse locale (u - u_graine) vaut s.
    static std::size_t index_of(const Traced& line, double s) {
        // Les abscisses de la grille sont relatives à la graine : u = u_graine + s.
        // On retrouve le point par recherche du plus proche en u.
        const double target = line.seedU + s;
        const auto it = std::lower_bound(line.u.begin(), line.u.end(), target);
        if (it == line.u.end()) {
            return line.u.size() - 1;
        }
        const auto k = static_cast<std::size_t>(it - line.u.begin());
        if (k > 0 && std::abs(line.u[k - 1] - target) < std::abs(line.u[k] - target)) {
            return k - 1;
        }
        return k;
    }

    // Intègre une demi-ligne depuis p0 dans la direction d0 (RK2, pas fixe),
    // jusqu'au bord, à une autre ligne, à un point singulier, ou au plafond.
    void integrate(P2 p0, P2 d0, double sign, int lineId, std::vector<P2>& pts,
                   std::vector<double>& ss) {
        const double maxTurnCos = std::cos(40.0 * kPi / 180.0);
        P2 p = p0;
        P2 d = d0;
        double s = 0.0;
        for (int step = 0; step < maxSteps_; ++step) {
            P2 v1 = sector_.field.dir(p);
            if (dot(v1, d) < 0.0) {
                v1 = v1 * -1.0;
            }
            P2 v2 = sector_.field.dir(p + v1 * (step_ / 2.0));
            if (dot(v2, v1) < 0.0) {
                v2 = v2 * -1.0;
            }
            if (dot(v2, d) < maxTurnCos) {
                break; // virage brutal : point singulier du champ
            }
            const P2 q = p + v2 * step_;
            if (!spacing_.active(q) || !sector_.trace.inside(q)) {
                // Sortie de la zone active ou du contour : même bisection.
                // Sortie de la région : le point de bord exact est cherché par
                // dichotomie pour que la couture atteigne le contour.
                P2 in = p;
                P2 out = q;
                for (int it = 0; it < 14; ++it) {
                    const P2 m = (in + out) * 0.5;
                    if (spacing_.active(m) && sector_.trace.inside(m)) {
                        in = m;
                    } else {
                        out = m;
                    }
                }
                const double ds = dist(p, in);
                if (ds > 1.0 && !grid_.too_close(in, 0.5 * spacing_.at(in), lineId, sign * (s + ds),
                                                 selfWindow_)) {
                    pts.push_back(in);
                    ss.push_back(s + ds);
                    grid_.add(in, lineId, sign * (s + ds));
                }
                break;
            }
            if (grid_.too_close(q, 0.5 * spacing_.at(q), lineId, sign * (s + step_), selfWindow_)) {
                break;
            }
            s += step_;
            pts.push_back(q);
            ss.push_back(s);
            grid_.add(q, lineId, sign * s);
            d = v2;
            p = q;
        }
    }

    int trace(P2 seed, P2 dir, double u0, int depth) {
        const int id = static_cast<int>(lines_.size());
        grid_.add(seed, id, 0.0);
        std::vector<P2> fwd;
        std::vector<double> fs;
        std::vector<P2> bwd;
        std::vector<double> bs;
        integrate(seed, dir, 1.0, id, fwd, fs);
        integrate(seed, dir * -1.0, -1.0, id, bwd, bs);
        Traced line;
        line.depth = depth;
        line.seedU = u0;
        for (std::size_t k = bwd.size(); k-- > 0;) {
            line.pts.push_back(bwd[k]);
            line.u.push_back(u0 - bs[k]);
        }
        line.pts.push_back(seed);
        line.u.push_back(u0);
        for (std::size_t k = 0; k < fwd.size(); ++k) {
            line.pts.push_back(fwd[k]);
            line.u.push_back(u0 + fs[k]);
        }
        lines_.push_back(std::move(line));
        return id;
    }

    const Sector& sector_;
    SpacingField spacing_;
    double fillSeed_;
    double step_;
    double selfWindow_;
    SeparationGrid grid_;
    P2 lo_;
    P2 hi_;
    int maxSteps_{0};
    std::vector<Traced> lines_;
};

// --- Découpe en points -------------------------------------------------------

struct StitchPlan {
    double target{3'000.0};
    int stagger{2};
    double intensity{0.0}; // 0 = régulier
    std::uint32_t seed{0};
};

// Point de la ligne à la coordonnée u (interpolation linéaire).
P2 point_at_u(const Traced& line, double u) {
    const auto it = std::lower_bound(line.u.begin(), line.u.end(), u);
    if (it == line.u.begin()) {
        return line.pts.front();
    }
    if (it == line.u.end()) {
        return line.pts.back();
    }
    const auto k = static_cast<std::size_t>(it - line.u.begin());
    const double u0 = line.u[k - 1];
    const double u1 = line.u[k];
    const double t = u1 > u0 ? (u - u0) / (u1 - u0) : 0.0;
    return line.pts[k - 1] + (line.pts[k] - line.pts[k - 1]) * t;
}

// Flèche maximale de la ligne entre u=a et u=b par rapport à la corde.
double sagitta(const Traced& line, double a, double b) {
    const P2 pa = point_at_u(line, a);
    const P2 pb = point_at_u(line, b);
    const auto lo = std::upper_bound(line.u.begin(), line.u.end(), a);
    const auto hi = std::lower_bound(line.u.begin(), line.u.end(), b);
    double worst = 0.0;
    for (auto it = lo; it < hi; ++it) {
        const auto k = static_cast<std::size_t>(it - line.u.begin());
        worst = std::max(worst, RegionIndex::point_segment_distance(line.pts[k], pa, pb));
    }
    return worst;
}

// Pénétrations d'une ligne (en coordonnée u), puis positions.
std::vector<P2> place_stitches(const Traced& line, const StitchPlan& plan, std::int64_t lineKey,
                               const RegionIndex& zone) {
    std::vector<P2> out;
    if (line.pts.size() < 2) {
        return out;
    }
    const double u0 = line.u.front();
    const double u1 = line.u.back();
    if (u1 - u0 < kMinStitch) {
        return out;
    }
    const double L = std::clamp(plan.target, kMinTarget, kMaxTarget);
    const double I = plan.intensity;
    const int stagger = std::max(1, plan.stagger);
    // Pénétrations sur une grille de pas L en u, déphasée selon le rang de la
    // ligne : les points des lignes voisines se décalent (effet brique).
    const double phase = L * static_cast<double>(posmod(line.depth, stagger)) / stagger;
    std::vector<double> pos;
    const double firstK = std::ceil((u0 - phase) / L);
    for (double k = firstK;; k += 1.0) {
        double x = phase + k * L;
        if (x - 0.5 * L >= u1) {
            break;
        }
        if (I > 0.0) {
            // Longueurs irrégulières : ±40 % × intensité autour de la cible
            // (chaque pénétration bouge de ±20 %, l'écart entre deux varie de ±40 %).
            x += 0.2 * I * L * hash_unit(plan.seed, lineKey, static_cast<std::int64_t>(k), 1);
        }
        if (x > u0 && x < u1) {
            pos.push_back(x);
        }
    }
    // total-order-ok: valeurs scalaires ou entiers : les egalites sont indiscernables
    std::sort(pos.begin(), pos.end());

    // Aspect fait main : alternance court/long du PREMIER et du DERNIER point
    // d'une ligne à sa voisine (parité du rang) — les extrémités s'imbriquent
    // comme un passé empiétant au lieu de s'aligner sur le bord.
    if (I > 0.0) {
        const bool odd = posmod(line.depth, 2) == 1;
        const double shortF = 1.0 - 0.6 * I;
        double firstLen =
            L * (odd ? shortF : 1.0) * (1.0 + 0.15 * I * hash_unit(plan.seed, lineKey, -1, 2));
        double lastLen =
            L * (odd ? 1.0 : shortF) * (1.0 + 0.15 * I * hash_unit(plan.seed, lineKey, -2, 2));
        firstLen = std::max(firstLen, kMinTarget);
        lastLen = std::max(lastLen, kMinTarget);
        const double f = u0 + firstLen;
        const double l = u1 - lastLen;
        if (l - f >= 0.5 * L) {
            std::vector<double> kept{f};
            for (const double x : pos) {
                if (x > f + 0.5 * L && x < l - 0.5 * L) {
                    kept.push_back(x);
                }
            }
            kept.push_back(l);
            pos = std::move(kept);
        }
    }

    // Bornes : aucun point < 0,5 mm aux extrémités, < 1 mm à l'intérieur en
    // mode fait main (la grille régulière est déjà au pas L ≥ 1 mm), > 7 mm
    // nulle part (scission en parts égales).
    std::vector<double> all{u0};
    for (const double x : pos) {
        const double minGap = (I > 0.0 && all.size() > 1) ? kMinTarget : kMinStitch;
        if (x - all.back() >= minGap && u1 - x >= kMinStitch) {
            all.push_back(x);
        }
    }
    all.push_back(u1);
    std::vector<double> bounded{all.front()};
    for (std::size_t i = 1; i < all.size(); ++i) {
        const double start = bounded.back();
        const double gap = all[i] - start;
        const int parts = std::max(1, static_cast<int>(std::ceil(gap / kMaxTarget - 1e-9)));
        for (int p = 1; p < parts; ++p) {
            bounded.push_back(start + gap * static_cast<double>(p) / parts);
        }
        bounded.push_back(all[i]);
    }

    // Fidélité à la courbe : une corde qui s'écarte trop de la ligne (ou qui
    // sortirait de la zone, bord concave) est scindée en deux.
    for (int pass = 0; pass < 8; ++pass) {
        bool changed = false;
        std::vector<double> refined{bounded.front()};
        for (std::size_t i = 1; i < bounded.size(); ++i) {
            const double a = refined.back();
            const double b = bounded[i];
            if (b - a >= 2.0 * kMinStitch &&
                (sagitta(line, a, b) > kMaxSagitta ||
                 !zone.segment_inside(point_at_u(line, a), point_at_u(line, b)))) {
                refined.push_back((a + b) / 2.0);
                changed = true;
            }
            refined.push_back(b);
        }
        bounded = std::move(refined);
        if (!changed) {
            break;
        }
    }

    out.reserve(bounded.size());
    for (const double u : bounded) {
        out.push_back(point_at_u(line, u));
    }
    return out;
}

// --- Assemblage ----------------------------------------------------------------

// --- Régularité de l'espacement (Liu et al., CGF 2023, §3.4) ------------------
//
// Après le tracé, les sommets des lignes sont déplacés par UNE résolution
// linéaire creuse : minimiser une somme de carrés (E = w_den·E_den + w_dir·E_dir
// + w_str·E_str + w_anc·E_anc). Tous les termes sont sans dimension (longueurs
// divisées par l'écart local `s`) :
//  - E_den : pour chaque paire de sommets voisins de lignes ADJACENTES, la
//    distance mesurée selon la normale du champ doit valoir l'écart local ;
//  - E_dir : chaque arête garde la direction qu'elle avait au tracé ;
//  - E_str : un sommet ne glisse pas le long de sa ligne ;
//  - E_anc : rappel faible vers la position initiale (fixe la translation).

struct RegularityWeights {
    double density{1.0};
    double direction{0.1};
    double stretch{100.0};
    double anchor{0.1};
};

// `regularity` dans ]0 ; 1] : le poids de densité va de 0,1 à 2,5 (×25) face au
// rappel fixe de 0,1. Calibré sur un éventail de guides convergents : la
// dispersion des écarts passe de 0,23 à 0,16 vers 0,5 (l'optimum) pour une
// direction écartée de ~2° en moyenne ; au-delà, trop de sommets butent sur le
// plafond de déplacement et la géométrie se dégrade. Le poids d'étirement
// (fort) interdit le glissement le long des lignes.
RegularityWeights regularity_weights(double regularity) {
    RegularityWeights w;
    w.density = 0.1 * std::pow(10.0, 1.4 * std::clamp(regularity, 0.0, 1.0));
    return w;
}

// Système linéaire creux symétrique défini positif A x = b, assemblé terme à
// terme (w · (Σ c_k x_k − rhs)²) puis résolu par gradient conjugué
// préconditionné (Jacobi). Mono-thread et en ordre fixe : déterministe.
class QuadraticSystem {
public:
    struct Coef {
        int var;
        double coef;
    };

    explicit QuadraticSystem(std::size_t unknowns) : b_(unknowns, 0.0) {}

    void add(double weight, const Coef* row, std::size_t n, double rhs) {
        for (std::size_t a = 0; a < n; ++a) {
            b_[static_cast<std::size_t>(row[a].var)] += weight * row[a].coef * rhs;
            for (std::size_t c = 0; c < n; ++c) {
                triplets_.push_back({row[a].var, row[c].var, weight * row[a].coef * row[c].coef});
            }
        }
    }

    // `x` : point de départ, remplacé par la solution.
    void solve(std::vector<double>& x, int maxIterations, double tolerance) {
        const std::size_t n = b_.size();
        std::stable_sort(
            triplets_.begin(), triplets_.end(),
            [](const Triplet& a, const Triplet& b) { return a.r != b.r ? a.r < b.r : a.c < b.c; });
        rowStart_.assign(n + 1, 0);
        cols_.clear();
        vals_.clear();
        diag_.assign(n, 0.0);
        for (std::size_t k = 0; k < triplets_.size();) {
            std::size_t e = k;
            double sum = 0.0;
            while (e < triplets_.size() && triplets_[e].r == triplets_[k].r &&
                   triplets_[e].c == triplets_[k].c) {
                sum += triplets_[e].v;
                ++e;
            }
            cols_.push_back(triplets_[k].c);
            vals_.push_back(sum);
            ++rowStart_[static_cast<std::size_t>(triplets_[k].r) + 1];
            if (triplets_[k].r == triplets_[k].c) {
                diag_[static_cast<std::size_t>(triplets_[k].r)] = sum;
            }
            k = e;
        }
        for (std::size_t i = 0; i < n; ++i) {
            rowStart_[i + 1] += rowStart_[i];
        }
        triplets_.clear();
        triplets_.shrink_to_fit();

        std::vector<double> r(n);
        std::vector<double> ax = multiply(x);
        double bnorm = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            r[i] = b_[i] - ax[i];
            bnorm += b_[i] * b_[i];
        }
        bnorm = std::sqrt(bnorm);
        if (bnorm < 1e-300) {
            return;
        }
        std::vector<double> z(n);
        std::vector<double> p(n);
        const auto precondition = [&] {
            for (std::size_t i = 0; i < n; ++i) {
                z[i] = diag_[i] > 1e-300 ? r[i] / diag_[i] : r[i];
            }
        };
        precondition();
        p = z;
        double rz = dot(r, z);
        for (int it = 0; it < maxIterations; ++it) {
            const std::vector<double> ap = multiply(p);
            const double pap = dot(p, ap);
            if (pap < 1e-300) {
                break;
            }
            const double alpha = rz / pap;
            for (std::size_t i = 0; i < n; ++i) {
                x[i] += alpha * p[i];
                r[i] -= alpha * ap[i];
            }
            if (std::sqrt(dot(r, r)) <= tolerance * bnorm) {
                break;
            }
            precondition();
            const double rzNew = dot(r, z);
            const double beta = rzNew / rz;
            rz = rzNew;
            for (std::size_t i = 0; i < n; ++i) {
                p[i] = z[i] + beta * p[i];
            }
        }
    }

private:
    struct Triplet {
        int r;
        int c;
        double v;
    };

    [[nodiscard]] std::vector<double> multiply(const std::vector<double>& v) const {
        std::vector<double> out(b_.size(), 0.0);
        for (std::size_t i = 0; i < b_.size(); ++i) {
            double s = 0.0;
            for (std::size_t k = rowStart_[i]; k < rowStart_[i + 1]; ++k) {
                s += vals_[k] * v[static_cast<std::size_t>(cols_[k])];
            }
            out[i] = s;
        }
        return out;
    }

    static double dot(const std::vector<double>& a, const std::vector<double>& b) {
        double s = 0.0;
        for (std::size_t i = 0; i < a.size(); ++i) {
            s += a[i] * b[i];
        }
        return s;
    }

    std::vector<double> b_;
    std::vector<Triplet> triplets_;
    std::vector<std::size_t> rowStart_;
    std::vector<int> cols_;
    std::vector<double> vals_;
    std::vector<double> diag_;
};

void regularize_lines(std::vector<Traced>& lines, const Sector& sector, const SpacingField& spacing,
                      double regularity) {
    if (regularity <= 0.0) {
        return;
    }
    std::vector<std::size_t> offset(lines.size() + 1, 0);
    for (std::size_t l = 0; l < lines.size(); ++l) {
        offset[l + 1] = offset[l] + lines[l].pts.size();
    }
    const std::size_t total = offset.back();
    if (total < 4) {
        return;
    }
    std::vector<P2> p0(total);
    std::vector<int> lineOf(total);
    std::vector<double> sloc(total);
    std::vector<P2> tang(total);
    for (std::size_t l = 0; l < lines.size(); ++l) {
        const auto& pts = lines[l].pts;
        for (std::size_t k = 0; k < pts.size(); ++k) {
            const std::size_t i = offset[l] + k;
            p0[i] = pts[k];
            lineOf[i] = static_cast<int>(l);
            sloc[i] = spacing.at(pts[k]);
            const P2 d = pts[std::min(k + 1, pts.size() - 1)] - pts[k == 0 ? 0 : k - 1];
            const double n = norm(d);
            tang[i] = n > 1e-9 ? d * (1.0 / n) : P2{1.0, 0.0};
        }
    }

    const RegularityWeights w = regularity_weights(regularity);
    QuadraticSystem sys(2 * total);
    using Coef = QuadraticSystem::Coef;
    for (std::size_t l = 0; l < lines.size(); ++l) {
        for (std::size_t k = 0; k < lines[l].pts.size(); ++k) {
            const std::size_t i = offset[l] + k;
            const int xi = static_cast<int>(2 * i);
            const int yi = xi + 1;
            const double s = sloc[i];
            // E_dir : l'arête (i, i+1) garde sa direction d'origine.
            if (k + 1 < lines[l].pts.size()) {
                const std::size_t j = i + 1;
                const P2 e0 = p0[j] - p0[i];
                const double len = norm(e0);
                if (len > 1e-9) {
                    const P2 nb{-e0.y / len, e0.x / len};
                    const double se = 0.5 * (sloc[i] + sloc[j]);
                    const Coef row[4] = {{static_cast<int>(2 * j), nb.x / se},
                                         {static_cast<int>(2 * j + 1), nb.y / se},
                                         {xi, -nb.x / se},
                                         {yi, -nb.y / se}};
                    sys.add(w.direction, row, 4, 0.0);
                }
            }
            // E_str : pas de glissement le long de la ligne.
            const Coef along[2] = {{xi, tang[i].x / s}, {yi, tang[i].y / s}};
            sys.add(w.stretch, along, 2, dot(tang[i], p0[i]) / s);
            // E_anc : rappel faible vers la position tracée.
            const Coef ax[1] = {{xi, 1.0 / s}};
            const Coef ay[1] = {{yi, 1.0 / s}};
            sys.add(w.anchor, ax, 1, p0[i].x / s);
            sys.add(w.anchor, ay, 1, p0[i].y / s);
        }
    }

    // E_den : pour chaque sommet, le plus proche voisin d'une AUTRE ligne de
    // chaque côté (à peu près en face : décalage le long de la ligne < 0,5 s).
    {
        P2 lo = p0[0];
        P2 hi = p0[0];
        for (const P2 p : p0) {
            lo = {std::min(lo.x, p.x), std::min(lo.y, p.y)};
            hi = {std::max(hi.x, p.x), std::max(hi.y, p.y)};
        }
        const double cell = spacing.cell();
        const int nx = static_cast<int>(std::ceil((hi.x - lo.x) / cell)) + 1;
        const int ny = static_cast<int>(std::ceil((hi.y - lo.y) / cell)) + 1;
        const auto cellOf = [&](P2 p, int& cx, int& cy) {
            cx = std::clamp(static_cast<int>(std::floor((p.x - lo.x) / cell)), 0, nx - 1);
            cy = std::clamp(static_cast<int>(std::floor((p.y - lo.y) / cell)), 0, ny - 1);
        };
        std::vector<std::vector<int>> buckets(static_cast<std::size_t>(nx) *
                                              static_cast<std::size_t>(ny));
        for (std::size_t i = 0; i < total; ++i) {
            int cx = 0;
            int cy = 0;
            cellOf(p0[i], cx, cy);
            buckets[static_cast<std::size_t>(cy) * static_cast<std::size_t>(nx) +
                    static_cast<std::size_t>(cx)]
                .push_back(static_cast<int>(i));
        }
        std::vector<std::pair<int, int>> pairs;
        for (std::size_t i = 0; i < total; ++i) {
            const P2 n{-tang[i].y, tang[i].x};
            const double reach = 1.6 * sloc[i];
            int cx = 0;
            int cy = 0;
            cellOf(p0[i], cx, cy);
            const int span = static_cast<int>(std::ceil(reach / cell));
            int bestPos = -1;
            int bestNeg = -1;
            double dPos = reach;
            double dNeg = reach;
            for (int j = std::max(0, cy - span); j <= std::min(ny - 1, cy + span); ++j) {
                for (int k = std::max(0, cx - span); k <= std::min(nx - 1, cx + span); ++k) {
                    for (const int cand :
                         buckets[static_cast<std::size_t>(j) * static_cast<std::size_t>(nx) +
                                 static_cast<std::size_t>(k)]) {
                        if (lineOf[static_cast<std::size_t>(cand)] == lineOf[i]) {
                            continue;
                        }
                        const P2 d = p0[static_cast<std::size_t>(cand)] - p0[i];
                        if (std::abs(dot(d, tang[i])) > 0.5 * sloc[i]) {
                            continue;
                        }
                        const double across = dot(d, n);
                        if (across > 0.0 && across < dPos) {
                            dPos = across;
                            bestPos = cand;
                        } else if (across < 0.0 && -across < dNeg) {
                            dNeg = -across;
                            bestNeg = cand;
                        }
                    }
                }
            }
            for (const int other : {bestPos, bestNeg}) {
                if (other >= 0) {
                    pairs.emplace_back(std::min(static_cast<int>(i), other),
                                       std::max(static_cast<int>(i), other));
                }
            }
        }
        // total-order-ok: valeurs scalaires ou entiers : les egalites sont indiscernables
        std::sort(pairs.begin(), pairs.end());
        pairs.erase(std::unique(pairs.begin(), pairs.end()), pairs.end());
        for (const auto& [a, b] : pairs) {
            const auto ia = static_cast<std::size_t>(a);
            const auto ib = static_cast<std::size_t>(b);
            const P2 mid = (p0[ia] + p0[ib]) * 0.5;
            const P2 f = sector.field.dir(mid);
            const P2 nrm{-f.y, f.x};
            const double d0 = dot(p0[ib] - p0[ia], nrm);
            if (std::abs(d0) < 1e-6) {
                continue;
            }
            const double sgn = d0 > 0.0 ? 1.0 : -1.0;
            const double s = spacing.at(mid);
            const Coef row[4] = {{2 * b, nrm.x / s},
                                 {2 * b + 1, nrm.y / s},
                                 {2 * a, -nrm.x / s},
                                 {2 * a + 1, -nrm.y / s}};
            sys.add(w.density, row, 4, sgn);
        }
    }

    std::vector<double> x(2 * total);
    for (std::size_t i = 0; i < total; ++i) {
        x[2 * i] = p0[i].x;
        x[2 * i + 1] = p0[i].y;
    }
    sys.solve(x, 400, 1e-7);

    // Garde-fous : un sommet ne bouge pas de plus d'un demi-écart, et reste
    // dans la zone de traçage (sinon on revient vers sa position d'origine).
    for (std::size_t l = 0; l < lines.size(); ++l) {
        for (std::size_t k = 0; k < lines[l].pts.size(); ++k) {
            const std::size_t i = offset[l] + k;
            P2 target{x[2 * i], x[2 * i + 1]};
            const P2 move = target - p0[i];
            const double len = norm(move);
            const double cap = 0.5 * sloc[i];
            if (len > cap) {
                target = p0[i] + move * (cap / len);
            }
            if (!sector.trace.inside(target)) {
                P2 in = p0[i];
                P2 out = target;
                for (int it = 0; it < 12; ++it) {
                    const P2 m = (in + out) * 0.5;
                    (sector.trace.inside(m) ? in : out) = m;
                }
                target = in;
            }
            lines[l].pts[k] = target;
        }
    }
}

// HP-ENG-001 : compensation du tirage. Prolonge la première et la dernière pénétration de
// `pull` µm le long de la tangente de bout (corde du premier / dernier point). Borné à 3 mm.
// Compensation de bout d'UNE ligne : la valeur manuelle / Auto résolue, ou, en mode Adaptive, un
// calcul local (longueur d'arc de la ligne, virage cumulé : une ligne très courbe a une corde de
// bout moins représentative, donc moins prolongée).
std::int32_t line_pull_um(const std::vector<P2>& pts,
                          const document::DirectionalFillParams& params) {
    if (params.pull_mode != document::PullMode::Adaptive) {
        return params.pull_compensation.value;
    }
    FillEndContext ctx;
    for (std::size_t i = 1; i < pts.size(); ++i) {
        ctx.row_length_um += norm(pts[i] - pts[i - 1]);
    }
    for (std::size_t i = 1; i + 1 < pts.size(); ++i) {
        const P2 a = pts[i] - pts[i - 1];
        const P2 b = pts[i + 1] - pts[i];
        const double na = norm(a);
        const double nb = norm(b);
        if (na > 0.0 && nb > 0.0) {
            const double cs = std::clamp((a.x * b.x + a.y * b.y) / (na * nb), -1.0, 1.0);
            ctx.turning_rad += std::acos(cs);
        }
    }
    return static_cast<std::int32_t>(std::lround(adaptive_fill_end_pull(ctx, AdaptiveFillModel{})));
}

std::vector<P2> pull_compensated(const std::vector<P2>& pts, std::int32_t pullUm) {
    std::vector<P2> out = pts;
    const double pull = static_cast<double>(std::clamp<std::int32_t>(pullUm, 0, 3'000));
    if (pull <= 0.0 || out.size() < 2) {
        return out;
    }
    const P2 d0 = pts[0] - pts[1];
    const double n0 = norm(d0);
    if (n0 > 0.0) {
        out.front() = pts.front() + d0 * (pull / n0);
    }
    const P2 d1 = pts.back() - pts[pts.size() - 2];
    const double n1 = norm(d1);
    if (n1 > 0.0) {
        out.back() = pts.back() + d1 * (pull / n1);
    }
    return out;
}

// Seuil de chaque rangée d'une grille partagée : rang spatial le long de l'axe du fondu,
// puis suite de Weyl du nombre d'or. Toute fenêtre de rangées voisines répartit ses
// seuils presque uniformément dans [0 ; 1) : une tranche de largeur w y retient ≈ w des
// rangées. Fonction pure des lignes, identiques dans toutes les couches du fondu.
std::vector<double> row_thresholds(const std::vector<Traced>& traced, const SpacingField& field) {
    const double len = std::sqrt(dot(field.axis, field.axis));
    const P2 unit = len > 1.0 ? field.axis * (1.0 / len) : P2{1.0, 0.0};
    std::vector<std::pair<double, std::size_t>> keys;
    keys.reserve(traced.size());
    for (std::size_t li = 0; li < traced.size(); ++li) {
        P2 sum{};
        for (const P2 p : traced[li].pts) {
            sum = sum + p;
        }
        const double n = static_cast<double>(std::max<std::size_t>(1, traced[li].pts.size()));
        keys.push_back({dot(sum * (1.0 / n), unit), li});
    }
    std::sort(keys.begin(), keys.end());
    std::vector<double> result(traced.size(), 0.0);
    constexpr double kGolden = 0.6180339887498949;
    for (std::size_t rank = 0; rank < keys.size(); ++rank) {
        const double v = static_cast<double>(rank) * kGolden;
        result[keys[rank].second] = v - std::floor(v);
    }
    return result;
}

// Morceaux d'une ligne de pénétrations possédés par la couche : un segment appartient à
// la couche dont la tranche contient le seuil de la rangée en son milieu.
void append_owned_runs(const std::vector<P2>& pts, const SpacingField& field, double threshold,
                       std::vector<std::vector<P2>>& out) {
    std::vector<P2> run;
    for (std::size_t k = 1; k < pts.size(); ++k) {
        if (field.owns((pts[k - 1] + pts[k]) * 0.5, threshold)) {
            if (run.empty()) {
                run.push_back(pts[k - 1]);
            }
            run.push_back(pts[k]);
        } else if (!run.empty()) {
            out.push_back(std::move(run));
            run.clear();
        }
    }
    if (run.size() >= 2) {
        out.push_back(std::move(run));
    }
}

// Seuils des lignes d'un secteur sous un MASQUE de rangées (fondu à la frontière,
// docs/studio-fondu-frontiere-spec.md §6) : rang de chaque ligne le long de la normale à la
// direction moyenne des lignes (moyenne sur l'angle doublé, une ligne et son opposée comptent
// pareil), puis suite de Weyl du nombre d'or. Les lignes de courant dépendent de la région :
// deux couches de régions différentes ne partagent pas leurs lignes, le fondu directionnel est
// donc toujours une superposition (couverture ≈ d_A + d_B), jamais une partition exacte.
std::vector<double> masked_line_thresholds(const std::vector<Traced>& traced) {
    double c2 = 0.0;
    double s2 = 0.0;
    for (const Traced& t : traced) {
        if (t.pts.size() < 2) {
            continue;
        }
        const P2 d = t.pts.back() - t.pts.front();
        const double a = std::atan2(d.y, d.x);
        const double len = std::sqrt(dot(d, d));
        c2 += len * std::cos(2.0 * a);
        s2 += len * std::sin(2.0 * a);
    }
    const double mean = 0.5 * std::atan2(s2, c2);
    const P2 normal{-std::sin(mean), std::cos(mean)};
    std::vector<std::pair<double, std::size_t>> keys;
    keys.reserve(traced.size());
    for (std::size_t li = 0; li < traced.size(); ++li) {
        P2 sum{};
        for (const P2 p : traced[li].pts) {
            sum = sum + p;
        }
        const double n = static_cast<double>(std::max<std::size_t>(1, traced[li].pts.size()));
        keys.push_back({dot(sum * (1.0 / n), normal), li});
    }
    // total-order-ok: cle (projection, indice) totale
    std::sort(keys.begin(), keys.end());
    std::vector<double> result(traced.size(), 0.0);
    for (std::size_t rank = 0; rank < keys.size(); ++rank) {
        result[keys[rank].second] = row_threshold(static_cast<std::int64_t>(rank));
    }
    return result;
}

// Morceaux d'une ligne de pénétrations gardés par le masque (décision au milieu de chaque
// intervalle ; pas de partition à garantir, cf. `masked_line_thresholds`).
void append_masked_runs(const std::vector<P2>& pts, const RowMask& mask, double threshold,
                        std::vector<std::vector<P2>>& out) {
    std::vector<P2> run;
    for (std::size_t k = 1; k < pts.size(); ++k) {
        if (mask.keeps(to_um((pts[k - 1] + pts[k]) * 0.5), threshold)) {
            if (run.empty()) {
                run.push_back(pts[k - 1]);
            }
            run.push_back(pts[k]);
        } else if (!run.empty()) {
            if (run.size() >= 2) {
                out.push_back(std::move(run));
            }
            run.clear();
        }
    }
    if (run.size() >= 2) {
        out.push_back(std::move(run));
    }
}

struct SectorLines {
    std::vector<Traced> traced;
    std::vector<std::vector<P2>> stitched; // lignes retenues (≥ 2 pénétrations)
};

std::vector<SectorLines> compute_lines(const geometry::PathSet& region,
                                       const std::vector<Sector>& sectors,
                                       const document::DirectionalFillParams& params,
                                       bool withStitches, const RowMask* mask = nullptr,
                                       double fillSeed = 0.9) {
    std::vector<SectorLines> result;
    const SpacingField spacing = make_spacing_field(params, &region);
    // Grille partagée : mêmes rangées dans toutes les couches, chacune garde sa tranche.
    // Un masque de rangées (fondu à la frontière) remplace la grille partagée.
    const bool partition = mask == nullptr && spacing.sharedRows && spacing.partial();
    StitchPlan plan;
    plan.target = static_cast<double>(params.stitch_length.value);
    plan.stagger = params.stagger;
    plan.intensity = handmade_intensity(params);
    if (params.density_gradient &&
        params.density_gradient->texture == document::DensityTexture::LongShort) {
        // Réutilise la génération déterministe de pénétrations alternées,
        // bornée entre 0,5 et 7 mm : pas de passe de post-traitement des points.
        plan.intensity = std::max(plan.intensity, 0.75);
    }
    plan.seed = params.seed;
    for (std::size_t si = 0; si < sectors.size(); ++si) {
        SectorLines sl;
        StreamlineTracer tracer(sectors[si], spacing, fillSeed);
        sl.traced = tracer.run();
        regularize_lines(sl.traced, sectors[si], spacing, params.spacing_regularity);
        if (withStitches) {
            const auto thresholds = partition ? row_thresholds(sl.traced, spacing)
                                    : mask    ? masked_line_thresholds(sl.traced)
                                              : std::vector<double>{};
            for (std::size_t li = 0; li < sl.traced.size(); ++li) {
                const auto key =
                    static_cast<std::int64_t>(si) * 1'000'000 + static_cast<std::int64_t>(li);
                auto pts = place_stitches(sl.traced[li], plan, key, sectors[si].trace);
                if (pts.size() < 2) {
                    continue;
                }
                if (partition) {
                    append_owned_runs(pts, spacing, thresholds[li], sl.stitched);
                } else if (mask != nullptr) {
                    append_masked_runs(pts, *mask, thresholds[li], sl.stitched);
                } else {
                    sl.stitched.push_back(std::move(pts));
                }
            }
        }
        result.push_back(std::move(sl));
    }
    return result;
}

} // namespace

double shape_density_curve(document::DensityCurve curve, double t) {
    return SpacingField::shaped(curve, std::isfinite(t) ? std::clamp(t, 0.0, 1.0) : 0.0);
}

bool density_mask_is_sparse(const document::DensityGradient& gradient) {
    if (gradient.slice_grid && gradient.slice_grid->valid() && gradient.slice_grid->channels == 2) {
        if (!gradient.shared_rows) {
            return true; // densité variable : la couche peut s'éteindre localement
        }
        const auto& v = gradient.slice_grid->values;
        for (std::size_t i = 0; i + 1 < v.size(); i += 2) {
            if (v[i] != 0 || v[i + 1] != 255) {
                return true;
            }
        }
        return false;
    }
    if (gradient.density_stops.empty()) {
        return false;
    }
    if (!gradient.shared_rows) {
        return true;
    }
    return std::any_of(
        gradient.density_stops.begin(), gradient.density_stops.end(),
        [](const auto& stop) { return stop.lower > 1e-9 || stop.weight < 1.0 - 1e-9; });
}

std::vector<DirectionalStreamline>
trace_directional_streamlines(const geometry::PathSet& region,
                              const document::DirectionalFillParams& params) {
    std::vector<DirectionalStreamline> out;
    const auto sectors = build_sectors(region, params);
    const auto lines = compute_lines(region, sectors, params, false);
    for (std::size_t si = 0; si < lines.size(); ++si) {
        for (const auto& t : lines[si].traced) {
            DirectionalStreamline s;
            s.sector = si;
            s.points.reserve(t.pts.size());
            for (const P2 p : t.pts) {
                s.points.push_back(to_um(p));
            }
            out.push_back(std::move(s));
        }
    }
    return out;
}

std::vector<std::vector<Vec2um>>
directional_stitch_lines(const geometry::PathSet& region,
                         const document::DirectionalFillParams& params) {
    std::vector<std::vector<Vec2um>> out;
    const auto sectors = build_sectors(region, params);
    for (const auto& sl : compute_lines(region, sectors, params, true)) {
        for (const auto& line : sl.stitched) {
            std::vector<Vec2um> um;
            um.reserve(line.size());
            for (const P2 p : pull_compensated(line, line_pull_um(line, params))) {
                um.push_back(to_um(p));
            }
            out.push_back(std::move(um));
        }
    }
    return out;
}

std::vector<FillStitch> fill_directional(const geometry::PathSet& region,
                                         const document::DirectionalFillParams& params) {
    return fill_directional(region, params, nullptr);
}

namespace {
// Raccords courts autorisés sous un masque de rangées (fondu), en µm.
constexpr double kMaskedLinkUm = 2'400.0;
constexpr double kFieldLinkUm = 2'000.0;
std::vector<FillStitch> fill_directional_sectors(const geometry::PathSet& region,
                                                 const document::DirectionalFillParams& params,
                                                 const RowMask* mask,
                                                 const std::vector<Sector>& sectors,
                                                 double maskedLinkUm, double fillSeed = 0.9);
} // namespace

std::vector<FillStitch> fill_directional(const geometry::PathSet& region,
                                         const document::DirectionalFillParams& params,
                                         const RowMask* mask) {
    return fill_directional_sectors(region, params, mask, build_sectors(region, params),
                                    kMaskedLinkUm);
}

std::vector<FillStitch> fill_directional_field(const geometry::PathSet& region,
                                               const document::DirectionalFillParams& params,
                                               const DirectionalAngleField& angle_at,
                                               const RowMask* mask, double fill_seed) {
    // Guides, ruptures, dégradé, bord et aspect fait main sans objet sous un champ imposé.
    auto clean = params;
    clean.guides.clear();
    clean.break_lines.clear();
    clean.density_gradient.reset();
    clean.edge_weight = 0.0;
    clean.handmade = false;
    // Rangées courbes d'une bande de fondu : lignes souvent courtes, extrémités espacées le long
    // des bords ; au-delà de 2 mm, une liaison serait un long point visible (saut à la place).
    return fill_directional_sectors(
        region, clean, mask, build_field_sectors(region, clean, angle_at), kFieldLinkUm,
        std::clamp(std::isfinite(fill_seed) ? fill_seed : 0.9, 0.5, 0.9));
}

namespace {
std::vector<FillStitch> fill_directional_sectors(const geometry::PathSet& region,
                                                 const document::DirectionalFillParams& params,
                                                 const RowMask* mask,
                                                 const std::vector<Sector>& sectors,
                                                 double maskedLinkUm, double fillSeed) {
    std::vector<FillStitch> out;
    if (sectors.empty()) {
        return out;
    }
    const auto lines = compute_lines(region, sectors, params, true, mask, fillSeed);
    const double spacing = clamp_spacing(params);
    const double L =
        std::clamp(static_cast<double>(params.stitch_length.value), kMinTarget, kMaxTarget);
    // Liaison cousue « normale » (comme la liaison de rangée du tatami) si
    // courte et intérieure ; trajet caché jusqu'au plafond du tatami ; au-delà,
    // saut.
    // L'écart est local sous un dégradé de densité : une liaison cousue de
    // 4 × l'écart MAXIMAL traverserait la zone dense (long fil parasite).
    const SpacingField field = make_spacing_field(params, &region);
    const auto& gradient = params.density_gradient;
    const bool masked = mask != nullptr || (gradient && density_mask_is_sparse(*gradient));
    // Poids de présence du fil : masque de rangées s'il y en a un, sinon dégradé de densité.
    const auto presence = [&](P2 p) {
        return mask != nullptr ? mask->coverage(to_um(p)) : field.densityWeight(p);
    };
    // Dans un fondu N-aire, un fil devient rare hors de sa zone. Le rayon
    // de semis peut être 4 mm à ces endroits, mais ce n'est PAS une permission
    // de coudre un long fil diagonal entre deux lignes isolées.
    // Raccords courts (~2,4 mm) autorises uniquement DANS la zone ou le fil
    // contribue deja au camaieu. La limite est independante de l'espacement
    // local, qui peut devenir enorme au bord d'une couleur.
    // (2,4 mm ; plafond plus court pour un champ imposé, cf. `fill_directional_field`.)
    const auto sewLimit = [&](P2 p) {
        return masked ? maskedLinkUm : std::max(4.0 * field.at(p), 1'500.0);
    };
    const auto underpathLimit = [&](P2 p) {
        return masked ? 0.0 : std::max(6.0 * field.at(p), 8'000.0);
    };

    const auto polys = region_polys(region);
    const RegionIndex whole(polys, std::clamp(spacing, 250.0, 1'000.0));
    // Un segment qui traverse une couleur absente n'est pas un "chemin
    // caché" : lever le fil. Vérification directe et locale, 3 poids
    // scalaires au plus, sans géométrie/caches supplémentaires.
    const auto linkInside = [&](P2 a, P2 b) {
        if (masked) {
            if (dist2(a, b) > maskedLinkUm * maskedLinkUm) {
                return false;
            }
            if (!whole.segment_inside(a, b)) {
                return false;
            }
            // Un raccord oblique ne doit pas traverser le creux d'un fondu,
            // meme si ses deux extremites sont denses. Les evaluations ne
            // concernent que les courts candidats dans la grille de voisinage.
            const P2 step = b - a;
            for (const double t : {0.0, 0.25, 0.5, 0.75, 1.0}) {
                if (presence(a + step * t) < 0.2) {
                    return false;
                }
            }
            return true;
        }
        return dist(a, b) <= 3.0 * kMinStitch || whole.segment_inside(a, b);
    };

    // Trajet caché d'un fondu à parts image : un fil rare ne coud que des bouts de rangées
    // épars ; plutôt que couper entre deux bouts, il voyage en point courant SOUS les zones
    // que les couches suivantes couvriront densément (part restante ≥ kHiddenCover sur tout
    // le trajet, échantillonné tous les ~0,8 mm), dans la forme, sur au plus kHiddenTravelUm.
    // La dernière couche (rien par-dessus) n'en profite jamais.
    // 0,75 : mesuré sur Le Téméraire (0,9 / 0,75 / 0,6 / 0,45 -> 402 / 319 / 302 / 284
    // coupes contre 433) ; sous 0,75 le trajet affleure davantage entre les rangées du
    // dessus, surtout si le fil caché contraste avec elles.
    constexpr double kHiddenCover = 0.75;
    constexpr double kHiddenTravelUm = 12'000.0;
    const bool hiddenUnderLater = masked && field.sliceGrid != nullptr;
    const auto hiddenTravel = [&](P2 a, P2 b) {
        if (!hiddenUnderLater) {
            return false;
        }
        const double d = dist(a, b);
        if (d > kHiddenTravelUm || !whole.segment_inside(a, b)) {
            return false;
        }
        // Une rangée s'arrête là où la part du fil croise son seuil : autour des deux bouts,
        // la couverture des seules couches suivantes vaut 1 - seuil (souvent ~0,5). Sur le
        // premier et le dernier millimètre, les rangées de la couche elle-même comptent donc
        // aussi ; au-delà, seules les couches suivantes cachent le trajet.
        constexpr double kEndZoneUm = 1'000.0;
        const int samples = std::max(2, static_cast<int>(std::ceil(d / 400.0)));
        const P2 step = b - a;
        for (int s = 0; s <= samples; ++s) {
            const double t = static_cast<double>(s) / samples;
            const P2 p = a + step * t;
            const bool nearEnd = std::min(t, 1.0 - t) * d < kEndZoneUm;
            const double cover = nearEnd ? field.coveredFromHere(p) : field.coveredAfter(p);
            if (cover < kHiddenCover) {
                return false;
            }
        }
        return true;
    };

    // Autoroute d'underpath : contour extérieur rentré (comme le tatami).
    std::vector<P2> highway;
    if (params.hidden_underpath && !masked) {
        if (auto r = geometry::inset_path_set(geometry::PathSet{region.outer, {}},
                                              params.underlay_inset);
            r && !r->empty() && r->front().outer.nodes.size() >= 3) {
            highway = flatten_closed(r->front().outer);
        }
    }
    const auto routeHighway = [&](P2 a, P2 b) -> std::vector<P2> {
        const int H = static_cast<int>(highway.size());
        if (H < 3) {
            return {};
        }
        const auto nearest = [&](P2 p) {
            int bi = 0;
            double bd = std::numeric_limits<double>::max();
            for (int i = 0; i < H; ++i) {
                const double d = dist2(p, highway[static_cast<std::size_t>(i)]);
                if (d < bd) {
                    bd = d;
                    bi = i;
                }
            }
            return bi;
        };
        const int ia = nearest(a);
        const int ib = nearest(b);
        std::vector<P2> bestPath;
        double bestLen = underpathLimit(b);
        for (const bool fwd : {true, false}) {
            std::vector<P2> v{a};
            int i = ia;
            for (int guard = 0; guard <= H; ++guard) {
                v.push_back(highway[static_cast<std::size_t>(i)]);
                if (i == ib) {
                    break;
                }
                i = fwd ? (i + 1) % H : (i - 1 + H) % H;
            }
            v.push_back(b);
            double len = 0.0;
            bool ok = true;
            for (std::size_t k = 1; k < v.size(); ++k) {
                len += dist(v[k - 1], v[k]);
                if (len > bestLen || !whole.segment_inside(v[k - 1], v[k])) {
                    ok = false;
                    break;
                }
            }
            if (ok && len <= bestLen) {
                bestLen = len;
                bestPath = std::move(v);
            }
        }
        return bestPath;
    };
    const auto emitTravel = [&](const std::vector<P2>& path) {
        for (std::size_t k = 1; k < path.size(); ++k) {
            const double d = dist(path[k - 1], path[k]);
            const int steps = std::max(1, static_cast<int>(std::ceil(d / L)));
            const bool lastSeg = k + 1 == path.size();
            for (int t = 1; t <= steps; ++t) {
                if (lastSeg && t == steps) {
                    break; // le dernier point est la pénétration d'arrivée
                }
                const P2 ip =
                    path[k - 1] + (path[k] - path[k - 1]) * (static_cast<double>(t) / steps);
                out.push_back({to_um(ip), false, true});
            }
        }
    };

    // Ordre : glouton sur les extrémités les plus proches. Chaque secteur est
    // parcouru d'un seul tenant ; on passe au secteur dont une extrémité est
    // la plus proche de la position courante. Départ : l'extrémité la plus
    // basse (puis la plus à gauche) de toute la région.
    std::vector<char> sectorDone(lines.size(), 0);
    bool hasCur = false;
    P2 cur{};
    const auto endpointKey = [](P2 p) { return std::pair(p.y, p.x); };
    for (std::size_t done = 0; done < lines.size(); ++done) {
        std::size_t next = lines.size();
        double bestD = std::numeric_limits<double>::max();
        std::pair<double, double> bestKey{std::numeric_limits<double>::max(), 0.0};
        for (std::size_t si = 0; si < lines.size(); ++si) {
            if (sectorDone[si]) {
                continue;
            }
            for (const auto& l : lines[si].stitched) {
                for (const P2 e : {l.front(), l.back()}) {
                    if (hasCur) {
                        const double d = dist2(cur, e);
                        if (d < bestD) {
                            bestD = d;
                            next = si;
                        }
                    } else if (endpointKey(e) < bestKey) {
                        bestKey = endpointKey(e);
                        next = si;
                    }
                }
            }
        }
        if (next == lines.size()) {
            break; // secteurs restants sans ligne
        }
        sectorDone[next] = 1;
        const auto& stitched = lines[next].stitched;
        const std::size_t n = stitched.size();
        // Voisinage : deux lignes sont voisines si une extrémité de l'une est
        // à portée de liaison cousue d'une extrémité de l'autre.
        std::vector<std::vector<std::size_t>> neighbors(n);
        if (masked && n >= 32) {
            // Une couche du fondu contient surtout des lignes rares et
            // disjointes. La double boucle O(n²) compare alors des milliers
            // d'extremites distantes. Trier seulement les abscisses des
            // extremites donne O(n log n + voisins locaux), sans grille
            // persistante ni cache partage entre couleurs.
            using Endpoint = std::pair<double, std::size_t>;
            std::vector<Endpoint> ends;
            ends.reserve(2 * n);
            for (std::size_t li = 0; li < n; ++li) {
                ends.push_back({stitched[li].front().x, li});
                ends.push_back({stitched[li].back().x, li});
            }
            std::stable_sort(ends.begin(), ends.end());
            std::vector<std::size_t> candidates;
            for (std::size_t a = 0; a < n; ++a) {
                candidates.clear();
                for (const P2 ea : {stitched[a].front(), stitched[a].back()}) {
                    const Endpoint lower{ea.x - maskedLinkUm, 0};
                    auto it = std::lower_bound(ends.begin(), ends.end(), lower);
                    while (it != ends.end() && it->first <= ea.x + maskedLinkUm) {
                        if (it->second > a) {
                            candidates.push_back(it->second);
                        }
                        ++it;
                    }
                }
                std::stable_sort(candidates.begin(), candidates.end());
                const auto uniqueEnd = std::unique(candidates.begin(), candidates.end());
                candidates.erase(uniqueEnd, candidates.end());
                for (const std::size_t b : candidates) {
                    bool close = false;
                    for (const P2 ea : {stitched[a].front(), stitched[a].back()}) {
                        for (const P2 eb : {stitched[b].front(), stitched[b].back()}) {
                            close = close || linkInside(ea, eb);
                        }
                    }
                    if (close) {
                        neighbors[a].push_back(b);
                        neighbors[b].push_back(a);
                    }
                }
            }
        } else {
            for (std::size_t a = 0; a < n; ++a) {
                for (std::size_t b = a + 1; b < n; ++b) {
                    bool close = false;
                    for (const P2 ea : {stitched[a].front(), stitched[a].back()}) {
                        for (const P2 eb : {stitched[b].front(), stitched[b].back()}) {
                            const double sew = sewLimit(ea);
                            close = close || dist2(ea, eb) <= sew * sew;
                        }
                    }
                    if (close) {
                        neighbors[a].push_back(b);
                        neighbors[b].push_back(a);
                    }
                }
            }
        }
        std::vector<char> visited(n, 0);
        const auto freeDegree = [&](std::size_t li) {
            return std::count_if(neighbors[li].begin(), neighbors[li].end(),
                                 [&](std::size_t o) { return visited[o] == 0; });
        };
        for (std::size_t count = 0; count < n; ++count) {
            // Ligne suivante. Parmi les liaisons COUSABLES (courtes et
            // intérieures), règle de Warnsdorff : d'abord la ligne qui a le
            // moins de voisines libres — une ligne courte coincée entre deux
            // autres est cousue au passage au lieu de rester orpheline (et
            // d'imposer un long saut à la fin). Sinon, extrémité la plus
            // proche. Égalités départagées par distance puis index.
            std::size_t best = n;
            bool bestReversed = false;
            int bestReach = 0;
            std::ptrdiff_t bestDegree = 0;
            double bd = std::numeric_limits<double>::max();
            std::pair<double, double> bk{std::numeric_limits<double>::max(), 0.0};
            for (std::size_t li = 0; li < n; ++li) {
                if (visited[li]) {
                    continue;
                }
                const auto& l = stitched[li];
                for (const bool rev : {false, true}) {
                    const P2 e = rev ? l.back() : l.front();
                    if (!hasCur) {
                        // Tout premier départ : une ligne EXTRÊME du faisceau
                        // (le moins de voisines), jamais une ligne du milieu
                        // qui couperait le parcours en deux moitiés.
                        const auto degree = static_cast<std::ptrdiff_t>(neighbors[li].size());
                        if (best == n || degree < bestDegree ||
                            (degree == bestDegree && endpointKey(e) < bk)) {
                            bk = endpointKey(e);
                            best = li;
                            bestReversed = rev;
                            bestDegree = degree;
                        }
                        continue;
                    }
                    const double d = dist2(cur, e);
                    const double sew = sewLimit(e);
                    const bool sewable = d <= sew * sew && linkInside(cur, e);
                    // Une extrémité proche derrière un trou peut imposer un saut.
                    // Si aucune ligne n'est directement cousable, favoriser un
                    // trajet intérieur réalisable avec le même plafond qu'à l'émission.
                    // Ne tester que les candidats capables de battre le meilleur.
                    int reach = sewable ? 2 : 0;
                    if (!sewable && bestReach < 2 && (bestReach == 0 || d < bd)) {
                        if (hiddenUnderLater && d <= kHiddenTravelUm * kHiddenTravelUm &&
                            hiddenTravel(cur, e)) {
                            reach = 1;
                        } else if (params.hidden_underpath && !masked) {
                            const double cap = underpathLimit(e);
                            if (d <= cap * cap && whole.segment_inside(cur, e)) {
                                reach = 1;
                            }
                        }
                    }
                    const std::ptrdiff_t degree = sewable ? freeDegree(li) : 0;
                    bool better = false;
                    if (reach != bestReach) {
                        better = reach > bestReach;
                    } else if (sewable && degree != bestDegree) {
                        better = degree < bestDegree;
                    } else {
                        better = d < bd;
                    }
                    if (best == n || better) {
                        best = li;
                        bestReversed = rev;
                        bestReach = reach;
                        bestDegree = degree;
                        bd = d;
                    }
                }
            }
            visited[best] = 1;
            std::vector<P2> pts = stitched[best];
            if (bestReversed) {
                std::reverse(pts.begin(), pts.end());
            }
            // Les liaisons se décident sur les pénétrations d'origine (dans la région) ; seule la
            // position émise des extrémités est prolongée (compensation du tirage).
            const std::vector<P2> emitted = pull_compensated(pts, line_pull_um(pts, params));
            for (std::size_t k = 0; k < pts.size(); ++k) {
                const P2 rp = pts[k];
                bool jump = false;
                if (k == 0) {
                    if (!hasCur) {
                        jump = true;
                    } else {
                        const double d = dist(cur, rp);
                        const bool direct = linkInside(cur, rp);
                        if (d < 1.0) {
                            continue; // même position : rien à émettre
                        }
                        if (!(direct && d <= sewLimit(rp))) {
                            jump = true;
                            if (params.hidden_underpath && !masked) {
                                if (direct && d <= underpathLimit(rp)) {
                                    emitTravel({cur, rp});
                                    jump = false;
                                } else if (auto route = routeHighway(cur, rp); !route.empty()) {
                                    emitTravel(route);
                                    jump = false;
                                }
                            } else if (hiddenTravel(cur, rp)) {
                                emitTravel({cur, rp});
                                jump = false;
                            }
                        }
                    }
                }
                out.push_back({to_um(emitted[k]), jump, false});
                cur = rp;
                hasCur = true;
            }
        }
    }
    // Fondu clairsemé : les lignes d'un même secteur peuvent changer de sens,
    // mais pas les fils ni les secteurs. Garder les sauts entre îlots, sans
    // créer de piqûre dans un masque vide. Ne pas déplacer les ponts cachés.
    if (masked && lines.size() == 1 && !hiddenUnderLater &&
        std::none_of(out.begin(), out.end(), [](const FillStitch& p) { return p.travel; }) &&
        std::count_if(out.begin(), out.end(), [](const FillStitch& p) { return p.jump; }) >= 3) {
        std::vector<std::vector<Vec2um>> strokes;
        for (const auto& p : out) {
            if (p.jump || strokes.empty()) {
                strokes.emplace_back();
            }
            strokes.back().push_back(p.pos);
        }
        detail::shorten_jumps(strokes, 8U);
        out.clear();
        for (const auto& stroke : strokes) {
            for (std::size_t k = 0; k < stroke.size(); ++k) {
                out.push_back({stroke[k], k == 0, false});
            }
        }
    }
    return out;
}
} // namespace

std::vector<std::vector<Vec2um>>
directional_underlay(const geometry::PathSet& region,
                     const document::DirectionalFillParams& params) {
    if (!params.underlay_edge && !params.underlay_parallel && !params.underlay_zigzag) {
        return {};
    }
    document::TatamiParams tp;
    tp.row_spacing = params.row_spacing;
    tp.stitch_length = Micrometers{static_cast<std::int32_t>(std::lround(
        std::clamp(static_cast<double>(params.stitch_length.value), kMinTarget, kMaxTarget)))};
    tp.inset = Micrometers{0};
    tp.underlay_edge = params.underlay_edge;
    tp.underlay_parallel = params.underlay_parallel;
    tp.underlay_inset = params.underlay_inset;
    tp.underlay_spacing = params.underlay_spacing;
    tp.underlay_zigzag = params.underlay_zigzag;
    // Direction MOYENNE du champ (moyenne des vecteurs doublés sur une grille
    // intérieure) : `tatami_underlay` pose ses rangées à +90° de cet angle.
    if (params.underlay_parallel || params.underlay_zigzag) {
        const auto sectors = build_sectors(region, params);
        P2 acc{0.0, 0.0};
        const double step = std::max(1'000.0, clamp_spacing(params));
        for (const auto& s : sectors) {
            P2 lo;
            P2 hi;
            bounds(s.polys, lo, hi);
            for (double y = lo.y + step / 2.0; y < hi.y; y += step) {
                for (double x = lo.x + step / 2.0; x < hi.x; x += step) {
                    if (s.own.inside({x, y})) {
                        acc = acc + s.field.doubled_at({x, y});
                    }
                }
            }
        }
        tp.angle = Angle{norm(acc) > 1e-9 ? 0.5 * std::atan2(acc.y, acc.x) : 0.0};
    }
    return tatami_underlay(region, tp);
}

std::vector<std::optional<Angle>>
directional_field_at(const geometry::PathSet& region, const document::DirectionalFillParams& params,
                     const std::vector<Vec2um>& points) {
    std::vector<std::optional<Angle>> out;
    out.reserve(points.size());
    const auto sectors = build_sectors(region, params);
    for (const Vec2um v : points) {
        const P2 p = to_p2(v);
        std::optional<Angle> a;
        for (const auto& s : sectors) {
            if (s.own.inside(p)) {
                double r = std::fmod(s.field.angle(p), kPi);
                if (r < 0.0) {
                    r += kPi;
                }
                a = Angle{r};
                break;
            }
        }
        out.push_back(a);
    }
    return out;
}

std::vector<DirectionTick> directional_field_preview(const geometry::PathSet& region,
                                                     const document::DirectionalFillParams& params,
                                                     Micrometers step) {
    std::vector<DirectionTick> out;
    const double g = static_cast<double>(std::max<std::int32_t>(200, step.value));
    const auto sectors = build_sectors(region, params);
    for (const auto& s : sectors) {
        P2 lo;
        P2 hi;
        bounds(s.polys, lo, hi);
        // Grille alignée sur des multiples de `step` : l'aperçu ne « glisse »
        // pas quand la forme change légèrement.
        for (double y = std::ceil(lo.y / g) * g; y < hi.y; y += g) {
            for (double x = std::ceil(lo.x / g) * g; x < hi.x; x += g) {
                const P2 p{x, y};
                if (!s.own.inside(p)) {
                    continue;
                }
                double r = std::fmod(s.field.angle(p), kPi);
                if (r < 0.0) {
                    r += kPi;
                }
                out.push_back({to_um(p), Angle{r}});
            }
        }
    }
    return out;
}

std::optional<document::DensityGradient>
density_gradient_across(const std::vector<geometry::PathSet>& shape, Angle direction,
                        Micrometers spacing_from, Micrometers spacing_to) {
    const P2 dir{std::cos(direction.radians), std::sin(direction.radians)};
    bool any = false;
    P2 lo;
    P2 hi;
    double tmin = 0.0;
    double tmax = 0.0;
    for (const auto& set : shape) {
        for (const auto& node : set.outer.nodes) {
            const P2 p = to_p2(node.pos);
            const double t = dot(p, dir);
            if (!any) {
                lo = hi = p;
                tmin = tmax = t;
                any = true;
                continue;
            }
            lo = {std::min(lo.x, p.x), std::min(lo.y, p.y)};
            hi = {std::max(hi.x, p.x), std::max(hi.y, p.y)};
            tmin = std::min(tmin, t);
            tmax = std::max(tmax, t);
        }
    }
    if (!any || tmax - tmin < 1.0) {
        return std::nullopt;
    }
    const P2 center{(lo.x + hi.x) / 2.0, (lo.y + hi.y) / 2.0};
    const double tc = dot(center, dir);
    document::DensityGradient g;
    g.from = to_um(center + dir * (tmin - tc));
    g.to = to_um(center + dir * (tmax - tc));
    g.spacing_from = spacing_from;
    g.spacing_to = spacing_to;
    return g;
}

std::optional<document::DensityGradient>
density_gradient_between(const std::vector<geometry::PathSet>& zone_a,
                         const std::vector<geometry::PathSet>& zone_b, Micrometers spacing_a,
                         Micrometers spacing_b) {
    const auto center = [](const std::vector<geometry::PathSet>& zone) -> std::optional<P2> {
        bool any = false;
        P2 lo;
        P2 hi;
        for (const auto& set : zone) {
            for (const auto& node : set.outer.nodes) {
                const P2 p = to_p2(node.pos);
                lo = any ? P2{std::min(lo.x, p.x), std::min(lo.y, p.y)} : p;
                hi = any ? P2{std::max(hi.x, p.x), std::max(hi.y, p.y)} : p;
                any = true;
            }
        }
        if (!any) {
            return std::nullopt;
        }
        return (lo + hi) * 0.5;
    };
    const auto ca = center(zone_a);
    const auto cb = center(zone_b);
    if (!ca || !cb) {
        return std::nullopt;
    }
    const P2 d = *cb - *ca;
    if (norm(d) < 1.0) {
        return std::nullopt;
    }
    std::vector<geometry::PathSet> both = zone_a;
    both.insert(both.end(), zone_b.begin(), zone_b.end());
    return density_gradient_across(both, Angle{std::atan2(d.y, d.x)}, spacing_a, spacing_b);
}

std::optional<document::DensityGradient>
narrow_gradient_zone(const document::DensityGradient& gradient, double start, double end) {
    if (!std::isfinite(start) || !std::isfinite(end) || start < 0.0 || end > 1.0 || start >= end) {
        return std::nullopt;
    }
    const P2 from = to_p2(gradient.from);
    const P2 axis = to_p2(gradient.to) - from;
    auto narrowed = gradient;
    narrowed.from = to_um(from + axis * start);
    narrowed.to = to_um(from + axis * end);
    return narrowed;
}

void align_guides_across_density_gradient(document::DirectionalFillParams& params,
                                          const std::vector<geometry::PathSet>& shape) {
    if (!params.density_gradient) {
        return;
    }
    const P2 axis = to_p2(params.density_gradient->to) - to_p2(params.density_gradient->from);
    const double axisLen = norm(axis);
    if (axisLen < 1.0 ||
        params.density_gradient->spacing_from == params.density_gradient->spacing_to) {
        return;
    }
    const P2 dir{-axis.y / axisLen, axis.x / axisLen}; // perpendiculaire à l'axe

    bool any = false;
    P2 lo;
    P2 hi;
    std::vector<P2> nodes;
    for (const auto& set : shape) {
        for (const auto& n : set.outer.nodes) {
            const P2 p = to_p2(n.pos);
            nodes.push_back(p);
            lo = any ? P2{std::min(lo.x, p.x), std::min(lo.y, p.y)} : p;
            hi = any ? P2{std::max(hi.x, p.x), std::max(hi.y, p.y)} : p;
            any = true;
        }
    }
    if (!any) {
        return;
    }
    const P2 c = (lo + hi) * 0.5;
    double pmin = 0.0;
    double pmax = 0.0;
    for (const P2 p : nodes) {
        const double t = dot(p - c, dir);
        pmin = std::min(pmin, t);
        pmax = std::max(pmax, t);
    }
    if (pmax - pmin < 1'000.0) {
        return;
    }
    geometry::Path guide;
    guide.closed = false;
    guide.nodes = {{to_um(c + dir * (0.8 * pmin)), geometry::NodeType::Corner, {}, {}},
                   {to_um(c + dir * (0.8 * pmax)), geometry::NodeType::Corner, {}, {}}};
    params.guides.clear();
    params.guides.push_back(std::move(guide));
}

document::DirectionalFillParams directional_from_tatami(const document::TatamiParams& tatami,
                                                        const std::vector<geometry::PathSet>& shape,
                                                        std::uint32_t seed) {
    document::DirectionalFillParams d;
    d.row_spacing = tatami.row_spacing;
    d.stitch_length = Micrometers{static_cast<std::int32_t>(std::lround(
        std::clamp(static_cast<double>(tatami.stitch_length.value), kMinTarget, kMaxTarget)))};
    d.inset = tatami.inset;
    d.stagger = tatami.stagger;
    d.underlay_edge = tatami.underlay_edge;
    d.underlay_parallel = tatami.underlay_parallel;
    d.underlay_inset = tatami.underlay_inset;
    d.underlay_spacing = tatami.underlay_spacing;
    d.hidden_underpath = tatami.hidden_underpath;
    d.pull_compensation = tatami.pull_compensation;
    d.underlay_mode = tatami.underlay_mode;
    d.underlay_zigzag = tatami.underlay_zigzag;
    d.seed = seed;

    std::vector<P2> nodes;
    for (const auto& set : shape) {
        for (const auto& n : set.outer.nodes) {
            nodes.push_back(to_p2(n.pos));
        }
    }
    if (nodes.empty()) {
        return d;
    }
    P2 lo = nodes.front();
    P2 hi = nodes.front();
    for (const P2 p : nodes) {
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y)};
    }
    const P2 c = (lo + hi) * 0.5;
    const P2 dir = from_angle(tatami.angle.radians);
    double pmin = 0.0;
    double pmax = 0.0;
    for (const P2 p : nodes) {
        const double t = dot(p - c, dir);
        pmin = std::min(pmin, t);
        pmax = std::max(pmax, t);
    }
    if (pmax - pmin < 1'000.0) {
        return d; // forme dégénérée : repli sur l'axe principal
    }
    geometry::Path guide;
    guide.closed = false;
    guide.nodes = {{to_um(c + dir * (0.8 * pmin)), geometry::NodeType::Corner, {}, {}},
                   {to_um(c + dir * (0.8 * pmax)), geometry::NodeType::Corner, {}, {}}};
    d.guides.push_back(std::move(guide));
    return d;
}

std::vector<geometry::Path> directional_guides_from_region(const geometry::PathSet& region,
                                                           const DirectionalGuideOptions& options) {
    std::vector<geometry::Path> out;

    auto_satin::AutoSatinParameters params;
    auto analysis = auto_satin::analyze_region(region, params);
    if (!analysis) {
        return out;
    }

    const auto& graph = analysis->debug.graph;
    if (graph.edges.empty()) {
        return out;
    }

    std::vector<std::vector<std::size_t>> incident(graph.nodes.size());
    for (std::size_t i = 0; i < graph.edges.size(); ++i) {
        const auto& edge = graph.edges[i];
        if (edge.from < incident.size()) {
            incident[edge.from].push_back(i);
        }
        if (edge.to < incident.size()) {
            incident[edge.to].push_back(i);
        }
    }

    const auto orientedEdge = [](const auto& edge, std::uint32_t from) {
        std::vector<Vec2um> pts = edge.centerline;
        if (from == edge.to) {
            std::reverse(pts.begin(), pts.end());
        }
        return pts;
    };
    const auto otherNode = [](const auto& edge, std::uint32_t from) {
        return from == edge.from ? edge.to : edge.from;
    };
    const auto pointKey = [](Vec2um p) { return std::pair(p.x.value, p.y.value); };
    const auto pathKey = [&](const std::vector<Vec2um>& pts) {
        if (pts.empty()) {
            return std::pair(std::pair(0, 0), std::pair(0, 0));
        }
        const auto a = pointKey(pts.front());
        const auto b = pointKey(pts.back());
        return std::make_pair(std::min(a, b), std::max(a, b));
    };
    const auto pathLength = [](const std::vector<Vec2um>& pts) {
        double len = 0.0;
        for (std::size_t i = 1; i < pts.size(); ++i) {
            len += length_um(pts[i] - pts[i - 1]);
        }
        return len;
    };

    std::vector<Vec2um> best;
    double bestLen = -1.0;
    std::vector<char> used(graph.edges.size(), 0);
    std::vector<char> bestUsed(graph.edges.size(), 0);
    std::vector<Vec2um> current;

    const auto consider = [&] {
        const double len = pathLength(current);
        if (current.size() >= 2 && (len > bestLen + 1e-6 || (std::abs(len - bestLen) <= 1e-6 &&
                                                             pathKey(current) < pathKey(best)))) {
            bestLen = len;
            best = current;
            bestUsed = used;
        }
    };

    const auto dfs = [&](auto&& self, std::uint32_t node) -> void {
        bool extended = false;
        for (const std::size_t edgeIndex : incident[node]) {
            if (used[edgeIndex]) {
                continue;
            }
            const auto& edge = graph.edges[edgeIndex];
            auto pts = orientedEdge(edge, node);
            if (pts.size() < 2) {
                continue;
            }
            used[edgeIndex] = 1;
            const std::size_t oldSize = current.size();
            if (current.empty()) {
                current = pts;
            } else {
                current.insert(current.end(), pts.begin() + 1, pts.end());
            }
            extended = true;
            self(self, otherNode(edge, node));
            current.resize(oldSize);
            used[edgeIndex] = 0;
        }
        if (!extended) {
            consider();
        }
    };

    std::vector<std::uint32_t> starts;
    for (std::size_t i = 0; i < incident.size(); ++i) {
        if (incident[i].size() != 2) {
            starts.push_back(static_cast<std::uint32_t>(i));
        }
    }
    if (starts.empty() || graph.edges.size() > 64) {
        const auto* longest = &graph.edges.front();
        for (const auto& edge : graph.edges) {
            if (edge.length_um > longest->length_um ||
                (edge.length_um == longest->length_um && edge.id < longest->id)) {
                longest = &edge;
            }
        }
        best = longest->centerline;
        bestLen = pathLength(best);
        bestUsed[static_cast<std::size_t>(longest - graph.edges.data())] = 1;
    } else {
        for (const std::uint32_t node : starts) {
            current.clear();
            dfs(dfs, node);
        }
    }

    const double minLen =
        static_cast<double>(std::max<std::int32_t>(0, options.min_path_length.value));
    if (best.size() < 2 || bestLen < minLen) {
        return out;
    }

    const double spacing =
        static_cast<double>(std::max<std::int32_t>(500, options.node_spacing.value));
    // Polyligne du squelette -> guide ouvert rééchantillonné tous les `spacing`.
    const auto makeGuide = [&](std::vector<Vec2um> pts) -> std::optional<geometry::Path> {
        pts.erase(std::unique(pts.begin(), pts.end()), pts.end());
        if (pts.size() < 2) {
            return std::nullopt;
        }
        std::vector<Vec2um> sampled;
        sampled.push_back(pts.front());
        double next = spacing;
        double traveled = 0.0;
        for (std::size_t i = 1; i < pts.size(); ++i) {
            const Vec2um a = pts[i - 1];
            const Vec2um b = pts[i];
            const double seg = length_um(b - a);
            if (seg < 1e-6) {
                continue;
            }
            while (traveled + seg >= next) {
                const double t = (next - traveled) / seg;
                const P2 pa = to_p2(a);
                const P2 pb = to_p2(b);
                sampled.push_back(to_um(pa + (pb - pa) * t));
                next += spacing;
            }
            traveled += seg;
        }
        if (sampled.back() != pts.back()) {
            sampled.push_back(pts.back());
        }
        if (sampled.size() < 2) {
            return std::nullopt;
        }
        if (options.simplify_tolerance.value > 0 && sampled.size() > 2) {
            geometry::Path line;
            line.closed = false;
            for (const Vec2um p : sampled) {
                line.nodes.push_back({p, geometry::NodeType::Corner, {}, {}});
            }
            line = geometry::simplify(line, options.simplify_tolerance);
            sampled.clear();
            for (const auto& node : line.nodes) {
                sampled.push_back(node.pos);
            }
        }
        geometry::Path guide;
        if (sampled.size() == 2) {
            guide.closed = false;
            guide.nodes = {{sampled[0], geometry::NodeType::Corner, {}, {}},
                           {sampled[1], geometry::NodeType::Corner, {}, {}}};
        } else {
            guide = geometry::smooth_open_path(sampled);
        }
        return guide;
    };

    if (auto guide = makeGuide(best)) {
        out.push_back(std::move(*guide));
    }
    if (out.empty()) {
        return out;
    }

    // Branches : le chemin principal ne couvre qu'une partie d'une forme
    // ramifiée. On ajoute, tant qu'il reste des arêtes, un guide par branche
    // significative, ancré sur le squelette déjà couvert (ou, pour une
    // composante déconnectée, sur sa plus longue arête). Glouton et ordonné
    // par (longueur décroissante, id) : déterministe.
    std::vector<char> covered = bestUsed;
    std::vector<char> nodeCovered(graph.nodes.size(), 0);
    const auto coverNodesOf = [&](std::size_t edgeIndex) {
        const auto& edge = graph.edges[edgeIndex];
        if (edge.from < nodeCovered.size()) {
            nodeCovered[edge.from] = 1;
        }
        if (edge.to < nodeCovered.size()) {
            nodeCovered[edge.to] = 1;
        }
    };
    for (std::size_t i = 0; i < covered.size(); ++i) {
        if (covered[i]) {
            coverNodesOf(i);
        }
    }
    const auto longer = [&](std::size_t a, std::size_t b) {
        const auto& ea = graph.edges[a];
        const auto& eb = graph.edges[b];
        return ea.length_um > eb.length_um || (ea.length_um == eb.length_um && ea.id < eb.id);
    };

    while (out.size() < options.max_guides) {
        std::optional<std::size_t> pick;
        bool anchored = false;
        for (std::size_t i = 0; i < graph.edges.size(); ++i) {
            if (covered[i]) {
                continue;
            }
            const auto& e = graph.edges[i];
            const bool touches = (e.from < nodeCovered.size() && nodeCovered[e.from]) ||
                                 (e.to < nodeCovered.size() && nodeCovered[e.to]);
            // Une arête ancrée l'emporte toujours sur une composante isolée.
            if ((touches && !anchored) || (touches == anchored && (!pick || longer(i, *pick)))) {
                pick = i;
                anchored = touches;
            }
        }
        if (!pick) {
            break;
        }

        const auto& first = graph.edges[*pick];
        std::uint32_t node = (first.from < nodeCovered.size() && nodeCovered[first.from])
                                 ? first.from
                                 : (anchored ? first.to : first.from);
        std::vector<Vec2um> pts = orientedEdge(first, node);
        std::vector<std::size_t> taken{*pick};
        covered[*pick] = 1;
        node = otherNode(first, node);
        // Prolonge par la plus longue arête libre jusqu'au bout de la branche
        // (ou jusqu'au squelette déjà couvert).
        while (!nodeCovered[node]) {
            std::optional<std::size_t> next;
            for (const std::size_t i : incident[node]) {
                if (!covered[i] && (!next || longer(i, *next))) {
                    next = i;
                }
            }
            if (!next) {
                break;
            }
            const auto& e = graph.edges[*next];
            const auto more = orientedEdge(e, node);
            if (more.size() < 2) {
                covered[*next] = 1;
                continue;
            }
            pts.insert(pts.end(), more.begin() + 1, more.end());
            covered[*next] = 1;
            taken.push_back(*next);
            node = otherNode(e, node);
        }

        if (pathLength(pts) < minLen) {
            continue; // épine trop courte : bruit du squelette
        }
        if (auto guide = makeGuide(std::move(pts))) {
            out.push_back(std::move(*guide));
            for (const std::size_t i : taken) {
                coverNodesOf(i);
            }
        }
    }
    return out;
}

} // namespace openstitch::stitch_generation
