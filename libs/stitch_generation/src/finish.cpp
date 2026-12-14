// SPDX-License-Identifier: Apache-2.0
#include "openstitch/stitch_generation/finish.hpp"

#include "openstitch/core/parallel.hpp"
#include "openstitch/core/pipeline_profile.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <vector>

#include "hidden_travel.hpp"
#include "joint_route.hpp"
#include "openstitch/stitch_generation/length_bounds.hpp"
#include "openstitch/stitch_generation/lock.hpp"
#include "openstitch/stitch_generation/tatami.hpp"
#include "region_order.hpp"
#include "underlay_order.hpp"

namespace openstitch::stitch_generation {

namespace {

using stitch::CommandType;
using stitch::StitchCommand;
using stitch::StitchPass;

// Tracé : commandes [begin, end) toutes de type Stitch.
struct Run {
    std::size_t begin;
    std::size_t end;
};

std::vector<Run> find_runs(const std::vector<StitchCommand>& cmds) {
    std::vector<Run> runs;
    for (std::size_t i = 0; i < cmds.size();) {
        if (cmds[i].type != CommandType::Stitch) {
            ++i;
            continue;
        }
        std::size_t j = i;
        while (j < cmds.size() && cmds[j].type == CommandType::Stitch) {
            ++j;
        }
        runs.push_back({i, j});
        i = j;
    }
    return runs;
}

// Point d'arrêt ancré en `anchor` (premier ou dernier point du tracé),
// orienté vers le point du tracé le plus proche distinct de l'ancre -- le
// verrou reste donc sur un segment réellement cousu de l'objet. Le premier
// point renvoyé par `lock_stitches` (l'ancre elle-même) est omis. Vide si
// aucun verrou n'est demandé ou si le tracé n'a pas de direction.
std::vector<StitchCommand> lock_points(const std::vector<StitchCommand>& cmds, const Run& run,
                                       bool atStart, const document::SequenceFinishing& f) {
    std::vector<StitchCommand> out;
    if (f.lock_type == document::LockStitch::None || run.end - run.begin < 2) {
        return out;
    }
    const std::size_t anchorIdx = atStart ? run.begin : run.end - 1;
    const Vec2um anchor = cmds[anchorIdx].pos;
    std::optional<Vec2um> toward;
    if (atStart) {
        for (std::size_t k = run.begin + 1; k < run.end && !toward; ++k) {
            if (cmds[k].pos != anchor) {
                toward = cmds[k].pos;
            }
        }
    } else {
        for (std::size_t k = run.end - 1; k-- > run.begin && !toward;) {
            if (cmds[k].pos != anchor) {
                toward = cmds[k].pos;
            }
        }
    }
    if (!toward) {
        return out; // tracé dégénéré (un seul point distinct) : pas de direction fiable
    }
    const auto pts =
        lock_stitches(anchor, *toward, static_cast<LockType>(static_cast<int>(f.lock_type)),
                      f.lock_length, f.lock_passes);
    const ObjectId source = cmds[anchorIdx].source;
    for (std::size_t k = 1; k < pts.size(); ++k) {
        out.push_back({pts[k], CommandType::Stitch, source, StitchPass::Lock});
    }
    return out;
}

void append(std::vector<StitchCommand>& out, const std::vector<StitchCommand>& more) {
    out.insert(out.end(), more.begin(), more.end());
}

bool starts_with_lock(const std::vector<StitchCommand>& cmds, const Run& run) {
    return cmds[run.begin].pass == StitchPass::Lock ||
           (run.end - run.begin >= 2 && cmds[run.begin + 1].pass == StitchPass::Lock);
}

bool ends_with_lock(const std::vector<StitchCommand>& cmds, const Run& run) {
    return cmds[run.end - 1].pass == StitchPass::Lock;
}

} // namespace

static FinishResult finish_prepared(const std::vector<StitchCommand>& cmds,
                                    const document::Project& project,
                                    const document::SequenceFinishing& f, TrimReport report);

stitch::StitchSequence finish_sequence(const stitch::StitchSequence& sequence,
                                       const document::Project& project) {
    return finish_sequence_report(sequence, project).sequence;
}

FinishResult finish_sequence_report(const stitch::StitchSequence& sequence,
                                    const document::Project& project) {
    return finish_sequence_report(sequence, project, project.finishing);
}

FinishResult finish_sequence_report(const stitch::StitchSequence& sequence,
                                    const document::Project& project,
                                    const document::SequenceFinishing& finishing) {
    const document::SequenceFinishing& f = finishing;
    TrimReport report;
    if (!f.enabled) {
        return {sequence, report};
    }
    const pipeline_profile::Scope profile(pipeline_profile::Stage::Finish);
    // Points courts d'abord (Lot F) : les verrous ajoutés ensuite ne sont
    // jamais filtrés.
    // « Optimiser les trajets » niveau 3 : ordre et sens des passes de sous-couche (invisible,
    // sous le remplissage), avant la détection des tracés et des coupes.
    // Mode avancé : ordre des régions d'une même couleur, AVANT tout le reste.
    // HP-ENG-008 : bornes de longueur (fusion des points courts, découpage des longs).
    auto bounded = enforce_length_bounds(sequence.commands, project, f);
    report.length_merged = bounded.report.merged;
    report.length_split = bounded.report.split;
    report.length_short_left = bounded.report.short_left;
    report.length_long_left = bounded.report.long_left;
    auto reference = f;
    reference.hidden_travel.joint_routing = false;
    auto regionOrder = reorder_regions_same_color(bounded.commands, project, reference);
    report.region_groups = regionOrder.groups;
    report.regions_moved = regionOrder.regions_moved;
    report.region_jump_saved_um = regionOrder.saved_um;
    auto reordered = reorder_underlay_passes(regionOrder.commands, f);
    report.underlay_blocks = reordered.blocks;
    report.underlay_jump_saved_um = reordered.saved_um;
    const auto& cmds = reordered.commands;
    auto best = finish_prepared(cmds, project, f, report);
    if (!f.hidden_travel.enabled || !f.hidden_travel.joint_routing || cmds.empty())
        return best;
    const auto cuts = [](const FinishResult& result) {
        return std::count_if(result.sequence.commands.begin(), result.sequence.commands.end(),
                             [](const auto& c) { return c.type == CommandType::Trim; });
    };
    const auto baseline = cuts(best);
    if (baseline <= 1)
        return best;
    auto bestCuts = baseline;
    const auto consider = [&](const std::vector<StitchCommand>& candidate, TrimReport stats) {
        auto trial = finish_prepared(candidate, project, f, stats);
        const auto count = cuts(trial);
        if (count < bestCuts) {
            bestCuts = count;
            trial.report.joint_trims_saved = static_cast<std::size_t>(baseline - count);
            best = std::move(trial);
        }
    };
    // First solve the current order. Feed its endpoints back into the precedence-
    // constrained order search, then solve the new chain from scratch.
    auto plan = plan_joint_routes(cmds, project, f);
    if (plan.changed) {
        auto stats = report;
        stats.joint_routes_changed = plan.changed;
        stats.joint_fills_changed = plan.regenerated;
        consider(plan.commands, stats);
    }
    auto advanced = f;
    advanced.hidden_travel.reorder_regions = true;
    auto moved = reorder_regions_same_color(plan.changed ? plan.commands : cmds, project, advanced);
    if (moved.groups) {
        auto stats = report;
        stats.region_groups += moved.groups;
        stats.regions_moved += moved.regions_moved;
        stats.region_jump_saved_um += moved.saved_um;
        stats.joint_routes_changed = plan.changed;
        stats.joint_fills_changed = plan.regenerated;
        consider(moved.commands, stats);
        auto second = plan_joint_routes(moved.commands, project, f);
        if (second.changed) {
            stats.joint_routes_changed += second.changed;
            stats.joint_fills_changed += second.regenerated;
            consider(second.commands, stats);
        }
    }
    return best;
}

static FinishResult finish_prepared(const std::vector<StitchCommand>& cmds,
                                    const document::Project& project,
                                    const document::SequenceFinishing& f, TrimReport report) {
    const std::vector<Run> runs = find_runs(cmds);

    // HP-SEQ-006.a : planificateur de ponts cachés, dernière décision de la passe. La grille de
    // recouvrement n'est construite qu'à la première demande.
    std::optional<HiddenTravelPlanner> planner;
    if (f.hidden_travel.enabled && runs.size() > 1) {
        planner.emplace(cmds, f);
    }
    // R02 (docs/performance/gpu-compute/) : les ponts cachés coûtaient l'essentiel de cette passe,
    // un appel après l'autre. `plan` est une fonction pure de ses arguments, qui ne dépendent que
    // de `cmds` et des tracés : les écarts susceptibles d'être planifiés sont donc calculés à
    // l'avance, en parallèle. La boucle ci-dessous reste la seule à décider ; pour l'écart k, elle
    // reprend le plan pré-calculé (mêmes arguments, même résultat) ou, s'il manque, appelle `plan`
    // elle-même. Le filtre n'a pas besoin d'être exact : un écart oublié est planifié en séquence,
    // un écart en trop est un calcul perdu.
    std::vector<std::optional<TravelPlan>> precomputed(runs.size());
    if (planner) {
        std::vector<std::size_t> todo;
        for (std::size_t k = 1; k < runs.size(); ++k) {
            const Run& before = runs[k - 1];
            const Run& after = runs[k];
            if (after.begin <= before.end ||
                !std::all_of(cmds.begin() + static_cast<std::ptrdiff_t>(before.end),
                             cmds.begin() + static_cast<std::ptrdiff_t>(after.begin),
                             [](const StitchCommand& c) { return c.type == CommandType::Jump; })) {
                continue; // pas un écart fait uniquement de sauts : jamais planifié
            }
            const StitchCommand& last = cmds[before.end - 1];
            const StitchCommand& next = cmds[after.begin];
            const bool intraObject = last.source == next.source;
            const bool inScope =
                intraObject ? f.hidden_travel.within_object : f.hidden_travel.between_objects;
            if (inScope && (!intraObject || length_um(next.pos - last.pos) >
                                                static_cast<double>(f.trim_threshold.value))) {
                todo.push_back(k);
            }
        }
        if (todo.size() >= 2) {
            planner->prepare();
            HiddenTravelPlanner& shared = *planner;
            parallel_for(todo.size(), [&](std::size_t t) {
                const std::size_t k = todo[t];
                const std::size_t g = runs[k - 1].end - 1;
                const pipeline_profile::Scope routing(pipeline_profile::Stage::HiddenTravel);
                precomputed[k] = shared.plan(g, cmds[g].pos, cmds[runs[k].begin].pos);
            });
        }
    }

    // HP-SEQ-005 : connecteur choisi par l'objet qui précède l'écart.
    std::map<std::uint64_t, document::ConnectorMode> connectors;
    for (const auto& obj : project.embroidery_objects) {
        if (obj.connector != document::ConnectorMode::Inherit) {
            connectors.emplace(obj.id.value, obj.connector);
        }
    }
    const auto connectorOf = [&](ObjectId id) {
        const auto it = connectors.find(id.value);
        return it == connectors.end() ? document::ConnectorMode::Inherit : it->second;
    };

    stitch::StitchSequence out;
    out.commands.reserve(cmds.size() + runs.size() * 8);
    std::size_t cursor = 0;
    const Run* prev = nullptr;
    for (const Run& run : runs) {
        bool entryLock = true; // premier tracé : le fil démarre ici
        // Verrou d'entrée potentiel et piqûre de longueur nulle à l'arrivée
        // d'un saut (Jump p0, Stitch p0) : superflue quand un verrou d'entrée
        // suit, puisqu'il revient piquer en p0 -- sinon c'est un « point » de
        // 0 mm dans le fichier machine. Le fil atterrit alors sur le premier
        // point du verrou, jusqu'à `lock_length` plus loin : c'est CE point qui
        // décide de la coupe, pas p0 (sinon un déplacement jugé à 2,9 mm
        // devient 3,5 mm sans coupe -- défaut mesuré sur la marine).
        const auto entryCandidate = starts_with_lock(cmds, run) ? std::vector<StitchCommand>{}
                                                                : lock_points(cmds, run, true, f);
        const bool arrivesByJump = run.begin > cursor &&
                                   cmds[run.begin - 1].type == CommandType::Jump &&
                                   cmds[run.begin - 1].pos == cmds[run.begin].pos;
        if (prev != nullptr) {
            const StitchCommand& last = cmds[prev->end - 1];
            StitchCommand first = cmds[run.begin];
            if (arrivesByJump && !entryCandidate.empty()) {
                const double viaLock = length_um(entryCandidate.front().pos - last.pos);
                if (viaLock > length_um(first.pos - last.pos)) {
                    first.pos = entryCandidate.front().pos;
                }
            }
            bool colorChange = false;
            bool hasTrim = false;
            for (std::size_t k = cursor; k < run.begin; ++k) {
                colorChange = colorChange || cmds[k].type == CommandType::ColorChange ||
                              cmds[k].type == CommandType::Stop;
                hasTrim = hasTrim || cmds[k].type == CommandType::Trim;
            }
            const bool boundary = last.source != first.source;
            // Entre deux objets distincts, tout déplacement réel est coupé : le
            // seuil ne protège que les sauts internes à un objet. Sans cela, un
            // écart de moins de `trim_threshold` entre deux formes laissait un
            // fil visible tendu d'une forme à l'autre (correctif 2026-10-08).
            const double travel = length_um(first.pos - last.pos);
            const bool objectGap = boundary && !colorChange && travel > 0.0;
            // Connecteur d'objet : seulement entre deux objets de même fil, sans coupe déjà posée.
            const document::ConnectorMode connector = boundary && !hasTrim && !colorChange
                                                          ? connectorOf(last.source)
                                                          : document::ConnectorMode::Inherit;
            const bool neverTrim = connector == document::ConnectorMode::NeverTrim;
            const bool alwaysTrim = connector == document::ConnectorMode::AlwaysTrim;
            report.forced_no_trim += neverTrim ? 1 : 0;
            report.forced_trims += alwaysTrim ? 1 : 0;
            const bool needTrim =
                !neverTrim &&
                (alwaysTrim || (!hasTrim && (travel > f.trim_threshold.value || objectGap ||
                                             (colorChange && f.trim_before_color_change))));
            // Pont caché : seulement un écart qui recevrait une coupe, de même fil, sans coupe
            // retouchée, et fait uniquement de sauts (jamais Stop, changement de fil ni coupe).
            TravelPlan travelPlan;
            if (planner) {
                const bool onlyJumps =
                    std::all_of(cmds.begin() + static_cast<std::ptrdiff_t>(cursor),
                                cmds.begin() + static_cast<std::ptrdiff_t>(run.begin),
                                [](const StitchCommand& c) { return c.type == CommandType::Jump; });
                const bool intraObject = last.source == cmds[run.begin].source;
                const bool inScope =
                    intraObject ? f.hidden_travel.within_object : f.hidden_travel.between_objects;
                if (needTrim && !alwaysTrim && !colorChange && onlyJumps && !inScope) {
                    ++report.skipped_by_scope;
                } else if (needTrim && !alwaysTrim && !colorChange && onlyJumps) {
                    ++report.candidate_gaps;
                    std::optional<TravelPlan>& ready =
                        precomputed[static_cast<std::size_t>(&run - runs.data())];
                    if (ready) {
                        travelPlan = std::move(*ready);
                    } else {
                        const pipeline_profile::Scope routing(
                            pipeline_profile::Stage::HiddenTravel);
                        travelPlan = planner->plan(prev->end - 1, last.pos, cmds[run.begin].pos);
                    }
                    // An entry lock alone can turn a shared endpoint into a cut.
                    // Without a cut there is no lock and no thread crossing to hide.
                    // Preserve manual waypoints and never certify a detour from its chord.
                    const bool direct = run.begin == cursor + 1 && arrivesByJump &&
                                        cmds[cursor].pass != StitchPass::Manual;
                    if (direct && last.pos == cmds[run.begin].pos) {
                        travelPlan.decision = TravelDecision::HiddenJump;
                    } else if (!direct && travelPlan.decision != TravelDecision::Keep) {
                        travelPlan.decision = TravelDecision::Keep;
                        travelPlan.refusal = TravelRefusal::NoPath;
                    }
                    switch (travelPlan.refusal) {
                    case TravelRefusal::TooLong:
                        ++report.refused_too_long;
                        break;
                    case TravelRefusal::NoCoverAtEnd:
                        ++report.refused_no_cover;
                        break;
                    case TravelRefusal::NoPath:
                        ++report.refused_no_path;
                        break;
                    case TravelRefusal::None:
                        break;
                    }
                } else if (colorChange && needTrim) {
                    ++report.kept_color_change;
                } else if (hasTrim) {
                    ++report.kept_manual_trim;
                }
            }
            const bool bridged = travelPlan.decision != TravelDecision::Keep;
            if (bridged) {
                ++report.trims_removed;
            }
            const bool cut = !bridged && (needTrim || hasTrim || colorChange);
            if (!bridged && !neverTrim && (boundary || cut) && !ends_with_lock(cmds, *prev)) {
                append(out.commands, lock_points(cmds, *prev, false, f));
            }
            if (needTrim && !bridged) {
                out.commands.push_back(
                    {last.pos, CommandType::Trim, last.source, StitchPass::Travel});
            }
            entryLock = !bridged && !neverTrim && (boundary || cut);
            if (travelPlan.decision == TravelDecision::Bridge) {
                // Les sauts d'origine sont remplacés par le trajet cousu, sur le même fil.
                ++report.bridges;
                Vec2um from = last.pos;
                for (const Vec2um& p : travelPlan.via) {
                    out.commands.push_back(
                        {p, CommandType::Stitch, cmds[run.begin].source, StitchPass::Travel});
                    report.bridge_length_um += length_um(p - from);
                    from = p;
                }
                report.bridge_length_um += length_um(cmds[run.begin].pos - from);
                report.bridge_stitches += travelPlan.via.size() + 1; // + la piqûre d'arrivée
                cursor = run.begin;
            } else if (travelPlan.decision == TravelDecision::HiddenJump) {
                ++report.hidden_jumps;
            }
        }
        // Déplacement(s)/coupe/changement de fil d'origine, puis le tracé.
        out.commands.insert(out.commands.end(), cmds.begin() + static_cast<std::ptrdiff_t>(cursor),
                            cmds.begin() + static_cast<std::ptrdiff_t>(run.begin));
        const auto entry = entryLock ? entryCandidate : std::vector<StitchCommand>{};
        const bool tieInOnly = !entry.empty() && arrivesByJump;
        if (!tieInOnly) {
            out.commands.push_back(cmds[run.begin]);
        }
        append(out.commands, entry);
        out.commands.insert(out.commands.end(),
                            cmds.begin() + static_cast<std::ptrdiff_t>(run.begin + 1),
                            cmds.begin() + static_cast<std::ptrdiff_t>(run.end));
        cursor = run.end;
        prev = &run;
    }
    if (prev != nullptr && !ends_with_lock(cmds, *prev)) {
        append(out.commands, lock_points(cmds, *prev, false, f));
    }
    // Coupe FINALE : sans elle la machine s'arrête fil attaché au dernier point (fil volant à
    // couper à la main). Pas de doublon si la suite de la séquence en porte déjà une.
    if (prev != nullptr && !out.commands.empty()) {
        const bool tailHasTrim =
            std::any_of(cmds.begin() + static_cast<std::ptrdiff_t>(cursor), cmds.end(),
                        [](const StitchCommand& c) { return c.type == CommandType::Trim; });
        if (!tailHasTrim) {
            const StitchCommand& tip = out.commands.back();
            out.commands.push_back({tip.pos, CommandType::Trim, tip.source, StitchPass::Travel});
        }
    }
    out.commands.insert(out.commands.end(), cmds.begin() + static_cast<std::ptrdiff_t>(cursor),
                        cmds.end());
    return {std::move(out), report};
}

} // namespace openstitch::stitch_generation
