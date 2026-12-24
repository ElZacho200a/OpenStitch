// SPDX-License-Identifier: Apache-2.0
#include "openstitch/segmentation/segmentation.hpp"

#include "openstitch/core/parallel.hpp"
#include "openstitch/core/pipeline_profile.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <string>
#include <utility>

namespace openstitch::segmentation {

namespace {

// Seuil historique d'opacité (en dessous, pixel de fond) : valeur par défaut de
// `SegmentationOptions::alpha_threshold`.
constexpr std::uint8_t kAlphaOpaque = 128;
// HP-AUTO-016 : pixel de frange alpha retenu mais pas encore classé (le fond vaut -1).
constexpr int kFringePending = -2;
// Écart (ΔE76) toléré à un mélange fond/trait pour rattacher un pixel anticrénelé à son trait.
constexpr double kFineBlendDeltaE = 12.0;

std::size_t slot_of(RegionId id) {
    return static_cast<std::size_t>(id.value - 1);
}

RegionId id_of_slot(std::size_t slot) {
    return RegionId{slot + 1};
}

// k-means en ARITHMÉTIQUE ENTIÈRE (centres en virgule fixe Q8), déterministe octet pour octet
// sur toutes les plateformes. `cv::kmeans` calcule en float avec des noyaux SIMD choisis à
// l'exécution (SSE/AVX2/AVX-512) : l'ordre des sommes, donc les égalités départagées, diffère
// entre machines, et les étiquettes changeaient entre Windows et Linux (empreintes figées du
// lissage, HP-PERF-015). Ici : k-means++ avec un générateur splitmix64 à graine fixe, distances
// et moyennes entières, égalités départagées par l'indice le plus bas, 3 essais, 20 itérations
// au plus, arrêt quand aucun centre ne bouge de plus d'une unité Lab.
using LabQ8 = std::array<std::int64_t, 3>;
constexpr std::int64_t kQ8 = 256;

// Le Lab 8 bits d'OpenCV étire la clarté (L = L* x 255 / 100) mais pas a ni b : sans remise à
// l'échelle, un écart de clarté pesait 2,55 fois plus (6,5 fois au carré) qu'un écart de teinte et
// deux teintes de même clarté finissaient dans la même classe. Tout le classement se fait donc en
// L*a*b* (Q8 entier, a et b décalés de 128) : une distance vaut 256 x ΔE76.
LabQ8 lab_q8_of_pixel(const std::uint8_t* px) {
    return {(px[0] * kQ8 * 100 + 127) / 255, px[1] * kQ8, px[2] * kQ8};
}

// Inverse de `lab_q8_of_pixel`, arrondi au plus proche.
void write_lab8(const LabQ8& lab, std::uint8_t* px) {
    const std::int64_t lightness = (lab[0] * 255 + 50 * kQ8) / (100 * kQ8);
    px[0] = static_cast<std::uint8_t>(std::min<std::int64_t>(lightness, 255));
    px[1] = static_cast<std::uint8_t>((lab[1] + kQ8 / 2) / kQ8);
    px[2] = static_cast<std::uint8_t>((lab[2] + kQ8 / 2) / kQ8);
}

std::uint64_t splitmix64(std::uint64_t& state) {
    std::uint64_t z = (state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

std::int64_t dist_q8(const LabQ8& a, const LabQ8& b) {
    const std::int64_t d0 = a[0] - b[0];
    const std::int64_t d1 = a[1] - b[1];
    const std::int64_t d2 = a[2] - b[2];
    return d0 * d0 + d1 * d1 + d2 * d2;
}

int nearest_center(const LabQ8& p, const std::vector<LabQ8>& centers, std::int64_t* outDist) {
    int best = 0;
    std::int64_t bestDist = std::numeric_limits<std::int64_t>::max();
    for (std::size_t c = 0; c < centers.size(); ++c) {
        const std::int64_t d = dist_q8(p, centers[c]);
        if (d < bestDist) {
            bestDist = d;
            best = static_cast<int>(c);
        }
    }
    if (outDist != nullptr) {
        *outDist = bestDist;
    }
    return best;
}

std::vector<LabQ8> deterministic_kmeans(const std::vector<LabQ8>& samples, int k) {
    constexpr int kAttempts = 3;
    constexpr int kMaxIter = 20;
    const std::size_t n = samples.size();
    std::uint64_t rng = 12345;
    std::vector<LabQ8> bestCenters;
    std::int64_t bestCompactness = std::numeric_limits<std::int64_t>::max();
    std::vector<int> labels(n, 0);
    std::vector<std::int64_t> minDist(n, 0);
    for (int attempt = 0; attempt < kAttempts; ++attempt) {
        // k-means++ : premier centre uniforme, suivants tirés proportionnellement à D².
        std::vector<LabQ8> centers;
        centers.reserve(static_cast<std::size_t>(k));
        centers.push_back(samples[splitmix64(rng) % n]);
        for (std::size_t i = 0; i < n; ++i) {
            minDist[i] = dist_q8(samples[i], centers[0]);
        }
        while (static_cast<int>(centers.size()) < k) {
            std::uint64_t total = 0;
            for (const auto d : minDist) {
                total += static_cast<std::uint64_t>(d);
            }
            std::size_t pick = 0;
            if (total == 0) {
                pick = splitmix64(rng) % n;
            } else {
                std::uint64_t r = splitmix64(rng) % total;
                while (pick + 1 < n && r >= static_cast<std::uint64_t>(minDist[pick])) {
                    r -= static_cast<std::uint64_t>(minDist[pick]);
                    ++pick;
                }
            }
            centers.push_back(samples[pick]);
            for (std::size_t i = 0; i < n; ++i) {
                minDist[i] = std::min(minDist[i], dist_q8(samples[i], centers.back()));
            }
        }
        // Lloyd, séquentiel : au plus 20 000 échantillons x k centres par itération, bien moins
        // que la création des fils d'un `parallel_for` à chacune des 60 itérations possibles
        // (mesuré : 12 ms -> 4 ms par segmentation, docs/performance-audit.md §22).
        std::int64_t compactness = 0;
        for (int iter = 0; iter < kMaxIter; ++iter) {
            for (std::size_t i = 0; i < n; ++i) {
                labels[i] = nearest_center(samples[i], centers, &minDist[i]);
            }
            std::vector<LabQ8> sums(static_cast<std::size_t>(k), LabQ8{0, 0, 0});
            std::vector<std::int64_t> counts(static_cast<std::size_t>(k), 0);
            for (std::size_t i = 0; i < n; ++i) {
                const auto c = static_cast<std::size_t>(labels[i]);
                for (int ch = 0; ch < 3; ++ch) {
                    sums[c][static_cast<std::size_t>(ch)] +=
                        samples[i][static_cast<std::size_t>(ch)];
                }
                ++counts[c];
            }
            std::int64_t maxShift = 0;
            for (std::size_t c = 0; c < centers.size(); ++c) {
                if (counts[c] == 0) {
                    continue; // centre vide : conservé tel quel
                }
                LabQ8 next{};
                for (std::size_t ch = 0; ch < 3; ++ch) {
                    // Moyenne arrondie au plus proche (valeurs positives : Lab 8 bits en Q8).
                    next[ch] = (sums[c][ch] + counts[c] / 2) / counts[c];
                }
                maxShift = std::max(maxShift, dist_q8(next, centers[c]));
                centers[c] = next;
            }
            if (maxShift <= kQ8 * kQ8) {
                break;
            }
        }
        for (std::size_t i = 0; i < n; ++i) {
            std::int64_t d = 0;
            nearest_center(samples[i], centers, &d);
            compactness += d;
        }
        if (compactness < bestCompactness) {
            bestCompactness = compactness;
            bestCenters = centers;
        }
    }
    return bestCenters;
}

// SEG-PALETTE-01 : un point de classement (centre libre, ancre ou prélèvement) et sa classe.
struct PalettePoint {
    LabQ8 lab;
    int cls;
};

int classify_point(const LabQ8& p, const std::vector<PalettePoint>& points,
                   std::int64_t* outDist = nullptr) {
    int best = 0;
    std::int64_t bestDist = std::numeric_limits<std::int64_t>::max();
    for (const PalettePoint& point : points) {
        const std::int64_t d = dist_q8(p, point.lab);
        if (d < bestDist) {
            bestDist = d;
            best = point.cls;
        }
    }
    if (outDist != nullptr) {
        *outDist = bestDist;
    }
    return best;
}

LabQ8 lab_q8_of_rgb(PaletteRgb rgb) {
    const cv::Mat in(1, 1, CV_8UC3, cv::Scalar(rgb[0], rgb[1], rgb[2]));
    cv::Mat out;
    cv::cvtColor(in, out, cv::COLOR_RGB2Lab);
    return lab_q8_of_pixel(out.ptr<std::uint8_t>(0));
}

PaletteRgb rgb_of_lab_q8(const LabQ8& lab) {
    cv::Mat in(1, 1, CV_8UC3);
    write_lab8(lab, in.ptr<std::uint8_t>(0));
    cv::Mat out;
    cv::cvtColor(in, out, cv::COLOR_Lab2RGB);
    const auto* px = out.ptr<std::uint8_t>(0);
    return {px[0], px[1], px[2]};
}

// Itérations de Lloyd où seuls les centres LIBRES bougent. Renvoie leur population.
std::vector<std::int64_t> refine_free_centers(const std::vector<LabQ8>& samples,
                                              const std::vector<PalettePoint>& fixed,
                                              std::vector<LabQ8>& freeCenters,
                                              std::int64_t* compactness) {
    constexpr int kMaxIter = 20;
    const std::size_t count = freeCenters.size();
    std::vector<std::int64_t> population(count, 0);
    for (int iter = 0; iter < kMaxIter; ++iter) {
        std::vector<LabQ8> sums(count, LabQ8{0, 0, 0});
        std::fill(population.begin(), population.end(), 0);
        std::int64_t total = 0;
        for (const LabQ8& s : samples) {
            std::int64_t best = 0;
            classify_point(s, fixed, &best);
            int chosen = -1;
            for (std::size_t c = 0; c < count; ++c) {
                const std::int64_t d = dist_q8(s, freeCenters[c]);
                if (d < best) {
                    best = d;
                    chosen = static_cast<int>(c);
                }
            }
            total += best;
            if (chosen >= 0) {
                const auto c = static_cast<std::size_t>(chosen);
                for (std::size_t ch = 0; ch < 3; ++ch) {
                    sums[c][ch] += s[ch];
                }
                ++population[c];
            }
        }
        if (compactness != nullptr) {
            *compactness = total;
        }
        std::int64_t maxShift = 0;
        for (std::size_t c = 0; c < count; ++c) {
            if (population[c] == 0) {
                continue;
            }
            LabQ8 next{};
            for (std::size_t ch = 0; ch < 3; ++ch) {
                next[ch] = (sums[c][ch] + population[c] / 2) / population[c];
            }
            maxShift = std::max(maxShift, dist_q8(next, freeCenters[c]));
            freeCenters[c] = next;
        }
        if (maxShift <= kQ8 * kQ8) {
            break;
        }
    }
    return population;
}

// k-means++ sur le RÉSIDU : tire jusqu'à `wanted` centres libres parmi les échantillons, avec
// une probabilité proportionnelle à D² vis-à-vis des points fixes et des centres déjà tirés.
void seed_free_centers(const std::vector<LabQ8>& samples, const std::vector<PalettePoint>& fixed,
                       std::vector<LabQ8>& freeCenters, std::size_t wanted, std::uint64_t& rng) {
    std::vector<std::int64_t> minDist(samples.size(), 0);
    for (std::size_t i = 0; i < samples.size(); ++i) {
        classify_point(samples[i], fixed, &minDist[i]);
        for (const LabQ8& c : freeCenters) {
            minDist[i] = std::min(minDist[i], dist_q8(samples[i], c));
        }
    }
    while (freeCenters.size() < wanted) {
        std::uint64_t total = 0;
        for (const auto d : minDist) {
            total += static_cast<std::uint64_t>(d);
        }
        if (total == 0) {
            return; // plus rien à représenter : on n'invente pas de couleur
        }
        std::uint64_t r = splitmix64(rng) % total;
        std::size_t pick = 0;
        while (pick + 1 < samples.size() && r >= static_cast<std::uint64_t>(minDist[pick])) {
            r -= static_cast<std::uint64_t>(minDist[pick]);
            ++pick;
        }
        freeCenters.push_back(samples[pick]);
        for (std::size_t i = 0; i < samples.size(); ++i) {
            minDist[i] = std::min(minDist[i], dist_q8(samples[i], samples[pick]));
        }
    }
}

// Retire les centres libres qui doublonnent une référence ou un centre libre plus peuplé.
std::vector<LabQ8> drop_duplicate_centers(const std::vector<LabQ8>& freeCenters,
                                          const std::vector<std::int64_t>& population,
                                          const std::vector<ColorReference>& references) {
    std::vector<std::size_t> order;
    for (std::size_t c = 0; c < freeCenters.size(); ++c) {
        if (population[c] > 0) {
            order.push_back(c);
        }
    }
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        return population[a] != population[b] ? population[a] > population[b] : a < b;
    });
    const PaletteThresholds thresholds;
    std::vector<char> keep(freeCenters.size(), 0);
    std::vector<PaletteRgb> kept;
    for (const std::size_t c : order) {
        const PaletteRgb rgb = rgb_of_lab_q8(freeCenters[c]);
        if (classify_pick(rgb, references, thresholds).kind == PickKind::Duplicate &&
            !references.empty()) {
            continue;
        }
        if (std::any_of(kept.begin(), kept.end(), [&](const PaletteRgb& other) {
                return perceptual_distance(rgb, other) <= thresholds.duplicate;
            })) {
            continue;
        }
        kept.push_back(rgb);
        keep[c] = 1;
    }
    std::vector<LabQ8> result;
    for (std::size_t c = 0; c < freeCenters.size(); ++c) {
        if (keep[c] != 0) {
            result.push_back(freeCenters[c]); // ordre de tirage conservé
        }
    }
    return result;
}

// Centres automatiques de la segmentation guidée : au plus `wanted`, les ancres immobiles.
std::vector<LabQ8> guided_free_centers(const std::vector<LabQ8>& samples,
                                       const std::vector<PalettePoint>& fixed,
                                       const std::vector<ColorReference>& references,
                                       std::size_t wanted) {
    if (wanted == 0 || samples.empty()) {
        return {};
    }
    std::uint64_t rng = 12345;
    std::vector<LabQ8> best;
    std::int64_t bestCompactness = std::numeric_limits<std::int64_t>::max();
    for (int attempt = 0; attempt < 3; ++attempt) {
        std::vector<LabQ8> centers;
        seed_free_centers(samples, fixed, centers, wanted, rng);
        std::int64_t compactness = 0;
        refine_free_centers(samples, fixed, centers, &compactness);
        if (compactness < bestCompactness) {
            bestCompactness = compactness;
            best = std::move(centers);
        }
    }
    // Les places libérées par un doublon sont retirées au résidu, au plus deux fois.
    for (int round = 0; round < 2; ++round) {
        auto population = refine_free_centers(samples, fixed, best, nullptr);
        auto kept = drop_duplicate_centers(best, population, references);
        const bool dropped = kept.size() < best.size();
        best = std::move(kept);
        if (!dropped) {
            break;
        }
        seed_free_centers(samples, fixed, best, wanted, rng);
    }
    const auto population = refine_free_centers(samples, fixed, best, nullptr);
    return drop_duplicate_centers(best, population, references);
}

// SEG-FINE-01 : un trait anticrénelé est quantifié en plusieurs classes (noir franc, gris de
// mélange, parfois la classe du fond) : sans correction il devient un chapelet de régions. Pour
// chaque composante 8-connexe de la carte des traits, la classe DOMINANTE du trait (hors classe du
// fond local) est cherchée ; chaque pixel protégé dont la couleur est un MÉLANGE de cette classe et
// du fond local (distance au segment [fond, trait] <= `blend_delta_e`) la rejoint. Un pixel d'une
// autre couleur (trait de couleur différente qui croise) garde sa classe. Séquentiel, déterministe.
void unify_fine_classes(cv::Mat& colorIdx, const cv::Mat& lab, const FineStructureMap& fine,
                        const std::vector<LabQ8>& centers, double blend_delta_e) {
    const int w = colorIdx.cols;
    const int h = colorIdx.rows;
    const auto k = centers.size();
    cv::Mat maskMat(h, w, CV_8U);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            maskMat.at<std::uint8_t>(y, x) =
                fine.mask[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
                          static_cast<std::size_t>(x)] != 0
                    ? 255
                    : 0;
        }
    }
    cv::Mat comp;
    const int n = cv::connectedComponents(maskMat, comp, 8, CV_32S);
    const auto protectedAt = [&](int x, int y) { return comp.at<int>(y, x) > 0; };

