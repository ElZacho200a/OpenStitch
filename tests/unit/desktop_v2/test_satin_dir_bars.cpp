// SPDX-License-Identifier: Apache-2.0
// SATIN-DIR-01 L3 : service Studio des barreaux directionnels (sans Qt).
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "document_session.hpp"
#include "satin_dir_bars.hpp"

using namespace openstitch;
using namespace openstitch::desktop_v2;

namespace {

geometry::Path ring(std::initializer_list<std::pair<int, int>> pts) {
    geometry::Path p;
    p.closed = true;
    for (const auto& [x, y] : pts) {
        geometry::PathNode n;
        n.pos = Vec2um{Micrometers{x}, Micrometers{y}};
        p.nodes.push_back(n);
    }
    return p;
}

// Bande 0..20 mm × 0..4 mm : bord A en y = 0, bord B en y = 4 mm.
struct Fixture {
    DocumentSession session;
    std::uint64_t satin{0};
    std::uint64_t tatami{0};
    Fixture() {
        document::Project p;
        document::VectorObject v;
        v.id = p.object_ids.next();
        v.name = "bande";
        geometry::PathSet set;
        set.outer = ring({{0, 0}, {20'000, 0}, {20'000, 4'000}, {0, 4'000}});
        v.paths.push_back(set);
        document::EmbroideryObject e;
        e.id = p.object_ids.next();
        e.name = "satin";
        e.source_vector = v.id;
        e.params = document::AutoSatinParams{};
        document::EmbroideryObject t = e;
        t.id = p.object_ids.next();
        t.params = document::TatamiParams{};
        satin = e.id.value;
        tatami = t.id.value;
        p.vector_objects.push_back(v);
        p.embroidery_objects.push_back(e);
        p.embroidery_objects.push_back(t);
        session.replaceProject(std::move(p), true);
    }
};

} // namespace

TEST_CASE("studio dir bars: a drawn bar snaps to both edges in one undo step",
          "[desktop_v2][satin_dir]") {
    Fixture f;
    CHECK(canDirectionalBar(f.session.project(), f.satin));
    CHECK_FALSE(canDirectionalBar(f.session.project(), f.tatami));
    const auto depth = f.session.undoNames().size();
    // Tracé approximatif à 0,6 mm des bords : aimanté sur y = 0 et y = 4 mm.
    REQUIRE(addDirectionalBar(f.session, f.satin, {5.0, 0.6}, {5.4, 3.4}).ok);
    CHECK(f.session.undoNames().size() == depth + 1);
    CHECK(f.session.undoNames().back() == "Ajouter un barreau directionnel");
    const auto bars = directionalBars(f.session.project(), f.satin);
    REQUIRE(bars.size() == 1);
    CHECK(bars[0].id == 1U);
    CHECK(bars[0].a.x == Catch::Approx(5.0));
    CHECK(bars[0].a.y == Catch::Approx(0.0));
    CHECK(bars[0].b.x == Catch::Approx(5.4));
    CHECK(bars[0].b.y == Catch::Approx(4.0));
    CHECK_FALSE(bars[0].automatic);
    CHECK(directionalBarIssues(f.session.project(), f.satin).empty());

    REQUIRE(f.session.undo());
    CHECK(directionalBars(f.session.project(), f.satin).empty());
    REQUIRE(f.session.redo());
    CHECK(directionalBars(f.session.project(), f.satin).size() == 1);
}

TEST_CASE("studio dir bars: a point far from any edge is kept and diagnosed",
          "[desktop_v2][satin_dir]") {
    Fixture f;
    REQUIRE(addDirectionalBar(f.session, f.satin, {8.0, 0.0}, {8.0, 2.0}).ok);
    const auto issues = directionalBarIssues(f.session.project(), f.satin);
    REQUIRE(issues.size() == 1);
    CHECK(issues[0].code == "off_edge");
    CHECK(issues[0].id == 1U);
    CHECK(issues[0].where.y == Catch::Approx(2.0));
    CHECK_FALSE(issues[0].message.empty());
}

