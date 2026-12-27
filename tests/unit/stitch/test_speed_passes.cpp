// SPDX-License-Identifier: Apache-2.0
// HP-SEQ-009 -- finitions de vitesse : chaque passe isolée, sur une séquence construite à la main.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>

#include "openstitch/stitch_generation/finish.hpp"

using namespace openstitch;
using namespace openstitch::stitch_generation;
using CmdType = stitch::CommandType;
using Pass = stitch::StitchPass;
using Cmd = stitch::StitchCommand;

namespace {

Vec2um pt(std::int32_t x, std::int32_t y) {
    return Vec2um{Micrometers{x}, Micrometers{y}};
}

struct Scene {
    stitch::StitchSequence sequence;
    document::Project project;

    Scene() {
        project.finishing.hidden_travel.enabled = false; // une seule chose à la fois
        project.finishing.filter_short_stitches = false;
    }
    ObjectId object(document::StitchParams params = document::TatamiParams{}) {
        document::EmbroideryObject o;
        o.id = project.object_ids.next();
        o.params = std::move(params);
        project.embroidery_objects.push_back(o);
        return o.id;
    }
    void sew(Vec2um p, ObjectId id, Pass pass = Pass::TopStitch) {
        sequence.commands.push_back({p, CmdType::Stitch, id, pass});
    }
    void jump(Vec2um p, ObjectId id) {
        sequence.commands.push_back({p, CmdType::Jump, id, Pass::Travel});
    }
    // Rangées aller-retour, une piqûre à chaque bout.
    void rows(std::int32_t x0, std::int32_t x1, std::int32_t y0, std::int32_t y1, ObjectId id) {
        bool right = true;
        jump(pt(x0, y0), id);
        for (std::int32_t y = y0; y <= y1; y += 400) {
            sew(pt(right ? x0 : x1, y), id);
            sew(pt(right ? x1 : x0, y), id);
            right = !right;
        }
    }
    [[nodiscard]] FinishResult finish() const { return finish_sequence_report(sequence, project); }
    [[nodiscard]] document::SpeedFinishing& speed() { return project.finishing.speed; }
};

std::size_t count(const FinishResult& r, CmdType type) {
    const auto& c = r.sequence.commands;
    return static_cast<std::size_t>(
        std::count_if(c.begin(), c.end(), [type](const Cmd& x) { return x.type == type; }));
}

std::size_t locks(const FinishResult& r) {
    const auto& c = r.sequence.commands;
    return static_cast<std::size_t>(
        std::count_if(c.begin(), c.end(), [](const Cmd& x) { return x.pass == Pass::Lock; }));
}

bool sews_at(const FinishResult& r, Vec2um p) {
    const auto& c = r.sequence.commands;
    return std::any_of(c.begin(), c.end(),
                       [p](const Cmd& x) { return x.type == CmdType::Stitch && x.pos == p; });
}

} // namespace

TEST_CASE("vitesse : tout est desactive par defaut", "[speed]") {
    CHECK(document::SequenceFinishing{}.speed == document::SpeedFinishing{});
    CHECK(document::SequenceFinishing::legacy().speed == document::SpeedFinishing{});
}

TEST_CASE("vitesse : un ecart minuscule est cousu, un ecart plus grand reste coupe", "[speed]") {
    for (const std::int32_t gap : {400, 900}) {
        Scene s;
        const auto a = s.object();
        const auto b = s.object();
        s.sew(pt(0, 0), a);
        s.sew(pt(3000, 0), a);
        s.jump(pt(3000 + gap, 0), b);
        s.sew(pt(3000 + gap, 0), b);
        s.sew(pt(9000, 0), b);
        s.speed().direct_link = Micrometers{500};
        const auto on = s.finish();
        CHECK(on.report.speed.direct_links == (gap <= 500 ? 1 : 0));
        CHECK(count(on, CmdType::Trim) == (gap <= 500 ? 1 : 2));
        CHECK(count(on, CmdType::Jump) == (gap <= 500 ? 0 : 1));
        // « Toujours couper » reste un choix de l'utilisateur.
        s.project.embroidery_objects.front().connector = document::ConnectorMode::AlwaysTrim;
        CHECK(count(s.finish(), CmdType::Trim) == 2);
    }
}

