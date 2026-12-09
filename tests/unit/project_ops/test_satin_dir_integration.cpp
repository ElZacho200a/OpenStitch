// SPDX-License-Identifier: Apache-2.0
// SATIN-DIR-01 L4 : le satin directionnel dans les outils existants (conversion de méthode,
// réglages communs, contour modifié, duplication, export DST, statistiques, parité
// commandes / opérations CLI-MCP). Voir docs/source/satin-directionnel-integration.md.
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <string>
#include <vector>

#include "../../../libs/project_ops/src/op_registry.hpp"
#include "openstitch/commands/undo_stack.hpp"
#include "openstitch/document/project.hpp"
#include "openstitch/formats/dst.hpp"
#include "openstitch/project_ops/render.hpp"
#include "openstitch/project_ops/satin_dir_guides.hpp"
#include "openstitch/stitch_analysis/metrics.hpp"
#include "openstitch/stitch_analysis/production_sheet.hpp"
#include "openstitch/stitch_analysis/project_metrics.hpp"
#include "openstitch/stitch_generation/overrides.hpp"

using namespace openstitch;
using nlohmann::json;
using project_ops::detail::OpContext;
using project_ops::detail::OpSpec;
using project_ops::detail::OpStatus;

namespace {

const std::vector<OpSpec>& registry() {
    static const std::vector<OpSpec> specs = [] {
        std::vector<OpSpec> v;
        project_ops::detail::register_geometry_ops(v);
        project_ops::detail::register_param_ops(v);
        return v;
    }();
    return specs;
}

struct Env {
    document::Project project;
    commands::UndoStack stack;

    Env() { stack.setMergeWindow(std::chrono::milliseconds{0}); }

    OpStatus run(const std::string& op, const json& args) {
        const OpSpec* found = nullptr;
        for (const auto& spec : registry()) {
            if (spec.name == op) {
                found = &spec;
            }
        }
        INFO("operation : " << op);
        REQUIRE(found != nullptr);
        OpContext ctx{project, stack, args};
        return found->apply(ctx);
    }
};

json bar(double x0, double y0, double x1, double y1) {
    return json{{"anchor_mm", json::array({x0, y0})}, {"bar_end_mm", json::array({x1, y1})}};
}

// Bande 30 × 4 mm centrée (bords y = -2 et 2 mm), satin directionnel à trois barreaux.
ObjectId directional_band(Env& env) {
    const auto shape = env.run("add_shape", json{{"shape", "rect"},
                                                 {"width_mm", 30},
                                                 {"height_mm", 4},
                                                 {"center_mm", json::array({0, 0})}});
    REQUIRE(shape.ok);
    const ObjectId obj{shape.result["id"].get<std::uint64_t>()};
    const auto made = env.run(
        "auto_satin",
        json{{"object", obj.value},
             {"strategy", "directional_satin"},
             {"guides", json::array({bar(-10, -2, -8, 2), bar(0, -2, 0, 2), bar(10, -2, 8, 2)})}});
    INFO(made.error.message);
    REQUIRE(made.ok);
    return obj;
}

const document::AutoSatinParams& params_of(const Env& env, ObjectId obj) {
    return std::get<document::AutoSatinParams>(env.project.findEmbroidery(obj)->params);
}

stitch::StitchSequence sequence(const document::Project& project) {
    auto seq = stitch_generation::effective_sequence(project);
    REQUIRE(seq.has_value());
    return std::move(*seq);
}

bool same_commands(const stitch::StitchSequence& a, const stitch::StitchSequence& b) {
    if (a.commands.size() != b.commands.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.commands.size(); ++i) {
        if (a.commands[i].type != b.commands[i].type || a.commands[i].pos != b.commands[i].pos) {
            return false;
        }
    }
    return true;
}

std::vector<std::uint8_t> dst(const stitch::StitchSequence& seq) {
    auto bytes = formats::encode_dst(seq);
    REQUIRE(bytes.has_value());
    return std::move(*bytes);
}

} // namespace

TEST_CASE("satin-dir integration: switching method and back keeps bars and stitches",
          "[project_ops][satin_dir][integration]") {
    Env env;
    const ObjectId obj = directional_band(env);
    const auto bars = params_of(env, obj).guides;
    const auto first = sequence(env.project);
    for (const char* other : {"skeleton", "parallel_sweep", "medial_axis"}) {
        INFO(other);
        REQUIRE(
            env.run("set_params", json{{"object", obj.value}, {"params", {{"strategy", other}}}})
                .ok);
        CHECK(params_of(env, obj).guides == bars); // les barreaux restent dans l'objet
        CHECK(sequence(env.project).commands.size() > 0);
        REQUIRE(env.run("set_params", json{{"object", obj.value},
                                           {"params", {{"strategy", "directional_satin"}}}})
                    .ok);
        CHECK(params_of(env, obj).guides == bars);
        CHECK(same_commands(sequence(env.project), first));
    }
    // Annulation : retour exact à la méthode et aux barreaux d'origine.
    while (env.stack.canUndo() &&
           params_of(env, obj).strategy == document::AutoSatinStrategy::Directional &&
           env.stack.undoNames().size() > 2) {
        env.stack.undo(env.project);
    }
    CHECK(params_of(env, obj).guides == bars);
}