    // Classe du fond local : majorité des pixels NON protégés d'une fenêtre 7x7 (égalité : plus
    // petit indice de classe), -1 s'il n'y en a pas.
    constexpr int kWin = 3;
    std::vector<int> localBg(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), -1);
    std::vector<int> counts(k);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if (!protectedAt(x, y) || colorIdx.at<int>(y, x) < 0) {
                continue;
            }
            std::fill(counts.begin(), counts.end(), 0);
            for (int dy = -kWin; dy <= kWin; ++dy) {
                for (int dx = -kWin; dx <= kWin; ++dx) {
                    const int nx = x + dx;
                    const int ny = y + dy;
                    if (nx < 0 || ny < 0 || nx >= w || ny >= h || protectedAt(nx, ny)) {
                        continue;
                    }
                    const int c = colorIdx.at<int>(ny, nx);
                    if (c >= 0) {
                        ++counts[static_cast<std::size_t>(c)];
                    }
                }
            }
            const auto best = std::max_element(counts.begin(), counts.end());
            if (best != counts.end() && *best > 0) {
                localBg[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
                        static_cast<std::size_t>(x)] = static_cast<int>(best - counts.begin());
            }
        }
    }

    // Classe du TRAIT de chaque composante : parmi les classes hors fond local qui pèsent au moins
    // 20 % de la plus fréquente, la plus éloignée du fond de la composante (le noir franc, pas le
    // gris de mélange qui n'en est qu'une nuance).
    std::vector<std::vector<int>> hist(static_cast<std::size_t>(n), std::vector<int>(k, 0));
    std::vector<std::vector<int>> bgHist(static_cast<std::size_t>(n), std::vector<int>(k, 0));
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const int c = colorIdx.at<int>(y, x);
            const int id = comp.at<int>(y, x);
            if (id <= 0 || c < 0) {
                continue;
            }
            const int bg = localBg[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
                                   static_cast<std::size_t>(x)];
            if (bg >= 0) {
                ++bgHist[static_cast<std::size_t>(id)][static_cast<std::size_t>(bg)];
            }
            if (c != bg) {
                ++hist[static_cast<std::size_t>(id)][static_cast<std::size_t>(c)];
            }
        }
    }
    std::vector<int> dominant(static_cast<std::size_t>(n), -1);
    for (int id = 1; id < n; ++id) {
        const auto& hs = hist[static_cast<std::size_t>(id)];
        const auto& bs = bgHist[static_cast<std::size_t>(id)];
        const int maxCount = *std::max_element(hs.begin(), hs.end());
        if (maxCount <= 0) {
            continue;
        }
        const auto bgIt = std::max_element(bs.begin(), bs.end());
        const int compBg = *bgIt > 0 ? static_cast<int>(bgIt - bs.begin()) : -1;
        std::int64_t bestDist = -1;
        for (std::size_t c = 0; c < k; ++c) {
            if (hs[c] <= 0 || hs[c] * 5 < maxCount) {
                continue;
            }
            const std::int64_t d =
                compBg >= 0 ? dist_q8(centers[c], centers[static_cast<std::size_t>(compBg)])
                            : static_cast<std::int64_t>(hs[c]);
            if (d > bestDist) {
                bestDist = d;
                dominant[static_cast<std::size_t>(id)] = static_cast<int>(c);
            }
        }
    }

    const auto toDouble = [](const LabQ8& v) {
        return std::array<double, 3>{static_cast<double>(v[0]) / static_cast<double>(kQ8),
                                     static_cast<double>(v[1]) / static_cast<double>(kQ8),
                                     static_cast<double>(v[2]) / static_cast<double>(kQ8)};
    };
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const int id = comp.at<int>(y, x);
            const int bg = localBg[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
                                   static_cast<std::size_t>(x)];
            if (id <= 0 || colorIdx.at<int>(y, x) < 0 || bg < 0) {
                continue;
            }
            const int dom = dominant[static_cast<std::size_t>(id)];
            if (dom < 0 || dom == colorIdx.at<int>(y, x)) {
                continue;
            }
            const auto* px = lab.ptr<std::uint8_t>(y) + x * 3;
            const auto p = toDouble(lab_q8_of_pixel(px));
            const auto c0 = toDouble(centers[static_cast<std::size_t>(bg)]);
            const auto c1 = toDouble(centers[static_cast<std::size_t>(dom)]);
            double vv = 0.0;
            double pv = 0.0;
            for (std::size_t i = 0; i < 3; ++i) {
                vv += (c1[i] - c0[i]) * (c1[i] - c0[i]);
                pv += (p[i] - c0[i]) * (c1[i] - c0[i]);
            }
            const double t = vv > 1e-9 ? std::clamp(pv / vv, 0.0, 1.0) : 0.0;
            // Être proche du segment fond–trait ne suffit pas : les pixels proches de
            // l'extrémité fond ne portent pas assez de couleur du trait pour être recolorés.
            constexpr double kMinStrokeFraction = 0.15;
            if (t < kMinStrokeFraction) {
                continue;
            }
            double d2 = 0.0;
            for (std::size_t i = 0; i < 3; ++i) {
                const double q = c0[i] + t * (c1[i] - c0[i]);
                d2 += (p[i] - q) * (p[i] - q);
            }
            if (d2 <= blend_delta_e * blend_delta_e) {
                colorIdx.at<int>(y, x) = dom;
            }
        }
    }
}

// SEG-FINE-01 : relie en 8-connexité les pixels PROTÉGÉS d'une même classe `c` (une diagonale d'un
// pixel est une seule composante), sans toucher à la 4-connexité des autres pixels. `components`
// vient de cv::connectedComponents (4-connexité, `count` labels fond compris) ; renvoie le
// nouveau nombre de labels. Déterministe : les nouveaux numéros suivent le plus petit ancien
// numéro de chaque groupe.
int join_protected_diagonals(cv::Mat& components, int count, const cv::Mat& colorIdx, int c,
                             const FineStructureMap& fine) {
    const int w = components.cols;
    const int h = components.rows;
    std::vector<int> parent(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        parent[static_cast<std::size_t>(i)] = i;
    }
    const auto find = [&](int v) {
        while (parent[static_cast<std::size_t>(v)] != v) {
            parent[static_cast<std::size_t>(v)] =
                parent[static_cast<std::size_t>(parent[static_cast<std::size_t>(v)])];
            v = parent[static_cast<std::size_t>(v)];
        }
        return v;
    };
    const auto isProtectedOfClass = [&](int x, int y) {
        return fine.mask[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
                         static_cast<std::size_t>(x)] != 0 &&
               colorIdx.at<int>(y, x) == c;
    };
    bool merged = false;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if (!isProtectedOfClass(x, y)) {
                continue;
            }
            for (const int dy : {1, -1}) {
                const int nx = x + 1;
                const int ny = y + dy;
                if (nx >= w || ny < 0 || ny >= h || !isProtectedOfClass(nx, ny)) {
                    continue;
                }
                const int a = find(components.at<int>(y, x));
                const int b = find(components.at<int>(ny, nx));
                if (a != b) {
                    parent[static_cast<std::size_t>(std::max(a, b))] = std::min(a, b);
                    merged = true;
                }
            }
        }
    }
    if (!merged) {
        return count;
    }
    std::vector<int> renumber(static_cast<std::size_t>(count), 0);
    int next = 0;
    for (int label = 1; label < count; ++label) {
        const int root = find(label);
        if (renumber[static_cast<std::size_t>(root)] == 0) {
            renumber[static_cast<std::size_t>(root)] = ++next;
        }
    }
    for (int y = 0; y < h; ++y) {
        int* row = components.ptr<int>(y);
        for (int x = 0; x < w; ++x) {
            if (row[x] > 0) {
                row[x] = renumber[static_cast<std::size_t>(find(row[x]))];
            }
        }
    }
    return next + 1;
}

// Composantes connexes (4-connexité) des pixels de `id` : `components` prend la valeur du numéro
// de composante (0 = hors région), renvoie le nombre de labels cv::connectedComponents (fond
// inclus : nombre de composantes = résultat - 1). Lecture seule, réutilisée par `split_region`
// (mutation) et par le contrôle non mutant appelé avant de proposer l'action à l'utilisateur.
int label_region_components(const Segmentation& seg, RegionId id, cv::Mat& components) {
    const auto label = static_cast<std::uint32_t>(id.value);
    cv::Mat mask(seg.height, seg.width, CV_8U, cv::Scalar(0));
    for (int y = 0; y < seg.height; ++y) {
        auto* row = mask.ptr<std::uint8_t>(y);
        const std::uint32_t* labelsRow =
            seg.labels.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(seg.width);
        for (int x = 0; x < seg.width; ++x) {
            row[x] = labelsRow[x] == label ? 255 : 0;
        }
    }
    return cv::connectedComponents(mask, components, 4, CV_32S);
}

// Q8 -> L*a*b* en double ; le décalage de 128 de a et b s'annule dans les différences. Les
// distances qui en découlent sont des ΔE76.
std::array<double, 3> lab_star(const LabQ8& v) {
    return {static_cast<double>(v[0]) / static_cast<double>(kQ8),
            static_cast<double>(v[1]) / static_cast<double>(kQ8),
            static_cast<double>(v[2]) / static_cast<double>(kQ8)};
}

std::array<double, 3> lab_star_of_pixel(const cv::Mat& lab, int x, int y) {
    return lab_star(lab_q8_of_pixel(lab.ptr<std::uint8_t>(y) + x * 3));
}

double dist2(const std::array<double, 3>& a, const std::array<double, 3>& b) {
    double d = 0.0;
    for (std::size_t i = 0; i < 3; ++i) {
        d += (a[i] - b[i]) * (a[i] - b[i]);
    }
    return d;
}

// Réunit les régions VOISINES (4-connexité) de même couleur exacte. L'absorption d'une petite
// région posée entre deux morceaux d'une même couleur les met en contact sans les fusionner : il
// restait une frontière invisible, donc une couture et un objet de trop. La région réunie garde le
// plus petit identifiant du groupe. Séquentiel, déterministe.
void merge_same_colour_neighbours(Segmentation& seg) {
    std::vector<std::uint32_t> parent(seg.region_slots.size() + 1);
    std::iota(parent.begin(), parent.end(), 0U);
    const auto root = [&](std::uint32_t l) {
        while (parent[l] != l) {
            parent[l] = parent[parent[l]];
            l = parent[l];
        }
        return l;
    };
    bool merged = false;
    const auto join = [&](std::uint32_t a, std::uint32_t b) {
        if (a == b || a == 0 || b == 0 ||
            seg.region_slots[a - 1]->rgb != seg.region_slots[b - 1]->rgb) {
            return;
        }
        const std::uint32_t ra = root(a);
        const std::uint32_t rb = root(b);
        if (ra != rb) {
            parent[std::max(ra, rb)] = std::min(ra, rb);
            merged = true;
        }
    };
    const auto w = static_cast<std::size_t>(seg.width);
    const auto h = static_cast<std::size_t>(seg.height);
    for (std::size_t y = 0; y < h; ++y) {
        for (std::size_t x = 0; x < w; ++x) {
            const std::size_t i = y * w + x;
            if (x + 1 < w) {
                join(seg.labels[i], seg.labels[i + 1]);
            }
            if (y + 1 < h) {
                join(seg.labels[i], seg.labels[i + w]);
            }
        }
    }
    if (!merged) {
        return;
    }
    for (std::uint32_t l = 1; l < parent.size(); ++l) {
        const std::uint32_t r = root(l);
        if (r != l && seg.region_slots[l - 1]) {
            seg.region_slots[r - 1]->pixel_count += seg.region_slots[l - 1]->pixel_count;
            seg.region_slots[l - 1].reset();
        }
    }
    for (auto& l : seg.labels) {
        l = root(l);
    }
}