TEST_CASE("vitesse : point d'arret simple sur un trace court seulement", "[speed]") {
    Scene s;
    const auto a = s.object();
    const auto b = s.object();
    s.sew(pt(0, 0), a);
    s.sew(pt(5000, 0), a);
    s.jump(pt(0, 20000), b);
    s.sew(pt(0, 20000), b);
    s.sew(pt(40000, 20000), b);
    const auto off = s.finish();
    s.speed().short_run_single_lock = Micrometers{15'000};
    const auto on = s.finish();
    CHECK(on.report.speed.short_locks == 1);
    CHECK(locks(on) < locks(off));
    CHECK(locks(on) > 0); // jamais sans fixation
    CHECK(count(on, CmdType::Trim) == count(off, CmdType::Trim));
}

TEST_CASE("vitesse : points alignes reunis, coins et allers-retours gardes", "[speed]") {
    Scene s;
    const auto a = s.object(document::RunningStitchParams{});
    for (const auto pass : {Pass::Underlay, Pass::TopStitch}) {
        s.sequence.commands.clear();
        s.jump(pt(0, 0), a);
        for (std::int32_t x = 0; x <= 12'000; x += 1'000) {
            s.sew(pt(x, 0), a, pass);
        }
        for (std::int32_t y = 1'000; y <= 8'000; y += 1'000) {
            s.sew(pt(12'000, y), a, pass);
        }
        s.speed() = {};
        const auto off = s.finish();
        s.speed().hidden_max_stitch = Micrometers{pass == Pass::Underlay ? 4'000 : 0};
        s.speed().straight_max_stitch = Micrometers{pass == Pass::TopStitch ? 4'000 : 0};
        const auto on = s.finish();
        CHECK(count(on, CmdType::Stitch) + 15 == count(off, CmdType::Stitch));
        CHECK(sews_at(on, pt(12'000, 0))); // le coin
        CHECK(sews_at(on, pt(12'000, 8'000)));
        for (std::size_t i = 1; i < on.sequence.commands.size(); ++i) {
            const auto& c = on.sequence.commands[i];
            const auto& p = on.sequence.commands[i - 1];
            if (c.type == CmdType::Stitch && p.type == CmdType::Stitch) {
                CHECK(length_um(c.pos - p.pos) <= 4'000.0);
            }
        }
    }
    // Aller-retour sur la même ligne : le demi-tour n'est pas avalé.
    s.sequence.commands.clear();
    s.sew(pt(0, 0), a);
    s.sew(pt(1'000, 0), a);
    s.sew(pt(2'000, 0), a);
    s.sew(pt(1'000, 0), a);
    s.sew(pt(3'000, 0), a);
    s.speed().straight_max_stitch = Micrometers{4'000};
    CHECK(sews_at(s.finish(), pt(2'000, 0)));
    // Un point retouché à la main ne bouge pas.
    s.sequence.commands.clear();
    s.sew(pt(0, 0), a);
    s.sew(pt(1'000, 0), a, Pass::Manual);
    s.sew(pt(2'000, 0), a);
    CHECK(sews_at(s.finish(), pt(1'000, 0)));
}

TEST_CASE("vitesse : miettes de sous-couche et poussieres", "[speed]") {
    Scene s;
    const auto a = s.object();
    s.jump(pt(0, 0), a);
    s.sew(pt(0, 0), a, Pass::Underlay);
    s.sew(pt(2'000, 0), a, Pass::Underlay);
    s.jump(pt(20'000, 0), a);
    s.sew(pt(20'000, 0), a);
    s.sew(pt(22'000, 0), a); // trait de 2 mm
    s.jump(pt(30'000, 0), a);
    s.sew(pt(30'000, 0), a);
    s.sew(pt(31'000, 0), a);
    s.sew(pt(30'000, 300), a);                               // tache d'un millimètre
    for (std::int32_t x = 40'000; x <= 43'200; x += 1'600) { // contour en petits morceaux
        s.jump(pt(x, 0), a);
        s.sew(pt(x, 0), a);
        s.sew(pt(x + 1'000, 0), a);
    }
    s.rows(0, 8'000, 0, 4'000, a);
    const auto off = s.finish();
    s.speed().min_underlay_run = Micrometers{3'000};
    auto on = s.finish();
    CHECK(on.report.speed.underlay_runs == 1);
    CHECK(count(on, CmdType::Trim) + 1 == count(off, CmdType::Trim));
    CHECK(sews_at(on, pt(22'000, 0)));
    s.speed().min_island = Micrometers{3'000};
    on = s.finish();
    CHECK(on.report.speed.islands == 1);
    CHECK_FALSE(sews_at(on, pt(31'000, 0)));
    CHECK(sews_at(on, pt(22'000, 0))); // un trait se voit : il reste
    CHECK(sews_at(on, pt(42'600, 0))); // des morceaux voisins aussi
    // Un objet fait d'une seule poussière reste cousu.
    Scene lone;
    const auto b = lone.object();
    lone.sew(pt(0, 0), b);
    lone.sew(pt(2'000, 0), b);
    lone.speed().min_island = Micrometers{3'000};
    CHECK(sews_at(lone.finish(), pt(2'000, 0)));
}

TEST_CASE("vitesse : un trace entierement recouvert par un autre objet n'est pas cousu",
          "[speed]") {
    Scene s;
    const auto hidden = s.object();
    const auto half = s.object();
    const auto cover = s.object();
    s.jump(pt(5'000, 5'000), hidden);
    s.sew(pt(5'000, 5'000), hidden);
    s.sew(pt(9'000, 5'000), hidden);
    s.jump(pt(15'000, 8'000), half);
    s.sew(pt(15'000, 8'000), half);
    s.sew(pt(30'000, 8'000), half); // dépasse du remplissage
    s.rows(0, 20'000, 0, 12'000, cover);
    s.speed().drop_hidden_runs = true;
    const auto on = s.finish();
    CHECK(on.report.speed.hidden_runs == 1);
    CHECK_FALSE(sews_at(on, pt(9'000, 5'000)));
    CHECK(sews_at(on, pt(30'000, 8'000)));
    // Même tracé cousu APRÈS le remplissage : il se voit, il reste.
    Scene above;
    const auto first = above.object();
    const auto second = above.object();
    above.rows(0, 20'000, 0, 12'000, first);
    above.jump(pt(5'000, 5'000), second);
    above.sew(pt(5'000, 5'000), second);
    above.sew(pt(9'000, 5'000), second);
    above.speed().drop_hidden_runs = true;
    CHECK(above.finish().report.speed.hidden_runs == 0);
}

TEST_CASE("vitesse : ilots d'un objet cousus au plus court, sous-couche toujours dessous",
          "[speed]") {
    Scene s;
    const auto a = s.object();
    // Îlots alignés, cousus dans le désordre et du mauvais côté.
    for (const std::int32_t x : {0, 40'000, 10'000, 30'000, 20'000}) {
        s.jump(pt(x + 6'000, 0), a);
        s.sew(pt(x + 6'000, 0), a);
        s.sew(pt(x, 0), a);
    }
    const auto off = s.finish();
    s.speed().reorder_islands = true;
    const auto on = s.finish();
    CHECK(on.report.speed.island_groups == 1);
    CHECK(on.report.speed.island_saved_um > 50'000.0);
    CHECK(count(on, CmdType::Trim) <= count(off, CmdType::Trim));
    CHECK(finish_sequence_report(s.sequence, s.project).sequence.commands == on.sequence.commands);

    // Sous-couche puis remplissage du même îlot : l'ordre est gardé.
    Scene u;
    const auto b = u.object();
    u.jump(pt(8'000, 0), b);
    u.sew(pt(8'000, 0), b, Pass::Underlay);
    u.sew(pt(0, 4'000), b, Pass::Underlay);
    u.rows(0, 8'000, 0, 4'000, b);
    u.speed().reorder_islands = true;
    const auto kept = u.finish();
    const auto& c = kept.sequence.commands;
    const auto lastUnder =
        std::find_if(c.rbegin(), c.rend(), [](const Cmd& x) { return x.pass == Pass::Underlay; });
    const auto firstTop = std::find_if(c.begin(), c.end(), [](const Cmd& x) {
        return x.type == CmdType::Stitch && x.pass == Pass::TopStitch;
    });
    REQUIRE(lastUnder != c.rend());
    REQUIRE(firstTop != c.end());
    CHECK(lastUnder.base() - c.begin() <= firstTop - c.begin());
}