TEST_CASE("studio dir bars: hit test, move, reverse, terminal and remove by id",
          "[desktop_v2][satin_dir]") {
    Fixture f;
    REQUIRE(addDirectionalBar(f.session, f.satin, {5.0, 0.0}, {5.0, 4.0}).ok);
    REQUIRE(addDirectionalBar(f.session, f.satin, {12.0, 0.0}, {12.0, 4.0}).ok);
    CHECK(directionalBarAt(f.session.project(), f.satin, {5.2, 2.0}, 0.5) == 1U);
    CHECK(directionalBarAt(f.session.project(), f.satin, {11.9, 1.0}, 0.5) == 2U);
    CHECK(directionalBarAt(f.session.project(), f.satin, {8.5, 2.0}, 0.5) == 0U);

    const auto depth = f.session.undoNames().size();
    REQUIRE(moveDirectionalBarEnd(f.session, f.satin, 2U, true, {13.0, 3.7}).ok);
    auto bars = directionalBars(f.session.project(), f.satin);
    CHECK(bars[1].b.x == Catch::Approx(13.0));
    CHECK(bars[1].b.y == Catch::Approx(4.0)); // aimanté
    CHECK(bars[1].a.x == Catch::Approx(12.0));
    // Relâcher au même endroit : aucune étape fantôme.
    REQUIRE(moveDirectionalBarEnd(f.session, f.satin, 2U, true, {13.0, 4.0}).ok);
    CHECK(f.session.undoNames().size() == depth + 1);

    REQUIRE(reverseDirectionalBar(f.session, f.satin, 2U).ok);
    bars = directionalBars(f.session.project(), f.satin);
    CHECK(bars[1].a.y == Catch::Approx(4.0));
    CHECK(bars[1].b.y == Catch::Approx(0.0));

    REQUIRE(toggleDirectionalBarTerminal(f.session, f.satin, 1U).ok);
    CHECK(directionalBars(f.session.project(), f.satin)[0].terminal);
    REQUIRE(toggleDirectionalBarTerminal(f.session, f.satin, 1U).ok);
    CHECK_FALSE(directionalBars(f.session.project(), f.satin)[0].terminal);

    REQUIRE(removeDirectionalBar(f.session, f.satin, 1U).ok);
    bars = directionalBars(f.session.project(), f.satin);
    REQUIRE(bars.size() == 1);
    CHECK(bars[0].id == 2U);
    CHECK(f.session.undoNames().size() == depth + 5);
}

TEST_CASE("studio dir bars: a bar selects the directional method and converts a fill",
          "[desktop_v2][satin_dir]") {
    Fixture f;
    REQUIRE(addDirectionalBar(f.session, f.satin, {5.0, 0.0}, {5.0, 4.0}).ok);
    const auto* satin = f.session.project().findEmbroidery(ObjectId{f.satin});
    REQUIRE(satin != nullptr);
    CHECK(std::get<document::AutoSatinParams>(satin->params).strategy ==
          document::AutoSatinStrategy::Directional);

    // Un tatami devient satin automatique directionnel au premier barreau.
    const auto added = addDirectionalBar(f.session, f.tatami, {5.0, 0.0}, {5.0, 4.0});
    INFO(added.message);
    CHECK(added.ok);
    const auto* converted = f.session.project().findEmbroidery(ObjectId{f.tatami});
    REQUIRE(converted != nullptr);
    CHECK(converted->is_auto_satin());
    CHECK(directionalBars(f.session.project(), f.tatami).size() == 1);
}

TEST_CASE("studio dir bars: proposed bars are automatic, editable, and do not change stitches",
          "[desktop_v2][satin_dir]") {
    Fixture f;
    const auto before = f.session.project().findEmbroidery(ObjectId{f.satin});
    REQUIRE(before != nullptr);
    const auto strategy = std::get<document::AutoSatinParams>(before->params).strategy;
    const auto proposed = proposeDirectionalBars(f.session, f.satin);
    INFO(proposed.message);
    REQUIRE(proposed.ok);
    auto bars = directionalBars(f.session.project(), f.satin);
    REQUIRE(bars.size() >= 2);
    for (const auto& bar : bars) {
        CHECK(bar.automatic);
    }
    // La proposition n'a pas changé la méthode (donc pas les points) ni créé de doublon.
    const auto* proposedObject = f.session.project().findEmbroidery(ObjectId{f.satin});
    CHECK(std::get<document::AutoSatinParams>(proposedObject->params).strategy == strategy);
    CHECK_FALSE(proposeDirectionalBars(f.session, f.satin).ok);
    // Éditer un barreau automatique le rend manuel et choisit le directionnel.
    const auto first = bars.front();
    REQUIRE(moveDirectionalBarEnd(f.session, f.satin, first.id, false, {first.a.x + 0.4, first.a.y})
                .ok);
    bars = directionalBars(f.session.project(), f.satin);
    bool manual = false;
    for (const auto& bar : bars) {
        manual = manual || (bar.id == first.id && !bar.automatic);
    }
    CHECK(manual);
    const auto* edited = f.session.project().findEmbroidery(ObjectId{f.satin});
    CHECK(std::get<document::AutoSatinParams>(edited->params).strategy ==
          document::AutoSatinStrategy::Directional);
}

