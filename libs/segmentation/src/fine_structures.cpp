// SPDX-License-Identifier: Apache-2.0
#include "openstitch/segmentation/fine_structures.hpp"

#include "openstitch/core/parallel.hpp"
#include "openstitch/core/pipeline_profile.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <vector>

namespace openstitch::segmentation {

namespace {

constexpr std::uint8_t kAlphaOpaque = 128;
// L* d'OpenCV (8 bits) vaut L* x 2,55.
constexpr float kLScale = 100.0f / 255.0f;

// Écart CIELAB (ΔE76) entre deux pixels lus dans les trois plans Lab 8 bits.
float delta_e(const cv::Mat& lab, int x1, int y1, int x2, int y2) {
    const auto* p = lab.ptr<std::uint8_t>(y1) + x1 * 3;
    const auto* q = lab.ptr<std::uint8_t>(y2) + x2 * 3;
    const float dl = (static_cast<float>(p[0]) - static_cast<float>(q[0])) * kLScale;
    const float da = static_cast<float>(p[1]) - static_cast<float>(q[1]);
    const float db = static_cast<float>(p[2]) - static_cast<float>(q[2]);
    return std::sqrt(dl * dl + da * da + db * db);
}

// --- Chapeaux haut-de-forme par l'élément elliptique, décomposé en lignes ---------------------
//
// `cv::morphologyEx` avec un élément non rectangulaire visite chaque case de l'élément pour
// chaque pixel (225 cases pour un diamètre de 17) : 1,1 s sur 1,6 Mpx pour les quatre diamètres
// (docs/performance-audit.md §22). L'élément elliptique d'OpenCV est une suite de rangées
// CONTIGUËS et centrées : l'érosion est le minimum, sur les rangées dy, du minimum horizontal de
// demi-largeur a(dy) ; ces minimums horizontaux se calculent pour toutes les demi-largeurs en
// a_max passes (H_a(x) = min(H_{a-1}(x), s(x-a), s(x+a))). Min et max sont exacts : même résultat
// octet pour octet que `cv::morphologyEx`, bords compris (pixels hors image ignorés, valeur de bord
// par défaut d'OpenCV), vérifié par le test « ellipse hats match OpenCV ».

// Demi-largeur de chaque rangée de l'élément (-1 = rangée vide), ou nullopt si l'élément n'a pas
// la forme attendue (carré impair, rangées contiguës et centrées, symétrie haut/bas) : repli sur
// OpenCV.
std::optional<std::vector<int>> ellipse_half_widths(const cv::Mat& kernel) {
    const int d = kernel.rows;
    if (kernel.cols != d || d % 2 == 0 || kernel.type() != CV_8U) {
        return std::nullopt;
    }
    const int r = d / 2;
    std::vector<int> half(static_cast<std::size_t>(d), -1);
    for (int i = 0; i < d; ++i) {
        const auto* row = kernel.ptr<std::uint8_t>(i);
        int first = -1;
        int last = -1;
        for (int j = 0; j < d; ++j) {
            if (row[j] != 0) {
                first = first < 0 ? j : first;
                last = j;
            }
        }
        if (first < 0) {
            continue;
        }
        for (int j = first; j <= last; ++j) {
            if (row[j] == 0) {
                return std::nullopt;
            }
        }
        if (first + last != 2 * r) {
            return std::nullopt;
        }
        half[static_cast<std::size_t>(i)] = r - first;
    }
    for (int i = 0; i < d; ++i) {
        if (half[static_cast<std::size_t>(i)] != half[static_cast<std::size_t>(d - 1 - i)]) {
            return std::nullopt;
        }
    }
    return half;
}

// Lignes [top, top + n) d'un plan 8 bits de largeur `w`.
struct RowSpan {
    const std::uint8_t* data;
    int top;
    int w;
    [[nodiscard]] const std::uint8_t* row(int y) const {
        return data + static_cast<std::size_t>(y - top) * static_cast<std::size_t>(w);
    }
};

// Érosion (kMin) ou dilatation des lignes [o0, o1) d'une image de `h` lignes, écrites dans `out`.
// `in` doit fournir les lignes [o0 - r, o1 + r] qui sont dans l'image ; les lignes et colonnes hors
// image sont ignorées.
template <bool kMin>
void ellipse_morph_rows(const RowSpan& in, int h, const std::vector<int>& half, int o0, int o1,
                        std::uint8_t* out, std::vector<std::uint8_t>& scratch) {
    const int w = in.w;
    const int d = static_cast<int>(half.size());
    const int r = d / 2;
    const int maxHalf = std::max(0, *std::max_element(half.begin(), half.end()));
    const int s0 = std::max(0, o0 - r);
    const int s1 = std::min(h, o1 + r);
    const int rows = s1 - s0;
    const auto uw = static_cast<std::size_t>(w);
    scratch.resize(static_cast<std::size_t>(maxHalf + 1) * static_cast<std::size_t>(rows) * uw);
    const auto plane = [&](int a, int y) {
        return scratch.data() + (static_cast<std::size_t>(a) * static_cast<std::size_t>(rows) +
                                 static_cast<std::size_t>(y - s0)) *
                                    uw;
    };
    const auto op = [](std::uint8_t a, std::uint8_t b) {
        return kMin ? std::min(a, b) : std::max(a, b);
    };
    for (int y = s0; y < s1; ++y) {
        const std::uint8_t* src = in.row(y);
        std::copy(src, src + w, plane(0, y));
        for (int a = 1; a <= maxHalf; ++a) {
            const std::uint8_t* prev = plane(a - 1, y);
            std::uint8_t* cur = plane(a, y);
            const int lo = std::min(a, w);      // [0, lo) : pas de voisin gauche
            const int hi = std::max(lo, w - a); // [hi, w) : pas de voisin droit
            for (int x = 0; x < lo; ++x) {
                cur[x] = x + a < w ? op(prev[x], src[x + a]) : prev[x];
            }
            for (int x = lo; x < hi; ++x) {
                cur[x] = op(op(prev[x], src[x - a]), src[x + a]);
            }
            for (int x = hi; x < w; ++x) {
                cur[x] = op(prev[x], src[x - a]);
            }
        }
    }
    const std::uint8_t neutral = kMin ? 255 : 0;
    for (int y = o0; y < o1; ++y) {
        std::uint8_t* dst = out + static_cast<std::size_t>(y - o0) * uw;
        std::fill(dst, dst + w, neutral);
        for (int i = 0; i < d; ++i) {
            const int a = half[static_cast<std::size_t>(i)];
            const int yy = y + i - r;
            if (a < 0 || yy < 0 || yy >= h) {
                continue;
            }
            const std::uint8_t* hr = plane(a, yy);
            for (int x = 0; x < w; ++x) {
                dst[x] = op(dst[x], hr[x]);
            }
        }
    }
}

// max(chapeau noir, chapeau blanc) des lignes [y0, y1) de `src` (h x w), écrit dans `hat`.
// Ouverture = dilatation de l'érosion, fermeture = érosion de la dilatation : l'opération
// intérieure est calculée sur [y0 - r, y1 + r], tout ce dont l'extérieure a besoin.
void ellipse_hat_rows(const cv::Mat& src, const std::vector<int>& half, int y0, int y1,
                      cv::Mat& hat) {
    const int h = src.rows;
    const int w = src.cols;
    const int r = static_cast<int>(half.size()) / 2;
    const int e0 = std::max(0, y0 - r);
    const int e1 = std::min(h, y1 + r);
    const auto uw = static_cast<std::size_t>(w);
    const RowSpan whole{src.ptr<std::uint8_t>(0), 0, w};
    std::vector<std::uint8_t> scratch;
    std::vector<std::uint8_t> inner(static_cast<std::size_t>(e1 - e0) * uw);
    std::vector<std::uint8_t> opened(static_cast<std::size_t>(y1 - y0) * uw);
    std::vector<std::uint8_t> closed(static_cast<std::size_t>(y1 - y0) * uw);
    ellipse_morph_rows<true>(whole, h, half, e0, e1, inner.data(), scratch);
    ellipse_morph_rows<false>(RowSpan{inner.data(), e0, w}, h, half, y0, y1, opened.data(),
                              scratch);
    ellipse_morph_rows<false>(whole, h, half, e0, e1, inner.data(), scratch);
    ellipse_morph_rows<true>(RowSpan{inner.data(), e0, w}, h, half, y0, y1, closed.data(), scratch);
    for (int y = y0; y < y1; ++y) {
        const std::uint8_t* s = src.ptr<std::uint8_t>(y);
        const std::uint8_t* o = opened.data() + static_cast<std::size_t>(y - y0) * uw;
        const std::uint8_t* c = closed.data() + static_cast<std::size_t>(y - y0) * uw;
        std::uint8_t* out = hat.ptr<std::uint8_t>(y);
        for (int x = 0; x < w; ++x) {
            // Soustractions saturées, comme MORPH_TOPHAT / MORPH_BLACKHAT.
            const std::uint8_t white = s[x] > o[x] ? static_cast<std::uint8_t>(s[x] - o[x]) : 0;
            const std::uint8_t black = c[x] > s[x] ? static_cast<std::uint8_t>(c[x] - s[x]) : 0;
            out[x] = std::max(white, black);
        }
    }
}

// Chapeaux des trois plans Lab pour un élément : par bandes de lignes et par plan en parallèle
// (chaque tâche écrit ses lignes de son plan), repli sur OpenCV si l'élément n'est pas
// décomposable.
void lab_hats(const std::vector<cv::Mat>& planes, const cv::Mat& kernel,
              std::array<cv::Mat, 3>& hat) {
    const auto half = ellipse_half_widths(kernel);
    if (!half) {
        parallel_for(hat.size(), [&](std::size_t c) {
            cv::Mat black;
            cv::Mat white;
            cv::morphologyEx(planes[c], black, cv::MORPH_BLACKHAT, kernel);
            cv::morphologyEx(planes[c], white, cv::MORPH_TOPHAT, kernel);
            hat[c] = cv::max(black, white);
        });
        return;
    }
    const int h = planes.front().rows;
    for (auto& m : hat) {
        m.create(h, planes.front().cols, CV_8U);
    }
    constexpr int kBandRows = 64;
    const int bands = (h + kBandRows - 1) / kBandRows;
    parallel_for(static_cast<std::size_t>(bands) * hat.size(), [&](std::size_t task) {
        const auto c = task % hat.size();
        const int y0 = static_cast<int>(task / hat.size()) * kBandRows;
        ellipse_hat_rows(planes[c], *half, y0, std::min(h, y0 + kBandRows), hat[c]);
    });
}

std::vector<int> kernel_diameters(int max_width_px) {
    // Un noyau de diamètre d ne remplit qu'un trait de largeur <= d - 2 de façon fiable (cercle
    // discret, anticrénelage) : le plus grand noyau vérifie d >= max_width_px + 2.
    std::vector<int> scales{3};
    int d = 3;
    while (d < max_width_px + 2) {
        d = 2 * d - 1;
        scales.push_back(d);
    }
    return scales;
}

} // namespace

Result<FineStructureMap> detect_fine_structures(const image::Image& img,
                                                const FineStructureOptions& options) {
    if (img.empty() || img.width <= 0 || img.height <= 0 ||
        img.rgba.size() <
            static_cast<std::size_t>(img.width) * static_cast<std::size_t>(img.height) * 4) {
        return fail(ErrorCategory::UserInput, "Aucune image pour la détection des traits fins");
    }
    if (options.max_width_px < 1 || options.max_width_px > 32 || options.low_contrast <= 0.0 ||
        options.high_contrast < options.low_contrast || options.min_length_px < 1 ||
        options.ridge_side_ratio <= 0.0 || options.ridge_side_ratio > 1.0) {
        return fail(ErrorCategory::UserInput, "Options de détection des traits fins invalides");
    }

    const int w = img.width;
    const int h = img.height;
    const auto pixelCount = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);