// Côté impair du carré structurant dont l'ouverture (ou la fermeture) supprime (ou comble) les
// bandes de largeur <= `width_px` : au moins `width_px` + 1.
int odd_kernel_side(int width_px) {
    const int side = width_px + 1;
    return side % 2 == 0 ? side + 1 : side;
}

// HP-AUTO-015 : rattache les pixels de transition (classe mince ET couleur de mélange des classes
// épaisses voisines) à l'extrémité du mélange la plus proche en ΔE. Les pixels d'indice < 0 (fond,
// frange en attente) ne sont ni candidats ni voisins. Décisions lues sur l'état d'entrée et écrites
// dans une copie (passe synchrone) : même résultat quel que soit le nombre de fils.
void resolve_transition_pixels(cv::Mat& colorIdx, const cv::Mat& lab,
                               const std::vector<LabQ8>& centers,
                               const TransitionPixelOptions& options,
                               const std::vector<std::uint8_t>* fineMask) {
    const int w = colorIdx.cols;
    const int h = colorIdx.rows;
    const int k = static_cast<int>(centers.size());
    const int maxWidth = std::clamp(options.max_width_px, 1, 8);
    const auto pixelCount = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    const auto at = [w](int x, int y) {
        return static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
               static_cast<std::size_t>(x);
    };

    // Classe mince : pixel retiré par l'ouverture du masque de sa classe. Chaque tâche n'écrit que
    // les pixels de SA classe : écritures disjointes.
    std::vector<std::uint8_t> thin(pixelCount, 0);
    const int side = odd_kernel_side(maxWidth);
    const cv::Mat kernel = cv::getStructuringElement(cv::MORPH_RECT, cv::Size(side, side));
    parallel_for(static_cast<std::size_t>(k), [&](std::size_t cIndex) {
        const int c = static_cast<int>(cIndex);
        cv::Mat mask(h, w, CV_8U);
        bool any = false;
        for (int y = 0; y < h; ++y) {
            const int* idx = colorIdx.ptr<int>(y);
            auto* m = mask.ptr<std::uint8_t>(y);
            for (int x = 0; x < w; ++x) {
                m[x] = idx[x] == c ? 255 : 0;
                any = any || idx[x] == c;
            }
        }
        if (!any) {
            return;
        }
        cv::Mat opened;
        cv::morphologyEx(mask, opened, cv::MORPH_OPEN, kernel);
        for (int y = 0; y < h; ++y) {
            const auto* m = mask.ptr<std::uint8_t>(y);
            const auto* o = opened.ptr<std::uint8_t>(y);
            for (int x = 0; x < w; ++x) {
                if (m[x] != 0 && o[x] == 0) {
                    thin[at(x, y)] = 1;
                }
            }
        }
    });

    std::vector<std::array<double, 3>> starCenters(centers.size());
    for (std::size_t c = 0; c < centers.size(); ++c) {
        starCenters[c] = lab_star(centers[c]);
    }
    const double maxD2 = options.max_delta_e * options.max_delta_e;
    const int radius = maxWidth + 1;
    cv::Mat out = colorIdx.clone();
    parallel_for(static_cast<std::size_t>(h), [&](std::size_t rowIndex) {
        const int y = static_cast<int>(rowIndex);
        std::vector<std::uint8_t> seen(static_cast<std::size_t>(k), 0);
        std::vector<int> neighbours;
        for (int x = 0; x < w; ++x) {
            const std::size_t i = at(x, y);
            const int own = colorIdx.at<int>(y, x);
            if (own < 0 || thin[i] == 0 || (fineMask != nullptr && (*fineMask)[i] != 0)) {
                continue;
            }
            // Classes ÉPAISSES présentes dans la fenêtre, par indice croissant.
            neighbours.clear();
            std::fill(seen.begin(), seen.end(), 0);
            for (int dy = -radius; dy <= radius; ++dy) {
                const int ny = y + dy;
                if (ny < 0 || ny >= h) {
                    continue;
                }
                for (int dx = -radius; dx <= radius; ++dx) {
                    const int nx = x + dx;
                    if (nx < 0 || nx >= w) {
                        continue;
                    }
                    const int c = colorIdx.at<int>(ny, nx);
                    if (c < 0 || thin[at(nx, ny)] != 0 || seen[static_cast<std::size_t>(c)] != 0) {
                        continue;
                    }
                    seen[static_cast<std::size_t>(c)] = 1;
                    neighbours.push_back(c);
                }
            }
            if (neighbours.empty()) {
                continue;
            }
            std::sort(neighbours.begin(), neighbours.end());
            const auto p = lab_star_of_pixel(lab, x, y);
            double bestD2 = std::numeric_limits<double>::max();
            int bestClass = -1;
            for (std::size_t ia = 0; ia < neighbours.size(); ++ia) {
                const int a = neighbours[ia];
                const auto& ca = starCenters[static_cast<std::size_t>(a)];
                const double da = dist2(p, ca);
                if (da < bestD2) {
                    bestD2 = da;
                    bestClass = a;
                }
                for (std::size_t ib = ia + 1; ib < neighbours.size(); ++ib) {
                    const int b = neighbours[ib];
                    const auto& cb = starCenters[static_cast<std::size_t>(b)];
                    double vv = 0.0;
                    double pv = 0.0;
                    for (std::size_t ch = 0; ch < 3; ++ch) {
                        vv += (cb[ch] - ca[ch]) * (cb[ch] - ca[ch]);
                        pv += (p[ch] - ca[ch]) * (cb[ch] - ca[ch]);
                    }
                    const double t = vv > 1e-9 ? std::clamp(pv / vv, 0.0, 1.0) : 0.0;
                    std::array<double, 3> q{};
                    for (std::size_t ch = 0; ch < 3; ++ch) {
                        q[ch] = ca[ch] + t * (cb[ch] - ca[ch]);
                    }
                    const double d = dist2(p, q);
                    if (d < bestD2) {
                        bestD2 = d;
                        bestClass = t <= 0.5 ? a : b;
                    }
                }
            }
            if (bestClass >= 0 && bestD2 <= maxD2) {
                out.at<int>(y, x) = bestClass;
            }
        }
    });
    colorIdx = out;
}

std::vector<std::uint32_t> relabel(Segmentation& seg, std::uint32_t from, std::uint32_t to) {
    std::vector<std::uint32_t> changed;
    for (std::uint32_t i = 0; i < seg.labels.size(); ++i) {
        if (seg.labels[i] == from) {
            seg.labels[i] = to;
            changed.push_back(i);
        }
    }
    return changed;
}

} // namespace

bool DetailMask::any_detail() const {
    return std::any_of(weights.begin(), weights.end(), [](std::uint8_t w) { return w != 0; });
}

std::vector<DetailMaskChange> paint_detail_disc(DetailMask& mask, int width, int height, int cx,
                                                int cy, int radius_px, std::uint8_t value,
                                                double hardness) {
    std::vector<DetailMaskChange> changes;
    if (width <= 0 || height <= 0 || radius_px < 0) {
        return changes;
    }
    if (!mask.matches(width, height)) {
        mask.width = width;
        mask.height = height;
        mask.weights.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), 0);
    }
    const double h = std::clamp(hardness, 0.0, 1.0);
    const double r = static_cast<double>(radius_px) + 0.5;
    const int x0 = std::max(0, cx - radius_px);
    const int x1 = std::min(width - 1, cx + radius_px);
    const int y0 = std::max(0, cy - radius_px);
    const int y1 = std::min(height - 1, cy + radius_px);
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            const double d = std::hypot(static_cast<double>(x - cx), static_cast<double>(y - cy));
            if (d > r) {
                continue;
            }
            // Plein jusqu'à `h * r`, puis dégradé linéaire jusqu'au bord.
            const double t = d / r;
            const double falloff = t <= h ? 1.0 : (h >= 1.0 ? 0.0 : (1.0 - t) / (1.0 - h));
            const auto stroke = static_cast<std::uint8_t>(std::lround(value * falloff));
            const auto i = static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                           static_cast<std::size_t>(x);
            const std::uint8_t before = mask.weights[i];
            std::uint8_t after = before;
            if (value == 0) {
                // Gomme : tout le disque est effacé (un reste de bord doux serait invisible et
                // impossible à retirer).
                after = 0;
            } else {
                after = std::max(before, stroke);
            }
            if (after != before) {
                mask.weights[i] = after;
                changes.push_back({static_cast<std::uint32_t>(i), before});
            }
        }
    }
    return changes;
}

void revert_detail_changes(DetailMask& mask, const std::vector<DetailMaskChange>& changes) {
    for (const auto& change : changes) {
        if (change.index < mask.weights.size()) {
            mask.weights[change.index] = change.before;
        }
    }
}

const Region* Segmentation::find(RegionId id) const {
    if (!id.valid() || slot_of(id) >= region_slots.size() || !region_slots[slot_of(id)]) {
        return nullptr;
    }
    return &*region_slots[slot_of(id)];
}

Region* Segmentation::find(RegionId id) {
    return const_cast<Region*>(std::as_const(*this).find(id));
}

std::size_t Segmentation::region_count() const {
    return static_cast<std::size_t>(std::count_if(region_slots.begin(), region_slots.end(),
                                                  [](const auto& s) { return s.has_value(); }));
}

Result<Segmentation> segment(const image::Image& img, const SegmentationOptions& options) {
    return segment(img, options, nullptr);
}

