// SPDX-License-Identifier: Apache-2.0
// SATIN-DIR-01 L4 : les barreaux du satin directionnel suivent les commandes qui réécrivent le
// contour source (recollés dans la tolérance, invalidés et signalés au-delà, undo exact).
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <variant>
#include <vector>

#include "openstitch/commands/project_commands.hpp"
#include "openstitch/commands/satin_guide_follow.hpp"
#include "openstitch/commands/undo_stack.hpp"
#include "openstitch/commands/vector_ops.hpp"
#include "openstitch/commands/vector_path_commands.hpp"
#include "openstitch/document/project.hpp"

using namespace openstitch;
using namespace openstitch::commands;

namespace {

Vec2um pt(std::int32_t x, std::int32_t y) {
    return Vec2um{Micrometers{x}, Micrometers{y}};
}

geometry::PathSet poly(std::initializer_list<Vec2um> pts) {
    geometry::PathSet set;
    set.outer.closed = true;
    for (const Vec2um p : pts) {
        set.outer.nodes.push_back(geometry::PathNode{p, geometry::NodeType::Corner, {}, {}});
    }
    return set;
}

// Bande 20 × 4 mm.
geometry::PathSet band() {
    return poly({pt(0, 0), pt(20'000, 0), pt(20'000, 4'000), pt(0, 4'000)});
}

document::AutoSatinGuide bar(std::uint32_t id, Vec2um a, Vec2um b) {
    document::AutoSatinGuide g;
    g.anchor = a;
    g.bar_end = b;
    g.absolute = true;
    g.angle = Angle{std::atan2(double(b.y.value - a.y.value), double(b.x.value - a.x.value))};
    g.id = id;
    return g;
}

struct Fixture {
    document::Project project;
    UndoStack stack;
    ObjectId vector{};
    ObjectId emb{};