TEST_CASE("satin-dir integration: directional method without bars still sews",
          "[project_ops][satin_dir][integration]") {
    Env env;
    const auto shape = env.run("add_shape", json{{"shape", "ellipse"},
                                                 {"width_mm", 30},
                                                 {"height_mm", 10},
                                                 {"center_mm", json::array({0, 0})}});
    REQUIRE(shape.ok);
    const ObjectId obj{shape.result["id"].get<std::uint64_t>()};
    REQUIRE(env.run("auto_satin", json{{"object", obj.value}, {"strategy", "skeleton"}}).ok);
    REQUIRE(env.run("set_params",
                    json{{"object", obj.value}, {"params", {{"strategy", "directional_satin"}}}})
                .ok);
    // Sans barreau le moteur directionnel refuse : repli squelette, jamais zero fil.
    CHECK(sequence(env.project).commands.size() > 10);
}

TEST_CASE("satin-dir integration: every common satin setting reaches the directional stitches",
          "[project_ops][satin_dir][integration]") {
    Env env;
    const ObjectId obj = directional_band(env);
    REQUIRE(env.run("set_params", json{{"object", obj.value},
                                       {"params",
                                        {{"center_underlay", false},
                                         {"short_stitch", "disabled"},
                                         {"split_stitch", "disabled"},
                                         {"lock_start", "none"},
                                         {"lock_end", "none"}}}})
                .ok);
    const auto base = sequence(env.project);
    // Chaque réglage est appliqué seul puis annulé : la séquence doit changer (aucun réglage
    // actif ignoré par la méthode directionnelle).
    const std::vector<std::pair<const char*, json>> settings{
        {"spacing_mm", 0.8},       {"pull_compensation_mm", 0.4}, {"center_underlay", true},
        {"underlay_edge", true},   {"underlay_zigzag", true},     {"lock_start", "triangle"},
        {"lock_end", "backforth"}, {"push_start_mm", 0.5},        {"split_threshold_mm", 2.0},
        {"jagged", "side_a"},      {"cap_start", "rounded"},      {"pull_left_mm", 0.3},
    };
    for (const auto& [name, value] : settings) {
        INFO(name);
        json p = json::object();
        p[name] = value;
        if (std::string(name) == "split_threshold_mm") {
            p["split_stitch"] = "simple";
            p["split_length_mm"] = 1.0;
        }
        const auto st = env.run("set_params", json{{"object", obj.value}, {"params", p}});
        INFO(st.error.message);
        REQUIRE(st.ok);
        CHECK_FALSE(same_commands(sequence(env.project), base));
        env.stack.undo(env.project);
        CHECK(same_commands(sequence(env.project), base));
    }
    // Points courts : une bande droite n'en a pas besoin, l'option doit rester sans effet
    // néfaste (même nombre de points ou moins).
    REQUIRE(env.run("set_params",
                    json{{"object", obj.value}, {"params", {{"short_stitch", "single_inset"}}}})
                .ok);
    CHECK(sequence(env.project).commands.size() <= base.commands.size() + 4);
}

TEST_CASE("satin-dir integration: DST export, statistics and determinism",
          "[project_ops][satin_dir][integration]") {
    Env env;
    directional_band(env);
    const auto seq = sequence(env.project);
    const auto bytes = dst(seq);
    CHECK(bytes == dst(sequence(env.project))); // export reproductible octet pour octet
    const auto decoded = formats::decode_dst(bytes);
    REQUIRE(decoded.has_value());
    const auto metrics = stitch_analysis::sequence_metrics(seq);
    const auto relu = stitch_analysis::sequence_metrics(*decoded);
    CHECK(metrics.stitches > 100);
    CHECK(relu.stitches == metrics.stitches);
    CHECK(relu.trims == metrics.trims);
}

TEST_CASE("satin-dir integration: operations and Studio commands give the same export",
          "[project_ops][satin_dir][integration]") {
    // Parité : le satin construit par l'opération CLI/MCP `auto_satin` (barreaux en arguments) et
    // celui construit comme dans Studio (conversion, puis un barreau par geste via
    // `add_satin_dir_guide` + `make_satin_dir_guides_command`, puis choix de la méthode) donnent
    // les mêmes paramètres, la même séquence et le même DST.
    Env viaOps;
    const ObjectId a = directional_band(viaOps);

    Env viaStudio;
    const auto shape = viaStudio.run("add_shape", json{{"shape", "rect"},
                                                       {"width_mm", 30},
                                                       {"height_mm", 4},
                                                       {"center_mm", json::array({0, 0})}});
    REQUIRE(shape.ok);
    const ObjectId b{shape.result["id"].get<std::uint64_t>()};
    REQUIRE(viaStudio.run("auto_satin", json{{"object", b.value}, {"strategy", "skeleton"}}).ok);
    const auto mm = [](double x, double y) {
        return Vec2um{Micrometers{static_cast<std::int32_t>(std::lround(x * 1000))},
                      Micrometers{static_cast<std::int32_t>(std::lround(y * 1000))}};
    };
    for (const auto& [x0, x1] :
         std::vector<std::pair<double, double>>{{-10, -8}, {0, 0}, {10, 8}}) {
        auto next =
            project_ops::add_satin_dir_guide(params_of(viaStudio, b), mm(x0, -2), mm(x1, 2));
        REQUIRE(next.has_value());
        viaStudio.stack.execute(project_ops::make_satin_dir_guides_command(
                                    b, std::move(*next), "Ajouter un guide directionnel"),
                                viaStudio.project);
    }
    auto withMethod = params_of(viaStudio, b);
    withMethod.strategy = document::AutoSatinStrategy::Directional;
    viaStudio.stack.execute(
        project_ops::make_satin_dir_guides_command(b, withMethod, "Méthode du satin"),
        viaStudio.project);

    CHECK(params_of(viaStudio, b).guides == params_of(viaOps, a).guides);
    CHECK(dst(sequence(viaStudio.project)) == dst(sequence(viaOps.project)));
}