    cv::Mat rgb(h, w, CV_8UC3);
    std::vector<std::uint8_t> opaque(pixelCount, 0);
    for (int y = 0; y < h; ++y) {
        auto* dst = rgb.ptr<std::uint8_t>(y);
        for (int x = 0; x < w; ++x) {
            const std::uint8_t* px =
                &img.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
                           static_cast<std::size_t>(x)) *
                          4];
            dst[x * 3 + 0] = px[0];
            dst[x * 3 + 1] = px[1];
            dst[x * 3 + 2] = px[2];
            opaque[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
                   static_cast<std::size_t>(x)] = px[3] >= kAlphaOpaque ? 1 : 0;
        }
    }
    cv::Mat lab;
    cv::cvtColor(rgb, lab, cv::COLOR_RGB2Lab);
    std::vector<cv::Mat> planes;
    cv::split(lab, planes);

    const auto isOpaque = [&](int x, int y) {
        return opaque[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
                      static_cast<std::size_t>(x)] != 0;
    };

    const float low = static_cast<float>(options.low_contrast);
    const float high = static_cast<float>(options.high_contrast);
    const float halfContrast = 0.5f * low;
    const auto ratio = static_cast<float>(options.ridge_side_ratio);

    // Candidats (>= seuil bas, crête validée) et germes (>= seuil haut), au plus petit noyau qui
    // répond : un trait fin n'est pas « repris » par un noyau plus large.
    std::vector<std::uint8_t> candidate(pixelCount, 0);
    std::vector<std::uint8_t> seed(pixelCount, 0);
    std::vector<std::uint8_t> widthOf(pixelCount, 0);
    std::vector<float> response(pixelCount, 0.0f);

    for (const int d : kernel_diameters(options.max_width_px)) {
        const cv::Mat kernel = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(d, d));
        std::array<cv::Mat, 3> hat;
        {
            const auto bytes = planes.front().total() * hat.size();
            const pipeline_profile::Scope profile(pipeline_profile::Stage::Morphology,
                                                  bytes + kernel.total(), bytes, 2 * hat.size());
            lab_hats(planes, kernel, hat);
        }
        const int reachFar = d - 1;
        const int reachNear = std::max(2, reachFar / 2 + 1);
        const std::array<int, 2> reaches{reachFar, reachNear};
        constexpr std::array<std::array<int, 2>, 4> kDirs{{{1, 0}, {0, 1}, {1, 1}, {1, -1}}};

        // Une tâche par ligne : lit des données constantes (hat, lab, opaque), n'écrit que dans les
        // cases de sa ligne -- même résultat quel que soit le nombre de fils.
        parallel_for(static_cast<std::size_t>(h), [&](std::size_t row) {
            const int y = static_cast<int>(row);
            const auto* hl = hat[0].ptr<std::uint8_t>(y);
            const auto* ha = hat[1].ptr<std::uint8_t>(y);
            const auto* hb = hat[2].ptr<std::uint8_t>(y);
            for (int x = 0; x < w; ++x) {
                const std::size_t i = static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
                                      static_cast<std::size_t>(x);
                if (opaque[i] == 0 || candidate[i] != 0) {
                    continue;
                }
                const float dl = static_cast<float>(hl[x]) * kLScale;
                const float da = static_cast<float>(ha[x]);
                const float db = static_cast<float>(hb[x]);
                const float resp = std::sqrt(dl * dl + da * da + db * db);
                if (resp < low) {
                    continue;
                }
                bool ridge = false;
                for (const int reach : reaches) {
                    for (const auto& dir : kDirs) {
                        const int x1 = x + dir[0] * reach;
                        const int y1 = y + dir[1] * reach;
                        const int x2 = x - dir[0] * reach;
                        const int y2 = y - dir[1] * reach;
                        if (x1 < 0 || x1 >= w || x2 < 0 || x2 >= w || y1 < 0 || y1 >= h || y2 < 0 ||
                            y2 >= h || !isOpaque(x1, y1) || !isOpaque(x2, y2)) {
                            continue;
                        }
                        const float d1 = delta_e(lab, x, y, x1, y1);
                        const float d2 = delta_e(lab, x, y, x2, y2);
                        if (d1 < halfContrast || d2 < halfContrast) {
                            continue;
                        }
                        // Le centre est hors de l'axe des deux côtés (pas une rampe) : un trait.
                        if (delta_e(lab, x1, y1, x2, y2) <= ratio * (d1 + d2)) {
                            ridge = true;
                            break;
                        }
                    }
                    if (ridge) {
                        break;
                    }
                }
                if (!ridge) {
                    continue;
                }
                candidate[i] = 1;
                response[i] = resp;
                widthOf[i] = static_cast<std::uint8_t>(reachFar);
                seed[i] = resp >= high ? 1 : 0;
            }
        });
    }

    // Hystérésis : composantes 8-connexes des candidats, retenues si elles contiennent un germe et
    // ne sont pas trop courtes. (Les aplats gardent leur 4-connexité : seul le masque de traits est
    // relié en diagonale.)
    FineStructureMap map;
    map.width = w;
    map.height = h;
    map.mask.assign(pixelCount, 0);
    map.confidence.assign(pixelCount, 0);
    map.width_px.assign(pixelCount, 0);

    cv::Mat candMat(h, w, CV_8U);
    for (int y = 0; y < h; ++y) {
        auto* out = candMat.ptr<std::uint8_t>(y);
        for (int x = 0; x < w; ++x) {
            out[x] = candidate[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
                               static_cast<std::size_t>(x)] != 0
                         ? 255
                         : 0;
        }
    }
    cv::Mat labels;
    cv::Mat stats;
    cv::Mat centroids;
    const int n = cv::connectedComponentsWithStats(candMat, labels, stats, centroids, 8, CV_32S);
    std::vector<std::uint8_t> hasSeed(static_cast<std::size_t>(n), 0);
    for (int y = 0; y < h; ++y) {
        const int* lab32 = labels.ptr<int>(y);
        for (int x = 0; x < w; ++x) {
            if (lab32[x] > 0 && seed[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
                                     static_cast<std::size_t>(x)] != 0) {
                hasSeed[static_cast<std::size_t>(lab32[x])] = 1;
            }
        }
    }
    // Largeur moyenne (borne du noyau) de chaque composante : un trait est plus long que large. Le
    // bout arrondi d'un gros aplat (coin que la fermeture arrondit) répond comme un trait épais et
    // court : il est écarté par cette exigence de longueur >= largeur.
    std::vector<std::uint64_t> widthSum(static_cast<std::size_t>(n), 0);
    for (int y = 0; y < h; ++y) {
        const int* lab32 = labels.ptr<int>(y);
        for (int x = 0; x < w; ++x) {
            if (lab32[x] > 0) {
                widthSum[static_cast<std::size_t>(lab32[x])] +=
                    widthOf[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
                            static_cast<std::size_t>(x)];
            }
        }
    }
    std::vector<std::uint8_t> keep(static_cast<std::size_t>(n), 0);
    for (int c = 1; c < n; ++c) {
        if (hasSeed[static_cast<std::size_t>(c)] == 0) {
            continue;
        }
        const int extent =
            std::max(stats.at<int>(c, cv::CC_STAT_WIDTH), stats.at<int>(c, cv::CC_STAT_HEIGHT));
        const auto area = static_cast<std::uint64_t>(stats.at<int>(c, cv::CC_STAT_AREA));
        const int meanWidth = static_cast<int>(widthSum[static_cast<std::size_t>(c)] / area);
        if (extent < std::max(options.min_length_px, meanWidth)) {
            ++map.rejected_short;
            continue;
        }
        keep[static_cast<std::size_t>(c)] = 1;
        ++map.component_count;
    }
    for (int y = 0; y < h; ++y) {
        const int* lab32 = labels.ptr<int>(y);
        for (int x = 0; x < w; ++x) {
            if (lab32[x] <= 0 || keep[static_cast<std::size_t>(lab32[x])] == 0) {
                continue;
            }
            const std::size_t i = static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
                                  static_cast<std::size_t>(x);
            map.mask[i] = 1;
            map.width_px[i] = widthOf[i];
            map.confidence[i] = static_cast<std::uint8_t>(
                std::clamp(std::lround(255.0f * response[i] / (2.0f * high)), 1L, 255L));
            ++map.pixel_count;
            if (seed[i] != 0) {
                ++map.seed_count;
            }
        }
    }
    return map;
}

namespace detail {

std::vector<std::uint8_t> ellipse_hat_for_test(const std::vector<std::uint8_t>& plane, int width,
                                               int height, int diameter, bool opencv_reference) {
    cv::Mat src(height, width, CV_8U);
    std::copy(plane.begin(), plane.end(), src.ptr<std::uint8_t>(0));
    const cv::Mat kernel =
        cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(diameter, diameter));
    cv::Mat hat;
    if (opencv_reference) {
        cv::Mat black;
        cv::Mat white;
        cv::morphologyEx(src, black, cv::MORPH_BLACKHAT, kernel);
        cv::morphologyEx(src, white, cv::MORPH_TOPHAT, kernel);
        hat = cv::max(black, white);
    } else {
        const auto half = ellipse_half_widths(kernel);
        if (!half) {
            return {}; // élément non décomposable : le test le signale
        }
        hat.create(height, width, CV_8U);
        ellipse_hat_rows(src, *half, 0, height, hat);
    }
    return {hat.ptr<std::uint8_t>(0), hat.ptr<std::uint8_t>(0) + plane.size()};
}

} // namespace detail

} // namespace openstitch::segmentation
