// SPDX-License-Identifier: Apache-2.0
#include "speed_passes.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "hidden_travel.hpp"
#include "openstitch/optimization/path_plan.hpp"
#include "openstitch/stitch_generation/footprint.hpp"

namespace openstitch::stitch_generation {

namespace {

using stitch::CommandType;
using stitch::StitchCommand;
using stitch::StitchPass;
using Commands = std::vector<StitchCommand>;

// Écart admis entre un point retiré et la corde qui le remplace.
constexpr double kHiddenDeviationUm = 100.0; // passe cachée : un quart de fil
constexpr std::int32_t kDustGapUm = 1'000;   // une poussière est seule à cette distance
constexpr double kVisibleDeviationUm = 30.0; // contour visible : imperceptible

struct Run {
    std::size_t begin;
    std::size_t end; // exclu
};

std::vector<Run> find_runs(const Commands& cmds) {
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

double run_length(const Commands& cmds, const Run& r) {
    double len = 0.0;
    for (std::size_t i = r.begin + 1; i < r.end; ++i) {
        len += length_um(cmds[i].pos - cmds[i - 1].pos);
    }
    return len;
}

struct Box {
    Vec2um lo;
    Vec2um hi;
};

Box run_box(const Commands& cmds, const Run& r) {
    Box box{cmds[r.begin].pos, cmds[r.begin].pos};
    for (std::size_t i = r.begin; i < r.end; ++i) {
        box.lo.x = std::min(box.lo.x, cmds[i].pos.x);
        box.lo.y = std::min(box.lo.y, cmds[i].pos.y);
        box.hi.x = std::max(box.hi.x, cmds[i].pos.x);
        box.hi.y = std::max(box.hi.y, cmds[i].pos.y);
    }
    return box;
}

bool boxes_near(const Box& a, const Box& b, std::int32_t gap) {
    return a.lo.x.value - gap <= b.hi.x.value && b.lo.x.value - gap <= a.hi.x.value &&
           a.lo.y.value - gap <= b.hi.y.value && b.lo.y.value - gap <= a.hi.y.value;
}

bool only_pass(const Commands& cmds, const Run& r, StitchPass pass) {
    return std::all_of(cmds.begin() + static_cast<std::ptrdiff_t>(r.begin),
                       cmds.begin() + static_cast<std::ptrdiff_t>(r.end),
                       [&](const StitchCommand& c) { return c.pass == pass; });
}

bool has_pass(const Commands& cmds, const Run& r, StitchPass pass) {
    return std::any_of(cmds.begin() + static_cast<std::ptrdiff_t>(r.begin),
                       cmds.begin() + static_cast<std::ptrdiff_t>(r.end),
                       [&](const StitchCommand& c) { return c.pass == pass; });
}

bool only_plain_jumps(const Commands& cmds, std::size_t begin, std::size_t end) {
    return std::all_of(cmds.begin() + static_cast<std::ptrdiff_t>(begin),
                       cmds.begin() + static_cast<std::ptrdiff_t>(end), [](const StitchCommand& c) {
                           return c.type == CommandType::Jump && c.pass != StitchPass::Manual;
                       });
}

// Un tracé peut disparaître si ce qui suit ne part pas de sa dernière piqûre : tout ce qui vient
// après arrive par un saut (absolu), ou il n'y a plus rien de cousu.
bool removable(const Commands& cmds, const std::vector<Run>& runs, std::size_t r) {
    if (r + 1 >= runs.size()) {
        return r > 0;
    }
    const std::size_t next = runs[r + 1].begin;
    return next > runs[r].end && cmds[next - 1].type == CommandType::Jump;
}

// Retire les tracés marqués, avec les sauts qui y menaient.
Commands erase_runs(const Commands& cmds, const std::vector<Run>& runs,
                    const std::vector<std::uint8_t>& drop) {
    std::vector<std::uint8_t> gone(cmds.size(), 0);
    for (std::size_t r = 0; r < runs.size(); ++r) {
        if (drop[r] == 0) {
            continue;
        }
        std::size_t from = runs[r].begin;
        while (from > 0 && cmds[from - 1].type == CommandType::Jump) {
            --from;
        }
        std::fill(gone.begin() + static_cast<std::ptrdiff_t>(from),
                  gone.begin() + static_cast<std::ptrdiff_t>(runs[r].end), std::uint8_t{1});
    }
    Commands out;
    out.reserve(cmds.size());
    for (std::size_t i = 0; i < cmds.size(); ++i) {
        if (gone[i] == 0) {
            out.push_back(cmds[i]);
        }
    }
    return out;
}

// Tracés entièrement recouverts plus tard par un AUTRE objet (même preuve que les ponts cachés).
Commands drop_hidden_runs(const Commands& cmds, const document::Project& project,
                          const document::SequenceFinishing& f, SpeedReport& report) {
    HiddenTravelPlanner planner(cmds, f);
    const auto& grid = planner.grid_for_test();
    if (grid.last.empty()) {
        return cmds;
    }
    std::unordered_set<std::uint64_t> applique;
    for (const auto& obj : project.embroidery_objects) {
        if (obj.is_applique()) {
            applique.insert(obj.id.value); // lignes de placement et de découpe : repères utiles
        }
    }
    const auto& cfg = f.hidden_travel;
    const double reach =
        std::max(1, cfg.cover_thread_width.value) / 2.0 + std::max(0, cfg.cover_margin.value);
    const auto r = static_cast<std::int32_t>(std::ceil(reach / grid.cell));
    const auto covered = [&](double x, double y, std::int32_t after, std::uint64_t own) {
        const auto ix = static_cast<std::int32_t>(std::floor((x - grid.ox) / grid.cell));
        const auto iy = static_cast<std::int32_t>(std::floor((y - grid.oy) / grid.cell));
        if (ix - r < 0 || iy - r < 0 || ix + r >= grid.w || iy + r >= grid.h) {
            return false;
        }
        for (std::int32_t yy = iy - r; yy <= iy + r; ++yy) {
            for (std::int32_t xx = ix - r; xx <= ix + r; ++xx) {
                const std::int32_t last = grid.last[static_cast<std::size_t>(yy) * grid.w + xx];
                if (last <= after || cmds[static_cast<std::size_t>(last)].source.value == own) {
                    return false;
                }
            }
        }
        return true;
    };
    const auto runs = find_runs(cmds);
    std::vector<std::uint8_t> drop(runs.size(), 0);
    bool any = false;
    for (std::size_t k = 0; k < runs.size(); ++k) {
        const Run& run = runs[k];
        const std::uint64_t own = cmds[run.begin].source.value;
        if (own == 0 || applique.contains(own) || !removable(cmds, runs, k) ||
            has_pass(cmds, run, StitchPass::Manual)) {
            continue;
        }
        const auto after = static_cast<std::int32_t>(run.end - 1);
        bool hidden = covered(cmds[run.begin].pos.x.value, cmds[run.begin].pos.y.value, after, own);
        for (std::size_t i = run.begin + 1; i < run.end && hidden; ++i) {
            const double ax = cmds[i - 1].pos.x.value;
            const double ay = cmds[i - 1].pos.y.value;
            const double bx = cmds[i].pos.x.value;
            const double by = cmds[i].pos.y.value;
            const int steps =
                std::max(1, static_cast<int>(std::ceil(std::hypot(bx - ax, by - ay) / grid.cell)));
            for (int s = 1; s <= steps && hidden; ++s) {
                const double t = static_cast<double>(s) / steps;
                hidden = covered(ax + (bx - ax) * t, ay + (by - ay) * t, after, own);
            }
        }
        if (hidden) {
            drop[k] = 1;
            any = true;
            ++report.hidden_runs;
        }
    }
    return any ? erase_runs(cmds, runs, drop) : cmds;
}

// Tracés isolés trop courts : une sous-couche de quelques points ne soutient rien ; un îlot visible
// minuscule coûte deux verrous et une coupe pour une poussière.
Commands drop_tiny_runs(const Commands& cmds, const document::SpeedFinishing& speed,
                        SpeedReport& report) {
    const auto runs = find_runs(cmds);
    std::vector<std::uint8_t> drop(runs.size(), 0);
    std::unordered_map<std::uint64_t, std::size_t> visible; // tracés visibles gardés, par objet
    for (const Run& r : runs) {
        visible[cmds[r.begin].source.value] += has_pass(cmds, r, StitchPass::TopStitch) ? 1 : 0;
    }
    std::unordered_map<std::uint64_t, std::vector<std::pair<std::size_t, Box>>> boxes;
    if (speed.min_island.value > 0) {
        for (std::size_t k = 0; k < runs.size(); ++k) {
            if (has_pass(cmds, runs[k], StitchPass::TopStitch)) {
                boxes[cmds[runs[k].begin].source.value].emplace_back(k, run_box(cmds, runs[k]));
            }
        }
    }
    // Une rangée isolée se voit comme un trait, et des morceaux voisins dessinent un contour :
    // seule une tache compacte et sans voisine de son objet est une poussière.
    const auto dust = [&](std::size_t k, std::uint64_t own) {
        const Box box = run_box(cmds, runs[k]);
        const auto& others = boxes[own];
        return length_um(box.hi - box.lo) <= speed.min_island.value / 2.0 &&
               std::none_of(others.begin(), others.end(), [&](const auto& other) {
                   return other.first != k && boxes_near(box, other.second, kDustGapUm);
               });
    };
    // Du plus court au plus long : l'objet garde toujours son plus grand tracé.
    std::vector<std::pair<double, std::size_t>> byLength;
    for (std::size_t k = 0; k < runs.size(); ++k) {
        byLength.emplace_back(run_length(cmds, runs[k]), k);
    }
    std::sort(byLength.begin(), byLength.end()); // total-order-ok: (longueur, indice)
    bool any = false;
    for (const auto& [len, k] : byLength) {
        const std::uint64_t own = cmds[runs[k].begin].source.value;
        if (own == 0 || !removable(cmds, runs, k)) {
            continue;
        }
        if (len < static_cast<double>(speed.min_underlay_run.value) &&
            only_pass(cmds, runs[k], StitchPass::Underlay)) {
            drop[k] = 1;
            ++report.underlay_runs;
        } else if (len < static_cast<double>(speed.min_island.value) && visible[own] > 1 &&
                   only_pass(cmds, runs[k], StitchPass::TopStitch) && dust(k, own)) {
            drop[k] = 1;
            --visible[own];
            ++report.islands;
        }
        any = any || drop[k] != 0;
    }
    return any ? erase_runs(cmds, runs, drop) : cmds;
}

// Types dont les tracés visibles peuvent échanger leur ordre et leur sens sans que cela se voie :
// même fil, même matière, bords jointifs.
bool is_loose(const document::EmbroideryObject& o) {
    return std::holds_alternative<document::RunningStitchParams>(o.params) || o.is_tatami() ||
           o.is_directional() || o.is_contour_fill() || o.is_radial_fill() || o.is_spiral_fill();
}

Commands reorder_islands(const Commands& cmds, const document::Project& project,
                         const document::SequenceFinishing& f, SpeedReport& report) {
    std::unordered_map<std::uint64_t, const document::EmbroideryObject*> objects;
    for (const auto& obj : project.embroidery_objects) {
        if (!obj.is_applique() && obj.connector == document::ConnectorMode::Inherit) {
            objects.emplace(obj.id.value, &obj);
        }
    }
    const double radius = std::max(1, f.hidden_travel.cover_thread_width.value) / 2.0;
    const auto runs = find_runs(cmds);
    Commands out;
    out.reserve(cmds.size());
    std::size_t cursor = 0;
    for (std::size_t rb = 0; rb < runs.size();) {
        const std::uint64_t own = cmds[runs[rb].begin].source.value;
        const auto found = objects.find(own);
        const auto usable = [&](const Run& r) { return !has_pass(cmds, r, StitchPass::Manual); };
        std::size_t re = rb + 1;
        if (found != objects.end() && usable(runs[rb])) {
            while (re < runs.size() && cmds[runs[re].begin].source.value == own &&
                   usable(runs[re]) && only_plain_jumps(cmds, runs[re - 1].end, runs[re].begin)) {
                ++re;
            }
        }
        const std::size_t n = re - rb;
        if (n < 2) {
            rb = re;
            continue;
        }
        const bool loose = is_loose(*found->second);
        optimization::PathProblem problem;
        problem.trim_threshold_um = f.trim_threshold.value;
        problem.nodes.reserve(n);
        std::vector<Footprint> prints(n);
        std::vector<std::uint8_t> plain(n, 0); // couche visible seule, sans liaison à cacher
        for (std::size_t k = 0; k < n; ++k) {
            const Run& r = runs[rb + k];
            plain[k] = only_pass(cmds, r, StitchPass::TopStitch) ? 1 : 0;
            const bool reversible =
                only_pass(cmds, r, StitchPass::Underlay) || (loose && plain[k] != 0);
            problem.nodes.push_back({cmds[r.begin].pos, cmds[r.end - 1].pos, reversible});
            prints[k] = build_footprint(cmds, r.begin, r.end, radius);
        }
        problem.preds.resize(n);
        for (std::size_t b = 1; b < n; ++b) {
            for (std::size_t a = 0; a < b; ++a) {
                // Sous-couche ou liaison cachée de `a` : doit rester sous ce qui la recouvre.
                const bool matters = !loose || plain[a] == 0;
                if (matters && footprints_touch(prints[a], prints[b])) {
                    problem.preds[b].push_back(a);
                }
            }
        }
        if (rb > 0 && only_plain_jumps(cmds, runs[rb - 1].end, runs[rb].begin)) {
            problem.before = cmds[runs[rb - 1].end - 1].pos;
        }
        if (re < runs.size() && only_plain_jumps(cmds, runs[re - 1].end, runs[re].begin)) {
            problem.after = cmds[runs[re].begin].pos;
        }
        const auto order = optimization::plan_path(problem);
        bool same = true;
        for (std::size_t k = 0; k < n; ++k) {
            same = same && order[k] == optimization::PathStep{k, false};
        }
        if (same) {
            rb = re;
            continue;
        }
        ++report.island_groups;
        std::vector<optimization::PathStep> original(n);
        for (std::size_t k = 0; k < n; ++k) {
            original[k] = {k, false};
        }
        problem.trim_penalty_um = 0.0; // longueur seule
        report.island_saved_um +=
            optimization::path_cost(problem, original) - optimization::path_cost(problem, order);
        // Réécriture : le saut d'arrivée du groupe vise le nouveau premier tracé, un seul saut
        // entre deux tracés.
        std::size_t head = runs[rb].begin;
        while (head > cursor && cmds[head - 1].type == CommandType::Jump) {
            --head;
        }
        out.insert(out.end(), cmds.begin() + static_cast<std::ptrdiff_t>(cursor),
                   cmds.begin() + static_cast<std::ptrdiff_t>(head));
        for (const auto& step : order) {
            const Run& r = runs[rb + step.node];
            Commands body(cmds.begin() + static_cast<std::ptrdiff_t>(r.begin),
                          cmds.begin() + static_cast<std::ptrdiff_t>(r.end));
            if (step.reversed) {
                std::reverse(body.begin(), body.end());
            }
            out.push_back(
                {body.front().pos, CommandType::Jump, body.front().source, StitchPass::Travel});
            out.insert(out.end(), body.begin(), body.end());
        }
        cursor = runs[re - 1].end;
        rb = re;
    }
    out.insert(out.end(), cmds.begin() + static_cast<std::ptrdiff_t>(cursor), cmds.end());
    return out;
}

// Points alignés réunis : un point intérieur est retiré tant que la corde qui le remplace reste
// assez courte, passe assez près de chaque point retiré, et avance toujours dans le même sens (un
// aller-retour ou un point triple garde ses piqûres).
template <class Eligible>
Commands merge_straight(const Commands& cmds, double maxLen, double deviation, Eligible eligible,
                        std::size_t& merged) {
    Commands out;
    out.reserve(cmds.size());
    std::vector<Vec2um> removed; // depuis le dernier point gardé
    for (std::size_t i = 0; i < cmds.size(); ++i) {
        const StitchCommand& c = cmds[i];
        const bool inside = i > 0 && i + 1 < cmds.size() && c.type == CommandType::Stitch &&
                            cmds[i - 1].type == CommandType::Stitch &&
                            cmds[i + 1].type == CommandType::Stitch && !out.empty();
        if (inside && eligible(cmds[i - 1]) && eligible(c) && eligible(cmds[i + 1]) &&
            cmds[i - 1].source == c.source && cmds[i + 1].source == c.source) {
            const Vec2um a = out.back().pos;
            const Vec2um b = cmds[i + 1].pos;
            const double dx = static_cast<double>(b.x.value) - a.x.value;
            const double dy = static_cast<double>(b.y.value) - a.y.value;
            const double len = std::hypot(dx, dy);
            bool ok = len > 0.0 && len <= maxLen;
            double at = 0.0; // avancée le long de la corde
            const auto check = [&](Vec2um p) {
                const double px = static_cast<double>(p.x.value) - a.x.value;
                const double py = static_cast<double>(p.y.value) - a.y.value;
                const double t = (px * dx + py * dy) / len;
                ok = ok && t >= at && t <= len && std::abs(px * dy - py * dx) / len <= deviation;
                at = t;
            };
            if (ok) {
                for (const Vec2um p : removed) {
                    check(p);
                }
                check(c.pos);
            }
            if (ok) {
                removed.push_back(c.pos);
                ++merged;
                continue;
            }
        }
        removed.clear();
        out.push_back(c);
    }
    return out;
}

} // namespace

std::vector<StitchCommand> apply_speed_passes(std::vector<StitchCommand> cmds,
                                              const document::Project& project,
                                              const document::SequenceFinishing& f,
                                              SpeedReport& report) {
    const document::SpeedFinishing& speed = f.speed;
    if (speed.drop_hidden_runs) {
        cmds = drop_hidden_runs(cmds, project, f, report);
    }
    if (speed.min_underlay_run.value > 0 || speed.min_island.value > 0) {
        cmds = drop_tiny_runs(cmds, speed, report);
    }
    if (speed.reorder_islands) {
        cmds = reorder_islands(cmds, project, f, report);
    }
    if (speed.hidden_max_stitch.value > 0) {
        cmds = merge_straight(
            cmds, speed.hidden_max_stitch.value, kHiddenDeviationUm,
            [](const StitchCommand& c) {
                return c.pass == StitchPass::Underlay || c.pass == StitchPass::Travel;
            },
            report.hidden_merged);
    }
    if (speed.straight_max_stitch.value > 0) {
        std::unordered_set<std::uint64_t> contours;
        for (const auto& obj : project.embroidery_objects) {
            const auto* run = std::get_if<document::RunningStitchParams>(&obj.params);
            // Point tige : le décalage latéral fait le motif.
            if (run != nullptr && run->style != document::RunningStyle::Stem) {
                contours.insert(obj.id.value);
            }
        }
        cmds = merge_straight(
            cmds, speed.straight_max_stitch.value, kVisibleDeviationUm,
            [&](const StitchCommand& c) {
                return c.pass == StitchPass::TopStitch && contours.contains(c.source.value);
            },
            report.straight_merged);
    }
    return cmds;
}

} // namespace openstitch::stitch_generation
