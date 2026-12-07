// SPDX-License-Identifier: Apache-2.0
#include "openstitch/vectorization/vectorize.hpp"

#include "openstitch/core/parallel.hpp"
#include "openstitch/core/pipeline_profile.hpp"

#include <atomic>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <optional>

#include <algorithm>
#include <cmath>

#include "openstitch/geometry/boolean.hpp"
#include "openstitch/geometry/clean.hpp"
#include "openstitch/geometry/curve_fit.hpp"
#include "openstitch/geometry/measure.hpp"
#include "openstitch/geometry/simplify.hpp"

namespace openstitch::vectorization {

namespace {

// Frontière de pixel -> coordonnées physiques (µm), origine au centre de
// l'image, Y vers le haut (le repère du modèle, ADR-003).
geometry::PathNode to_model(const cv::Point& px, int width, int height, double mmPerPx) {
    const double xMm = (static_cast<double>(px.x) - width / 2.0) * mmPerPx;
    const double yMm = (height / 2.0 - static_cast<double>(px.y)) * mmPerPx;
    return geometry::PathNode{
        Vec2um{Micrometers{static_cast<std::int32_t>(std::lround(xMm * 1000.0))},
               Micrometers{static_cast<std::int32_t>(std::lround(yMm * 1000.0))}},
        geometry::NodeType::Corner, std::nullopt, std::nullopt};
}

// Géométrie d'analyse de lignes médianes, distincte de la surface exacte.
// Les composantes dégénérées sont déléguées au squelette sur pixels natifs.
Result<std::vector<geometry::PathSet>> centerline_geometry(const cv::Mat& mask, int x0, int y0,
                                                           const segmentation::Segmentation& seg,
                                                           const VectorizeOptions& options,
                                                           const TaskContext& task) {
    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(mask, contours, cv::RETR_CCOMP, cv::CHAIN_APPROX_SIMPLE, cv::Point(x0, y0));
    if (task.cancelled()) {
        return cancelled_error();
    }
    std::vector<geometry::Path> raw;
    raw.reserve(contours.size());
    const double scale = options.mm_per_px.value;
    for (const auto& contour : contours) {
        if (task.cancelled()) {
            return cancelled_error();
        }
        if (contour.size() < 3) {
            continue;
        }
        geometry::Path path;
        path.closed = true;
        path.nodes.reserve(contour.size());
        for (const auto& pt : contour) {
            const double x = (pt.x + 0.5 - seg.width / 2.0) * scale * 1000.0;
            const double y = (seg.height / 2.0 - pt.y - 0.5) * scale * 1000.0;
            geometry::PathNode node;
            node.pos = {{static_cast<std::int32_t>(std::lround(x))},
                        {static_cast<std::int32_t>(std::lround(y))}};
            node.type = geometry::NodeType::Corner;
            path.nodes.push_back(node);
        }
        double perimeter = 0.0;
        for (std::size_t i = 0; i < path.nodes.size(); ++i) {
            perimeter += length_um(path.nodes[(i + 1) % path.nodes.size()].pos - path.nodes[i].pos);
        }
        const auto tol = static_cast<std::int32_t>(
            std::min(static_cast<double>(options.simplify_tolerance.value), perimeter / 16.0));
        raw.push_back(geometry::simplify(path, Micrometers{tol}));
    }
    auto sets = geometry::clean_to_path_sets(raw);
    if (task.cancelled()) {
        return cancelled_error();
    }
    if (!sets) {
        return std::unexpected(sets.error());
    }
    if (sets->empty()) {
        return fail(ErrorCategory::OperationImpossible, "Aucune surface pour la ligne médiane");
    }
    return sets;
}

// L'union peut conserver les extrémités de rectangles le long d'un bord droit.
void remove_collinear_nodes(geometry::Path& path) {
    const auto first = path.nodes.front().pos;
    auto previous = path.nodes.back().pos;
    std::size_t kept = 0;
    for (std::size_t i = 0; i < path.nodes.size(); ++i) {
        const auto current = path.nodes[i].pos;
        const auto next = i + 1 < path.nodes.size() ? path.nodes[i + 1].pos : first;
        const bool straight = (previous.x == current.x && current.x == next.x) ||
                              (previous.y == current.y && current.y == next.y);
        if (!straight) {
            path.nodes[kept++] = path.nodes[i];
        }
        previous = current;
    }
    path.nodes.resize(kept);
}

double total_area_um2(const std::vector<geometry::PathSet>& sets) {
    double area = 0.0;
    for (const auto& set : sets) {
        area += geometry::path_set_area_um2(set);
    }
    return area;
}

// Garde-fous de l'ajustement sur un contour de pixels : écart moyen au contour exact (en pixels,
// rapporté au périmètre) et part de surface déplacée. Un escalier lissé reste sous 0,25 px.
constexpr double kMaxMeanDeviationPx = 0.4;
constexpr double kMaxAreaShare = 0.08;
// Au-delà de 0,4 px, l'écart moyen admis suit la tolérance demandée.
constexpr double kMeanDeviationShare = 0.25;
constexpr double kToleranceStep = 0.7;

// Tolérance suivante à essayer : par pas, le plancher toujours essayé en dernier, puis 0.
double next_tolerance(double tolerance, double floor) {
    return tolerance > floor ? std::max(floor, tolerance * kToleranceStep) : 0.0;
}
// Sous cette tolérance, les courbes ne font que suivre les marches : on garde l'exact.
constexpr double kMinCurveTolerancePx = 0.75;
// Sous un demi-pixel, la simplification ne retire plus aucune marche.
constexpr double kMinSimplifyTolerancePx = 0.5;

geometry::PathSet fit_set(const geometry::PathSet& exact, double toleranceUm, double pixelUm) {
    const auto length = [](const geometry::Path& path) {
        return geometry::path_length_um(path, Micrometers{100});
    };
    double perimeter = length(exact.outer);
    for (const auto& hole : exact.holes) {
        perimeter += length(hole);
    }
    const double maxArea = kMaxAreaShare * geometry::path_set_area_um2(exact);
    // Tolérance trop forte pour cette forme (trait fin, petit détail) : la réduire par petits pas,
    // pour que demander plus de lissage ne redonne jamais un contour plus chargé.
    for (double tolerance = toleranceUm; tolerance >= kMinCurveTolerancePx * pixelUm;
         tolerance = next_tolerance(tolerance, kMinCurveTolerancePx * pixelUm)) {
        const double budget = std::min(
            std::max(kMaxMeanDeviationPx * pixelUm, kMeanDeviationShare * tolerance) * perimeter,
            maxArea);
        const auto fit = [&](const geometry::Path& path) {
            const auto bounded =
                static_cast<std::int32_t>(std::max(1.0, std::min(tolerance, length(path) / 16.0)));
            return geometry::fit_curves(path, {.tolerance = Micrometers{bounded}});
        };
        geometry::PathSet curved;
        curved.outer = fit(exact.outer);
        for (const auto& hole : exact.holes) {
            curved.holes.push_back(fit(hole));
        }
        const auto grown = geometry::difference_polygons({curved}, {exact});
        const auto lost = geometry::difference_polygons({exact}, {curved});
        if (grown && lost && total_area_um2(*grown) + total_area_um2(*lost) <= budget) {
            return curved;
        }
    }
    return exact;
}

// Douglas-Peucker borné par `toleranceUm`. La tolérance demandée est un écart voulu : le
// garde-fou ne protège que la forme elle-même (surface, morceaux, trous).
geometry::PathSet simplify_set(const geometry::PathSet& exact, double toleranceUm, double pixelUm) {
    const double budget = kMaxAreaShare * geometry::path_set_area_um2(exact);
    for (double tolerance = toleranceUm; tolerance >= kMinSimplifyTolerancePx * pixelUm;
         tolerance = next_tolerance(tolerance, kMinSimplifyTolerancePx * pixelUm)) {
        const auto reduce = [&](const geometry::Path& path) {
            const double length = geometry::path_length_um(path, Micrometers{100});
            return geometry::simplify(
                path, Micrometers{static_cast<std::int32_t>(std::min(tolerance, length / 16.0))});
        };
        geometry::PathSet reduced;
        reduced.outer = reduce(exact.outer);
        for (const auto& hole : exact.holes) {
            reduced.holes.push_back(reduce(hole));
        }
        // Nettoyage : une simplification qui coupe la forme ou perd un trou est refusée.
        const auto clean = geometry::union_polygons({reduced});
        if (!clean || clean->size() != 1 || clean->front().holes.size() != exact.holes.size()) {
            continue;
        }
        const auto grown = geometry::difference_polygons(*clean, {exact});
        const auto lost = geometry::difference_polygons({exact}, *clean);
        if (grown && lost && total_area_um2(*grown) + total_area_um2(*lost) <= budget) {
            return clean->front();
        }
    }
    return exact;
}

} // namespace

void simplify_pixel_contours(std::vector<geometry::PathSet>& sets, Micrometers tolerance,
                             Millimeters mm_per_px) {
    if (tolerance.value <= 0) {
        return;
    }
    for (auto& set : sets) {
        set = simplify_set(set, static_cast<double>(tolerance.value), mm_per_px.value * 1000.0);
    }
}

void fit_pixel_curves(std::vector<geometry::PathSet>& sets, Micrometers tolerance,
                      Millimeters mm_per_px) {
    if (tolerance.value <= 0) {
        return;
    }
    for (auto& set : sets) {
        set = fit_set(set, static_cast<double>(tolerance.value), mm_per_px.value * 1000.0);
    }
}

bool is_overlap_grown_contour(const std::vector<geometry::PathSet>& current,
                              const std::vector<geometry::PathSet>& raw, Micrometers max_band) {
    const double rawArea = total_area_um2(raw);
    if (rawArea <= 0.0 || total_area_um2(current) <= rawArea * 1.03) {
        return false;
    }
    double perimeter = 0.0;
    for (const auto& set : raw) {
        perimeter += geometry::path_length_um(set.outer, Micrometers{100});
        for (const auto& hole : set.holes) {
            perimeter += geometry::path_length_um(hole, Micrometers{100});
        }
    }
    const double budget = perimeter * static_cast<double>(max_band.value);
    const auto grown = geometry::difference_polygons(current, raw);
    const auto missing = geometry::difference_polygons(raw, current);
    if (!grown || !missing) {
        return false;
    }
    return total_area_um2(*grown) <= budget && total_area_um2(*missing) <= budget;
}

Result<std::vector<geometry::PathSet>> vectorize_region(const segmentation::Segmentation& seg,
                                                        RegionId id,
                                                        const VectorizeOptions& options) {
    return vectorize_region(seg, id, options, TaskContext{});
}

namespace {

Result<std::vector<geometry::PathSet>>
vectorize_impl(const segmentation::Segmentation& seg, RegionId id, const VectorizeOptions& options,
               const TaskContext& task, const RegionPixelIndex* index, bool centerline = false) {
    const pipeline_profile::Scope profile(pipeline_profile::Stage::Vectorize);
    if (task.cancelled()) {
        return cancelled_error();
    }
    if (seg.find(id) == nullptr) {
        return fail(ErrorCategory::Internal, "Région introuvable",
                    "vectorize id=" + std::to_string(id.value));
    }
    if (options.mm_per_px.value <= 0.0) {
        return fail(ErrorCategory::Internal, "Résolution de travail invalide");
    }

    // Limiter le masque à la boîte englobante de la région.
    const auto label = static_cast<std::uint32_t>(id.value);
    const auto width = static_cast<std::size_t>(seg.width);
    int minX = seg.width, minY = seg.height, maxX = -1, maxY = -1;
    cv::Mat mask;
    int x0 = 0;
    int y0 = 0;
    const int margin = centerline ? 1 : 0;
    if (index != nullptr && index->matches(seg)) {
        // Voie indexée : coût proportionnel aux pixels de la région (HP-PERF-024).
        const auto px = index->pixels(label);
        for (const std::uint32_t p : px) {
            const int x = static_cast<int>(p % width);
            const int y = static_cast<int>(p / width);
            minX = std::min(minX, x);
            maxX = std::max(maxX, x);
            minY = std::min(minY, y);
            maxY = std::max(maxY, y);
        }
        if (maxX < 0) {
            return fail(ErrorCategory::Internal, "La région n'a produit aucun contour");
        }
        x0 = minX - margin;
        y0 = minY - margin;
        mask = cv::Mat(maxY - minY + 1 + 2 * margin, maxX - minX + 1 + 2 * margin, CV_8U,
                       cv::Scalar(0));
        for (const std::uint32_t p : px) {
            const int x = static_cast<int>(p % width);
            const int y = static_cast<int>(p / width);
            mask.ptr<std::uint8_t>(y - y0)[x - x0] = 255;
        }
        if (task.cancelled()) {
            return cancelled_error();
        }
    } else {
        for (int y = 0; y < seg.height; ++y) {
            if ((y % 32) == 0 && task.cancelled()) {
                return cancelled_error();
            }
            const std::uint32_t* row = seg.labels.data() + static_cast<std::size_t>(y) * width;
            for (int x = 0; x < seg.width; ++x) {
                if (row[x] == label) {
                    minX = std::min(minX, x);
                    maxX = std::max(maxX, x);
                    minY = std::min(minY, y);
                    maxY = y;
                }
            }
        }
        if (maxX < 0) {
            return fail(ErrorCategory::Internal, "La région n'a produit aucun contour");
        }
        x0 = minX - margin;
        y0 = minY - margin;
        mask = cv::Mat(maxY - minY + 1 + 2 * margin, maxX - minX + 1 + 2 * margin, CV_8U,
                       cv::Scalar(0));
        for (int y = minY; y <= maxY; ++y) {
            if ((y % 32) == 0 && task.cancelled()) {
                return cancelled_error();
            }
            const std::uint32_t* row = seg.labels.data() + static_cast<std::size_t>(y) * width;
            auto* dst = mask.ptr<std::uint8_t>(y - y0);
            for (int x = minX; x <= maxX; ++x) {
                if (row[x] == label) {
                    dst[x - x0] = 255;
                }
            }
        }
    }
    if (centerline) {
        return centerline_geometry(mask, x0, y0, seg, options, task);
    }
    // Chaque segment horizontal couvre des cellules entières. Prolonger les
    // rectangles quand le même segment se répète sur la ligne suivante.
    std::vector<geometry::Path> rectangles;
    struct Run {
        int begin;
        int end;
        std::size_t rectangle;
    };
    std::vector<Run> previousRow;
    std::vector<Run> currentRow;
    const auto corner = [&](int x, int y) {
        return to_model(cv::Point{x + x0, y + y0}, seg.width, seg.height, options.mm_per_px.value);
    };
    for (int y = 0; y < mask.rows; ++y) {
        if (task.cancelled()) {
            return cancelled_error();
        }
        const auto* row = mask.ptr<std::uint8_t>(y);
        auto previous = previousRow.begin();
        for (int x = 0; x < mask.cols;) {
            if (row[x] == 0) {
                ++x;
                continue;
            }
            const int begin = x++;
            while (x < mask.cols && row[x] != 0) {
                ++x;
            }
            while (previous != previousRow.end() && previous->begin < begin) {
                ++previous;
            }
            if (previous != previousRow.end() && previous->begin == begin && previous->end == x) {
                auto& nodes = rectangles[previous->rectangle].nodes;
                nodes[2] = corner(x, y + 1);
                nodes[3] = corner(begin, y + 1);
                currentRow.push_back(*previous);
            } else {
                currentRow.push_back({begin, x, rectangles.size()});
                geometry::Path rectangle;
                rectangle.closed = true;
                rectangle.nodes = {corner(begin, y), corner(x, y), corner(x, y + 1),
                                   corner(begin, y + 1)};
                rectangles.push_back(std::move(rectangle));
            }
        }
        previousRow.swap(currentRow);
        currentRow.clear();
    }

    if (task.cancelled()) {
        return cancelled_error();
    }
    auto sets = geometry::union_nonzero(rectangles);
    if (task.cancelled()) {
        return cancelled_error();
    }
    if (!sets) {
        return std::unexpected(sets.error());
    }
    if (sets->empty()) {
        return fail(ErrorCategory::OperationImpossible,
                    "La région est trop petite pour produire une forme vectorielle exploitable");
    }
    for (auto& set : *sets) {
        if (task.cancelled()) {
            return cancelled_error();
        }
        remove_collinear_nodes(set.outer);
        for (auto& hole : set.holes) {
            remove_collinear_nodes(hole);
        }
    }
    if (task.cancelled()) {
        return cancelled_error();
    }
    const bool curves = options.curve_tolerance.value > 0;
    if (curves || (options.simplify_polygons && options.simplify_tolerance.value > 0)) {
        // Région « de détail » (zones peintes) : tolérance réduite.
        double factor = 1.0;
        if (options.detail_mask != nullptr && options.detail_mask->matches(seg.width, seg.height)) {
            std::uint64_t weight = 0;
            std::uint64_t pixels = 0;
            for (int y = 0; y < mask.rows; ++y) {
                for (int x = 0; x < mask.cols; ++x) {
                    if (mask.ptr<std::uint8_t>(y)[x] != 0) {
                        weight +=
                            options.detail_mask->weights[static_cast<std::size_t>(y + y0) * width +
                                                         static_cast<std::size_t>(x + x0)];
                        ++pixels;
                    }
                }
            }
            if (pixels > 0 && weight >= 128ULL * pixels) {
                factor = std::clamp(options.detail_tolerance_factor, 0.05, 1.0);
            }
        }
        const auto base = curves ? options.curve_tolerance : options.simplify_tolerance;
        const Micrometers tolerance{
            static_cast<std::int32_t>(std::lround(static_cast<double>(base.value) * factor))};
        if (curves) {
            fit_pixel_curves(*sets, tolerance, options.mm_per_px);
        } else {
            simplify_pixel_contours(*sets, tolerance, options.mm_per_px);
        }
    }
    return sets;
}

} // namespace

RegionPixelIndex::RegionPixelIndex(const segmentation::Segmentation& seg)
    : width_(seg.width), height_(seg.height), labelCount_(seg.labels.size()) {
    std::uint32_t maxLabel = 0;
    for (const std::uint32_t l : seg.labels) {
        maxLabel = std::max(maxLabel, l);
    }
    offsets_.assign(static_cast<std::size_t>(maxLabel) + 2, 0);
    for (const std::uint32_t l : seg.labels) {
        if (l != 0) {
            ++offsets_[l + 1];
        }
    }
    for (std::size_t i = 1; i < offsets_.size(); ++i) {
        offsets_[i] += offsets_[i - 1];
    }
    pixels_.resize(offsets_.back());
    std::vector<std::uint32_t> cursor(offsets_.begin(), offsets_.end() - 1);
    for (std::size_t p = 0; p < seg.labels.size(); ++p) {
        const std::uint32_t l = seg.labels[p];
        if (l != 0) {
            pixels_[cursor[l]++] = static_cast<std::uint32_t>(p);
        }
    }
}

bool RegionPixelIndex::matches(const segmentation::Segmentation& seg) const {
    return seg.width == width_ && seg.height == height_ && seg.labels.size() == labelCount_;
}

std::span<const std::uint32_t> RegionPixelIndex::pixels(std::uint32_t label) const {
    if (label == 0 || static_cast<std::size_t>(label) + 1 >= offsets_.size()) {
        return {};
    }
    return {pixels_.data() + offsets_[label], offsets_[label + 1] - offsets_[label]};
}

Result<std::vector<geometry::PathSet>> vectorize_region(const segmentation::Segmentation& seg,
                                                        RegionId id,
                                                        const VectorizeOptions& options,
                                                        const TaskContext& task) {
    return vectorize_impl(seg, id, options, task, nullptr);
}

Result<std::vector<geometry::PathSet>> vectorize_region(const segmentation::Segmentation& seg,
                                                        RegionId id,
                                                        const VectorizeOptions& options,
                                                        const TaskContext& task,
                                                        const RegionPixelIndex& index) {
    return vectorize_impl(seg, id, options, task, &index);
}

std::vector<Result<std::vector<geometry::PathSet>>>
vectorize_regions(const segmentation::Segmentation& seg, const std::vector<RegionId>& ids,
                  const VectorizeOptions& options) {
    return vectorize_regions(seg, ids, options, TaskContext{});
}

namespace {

std::vector<Result<std::vector<geometry::PathSet>>>
vectorize_many(const segmentation::Segmentation& seg, const std::vector<RegionId>& ids,
               const VectorizeOptions& options, const TaskContext& task, bool centerline) {
    task.report(0, ids.size());
    const RegionPixelIndex index(seg); // une passe, partagée en lecture seule
    std::atomic<std::size_t> completed{0};
    // Result<T> n'est pas constructible par défaut : cases optionnelles remplies en parallèle.
    std::vector<std::optional<Result<std::vector<geometry::PathSet>>>> slots(ids.size());
    parallel_for(ids.size(), [&](std::size_t i) {
        slots[i] = vectorize_impl(seg, ids[i], options, task, &index, centerline);
        task.report(completed.fetch_add(1, std::memory_order_relaxed) + 1, ids.size());
    });
    std::vector<Result<std::vector<geometry::PathSet>>> out;
    out.reserve(ids.size());
    for (auto& slot : slots) {
        out.push_back(std::move(*slot));
    }
    return out;
}

} // namespace

std::vector<Result<std::vector<geometry::PathSet>>>
vectorize_regions(const segmentation::Segmentation& seg, const std::vector<RegionId>& ids,
                  const VectorizeOptions& options, const TaskContext& task) {
    return vectorize_many(seg, ids, options, task, false);
}

std::vector<Result<std::vector<geometry::PathSet>>>
centerline_analysis_regions(const segmentation::Segmentation& seg, const std::vector<RegionId>& ids,
                            Millimeters mm_per_px, Micrometers tolerance) {
    const VectorizeOptions options{mm_per_px, tolerance};
    return vectorize_many(seg, ids, options, TaskContext{}, true);
}

} // namespace openstitch::vectorization
