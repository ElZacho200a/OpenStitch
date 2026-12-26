// SPDX-License-Identifier: Apache-2.0
#include "openstitch/segmentation/stroke_split.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <opencv2/imgproc.hpp>

namespace openstitch::segmentation {

namespace {

void recount(Segmentation& seg) {
    for (auto& slot : seg.region_slots) {
        if (slot) {
            slot->pixel_count = 0;
        }
    }
    for (const std::uint32_t l : seg.labels) {
        if (l != 0 && seg.region_slots[l - 1]) {
            ++seg.region_slots[l - 1]->pixel_count;
        }
    }
    for (auto& slot : seg.region_slots) {
        if (slot && slot->pixel_count == 0) {
            slot.reset();
        }
    }
}

} // namespace

StrokeSplit split_strokes(const Segmentation& seg, std::array<std::uint8_t, 3> rgb,
                          const StrokeSplitOptions& options) {
    StrokeSplit out;
    const int w = seg.width;
    const int h = seg.height;
    if (w <= 0 || h <= 0 ||
        seg.labels.size() != static_cast<std::size_t>(w) * static_cast<std::size_t>(h)) {
        return out;
    }
    std::vector<char> wanted(seg.region_slots.size() + 1, 0);
    for (std::size_t s = 0; s < seg.region_slots.size(); ++s) {
        wanted[s + 1] = seg.region_slots[s] && seg.region_slots[s]->rgb == rgb ? 1 : 0;
    }
    // Bord noir d'un pixel : le bord de l'image borne la couleur comme un voisin, sinon un cadre
    // collé au bord paraîtrait deux fois plus épais.
    cv::Mat mask(h + 2, w + 2, CV_8U, cv::Scalar(0));
    for (int y = 0; y < h; ++y) {
        auto* row = mask.ptr<std::uint8_t>(y + 1);
        for (int x = 0; x < w; ++x) {
            if (wanted[seg.labels[static_cast<std::size_t>(y) * w + x]] != 0) {
                row[x + 1] = 255;
                ++out.colour_pixels;
            }
        }
    }
    if (out.colour_pixels == 0) {
        return out;
    }
    if (options.min_hole_width_px > 0.0) {
        const cv::Mat gaps = ~mask;
        cv::Mat gapDepth;
        cv::distanceTransform(gaps, gapDepth, cv::DIST_L2, cv::DIST_MASK_PRECISE);
        cv::Mat labels;
        const int count = cv::connectedComponents(gaps, labels, 4, CV_32S);
        std::vector<float> deepest(static_cast<std::size_t>(count), 0.0F);
        for (int y = 0; y < labels.rows; ++y) {
            for (int x = 0; x < labels.cols; ++x) {
                auto& d = deepest[static_cast<std::size_t>(labels.at<int>(y, x))];
                d = std::max(d, gapDepth.at<float>(y, x));
            }
        }
        const int outside = labels.at<int>(0, 0); // le cadre ajouté : jamais un trou
        for (int y = 0; y < labels.rows; ++y) {
            for (int x = 0; x < labels.cols; ++x) {
                const int l = labels.at<int>(y, x);
                if (l != 0 && l != outside &&
                    2.0 * deepest[static_cast<std::size_t>(l)] - 1.0 < options.min_hole_width_px) {
                    mask.at<std::uint8_t>(y, x) = 255;
                }
            }
        }
    }
    cv::Mat depth; // distance au bord de la couleur
    cv::distanceTransform(mask, depth, cv::DIST_L2, cv::DIST_MASK_PRECISE);

    // Cœur des parties larges, puis la même matière alentour jusqu'aux coins (un coin droit est à
    // 1,41 rayon du cœur) : une surface garde ses coins, seuls les traits qui la quittent restent.
    const double radius = std::max(1.0, options.max_width_px / 2.0);
    cv::Mat notCore = depth < radius;
    cv::Mat wide(mask.size(), CV_8U, cv::Scalar(0));
    if (cv::countNonZero(notCore) < static_cast<int>(notCore.total())) {
        cv::Mat toCore;
        cv::distanceTransform(notCore, toCore, cv::DIST_L2, cv::DIST_MASK_PRECISE);
        const cv::Mat near = (toCore <= 1.5 * radius) & mask;
        cv::Mat labels;
        const int count = cv::connectedComponents(near, labels, 8, CV_32S);
        std::vector<char> hasCore(static_cast<std::size_t>(count), 0);
        for (int y = 0; y < labels.rows; ++y) {
            for (int x = 0; x < labels.cols; ++x) {
                if (notCore.at<std::uint8_t>(y, x) == 0) {
                    hasCore[static_cast<std::size_t>(labels.at<int>(y, x))] = 1;
                }
            }
        }
        for (int y = 0; y < labels.rows; ++y) {
            for (int x = 0; x < labels.cols; ++x) {
                const int l = labels.at<int>(y, x);
                if (l != 0 && hasCore[static_cast<std::size_t>(l)] != 0) {
                    wide.at<std::uint8_t>(y, x) = 255;
                }
            }
        }
    }

    const cv::Mat thin = mask & ~wide;
    cv::Mat labels;
    cv::Mat stats;
    cv::Mat centroids;
    const int count = cv::connectedComponentsWithStats(thin, labels, stats, centroids, 8, CV_32S);
    std::vector<double> widest(static_cast<std::size_t>(count), 0.0);
    for (int y = 0; y < labels.rows; ++y) {
        for (int x = 0; x < labels.cols; ++x) {
            auto& v = widest[static_cast<std::size_t>(labels.at<int>(y, x))];
            v = std::max(v, static_cast<double>(depth.at<float>(y, x)));
        }
    }
    std::vector<char> kept(static_cast<std::size_t>(count), 0);
    bool any = false;
    for (int c = 1; c < count; ++c) {
        const double area = stats.at<int>(c, cv::CC_STAT_AREA);
        // Largeur d'une bande de demi-épaisseur `widest` (un trait d'un pixel : profondeur 1).
        const double width = std::max(1.0, 2.0 * widest[static_cast<std::size_t>(c)] - 1.0);
        const double elongation = area / (width * width);
        const double needed =
            width > options.wide_width_px ? options.wide_min_elongation : options.min_elongation;
        if (elongation >= needed && area / width >= options.min_length_px) {
            kept[static_cast<std::size_t>(c)] = 1;
            any = true;
        }
    }
    if (!any) {
        return out;
    }
    out.strokes.assign(seg.labels.size(), 0);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if (kept[static_cast<std::size_t>(labels.at<int>(y + 1, x + 1))] != 0) {
                out.strokes[static_cast<std::size_t>(y) * w + x] = 1;
                ++out.stroke_pixels;
            }
        }
    }
    return out;
}