TEST_CASE("studio dir bars: refusals are explicit and never mutate", "[desktop_v2][satin_dir]") {
    Fixture f;
    const auto before = f.session.project().findEmbroidery(ObjectId{f.satin})->params;
    const auto depth = f.session.undoNames().size();
    CHECK_FALSE(addDirectionalBar(f.session, f.satin, {5.0, 0.0}, {5.0, 0.05}).ok); // dégénéré
    CHECK_FALSE(addDirectionalBar(f.session, f.satin, {5.0, 0.0}, {5'000.0, 4.0}).ok);
    CHECK_FALSE(moveDirectionalBarEnd(f.session, f.satin, 9U, false, {1.0, 0.0}).ok);
    CHECK_FALSE(removeDirectionalBar(f.session, f.satin, 9U).ok);
    CHECK(f.session.undoNames().size() == depth);
    CHECK(f.session.project().findEmbroidery(ObjectId{f.satin})->params == before);
}

// --- Audit 42 ----------------------------------------------------------------------------------

TEST_CASE("studio dir bars: the first bar converts a fill in one step, a refusal keeps the fill",
          "[desktop_v2][satin_dir][audit]") {
    Fixture f;
    const auto depth = f.session.undoNames().size();
    const auto isTatami = [&] {
        return f.session.project().findEmbroidery(ObjectId{f.tatami})->is_tatami();
    };
    CHECK_FALSE(addDirectionalBar(f.session, f.tatami, {5.0, 0.0}, {5.0, 0.05}).ok);
    CHECK(isTatami());
    CHECK(f.session.undoNames().size() == depth);
    REQUIRE(addDirectionalBar(f.session, f.tatami, {5.0, 0.0}, {7.0, 4.0}).ok);
    CHECK(f.session.undoNames().size() == depth + 1);
    CHECK(directionalBars(f.session.project(), f.tatami).size() == 1);
    REQUIRE(f.session.undo());
    CHECK(isTatami());
}

TEST_CASE("studio dir bars: a dragged bar keeps its angle and both edges",
          "[desktop_v2][satin_dir][audit]") {
    Fixture f;
    REQUIRE(addDirectionalBar(f.session, f.satin, {5.0, 0.0}, {7.0, 4.0}).ok);
    const auto id = directionalBars(f.session.project(), f.satin).front().id;
    const auto depth = f.session.undoNames().size();
    REQUIRE(moveDirectionalBar(f.session, f.satin, id, {4.0, 0.7}).ok);
    CHECK(f.session.undoNames().size() == depth + 1);
    const auto bar = directionalBars(f.session.project(), f.satin).front();
    CHECK(bar.a.y == Catch::Approx(0.0).margin(0.01));
    CHECK(bar.b.y == Catch::Approx(4.0).margin(0.01));
    CHECK(bar.b.x - bar.a.x == Catch::Approx(2.0).margin(0.02));
    CHECK(directionalBarIssues(f.session.project(), f.satin).empty());
    // Hors de la forme : refusé, rien ne bouge.
    CHECK_FALSE(moveDirectionalBar(f.session, f.satin, id, {40.0, 0.0}).ok);
    CHECK_FALSE(moveDirectionalBar(f.session, f.satin, 99U, {1.0, 0.0}).ok);
    CHECK(f.session.undoNames().size() == depth + 1);
}

TEST_CASE("studio dir bars: clear and replace are single steps", "[desktop_v2][satin_dir][audit]") {
    Fixture f;
    const auto strategy = [&] {
        return std::get<document::AutoSatinParams>(
                   f.session.project().findEmbroidery(ObjectId{f.satin})->params)
            .strategy;
    };
    CHECK_FALSE(clearDirectionalBars(f.session, f.satin).ok);
    REQUIRE(addDirectionalBar(f.session, f.satin, {5.0, 0.0}, {7.0, 4.0}).ok);
    REQUIRE(addDirectionalBar(f.session, f.satin, {12.0, 0.0}, {14.0, 4.0}).ok);
    auto depth = f.session.undoNames().size();
    CHECK_FALSE(proposeDirectionalBars(f.session, f.satin).ok); // sans remplacement : refusé
    CHECK(f.session.undoNames().size() == depth);
    REQUIRE(proposeDirectionalBars(f.session, f.satin, true).ok);
    CHECK(f.session.undoNames().size() == depth + 1);
    for (const auto& bar : directionalBars(f.session.project(), f.satin)) {
        CHECK(bar.automatic);
    }
    depth = f.session.undoNames().size();
    REQUIRE(clearDirectionalBars(f.session, f.satin).ok);
    CHECK(f.session.undoNames().size() == depth + 1);
    CHECK(directionalBars(f.session.project(), f.satin).empty());
    CHECK(strategy() == document::AutoSatinStrategy::Skeleton);
}
