// SPDX-License-Identifier: Apache-2.0
// Service auto-satin Qt-free : équivalent de `MainWindow::stitchParamsForType` (type « satin »),
// `previewAutoSatin` et `pristineSatinContour` du bureau. Aucun algorithme n'est réimplémenté :
// contour brut = `vectorization::vectorize_region`, colonnes =
// `auto_satin::generate_satin`, statut = `auto_satin::analyze_region`.
#include "openstitch/project_ops/auto_satin_service.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

#include "openstitch/auto_satin/auto_satin.hpp"
#include "openstitch/auto_satin/edge_pairing.hpp"
#include "openstitch/auto_satin/satin_strategy.hpp"
#include "openstitch/auto_satin/skeleton_satin.hpp"
#include "openstitch/core/parallel.hpp"
#include "openstitch/geometry/boolean.hpp"
#include "openstitch/geometry/smooth.hpp"
#include "openstitch/project_ops/satin_dir_guides.hpp"
#include "openstitch/stitch/sequence.hpp"
#include "openstitch/stitch_generation/auto_satin_engine.hpp"
#include "openstitch/stitch_generation/overrides.hpp"
#include "openstitch/vectorization/vectorize.hpp"

namespace openstitch::project_ops {

namespace {

constexpr double kLongStitchMm = 7.0; // au-delà, le fil accroche et le satin se fractionne

void add_message(std::vector<std::string>& messages, const std::string& message) {
    if (std::find(messages.begin(), messages.end(), message) == messages.end()) {
        messages.push_back(message);
    }
}

// Contour brut de la région source (sans le recouvrement des tatamis voisins) : même règle que
// `MainWindow::pristineSatinContour`. Absent si la région n'est plus disponible, si le contour
// courant n'est pas sensiblement plus grand (moins de 3 %), ou si la vectorisation échoue
// (dans ce cas un message le dit : jamais silencieux).
std::optional<std::vector<geometry::PathSet>> pristine_contour(const document::Project& project,
                                                               const document::VectorObject& vector,
                                                               std::vector<std::string>& messages) {
    const auto* source = project.findImageSource(vector.source_image);
    if (!vector.source_region || source == nullptr || !source->segmentation) {
        return std::nullopt;
    }
    vectorization::VectorizeOptions options;
    options.mm_per_px = source->mm_per_px;
    const auto raw =
        vectorization::vectorize_region(*source->segmentation, *vector.source_region, options);
    if (!raw) {
        add_message(messages, "contour brut de la région non rétabli : " + raw.error().message);
        return std::nullopt;
    }
    if (raw->empty()) {
        return std::nullopt;
    }
    // Seul un contour élargi par le recouvrement des tatamis (bande fine) est ramené à celui de
    // la région ; une forme fusionnée ou retouchée est gardée telle quelle.
    if (!vectorization::is_overlap_grown_contour(vector.paths, *raw)) {
        return std::nullopt;
    }
    return *raw;
}

bool any_message_contains(const std::vector<std::string>& messages, const std::string& needle) {
    return std::any_of(messages.begin(), messages.end(),
                       [&](const std::string& m) { return m.find(needle) != std::string::npos; });
}

// Raison structurée + piste de correction d'un refus. Les opérations citées existent dans le
// registre (`break_apart`, `split`, `set_geometry`, `remove_holes`, `set_stitch_type`).
void explain_refusal(AutoSatinPlan& plan,
                     const std::optional<auto_satin::SatinabilityReport>& report) {
    if (report) {
        plan.min_width_mm = report->minimum_width_mm;
        plan.max_width_mm = report->maximum_width_mm;
        plan.branch_count = report->branch_count;
        plan.junction_count = report->junction_count;
    }
    const std::string fallback =
        "ou passer l'objet en remplissage directionnel via `set_stitch_type` "
        "(type=directional) ou tatami";
    if (any_message_contains(plan.messages, "se coupe lui-même")) {
        plan.reason_code = "self_intersecting_contour";
        plan.suggestion = "Le contour se recoupe : séparer les branches avec `split` ou "
                          "`break_apart`, ou redessiner un contour simple via `set_geometry`, " +
                          fallback + ".";
    } else if (any_message_contains(plan.messages, "contour trop complexe")) {
        plan.reason_code = "contour_too_complex";
        plan.suggestion = "Contour trop riche en segments : le simplifier via `set_geometry`, "
                          "ou découper l'objet avec `split`, " +
                          fallback + ".";
    } else if (!report) {
        plan.reason_code = "engine_no_column";
        plan.suggestion = "Aucune colonne construite : essayer une autre `strategy`, "
                          "`compact_axis`=true pour une forme compacte, " +
                          fallback + ".";
    } else if (report->hole_count > 0) {
        plan.reason_code = "has_holes";
        plan.suggestion = "La région contient des trous : les retirer avec `remove_holes`, ou "
                          "séparer l'objet avec `split`, " +
                          fallback + ".";
    } else if (report->status == auto_satin::SatinabilityStatus::RequiresDecomposition) {
        plan.reason_code = "branched_shape";
        plan.suggestion = "Forme branchée (" + std::to_string(report->junction_count) +
                          " jonction(s)) : séparer les branches avec `split`, ou simplifier le "
                          "contour via `set_geometry`, " +
                          fallback + ".";
    } else if (report->status == auto_satin::SatinabilityStatus::Ambiguous) {
        plan.reason_code = "compact_shape";
        plan.suggestion = "Forme compacte, direction ambiguë : relancer `auto_satin` avec "
                          "compact_axis=true, " +
                          fallback + ".";
    } else if (report->status == auto_satin::SatinabilityStatus::Unsuitable &&
               report->maximum_width_mm > 0.0 && report->maximum_width_mm < 0.8) {
        plan.reason_code = "too_narrow";
        plan.suggestion = "Région trop étroite pour un satin (< 0,8 mm) : utiliser un contour "
                          "(`set_stitch_type` type=running) ou élargir la forme via "
                          "`set_geometry`.";
    } else if (report->maximum_width_mm > 12.0) {
        plan.reason_code = "width_out_of_range";
        plan.suggestion = "Largeur hors plage satin (> 12 mm) : découper l'objet en bandes avec "
                          "`split`, " +
                          fallback + ".";
    } else if (report->status == auto_satin::SatinabilityStatus::Unsuitable) {
        plan.reason_code = "invalid_geometry";
        plan.suggestion = "Géométrie invalide ou dégénérée : la redéfinir via `set_geometry`.";
    } else {
        plan.reason_code = "engine_no_column";
        plan.suggestion =
            "Aucune colonne construite : essayer une autre `strategy`, " + fallback + ".";
    }
}

} // namespace

Result<AutoSatinPlan> plan_auto_satin(const document::Project& project, ObjectId vector_object,
                                      const AutoSatinPlanRequest& request) {
    const document::VectorObject* current = project.findObject(vector_object);
    if (current == nullptr) {
        return fail(ErrorCategory::UserInput,
                    "objet vectoriel " + std::to_string(vector_object.value) + " introuvable");
    }

    AutoSatinPlan plan;
    plan.params = request.base;
    if (request.spacing) {
        plan.params.spacing = *request.spacing;
    }
    plan.params.compact_axis = request.compact_axis;
    plan.params.strategy = request.strategy;
    plan.params.sweep_angle = request.sweep_angle;
    plan.params.guides = request.guides;

    if (current->paths.empty()) {
        plan.refusal = "Aucun contour source pour construire le satin.";
        plan.reason_code = "no_source_contour";
        plan.suggestion = "L'objet n'a pas de contour : le définir via `set_geometry`.";
        plan.refusal += " [reason_code=" + plan.reason_code + "] Suggestion : " + plan.suggestion;
        return plan;
    }

    // Le satin suit la région telle que segmentée, pas le contour agrandi par le recouvrement
    // des tatamis voisins (sinon il déborde de sa zone).
    const std::vector<geometry::PathSet>* source_paths = &current->paths;
    if (request.use_pristine_contour) {
        plan.restored_contour = pristine_contour(project, *current, plan.messages);
        if (plan.restored_contour) {
            source_paths = &*plan.restored_contour;
        }
    }

    auto engine = stitch_generation::auto_satin_engine(plan.params);
    engine.measure_coverage = true;
    double area_sum = 0.0;
    double covered_sum = 0.0;
    double uncovered_mm2 = 0.0;
    int orphan_guides = 0;
    double thread_sum = 0.0;
    double largest_area = -1.0;
    std::string status = "Indéterminé";
    std::optional<auto_satin::SatinabilityReport> largest_report;
    const auto analysis_params = auto_satin::stable_skeleton_analysis();
    // Planning and the diagnostic report use the same raster/graph. Reuse
    // them within this operation rather than running Zhang-Suen twice.
    const auto_satin::SkeletonCacheScope analysisCache;

    for (const auto& set : *source_paths) {
        const auto res = auto_satin::generate_satin(set, engine);
        if (!res) {
            add_message(plan.messages, res.error().message);
            continue;
        }
        plan.columns += res->columns.size();
        const auto metrics = auto_satin::measure_result(*res);
        plan.max_crossing_mm = std::max(plan.max_crossing_mm, metrics.max_crossing_mm);
        plan.crossing_pairs += static_cast<std::size_t>(metrics.crossing_pairs);
        plan.outside_threads +=
            request.strategy == document::AutoSatinStrategy::Directional
                ? static_cast<std::size_t>(std::max(0, res->diagnostics.outside_samples))
                : 0U;
        orphan_guides += res->diagnostics.orphan_guides;
        const double thread_mm = metrics.mean_crossing_mm * metrics.crossings;
        thread_sum += thread_mm;
        plan.pinched_ratio += metrics.pinched_ratio * thread_mm;
        plan.slant_ratio += metrics.slant_ratio * thread_mm;
        for (const auto& m : res->diagnostics.messages) {
            add_message(plan.messages, m);
        }
        double area = std::abs(geometry::signed_area_um2(set.outer));
        for (const auto& hole : set.holes) {
            area -= std::abs(geometry::signed_area_um2(hole));
        }
        area = std::max(area, 0.0) / 1e6; // mm²
        if (res->diagnostics.coverage_measured) {
            area_sum += area;
            covered_sum += area * res->diagnostics.coverage_ratio;
            uncovered_mm2 += res->diagnostics.uncovered_area_mm2;
        }
        // Statut de satinabilité du plus grand morceau (celui qui décide de l'allure du satin).
        if (area > largest_area) {
            const auto analysis = auto_satin::analyze_region(set, analysis_params);
            if (analysis) {
                largest_area = area;
                status = auto_satin::to_string(analysis->report.status);
                largest_report = analysis->report;
            } else {
                add_message(plan.messages,
                            "satinabilité non évaluée : " + analysis.error().message);
            }
        }
    }
    plan.satinability_status = status;
    if (thread_sum > 0.0) {
        plan.pinched_ratio /= thread_sum;
        plan.slant_ratio /= thread_sum;
    }

    if (area_sum > 0.0) {
        plan.coverage_measured = true;
        plan.coverage_ratio = covered_sum / area_sum;
    }
    if (orphan_guides > 0) {
        add_message(plan.messages,
                    std::to_string(orphan_guides) + " guide(s) trop loin de l'axe, ignoré(s)");
    }
    if (plan.coverage_measured && uncovered_mm2 >= 1.0) {
        add_message(plan.messages, std::to_string(static_cast<int>(std::lround(uncovered_mm2))) +
                                       " mm² resteraient sans point");
    }

    if (plan.columns == 0) {
        // Refus nommé, jamais contourné par une géométrie de moindre qualité.
        std::string reasons;
        for (const auto& m : plan.messages) {
            if (!reasons.empty()) {
                reasons += " ; ";
            }
            reasons += m;
        }
        plan.refusal = "Aucune colonne satin n'a pu être construite pour cette région : " +
                       (reasons.empty() ? std::string("forme non exploitable") : reasons);
        explain_refusal(plan, largest_report);
        plan.refusal += " [reason_code=" + plan.reason_code + "] Suggestion : " + plan.suggestion;
        plan.accepted = false;
        return plan;
    }
    plan.accepted = true;
    return plan;
}

double auto_satin_score(const AutoSatinPlan& plan) {
    double score = 100.0 * plan.coverage_ratio;
    score -= 4.0 * static_cast<double>(plan.columns > 0 ? plan.columns - 1 : 0);
    score -= 5.0 * std::max(0.0, plan.max_crossing_mm - kLongStitchMm);
    score -= 2.0 * static_cast<double>(plan.crossing_pairs + plan.outside_threads);
    // Allure : à couverture voisine, un éventail ou des fils couchés le long de la forme se voient
    // plus qu'un point de couverture. L'inclinaison normale d'une forme en coin reste gratuite.
    constexpr double kFreeSlant = 0.25;
    score -= 10.0 * plan.pinched_ratio;
    score -= 10.0 * std::max(0.0, plan.slant_ratio - kFreeSlant);
    return score;
}

std::optional<stitch_analysis::SatinVisual>
satin_look(const std::vector<stitch::StitchCommand>& commands,
           const std::vector<geometry::PathSet>& shape, const document::AutoSatinParams& params) {
    auto visual = stitch_analysis::satin_visual(commands, shape);
    if (visual && params.jagged != document::SatinJagged::None) {
        visual->gap_mm = 0.0;
    }
    return visual;
}

namespace {

// Écart de gravité sous lequel deux satins se valent à l'œil (un défaut franc vaut 1 ou plus).
constexpr double kSameLook = 0.25;

// Projet réduit à une forme, avec les finitions et le tissu du projet.
document::Project solo_project(const document::Project& project, document::VectorObject shape) {
    document::Project solo;
    solo.finishing = project.finishing;
    solo.fabric = project.fabric;
    solo.vector_objects.push_back(std::move(shape));
    return solo;
}

// Mesure les points que l'objet donnerait, cousu seul.
std::optional<stitch_analysis::SatinVisual> sewn_visual(const document::Project& project,
                                                        const document::VectorObject& shape,
                                                        const document::AutoSatinParams& params) {
    document::Project solo = solo_project(project, shape);
    document::EmbroideryObject satin;
    satin.id = shape.id;
    satin.source_vector = shape.id;
    satin.params = params;
    solo.embroidery_objects.push_back(std::move(satin));
    const auto sequence = stitch_generation::effective_sequence(solo);
    if (!sequence) {
        return std::nullopt;
    }
    const auto commands = stitch::commands_by_object(*sequence);
    const auto it = commands.find(shape.id.value);
    return it == commands.end() ? std::nullopt : satin_look(it->second, shape.paths, params);
}

// Plan accepté, avec la mesure de ses points.
Result<AutoSatinPlan> plan_and_sew(const document::Project& project, ObjectId vector_object,
                                   const AutoSatinPlanRequest& request) {
    auto plan = plan_auto_satin(project, vector_object, request);
    if (plan && plan->accepted) {
        document::VectorObject shape = *project.findObject(vector_object);
        if (plan->restored_contour) {
            shape.paths = *plan->restored_contour;
        }
        plan->visual = sewn_visual(project, shape, plan->params);
    }
    return plan;
}

// Gravité d'un plan (0 = rien à redire). Une colonne de plus est un saut et une reprise visibles ;
// un fil trop long se fractionne et se lit comme un tatami.
double look_severity(const AutoSatinPlan& plan) {
    constexpr double kColumnCost = 0.1;
    constexpr double kLongCost = 0.1;   // par mm au-delà de `kLongStitchMm`
    constexpr double kUnmeasured = 1e3; // aucun fil mesurable
    const double extra = plan.columns > 1 ? static_cast<double>(plan.columns - 1) : 0.0;
    return (plan.visual ? stitch_analysis::satin_severity(*plan.visual) : kUnmeasured) +
           kColumnCost * extra + kLongCost * std::max(0.0, plan.max_crossing_mm - kLongStitchMm);
}

// Forme d'un seul morceau cousue d'un seul tenant, bords appariés ; absent si elle ne s'y prête
// pas.
std::optional<AutoSatinPlan> plan_paired_edges(const document::Project& project,
                                               ObjectId vector_object,
                                               const AutoSatinPlanRequest& request,
                                               const std::vector<geometry::PathSet>& contour) {
    if (contour.size() != 1) {
        return std::nullopt; // un barreau n'appartient qu'à un morceau
    }
    document::AutoSatinParams probe = request.base;
    if (request.spacing) {
        probe.spacing = *request.spacing;
    }
    AutoSatinPlanRequest attempt = request;
    attempt.strategy = document::AutoSatinStrategy::Directional;
    attempt.compact_axis = false;
    attempt.guides.clear();
    std::uint32_t id = 0;
    for (const auto& bar :
         auto_satin::pair_edges(contour.front(), stitch_generation::auto_satin_engine(probe))) {
        auto guide = make_satin_dir_bar(bar.a, bar.b, ++id, document::GuideOrigin::Automatic);
        if (!guide) {
            return std::nullopt;
        }
        attempt.guides.push_back(std::move(*guide));
    }
    if (attempt.guides.empty()) {
        return std::nullopt;
    }
    auto plan = plan_and_sew(project, vector_object, attempt);
    if (!plan || !plan->accepted) {
        return std::nullopt;
    }
    return std::move(*plan);
}

// Toutes les façons de coudre la forme, dans l'ordre de préférence à allure égale.
std::vector<AutoSatinPlanRequest> satin_attempts(const AutoSatinPlanRequest& request) {
    using S = document::AutoSatinStrategy;
    std::vector<AutoSatinPlanRequest> out;
    const auto add = [&](S strategy, bool compact, std::optional<Angle> sweep) {
        out.push_back(request);
        out.back().strategy = strategy;
        out.back().compact_axis = compact;
        out.back().sweep_angle = sweep;
    };
    for (const S strategy : {S::Skeleton, S::ParallelSweep, S::MedialAxis, S::Guided}) {
        add(strategy, false, request.sweep_angle);
    }
    add(S::Skeleton, true, request.sweep_angle);
    // L'angle automatique du balayage peut coucher les fils sur un bord.
    for (int k = 0; k < 12 && !request.sweep_angle; ++k) {
        add(S::ParallelSweep, false, Angle{k * std::numbers::pi / 12.0});
    }
    return out;
}

} // namespace

Result<AutoSatinPlan> plan_best_auto_satin(const document::Project& project, ObjectId vector_object,
                                           const AutoSatinPlanRequest& asked) {
    // Des barreaux automatiques viennent d'un calcul précédent : ils ne contraignent pas celui-ci.
    AutoSatinPlanRequest request = asked;
    std::erase_if(request.guides, [](const document::AutoSatinGuide& g) {
        return g.bar_end && g.origin == document::GuideOrigin::Automatic;
    });
    const auto attempts = satin_attempts(request);
    // Chaque essai lit le projet constant et écrit sa case ; le choix est séquentiel.
    std::vector<std::optional<Result<AutoSatinPlan>>> trials(attempts.size());
    parallel_for(attempts.size(), [&](std::size_t i) {
        trials[i] = plan_and_sew(project, vector_object, attempts[i]);
    });
    std::vector<AutoSatinPlan> plans;
    for (const auto& trial : trials) {
        if (*trial && (*trial)->accepted) {
            plans.push_back(**trial);
        }
    }
    if (plans.empty()) {
        return std::move(*trials.front());
    }
    const auto look_less = [](const AutoSatinPlan& a, const AutoSatinPlan& b) {
        return look_severity(a) < look_severity(b);
    };
    const auto& cleanest = *std::min_element(plans.begin(), plans.end(), look_less);
    if ((look_severity(cleanest) >= 1.0 || cleanest.columns >= kChoppedColumns) &&
        request.guides.empty()) {
        const auto* shape = project.findObject(vector_object);
        if (auto paired = plan_paired_edges(project, vector_object, request,
                                            cleanest.restored_contour ? *cleanest.restored_contour
                                                                      : shape->paths)) {
            plans.push_back(std::move(*paired));
        }
    }
    // Une méthode qui laisse à nu ce qu'une autre couvre n'est jamais « la meilleure ».
    constexpr double kCoverageMargin = 0.10;
    double best_coverage = 0.0;
    for (const auto& plan : plans) {
        best_coverage = std::max(best_coverage, plan.coverage_ratio);
    }
    std::erase_if(plans, [&](const AutoSatinPlan& plan) {
        return plan.coverage_ratio < best_coverage - kCoverageMargin;
    });
    const double lowest = look_severity(*std::min_element(plans.begin(), plans.end(), look_less));
    const AutoSatinPlan* best = nullptr;
    for (const auto& plan : plans) {
        if (look_severity(plan) <= lowest + kSameLook &&
            (best == nullptr || auto_satin_score(plan) >= auto_satin_score(*best) + 1.0)) {
            best = &plan;
        }
    }
    return *best;
}

namespace {

// Pas des marches d'un contour resté en escalier de pixels ; absent si le contour n'en est pas un.
std::optional<double> pixel_step_um(const std::vector<geometry::PathSet>& paths) {
    std::size_t edges = 0;
    std::size_t aligned = 0;
    double step = std::numeric_limits<double>::infinity();
    const auto scan = [&](const geometry::Path& ring) {
        for (std::size_t i = 0; i < ring.nodes.size(); ++i) {
            const Vec2um d = ring.nodes[(i + 1) % ring.nodes.size()].pos - ring.nodes[i].pos;
            const double dx = std::abs(static_cast<double>(d.x.value));
            const double dy = std::abs(static_cast<double>(d.y.value));
            ++edges;
            if (std::min(dx, dy) <= 1.0 && std::max(dx, dy) >= 50.0) {
                ++aligned;
                step = std::min(step, std::max(dx, dy));
            }
        }
    };
    for (const auto& set : paths) {
        scan(set.outer);
        std::for_each(set.holes.begin(), set.holes.end(), scan);
    }
    constexpr std::size_t kMinEdges = 12; // une croix ou un L dessinés restent tels quels
    return edges > kMinEdges && 10 * aligned >= 9 * edges ? std::optional(step) : std::nullopt;
}

// Contour lissé d'un escalier de pixels, que seul ce satin utilise et que rien ne verrouille.
std::optional<std::vector<geometry::PathSet>>
smoothed_staircase(const document::Project& project, const document::VectorObject& shape) {
    const auto users = std::count_if(
        project.embroidery_objects.begin(), project.embroidery_objects.end(),
        [&](const document::EmbroideryObject& e) { return e.source_vector == shape.id; });
    const auto step = pixel_step_um(shape.paths);
    if (!step || users != 1 || project.shapeEditLocked(shape.id)) {
        return std::nullopt;
    }
    // 1,2 pixel : en dessous, l'ajustement suit les marches (`geometry::CurveFitOptions`).
    const auto tolerance = static_cast<std::int32_t>(std::min(1.2 * *step, 500.0));
    std::vector<geometry::PathSet> out;
    for (const auto& set : shape.paths) {
        out.push_back(geometry::smooth_path_set(set, Micrometers{tolerance}));
    }
    return out;
}

} // namespace

Result<std::optional<AutoSatinPlan>>
plan_satin_improvement(const document::Project& project, const document::EmbroideryObject& object) {
    const auto* params = std::get_if<document::AutoSatinParams>(&object.params);
    const auto* shape = project.findObject(object.source_vector);
    if (params == nullptr || shape == nullptr) {
        return fail(ErrorCategory::UserInput,
                    "objet " + std::to_string(object.id.value) + " : auto-satin attendu");
    }
    const bool guided =
        std::any_of(params->guides.begin(), params->guides.end(), [](const auto& guide) {
            return guide.origin == document::GuideOrigin::Manual;
        });
    if (guided) {
        return std::nullopt;
    }
    AutoSatinPlanRequest request;
    request.base = *params;
    request.strategy = params->strategy;
    request.compact_axis = params->compact_axis;
    request.sweep_angle = params->sweep_angle;
    request.guides = params->guides;
    request.use_pristine_contour = false; // le contour posé fait foi
    const auto now = plan_and_sew(project, shape->id, request);
    if (!now) {
        return std::unexpected(now.error());
    }
    if (now->visual && stitch_analysis::satin_defects(*now->visual).empty()) {
        return std::nullopt;
    }
    std::optional<AutoSatinPlan> kept;
    double to_beat = look_severity(*now);
    const auto consider = [&](const document::Project& source,
                              std::optional<std::vector<geometry::PathSet>> contour) {
        auto best = plan_best_auto_satin(source, shape->id, request);
        if (best && best->accepted && look_severity(*best) + kSameLook <= to_beat) {
            to_beat = look_severity(*best);
            best->restored_contour = std::move(contour);
            kept = std::move(*best);
        }
    };
    consider(project, std::nullopt);
    // Des marches de pixels laissent des coins nus et cassent les colonnes, quelle que soit la
    // méthode : le contour lissé n'est gardé que s'il se voit.
    if (auto smooth = to_beat >= 1.0 ? smoothed_staircase(project, *shape) : std::nullopt) {
        document::VectorObject smoothed = *shape;
        smoothed.paths = *smooth;
        consider(solo_project(project, std::move(smoothed)), std::move(smooth));
    }
    return kept;
}

std::optional<SatinWidth> satin_width(const document::Project& project, ObjectId vector_object) {
    const document::VectorObject* vector = project.findObject(vector_object);
    if (vector == nullptr || vector->paths.empty()) {
        return std::nullopt;
    }
    const geometry::PathSet* largest = nullptr;
    double largest_area = -1.0;
    for (const auto& set : vector->paths) {
        const double area = std::abs(geometry::signed_area_um2(set.outer));
        if (area > largest_area) {
            largest_area = area;
            largest = &set;
        }
    }
    const auto analysis =
        auto_satin::analyze_region(*largest, auto_satin::stable_skeleton_analysis());
    if (!analysis) {
        return std::nullopt;
    }
    const auto& r = analysis->report;
    return SatinWidth{r.mean_width_mm, r.minimum_width_mm, r.maximum_width_mm, r.is_elongated};
}

} // namespace openstitch::project_ops