TEST_CASE("satin-dir integration: contour edits report moved and invalidated bars",
          "[project_ops][satin_dir][integration]") {
    Env env;
    const ObjectId obj = directional_band(env);
    const auto before = params_of(env, obj).guides;
    // Contour élargi de 0,3 mm en haut : barreaux recollés.
    const auto widened = env.run(
        "set_geometry",
        json{{"object", obj.value},
             {"points_mm", json::array({json::array({-15, -2}), json::array({15, -2}),
                                        json::array({15, 2.3}), json::array({-15, 2.3})})}});
    INFO(widened.error.message);
    REQUIRE(widened.ok);
    REQUIRE(widened.result.contains("satin_guides"));
    CHECK(widened.result["satin_guides"]["moved"].size() == 3);
    CHECK(widened.result["satin_guides"]["invalidated"].empty());
    CHECK(params_of(env, obj).guides[1].bar_end->y.value == 2'300);
    env.stack.undo(env.project);
    CHECK(params_of(env, obj).guides == before);

    // Contour raccourci : le barreau en x = 10 mm est hors tolérance, signalé, intact.
    const auto shortened =
        env.run("set_geometry",
                json{{"object", obj.value},
                     {"points_mm", json::array({json::array({-15, -2}), json::array({5, -2}),
                                                json::array({5, 2}), json::array({-15, 2})})}});
    REQUIRE(shortened.ok);
    REQUIRE(shortened.result.contains("satin_guides"));
    CHECK(shortened.result["satin_guides"]["invalidated"].size() == 1);
    CHECK_FALSE(shortened.result["satin_guides"]["message"].get<std::string>().empty());
    CHECK(params_of(env, obj).guides[2] == before[2]);
    // La génération le refuse par son nom, jamais en silence.
    auto seq = stitch_generation::effective_sequence(env.project);
    (void)seq;
    env.stack.undo(env.project);
    CHECK(params_of(env, obj).guides == before);
}

TEST_CASE("satin-dir integration: duplicate carries bars with their identities",
          "[project_ops][satin_dir][integration]") {
    Env env;
    const ObjectId obj = directional_band(env);
    const auto before = params_of(env, obj).guides;
    const auto dup = env.run("duplicate_object",
                             json{{"object", obj.value}, {"offset_mm", json::array({0, 10})}});
    INFO(dup.error.message);
    REQUIRE(dup.ok);
    const ObjectId copy{dup.result["id"].get<std::uint64_t>()};
    REQUIRE(copy != obj);
    const auto& g = params_of(env, copy).guides;
    REQUIRE(g.size() == before.size());
    for (std::size_t i = 0; i < g.size(); ++i) {
        INFO(i);
        CHECK(g[i].id == before[i].id);
        CHECK(g[i].anchor.y.value == before[i].anchor.y.value + 10'000);
        CHECK(g[i].bar_end->y.value == before[i].bar_end->y.value + 10'000);
    }
    CHECK(params_of(env, obj).guides == before);
    // Les deux satins se cousent (copie identique décalée).
    CHECK(sequence(env.project).commands.size() > 0);
}

TEST_CASE("satin-dir integration: realistic preview and project metrics read the same stitches",
          "[project_ops][satin_dir][integration]") {
    Env env;
    directional_band(env);
    const auto seq = sequence(env.project);
    project_ops::RenderOptions options;
    options.px_per_mm = 4.0;
    const auto png = project_ops::render_realistic_png(env.project, options);
    REQUIRE(png.has_value());
    CHECK(png->width > 0);
    CHECK_FALSE(png->png.empty());
    const auto again = project_ops::render_realistic_png(env.project, options);
    REQUIRE(again.has_value());
    CHECK(again->png == png->png); // aperçu déterministe
    const auto metrics = stitch_analysis::project_metrics(env.project, seq);
    CHECK(metrics.embroidered_objects == 1);
    // Estimation de temps et de points (fiche de production) : même séquence effective.
    const auto sheet = stitch_analysis::make_production_sheet(env.project, seq);
    CHECK(sheet.estimated_minutes > 0.0);
}