Result<Segmentation> segment(const image::Image& img, const SegmentationOptions& options,
                             FineStructureMap* fine_out) {
    if (img.empty()) {
        return fail(ErrorCategory::Internal, "Aucune image à segmenter");
    }
    if (options.max_colors < 2 || options.max_colors > 64) {
        return fail(ErrorCategory::UserInput, "Nombre de couleurs invalide (2 à 64)");
    }
    if (options.references.size() > static_cast<std::size_t>(options.max_colors)) {
        return fail(ErrorCategory::UserInput, "Plus de couleurs épinglées que de couleurs maximum");
    }

    const auto pixelCount =
        static_cast<std::size_t>(img.width) * static_cast<std::size_t>(img.height);

    if (options.detail_mask != nullptr && !options.detail_mask->empty() &&
        !options.detail_mask->matches(img.width, img.height)) {
        return fail(ErrorCategory::UserInput,
                    "Le masque de détail n'a pas la taille de l'image à segmenter");
    }
    // Masque actif seulement s'il contient au moins un pixel de détail : sinon on garde
    // strictement le chemin historique (déterminisme des documents existants).
    const DetailMask* const detail =
        options.detail_mask != nullptr && options.detail_mask->any_detail() ? options.detail_mask
                                                                            : nullptr;

    // RGB -> Lab (perceptuel) sur les pixels opaques uniquement.
    cv::Mat rgb(img.height, img.width, CV_8UC3);
    std::vector<std::uint8_t> opaque(pixelCount, 0);
    std::size_t opaqueCount = 0;
    // HP-AUTO-016 : seuil d'opacité réglable (128 = historique, `kAlphaOpaque`).
    const std::uint8_t alphaThreshold =
        options.alpha_threshold == 0 ? kAlphaOpaque : options.alpha_threshold;
    // Par ligne en parallèle (chaque ligne écrit les siennes et son compte), somme séquentielle.
    std::vector<std::size_t> opaqueInRow(static_cast<std::size_t>(img.height), 0);
    parallel_for(static_cast<std::size_t>(img.height), [&](std::size_t rowIndex) {
        const std::size_t rowStart = rowIndex * static_cast<std::size_t>(img.width);
        auto* dst = rgb.ptr<std::uint8_t>(static_cast<int>(rowIndex));
        std::size_t count = 0;
        for (int x = 0; x < img.width; ++x) {
            const std::size_t i = rowStart + static_cast<std::size_t>(x);
            const std::uint8_t* px = img.rgba.data() + i * 4;
            dst[x * 3 + 0] = px[0];
            dst[x * 3 + 1] = px[1];
            dst[x * 3 + 2] = px[2];
            if (px[3] >= alphaThreshold) {
                opaque[i] = 1;
                ++count;
            }
        }
        opaqueInRow[rowIndex] = count;
    });
    for (const std::size_t count : opaqueInRow) {
        opaqueCount += count;
    }

    // HP-AUTO-016 : frange alpha. `fringe[i]` = pixel retenu mais semi-transparent (sa couleur ne
    // sert pas à la quantification, il prend la classe de ses voisins pleins).
    std::vector<std::uint8_t> fringe;
    std::size_t solidCount = opaqueCount;
    if (options.alpha_fringe.has_value()) {
        const AlphaFringeOptions& af = *options.alpha_fringe;
        const auto alphaAt = [&](std::size_t i) { return img.rgba[i * 4 + 3]; };
        if (af.max_gap_px > 0) {
            // Interstices étroits de l'opaque (fermeture morphologique) : coutures et rayures
            // semi-transparentes. La fermeture ne fait pas grossir la silhouette convexe.
            cv::Mat base(img.height, img.width, CV_8U);
            for (std::size_t i = 0; i < pixelCount; ++i) {
                base.data[i] = opaque[i] != 0 ? 255 : 0;
            }
            const int side = odd_kernel_side(af.max_gap_px);
            cv::Mat closed;
            cv::morphologyEx(base, closed, cv::MORPH_CLOSE,
                             cv::getStructuringElement(cv::MORPH_RECT, cv::Size(side, side)));
            for (std::size_t i = 0; i < pixelCount; ++i) {
                if (opaque[i] == 0 && closed.data[i] != 0 && alphaAt(i) >= af.min_alpha &&
                    alphaAt(i) > 0) {
                    opaque[i] = 1;
                    ++opaqueCount;
                }
            }
        }
        fringe.assign(pixelCount, 0);
        solidCount = 0;
        for (std::size_t i = 0; i < pixelCount; ++i) {
            if (opaque[i] == 0) {
                continue;
            }
            if (alphaAt(i) < af.solid_alpha) {
                fringe[i] = 1;
            } else {
                ++solidCount;
            }
        }
        if (solidCount == 0) {
            // Aucun pixel plein : chaque pixel retenu est quantifié sur sa propre couleur.
            fringe.clear();
            solidCount = opaqueCount;
        }
    }
    const bool hasFringe = !fringe.empty();
    const auto isFringe = [&](std::size_t i) { return hasFringe && fringe[i] != 0; };

    if (opaqueCount == 0) {
        return fail_coded(ErrorCategory::UserInput, kTransparentImage,
                          "L'image est entièrement transparente", {});
    }

    cv::Mat lab;
    cv::cvtColor(rgb, lab, cv::COLOR_RGB2Lab);

    // k-means déterministe sur un échantillon de pixels opaques (pleins, si frange alpha).
    constexpr std::size_t kMaxSamples = 20'000;
    const std::size_t stride = std::max<std::size_t>(1, solidCount / kMaxSamples);
    // Un pixel retenu par tranche de `stride` dans l'ordre de balayage, à une position tirée
    // (graine fixe) dans chaque tranche. Un pas régulier s'alignait sur les colonnes dès que la
    // largeur en était un multiple : en 1000 x 1000 (pas de 50), seules 20 colonnes étaient lues et
    // une bande verticale de 30 px pouvait manquer à la palette.
    std::vector<LabQ8> samplesVec;
    samplesVec.reserve(solidCount / stride + 1);
    std::uint64_t sampleRng = 12345;
    std::size_t inBlock = 0;
    std::size_t pick = 0;
    for (int y = 0; y < img.height; ++y) {
        const std::size_t rowStart =
            static_cast<std::size_t>(y) * static_cast<std::size_t>(img.width);
        const auto* labRow = lab.ptr<std::uint8_t>(y);
        for (int x = 0; x < img.width; ++x) {
            const std::size_t i = rowStart + static_cast<std::size_t>(x);
            if (!opaque[i] || isFringe(i)) {
                continue;
            }
            if (inBlock == 0 && stride > 1) {
                pick = static_cast<std::size_t>(splitmix64(sampleRng) % stride);
            }
            if (inBlock == pick) {
                samplesVec.push_back(lab_q8_of_pixel(labRow + x * 3));
            }
            if (++inBlock == stride) {
                inBlock = 0;
            }
        }
    }
    const bool guided = !options.references.empty();
    std::vector<LabQ8> mainCenters;
    std::vector<PalettePoint> mainPoints; // classement des pixels en mode guidé
    if (guided) {
        for (std::size_t r = 0; r < options.references.size(); ++r) {
            const LabQ8 anchor = lab_q8_of_rgb(options.references[r].rgb);
            mainCenters.push_back(anchor);
            mainPoints.push_back({anchor, static_cast<int>(r)});
            for (const PaletteRgb& sample : options.references[r].samples) {
                mainPoints.push_back({lab_q8_of_rgb(sample), static_cast<int>(r)});
            }
        }
        const auto wanted =
            static_cast<std::size_t>(options.max_colors) - options.references.size();
        for (const LabQ8& c :
             guided_free_centers(samplesVec, mainPoints, options.references, wanted)) {
            mainPoints.push_back({c, static_cast<int>(mainCenters.size())});
            mainCenters.push_back(c);
        }
    } else {
        const int baseK = std::min<int>(options.max_colors, static_cast<int>(samplesVec.size()));
        mainCenters = deterministic_kmeans(samplesVec, baseK);
    }

    // SEG-FINE-01 : structures fines lues sur l'image non quantifiée. `fine.mask` est vide quand la
    // protection est désactivée (chemin historique, strictement inchangé).
    FineStructureMap fine;
    if (options.fine_structures.has_value()) {
        auto detected = detect_fine_structures(img, *options.fine_structures);
        if (!detected) {
            return std::unexpected(detected.error());
        }
        fine = std::move(*detected);
    }
    const bool protect = !fine.mask.empty();
    const auto isProtected = [&](std::size_t i) { return protect && fine.mask[i] != 0; };

    // Couleurs rares : un trait dont la couleur n'est proche d'aucun centre serait, sinon, confondu
    // avec le fond. Quelques centres supplémentaires, calculés sur ces seuls pixels.
    std::vector<LabQ8> centers = mainCenters;
    if (protect && options.fine_structures->max_extra_colors > 0) {
        const auto rareQ8 = static_cast<std::int64_t>(options.fine_structures->rare_color_delta_e *
                                                      static_cast<double>(kQ8));
        const std::int64_t rareSq = rareQ8 * rareQ8;
        std::vector<LabQ8> rare;
        constexpr std::size_t kMaxRareSamples = 4'000;
        std::size_t rareSeen = 0;
        const std::size_t rareStride = std::max<std::size_t>(1, fine.pixel_count / kMaxRareSamples);
        for (std::size_t i = 0; i < pixelCount; ++i) {
            if (!isProtected(i)) {
                continue;
            }
            const auto* px =
                lab.ptr<std::uint8_t>(static_cast<int>(i / static_cast<std::size_t>(img.width)),
                                      static_cast<int>(i % static_cast<std::size_t>(img.width)));
            const LabQ8 sample = lab_q8_of_pixel(px);
            std::int64_t d = 0;
            nearest_center(sample, mainCenters, &d);
            if (d >= rareSq && rareSeen++ % rareStride == 0) {
                rare.push_back(sample);
            }
        }
        // En mode guidé le plafond est respecté : seules les places inoccupées sont prises.
        const int room = guided ? options.max_colors - static_cast<int>(mainCenters.size())
                                : options.fine_structures->max_extra_colors;
        if (!rare.empty() && room > 0) {
            const int extraK = std::min(
                {options.fine_structures->max_extra_colors, room, static_cast<int>(rare.size())});
            for (const LabQ8& c : deterministic_kmeans(rare, extraK)) {
                std::int64_t d = 0;
                nearest_center(c, mainCenters, &d);
                if (d >= rareSq) {
                    centers.push_back(c);
                }
            }
        }
    }
    const int k = static_cast<int>(centers.size());
    std::vector<PalettePoint> allPoints = mainPoints;
    if (guided) {
        for (std::size_t c = mainCenters.size(); c < centers.size(); ++c) {
            allPoints.push_back({centers[c], static_cast<int>(c)});
        }
    }
    const auto classOf = [&](const LabQ8& p, bool protectedPixel) {
        if (guided) {
            return classify_point(p, protectedPixel ? allPoints : mainPoints);
        }
        // Seuls les pixels protégés peuvent rejoindre une couleur rare ajoutée pour les traits.
        return nearest_center(p, protectedPixel ? centers : mainCenters, nullptr);
    };

    // Couleur RGB représentative de chaque centre Lab (arrondi entier au plus proche).
    cv::Mat centersLab8(1, k, CV_8UC3);
    for (int c = 0; c < k; ++c) {
        write_lab8(centers[static_cast<std::size_t>(c)], centersLab8.ptr<std::uint8_t>(0, c));
    }
    cv::Mat centersRgb;
    cv::cvtColor(centersLab8, centersRgb, cv::COLOR_Lab2RGB);

    // Affectation de chaque pixel opaque au centre Lab le plus proche.
    // Parallèle par ligne : chaque pixel ne dépend que de lui-même et des centres (lus), chaque
    // ligne n'écrit que dans la sienne -- même résultat quel que soit le nombre de fils.
    cv::Mat colorIdx(img.height, img.width, CV_32S, cv::Scalar(-1));
    parallel_for(static_cast<std::size_t>(img.height), [&](std::size_t rowIndex) {
        const int row = static_cast<int>(rowIndex);
        const std::uint8_t* opaqueRow =
            opaque.data() + rowIndex * static_cast<std::size_t>(img.width);
        const auto* labRow = lab.ptr<std::uint8_t>(row);
        int* out = colorIdx.ptr<int>(row);
        for (int col = 0; col < img.width; ++col) {
            if (!opaqueRow[col]) {
                continue;
            }
            if (isFringe(rowIndex * static_cast<std::size_t>(img.width) +
                         static_cast<std::size_t>(col))) {
                out[col] = kFringePending;
                continue;
            }
            const std::uint8_t* px = labRow + col * 3;
            out[col] = classOf(lab_q8_of_pixel(px),
                               isProtected(rowIndex * static_cast<std::size_t>(img.width) +
                                           static_cast<std::size_t>(col)));
        }
    });

    if (protect) {
        unify_fine_classes(colorIdx, lab, fine, centers, kFineBlendDeltaE);
    }

    // HP-AUTO-015 : pixels de transition des bords flous (désactivé sans option).
    if (options.transition_pixels.has_value()) {
        resolve_transition_pixels(colorIdx, lab, centers, *options.transition_pixels,
                                  protect ? &fine.mask : nullptr);
    }

    // HP-AUTO-016 : les pixels de frange prennent, de proche en proche, la classe majoritaire de
    // leurs 8 voisins déjà classés (égalité -> plus petit indice). Passes synchrones (lecture de
    // l'état précédent, écriture dans une copie) : indépendant du nombre de fils. Les restants
    // sont quantifiés sur leur propre couleur.
    if (hasFringe) {
        const int passes = std::max(options.alpha_fringe->max_fringe_px, 0);
        for (int pass = 0; pass < passes; ++pass) {
            cv::Mat next = colorIdx.clone();
            std::vector<std::uint8_t> rowChanged(static_cast<std::size_t>(img.height), 0);
            parallel_for(static_cast<std::size_t>(img.height), [&](std::size_t rowIndex) {
                const int y = static_cast<int>(rowIndex);
                const int* cur = colorIdx.ptr<int>(y);
                int* out = next.ptr<int>(y);
                for (int x = 0; x < img.width; ++x) {
                    if (cur[x] != kFringePending) {
                        continue;
                    }
                    std::array<int, 8> classes{};
                    std::array<int, 8> votes{};
                    int distinct = 0;
                    for (int dy = -1; dy <= 1; ++dy) {
                        for (int dx = -1; dx <= 1; ++dx) {
                            const int nx = x + dx;
                            const int ny = y + dy;
                            if ((dx == 0 && dy == 0) || nx < 0 || ny < 0 || nx >= img.width ||
                                ny >= img.height) {
                                continue;
                            }
                            const int c = colorIdx.at<int>(ny, nx);
                            if (c < 0) {
                                continue;
                            }
                            int slot = 0;
                            while (slot < distinct &&
                                   classes[static_cast<std::size_t>(slot)] != c) {
                                ++slot;
                            }
                            if (slot == distinct) {
                                classes[static_cast<std::size_t>(distinct++)] = c;
                            }
                            ++votes[static_cast<std::size_t>(slot)];
                        }
                    }
                    int best = -1;
                    int bestVotes = 0;
                    for (int s = 0; s < distinct; ++s) {
                        const int c = classes[static_cast<std::size_t>(s)];
                        const int v = votes[static_cast<std::size_t>(s)];
                        if (v > bestVotes || (v == bestVotes && c < best)) {
                            best = c;
                            bestVotes = v;
                        }
                    }
                    if (best >= 0) {
                        out[x] = best;
                        rowChanged[rowIndex] = 1;
                    }
                }
            });
            colorIdx = next;
            if (std::none_of(rowChanged.begin(), rowChanged.end(),
                             [](std::uint8_t v) { return v != 0; })) {
                break;
            }
        }
        parallel_for(static_cast<std::size_t>(img.height), [&](std::size_t rowIndex) {
            const int y = static_cast<int>(rowIndex);
            int* row = colorIdx.ptr<int>(y);
            const auto* labRow = lab.ptr<std::uint8_t>(y);
            for (int x = 0; x < img.width; ++x) {
                if (row[x] != kFringePending) {
                    continue;
                }
                const std::uint8_t* px = labRow + x * 3;
                row[x] = classOf(lab_q8_of_pixel(px),
                                 isProtected(rowIndex * static_cast<std::size_t>(img.width) +
                                             static_cast<std::size_t>(x)));
            }
        });
    }

    // Lissage optionnel : vote local majoritaire par classe de couleur, pour
    // absorber le bruit poivre-et-sel de l'affectation pixel-à-pixel
    // ci-dessus avant l'extraction des composantes connexes (formes plus
    // lisses, sans laisser de trou : contrairement à une ouverture
    // morphologique appliquée séparément à chaque masque de couleur, un
    // pixel réaffecté rejoint toujours une classe existante).
    if (options.smoothing_radius_px > 0 ||
        (detail != nullptr && options.detail_smoothing_radius_px > 0)) {
        // Vote par BANDES de lignes (HP-PERF-015). Chaque bande calcule, classe après classe, la
        // densité locale (filtre moyenneur sur la bande élargie de `rayon` lignes de chaque côté,
        // donc valeurs identiques à celles d'un filtrage de l'image entière : les sommes de 0/1
        // sont exactes en float) et ne retient que la meilleure densité et sa classe. La mémoire
        // ne dépend plus du nombre de classes : au plus quelques cartes de la taille d'une bande
        // par fil. Les classes sont parcourues par indice croissant avec un `>` strict, comme la
        // boucle d'origine : mêmes égalités départagées, mêmes étiquettes.
        constexpr int kBandRows = 32;
        const int rowsTotal = img.height;
        const int bandCount = (rowsTotal + kBandRows - 1) / kBandRows;
        cv::Mat smoothedColorIdx = colorIdx.clone();
        const int radiusFlat = options.smoothing_radius_px;
        const int radiusDetail = options.detail_smoothing_radius_px;
        parallel_for(static_cast<std::size_t>(bandCount), [&](std::size_t bandIndex) {
            const int y0 = static_cast<int>(bandIndex) * kBandRows;
            const int y1 = std::min(rowsTotal, y0 + kBandRows);
            const int bandH = y1 - y0;
            // Bande élargie pour un rayon donné, bornée à l'image.
            const auto roiTop = [&](int radius) { return std::max(0, y0 - radius); };
            const auto roiBottom = [&](int radius) { return std::min(rowsTotal, y1 + radius); };

            // Classes présentes dans les bandes élargies : une classe absente a une densité nulle
            // partout et ne peut jamais gagner (il faut une densité strictement positive).
            std::vector<std::uint8_t> present(static_cast<std::size_t>(k), 0);
            const auto markPresent = [&](int radius) {
                for (int y = roiTop(radius); y < roiBottom(radius); ++y) {
                    const int* idx = colorIdx.ptr<int>(y);
                    for (int x = 0; x < img.width; ++x) {
                        if (idx[x] >= 0) {
                            present[static_cast<std::size_t>(idx[x])] = 1;
                        }
                    }
                }
            };
            markPresent(radiusFlat);
            if (detail != nullptr) {
                markPresent(radiusDetail);
            }

            // Densité de la classe `c` sur les lignes [y0, y1) de la bande, pour un rayon donné.
            cv::Mat mask;
            cv::Mat filtered;
            const auto densityOf = [&](int c, int radius, cv::Mat& out) {
                const int top = roiTop(radius);
                const int rows = roiBottom(radius) - top;
                mask.create(rows, img.width, CV_32F);
                for (int y = 0; y < rows; ++y) {
                    const int* idx = colorIdx.ptr<int>(top + y);
                    auto* m = mask.ptr<float>(y);
                    for (int x = 0; x < img.width; ++x) {
                        m[x] = idx[x] == c ? 1.0f : 0.0f;
                    }
                }
                if (radius > 0) {
                    const int ksize = 2 * radius + 1;
                    const auto bytes = mask.total() * mask.elemSize();
                    const pipeline_profile::Scope profile(pipeline_profile::Stage::MaskSmoothing,
                                                          bytes, bytes, 1);
                    cv::boxFilter(mask, filtered, CV_32F, cv::Size(ksize, ksize), cv::Point(-1, -1),
                                  false);
                    out = filtered.rowRange(y0 - top, y0 - top + bandH);
                } else {
                    out = mask.rowRange(y0 - top, y0 - top + bandH);
                }
            };

            cv::Mat bestDensity(bandH, img.width, CV_32F, cv::Scalar(0.0f));
            cv::Mat bestClass(bandH, img.width, CV_32S);
            for (int y = 0; y < bandH; ++y) {
                const int* idx = colorIdx.ptr<int>(y0 + y);
                std::copy(idx, idx + img.width, bestClass.ptr<int>(y));
            }
            cv::Mat flat;
            cv::Mat flatCopy;
            for (int c = 0; c < k; ++c) {
                if (present[static_cast<std::size_t>(c)] == 0) {
                    continue;
                }
                densityOf(c, radiusFlat, flat);
                if (detail != nullptr) {
                    // `mask`/`filtered` sont réutilisés par le second appel : copie de la
                    // première densité.
                    flat.copyTo(flatCopy);
                    cv::Mat det;
                    densityOf(c, radiusDetail, det);
                    for (int y = 0; y < bandH; ++y) {
                        const std::size_t row = static_cast<std::size_t>(y0 + y);
                        const float* d1 = flatCopy.ptr<float>(y);
                        const float* d2 = det.ptr<float>(y);
                        float* bd = bestDensity.ptr<float>(y);
                        int* bc = bestClass.ptr<int>(y);
                        for (int x = 0; x < img.width; ++x) {
                            const float w =
                                static_cast<float>(
                                    detail->weights[row * static_cast<std::size_t>(img.width) +
                                                    static_cast<std::size_t>(x)]) /
                                255.0f;
                            const float d = (1.0f - w) * d1[x] + w * d2[x];
                            if (d > bd[x]) {
                                bd[x] = d;
                                bc[x] = c;
                            }
                        }
                    }
                } else {
                    for (int y = 0; y < bandH; ++y) {
                        const float* d1 = flat.ptr<float>(y);
                        float* bd = bestDensity.ptr<float>(y);
                        int* bc = bestClass.ptr<int>(y);
                        for (int x = 0; x < img.width; ++x) {
                            if (d1[x] > bd[x]) {
                                bd[x] = d1[x];
                                bc[x] = c;
                            }
                        }
                    }
                }
            }
            for (int y = 0; y < bandH; ++y) {
                const int* idx = colorIdx.ptr<int>(y0 + y);
                const int* bc = bestClass.ptr<int>(y);
                int* out = smoothedColorIdx.ptr<int>(y0 + y);
                for (int x = 0; x < img.width; ++x) {
                    // Pixel transparent : jamais reclassé. Pixel de trait fin : jamais écrasé par
                    // le vote majoritaire (une ligne d'un pixel n'y pèse que 1/3).
                    if (idx[x] >= 0 && !isProtected(static_cast<std::size_t>(y0 + y) *
                                                        static_cast<std::size_t>(img.width) +
                                                    static_cast<std::size_t>(x))) {
                        out[x] = bc[x];
                    }
                }
            }
        });
        colorIdx = smoothedColorIdx;
    }

    // Composantes connexes (4-connexité) par couleur -> régions à ids stables.
    Segmentation seg;
    seg.width = img.width;
    seg.height = img.height;
    seg.labels.assign(pixelCount, 0);
    // Les composantes d'une couleur ne dépendent pas des autres couleurs : calculées par LOTS
    // en parallèle, puis fusionnées en séquence dans l'ordre des classes (mêmes identifiants de
    // région qu'en séquentiel). Le lot est borné en mémoire : une carte d'entiers par classe en
    // cours (5 octets par pixel avec le masque), au plus ~256 Mio au total.
    const std::size_t perClassBytes = pixelCount * 5;
    const std::size_t batchSize = std::clamp<std::size_t>(
        (std::size_t{256} * 1024 * 1024) / std::max<std::size_t>(perClassBytes, 1), 1,
        parallel_workers());
    for (int first = 0; first < k; first += static_cast<int>(batchSize)) {
        const std::size_t count =
            std::min<std::size_t>(batchSize, static_cast<std::size_t>(k - first));
        std::vector<cv::Mat> components(count);
        std::vector<int> componentCount(count, 0);
        parallel_for(count, [&](std::size_t b) {
            const int c = first + static_cast<int>(b);
            cv::Mat mask(img.height, img.width, CV_8U);
            for (int y = 0; y < img.height; ++y) {
                const int* idx = colorIdx.ptr<int>(y);
                auto* out = mask.ptr<std::uint8_t>(y);
                for (int x = 0; x < img.width; ++x) {
                    out[x] = idx[x] == c ? 255 : 0;
                }
            }
            componentCount[b] = cv::connectedComponents(mask, components[b], 4, CV_32S);
            if (protect && componentCount[b] > 2) {
                componentCount[b] =
                    join_protected_diagonals(components[b], componentCount[b], colorIdx, c, fine);
            }
        });
        // Identifiants attribués en séquence, dans l'ordre des classes.
        std::vector<std::size_t> bases(count, 0);
        for (std::size_t b = 0; b < count; ++b) {
            const int c = first + static_cast<int>(b);
            const int n = componentCount[b];
            bases[b] = seg.region_slots.size();
            if (n <= 1) {
                continue;
            }
            const auto* rgbPx = centersRgb.ptr<std::uint8_t>(0, c);
            // Une référence épinglée garde sa couleur exacte (pas l'aller-retour Lab).
            const PaletteRgb classRgb = static_cast<std::size_t>(c) < options.references.size()
                                            ? options.references[static_cast<std::size_t>(c)].rgb
                                            : PaletteRgb{rgbPx[0], rgbPx[1], rgbPx[2]};
            for (int comp = 1; comp < n; ++comp) {
                Region region;
                region.id = id_of_slot(bases[b] + static_cast<std::size_t>(comp) - 1);
                region.rgb = classRgb;
                seg.region_slots.push_back(region);
            }
        }
        // Recopie des étiquettes : UNE passe pour tout le lot (chaque pixel n'appartient qu'à une
        // classe), par ligne en parallèle ; elle refaisait une passe sur l'image par classe.
        parallel_for(static_cast<std::size_t>(img.height), [&](std::size_t rowIndex) {
            const int y = static_cast<int>(rowIndex);
            const int* idx = colorIdx.ptr<int>(y);
            std::uint32_t* labels =
                seg.labels.data() + rowIndex * static_cast<std::size_t>(img.width);
            for (int x = 0; x < img.width; ++x) {
                const int b = idx[x] - first;
                if (b < 0 || b >= static_cast<int>(count)) {
                    continue;
                }
                const int v = components[static_cast<std::size_t>(b)].ptr<int>(y)[x];
                if (v > 0) {
                    labels[x] = static_cast<std::uint32_t>(bases[static_cast<std::size_t>(b)] +
                                                           static_cast<std::size_t>(v));
                }
            }
        });
    }
    for (const std::uint32_t label : seg.labels) {
        if (label != 0) {
            ++seg.region_slots[label - 1]->pixel_count;
        }
    }

    // Nettoyage des petites régions : absorbées par leur voisine majoritaire
    // (ou par le fond si isolées). Une passe, des plus petites aux plus grandes.
    if (options.min_region_px > 1 || (detail != nullptr && options.detail_min_region_px > 1)) {
        // Seuil par région : celui du détail si la moyenne du masque sur ses pixels est >= 128.
        std::vector<std::uint64_t> weightSum;
        if (detail != nullptr) {
            weightSum.assign(seg.region_slots.size(), 0);
            for (std::size_t i = 0; i < seg.labels.size(); ++i) {
                if (seg.labels[i] != 0) {
                    weightSum[seg.labels[i] - 1] += detail->weights[i];
                }
            }
        }
        // La quantification peut scinder une crête en régions de couleurs différentes. Protéger
        // les régions majoritairement sur la crête seulement si elles gardent une longueur de
        // trait.
        std::vector<std::uint64_t> protectedSum;
        std::vector<cv::Rect> protectedBounds;
        if (protect) {
            protectedSum.assign(seg.region_slots.size(), 0);
            protectedBounds.resize(seg.region_slots.size());
            for (int y = 0; y < img.height; ++y) {
                const auto offset = static_cast<std::size_t>(y) * img.width;
                for (int x = 0; x < img.width; ++x) {
                    const auto i = offset + x;
                    if (seg.labels[i] != 0 && fine.mask[i] != 0) {
                        const auto slot = seg.labels[i] - 1;
                        ++protectedSum[slot];
                        protectedBounds[slot] |= cv::Rect(x, y, 1, 1);
                    }
                }
            }
        }
        const auto thresholdOf = [&](std::size_t s) {
            if (protect && 2 * protectedSum[s] >= seg.region_slots[s]->pixel_count &&
                std::max(protectedBounds[s].width, protectedBounds[s].height) >=
                    options.fine_structures->min_length_px) {
                return std::size_t{0};
            }
            if (detail != nullptr && weightSum[s] >= 128ULL * seg.region_slots[s]->pixel_count) {
                return static_cast<std::size_t>(std::max(options.detail_min_region_px, 0));
            }
            const auto flat = static_cast<std::size_t>(std::max(options.min_region_px, 0));
            // Une couleur épinglée, souvent un petit détail voulu, est nettoyée quatre fois
            // moins fort ; ses pixels isolés restent absorbés.
            if (std::ranges::any_of(options.references, [&](const ColorReference& r) {
                    return r.rgb == seg.region_slots[s]->rgb;
                })) {
                return std::min(flat, std::max<std::size_t>(2, flat / 4));
            }
            return flat;
        };
        std::vector<std::size_t> order;
        for (std::size_t s = 0; s < seg.region_slots.size(); ++s) {
            if (seg.region_slots[s] && seg.region_slots[s]->pixel_count < thresholdOf(s)) {
                order.push_back(s);
            }
        }
        // Ordre TOTAL (taille puis numéro de case) : `std::sort` ne garantit pas l'ordre des
        // égalités et MSVC et libstdc++ le rendent différemment ; les petites régions de même
        // taille étaient fusionnées dans un autre ordre sous Linux (étiquettes divergentes).
        std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
            const auto ca = seg.region_slots[a]->pixel_count;
            const auto cb = seg.region_slots[b]->pixel_count;
            return ca != cb ? ca < cb : a < b;
        });
        // Performance (audit 2026-09, docs/performance-audit.md) : l'ancienne
        // boucle balayait l'image ENTIÈRE deux fois par petite région
        // (recherche de la voisine majoritaire puis réétiquetage), soit O(petites régions x
        // pixels) -- 38 s sur la fixture tentabrode sans lissage. Chaque
        // petite région garde désormais la liste de ses pixels ; une région
        // absorbée transmet la sienne à sa cible si celle-ci est une petite
        // région pas encore traitée (la seule qui en ait besoin). Mêmes
        // comptes de frontière, même départage (std::map : plus petit label),
        // même ordre de traitement : résultat identique (test
        // test_segmentation.cpp « nettoyage des petites regions ... reference »).
        std::vector<std::vector<std::uint32_t>> pixelsOf(seg.region_slots.size());
        std::vector<char> pending(seg.region_slots.size(), 0);
        for (const std::size_t s : order) {
            pending[s] = 1;
        }
        for (std::uint32_t i = 0; i < seg.labels.size(); ++i) {
            const std::uint32_t label = seg.labels[i];
            if (label != 0 && pending[label - 1]) {
                pixelsOf[label - 1].push_back(i);
            }
        }
        const int w = seg.width;
        const int h = seg.height;
        for (const std::size_t s : order) {
            if (!seg.region_slots[s]) {
                continue;
            }
            const std::uint32_t label = static_cast<std::uint32_t>(s + 1);
            std::vector<std::uint32_t> pixels = std::move(pixelsOf[s]);
            std::map<std::uint32_t, std::size_t> counts;
            for (const std::uint32_t i : pixels) {
                const int x = static_cast<int>(i % static_cast<std::uint32_t>(w));
                const int y = static_cast<int>(i / static_cast<std::uint32_t>(w));
                const auto visit = [&](int nx, int ny) {
                    if (nx < 0 || ny < 0 || nx >= w || ny >= h) {
                        return;
                    }
                    const std::uint32_t other =
                        seg.labels[static_cast<std::size_t>(ny) * static_cast<std::size_t>(w) +
                                   static_cast<std::size_t>(nx)];
                    if (other != label && other != 0) {
                        ++counts[other];
                    }
                };
                visit(x - 1, y);
                visit(x + 1, y);
                visit(x, y - 1);
                visit(x, y + 1);
            }
            const std::uint32_t target = counts.empty()
                                             ? 0
                                             : std::max_element(counts.begin(), counts.end(),
                                                                [](const auto& a, const auto& b) {
                                                                    return a.second < b.second;
                                                                })
                                                   ->first;
            for (const std::uint32_t i : pixels) {
                seg.labels[i] = target;
            }
            if (target != 0) {
                seg.region_slots[target - 1]->pixel_count += pixels.size();
                if (pending[target - 1]) {
                    auto& dst = pixelsOf[target - 1];
                    dst.insert(dst.end(), pixels.begin(), pixels.end());
                }
            }
            pending[s] = 0;
            seg.region_slots[s].reset();
        }
    }
    merge_same_colour_neighbours(seg);

    if (fine_out != nullptr) {
        *fine_out = std::move(fine);
    }
    return seg;
}