    Fixture() {
        stack.setMergeWindow(std::chrono::milliseconds{0});
        document::VectorObject v;
        v.id = project.object_ids.next();
        v.paths = {band()};
        project.vector_objects.push_back(v);
        document::EmbroideryObject e;
        e.id = project.object_ids.next();
        e.source_vector = v.id;
        document::AutoSatinParams p;
        p.strategy = document::AutoSatinStrategy::Directional;
        p.guides.push_back(bar(1, pt(5'000, 0), pt(5'000, 4'000)));
        p.guides.push_back(bar(2, pt(15'000, 0), pt(15'000, 4'000)));
        document::AutoSatinGuide legacy; // guide historique : jamais touché
        legacy.anchor = pt(10'000, 2'000);
        legacy.angle = Angle{0.3};
        p.guides.push_back(legacy);
        e.params = p;
        project.embroidery_objects.push_back(e);
        vector = v.id;
        emb = e.id;
    }

    const document::AutoSatinParams& params() const {
        return std::get<document::AutoSatinParams>(project.findEmbroidery(emb)->params);
    }
};

} // namespace

TEST_CASE("satin guide follow: small contour change snaps bars, undo is exact",
          "[commands][satin_dir]") {
    Fixture f;
    const auto before = f.params();
    const auto paths = f.project.findObject(f.vector)->paths;
    // Bord haut relevé de 0,4 mm : les extrémités hautes sont à 0,4 mm du nouveau bord.
    auto cmd = std::make_unique<SetVectorPathsCommand>(
        f.vector,
        std::vector<geometry::PathSet>{
            poly({pt(0, 0), pt(20'000, 0), pt(20'000, 4'400), pt(0, 4'400)})},
        "Remplacer le contour");
    auto* raw = cmd.get();
    f.stack.execute(std::move(cmd), f.project);
    const auto& after = f.params();
    REQUIRE(after.guides.size() == 3);
    CHECK(*after.guides[0].bar_end == pt(5'000, 4'400));
    CHECK(*after.guides[1].bar_end == pt(15'000, 4'400));
    CHECK(after.guides[0].anchor == pt(5'000, 0));
    CHECK(after.guides[0].id == 1U);
    CHECK(after.guides[2] == before.guides[2]); // historique intact
    REQUIRE(raw->satinGuideReports().size() == 1);
    CHECK(raw->satinGuideReports()[0].moved.size() == 2);
    CHECK(raw->satinGuideReports()[0].invalidated.empty());
    CHECK(describe_satin_guide_follow(raw->satinGuideReports()).empty());

    f.stack.undo(f.project);
    CHECK(f.params() == before);
    CHECK(f.project.findObject(f.vector)->paths == paths);
    f.stack.redo(f.project);
    CHECK(*f.params().guides[0].bar_end == pt(5'000, 4'400));
}

TEST_CASE("satin guide follow: bars beyond tolerance are left unchanged and reported",
          "[commands][satin_dir]") {
    Fixture f;
    const auto before = f.params();
    // Bande raccourcie à 10 mm : le barreau 2 (x = 15 mm) est à 5 mm du nouveau bord.
    auto cmd = std::make_unique<SetVectorPathsCommand>(
        f.vector,
        std::vector<geometry::PathSet>{
            poly({pt(0, 0), pt(10'000, 0), pt(10'000, 4'000), pt(0, 4'000)})},
        "Remplacer le contour");
    auto* raw = cmd.get();
    f.stack.execute(std::move(cmd), f.project);
    CHECK(f.params().guides[1] == before.guides[1]); // jamais déplacé ni supprimé
    CHECK(f.params().guides[0] == before.guides[0]); // déjà sur le bord : inchangé
    REQUIRE(raw->satinGuideReports().size() == 1);
    CHECK(raw->satinGuideReports()[0].invalidated == std::vector<std::uint32_t>{2U});
    CHECK_FALSE(describe_satin_guide_follow(raw->satinGuideReports()).empty());
    f.stack.undo(f.project);
    CHECK(f.params() == before);
}

TEST_CASE("satin guide follow: node edits follow the bars and undo exactly",
          "[commands][satin_dir]") {
    Fixture f;
    const auto before = f.params();
    // Coin haut droit relevé de 1 mm : le bord haut monte en pente, l'extrémité haute du barreau 2
    // (x = 15 mm) en est à environ 0,75 mm et y est recollée.
    document::NodeRef ref{0, 0, 2};
    f.stack.execute(
        std::make_unique<MoveNodeCommand>(f.vector, ref, pt(20'000, 4'000), pt(20'000, 5'000)),
        f.project);
    const auto& g2 = f.params().guides[1];
    REQUIRE(g2.bar_end.has_value());
    CHECK(*g2.bar_end != pt(15'000, 4'000));
    CHECK(g2.bar_end->y.value > 4'000);
    CHECK(g2.angle.radians != before.guides[1].angle.radians);
    f.stack.undo(f.project);
    CHECK(f.params() == before);

    // Suppression d'un nœud : le bord haut disparaît, barreaux invalidés mais intacts.
    document::Project copy = f.project;
    f.stack.execute(std::make_unique<RemoveNodeCommand>(f.vector, document::NodeRef{0, 0, 3}),
                    f.project);
    f.stack.undo(f.project);
    CHECK(f.params() == before);
    CHECK(f.project.findObject(f.vector)->paths == copy.findObject(f.vector)->paths);
}

TEST_CASE("satin guide follow: path rewrite commands (node tools) follow the bars",
          "[commands][satin_dir]") {
    Fixture f;
    const auto before = f.params();
    // Bord haut (segment 2 : du sommet 2 au sommet 3) translaté de +0,5 mm.
    auto made = make_translate_edge_command(f.project, f.vector, 0, 0, 2, pt(0, 500));
    REQUIRE(made.command);
    f.stack.execute(std::move(made.command), f.project);
    CHECK(*f.params().guides[0].bar_end == pt(5'000, 4'500));
    f.stack.undo(f.project);
    CHECK(f.params() == before);
}

TEST_CASE("satin guide follow: moving or scaling the shape carries the bar ends",
          "[commands][satin_dir]") {
    Fixture f;
    const auto before = f.params();
    f.stack.execute(std::make_unique<TranslateVectorObjectCommand>(f.vector, pt(1'000, -2'000)),
                    f.project);
    CHECK(f.params().guides[0].anchor == pt(6'000, -2'000));
    CHECK(*f.params().guides[0].bar_end == pt(6'000, 2'000));
    f.stack.undo(f.project);
    CHECK(f.params() == before);

    // Échelle anisotrope ×2 en X : barreau oblique, angle recalculé depuis les extrémités.
    auto& p = std::get<document::AutoSatinParams>(f.project.findEmbroidery(f.emb)->params);
    p.guides[0] = bar(1, pt(4'000, 0), pt(6'000, 4'000));
    const auto slanted = f.params();
    f.stack.execute(std::make_unique<ScaleVectorObjectCommand>(f.vector, pt(0, 0), 2.0, 1.0),
                    f.project);
    const auto& g = f.params().guides[0];
    CHECK(g.anchor == pt(8'000, 0));
    CHECK(*g.bar_end == pt(12'000, 4'000));
    const double expected = std::atan2(4'000.0, 4'000.0);
    CHECK(std::abs(g.angle.radians - expected) < 1e-9);
    f.stack.undo(f.project);
    CHECK(f.params() == slanted);
}

TEST_CASE("satin guide follow: paste with offset keeps bar identities and moves the bars",
          "[commands][satin_dir]") {
    Fixture f;
    const auto fragment = collect_fragment(f.project, {f.vector});
    auto pasted = make_paste_command(f.project, fragment, pt(0, 10'000), "Coller");
    REQUIRE(pasted.command);
    f.stack.execute(std::move(pasted.command), f.project);
    REQUIRE(f.project.embroidery_objects.size() == 2);
    const auto& copy = std::get<document::AutoSatinParams>(f.project.embroidery_objects[1].params);
    REQUIRE(copy.guides.size() == 3);
    CHECK(copy.guides[0].id == 1U);
    CHECK(copy.guides[1].id == 2U);
    CHECK(copy.guides[0].anchor == pt(5'000, 10'000));
    CHECK(*copy.guides[0].bar_end == pt(5'000, 14'000));
    CHECK(copy.strategy == document::AutoSatinStrategy::Directional);
    CHECK(f.params().guides[0].anchor == pt(5'000, 0)); // original intact
    f.stack.undo(f.project);
    CHECK(f.project.embroidery_objects.size() == 1);
}

TEST_CASE("satin guide follow: boolean union keeps the retained object's bars on its edges",
          "[commands][satin_dir]") {
    Fixture f;
    const auto before = f.params();
    // Seconde forme qui prolonge la bande vers la droite (chevauchement de 2 mm).
    document::VectorObject other;
    other.id = f.project.object_ids.next();
    other.paths = {poly({pt(18'000, 0), pt(30'000, 0), pt(30'000, 4'000), pt(18'000, 4'000)})};
    f.project.vector_objects.push_back(other);
    // L'union retient le dernier identifiant : la bande d'origine est passée en dernier.
    auto made = make_boolean_command(f.project, BooleanOp::Union, {other.id, f.vector});
    REQUIRE(made.command);
    f.stack.execute(std::move(made.command), f.project);
    REQUIRE(f.project.findEmbroidery(f.emb) != nullptr);
    const auto& after = f.params();
    CHECK(after.guides[0].anchor == before.guides[0].anchor);
    CHECK(*after.guides[0].bar_end == *before.guides[0].bar_end);
    CHECK(*after.guides[1].bar_end == *before.guides[1].bar_end);
    f.stack.undo(f.project);
    CHECK(f.params() == before);
}

TEST_CASE("satin guide follow: reassociation is deterministic and ignores legacy guides",
          "[commands][satin_dir]") {
    Fixture f;
    const std::vector<geometry::PathSet> region{
        poly({pt(0, 0), pt(20'000, 0), pt(20'000, 4'300), pt(0, 4'300)})};
    const auto a = reassociate_satin_bars(f.params(), region);
    const auto b = reassociate_satin_bars(f.params(), region);
    CHECK(a.params == b.params);
    CHECK(a.moved == b.moved);
    CHECK(a.params.guides[2] == f.params().guides[2]);
    CHECK(a.moved == std::vector<std::uint32_t>{1U, 2U});
}