void fill_under_strokes(Segmentation& seg, const std::vector<char>& strokes) {
    if (strokes.size() != seg.labels.size() || strokes.empty()) {
        return;
    }
    cv::Mat pending(seg.height, seg.width, CV_8U);
    for (int y = 0; y < seg.height; ++y) {
        for (int x = 0; x < seg.width; ++x) {
            pending.at<std::uint8_t>(y, x) =
                strokes[static_cast<std::size_t>(y) * seg.width + x] != 0 ? 255 : 0;
        }
    }
    if (cv::countNonZero(pending) == static_cast<int>(pending.total())) {
        std::fill(seg.labels.begin(), seg.labels.end(), 0U);
        recount(seg);
        return;
    }
    cv::Mat distance;
    cv::Mat nearest;
    cv::distanceTransform(pending, distance, nearest, cv::DIST_L2, cv::DIST_MASK_5,
                          cv::DIST_LABEL_PIXEL);
    std::vector<std::uint32_t> labelOf(seg.labels.size() + 1, 0);
    for (int y = 0; y < seg.height; ++y) {
        for (int x = 0; x < seg.width; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * seg.width + x;
            if (strokes[i] == 0) {
                labelOf[static_cast<std::size_t>(nearest.at<int>(y, x))] = seg.labels[i];
            }
        }
    }
    for (int y = 0; y < seg.height; ++y) {
        for (int x = 0; x < seg.width; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * seg.width + x;
            if (strokes[i] != 0) {
                seg.labels[i] = labelOf[static_cast<std::size_t>(nearest.at<int>(y, x))];
            }
        }
    }
    recount(seg);
}