std::optional<RegionId> region_at(const Segmentation& seg, int x, int y) {
    if (x < 0 || y < 0 || x >= seg.width || y >= seg.height) {
        return std::nullopt;
    }
    const std::uint32_t label =
        seg.labels[static_cast<std::size_t>(y) * static_cast<std::size_t>(seg.width) +
                   static_cast<std::size_t>(x)];
    if (label == 0) {
        return std::nullopt;
    }
    return id_of_slot(label - 1);
}

Result<std::vector<std::uint32_t>> merge_regions(Segmentation& seg, RegionId keep,
                                                 RegionId absorb) {
    if (keep == absorb) {
        return fail(ErrorCategory::UserInput, "Impossible de fusionner une région avec elle-même");
    }
    Region* keepRegion = seg.find(keep);
    Region* absorbRegion = seg.find(absorb);
    if (keepRegion == nullptr || absorbRegion == nullptr) {
        return fail(ErrorCategory::Internal, "Région introuvable",
                    "merge keep=" + std::to_string(keep.value) +
                        " absorb=" + std::to_string(absorb.value));
    }
    const auto changed = relabel(seg, static_cast<std::uint32_t>(absorb.value),
                                 static_cast<std::uint32_t>(keep.value));
    keepRegion->pixel_count += changed.size();
    seg.region_slots[slot_of(absorb)].reset();
    return changed;
}

