// SPDX-License-Identifier: Apache-2.0
// Choix du meilleur auto-satin : coud chaque méthode, compare ce qui se voit, garde la plus propre.
#include "openstitch/project_ops/auto_satin_service.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <limits>
#include <numbers>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "openstitch/auto_satin/branch_split.hpp"
#include "openstitch/auto_satin/edge_pairing.hpp"
#include "openstitch/auto_satin/satin_strategy.hpp"
#include "openstitch/core/parallel.hpp"
#include "openstitch/geometry/smooth.hpp"
#include "openstitch/project_ops/satin_dir_guides.hpp"
#include "openstitch/stitch/sequence.hpp"
#include "openstitch/stitch_generation/auto_satin_engine.hpp"
#include "openstitch/stitch_generation/overrides.hpp"

namespace openstitch::project_ops {

namespace {

constexpr double kLongStitchMm = 7.0; // au-delà, le fil accroche et le satin se fractionne

} // namespace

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

// Contours lissés d'un escalier de pixels ; inchangés si ce n'en est pas un.
std::vector<geometry::PathSet> smooth_staircase(const std::vector<geometry::PathSet>& paths) {
    const auto step = pixel_step_um(paths);
    if (!step) {
        return paths;
    }
    // 1,2 pixel : en dessous, l'ajustement suit les marches (`geometry::CurveFitOptions`).
    const auto tolerance = static_cast<std::int32_t>(std::min(1.2 * *step, 500.0));
    std::vector<geometry::PathSet> out;
    for (const auto& set : paths) {
        out.push_back(geometry::smooth_path_set(set, Micrometers{tolerance}));
    }
    return out;
}

// Branches latérales séparées de leur tronc ; inchangés si aucune jonction ne s'y prête.
std::vector<geometry::PathSet> split_junctions(const std::vector<geometry::PathSet>& paths) {
    std::vector<geometry::PathSet> out;
    for (const auto& set : paths) {
        auto pieces = auto_satin::split_branches(set);
        std::move(pieces.begin(), pieces.end(), std::back_inserter(out));
    }
    return out;
}

// Seul ce satin utilise la forme, et rien ne la verrouille.
bool contour_is_free(const document::Project& project, const document::VectorObject& shape) {
    const auto users = std::count_if(
        project.embroidery_objects.begin(), project.embroidery_objects.end(),
        [&](const document::EmbroideryObject& e) { return e.source_vector == shape.id; });
    return users == 1 && !project.shapeEditLocked(shape.id);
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
    const auto is_clean = [](const AutoSatinPlan& plan) {
        return plan.visual && stitch_analysis::satin_defects(*plan.visual).empty();
    };
    // Garde le meilleur satin de `source` s'il se voit ; `frank` : seulement s'il est sans défaut
    // ou deux fois moins grave.
    const auto consider = [&](const document::Project& source, bool frank) {
        auto best = plan_best_auto_satin(source, shape->id, request);
        if (!best || !best->accepted || look_severity(*best) + kSameLook > to_beat ||
            (frank && !is_clean(*best) && 2.0 * look_severity(*best) > to_beat)) {
            return false;
        }
        to_beat = look_severity(*best);
        kept = std::move(*best);
        return true;
    };
    consider(project, false);
    if (!contour_is_free(project, *shape)) {
        return kept;
    }
    // Des marches de pixels ou une jonction cassent les colonnes quelle que soit la méthode. Lisser
    // des marches rend le dessin voulu ; le découper le change, et doit donc apporter un gain
    // franc.
    const auto retouch = [&](std::vector<geometry::PathSet> contour, bool frank) {
        if (contour == shape->paths || (kept && is_clean(*kept))) {
            return;
        }
        document::VectorObject retouched = *shape;
        retouched.paths = contour;
        if (consider(solo_project(project, std::move(retouched)), frank)) {
            kept->restored_contour = std::move(contour);
        }
    };
    const auto smooth = smooth_staircase(shape->paths);
    retouch(smooth, false);
    retouch(split_junctions(smooth), true);
    if (smooth != shape->paths) {
        retouch(split_junctions(shape->paths), true);
    }
    return kept;
}

} // namespace openstitch::project_ops
