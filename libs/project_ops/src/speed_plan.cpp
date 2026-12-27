// SPDX-License-Identifier: Apache-2.0
#include "openstitch/project_ops/speed_plan.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <map>
#include <optional>
#include <type_traits>
#include <unordered_map>
#include <variant>

#include "openstitch/commands/composite_command.hpp"
#include "openstitch/commands/finishing_commands.hpp"
#include "openstitch/commands/project_commands.hpp"
#include "openstitch/optimization/path_plan.hpp"
#include "openstitch/stitch/sequence.hpp"
#include "openstitch/stitch/timing.hpp"
#include "openstitch/stitch_generation/footprint.hpp"
#include "openstitch/stitch_generation/overrides.hpp"

namespace openstitch::project_ops {

namespace {

using document::EmbroideryObject;
using document::Project;
using stitch::CommandType;
using stitch::StitchCommand;
using stitch::StitchPass;

// --- Mesure ----------------------------------------------------------------------------------

struct Measured {
    SpeedMetrics metrics;
    stitch::StitchSequence sequence;
    std::unordered_map<std::uint64_t, double> seconds_by_object;
    std::size_t dirty{0}; // objets retouchés dont les retouches ne s'appliquent plus
};

Result<Measured> measure(const Project& project, const TaskContext& task) {
    // La progression rapportée est celle des étapes du plan, pas celle de chaque génération.
    TaskContext inner;
    inner.stop = task.stop;
    auto sequence = stitch_generation::effective_sequence(project, inner);
    if (!sequence) {
        return std::unexpected(sequence.error());
    }
    Measured m;
    m.sequence = std::move(*sequence);
    const auto stats = stitch::compute_stats(m.sequence);
    const auto timing = stitch::estimate_timing(m.sequence);
    m.metrics = {timing.totals.seconds(),
                 stats.stitches,
                 stats.jumps,
                 stats.trims,
                 stats.color_changes,
                 0.0,
                 stats.thread_length_um / 1e6};
    std::optional<Vec2um> at;
    const auto& cmds = m.sequence.commands;
    for (std::size_t i = 0; i < cmds.size(); ++i) {
        const StitchCommand& c = cmds[i];
        if (c.type == CommandType::Jump && at) {
            m.metrics.jump_mm += length_um(c.pos - *at) / 1000.0;
        }
        if (c.type == CommandType::Jump || c.type == CommandType::Stitch) {
            at = c.pos;
        }
        m.seconds_by_object[c.source.value] += timing.command_seconds(i);
    }
    const bool edited =
        std::any_of(project.embroidery_objects.begin(), project.embroidery_objects.end(),
                    [](const EmbroideryObject& o) { return !o.overrides.empty(); });
    if (edited) {
        auto states = stitch_generation::classify_all_edit_states(project);
        if (!states) {
            return std::unexpected(states.error());
        }
        for (const auto& [id, state] : *states) {
            m.dirty += state == stitch_generation::ObjectEditState::Dirty ? 1 : 0;
        }
    }
    return m;
}

// Un essai est gardé s'il fait gagner du temps (ou, à temps égal, des points ou des sauts) sans
// ajouter de coupe ni de changement de fil. Des points en plus ne sont admis que s'ils suppriment
// une coupe (pont cousu).
bool better(const Measured& a, const Measured& b) {
    const SpeedMetrics& x = a.metrics;
    const SpeedMetrics& y = b.metrics;
    if (b.dirty > a.dirty || y.color_changes > x.color_changes) {
        return false;
    }
    const bool fewerThreads = y.color_changes < x.color_changes;
    if (y.trims > x.trims && !fewerThreads) {
        return false;
    }
    if (y.stitches > x.stitches && y.trims >= x.trims && !fewerThreads) {
        return false;
    }
    if (y.seconds < x.seconds - 0.05) {
        return true;
    }
    return y.seconds <= x.seconds + 1e-9 &&
           (y.stitches < x.stitches || y.jumps < x.jumps || y.trims < x.trims);
}

// --- Ordre des objets sous contraintes ---------------------------------------------------------

// Objets cousus d'un bloc : un objet, ou les colonnes d'un même satin routées ensemble. Les objets
// sans points (masqués) suivent leur voisin.
struct Unit {
    std::vector<ObjectId> ids;
    std::array<std::uint8_t, 3> rgb{};
    std::size_t layer{0};
    bool fixed{false};
    std::optional<Vec2um> first;
    std::optional<Vec2um> last;
    stitch_generation::Footprint footprint;
};

bool routed_satin(const EmbroideryObject& o) {
    const auto* p = std::get_if<document::SatinParams>(&o.params);
    return p != nullptr && p->rungs.size() >= 2 && !p->border;
}

std::vector<Unit> collect_units(const Project& project, const stitch::StitchSequence& sequence) {
    // Points propres de chaque objet, sans verrous ni liaisons (elles dépendent de l'ordre).
    std::unordered_map<std::uint64_t, std::vector<StitchCommand>> own;
    for (const StitchCommand& c : sequence.commands) {
        auto& list = own[c.source.value];
        const bool real = c.type == CommandType::Stitch && c.pass != StitchPass::Travel &&
                          c.pass != StitchPass::Lock;
        if (real) {
            list.push_back(c);
        } else if (!list.empty() && list.back().type == CommandType::Stitch) {
            list.push_back({c.pos, CommandType::Jump, c.source, StitchPass::Travel});
        }
    }
    const double radius =
        std::max(1, project.finishing.hidden_travel.cover_thread_width.value) / 2.0;

    std::vector<Unit> units;
    std::vector<ObjectId> pending; // objets sans points rencontrés avant le premier cousu
    const EmbroideryObject* previous = nullptr;
    for (const std::size_t index : project.sewingOrder()) {
        const EmbroideryObject& obj = project.embroidery_objects[index];
        const auto found = own.find(obj.id.value);
        const bool sewn = found != own.end() && !found->second.empty();
        if (!sewn) {
            (units.empty() ? pending : units.back().ids).push_back(obj.id);
            continue;
        }
        const bool joins = previous != nullptr && routed_satin(*previous) && routed_satin(obj) &&
                           previous->rgb == obj.rgb && previous->source_vector == obj.source_vector;
        if (!joins) {
            Unit u;
            u.ids = std::move(pending);
            pending.clear();
            u.rgb = obj.rgb;
            u.layer = project.calqueRankOf(obj);
            units.push_back(std::move(u));
        }
        Unit& u = units.back();
        u.ids.push_back(obj.id);
        u.fixed = u.fixed || obj.locked || project.shapeLockedByCalque(obj.source_vector) ||
                  obj.is_applique() || obj.connector != document::ConnectorMode::Inherit;
        const auto& points = found->second;
        if (!u.first) {
            u.first = points.front().pos;
        }
        for (auto it = points.rbegin(); it != points.rend(); ++it) {
            if (it->type == CommandType::Stitch) {
                u.last = it->pos;
                break;
            }
        }
        if (joins) {
            // Emprise du groupe : recalculée sur les points réunis de ses colonnes.
            std::vector<StitchCommand> all;
            for (const ObjectId id : u.ids) {
                const auto part = own.find(id.value);
                if (part != own.end() && !part->second.empty()) {
                    all.push_back({part->second.front().pos, CommandType::Jump, id});
                    all.insert(all.end(), part->second.begin(), part->second.end());
                }
            }
            u.footprint = stitch_generation::build_footprint(all, 0, all.size(), radius);
        } else {
            u.footprint = stitch_generation::build_footprint(points, 0, points.size(), radius);
        }
        previous = &obj;
    }
    if (!pending.empty()) { // aucun objet cousu
        Unit u;
        u.ids = std::move(pending);
        u.fixed = true;
        units.push_back(std::move(u));
    }
    return units;
}

// `preds` restreint aux unités `members` (triées), réindexé.
std::vector<std::vector<std::size_t>> overlaps(const std::vector<Unit>& units,
                                               const std::vector<std::size_t>& members) {
    std::vector<std::vector<std::size_t>> preds(members.size());
    for (std::size_t b = 1; b < members.size(); ++b) {
        for (std::size_t a = 0; a < b; ++a) {
            if (stitch_generation::footprints_touch(units[members[a]].footprint,
                                                    units[members[b]].footprint)) {
                preds[b].push_back(a);
            }
        }
    }
    return preds;
}

enum class Ordering { GroupColors, ShortestPath };

// Nouvel ordre des objets. Deux objets qui se touchent gardent leur ordre relatif : le motif cousu
// a le même aspect.
std::vector<ObjectId> reorder(const Project& project, const stitch::StitchSequence& sequence,
                              Ordering kind) {
    const std::vector<Unit> units = collect_units(project, sequence);
    std::map<std::array<std::uint8_t, 3>, std::size_t> palette;
    for (const Unit& u : units) {
        palette.try_emplace(u.rgb, palette.size());
    }
    std::vector<std::size_t> order; // indices dans `units`
    order.reserve(units.size());
    for (std::size_t i = 0; i < units.size();) {
        if (units[i].fixed) {
            order.push_back(i++);
            continue;
        }
        std::size_t j = i;
        while (j < units.size() && !units[j].fixed && units[j].layer == units[i].layer &&
               (kind == Ordering::GroupColors || units[j].rgb == units[i].rgb)) {
            ++j;
        }
        std::vector<std::size_t> members;
        for (std::size_t k = i; k < j; ++k) {
            members.push_back(k);
        }
        const auto preds = overlaps(units, members);
        if (kind == Ordering::GroupColors) {
            std::vector<std::size_t> colors;
            for (const std::size_t m : members) {
                colors.push_back(palette.at(units[m].rgb));
            }
            const auto before =
                order.empty() ? std::nullopt
                              : std::optional<std::size_t>(palette.at(units[order.back()].rgb));
            for (const std::size_t k : optimization::group_colors(colors, preds, before)) {
                order.push_back(members[k]);
            }
        } else {
            optimization::PathProblem problem;
            for (const std::size_t m : members) {
                problem.nodes.push_back({*units[m].first, *units[m].last, false});
            }
            problem.preds = preds;
            problem.before =
                order.empty() ? project.finishing.design_start : units[order.back()].last;
            problem.after = j < units.size() ? units[j].first : project.finishing.design_end;
            // Entre deux objets, tout écart est coupé, sauf le lien direct.
            problem.trim_threshold_um = project.finishing.speed.direct_link.value;
            for (const auto& step : optimization::plan_path(problem)) {
                order.push_back(members[step.node]);
            }
        }
        i = j;
    }
    std::vector<ObjectId> ids;
    for (const std::size_t u : order) {
        ids.insert(ids.end(), units[u].ids.begin(), units[u].ids.end());
    }
    return ids;
}

bool apply_order(Project& project, const std::vector<ObjectId>& order) {
    std::vector<ObjectId> current;
    for (const auto& o : project.embroidery_objects) {
        current.push_back(o.id);
    }
    if (order == current) {
        return false;
    }
    commands::ReorderEmbroideryCommand(order).apply(project);
    return true;
}

// --- Catalogue ---------------------------------------------------------------------------------

struct Trial {
    Project& project;
    const Measured& current;
};

struct Candidate {
    const char* id;
    const char* label;
    SpeedLevel level;
    std::function<bool(Trial&)> apply; // faux : rien à changer
    bool per_object{false};            // gardée objet par objet, là où elle fait gagner
    bool again{false};                 // réessayée à la fin (dépend des autres étapes)
};

template <class T> bool set(T& field, const T& value) {
    if (field == value) {
        return false;
    }
    field = value;
    return true;
}

bool raise(Micrometers& field, std::int32_t value) {
    if (field.value >= value) {
        return false;
    }
    field = Micrometers{value};
    return true;
}

// Applique `fn` aux réglages de chaque objet modifiable. Un objet verrouillé ou retouché à la main
// garde les siens.
template <class Fn> bool each_object(Project& project, Fn fn) {
    bool any = false;
    for (EmbroideryObject& o : project.embroidery_objects) {
        if (o.visible && !o.locked && o.overrides.empty() &&
            !project.shapeLockedByCalque(o.source_vector)) {
            any = fn(o) || any;
        }
    }
    return any;
}

template <class T, class... Ts> constexpr bool is_any = (std::is_same_v<T, Ts> || ...);

template <class T>
constexpr bool is_dense_fill =
    is_any<T, document::TatamiParams, document::DirectionalFillParams, document::ContourFillParams,
           document::RadialFillParams, document::SpiralFillParams>;

template <class T>
constexpr bool is_satin = is_any<T, document::SatinParams, document::AutoSatinParams>;

// Densité un peu plus légère : +10 %, sans dépasser 0,45 mm (au-delà, le tissu se voit).
bool lighten(Micrometers& spacing) {
    if (spacing.value < 300 || spacing.value >= 450) {
        return false;
    }
    spacing = Micrometers{std::min(450, spacing.value * 11 / 10)};
    return true;
}

const std::vector<Candidate>& catalogue() {
    using enum SpeedLevel;
    static const std::vector<Candidate> list = {
        // Ordre des objets
        {"group_colors", "Couleurs regroupées sans inverser de superposition", SameLook,
         [](Trial& t) {
             return apply_order(t.project,
                                reorder(t.project, t.current.sequence, Ordering::GroupColors));
         }},
        {"shortest_path", "Trajet le plus court entre objets de même fil", SameLook,
         [](Trial& t) {
             return apply_order(t.project,
                                reorder(t.project, t.current.sequence, Ordering::ShortestPath));
         },
         false, true},
        {"auto_join", "Entrées et sorties d'objet rapprochées", SameLook,
         [](Trial& t) { return set(t.project.finishing.auto_join, true); }, false, true},
        // Points cachés
        {"drop_hidden_runs", "Tracés entièrement recouverts non cousus", SameLook,
         [](Trial& t) { return set(t.project.finishing.speed.drop_hidden_runs, true); }},
        {"min_underlay_run", "Miettes de sous-couche (moins de 3 mm) non cousues", SameLook,
         [](Trial& t) { return raise(t.project.finishing.speed.min_underlay_run, 3'000); }},
        // Trajets à l'intérieur d'un objet
        {"hidden_underpath", "Liaisons cachées dans les remplissages", SameLook,
         [](Trial& t) {
             return each_object(t.project, [](EmbroideryObject& o) {
                 return std::visit(
                     [](auto& p) {
                         if constexpr (requires { p.hidden_underpath; }) {
                             return set(p.hidden_underpath, true);
                         } else {
                             return false;
                         }
                     },
                     o.params);
             });
         },
         true, false},
        {"knockout", "Remplissage retiré sous les formes posées dessus", SameLook,
         [](Trial& t) {
             return each_object(t.project, [](EmbroideryObject& o) {
                 if (!(o.is_tatami() || o.is_directional()) || !set(o.knockout, true)) {
                     return false;
                 }
                 // Le trou coupe des rangées en deux : sans liaison cachée autour de lui, il
                 // coûterait des coupes.
                 std::visit(
                     [](auto& p) {
                         if constexpr (requires { p.hidden_underpath; }) {
                             p.hidden_underpath = true;
                         }
                     },
                     o.params);
                 return true;
             });
         },
         true, true},
        {"reorder_islands", "Îlots d'un objet cousus au plus court, dans les deux sens", SameLook,
         [](Trial& t) { return set(t.project.finishing.speed.reorder_islands, true); }, false,
         true},
        {"hidden_within", "Coupes internes remplacées par un trajet recouvert", SameLook,
         [](Trial& t) {
             auto& h = t.project.finishing.hidden_travel;
             if (!h.enabled) { // les autres niveaux ont chacun leur étape
                 h.enabled = true;
                 h.within_object = true;
                 h.between_objects = false;
                 h.reorder_regions = false;
                 return true;
             }
             return set(h.within_object, true);
         }},
        {"hidden_between", "Coupes entre objets remplacées par un trajet recouvert", SameLook,
         [](Trial& t) {
             auto& h = t.project.finishing.hidden_travel;
             if (!h.enabled) {
                 h.enabled = true;
                 h.within_object = false;
                 h.between_objects = true;
                 h.reorder_regions = false;
                 return true;
             }
             return set(h.between_objects, true);
         }},
        {"reorder_regions", "Régions de même fil enchaînées au plus près", SameLook,
         [](Trial& t) {
             auto& h = t.project.finishing.hidden_travel;
             return h.enabled && set(h.reorder_regions, true);
         },
         false, true},
        // `HiddenTravel::underlap` n'est PAS proposé : mesuré sur 18-Chat, il élargit la
        // silhouette.
        {"long_bridges", "Trajets recouverts autorisés jusqu'à 100 mm", SameLook,
         [](Trial& t) {
             auto& h = t.project.finishing.hidden_travel;
             return h.enabled && raise(h.max_bridge_length, 100'000);
         }},
        {"bridge_stitch", "Points de trajet caché allongés à 4 mm", SameLook,
         [](Trial& t) {
             auto& h = t.project.finishing.hidden_travel;
             return h.enabled && raise(h.bridge_stitch_length, 4'000);
         }},
        {"direct_link", "Écarts de 0,5 mm ou moins cousus d'un point, sans coupe", SameLook,
         [](Trial& t) { return raise(t.project.finishing.speed.direct_link, 500); }},
        // Points superflus
        {"filter_short", "Points de moins de 0,5 mm fusionnés", SameLook,
         [](Trial& t) {
             auto& f = t.project.finishing;
             return f.enabled && set(f.filter_short_stitches, true);
         }},
        {"hidden_stitch", "Points de sous-couche alignés réunis jusqu'à 4 mm", SameLook,
         [](Trial& t) { return raise(t.project.finishing.speed.hidden_max_stitch, 4'000); }},
        {"straight_stitch", "Lignes droites des contours : points réunis jusqu'à 4 mm", SameLook,
         [](Trial& t) { return raise(t.project.finishing.speed.straight_max_stitch, 4'000); }},
        {"short_locks", "Point d'arrêt simple sur les tracés de moins de 15 mm", SameLook,
         [](Trial& t) { return raise(t.project.finishing.speed.short_run_single_lock, 15'000); }},
        // Niveau allégé
        {"same_color_surface", "Trajets cousus sur une surface du même fil", Lighter,
         [](Trial& t) {
             auto& h = t.project.finishing.hidden_travel;
             return h.enabled && set(h.allow_same_color_surface, true);
         }},
        {"min_island", "Poussières isolées de moins de 1,5 mm non cousues", Lighter,
         [](Trial& t) { return raise(t.project.finishing.speed.min_island, 3'000); }},
        {"direct_link_1mm", "Écarts de 1 mm ou moins cousus d'un point, sans coupe", Lighter,
         [](Trial& t) { return raise(t.project.finishing.speed.direct_link, 1'000); }},
        {"fill_stitch", "Points de remplissage allongés à 4 mm", Lighter,
         [](Trial& t) {
             return each_object(t.project, [](EmbroideryObject& o) {
                 return std::visit(
                     [](auto& p) {
                         if constexpr (is_dense_fill<std::decay_t<decltype(p)>>) {
                             return p.stitch_length.value >= 2'000 && raise(p.stitch_length, 4'000);
                         } else {
                             return false;
                         }
                     },
                     o.params);
             });
         },
         true, false},
        {"fill_spacing", "Remplissages 10 % moins denses (0,45 mm au plus)", Lighter,
         [](Trial& t) {
             return each_object(t.project, [](EmbroideryObject& o) {
                 return std::visit(
                     [](auto& p) {
                         using P = std::decay_t<decltype(p)>;
                         if constexpr (is_dense_fill<P>) {
                             if constexpr (std::is_same_v<P, document::DirectionalFillParams>) {
                                 if (p.density_gradient) {
                                     return false; // dégradé : la densité fait le motif
                                 }
                             }
                             return lighten(p.row_spacing);
                         } else {
                             return false;
                         }
                     },
                     o.params);
             });
         },
         true, false},
        {"satin_spacing", "Satins 10 % moins denses (0,45 mm au plus)", Lighter,
         [](Trial& t) {
             return each_object(t.project, [](EmbroideryObject& o) {
                 if (auto* s = std::get_if<document::SatinParams>(&o.params)) {
                     return lighten(s->density);
                 }
                 auto* a = std::get_if<document::AutoSatinParams>(&o.params);
                 return a != nullptr && lighten(a->spacing);
             });
         },
         true, false},
        {"single_underlay", "Une seule passe de sous-couche par objet", Lighter,
         [](Trial& t) {
             return each_object(t.project, [](EmbroideryObject& o) {
                 return std::visit(
                     [](auto& p) {
                         using P = std::decay_t<decltype(p)>;
                         if constexpr (is_satin<P>) {
                             if (p.underlay_mode == document::UnderlayMode::Auto) {
                                 return false;
                             }
                             bool any = false;
                             if (p.underlay_zigzag) { // la plus solide des trois
                                 any = set(p.underlay_edge, false);
                             }
                             if (p.underlay_zigzag || p.underlay_edge) {
                                 any = set(p.center_underlay, false) || any;
                             }
                             return any;
                         } else if constexpr (is_any<P, document::TatamiParams,
                                                     document::DirectionalFillParams>) {
                             if (p.underlay_mode == document::UnderlayMode::Auto ||
                                 !p.underlay_parallel) {
                                 return false;
                             }
                             const bool edge = set(p.underlay_edge, false);
                             return set(p.underlay_zigzag, false) || edge;
                         } else {
                             return false;
                         }
                     },
                     o.params);
             });
         },
         true, false},
        {"underlay_spacing", "Rangées de sous-couche espacées de 3 mm", Lighter,
         [](Trial& t) {
             return each_object(t.project, [](EmbroideryObject& o) {
                 return std::visit(
                     [](auto& p) {
                         if constexpr (requires { p.underlay_spacing; }) {
                             return raise(p.underlay_spacing, 3'000);
                         } else {
                             return false;
                         }
                     },
                     o.params);
             });
         },
         true, false},
        {"contour_stitch", "Contours : points longs en ligne droite, courts en courbe", Lighter,
         [](Trial& t) {
             return each_object(t.project, [](EmbroideryObject& o) {
                 auto* p = std::get_if<document::RunningStitchParams>(&o.params);
                 if (p == nullptr || p->style != document::RunningStyle::Run ||
                     p->stitch_length.value < 1'500) {
                     return false;
                 }
                 const bool longer = raise(p->stitch_length, 4'000);
                 if (longer && p->chord_tolerance.value == 0) {
                     p->chord_tolerance = Micrometers{100}; // la courbe garde sa forme
                 }
                 return longer;
             });
         },
         true, false},
        {"min_stitch", "Points de moins de 0,7 mm fusionnés", Lighter,
         [](Trial& t) {
             auto& f = t.project.finishing;
             return f.enabled && f.filter_short_stitches && raise(f.min_stitch_length, 700);
         }},
        {"single_locks", "Points d'arrêt d'une seule passe partout", Lighter,
         [](Trial& t) {
             auto& f = t.project.finishing;
             if (!f.enabled || f.lock_passes <= 1) {
                 return false;
             }
             f.lock_passes = 1;
             return true;
         }},
    };
    return list;
}

// Réglages modifiables d'un projet : ce qu'un essai refusé doit rendre.
struct State {
    std::vector<EmbroideryObject> objects;
    document::SequenceFinishing finishing;
};

} // namespace

std::size_t SpeedPlan::applied_count() const {
    return static_cast<std::size_t>(
        std::count_if(steps.begin(), steps.end(), [](const SpeedStep& s) { return s.applied; }));
}

Result<SpeedMetrics> measure_speed(const Project& project, const TaskContext& task) {
    auto m = measure(project, task);
    if (!m) {
        return std::unexpected(m.error());
    }
    return m->metrics;
}

Result<SpeedPlan> plan_speed(const Project& project, SpeedLevel level, const TaskContext& task) {
    if (project.imported_design) {
        return fail(ErrorCategory::OperationImpossible, "Motif importé d'un fichier machine",
                    "Ses points sont figés : il n'y a pas d'objet à optimiser.");
    }
    auto start = measure(project, task);
    if (!start) {
        return std::unexpected(start.error());
    }
    Measured current = std::move(*start);
    SpeedPlan plan;
    plan.level = level;
    plan.before = current.metrics;

    Project copy = project;
    std::vector<const Candidate*> todo;
    for (const Candidate& c : catalogue()) {
        if (c.level == SpeedLevel::Lighter && level == SpeedLevel::SameLook) {
            continue;
        }
        todo.push_back(&c);
        plan.steps.push_back({c.id, c.label, c.level, false, false, {}, {}});
    }
    const std::size_t catalogueSize = todo.size();
    std::vector<std::size_t> rounds(catalogueSize);
    for (std::size_t i = 0; i < catalogueSize; ++i) {
        rounds[i] = i;
    }
    for (std::size_t i = 0; i < catalogueSize; ++i) {
        if (todo[i]->again) {
            rounds.push_back(i);
        }
    }

    for (std::size_t r = 0; r < rounds.size(); ++r) {
        if (task.cancelled()) {
            return cancelled_error();
        }
        task.report(r, rounds.size());
        const Candidate& c = *todo[rounds[r]];
        SpeedStep& step = plan.steps[rounds[r]];
        const State saved{copy.embroidery_objects, copy.finishing};
        const auto restore = [&](const State& s) {
            copy.embroidery_objects = s.objects;
            copy.finishing = s.finishing;
        };
        Trial trial{copy, current};
        if (!c.apply(trial)) {
            restore(saved);
            continue;
        }
        auto tried = measure(copy, task);
        if (!tried) {
            if (tried.error().category == ErrorCategory::Cancelled) {
                return std::unexpected(tried.error());
            }
            restore(saved); // réglage impossible sur ce motif : étape écartée
            continue;
        }
        if (c.per_object) {
            // Seconde mesure sans les objets que l'étape ralentit.
            const auto spent = [](const Measured& m, ObjectId id) {
                const auto it = m.seconds_by_object.find(id.value);
                return it == m.seconds_by_object.end() ? 0.0 : it->second;
            };
            const State all{copy.embroidery_objects, copy.finishing};
            bool reverted = false;
            for (std::size_t k = 0; k < copy.embroidery_objects.size(); ++k) {
                EmbroideryObject& o = copy.embroidery_objects[k];
                const EmbroideryObject& old = saved.objects[k];
                const bool touched = !(o.params == old.params) || o.knockout != old.knockout;
                if (touched && spent(*tried, o.id) > spent(current, o.id) - 1e-9) {
                    o = saved.objects[k];
                    reverted = true;
                }
            }
            if (reverted) {
                auto partial = measure(copy, task);
                if (partial && partial->metrics.seconds <= tried->metrics.seconds) {
                    tried = std::move(partial);
                } else {
                    restore(all);
                }
            }
        }
        const bool keep = better(current, *tried);
        if (!step.applied) { // une étape reprise plus tard garde son premier « avant »
            step.before = current.metrics;
            step.after = tried->metrics;
            step.tried = true;
        } else if (keep) {
            // Gain ajouté à celui déjà obtenu, pour que les étapes se lisent une par une.
            step.after.seconds += tried->metrics.seconds - current.metrics.seconds;
            step.after.stitches += tried->metrics.stitches - current.metrics.stitches;
            step.after.jumps += tried->metrics.jumps - current.metrics.jumps;
            step.after.trims += tried->metrics.trims - current.metrics.trims;
            step.after.color_changes +=
                tried->metrics.color_changes - current.metrics.color_changes;
            step.after.jump_mm += tried->metrics.jump_mm - current.metrics.jump_mm;
            step.after.thread_m += tried->metrics.thread_m - current.metrics.thread_m;
        }
        if (keep) {
            step.applied = true;
            current = std::move(*tried);
        } else {
            restore(saved);
        }
    }
    task.report(rounds.size(), rounds.size());

    plan.after = current.metrics;
    plan.finishing = copy.finishing;
    plan.finishing_changed = !(copy.finishing == project.finishing);
    for (std::size_t k = 0; k < copy.embroidery_objects.size(); ++k) {
        const EmbroideryObject& o = copy.embroidery_objects[k];
        plan.order.push_back(o.id);
        plan.order_changed = plan.order_changed || o.id != project.embroidery_objects[k].id;
        const EmbroideryObject* original = project.findEmbroidery(o.id);
        if (original == nullptr) {
            continue;
        }
        if (!(o.params == original->params)) {
            plan.params.emplace_back(o.id, o.params);
        }
        if (o.knockout && !original->knockout) {
            plan.knockout.push_back(o.id);
        }
    }
    return plan;
}

std::unique_ptr<commands::ICommand> make_speed_command(const Project& project,
                                                       const SpeedPlan& plan) {
    if (!plan.changes()) {
        return nullptr;
    }
    auto group = std::make_unique<commands::CompositeCommand>("Accélérer la broderie");
    for (const auto& [id, params] : plan.params) {
        group->add(std::make_unique<commands::SetStitchParamsCommand>(id, params));
    }
    for (const ObjectId id : plan.knockout) {
        const EmbroideryObject* o = project.findEmbroidery(id);
        group->add(std::make_unique<commands::SetEmbroideryKnockoutCommand>(
            id, true, o != nullptr ? o->knockout_margin : Micrometers{300}));
    }
    if (plan.finishing_changed) {
        group->add(std::make_unique<commands::SetFinishingCommand>(plan.finishing));
    }
    if (plan.order_changed) {
        group->add(std::make_unique<commands::ReorderEmbroideryCommand>(plan.order));
    }
    return group;
}

} // namespace openstitch::project_ops