bool region_has_multiple_components(const Segmentation& seg, RegionId id) {
    if (seg.find(id) == nullptr) {
        return false;
    }
    cv::Mat components;
    return label_region_components(seg, id, components) > 2;
}

Result<std::vector<RegionId>> split_region(Segmentation& seg, RegionId id) {
    const Region* probe = seg.find(id);
    if (probe == nullptr) {
        return fail(ErrorCategory::Internal, "Région introuvable",
                    "split id=" + std::to_string(id.value));
    }
    const auto rgb = probe->rgb; // capturé avant tout push_back (qui peut invalider le pointeur)
    cv::Mat components;
    const int n = label_region_components(seg, id, components);
    if (n <= 2) {
        return fail(ErrorCategory::OperationImpossible, "Région déjà d'un seul tenant",
                    "split id=" + std::to_string(id.value));
    }
    // n - 1 composantes (indices 1..n-1) ; la plus grande garde `id`.
    std::vector<std::size_t> sizes(static_cast<std::size_t>(n), 0);
    for (int y = 0; y < seg.height; ++y) {
        const int* row = components.ptr<int>(y);
        for (int x = 0; x < seg.width; ++x) {
            if (row[x] > 0) {
                ++sizes[static_cast<std::size_t>(row[x])];
            }
        }
    }
    int largest = 1;
    for (int c = 2; c < n; ++c) {
        if (sizes[static_cast<std::size_t>(c)] > sizes[static_cast<std::size_t>(largest)]) {
            largest = c;
        }
    }
    std::vector<RegionId> byComponent(static_cast<std::size_t>(n), id);
    for (int c = 1; c < n; ++c) {
        if (c == largest) {
            continue;
        }
        Region extra;
        extra.id = id_of_slot(seg.region_slots.size());
        extra.rgb = rgb;
        byComponent[static_cast<std::size_t>(c)] = extra.id;
        seg.region_slots.push_back(extra); // peut réallouer : aucun Region* gardé après ceci
    }
    seg.region_slots[slot_of(id)]->pixel_count = 0;
    for (int c = 1; c < n; ++c) {
        if (c != largest) {
            seg.region_slots[slot_of(byComponent[static_cast<std::size_t>(c)])]->pixel_count = 0;
        }
    }
    for (int y = 0; y < seg.height; ++y) {
        const int* row = components.ptr<int>(y);
        std::uint32_t* labelsRow =
            seg.labels.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(seg.width);
        for (int x = 0; x < seg.width; ++x) {
            const int comp = row[x];
            if (comp <= 0) {
                continue;
            }
            const RegionId newId = byComponent[static_cast<std::size_t>(comp)];
            labelsRow[x] = static_cast<std::uint32_t>(newId.value);
            ++seg.region_slots[slot_of(newId)]->pixel_count;
        }
    }
    std::vector<RegionId> result{id};
    for (int c = 1; c < n; ++c) {
        if (c != largest) {
            result.push_back(byComponent[static_cast<std::size_t>(c)]);
        }
    }
    return result;
}

Result<std::pair<RegionId, std::vector<std::uint32_t>>> remove_region(Segmentation& seg,
                                                                      RegionId id) {
    if (seg.find(id) == nullptr) {
        return fail(ErrorCategory::Internal, "Région introuvable",
                    "remove id=" + std::to_string(id.value));
    }
    // Supprimer = faire disparaître la région : ses pixels retournent au fond
    // (label 0), la région ne colore plus rien. On NE l'absorbe PAS dans une
    // voisine — cela ressemblerait à une fusion involontaire. Pour transférer
    // une région à une autre, l'utilisateur dispose de la fusion explicite.
    const std::uint32_t label = static_cast<std::uint32_t>(id.value);
    auto changed = relabel(seg, label, 0);
    seg.region_slots[slot_of(id)].reset();
    // absorbeur invalide : les pixels sont allés au fond, pas à une région.
    return std::pair{RegionId{}, std::move(changed)};
}

Result<std::array<std::uint8_t, 3>> recolor_region(Segmentation& seg, RegionId id,
                                                   std::array<std::uint8_t, 3> rgb) {
    Region* region = seg.find(id);
    if (region == nullptr) {
        return fail(ErrorCategory::Internal, "Région introuvable",
                    "recolor id=" + std::to_string(id.value));
    }
    const auto old = region->rgb;
    region->rgb = rgb;
    return old;
}

std::vector<RegionBorder> region_adjacency(const Segmentation& seg) {
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::size_t> counts;
    const auto at = [&](int x, int y) {
        return seg.labels[static_cast<std::size_t>(y) * static_cast<std::size_t>(seg.width) +
                          static_cast<std::size_t>(x)];
    };
    const auto add = [&](std::uint32_t p, std::uint32_t q) {
        if (p == q || p == 0 || q == 0) {
            return;
        }
        ++counts[{std::min(p, q), std::max(p, q)}];
    };
    for (int y = 0; y < seg.height; ++y) {
        for (int x = 0; x < seg.width; ++x) {
            if (x + 1 < seg.width) {
                add(at(x, y), at(x + 1, y));
            }
            if (y + 1 < seg.height) {
                add(at(x, y), at(x, y + 1));
            }
        }
    }
    std::vector<RegionBorder> out;
    out.reserve(counts.size());
    for (const auto& [key, length] : counts) {
        out.push_back({RegionId{key.first}, RegionId{key.second}, length});
    }
    return out;
}

std::vector<char> thin_part_mask(const Segmentation& seg, int min_width_px,
                                 const std::function<bool(const Region&)>& include) {
    if (min_width_px < 2 || seg.width <= 0 || seg.height <= 0) {
        return {};
    }
    const int w = seg.width;
    const int h = seg.height;
    const auto idx = [w](int x, int y) {
        return static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
               static_cast<std::size_t>(x);
    };

    // Boîte englobante de chaque label (ROI de l'ouverture).
    const std::size_t slots = seg.region_slots.size();
    std::vector<cv::Rect> boxes(slots + 1);
    std::vector<char> seen(slots + 1, 0);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const std::uint32_t l = seg.labels[idx(x, y)];
            if (l == 0) {
                continue;
            }
            if (!seen[l]) {
                boxes[l] = cv::Rect(x, y, 1, 1);
                seen[l] = 1;
            } else {
                boxes[l] |= cv::Rect(x, y, 1, 1);
            }
        }
    }

    const cv::Mat kernel =
        cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(min_width_px, min_width_px));
    const std::vector<std::uint32_t> orig = seg.labels;
    std::vector<char> pending(orig.size(), 0);
    for (std::uint32_t l = 1; l <= slots; ++l) {
        if (!seen[l] || !seg.region_slots[l - 1] ||
            (include && !include(*seg.region_slots[l - 1]))) {
            continue;
        }
        // ROI élargie du diamètre du noyau ; hors image, OpenCV traite le
        // bord comme intérieur (valeur par défaut) : le bord de l'image
        // n'érode pas une région qui le touche.
        const cv::Rect roi = (boxes[l] + cv::Size(2 * min_width_px, 2 * min_width_px) -
                              cv::Point(min_width_px, min_width_px)) &
                             cv::Rect(0, 0, w, h);
        cv::Mat mask(roi.height, roi.width, CV_8U, cv::Scalar(0));
        for (int y = 0; y < roi.height; ++y) {
            for (int x = 0; x < roi.width; ++x) {
                if (orig[idx(roi.x + x, roi.y + y)] == l) {
                    mask.at<std::uint8_t>(y, x) = 255;
                }
            }
        }
        cv::Mat opened;
        {
            const auto bytes = mask.total();
            const pipeline_profile::Scope profile(pipeline_profile::Stage::Morphology,
                                                  bytes + kernel.total(), bytes, 1);
            cv::morphologyEx(mask, opened, cv::MORPH_OPEN, kernel);
        }
        for (int y = 0; y < roi.height; ++y) {
            for (int x = 0; x < roi.width; ++x) {
                if (mask.at<std::uint8_t>(y, x) != 0 && opened.at<std::uint8_t>(y, x) == 0) {
                    pending[idx(roi.x + x, roi.y + y)] = 1;
                }
            }
        }
    }
    return pending;
}

std::size_t reassign_to_neighbours(Segmentation& seg, std::vector<char> pending,
                                   bool leftover_to_background) {
    if (seg.width <= 0 || seg.height <= 0 || pending.size() != seg.labels.size()) {
        return 0;
    }
    // Réaffectation de proche en proche depuis les régions VOISINES (jamais
    // depuis la région d'origine du pixel) ; passes synchrones pour rester
    // indépendant de l'ordre de balayage.
    const std::vector<std::uint32_t> orig = seg.labels;
    const int w = seg.width;
    const int h = seg.height;
    const auto idx = [w](int x, int y) {
        return static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
               static_cast<std::size_t>(x);
    };
    std::size_t moved = 0;
    for (;;) {
        std::vector<std::pair<std::size_t, std::uint32_t>> assign;
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const std::size_t i = idx(x, y);
                if (!pending[i]) {
                    continue;
                }
                std::map<std::uint32_t, int> votes;
                const auto vote = [&](int nx, int ny) {
                    if (nx < 0 || ny < 0 || nx >= w || ny >= h) {
                        return;
                    }
                    const std::size_t j = idx(nx, ny);
                    if (!pending[j] && seg.labels[j] != 0 && seg.labels[j] != orig[i]) {
                        ++votes[seg.labels[j]];
                    }
                };
                vote(x - 1, y);
                vote(x + 1, y);
                vote(x, y - 1);
                vote(x, y + 1);
                if (!votes.empty()) {
                    assign.emplace_back(i, std::max_element(votes.begin(), votes.end(),
                                                            [](const auto& a, const auto& b) {
                                                                return a.second < b.second;
                                                            })
                                               ->first);
                }
            }
        }
        if (assign.empty()) {
            break;
        }
        for (const auto& [i, l] : assign) {
            seg.labels[i] = l;
            pending[i] = 0;
        }
        moved += assign.size();
    }

    if (leftover_to_background) {
        for (std::size_t i = 0; i < pending.size(); ++i) {
            if (pending[i]) {
                seg.labels[i] = 0; // aucune voisine : le pixel n'appartient plus à aucune région
            }
        }
    }

    // Comptes de pixels ; une région vidée disparaît.
    for (auto& slot : seg.region_slots) {
        if (slot) {
            slot->pixel_count = 0;
        }
    }
    for (const std::uint32_t l : seg.labels) {
        if (l != 0) {
            ++seg.region_slots[l - 1]->pixel_count;
        }
    }
    for (auto& slot : seg.region_slots) {
        if (slot && slot->pixel_count == 0) {
            slot.reset();
        }
    }
    return moved;
}

