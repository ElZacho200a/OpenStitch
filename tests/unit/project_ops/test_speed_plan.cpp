// SPDX-License-Identifier: Apache-2.0
// HP-SEQ-009 -- plan « Vitesse maximale » : chaque optimisation fait gagner du temps sur au moins
// un motif, le plan est annulable en une étape et ne change jamais une superposition.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <stop_token>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include "openstitch/commands/undo_stack.hpp"
#include "openstitch/document/project.hpp"
#include "openstitch/project_ops/errors.hpp"
#include "openstitch/project_ops/operations.hpp"
#include "openstitch/project_ops/speed_plan.hpp"
#include "openstitch/stitch_generation/overrides.hpp"

namespace {

using namespace openstitch;
using project_ops::SpeedLevel;
using project_ops::SpeedPlan;
using Rgb = std::array<std::uint8_t, 3>;

constexpr Rgb kRed{200, 0, 0};
constexpr Rgb kBlue{0, 0, 200};

geometry::PathNode node(double x, double y) {
    geometry::PathNode n;
    n.pos = Vec2um{Micrometers{static_cast<std::int32_t>(std::lround(x * 1000.0))},
                   Micrometers{static_cast<std::int32_t>(std::lround(y * 1000.0))}};
    return n;
}

geometry::Path rect_path(double x, double y, double w, double h) {
    geometry::Path p;
    p.nodes = {node(x, y), node(x + w, y), node(x + w, y + h), node(x, y + h)};
    p.closed = true;
    return p;
}

geometry::PathSet rect(double x, double y, double w, double h) {
    geometry::PathSet set;
    set.outer = rect_path(x, y, w, h);
    return set;
}

geometry::PathSet disc(double x, double y, double r) {
    geometry::PathSet set;
    set.outer.closed = true;
    for (int i = 0; i < 48; ++i) {
        const double t = 2.0 * 3.14159265358979 * i / 48.0;
        set.outer.nodes.push_back(node(x + r * std::cos(t), y + r * std::sin(t)));
    }
    return set;
}

document::EmbroideryObject& add(document::Project& p, std::vector<geometry::PathSet> shape, Rgb rgb,
                                document::StitchParams params) {
    document::VectorObject v;
    v.id = p.object_ids.next();
    v.paths = std::move(shape);
    p.vector_objects.push_back(v);
    document::EmbroideryObject e;
    e.id = p.object_ids.next();
    e.source_vector = v.id;
    e.rgb = rgb;
    e.params = std::move(params);
    p.embroidery_objects.push_back(std::move(e));
    return p.embroidery_objects.back();
}

document::TatamiParams rich_tatami() {
    document::TatamiParams t;
    t.underlay_edge = true;
    t.underlay_parallel = true;
    return t;
}

document::SatinParams column(double x, double y, double w, double h) {
    document::SatinParams s;
    s.rail_a.nodes = {node(x, y), node(x, y + h)};
    s.rail_b.nodes = {node(x + w, y), node(x + w, y + h)};
    s.underlay_edge = true;
    return s;
}

// Couleurs alternées, carrés éloignés cousus en zigzag, ponts et filtre coupés.
document::Project scattered() {
    document::Project p;
    p.finishing.hidden_travel.enabled = false;
    p.finishing.filter_short_stitches = false;
    int i = 0;
    for (const double x : {0.0, 60.0, 20.0, 80.0, 40.0, 100.0}) {
        add(p, {rect(x, 0, 12, 12)}, i++ % 2 == 0 ? kRed : kBlue, rich_tatami());
    }
    return p;
}

// Superposition : petites formes d'un autre fil posées sur un fond, une forme entièrement cachée.
document::Project stacked() {
    document::Project p;
    p.finishing.hidden_travel.enabled = false;
    add(p, {rect(20, 20, 6, 6)}, kBlue, document::RunningStitchParams{});
    add(p, {rect(0, 0, 30, 30)}, kRed, rich_tatami());
    add(p, {rect(40, 0, 30, 30)}, kRed, rich_tatami());
    add(p, {rect(15, 5, 40, 20)}, kBlue, rich_tatami());
    return p;
}

// Un seul objet en plusieurs îlots, sans liaisons cachées.
document::Project islands() {
    document::Project p;
    p.finishing.hidden_travel.enabled = false;
    std::vector<geometry::PathSet> shape;
    for (const double x : {0.0, 40.0, 10.0, 30.0, 20.0}) {
        shape.push_back(rect(x, 0, 6, 6));
        shape.push_back(rect(x + 7.6, 0, 0.8, 0.8)); // poussière
    }
    auto frame = rect(0, 10, 50, 40);
    frame.holes.push_back(rect_path(10, 18, 8, 24));
    frame.holes.push_back(rect_path(30, 18, 8, 24));
    shape.push_back(frame);
    add(p, std::move(shape), kRed, rich_tatami());
    return p;
}

document::Project contours() {
    document::Project p;
    document::RunningStitchParams run;
    run.stitch_length = Micrometers{2'000};
    add(p, {rect(0, 0, 50, 50)}, kRed, run);
    add(p, {disc(80, 20, 15)}, kRed, run);
    add(p, {disc(20, 80, 15)}, kRed, run);
    return p;
}

document::Project satins() {
    document::Project p;
    for (int i = 0; i < 4; ++i) {
        const double x = i * 4.6;
        add(p, {rect(x, 0, 4, 30)}, kRed, column(x, 0, 4, 30));
    }
    return p;
}

// Rectangles jointifs de même fil.
document::Project adjacent() {
    document::Project p;
    for (int i = 0; i < 4; ++i) {
        document::RunningStitchParams run;
        add(p, {rect(i * 20.0, 0, 20, 20)}, kRed, run);
    }
    for (int i = 0; i < 3; ++i) {
        add(p, {rect(i * 10.8, 40, 10, 10)}, kRed, rich_tatami());
    }
    return p;
}

// Contours de même fil dont les départs sont sous un fond d'un autre fil cousu ensuite.
// `apart` : un objet par contour ; sinon un seul objet en deux contours.
document::Project covered_loops(bool apart, double gap, bool levels = false) {
    document::Project p;
    auto& h = p.finishing.hidden_travel;
    h.between_objects = levels; // faux : niveaux coupés par l'utilisateur
    h.within_object = levels;
    h.reorder_underlay = levels;
    const document::RunningStitchParams run;
    if (apart) {
        add(p, {rect(0, 20, 12, 20)}, kRed, run);
        add(p, {rect(gap, 20, 12, 20)}, kRed, run);
    } else {
        add(p, {rect(0, 20, 12, 20), rect(gap, 20, 12, 20)}, kRed, run);
    }
    add(p, {rect(-5, 8, gap + 30, 17)}, kBlue, document::TatamiParams{});
    return p;
}

// Détails du même fil posés sur un fond déjà cousu.
document::Project details() {
    document::Project p;
    const document::RunningStitchParams run;
    add(p, {rect(0, 0, 60, 40)}, kRed, document::TatamiParams{});
    add(p, {rect(8, 10, 10, 10)}, kRed, run);
    add(p, {rect(35, 15, 10, 10)}, kRed, run);
    return p;
}

// Contours dos à dos, départs à 0,4 mm l'un de l'autre.
document::Project close_loops() {
    document::Project p;
    const document::RunningStitchParams run;
    add(p, {rect(0, 0, -20, 20)}, kRed, run);
    add(p, {rect(0.4, 0, 20, 20)}, kRed, run);
    return p;
}

// Un objet fait de contours éloignés, dessinés dans le désordre.
document::Project shuffled_loops() {
    document::Project p;
    std::vector<geometry::PathSet> shape;
    for (const double x : {0.0, 80.0, 20.0, 60.0, 40.0}) {
        shape.push_back(rect(x, 0, 6, 6));
    }
    add(p, std::move(shape), kRed, document::RunningStitchParams{});
    return p;
}

// Fond entièrement recouvert en son centre, filtre des points courts coupé.
document::Project badge() {
    document::Project p;
    p.finishing.filter_short_stitches = false;
    add(p, {disc(25, 25, 25)}, kRed, document::TatamiParams{});
    add(p, {disc(25, 25, 12)}, kBlue, document::TatamiParams{});
    return p;
}

// Petits îlots verrouillés : leurs réglages ne bougent pas, leur sous-couche se réduit à des
// miettes.
document::Project crumbs() {
    document::Project p;
    p.finishing.hidden_travel.enabled = false;
    std::vector<geometry::PathSet> shape;
    int i = 0;
    for (const double side : {1.2, 1.4, 1.6, 1.8, 2.0, 2.4}) {
        shape.push_back(rect(10.0 * i++, 0, side, side));
    }
    add(p, std::move(shape), kRed, rich_tatami()).locked = true;
    return p;
}

SpeedPlan plan_of(const document::Project& p, SpeedLevel level) {
    auto plan = project_ops::plan_speed(p, level);
    REQUIRE(plan.has_value());
    return std::move(*plan);
}

stitch::StitchSequence sew(const document::Project& p) {
    auto s = stitch_generation::effective_sequence(p);
    REQUIRE(s.has_value());
    return std::move(*s);
}

std::size_t rank(const document::Project& p, ObjectId id) {
    for (std::size_t i = 0; i < p.embroidery_objects.size(); ++i) {
        if (p.embroidery_objects[i].id == id) {
            return i;
        }
    }
    return p.embroidery_objects.size();
}

} // namespace

TEST_CASE("speed plan : every optimisation of the catalogue pays off somewhere", "[speed]") {
    const std::vector<std::pair<const char*, std::function<document::Project()>>> scenes = {
        {"scattered", scattered},
        {"stacked", stacked},
        {"islands", islands},
        {"contours", contours},
        {"satins", satins},
        {"adjacent", adjacent},
        {"under (1 obj)", [] { return covered_loops(false, 30); }},
        {"under (2 obj)", [] { return covered_loops(true, 30); }},
        {"under (70 mm)", [] { return covered_loops(true, 70, true); }},
        {"details", details},
        {"close", close_loops},
        {"shuffled", shuffled_loops},
        {"badge", badge},
        {"crumbs", crumbs}};
    std::map<std::string, std::string> gains;
    std::vector<std::string> ids;
    for (const auto& [name, make] : scenes) {
        const auto project = make();
        for (const auto level : {SpeedLevel::SameLook, SpeedLevel::Lighter}) {
            const auto plan = plan_of(project, level);
            INFO(name);
            CHECK(plan.after.seconds < plan.before.seconds);
            CHECK(plan.after.trims <= plan.before.trims);
            // Un pont ajoute quelques points, seulement s'il supprime une coupe.
            CHECK((plan.after.stitches <= plan.before.stitches ||
                   plan.after.trims < plan.before.trims));
            CHECK(plan.after.color_changes <= plan.before.color_changes);
            for (const auto& s : plan.steps) {
                if (std::find(ids.begin(), ids.end(), s.id) == ids.end()) {
                    ids.push_back(s.id);
                }
                if (s.applied && !gains.contains(s.id)) {
                    char line[200];
                    std::snprintf(
                        line, sizeof line, "%-20s %-13s %+7.1f s %+5d points %+3d coupes",
                        s.id.c_str(), name, s.after.seconds - s.before.seconds,
                        static_cast<int>(s.after.stitches) - static_cast<int>(s.before.stitches),
                        static_cast<int>(s.after.trims) - static_cast<int>(s.before.trims));
                    gains[s.id] = line;
                }
            }
        }
    }
    CHECK(ids.size() == 29);
    for (const auto& id : ids) {
        INFO("étape sans gain mesuré : " << id);
        CHECK(gains.contains(id));
        if (gains.contains(id)) {
            std::printf("%s\n", gains[id].c_str());
        }
    }
}

TEST_CASE("speed plan : one undo step, promise kept, deterministic", "[speed]") {
    auto project = islands();
    const auto before = sew(project);
    const auto plan = plan_of(project, SpeedLevel::Lighter);
    REQUIRE(plan.changes());
    CHECK(plan.applied_count() > 3);
    CHECK(sew(project).commands == before.commands); // calculer ne modifie rien

    commands::UndoStack stack;
    stack.execute(project_ops::make_speed_command(project, plan), project);
    const auto measured = project_ops::measure_speed(project);
    REQUIRE(measured.has_value());
    CHECK(*measured == plan.after);
    const auto fast = sew(project);
    REQUIRE(stack.undo(project));
    CHECK(sew(project).commands == before.commands);
    CHECK(project.finishing == islands().finishing);

    const auto again = plan_of(project, SpeedLevel::Lighter);
    stack.execute(project_ops::make_speed_command(project, again), project);
    CHECK(sew(project).commands == fast.commands);
}

TEST_CASE("speed plan : stacking order and locked objects are kept", "[speed]") {
    auto project = stacked();
    const auto base = project.embroidery_objects[1].id;
    const auto top = project.embroidery_objects[3].id;
    const auto plan = plan_of(project, SpeedLevel::Lighter);
    commands::UndoStack stack;
    stack.execute(project_ops::make_speed_command(project, plan), project);
    CHECK(rank(project, base) < rank(project, top));

    auto locked = scattered();
    const auto id = locked.embroidery_objects[1].id;
    locked.embroidery_objects[1].locked = true;
    const auto params = locked.embroidery_objects[1].params;
    stack.execute(project_ops::make_speed_command(locked, plan_of(locked, SpeedLevel::Lighter)),
                  locked);
    CHECK(rank(locked, id) == 1);
    CHECK(locked.findEmbroidery(id)->params == params);
}

TEST_CASE("speed plan : manual retouches survive", "[speed]") {
    auto project = contours();
    auto& object = project.embroidery_objects[1];
    const auto view = stitch_generation::edit_view(project, object.id);
    REQUIRE(view.has_value());
    document::StitchOverride move;
    move.base_index = 5;
    move.moved_to = view->raw[5].pos + Vec2um{Micrometers{700}, Micrometers{0}};
    object.overrides.push_back(move);
    object.edited_fingerprint = view->fingerprint;
    object.edited_point_count = view->point_count;
    const auto target = *move.moved_to;
    const auto id = object.id;
    commands::UndoStack stack;
    stack.execute(project_ops::make_speed_command(project, plan_of(project, SpeedLevel::Lighter)),
                  project);
    const auto s = sew(project);
    CHECK(std::any_of(s.commands.begin(), s.commands.end(), [&](const stitch::StitchCommand& c) {
        return c.source == id && c.type == stitch::CommandType::Stitch && c.pos == target;
    }));
}

TEST_CASE("speed plan : cancelled, imported and unknown level", "[speed]") {
    std::stop_source stop;
    stop.request_stop();
    TaskContext task;
    task.stop = stop.get_token();
    const auto cancelled = project_ops::plan_speed(islands(), SpeedLevel::SameLook, task);
    REQUIRE_FALSE(cancelled.has_value());
    CHECK(cancelled.error().category == ErrorCategory::Cancelled);

    auto project = islands();
    project.imported_design.emplace();
    CHECK_FALSE(project_ops::plan_speed(project, SpeedLevel::SameLook).has_value());

    auto other = islands();
    const auto refused =
        project_ops::apply_operation(other, R"({"op":"optimize_speed","level":"warp"})");
    CHECK_FALSE(refused.ok);
    const auto done =
        project_ops::apply_operation(other, R"({"op":"optimize_speed","level":"same_look"})");
    REQUIRE(done.ok);
    const auto result = nlohmann::json::parse(done.outcomes[0].result_json);
    CHECK(result["changed"] == true);
    CHECK(result["after"]["seconds"] < result["before"]["seconds"]);
    CHECK(result["steps"].size() == 18);
}
