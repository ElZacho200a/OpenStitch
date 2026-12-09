// SPDX-License-Identifier: Apache-2.0
// SATIN-DIR-01 L1 : contrat de données des guides directionnels bord à bord (création, édition,
// inversion, suppression par identifiant, validation structurelle, réassociation, migration
// explicite, commande annulable, parité CLI/MCP de set_params et inspect).
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <string>
#include <variant>

#include <nlohmann/json.hpp>

#include "openstitch/commands/undo_stack.hpp"
#include "openstitch/project_ops/inspect.hpp"
#include "openstitch/project_ops/operations.hpp"
#include "openstitch/project_ops/satin_dir_guides.hpp"

using namespace openstitch;
namespace po = openstitch::project_ops;
using Code = po::SatinDirGuideIssueCode;
using nlohmann::json;

namespace {

Vec2um pt(std::int32_t x, std::int32_t y) {
    return Vec2um{Micrometers{x}, Micrometers{y}};
}

geometry::Path ring(std::initializer_list<std::pair<int, int>> pts) {
    geometry::Path p;
    p.closed = true;
    for (const auto& [x, y] : pts) {
        geometry::PathNode n;
        n.pos = pt(x, y);
        p.nodes.push_back(n);
    }
    return p;
}

// Bande horizontale 0..20 mm × 0..4 mm : bord A en bas (y = 0), bord B en haut (y = 4 mm).
std::vector<geometry::PathSet> band() {
    geometry::PathSet set;
    set.outer = ring({{0, 0}, {20'000, 0}, {20'000, 4'000}, {0, 4'000}});
    return {set};
}

// U : deux jambages (0..4 et 16..20 mm) reliés en bas (y 0..4 mm), ouverts jusqu'à y = 20 mm.
std::vector<geometry::PathSet> u_shape() {
    geometry::PathSet set;
    set.outer = ring({{0, 0},
                      {20'000, 0},
                      {20'000, 20'000},
                      {16'000, 20'000},
                      {16'000, 4'000},
                      {4'000, 4'000},
                      {4'000, 20'000},
                      {0, 20'000}});
    return {set};
}

document::AutoSatinParams with_bars(std::initializer_list<std::pair<Vec2um, Vec2um>> bars) {
    document::AutoSatinParams p;
    for (const auto& [a, b] : bars) {
        auto next = po::add_satin_dir_guide(p, a, b);
        REQUIRE(next.has_value());
        p = *next;
    }
    return p;
}

bool has(const std::vector<po::SatinDirGuideIssue>& issues, Code code) {
    for (const auto& i : issues) {
        if (i.code == code) {
            return true;
        }
    }
    return false;
}

document::Project band_project(document::AutoSatinParams params) {
    document::Project p;
    document::VectorObject v;
    v.id = p.object_ids.next();
    v.name = "bande";
    v.paths = band();
    document::EmbroideryObject e;
    e.id = p.object_ids.next();
    e.name = "satin";
    e.source_vector = v.id;
    e.params = std::move(params);
    p.vector_objects.push_back(v);
    p.embroidery_objects.push_back(e);
    return p;
}

const document::AutoSatinParams& auto_params(const document::Project& p) {
    return std::get<document::AutoSatinParams>(p.embroidery_objects[0].params);
}

} // namespace

TEST_CASE("satin-dir guides: bar is normalised with stable id, absolute angle and no curve",
          "[project_ops][satin_dir]") {
    std::uint32_t id = 0;
    auto p = po::add_satin_dir_guide({}, pt(5'000, 0), pt(6'000, 4'000),
                                     document::GuideOrigin::Manual, false, &id);
    REQUIRE(p.has_value());
    CHECK(id == 1U);
    REQUIRE(p->guides.size() == 1);
    const auto& g = p->guides[0];
    CHECK(po::is_guide_bar(g));
    CHECK(g.anchor == pt(5'000, 0));
    CHECK(*g.bar_end == pt(6'000, 4'000));
    CHECK(g.absolute);
    CHECK(g.path.empty());
    CHECK(g.angle.radians == Catch::Approx(std::atan2(4'000.0, 1'000.0)));
    CHECK(g.id == std::optional<std::uint32_t>{1U});

    // Barreau dégénéré refusé avec un code stable.
    const auto bad = po::add_satin_dir_guide({}, pt(0, 0), pt(50, 0));
    REQUIRE_FALSE(bad.has_value());
    CHECK(bad.error().code == "E_SATIN_DIR_GUIDE_DEGENERATE");
}

TEST_CASE("satin-dir guides: edits address guides by id and never reuse an id",
          "[project_ops][satin_dir]") {
    auto p = with_bars({{pt(2'000, 0), pt(2'000, 4'000)}, {pt(8'000, 0), pt(8'000, 4'000)}});
    REQUIRE(p.guides[1].id == std::optional<std::uint32_t>{2U});

    // Déplacement : un guide automatique édité devient manuel, terminalité conservée.
    p.guides[1].origin = document::GuideOrigin::Automatic;
    p.guides[1].terminal = true;
    auto moved = po::move_satin_dir_guide(p, 2U, pt(9'000, 0), pt(10'000, 4'000));
    REQUIRE(moved.has_value());
    CHECK(moved->guides[1].anchor == pt(9'000, 0));
    CHECK(moved->guides[1].origin == document::GuideOrigin::Manual);
    CHECK(moved->guides[1].terminal);
    CHECK(moved->guides[0] == p.guides[0]);

    // Inversion : extrémités échangées, même droite (angle identique modulo π).
    auto reversed = po::reverse_satin_dir_guide(*moved, 2U);
    REQUIRE(reversed.has_value());
    CHECK(reversed->guides[1].anchor == pt(10'000, 4'000));
    CHECK(*reversed->guides[1].bar_end == pt(9'000, 0));
    CHECK(reversed->guides[1].angle.radians ==
          Catch::Approx(moved->guides[1].angle.radians).margin(1e-12));

    auto terminal = po::set_satin_dir_guide_terminal(*reversed, 1U, true);
    REQUIRE(terminal.has_value());
    CHECK(terminal->guides[0].terminal);

    // Suppression puis ajout : l'identifiant 2 n'est pas réattribué tant que 3 n'existe pas,
    // mais le suivant part toujours du plus grand présent.
    auto removed = po::remove_satin_dir_guide(*terminal, 1U);
    REQUIRE(removed.has_value());
    REQUIRE(removed->guides.size() == 1);
    std::uint32_t id = 0;
    auto added = po::add_satin_dir_guide(*removed, pt(14'000, 0), pt(14'000, 4'000),
                                         document::GuideOrigin::Manual, false, &id);
    REQUIRE(added.has_value());
    CHECK(id == 3U);

    // Plafond de 64 guides, comme set_params et Studio.
    document::AutoSatinParams full;
    for (int i = 0; i < 64; ++i) {
        auto more = po::add_satin_dir_guide(full, pt(i * 100, 0), pt(i * 100, 4'000));
        REQUIRE(more.has_value());
        full = *more;
    }
    CHECK(po::add_satin_dir_guide(full, pt(0, 0), pt(0, 4'000)).error().code ==
          "E_SATIN_DIR_GUIDE_LIMIT");

    // Identifiant inconnu : refus codé, aucune mutation.
    const auto unknown = po::remove_satin_dir_guide(*added, 99U);
    REQUIRE_FALSE(unknown.has_value());
    CHECK(unknown.error().code == "E_SATIN_DIR_GUIDE_UNKNOWN");
}

TEST_CASE("satin-dir guides: legacy guides are left alone by bar edits",
          "[project_ops][satin_dir]") {
    document::AutoSatinParams p;
    p.guides.push_back({pt(1'000, 1'000), Angle{0.3}, false, {}});
    auto added = po::add_satin_dir_guide(p, pt(5'000, 0), pt(5'000, 4'000));
    REQUIRE(added.has_value());
    CHECK(added->guides[0] == p.guides[0]);
    // Un guide historique n'est pas adressable comme barreau.
    p.guides[0].id = 1U;
    CHECK_FALSE(po::remove_satin_dir_guide(p, 1U).has_value());
}

TEST_CASE("satin-dir guides: valid layout on a band has no issue", "[project_ops][satin_dir]") {
    const auto p = with_bars({{pt(2'000, 0), pt(2'000, 4'000)}, {pt(8'000, 0), pt(9'000, 4'000)}});
    CHECK(po::validate_satin_dir_guides(p).empty());
    CHECK(po::validate_satin_dir_guides(p, band()).empty());
}

TEST_CASE("satin-dir guides: structural defects are diagnosed and located",
          "[project_ops][satin_dir]") {
    // Croisement de deux barreaux.
    auto p = with_bars({{pt(2'000, 0), pt(8'000, 4'000)}, {pt(8'000, 0), pt(2'000, 4'000)}});
    auto issues = po::validate_satin_dir_guides(p, band());
    REQUIRE(has(issues, Code::Crossing));
    CHECK(issues[0].index == 1);
    CHECK(issues[0].other == std::optional<std::size_t>{0});
    CHECK(issues[0].where == pt(5'000, 2'000));
    CHECK_FALSE(issues[0].message.empty());

    // Identifiant dupliqué, manquant, angle incohérent, barreau dégénéré.
    auto q = with_bars({{pt(2'000, 0), pt(2'000, 4'000)}, {pt(8'000, 0), pt(8'000, 4'000)}});
    q.guides[1].id = q.guides[0].id;
    CHECK(has(po::validate_satin_dir_guides(q), Code::DuplicateId));
    q.guides[1].id.reset();
    CHECK(has(po::validate_satin_dir_guides(q), Code::MissingId));
    q.guides[1].id = 5U;
    q.guides[1].angle = Angle{0.2};
    CHECK(has(po::validate_satin_dir_guides(q), Code::Inconsistent));
    q.guides[1] = q.guides[0];
    q.guides[1].id = 6U;
    q.guides[1].bar_end = pt(2'010, 0);
    q.guides[1].anchor = pt(2'000, 0);
    CHECK(has(po::validate_satin_dir_guides(q), Code::Degenerate));
}

TEST_CASE("satin-dir guides: region checks catch off-edge, void-crossing and split bars",
          "[project_ops][satin_dir]") {
    // Extrémité au milieu de la bande, loin des bords.
    auto off = with_bars({{pt(5'000, 0), pt(5'000, 2'000)}});
    CHECK(has(po::validate_satin_dir_guides(off, band()), Code::OffEdge));
    // Sans région : ce contrôle n'est pas fait.
    CHECK(po::validate_satin_dir_guides(off).empty());

    // Barreau d'un jambage du U à l'autre en traversant le vide central.
    auto across = with_bars({{pt(4'000, 10'000), pt(16'000, 10'000)}});
    CHECK(has(po::validate_satin_dir_guides(across, u_shape()), Code::OutsideRegion));
    // Le même barreau en bas du U (dans la matière) est valide.
    auto bottom = with_bars({{pt(10'000, 0), pt(10'000, 4'000)}});
    CHECK(po::validate_satin_dir_guides(bottom, u_shape()).empty());

    // Deux morceaux distincts : extrémités sur des morceaux différents.
    auto two = band();
    geometry::PathSet second;
    second.outer = ring({{0, 10'000}, {20'000, 10'000}, {20'000, 14'000}, {0, 14'000}});
    two.push_back(second);
    auto split = with_bars({{pt(5'000, 4'000), pt(5'000, 10'000)}});
    CHECK(has(po::validate_satin_dir_guides(split, two), Code::SplitRegion));
}

TEST_CASE("satin-dir guides: validation is deterministic", "[project_ops][satin_dir]") {
    auto p = with_bars({{pt(2'000, 0), pt(8'000, 4'000)},
                        {pt(8'000, 0), pt(2'000, 4'000)},
                        {pt(5'000, 0), pt(5'000, 2'000)}});
    CHECK(po::validate_satin_dir_guides(p, band()) == po::validate_satin_dir_guides(p, band()));
}

TEST_CASE("satin-dir guides: reassociation snaps within tolerance and never moves beyond it",
          "[project_ops][satin_dir]") {
    document::AutoSatinParams p;
    p.guides.push_back({pt(1'000, 1'000), Angle{0.3}, false, {}}); // historique
    auto bars = po::add_satin_dir_guide(p, pt(5'000, 0), pt(5'000, 4'000));
    REQUIRE(bars.has_value());
    bars = po::add_satin_dir_guide(*bars, pt(12'000, 0), pt(12'000, 4'000));
    REQUIRE(bars.has_value());

    // Le contour est élargi de 0,5 mm vers le haut : les barreaux suivent le bord B ; puis de
    // 3 mm (au-delà de la tolérance de 1 mm) : invalidation sans aucune modification.
    geometry::PathSet wider;
    wider.outer = ring({{0, 0}, {20'000, 0}, {20'000, 4'500}, {0, 4'500}});
    const auto near = po::reassociate_satin_dir_guides(*bars, {wider});
    CHECK(near.moved == std::vector<std::uint32_t>{1U, 2U});
    CHECK(near.invalidated.empty());
    CHECK(*near.params.guides[1].bar_end == pt(5'000, 4'500));
    CHECK(near.params.guides[1].anchor == pt(5'000, 0));
    CHECK(near.params.guides[0] == p.guides[0]);
    CHECK(near.params.guides[1].id == bars->guides[1].id);

    geometry::PathSet far;
    far.outer = ring({{0, 0}, {20'000, 0}, {20'000, 7'000}, {0, 7'000}});
    const auto gone = po::reassociate_satin_dir_guides(*bars, {far});
    CHECK(gone.moved.empty());
    CHECK(gone.invalidated == std::vector<std::uint32_t>{1U, 2U});
    CHECK(gone.params == *bars);

    // Deux morceaux à moins de 1 mm : un barreau ne se recolle jamais à cheval.
    geometry::PathSet low;
    low.outer = ring({{0, -3'000}, {20'000, -3'000}, {20'000, -400}, {0, -400}});
    geometry::PathSet high;
    high.outer = ring({{0, 4'400}, {20'000, 4'400}, {20'000, 8'000}, {0, 8'000}});
    const auto split = po::reassociate_satin_dir_guides(*bars, {low, high});
    CHECK(split.invalidated == std::vector<std::uint32_t>{1U, 2U});
    CHECK(split.params == *bars);

    // Contour inchangé : rien ne bouge.
    const auto same = po::reassociate_satin_dir_guides(*bars, band());
    CHECK(same.moved.empty());
    CHECK(same.invalidated.empty());
    CHECK(same.params == *bars);
}

TEST_CASE("satin-dir guides: explicit migration of a legacy absolute guide",
          "[project_ops][satin_dir]") {
    document::AutoSatinParams p;
    p.guides.push_back({pt(6'000, 2'000), Angle{std::numbers::pi / 2.0}, true, {}});
    p.guides.push_back({pt(6'000, 2'000), Angle{0.2}, false, {}}); // relatif
    p.guides.push_back({pt(6'000, 2'000), Angle{0.0}, true, {pt(1'000, 1'000), pt(9'000, 3'000)}});

    const auto migrated = po::migrate_satin_dir_guide(p, 0, band());
    REQUIRE(migrated.has_value());
    const auto& g = migrated->guides[0];
    REQUIRE(po::is_guide_bar(g));
    CHECK(g.anchor == pt(6'000, 0));
    CHECK(*g.bar_end == pt(6'000, 4'000));
    CHECK(g.id == std::optional<std::uint32_t>{1U});
    CHECK(migrated->guides[1] == p.guides[1]);
    CHECK(po::validate_satin_dir_guides(*migrated, band()).empty());

    CHECK(po::migrate_satin_dir_guide(p, 1, band()).error().code == "E_SATIN_DIR_GUIDE_RELATIVE");
    CHECK(po::migrate_satin_dir_guide(p, 2, band()).error().code == "E_SATIN_DIR_GUIDE_CURVED");
    CHECK(po::migrate_satin_dir_guide(*migrated, 0, band()).error().code ==
          "E_SATIN_DIR_GUIDE_ALREADY_BAR");
    document::AutoSatinParams outside;
    outside.guides.push_back({pt(30'000, 2'000), Angle{0.0}, true, {}});
    CHECK(po::migrate_satin_dir_guide(outside, 0, band()).error().code ==
          "E_SATIN_DIR_GUIDE_OUTSIDE");
}

TEST_CASE("satin-dir guides: one gesture is one undoable step", "[project_ops][satin_dir]") {
    auto project = band_project({});
    const ObjectId id = project.embroidery_objects[0].id;
    const auto before = auto_params(project);

    auto params = po::satin_dir_guide_params(project, id);
    REQUIRE(params.has_value());
    auto region = po::satin_dir_guide_region(project, id);
    REQUIRE(region.has_value());
    CHECK(*region == band());

    auto next = po::add_satin_dir_guide(*params, pt(5'000, 0), pt(5'000, 4'000));
    REQUIRE(next.has_value());
    commands::UndoStack stack;
    auto command = po::make_satin_dir_guides_command(id, *next, "Ajouter un guide directionnel");
    CHECK(command->name() == "Ajouter un guide directionnel");
    CHECK(command->affectsEmbroidery());
    CHECK_FALSE(command->affectsSegmentation()); // un guide ne relance pas la segmentation
    stack.execute(std::move(command), project);
    CHECK(auto_params(project) == *next);

    auto moved = po::move_satin_dir_guide(*next, 1U, pt(6'000, 0), pt(6'000, 4'000));
    REQUIRE(moved.has_value());
    stack.execute(po::make_satin_dir_guides_command(id, *moved, "Déplacer un guide directionnel"),
                  project);
    CHECK(auto_params(project) == *moved);

    // Deux gestes : deux pas, jamais fusionnés.
    REQUIRE(stack.undo(project));
    CHECK(auto_params(project) == *next);
    REQUIRE(stack.undo(project));
    CHECK(auto_params(project) == before);
    REQUIRE(stack.redo(project));
    CHECK(auto_params(project) == *next);
}

TEST_CASE("satin-dir guides: project access refuses non auto-satin objects",
          "[project_ops][satin_dir]") {
    auto project = band_project({});
    project.embroidery_objects[0].params = document::TatamiParams{};
    const ObjectId id = project.embroidery_objects[0].id;
    CHECK(po::satin_dir_guide_params(project, id).error().code == "E_SATIN_DIR_NOT_AUTO_SATIN");
    CHECK(po::satin_dir_guide_params(project, ObjectId{999}).error().code ==
          "E_SATIN_DIR_OBJECT_UNKNOWN");

    // La commande devient un no-op si l'objet a changé de type entretemps.
    const auto before = project.embroidery_objects[0].params;
    commands::UndoStack stack;
    stack.execute(po::make_satin_dir_guides_command(id, document::AutoSatinParams{}, "x"), project);
    CHECK(project.embroidery_objects[0].params == before);
    stack.undo(project);
    CHECK(project.embroidery_objects[0].params == before);
}

TEST_CASE("satin-dir guides: set_params and inspect carry bars without loss",
          "[project_ops][satin_dir]") {
    auto project = band_project({});
    const auto report = po::apply_operation(
        project, R"({"op":"set_params","object":2,"params":{"guides":[)"
                 R"({"anchor_mm":[1,1],"angle_deg":30},)"
                 R"({"anchor_mm":[5,0],"bar_end_mm":[6,4],"origin":"automatic","terminal":true},)"
                 R"({"anchor_mm":[9,0],"bar_end_mm":[9,4],"id":7}]}})");
    INFO(report.to_json());
    REQUIRE(report.ok);
    const auto& p = auto_params(project);
    REQUIRE(p.guides.size() == 3);
    CHECK_FALSE(p.guides[0].bar_end.has_value());
    CHECK(*p.guides[1].bar_end == pt(6'000, 4'000));
    CHECK(p.guides[1].absolute);
    CHECK(p.guides[1].origin == document::GuideOrigin::Automatic);
    CHECK(p.guides[1].terminal);
    CHECK(p.guides[2].id == std::optional<std::uint32_t>{7U});
    CHECK(p.guides[1].id == std::optional<std::uint32_t>{8U}); // suivant libre après 7
    CHECK(po::validate_satin_dir_guides(p, band()).empty());

    // Re-écrire ce que l'inspection publie ne change rien (parité lecture/écriture).
    const auto text = po::inspect_object_json(project, ObjectId{2});
    REQUIRE(text.has_value());
    json op = {{"op", "set_params"},
               {"object", 2},
               {"params", {{"guides", json::parse(*text)["object"]["params"]["guides"]}}}};
    const auto before = p;
    const auto again = po::apply_operation(project, op.dump());
    INFO(again.to_json());
    REQUIRE(again.ok);
    for (std::size_t i = 0; i < before.guides.size(); ++i) {
        INFO(i);
        CHECK(auto_params(project).guides[i] == before.guides[i]);
    }
    CHECK(auto_params(project) == before);

    // Refus : id en double, barreau sans ancre, barreau avec courbe, provenance inconnue.
    for (const char* bad :
         {R"({"guides":[{"anchor_mm":[5,0],"bar_end_mm":[5,4],"id":1},)"
          R"({"anchor_mm":[9,0],"bar_end_mm":[9,4],"id":1}]})",
          R"({"guides":[{"bar_end_mm":[5,4],"path_mm":[[0,0],[1,1]]}]})",
          R"({"guides":[{"anchor_mm":[5,0],"bar_end_mm":[5,4],"path_mm":[[0,0],[1,1]]}]})",
          R"({"guides":[{"anchor_mm":[5,0],"bar_end_mm":[5,0.01]}]})",
          R"({"guides":[{"anchor_mm":[5,0],"angle_deg":1,"origin":"robot"}]})"}) {
        const auto r = po::apply_operation(
            project, std::string(R"({"op":"set_params","object":2,"params":)") + bad + "}");
        INFO(bad);
        CHECK_FALSE(r.ok);
    }
    CHECK(auto_params(project) == before);
}