std::vector<char> dark_thin_mask(const image::Image& img, double max_lightness, int min_width_px,
                                 std::array<std::uint8_t, 3>* mean_rgb) {
    if (min_width_px < 2 || img.width <= 0 || img.height <= 0 ||
        img.rgba.size() < static_cast<std::size_t>(img.width) * img.height * 4) {
        return {};
    }
    const int w = img.width;
    const int h = img.height;
    cv::Mat dark(h, w, CV_8U, cv::Scalar(0));
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const std::uint8_t* p =
                &img.rgba[(static_cast<std::size_t>(y) * w + static_cast<std::size_t>(x)) * 4];
            if (p[3] >= 128 && cielab_lightness({p[0], p[1], p[2]}) <= max_lightness) {
                dark.at<std::uint8_t>(y, x) = 255;
            }
        }
    }
    const cv::Mat kernel =
        cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(min_width_px, min_width_px));
    cv::Mat opened;
    {
        const auto bytes = dark.total();
        const pipeline_profile::Scope profile(pipeline_profile::Stage::Morphology,
                                              bytes + kernel.total(), bytes, 1);
        cv::morphologyEx(dark, opened, cv::MORPH_OPEN, kernel);
    }
    std::vector<char> mask(static_cast<std::size_t>(w) * h, 0);
    std::uint64_t sum[3] = {0, 0, 0};
    std::uint64_t count = 0;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if (dark.at<std::uint8_t>(y, x) != 0 && opened.at<std::uint8_t>(y, x) == 0) {
                mask[static_cast<std::size_t>(y) * w + x] = 1;
                const std::uint8_t* p =
                    &img.rgba[(static_cast<std::size_t>(y) * w + static_cast<std::size_t>(x)) * 4];
                sum[0] += p[0];
                sum[1] += p[1];
                sum[2] += p[2];
                ++count;
            }
        }
    }
    if (mean_rgb != nullptr && count > 0) {
        *mean_rgb = {static_cast<std::uint8_t>(sum[0] / count),
                     static_cast<std::uint8_t>(sum[1] / count),
                     static_cast<std::uint8_t>(sum[2] / count)};
    }
    return mask;
}

std::vector<char> contrast_thin_mask(const image::Image& img, int min_width_px,
                                     double min_contrast) {
    if (min_width_px < 2 || min_contrast <= 0.0 || img.width <= 0 || img.height <= 0 ||
        img.rgba.size() < static_cast<std::size_t>(img.width) * img.height * 4) {
        return {};
    }
    const int w = img.width;
    const int h = img.height;
    // L* sur 0..255 (x 2,55). Un pixel transparent vaut 0 pour la fermeture (il n'éclaire pas son
    // voisinage) et est exclu du masque.
    cv::Mat light(h, w, CV_8U, cv::Scalar(0));
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const std::uint8_t* p =
                &img.rgba[(static_cast<std::size_t>(y) * w + static_cast<std::size_t>(x)) * 4];
            if (p[3] >= 128) {
                light.at<std::uint8_t>(y, x) = static_cast<std::uint8_t>(std::lround(
                    std::clamp(cielab_lightness({p[0], p[1], p[2]}) * 2.55, 0.0, 255.0)));
            }
        }
    }
    const cv::Mat kernel =
        cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(min_width_px, min_width_px));
    cv::Mat hat;
    {
        const auto bytes = light.total();
        const pipeline_profile::Scope profile(pipeline_profile::Stage::Morphology,
                                              bytes + kernel.total(), bytes, 1);
        cv::morphologyEx(light, hat, cv::MORPH_BLACKHAT, kernel);
    }
    const auto threshold = static_cast<int>(std::lround(min_contrast * 2.55));
    // Un trait est clair des DEUX côtés : dans au moins une des quatre directions (horizontale,
    // verticale, deux diagonales), les deux pixels à distance `reach` de part et d'autre sont plus
    // clairs que lui d'au moins la moitié du seuil. Le bord d'un aplat sombre contre un clair
    // (crête d'une vague, nuage dentelé) ne l'est que d'un côté : écarté.
    const int reach = std::max(2, min_width_px / 2 + 1);
    const int half = std::max(1, threshold / 2);
    constexpr std::array<std::array<int, 2>, 4> kDirs{{{1, 0}, {0, 1}, {1, 1}, {1, -1}}};
    std::vector<char> mask(static_cast<std::size_t>(w) * h, 0);
    // Une tâche par ligne : lit `light`/`hat` constants, écrit ses seuls octets.
    parallel_for(static_cast<std::size_t>(h), [&](std::size_t row) {
        const int y = static_cast<int>(row);
        for (int x = 0; x < w; ++x) {
            const std::uint8_t* p =
                &img.rgba[(static_cast<std::size_t>(y) * w + static_cast<std::size_t>(x)) * 4];
            if (p[3] < 128 || hat.at<std::uint8_t>(y, x) < threshold) {
                continue;
            }
            const int centre = light.at<std::uint8_t>(y, x);
            bool ridge = false;
            for (const auto& d : kDirs) {
                const int x1 = x + d[0] * reach;
                const int y1 = y + d[1] * reach;
                const int x2 = x - d[0] * reach;
                const int y2 = y - d[1] * reach;
                if (x1 < 0 || x1 >= w || x2 < 0 || x2 >= w || y1 < 0 || y1 >= h || y2 < 0 ||
                    y2 >= h) {
                    continue;
                }
                if (light.at<std::uint8_t>(y1, x1) - centre >= half &&
                    light.at<std::uint8_t>(y2, x2) - centre >= half) {
                    ridge = true;
                    break;
                }
            }
            mask[static_cast<std::size_t>(y) * w + x] = ridge ? 1 : 0;
        }
    });
    return mask;
}

std::size_t remove_thin_parts(Segmentation& seg, int min_width_px) {
    if (min_width_px < 2 || seg.width <= 0 || seg.height <= 0) {
        return 0;
    }
    return reassign_to_neighbours(seg, thin_part_mask(seg, min_width_px, {}), false);
}

namespace {
struct Lab {
    double l, a, b;
};

Lab cielab(std::array<std::uint8_t, 3> rgb) {
    const auto linear = [](std::uint8_t v) {
        const double c = static_cast<double>(v) / 255.0;
        return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
    };
    const double r = linear(rgb[0]);
    const double g = linear(rgb[1]);
    const double bl = linear(rgb[2]);
    // sRGB -> XYZ (D65), normalisé par le blanc de référence.
    const double x = (0.4124564 * r + 0.3575761 * g + 0.1804375 * bl) / 0.95047;
    const double y = 0.2126729 * r + 0.7151522 * g + 0.0721750 * bl;
    const double z = (0.0193339 * r + 0.1191920 * g + 0.9503041 * bl) / 1.08883;
    constexpr double kEpsilon = 216.0 / 24389.0;
    constexpr double kKappa = 24389.0 / 27.0;
    const auto f = [&](double t) {
        return t > kEpsilon ? std::cbrt(t) : (kKappa * t + 16.0) / 116.0;
    };
    const double fx = f(x);
    const double fy = f(y);
    const double fz = f(z);
    return {116.0 * fy - 16.0, 500.0 * (fx - fy), 200.0 * (fy - fz)};
}
} // namespace

double cielab_delta_e(std::array<std::uint8_t, 3> a, std::array<std::uint8_t, 3> b) {
    const Lab p = cielab(a);
    const Lab q = cielab(b);
    return std::sqrt((p.l - q.l) * (p.l - q.l) + (p.a - q.a) * (p.a - q.a) +
                     (p.b - q.b) * (p.b - q.b));
}

std::size_t merge_small_regions(Segmentation& seg, std::size_t min_px,
                                std::optional<std::array<std::uint8_t, 3>> excluded,
                                double boundary_weight, MergeTarget target, double max_delta_e,
                                const DetailMask* detail_mask, std::size_t detail_min_px) {
    const std::size_t slots = seg.region_slots.size();
    std::vector<std::size_t> count(slots + 1, 0);
    for (std::size_t s = 0; s < slots; ++s) {
        if (seg.region_slots[s]) {
            count[s + 1] = seg.region_slots[s]->pixel_count;
        }
    }
    // Voisinage pondéré par la longueur de frontière, mis à jour à chaque fusion.
    std::vector<std::map<std::uint32_t, std::size_t>> nb(slots + 1);
    for (const auto& b : region_adjacency(seg)) {
        const auto a = static_cast<std::uint32_t>(b.a.value);
        const auto c = static_cast<std::uint32_t>(b.b.value);
        nb[a][c] += b.length;
        nb[c][a] += b.length;
    }
    const auto isExcluded = [&](std::uint32_t l) {
        return excluded && seg.region_slots[l - 1]->rgb == *excluded;
    };
    std::vector<std::uint32_t> parent(slots + 1);
    for (std::uint32_t l = 0; l <= slots; ++l) {
        parent[l] = l;
    }
    // Taille effective (cf. `boundary_weight`) ; clé de la file.
    const auto effective = [&](std::uint32_t l) {
        std::size_t border = 0;
        for (const auto& [other, length] : nb[l]) {
            border += length;
        }
        // Pick : un polygone par les centres des pixels de bord d'une tache de
        // N pixels et B arêtes de bord a une aire N - B/2 + 1 (rectangle a x b :
        // (a-1)(b-1)) -- généralisé au poids w : N - w.B + 2w.
        return static_cast<double>(count[l]) - boundary_weight * static_cast<double>(border) +
               2.0 * boundary_weight;
    };
    // Seuil par région : celui des zones de détail pour une région dont le masque moyen est >= 128.
    std::vector<double> minSize(slots + 1, static_cast<double>(min_px));
    if (detail_mask != nullptr && detail_min_px < min_px &&
        detail_mask->matches(seg.width, seg.height)) {
        std::vector<std::uint64_t> sum(slots + 1, 0);
        for (std::size_t i = 0; i < seg.labels.size(); ++i) {
            if (seg.labels[i] != 0) {
                sum[seg.labels[i]] += detail_mask->weights[i];
            }
        }
        for (std::uint32_t l = 1; l <= slots; ++l) {
            if (seg.region_slots[l - 1] && count[l] > 0 && sum[l] >= 128ULL * count[l]) {
                minSize[l] = static_cast<double>(detail_min_px);
            }
        }
    }
    std::set<std::pair<double, std::uint32_t>> queue;
    std::vector<double> key(slots + 1, 0.0);
    for (std::uint32_t l = 1; l <= slots; ++l) {
        if (seg.region_slots[l - 1]) {
            key[l] = effective(l);
            if (key[l] < minSize[l]) {
                queue.insert({key[l], l});
            }
        }
    }
    std::size_t merges = 0;
    while (!queue.empty()) {
        const std::uint32_t small = queue.begin()->second;
        queue.erase(queue.begin());
        std::uint32_t keep = 0;
        std::size_t best = 0;
        double bestDelta = 0.0;
        for (const auto& [other, length] : nb[small]) {
            if (isExcluded(other)) {
                continue;
            }
            if (target == MergeTarget::ClosestColour) {
                const double delta = cielab_delta_e(seg.region_slots[small - 1]->rgb,
                                                    seg.region_slots[other - 1]->rgb);
                if (max_delta_e > 0.0 && delta > max_delta_e) {
                    continue;
                }
                // Couleur la plus proche ; à égalité (à 1e-9 près), frontière la plus longue puis
                // plus petit identifiant (l'itération de `nb` est par identifiant croissant).
                if (keep == 0 || delta < bestDelta - 1e-9 ||
                    (delta <= bestDelta + 1e-9 && length > best)) {
                    best = length;
                    bestDelta = delta;
                    keep = other;
                }
            } else if (length > best) {
                best = length;
                keep = other;
            }
        }
        if (keep == 0) {
            continue; // aucune voisine admissible : fragment isolé conservé
        }
        queue.erase({key[keep], keep});
        count[keep] += count[small];
        for (const auto& [other, length] : nb[small]) {
            if (other == keep) {
                continue;
            }
            nb[keep][other] += length;
            nb[other][keep] += length;
            nb[other].erase(small);
        }
        nb[keep].erase(small);
        nb[small].clear();
        parent[small] = keep;
        ++merges;
        // Les voisines de `small` ont maintenant `keep` pour voisine : leur
        // frontière totale est inchangée (longueurs transférées), seule la
        // clé de `keep` bouge.
        key[keep] = effective(keep);
        if (key[keep] < minSize[keep]) {
            queue.insert({key[keep], keep});
        }
    }
    if (merges == 0) {
        return 0;
    }
    const auto root = [&](std::uint32_t l) {
        while (parent[l] != l) {
            l = parent[l];
        }
        return l;
    };
    for (auto& l : seg.labels) {
        if (l != 0) {
            l = root(l);
        }
    }
    for (std::uint32_t l = 1; l <= slots; ++l) {
        if (!seg.region_slots[l - 1]) {
            continue;
        }
        if (parent[l] != l) {
            seg.region_slots[l - 1].reset();
        } else {
            seg.region_slots[l - 1]->pixel_count = count[l];
        }
    }
    return merges;
}

SmallRegionCleanup clear_small_regions(Segmentation& seg, std::size_t min_px,
                                       double close_delta_e) {
    SmallRegionCleanup out;
    out.merged =
        merge_small_regions(seg, min_px, {}, 0.0, MergeTarget::ClosestColour, close_delta_e);
    out.merged += merge_small_regions(seg, min_px);
    // Ce qui reste sous le seuil n'a aucune voisine.
    std::vector<char> drop(seg.region_slots.size() + 1, 0);
    for (std::size_t s = 0; s < seg.region_slots.size(); ++s) {
        if (seg.region_slots[s] && seg.region_slots[s]->pixel_count < min_px) {
            drop[s + 1] = 1;
            seg.region_slots[s].reset();
            ++out.removed;
        }
    }
    if (out.removed > 0) {
        for (auto& label : seg.labels) {
            if (drop[label] != 0) {
                label = 0;
            }
        }
    }
    return out;
}

double cielab_lightness(std::array<std::uint8_t, 3> rgb) {
    // sRGB -> luminance relative Y (linéarisation IEC 61966-2-1), puis L*.
    const auto linear = [](std::uint8_t v) {
        const double c = static_cast<double>(v) / 255.0;
        return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
    };
    const double y = 0.2126 * linear(rgb[0]) + 0.7152 * linear(rgb[1]) + 0.0722 * linear(rgb[2]);
    constexpr double kEpsilon = 216.0 / 24389.0;
    constexpr double kKappa = 24389.0 / 27.0;
    return y > kEpsilon ? 116.0 * std::cbrt(y) - 16.0 : kKappa * y;
}