std::size_t dissolve_edge_blends(Segmentation& seg, double max_width_px) {
    using Rgb = std::array<std::uint8_t, 3>;
    const int w = seg.width;
    const int h = seg.height;
    if (w <= 0 || h <= 0 ||
        seg.labels.size() != static_cast<std::size_t>(w) * static_cast<std::size_t>(h)) {
        return 0;
    }
    const auto at = [&](int x, int y) { return seg.labels[static_cast<std::size_t>(y) * w + x]; };
    // Contacts de chaque région, par couleur voisine, et pixels de bord.
    std::vector<std::map<Rgb, std::size_t>> contacts(seg.region_slots.size() + 1);
    cv::Mat inside(h, w, CV_8U, cv::Scalar(255));
    const auto touch = [&](int x0, int y0, int x1, int y1) {
        const std::uint32_t a = at(x0, y0);
        const std::uint32_t b = at(x1, y1);
        if (a == b) {
            return;
        }
        inside.at<std::uint8_t>(y0, x0) = 0;
        inside.at<std::uint8_t>(y1, x1) = 0;
        if (a != 0 && b != 0 && seg.region_slots[a - 1] && seg.region_slots[b - 1]) {
            ++contacts[a][seg.region_slots[b - 1]->rgb];
            ++contacts[b][seg.region_slots[a - 1]->rgb];
        }
    };
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if (x + 1 < w) {
                touch(x, y, x + 1, y);
            }
            if (y + 1 < h) {
                touch(x, y, x, y + 1);
            }
        }
    }
    cv::Mat depth;
    cv::distanceTransform(inside, depth, cv::DIST_L2, cv::DIST_MASK_PRECISE);
    std::vector<float> deepest(seg.region_slots.size() + 1, 0.0F);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            deepest[at(x, y)] = std::max(deepest[at(x, y)], depth.at<float>(y, x));
        }
    }
    std::vector<char> blend(seg.region_slots.size() + 1, 0);
    std::size_t removed = 0;
    for (std::size_t s = 0; s < seg.region_slots.size(); ++s) {
        const auto& slot = seg.region_slots[s];
        if (!slot || 2.0 * deepest[s + 1] + 1.0 > max_width_px) {
            continue;
        }
        // Les deux couleurs les plus touchées, qui doivent faire l'essentiel du contour.
        std::array<std::pair<std::size_t, Rgb>, 2> top{};
        std::size_t total = 0;
        for (const auto& [rgb, n] : contacts[s + 1]) {
            total += n;
            if (n > top[0].first) {
                top[1] = top[0];
                top[0] = {n, rgb};
            } else if (n > top[1].first) {
                top[1] = {n, rgb};
            }
        }
        if (top[1].first * 5 < total || (top[0].first + top[1].first) * 4 < total * 3) {
            continue;
        }
        double along = 0.0;
        double span = 0.0;
        for (int c = 0; c < 3; ++c) {
            const double pq = static_cast<double>(top[1].second[c]) - top[0].second[c];
            along += pq * (static_cast<double>(slot->rgb[c]) - top[0].second[c]);
            span += pq * pq;
        }
        if (span < 1.0) {
            continue;
        }
        const double t = along / span;
        double off = 0.0;
        for (int c = 0; c < 3; ++c) {
            const double p = top[0].second[c];
            const double gap = slot->rgb[c] - (p + t * (top[1].second[c] - p));
            off += gap * gap;
        }
        if (t > 0.05 && t < 0.95 && off < 45.0 * 45.0) {
            blend[s + 1] = 1;
            ++removed;
        }
    }
    if (removed > 0) {
        std::vector<char> mask(seg.labels.size(), 0);
        for (std::size_t i = 0; i < mask.size(); ++i) {
            mask[i] = blend[seg.labels[i]];
        }
        fill_under_strokes(seg, mask);
    }
    return removed;
}

std::size_t merge_same_colour_neighbours(Segmentation& seg) {
    std::vector<std::uint32_t> parent(seg.region_slots.size() + 1);
    std::iota(parent.begin(), parent.end(), 0U);
    const auto root = [&parent](std::uint32_t l) {
        while (parent[l] != l) {
            parent[l] = parent[parent[l]];
            l = parent[l];
        }
        return l;
    };
    std::size_t merged = 0;
    const auto join = [&](std::uint32_t a, std::uint32_t b) {
        if (a == b || a == 0 || b == 0 || !seg.region_slots[a - 1] || !seg.region_slots[b - 1] ||
            seg.region_slots[a - 1]->rgb != seg.region_slots[b - 1]->rgb) {
            return;
        }
        const std::uint32_t ra = root(a);
        const std::uint32_t rb = root(b);
        if (ra != rb) {
            parent[std::max(ra, rb)] = std::min(ra, rb);
            ++merged;
        }
    };
    for (int y = 0; y < seg.height; ++y) {
        for (int x = 0; x < seg.width; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * seg.width + x;
            if (x + 1 < seg.width) {
                join(seg.labels[i], seg.labels[i + 1]);
            }
            if (y + 1 < seg.height) {
                join(seg.labels[i], seg.labels[i + static_cast<std::size_t>(seg.width)]);
            }
        }
    }
    if (merged > 0) {
        for (auto& l : seg.labels) {
            l = root(l);
        }
        recount(seg);
    }
    return merged;
}

} // namespace openstitch::segmentation