namespace {

// Mesures de fond de la couleur de la région `slot` (toutes les régions de cette couleur exacte).
BackgroundCandidate measure_background(const Segmentation& seg, std::size_t slot,
                                       const BackgroundCandidateOptions& options) {
    BackgroundCandidate out;
    out.region = seg.region_slots[slot]->id;
    out.rgb = seg.region_slots[slot]->rgb;
    out.lightness = cielab_lightness(out.rgb);

    // Labels (slot+1) de TOUTES les régions de cette couleur exacte.
    std::vector<char> sameColor(seg.region_slots.size() + 1, 0);
    for (std::size_t s = 0; s < seg.region_slots.size(); ++s) {
        if (seg.region_slots[s] && seg.region_slots[s]->rgb == out.rgb) {
            sameColor[s + 1] = 1;
        }
    }
    const auto isBg = [&](int x, int y) {
        const std::uint32_t label =
            seg.labels[static_cast<std::size_t>(y) * static_cast<std::size_t>(seg.width) +
                       static_cast<std::size_t>(x)];
        return label != 0 && sameColor[label] != 0;
    };
    std::size_t count = 0;
    for (int y = 0; y < seg.height; ++y) {
        for (int x = 0; x < seg.width; ++x) {
            count += isBg(x, y) ? 1 : 0;
        }
    }
    out.area_ratio = static_cast<double>(count) /
                     (static_cast<double>(seg.width) * static_cast<double>(seg.height));

    bool top = false, bottom = false, left = false, right = false;
    std::size_t borderBg = 0;
    for (int x = 0; x < seg.width; ++x) {
        top = top || isBg(x, 0);
        bottom = bottom || isBg(x, seg.height - 1);
        borderBg += (isBg(x, 0) ? 1 : 0) + (seg.height > 1 && isBg(x, seg.height - 1) ? 1 : 0);
    }
    for (int y = 1; y + 1 < seg.height; ++y) {
        borderBg += (isBg(0, y) ? 1 : 0) + (seg.width > 1 && isBg(seg.width - 1, y) ? 1 : 0);
    }
    for (int y = 0; y < seg.height; ++y) {
        left = left || isBg(0, y);
        right = right || isBg(seg.width - 1, y);
    }
    out.sides_touched = int{top} + int{bottom} + int{left} + int{right};
    const std::size_t borderPixels = 2U * static_cast<std::size_t>(seg.width) +
                                     2U * static_cast<std::size_t>(std::max(seg.height - 2, 0));
    out.border_ratio =
        borderPixels > 0 ? static_cast<double>(borderBg) / static_cast<double>(borderPixels) : 0.0;
    const bool lightFrame =
        out.lightness > options.min_lightness && out.sides_touched >= options.min_sides_touched;
    const bool colouredFrame =
        out.sides_touched == 4 && out.border_ratio >= options.min_border_ratio;
    out.recommended = lightFrame || colouredFrame;
    return out;
}

} // namespace

std::optional<BackgroundCandidate> background_candidate(const Segmentation& seg,
                                                        const BackgroundCandidateOptions& options) {
    std::optional<std::size_t> largest;
    for (std::size_t s = 0; s < seg.region_slots.size(); ++s) {
        if (seg.region_slots[s] && (!largest || seg.region_slots[s]->pixel_count >
                                                    seg.region_slots[*largest]->pixel_count)) {
            largest = s;
        }
    }
    if (!largest || seg.width <= 0 || seg.height <= 0) {
        return std::nullopt;
    }
    BackgroundCandidate out = measure_background(seg, *largest, options);
    if (out.recommended) {
        return out;
    }
    // Motif recadré serré (logo qui remplit l'image) : le motif est la plus grande région et le
    // fond n'en est qu'un liseré. Repli : une couleur CLAIRE (papier, fond blanc) qui encadre
    // l'image (quatre bords et au moins `min_border_ratio` du pourtour). Un ciel ou une mer plein
    // cadre n'occupe jamais tout le pourtour ; un cadre coloré (filet rouge autour d'un aplat
    // blanc) fait partie du dessin : tous deux restent cousus.
    std::vector<std::size_t> borderSlots;
    const auto addBorder = [&](int x, int y) {
        const std::uint32_t label =
            seg.labels[static_cast<std::size_t>(y) * static_cast<std::size_t>(seg.width) +
                       static_cast<std::size_t>(x)];
        if (label != 0) {
            borderSlots.push_back(label - 1);
        }
    };
    for (int x = 0; x < seg.width; ++x) {
        addBorder(x, 0);
        addBorder(x, seg.height - 1);
    }
    for (int y = 0; y < seg.height; ++y) {
        addBorder(0, y);
        addBorder(seg.width - 1, y);
    }
    std::sort(borderSlots.begin(), borderSlots.end());
    borderSlots.erase(std::unique(borderSlots.begin(), borderSlots.end()), borderSlots.end());
    std::optional<BackgroundCandidate> framing;
    std::vector<std::array<std::uint8_t, 3>> seen{out.rgb};
    for (const std::size_t s : borderSlots) { // slots croissants : résultat déterministe
        if (s >= seg.region_slots.size() || !seg.region_slots[s] ||
            std::find(seen.begin(), seen.end(), seg.region_slots[s]->rgb) != seen.end()) {
            continue;
        }
        seen.push_back(seg.region_slots[s]->rgb);
        // Plus grande région de cette couleur : celle que l'appelant désignera.
        std::size_t best = s;
        for (std::size_t t = 0; t < seg.region_slots.size(); ++t) {
            if (seg.region_slots[t] && seg.region_slots[t]->rgb == seg.region_slots[s]->rgb &&
                seg.region_slots[t]->pixel_count > seg.region_slots[best]->pixel_count) {
                best = t;
            }
        }
        BackgroundCandidate c = measure_background(seg, best, options);
        const bool frames = c.lightness > options.min_lightness && c.sides_touched == 4 &&
                            c.border_ratio >= options.min_border_ratio;
        if (frames && (!framing || c.border_ratio > framing->border_ratio)) {
            framing = c;
        }
    }
    return framing ? *framing : out;
}

image::Image render_map(const Segmentation& seg, std::optional<RegionId> highlight) {
    image::Image out;
    out.width = seg.width;
    out.height = seg.height;
    out.source_had_alpha = true;
    out.rgba.assign(static_cast<std::size_t>(seg.width) * static_cast<std::size_t>(seg.height) * 4,
                    0);
    for (std::size_t i = 0; i < seg.labels.size(); ++i) {
        const std::uint32_t label = seg.labels[i];
        if (label == 0) {
            continue;
        }
        const Region& region = *seg.region_slots[label - 1];
        std::uint8_t* px = out.rgba.data() + i * 4;
        const bool selected = highlight && region.id == *highlight;
        // Sélection : couleur éclaircie (mélange 55 % blanc).
        px[0] = selected
                    ? static_cast<std::uint8_t>(region.rgb[0] + (255 - region.rgb[0]) * 55 / 100)
                    : region.rgb[0];
        px[1] = selected
                    ? static_cast<std::uint8_t>(region.rgb[1] + (255 - region.rgb[1]) * 55 / 100)
                    : region.rgb[1];
        px[2] = selected
                    ? static_cast<std::uint8_t>(region.rgb[2] + (255 - region.rgb[2]) * 55 / 100)
                    : region.rgb[2];
        px[3] = 255;
    }
    return out;
}

std::vector<RegionId> all_regions(const Segmentation& seg) {
    std::vector<RegionId> out;
    for (const auto& slot : seg.region_slots) {
        if (slot) {
            out.push_back(slot->id);
        }
    }
    return out; // les slots sont par identifiant croissant
}

std::vector<RegionId> regions_with_color(const Segmentation& seg, std::array<std::uint8_t, 3> rgb) {
    std::vector<RegionId> out;
    for (const auto& slot : seg.region_slots) {
        if (slot && slot->rgb == rgb) {
            out.push_back(slot->id);
        }
    }
    return out;
}

std::vector<RegionId> border_touching_regions(const Segmentation& seg) {
    std::vector<char> touches(seg.region_slots.size() + 1, 0);
    const auto mark = [&](int x, int y) {
        const std::uint32_t label = seg.labels[static_cast<std::size_t>(y) * seg.width + x];
        if (label != 0 && label < touches.size()) {
            touches[label] = 1;
        }
    };
    for (int x = 0; x < seg.width && seg.height > 0; ++x) {
        mark(x, 0);
        mark(x, seg.height - 1);
    }
    for (int y = 0; y < seg.height && seg.width > 0; ++y) {
        mark(0, y);
        mark(seg.width - 1, y);
    }
    std::vector<RegionId> out;
    for (const auto& slot : seg.region_slots) {
        if (slot && slot->id.value < touches.size() && touches[slot->id.value] != 0) {
            out.push_back(slot->id);
        }
    }
    return out;
}

std::vector<RegionId> neighbors_of(const Segmentation& seg, RegionId id) {
    std::vector<std::pair<std::size_t, RegionId>> found;
    for (const auto& border : region_adjacency(seg)) {
        if (border.a == id) {
            found.push_back({border.length, border.b});
        } else if (border.b == id) {
            found.push_back({border.length, border.a});
        }
    }
    std::sort(found.begin(), found.end(), [](const auto& l, const auto& r) {
        return l.first != r.first ? l.first > r.first : l.second.value < r.second.value;
    });
    std::vector<RegionId> out;
    out.reserve(found.size());
    for (const auto& f : found) {
        out.push_back(f.second);
    }
    return out;
}

std::vector<RegionId> regions_in_rect(const Segmentation& seg, int x0, int y0, int x1, int y1) {
    if (x0 > x1) {
        std::swap(x0, x1);
    }
    if (y0 > y1) {
        std::swap(y0, y1);
    }
    x0 = std::max(x0, 0);
    y0 = std::max(y0, 0);
    x1 = std::min(x1, seg.width - 1);
    y1 = std::min(y1, seg.height - 1);
    std::set<std::uint32_t> labels;
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            const std::uint32_t l =
                seg.labels[static_cast<std::size_t>(y) * static_cast<std::size_t>(seg.width) +
                           static_cast<std::size_t>(x)];
            if (l != 0) {
                labels.insert(l);
            }
        }
    }
    std::vector<RegionId> out;
    for (const std::uint32_t l : labels) {
        out.push_back(RegionId{l});
    }
    return out;
}

Result<std::array<std::uint8_t, 3>> region_mean_color(const Segmentation& seg,
                                                      const image::Image& original, RegionId id) {
    if (seg.find(id) == nullptr) {
        return fail(ErrorCategory::Internal, "Région introuvable",
                    "mean id=" + std::to_string(id.value));
    }
    if (original.width != seg.width || original.height != seg.height) {
        return fail(ErrorCategory::UserInput,
                    "L'image d'origine n'a pas la taille de la segmentation");
    }
    std::uint64_t sum[3] = {0, 0, 0};
    std::uint64_t count = 0;
    const auto label = static_cast<std::uint32_t>(id.value);
    for (std::size_t i = 0; i < seg.labels.size(); ++i) {
        if (seg.labels[i] != label) {
            continue;
        }
        const std::uint8_t* px = original.rgba.data() + i * 4;
        sum[0] += px[0];
        sum[1] += px[1];
        sum[2] += px[2];
        ++count;
    }
    if (count == 0) {
        return fail(ErrorCategory::Internal, "Région vide");
    }
    const auto avg = [count](std::uint64_t s) {
        return static_cast<std::uint8_t>((s + count / 2) / count);
    };
    return std::array<std::uint8_t, 3>{avg(sum[0]), avg(sum[1]), avg(sum[2])};
}

void assign_region_mean_colors(Segmentation& seg, const image::Image& original) {
    if (original.width != seg.width || original.height != seg.height ||
        original.rgba.size() < seg.labels.size() * 4) {
        return;
    }
    // Sommes par étiquette (0 = fond), mêmes entiers et même arrondi que `region_mean_color`.
    const std::size_t slots = seg.region_slots.size();
    std::vector<std::array<std::uint64_t, 4>> acc(slots + 1, {0, 0, 0, 0});
    for (std::size_t i = 0; i < seg.labels.size(); ++i) {
        const std::uint32_t label = seg.labels[i];
        if (label == 0 || label > slots) {
            continue;
        }
        const std::uint8_t* px = original.rgba.data() + i * 4;
        auto& a = acc[label];
        a[0] += px[0];
        a[1] += px[1];
        a[2] += px[2];
        ++a[3];
    }
    for (auto& slot : seg.region_slots) {
        if (!slot || slot->id.value == 0 || slot->id.value > slots) {
            continue;
        }
        const auto& a = acc[static_cast<std::size_t>(slot->id.value)];
        if (a[3] == 0) {
            continue; // région vide : `region_mean_color` échoue, la couleur reste inchangée
        }
        const std::uint64_t count = a[3];
        const auto avg = [count](std::uint64_t v) {
            return static_cast<std::uint8_t>((v + count / 2) / count);
        };
        slot->rgb = {avg(a[0]), avg(a[1]), avg(a[2])};
    }
}

image::Image render_map_multi(const Segmentation& seg, const std::vector<RegionId>& highlights) {
    image::Image out = render_map(seg, std::nullopt);
    for (std::size_t i = 0; i < seg.labels.size(); ++i) {
        const std::uint32_t label = seg.labels[i];
        if (label == 0) {
            continue;
        }
        if (std::find(highlights.begin(), highlights.end(), RegionId{label}) == highlights.end()) {
            continue;
        }
        std::uint8_t* px = out.rgba.data() + i * 4;
        for (int c = 0; c < 3; ++c) { // même éclaircissement que `render_map` (55 % de blanc)
            px[c] = static_cast<std::uint8_t>(px[c] + (255 - px[c]) * 55 / 100);
        }
    }
    return out;
}

} // namespace openstitch::segmentation
