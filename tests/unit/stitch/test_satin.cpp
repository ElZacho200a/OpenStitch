// SPDX-License-Identifier: Apache-2.0
#include <algorithm>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <optional>
#include <utility>

#include "openstitch/geometry/polyline.hpp"
#include "openstitch/stitch_generation/lock.hpp"
#include "openstitch/stitch_generation/satin.hpp"

using namespace openstitch;
using namespace openstitch::stitch_generation;

namespace {

geometry::Path open_path(std::initializer_list<std::pair<std::int32_t, std::int32_t>> pts) {
    geometry::Path p;
    p.closed = false;
    for (const auto& [x, y] : pts) {
        p.nodes.push_back(
            {Vec2um{Micrometers{x}, Micrometers{y}}, geometry::NodeType::Corner, {}, {}});
    }
    return p;
}

Vec2um v(std::int32_t x, std::int32_t y) {
    return {Micrometers{x}, Micrometers{y}};
}
SatinRungSeg rung(std::int32_t ax, std::int32_t ay, std::int32_t bx, std::int32_t by) {
    return {v(ax, ay), v(bx, by)};
}
Vec2um mid(Vec2um a, Vec2um b) {
    return {Micrometers{(a.x.value + b.x.value) / 2}, Micrometers{(a.y.value + b.y.value) / 2}};
}

} // namespace

// --- Lot 2 : générateur satin par barreaux -----------------------------------

TEST_CASE("satin colonnes : espacement median regulier (colonne droite)") {
    const auto railA = open_path({{0, 0}, {20'000, 0}});
    const auto railB = open_path({{0, 4'000}, {20'000, 4'000}});
    const std::vector<SatinRungSeg> rungs{rung(0, 0, 0, 4'000), rung(10'000, 0, 10'000, 4'000),
                                          rung(20'000, 0, 20'000, 4'000)};
    SatinConfig cfg;
    cfg.density = Micrometers{1'000};
    const auto r = fill_satin_columns(railA, railB, rungs, cfg);
    REQUIRE(r.satin.size() >= 6);
    REQUIRE(r.satin.size() % 2 == 0);

    // Ligne médiane à y = 2000 ; espacement perpendiculaire ~1 mm, régulier.
    double maxGap = 0.0;
    Vec2um prev = mid(r.satin[0], r.satin[1]);
    CHECK(prev.y.value == 2'000);
    for (std::size_t i = 2; i < r.satin.size(); i += 2) {
        const Vec2um m = mid(r.satin[i], r.satin[i + 1]);
        CHECK(m.y.value == 2'000);
        maxGap = std::max(maxGap, length_um(m - prev));
        prev = m;
    }
    CHECK(maxGap <= 1'250.0); // aucun écart ne dépasse nettement la densité
}

TEST_CASE("satin colonnes : barreaux traverses exactement") {
    const auto railA = open_path({{0, 0}, {20'000, 0}});
    const auto railB = open_path({{0, 4'000}, {20'000, 4'000}});
    const std::vector<SatinRungSeg> rungs{rung(0, 0, 0, 4'000), rung(10'000, 0, 10'000, 4'000),
                                          rung(20'000, 0, 20'000, 4'000)};
    SatinConfig cfg;
    cfg.density = Micrometers{1'000};
    const auto r = fill_satin_columns(railA, railB, rungs, cfg);
    // Un fil passe EXACTEMENT par le barreau central (10000,0)-(10000,4000).
    bool found = false;
    for (std::size_t i = 0; i + 1 < r.satin.size(); i += 2) {
        if (r.satin[i] == v(10'000, 0) && r.satin[i + 1] == v(10'000, 4'000)) {
            found = true;
        }
    }
    CHECK(found);
}

// --- Saut plutôt qu'un point continu disproportionné (§ audit lettres) ------
//
// Défaut trouvé sur un projet réel (texte en périphérie d'un sceau, lettre en
// T) : au coude intérieur d'une lettre, deux barreaux consécutifs venaient de
// deux bords quasi perpendiculaires (rail A avance ~horizontalement, rail B
// ~verticalement, sur le même intervalle). `fill_satin_columns` forçait un
// point continu d'environ 5 mm, une diagonale visible traversant la lettre.
// Pratique standard en broderie (logiciels commerciaux du métier) : lever le
// fil plutôt que de forcer un point disproportionné.
TEST_CASE("satin colonnes : coin quasi perpendiculaire -> saut plutot qu'un point continu") {
    // Rail A avance surtout en X entre les deux barreaux, rail B surtout en Y
    // (~85 degres d'ecart) : reproduit la geometrie du coin de lettre en T.
    // Un tel virage franc implique nécessairement une largeur de barreau qui
    // varie beaucoup sur l'intervalle (geometrie du ruban, pas un artefact) --
    // l'invariant testé n'est donc pas "aucun point large" mais "aucun point
    // PLUS large qu'aucun des deux barreaux réels qui encadrent l'intervalle"
    // (avant le correctif, l'appariement défaillant produisait un point
    // continu qui excédait même le plus large des deux).
    const auto railA = open_path({{0, 0}, {3'600, -200}});
    const auto railB = open_path({{-200, -50}, {-100, -3'700}});
    const std::vector<SatinRungSeg> rungs{rung(0, 0, -200, -50), rung(3'600, -200, -100, -3'700)};
    const double maxRungWidth =
        std::max(length_um(v(0, 0) - v(-200, -50)), length_um(v(3'600, -200) - v(-100, -3'700)));
    SatinConfig cfg;
    cfg.density = Micrometers{400};
    const auto r = fill_satin_columns(railA, railB, rungs, cfg);

    REQUIRE_FALSE(r.jump_before.empty());
    // Aucun segment cousu (hors saut) ne dépasse la largeur du plus large des
    // deux barreaux réels encadrant l'intervalle.
    std::size_t nextBreak = 0;
    for (std::size_t i = 1; i < r.satin.size(); ++i) {
        const bool isBreak = nextBreak < r.jump_before.size() && r.jump_before[nextBreak] == i;
        if (isBreak) {
            ++nextBreak;
            continue;
        }
        CHECK(length_um(r.satin[i] - r.satin[i - 1]) <= maxRungWidth + 50.0);
    }
}

// Garde-fou anti-faux-positif : une terminaison effilée ORDINAIRE (largeur
// qui décroît jusqu'à un point, rails toujours co-directionnels) ne doit
// JAMAIS déclencher de saut -- seul un changement de DIRECTION franc entre
// deux barreaux consécutifs doit le faire, pas une simple variation de
// largeur.
TEST_CASE("satin colonnes : terminaison effilee ordinaire -> aucun saut") {
    const auto railA = open_path({{0, 0}, {10'000, 0}});
    const auto railB = open_path({{0, 3'000}, {10'000, 0}}); // converge vers le meme point
    const std::vector<SatinRungSeg> rungs{rung(0, 0, 0, 3'000), rung(10'000, 0, 10'000, 0)};
    SatinConfig cfg;
    cfg.density = Micrometers{400};
    const auto r = fill_satin_columns(railA, railB, rungs, cfg);
    CHECK(r.jump_before.empty());
}

namespace {
geometry::PathNode smooth_node(std::int32_t x, std::int32_t y,
                               std::optional<std::pair<std::int32_t, std::int32_t>> tin,
                               std::optional<std::pair<std::int32_t, std::int32_t>> tout) {
    geometry::PathNode n;
    n.pos = v(x, y);
    n.type = geometry::NodeType::Smooth;
    if (tin)
        n.tan_in = Vec2um{Micrometers{tin->first}, Micrometers{tin->second}};
    if (tout)
        n.tan_out = Vec2um{Micrometers{tout->first}, Micrometers{tout->second}};
    return n;
}
} // namespace

// Deuxième cas réel (export debug utilisateur, même sceau, section 1/6
// d'une autre lettre) : le seuil d'angle brut (75°, puis 50°) calibré sur le
// premier cas (coin de lettre en T, ~88°) manquait celui-ci (~68,5°) --
// l'extrémité de la colonne touche une jonction (barreau large, ~3,3 mm)
// juste après un barreau nettement plus étroit (~1,6 mm), à peine 1,5 mm
// plus loin. Géométrie EXACTE des rails/barreaux du dump (7 nœuds Bézier
// épars par rail). A motivé le remplacement du seuil d'angle brut par un
// seuil ANGLE/DISTANCE (§ `non_ribbon_interval`) : ce défaut concentre son
// virage sur une distance bien plus courte qu'un virage légitime de largeur
// comparable (cf. cas de test « virage » plus haut, Lot 3).
TEST_CASE("satin colonnes : jonction serree apres barreau etroit (2e cas reel) -> saut") {
    geometry::Path railA;
    railA.closed = false;
    railA.nodes = {
        smooth_node(-165485, -29800, std::nullopt, std::pair{69, -173}),
        smooth_node(-164981, -30203, std::pair{-69, 174}, std::pair{61, -155}),
        smooth_node(-164652, -30610, std::pair{-62, 155}, std::pair{51, -131}),
        smooth_node(-164433, -30976, std::pair{-60, 128}, std::pair{72, -152}),
        smooth_node(-164172, -31411, std::pair{-63, 155}, std::pair{54, -132}),
        smooth_node(-163822, -31731, std::pair{-60, 132}, std::pair{188, -420}),
        smooth_node(-162281, -32148, std::pair{-95, 161}, std::nullopt),
    };
    geometry::Path railB;
    railB.closed = false;
    railB.nodes = {
        smooth_node(-165763, -29910, std::nullopt, std::pair{68, -174}),
        smooth_node(-165635, -30462, std::pair{-69, 174}, std::pair{61, -155}),
        smooth_node(-165635, -31000, std::pair{-61, 155}, std::pair{62, -157}),
        smooth_node(-165635, -31545, std::pair{-70, 149}, std::pair{62, -131}),
        smooth_node(-165368, -31902, std::pair{-55, 133}, std::pair{61, -149}),
        smooth_node(-165313, -32401, std::pair{-65, 146}, std::pair{180, -400}),
        smooth_node(-165152, -33853, std::pair{-223, 377}, std::nullopt),
    };
    const std::vector<SatinRungSeg> rungs{
        rung(-165485, -29800, -165763, -29910), rung(-164981, -30203, -165635, -30462),
        rung(-164652, -30610, -165635, -31000), rung(-164433, -30976, -165635, -31545),
        rung(-164172, -31411, -165368, -31902), rung(-163822, -31731, -165313, -32401),
        rung(-162281, -32148, -165152, -33853),
    };
    const double maxRungWidth = std::max({length_um(v(-165485, -29800) - v(-165763, -29910)),
                                          length_um(v(-164981, -30203) - v(-165635, -30462)),
                                          length_um(v(-164652, -30610) - v(-165635, -31000)),
                                          length_um(v(-164433, -30976) - v(-165635, -31545)),
                                          length_um(v(-164172, -31411) - v(-165368, -31902)),
                                          length_um(v(-163822, -31731) - v(-165313, -32401)),
                                          length_um(v(-162281, -32148) - v(-165152, -33853))});
    SatinConfig cfg;
    cfg.density = Micrometers{400};
    const auto r = fill_satin_columns(railA, railB, rungs, cfg);

    REQUIRE_FALSE(r.jump_before.empty());
    std::size_t nextBreak = 0;
    for (std::size_t i = 1; i < r.satin.size(); ++i) {
        const bool isBreak = nextBreak < r.jump_before.size() && r.jump_before[nextBreak] == i;
        if (isBreak) {
            ++nextBreak;
            continue;
        }
        CHECK(length_um(r.satin[i] - r.satin[i - 1]) <= maxRungWidth + 50.0);
    }
}

// --- § refonte auto-satin paramétrique : rails Bézier épars -----------------
//
// `fill_satin_columns` doit aplatir (`geometry::flatten`) un rail Bézier
// épars (quelques `PathNode` à `tan_in`/`tan_out`) avant d'en tirer les
// points de couture -- sinon la courbure serait ignorée et les poignées de
// contrôle reconnectées par des cordes (§ étape 11 : « avancer selon la
// longueur d'arc... pas selon le paramètre Bézier brut »).
TEST_CASE("satin colonnes : rail Bezier eparse -> points suivent la courbe, pas la corde") {
    // Un seul segment cubique en arc de cercle grossier : les deux rails
    // s'arquent vers le haut (poignées verticales), tout en restant
    // parallèles (même déplacement de poignée), pour une largeur constante.
    geometry::Path railA;
    railA.closed = false;
    {
        geometry::PathNode a;
        a.pos = v(0, 0);
        a.type = geometry::NodeType::Smooth;
        a.tan_out = Vec2um{Micrometers{6'667}, Micrometers{0}};
        geometry::PathNode b;
        b.pos = v(20'000, 0);
        b.type = geometry::NodeType::Smooth;
        b.tan_in = Vec2um{Micrometers{-6'667}, Micrometers{0}};
        railA.nodes = {a, b};
    }
    geometry::Path railB;
    railB.closed = false;
    {
        geometry::PathNode a;
        a.pos = v(0, 4'000);
        a.type = geometry::NodeType::Smooth;
        a.tan_out = Vec2um{Micrometers{6'667}, Micrometers{0}};
        geometry::PathNode b;
        b.pos = v(20'000, 4'000);
        b.type = geometry::NodeType::Smooth;
        b.tan_in = Vec2um{Micrometers{-6'667}, Micrometers{0}};
        railB.nodes = {a, b};
    }
    // Fait bomber la courbe hors de la corde : poignées perpendiculaires au
    // segment direct, donc le point médian de la courbe s'écarte largement
    // de y=0 (rail A) / y=4000 (rail B) si (et seulement si) la courbure est
    // effectivement suivie.
    railA.nodes[0].tan_out = Vec2um{Micrometers{5'000}, Micrometers{8'000}};
    railA.nodes[1].tan_in = Vec2um{Micrometers{-5'000}, Micrometers{8'000}};
    railB.nodes[0].tan_out = Vec2um{Micrometers{5'000}, Micrometers{8'000}};
    railB.nodes[1].tan_in = Vec2um{Micrometers{-5'000}, Micrometers{8'000}};

    const std::vector<SatinRungSeg> rungs{rung(0, 0, 0, 4'000), rung(20'000, 0, 20'000, 4'000)};
    SatinConfig cfg;
    cfg.density = Micrometers{500};
    const auto r = fill_satin_columns(railA, railB, rungs, cfg);
    REQUIRE(r.satin.size() >= 4);

    // Si les rails étaient traités comme leurs seuls nœuds de contrôle
    // (corde directe, l'ancien comportement), tout point de couture aurait
    // y == 0 ou y == 4000 exactement. La courbure du milieu du rail A doit
    // dépasser nettement cette corde -- la géométrie prouve que `flatten` a
    // bien été appelé, pas seulement que le test l'espère.
    double maxYAboveChordA = 0.0;
    for (const auto& p : r.satin) {
        if (p.y.value < 2'000) { // du côté du rail A (sous le milieu)
            maxYAboveChordA = std::max(maxYAboveChordA, static_cast<double>(p.y.value));
        }
    }
    CHECK(maxYAboveChordA > 500.0); // largement au-dessus de la corde y=0
}

TEST_CASE("satin colonnes : rails de longueurs differentes") {
    // Rail A courbe (plus long) ; rail B droit (plus court). Doit rester cohérent.
    const auto railA = open_path({{0, 0}, {10'000, 3'000}, {20'000, 0}});
    const auto railB = open_path({{0, 6'000}, {20'000, 6'000}});
    const std::vector<SatinRungSeg> rungs{rung(0, 0, 0, 6'000), rung(10'000, 3'000, 10'000, 6'000),
                                          rung(20'000, 0, 20'000, 6'000)};
    SatinConfig cfg;
    cfg.density = Micrometers{800};
    const auto r = fill_satin_columns(railA, railB, rungs, cfg);
    REQUIRE(r.satin.size() >= 6);
    CHECK(r.max_width_um > 0.0);
    // Espacement médian borné (pas de saut géant malgré la différence de longueur).
    Vec2um prev = mid(r.satin[0], r.satin[1]);
    double maxGap = 0.0;
    for (std::size_t i = 2; i < r.satin.size(); i += 2) {
        const Vec2um m = mid(r.satin[i], r.satin[i + 1]);
        maxGap = std::max(maxGap, length_um(m - prev));
        prev = m;
    }
    CHECK(maxGap <= 1'100.0);
}

TEST_CASE("satin colonnes : moins de deux barreaux -> repli fill_satin") {
    const auto railA = open_path({{0, 0}, {10'000, 0}});
    const auto railB = open_path({{0, 3'000}, {10'000, 3'000}});
    SatinConfig cfg;
    cfg.density = Micrometers{1'000};
    const std::vector<SatinRungSeg> one{rung(0, 0, 0, 3'000)};
    CHECK(fill_satin_columns(railA, railB, one, cfg).satin == fill_satin(railA, railB, cfg).satin);
}

TEST_CASE("satin colonnes : deterministe") {
    const auto railA = open_path({{0, 0}, {15'000, 1'000}});
    const auto railB = open_path({{0, 5'000}, {15'000, 6'000}});
    const std::vector<SatinRungSeg> rungs{rung(0, 0, 0, 5'000), rung(15'000, 1'000, 15'000, 6'000)};
    SatinConfig cfg;
    cfg.density = Micrometers{600};
    CHECK(fill_satin_columns(railA, railB, rungs, cfg).satin ==
          fill_satin_columns(railA, railB, rungs, cfg).satin);
}

// --- Lot 3 : points courts (virages) -----------------------------------------

namespace {
// Colonne à virage : rail A intérieur (droit, court), rail B extérieur (détour).
struct Column {
    geometry::Path a;
    geometry::Path b;
    std::vector<SatinRungSeg> rungs;
};
Column curved_column() {
    Column c;
    c.a = open_path({{0, 0}, {20'000, 0}});
    c.b = open_path({{0, 6'000}, {5'000, 20'000}, {15'000, 20'000}, {20'000, 6'000}});
    c.rungs = {rung(0, 0, 0, 6'000), rung(10'000, 0, 10'000, 20'000),
               rung(20'000, 0, 20'000, 6'000)};
    return c;
}
SatinConfig short_cfg(ShortStitchMode mode) {
    SatinConfig cfg;
    cfg.density = Micrometers{1'000};
    cfg.short_stitch = mode;
    cfg.short_stitch_min_gap = Micrometers{900}; // force l'action sur ce virage modéré
    return cfg;
}
} // namespace

TEST_CASE("short stitches : inset modifie le rail interieur en virage") {
    const Column c = curved_column();
    const auto off = fill_satin_columns(c.a, c.b, c.rungs, short_cfg(ShortStitchMode::Disabled));
    const auto multi =
        fill_satin_columns(c.a, c.b, c.rungs, short_cfg(ShortStitchMode::MultiLevelInset));
    const auto single =
        fill_satin_columns(c.a, c.b, c.rungs, short_cfg(ShortStitchMode::SingleInset));
    // Les points courts changent le tracé (rail intérieur rentré) mais gardent
    // le même nombre de pénétrations (inset, pas suppression).
    CHECK(multi.satin != off.satin);
    CHECK(single.satin != off.satin);
    CHECK(multi.satin.size() == off.satin.size());
}

TEST_CASE("short stitches : les retraits etages laissent de la place au bord interieur") {
    // Eventail : bord interieur de 2 mm, exterieur de 20 mm, soit 0,04 mm par fil au creux.
    const auto railA = open_path({{9'000, 0}, {11'000, 0}});
    const auto railB = open_path({{0, 8'000}, {20'000, 8'000}});
    const std::vector<SatinRungSeg> rungs{rung(9'000, 0, 0, 8'000), rung(11'000, 0, 20'000, 8'000)};
    const auto at_edge = [&](ShortStitchMode mode) {
        SatinConfig cfg;
        cfg.short_stitch = mode;
        const auto satin = fill_satin_columns(railA, railB, rungs, cfg).satin;
        return std::count_if(satin.begin(), satin.end(),
                             [](const auto& p) { return p.y.value < 200; });
    };
    const auto off = at_edge(ShortStitchMode::Disabled);
    const auto staged = at_edge(ShortStitchMode::MultiLevelInset);
    CHECK(off >= 20);
    CHECK(staged >= 6);  // le bord interieur reste couvert
    CHECK(staged <= 10); // un trou d'aiguille tous les 0,25 mm au plus, sur 2 mm
}

TEST_CASE("short stitches : remove-and-redistribute reduit les penetrations") {
    const Column c = curved_column();
    const auto off = fill_satin_columns(c.a, c.b, c.rungs, short_cfg(ShortStitchMode::Disabled));
    const auto rem =
        fill_satin_columns(c.a, c.b, c.rungs, short_cfg(ShortStitchMode::RemoveAndRedistribute));
    CHECK(rem.satin.size() < off.satin.size());
    CHECK(rem.satin.size() >= 4); // ne vide jamais la colonne
}

TEST_CASE("short stitches : deterministe") {
    const Column c = curved_column();
    for (auto m : {ShortStitchMode::SingleInset, ShortStitchMode::MultiLevelInset,
                   ShortStitchMode::RemoveAndRedistribute}) {
        CHECK(fill_satin_columns(c.a, c.b, c.rungs, short_cfg(m)).satin ==
              fill_satin_columns(c.a, c.b, c.rungs, short_cfg(m)).satin);
    }
}

// --- Lot 3 : split stitches (traversées longues) -----------------------------

namespace {
Column wide_column() {
    Column c;
    c.a = open_path({{0, 0}, {20'000, 0}});
    c.b = open_path({{0, 10'000}, {20'000, 10'000}}); // 10 mm de large
    c.rungs = {rung(0, 0, 0, 10'000), rung(10'000, 0, 10'000, 10'000),
               rung(20'000, 0, 20'000, 10'000)};
    return c;
}
SatinConfig split_cfg(SplitStitchMode mode) {
    SatinConfig cfg;
    cfg.density = Micrometers{1'000};
    cfg.split_stitch = mode;
    cfg.max_stitch_length = Micrometers{4'000}; // 10 mm > 4 mm -> 2 splits par fil
    return cfg;
}
} // namespace

TEST_CASE("split : traversee longue subdivisee") {
    const Column c = wide_column();
    const auto off = fill_satin_columns(c.a, c.b, c.rungs, split_cfg(SplitStitchMode::Disabled));
    const auto simple = fill_satin_columns(c.a, c.b, c.rungs, split_cfg(SplitStitchMode::Simple));
    CHECK(simple.satin.size() > off.satin.size()); // pénétrations intermédiaires ajoutées
    // Chaque fil = 4 points (a, s1, s2, b) : des points strictement entre 0 et 10 mm.
    int between = 0;
    for (const auto& p : simple.satin) {
        if (p.y.value > 100 && p.y.value < 9'900)
            ++between;
    }
    CHECK(between > 0);
}

TEST_CASE("split : grande traversee zigzague le long de l'axe sans activer le mode disabled") {
    const Column c = wide_column();
    SatinConfig simpleCfg = split_cfg(SplitStitchMode::Simple);
    simpleCfg.wide_throw_width = Micrometers{12'000};
    SatinConfig wideCfg = split_cfg(SplitStitchMode::Simple);
    wideCfg.wide_throw_width = Micrometers{9'000};
    wideCfg.wide_throw_zigzag_amplitude = 0.35;

    const auto disabled =
        fill_satin_columns(c.a, c.b, c.rungs, split_cfg(SplitStitchMode::Disabled));
    const auto simple = fill_satin_columns(c.a, c.b, c.rungs, simpleCfg);
    const auto wide = fill_satin_columns(c.a, c.b, c.rungs, wideCfg);

    REQUIRE(simple.satin.size() == wide.satin.size());
    REQUIRE(disabled.satin.size() < wide.satin.size());
    CHECK(wide.satin[5].x != simple.satin[5].x);
    CHECK(wide.satin[6].x != simple.satin[6].x);
}

// Jacinthe : le zigzag des tres grandes traversees dessinait un bloc raye au milieu des petales.
TEST_CASE("split : par defaut une tres grande traversee reste droite") {
    const Column c = wide_column();
    SatinConfig narrow = split_cfg(SplitStitchMode::Staggered);
    narrow.wide_throw_width = Micrometers{12'000};
    SatinConfig wide = split_cfg(SplitStitchMode::Staggered);
    wide.wide_throw_width = Micrometers{9'000};
    CHECK(fill_satin_columns(c.a, c.b, c.rungs, wide).satin ==
          fill_satin_columns(c.a, c.b, c.rungs, narrow).satin);
}

TEST_CASE("split : staggered decale les points (pas de ligne centrale)") {
    const Column c = wide_column();
    const auto simple = fill_satin_columns(c.a, c.b, c.rungs, split_cfg(SplitStitchMode::Simple));
    const auto stag = fill_satin_columns(c.a, c.b, c.rungs, split_cfg(SplitStitchMode::Staggered));
    // Simple : 1er point de split identique d'un fil à l'autre (ligne centrale).
    CHECK(simple.satin[1].y == simple.satin[5].y);
    // Staggered : décalé.
    CHECK(stag.satin[1].y != stag.satin[5].y);
}

TEST_CASE("split : jitter deterministe et reproductible") {
    const Column c = wide_column();
    const auto j1 =
        fill_satin_columns(c.a, c.b, c.rungs, split_cfg(SplitStitchMode::DeterministicJitter));
    const auto j2 =
        fill_satin_columns(c.a, c.b, c.rungs, split_cfg(SplitStitchMode::DeterministicJitter));
    CHECK(j1.satin == j2.satin);
    const auto simple = fill_satin_columns(c.a, c.b, c.rungs, split_cfg(SplitStitchMode::Simple));
    CHECK(j1.satin != simple.satin); // varie autour des positions régulières
}

// --- Lot 3 : terminaisons -----------------------------------------------------

namespace {
double thread_width(const std::vector<Vec2um>& satin, std::size_t thread) {
    return length_um(satin[2 * thread] - satin[2 * thread + 1]);
}
} // namespace

TEST_CASE("caps : tapered reduit la largeur au bout sans l'annuler") {
    const auto railA = open_path({{0, 0}, {20'000, 0}});
    const auto railB = open_path({{0, 6'000}, {20'000, 6'000}});
    const std::vector<SatinRungSeg> rungs{rung(0, 0, 0, 6'000), rung(20'000, 0, 20'000, 6'000)};
    SatinConfig cfg;
    cfg.density = Micrometers{1'000};
    cfg.cap_end = SatinCapType::Tapered;
    cfg.cap_length = 4;
    const auto r = fill_satin_columns(railA, railB, rungs, cfg);
    const std::size_t nThreads = r.satin.size() / 2;
    REQUIRE(nThreads >= 8);
    const double last = thread_width(r.satin, nThreads - 1);
    const double middle = thread_width(r.satin, nThreads / 2);
    CHECK(last < middle * 0.5); // effilé
    CHECK(last > 0.0);          // jamais un point unique
    CHECK(middle > 5'000.0);    // milieu à pleine largeur (~6 mm)
}

TEST_CASE("caps : flat garde la pleine largeur au bout") {
    const auto railA = open_path({{0, 0}, {20'000, 0}});
    const auto railB = open_path({{0, 6'000}, {20'000, 6'000}});
    const std::vector<SatinRungSeg> rungs{rung(0, 0, 0, 6'000), rung(20'000, 0, 20'000, 6'000)};
    SatinConfig cfg;
    cfg.density = Micrometers{1'000}; // cap_end = Flat par défaut
    const auto r = fill_satin_columns(railA, railB, rungs, cfg);
    const std::size_t nThreads = r.satin.size() / 2;
    CHECK(thread_width(r.satin, nThreads - 1) > 5'000.0);
}

// --- Barreaux par défaut (satin manuel) --------------------------------------
//
// Défaut trouvé par revue : un satin créé sans barreaux explicites (deux
// rails seuls, cf. `rails_from_contour`) retombe sur `fill_satin`, qui
// n'implémente qu'un sous-ensemble de `SatinConfig` (densité, compensation
// symétrique, sous-couche centrale) — tous les autres réglages (terminaisons,
// split, sous-couches de bord/zigzag, compensation push/pull asymétrique)
// restent silencieusement sans effet. `default_rungs` produit des barreaux
// (par la même correspondance ladder que `fill_satin`) pour amener ce cas sur
// le chemin `fill_satin_columns`, qui les implémente tous.

TEST_CASE("barreaux par defaut : au moins deux barreaux sur une colonne simple") {
    const auto railA = open_path({{0, 0}, {20'000, 0}});
    const auto railB = open_path({{0, 5'000}, {20'000, 5'000}});
    const auto rungs = default_rungs(railA, railB, Micrometers{2'000});
    REQUIRE(rungs.size() >= 2);
    // Chaque barreau relie effectivement un point du rail A à un point du rail B.
    for (const auto& r : rungs) {
        CHECK(r.first.y.value == 0);
        CHECK(r.second.y.value == 5'000);
    }
}

TEST_CASE("barreaux par defaut : vide sur des rails degeneres") {
    const auto railA = open_path({{0, 0}}); // un seul point
    const auto railB = open_path({{0, 5'000}, {20'000, 5'000}});
    CHECK(default_rungs(railA, railB, Micrometers{2'000}).empty());
}

TEST_CASE(
    "barreaux par defaut : debloque les reglages ignores par fill_satin (terminaison effilee)") {
    // Même colonne, même config (cap_end = Tapered), UNE FOIS sans barreaux
    // (fill_satin, l'ancien comportement pour un satin manuel -- Tapered SANS
    // EFFET) et une fois avec les barreaux par défaut (fill_satin_columns,
    // Tapered rétrécit réellement le bout) -- démontre que le défaut est
    // réellement corrigé, pas seulement que `default_rungs` produit des
    // barreaux.
    const auto railA = open_path({{0, 0}, {20'000, 0}});
    const auto railB = open_path({{0, 6'000}, {20'000, 6'000}});
    SatinConfig cfg;
    cfg.density = Micrometers{1'000};
    cfg.cap_end = SatinCapType::Tapered;

    const auto withoutRungs = fill_satin(railA, railB, cfg);
    const std::size_t nBare = withoutRungs.satin.size() / 2;
    REQUIRE(nBare >= 2);
    CHECK(thread_width(withoutRungs.satin, nBare - 1) > 5'500.0); // pleine largeur : Tapered ignoré

    const auto rungs = default_rungs(railA, railB, cfg.density);
    REQUIRE(rungs.size() >= 2);
    const auto withRungs = fill_satin_columns(railA, railB, rungs, cfg);
    const std::size_t nCols = withRungs.satin.size() / 2;
    REQUIRE(nCols >= 2);
    CHECK(thread_width(withRungs.satin, nCols - 1) < 5'500.0); // effilé : Tapered appliqué
}

// --- Lot 5 : lock stitches ---------------------------------------------------

TEST_CASE("lock : None -> vide ; sinon ancre au point et de taille bornee") {
    const Vec2um anchor = v(1'000, 1'000);
    const Vec2um toward = v(3'000, 1'000); // vers +x
    CHECK(lock_stitches(anchor, toward, LockType::None, Micrometers{800}, 2).empty());
    for (auto type : {LockType::BackAndForth, LockType::Triangle, LockType::MicroZigzag}) {
        const auto pts = lock_stitches(anchor, toward, type, Micrometers{800}, 2);
        REQUIRE(pts.size() >= 3);
        CHECK(pts.front() == anchor); // commence à l'ancre
        // Reste proche de l'ancre (quelques taille de lock).
        for (const auto& p : pts) {
            CHECK(length_um(p - anchor) <= 2'000.0);
        }
        // Le lock progresse dans la direction de couture (+x).
        std::int32_t maxX = anchor.x.value;
        for (const auto& p : pts)
            maxX = std::max(maxX, p.x.value);
        CHECK(maxX >= anchor.x.value + 600);
    }
}

TEST_CASE("lock : jamais au-dela du point voisin (colonne fine)") {
    // Défaut trouvé par revue : `length` (souvent la valeur par défaut,
    // 800 µm) n'était jamais comparée à la distance réelle vers `toward` (le
    // point du rail OPPOSÉ, donc la largeur locale du barreau) — sur une
    // colonne fine (largeur < `length`, cas courant pour du texte fin),
    // l'aiguille piquait hors de la matière déjà cousue.
    const Vec2um anchor = v(0, 0);
    const Vec2um toward = v(300, 0); // rail opposé très proche (colonne 0,3 mm)
    for (auto type : {LockType::BackAndForth, LockType::Triangle, LockType::MicroZigzag}) {
        const auto pts = lock_stitches(anchor, toward, type, Micrometers{800}, 2);
        for (const auto& p : pts) {
            CHECK(p.x.value <= 300); // jamais au-delà de `toward` le long de l'axe
        }
    }
}

TEST_CASE("lock : deterministe") {
    const auto a = lock_stitches(v(0, 0), v(0, 5'000), LockType::MicroZigzag, Micrometers{600}, 3);
    const auto b = lock_stitches(v(0, 0), v(0, 5'000), LockType::MicroZigzag, Micrometers{600}, 3);
    CHECK(a == b);
}

// --- Lot 4 : sous-couches + compensation -------------------------------------

namespace {
Column straight6() {
    Column c;
    c.a = open_path({{0, 0}, {20'000, 0}});
    c.b = open_path({{0, 6'000}, {20'000, 6'000}});
    c.rungs = {rung(0, 0, 0, 6'000), rung(10'000, 0, 10'000, 6'000),
               rung(20'000, 0, 20'000, 6'000)};
    return c;
}
std::int32_t minY(const std::vector<Vec2um>& v) {
    std::int32_t m = INT32_MAX;
    for (auto p : v)
        m = std::min(m, p.y.value);
    return m;
}
std::int32_t maxY(const std::vector<Vec2um>& v) {
    std::int32_t m = INT32_MIN;
    for (auto p : v)
        m = std::max(m, p.y.value);
    return m;
}
std::int32_t maxX(const std::vector<Vec2um>& v) {
    std::int32_t m = INT32_MIN;
    for (auto p : v)
        m = std::max(m, p.x.value);
    return m;
}
std::int32_t minX(const std::vector<Vec2um>& v) {
    std::int32_t m = INT32_MAX;
    for (auto p : v)
        m = std::min(m, p.x.value);
    return m;
}
} // namespace

TEST_CASE("underlays : center, edge et zigzag = passes distinctes ordonnees") {
    const Column c = straight6();
    SatinConfig cfg;
    cfg.density = Micrometers{1'000};
    cfg.center_underlay = true;
    cfg.underlay_edge = true;
    cfg.underlay_zigzag = true;
    const auto r = fill_satin_columns(c.a, c.b, c.rungs, cfg);
    REQUIRE(r.underlays.size() == 4); // center, edge A, edge B, zigzag
    // Center : sur l'axe (y ~ 3000).
    for (auto p : r.underlays[0].points)
        CHECK(std::abs(p.y.value - 3'000) < 50);
    // Edge A : rentré du rail A (y=0) de ~0,6 mm.
    for (auto p : r.underlays[1].points)
        CHECK(std::abs(p.y.value - 600) < 100);
    // Edge B : rentré du rail B (y=6000).
    for (auto p : r.underlays[2].points)
        CHECK(std::abs(p.y.value - 5'400) < 100);
    CHECK(r.underlays[3].points.size() >= 2); // zigzag présent
}

// Défaut trouvé en usage réel (export debug utilisateur, objet satin
// GISTRE) : la sous-couche centrale reprenait le milieu de CHAQUE fil du
// zigzag principal (un point tous les `density`, ici 0,4 mm) au lieu d'être
// ré-échantillonnée à `underlay_spacing` (2 mm par défaut) -- des points de
// sous-couche à 0,3-0,4 mm au lieu de ~2 mm, systématiquement signalés
// "point-court" par l'analyse. `underlay_spacing` existait déjà et est
// utilisé par `fill_satin` (satin manuel/legacy) ; ce chemin (`fill_satin_columns`,
// satin auto/à barreaux) l'ignorait silencieusement.
TEST_CASE("underlay centrale : espacee a underlay_spacing, pas a la densite du zigzag") {
    const Column c = straight6(); // 20 mm de long
    SatinConfig cfg;
    cfg.density = Micrometers{400};            // zigzag principal : fin
    cfg.underlay_spacing = Micrometers{2'000}; // sous-couche : nettement plus large
    cfg.center_underlay = true;
    const auto r = fill_satin_columns(c.a, c.b, c.rungs, cfg);
    REQUIRE(r.underlays.size() == 1);
    const auto& center = r.underlays[0].points;
    REQUIRE(center.size() >= 2);
    // ~20 mm / 2 mm = ~10 segments, très au-dessus du seuil "point-court"
    // (0,5 mm) -- et loin des ~50 points qu'aurait produit un espacement à
    // la densité du zigzag (0,4 mm) sur cette même longueur.
    CHECK(center.size() <= 14);
    for (std::size_t i = 1; i < center.size(); ++i) {
        CHECK(length_um(center[i] - center[i - 1]) > 500.0);
    }
}

TEST_CASE("underlays : desactivees par defaut") {
    const Column c = straight6();
    SatinConfig cfg; // tout désactivé
    CHECK(fill_satin_columns(c.a, c.b, c.rungs, cfg).underlays.empty());
}

TEST_CASE("compensation pull : elargit un seul cote (asymetrique)") {
    const Column c = straight6();
    SatinConfig cfg;
    cfg.density = Micrometers{1'000};
    cfg.pull_left = Micrometers{800}; // côté A (rail à y=0) uniquement
    const auto r = fill_satin_columns(c.a, c.b, c.rungs, cfg);
    CHECK(minY(r.satin) <= -750);  // côté A poussé au-delà de y=0
    CHECK(maxY(r.satin) <= 6'050); // côté B inchangé (~6000)
    CHECK(maxY(r.satin) >= 5'950);
}

TEST_CASE("compensation push : etend la colonne au bout") {
    const Column c = straight6();
    SatinConfig base;
    base.density = Micrometers{1'000};
    SatinConfig ext = base;
    ext.push_end = Micrometers{2'000};
    CHECK(maxX(fill_satin_columns(c.a, c.b, c.rungs, ext).satin) >
          maxX(fill_satin_columns(c.a, c.b, c.rungs, base).satin) + 1'500);
}

TEST_CASE("compensation push : retraction bornee, jamais au-dela de la station voisine") {
    // Défaut trouvé par revue : contrairement à `pull_left`/`pull_right`
    // (bornés par `pull_max`), `push_start`/`push_end` n'avaient aucune borne.
    // Une rétraction excessive (`push_start` très négatif) faisait passer le
    // premier fil de la colonne DE L'AUTRE CÔTÉ du second, inversant leur
    // ordre le long de l'axe (auto-croisement au tout début de la colonne).
    // La rétraction est désormais bornée pour ne jamais dépasser la station
    // voisine (colonne `straight6()` : premier barreau à x=0, voisin ~x=1000).
    const Column c = straight6();
    SatinConfig cfg;
    cfg.density = Micrometers{1'000};
    cfg.push_start = Micrometers{-50'000}; // rétraction demandée très excessive
    const auto r = fill_satin_columns(c.a, c.b, c.rungs, cfg);
    REQUIRE(r.satin.size() >= 4);
    // Sans borne, le premier fil se retrouverait vers x=-50000 (auto-croisement
    // massif avec tout le reste de la colonne). Avec la borne, il reste proche
    // de x=0, jamais au-delà de la station voisine dans le sens négatif.
    CHECK(minX(r.satin) > -1'000);
}

TEST_CASE("underlays + compensation : deterministe") {
    const Column c = straight6();
    SatinConfig cfg;
    cfg.density = Micrometers{1'000};
    cfg.underlay_edge = true;
    cfg.pull_left = Micrometers{300};
    cfg.push_end = Micrometers{1'000};
    const auto x = fill_satin_columns(c.a, c.b, c.rungs, cfg);
    const auto y = fill_satin_columns(c.a, c.b, c.rungs, cfg);
    CHECK(x.satin == y.satin);
    REQUIRE(x.underlays.size() == y.underlays.size());
    for (std::size_t i = 0; i < x.underlays.size(); ++i) {
        CHECK(x.underlays[i].points == y.underlays[i].points);
    }
}

TEST_CASE("satin : colonne droite, zigzag entre les deux rails") {
    // Deux rails horizontaux, longueur 20 mm, ecartes de 4 mm.
    const auto railA = open_path({{0, 0}, {20'000, 0}});
    const auto railB = open_path({{0, 4'000}, {20'000, 4'000}});
    SatinConfig cfg;
    cfg.density = Micrometers{1'000}; // 20 mm / 1 mm -> ~20 crossings
    const auto result = fill_satin(railA, railB, cfg);

    CHECK(result.max_width_um == 4'000.0);
    // 21 crossings x 2 points = 42 points de satin.
    CHECK(result.satin.size() == 42);
    // Chaque paire de points relie les deux bords (y=0 et y=4000).
    for (const Vec2um& p : result.satin) {
        CHECK((p.y.value == 0 || p.y.value == 4'000));
    }
}

TEST_CASE("satin : la densite controle le nombre de penetrations") {
    const auto railA = open_path({{0, 0}, {10'000, 0}});
    const auto railB = open_path({{0, 2'000}, {10'000, 2'000}});
    SatinConfig dense;
    dense.density = Micrometers{500};
    SatinConfig coarse;
    coarse.density = Micrometers{2'000};
    CHECK(fill_satin(railA, railB, dense).satin.size() >
          fill_satin(railA, railB, coarse).satin.size());
}

TEST_CASE("satin : compensation de tirage elargit la colonne") {
    const auto railA = open_path({{0, 0}, {10'000, 0}});
    const auto railB = open_path({{0, 4'000}, {10'000, 4'000}});
    SatinConfig cfg;
    cfg.density = Micrometers{1'000};
    cfg.pull_compensation = Micrometers{500};
    const auto result = fill_satin(railA, railB, cfg);
    // Les points debordent de 0,5 mm de chaque cote (y=-500 et y=4500).
    bool below = false;
    bool above = false;
    for (const Vec2um& p : result.satin) {
        if (p.y.value <= -500)
            below = true;
        if (p.y.value >= 4'500)
            above = true;
    }
    CHECK(below);
    CHECK(above);
}

TEST_CASE("satin : sous-couche centrale sur l'axe") {
    const auto railA = open_path({{0, 0}, {12'000, 0}});
    const auto railB = open_path({{0, 4'000}, {12'000, 4'000}});
    SatinConfig cfg;
    cfg.center_underlay = true;
    cfg.underlay_spacing = Micrometers{3'000};
    const auto result = fill_satin(railA, railB, cfg);
    REQUIRE(result.underlays.size() == 1);
    // Axe central : y = 2000.
    for (const Vec2um& p : result.underlays.front().points) {
        CHECK(p.y.value == 2'000);
    }
}

TEST_CASE("satin : rails degeneres -> resultat vide") {
    const auto single = open_path({{0, 0}});
    CHECK(fill_satin(single, single, {}).satin.empty());
}

TEST_CASE("satin : deterministe") {
    const auto railA = open_path({{0, 0}, {15'000, 1'000}});
    const auto railB = open_path({{0, 5'000}, {15'000, 6'000}});
    SatinConfig cfg;
    cfg.density = Micrometers{600};
    CHECK(fill_satin(railA, railB, cfg).satin == fill_satin(railA, railB, cfg).satin);
}

TEST_CASE("rails_from_contour : rectangle allonge -> deux longs rails") {
    // Rectangle 20x4 mm : les bouts sont les cotes courts.
    geometry::Path rect;
    rect.closed = true;
    rect.nodes = {
        {Vec2um{Micrometers{0}, Micrometers{0}}, geometry::NodeType::Corner, {}, {}},
        {Vec2um{Micrometers{20'000}, Micrometers{0}}, geometry::NodeType::Corner, {}, {}},
        {Vec2um{Micrometers{20'000}, Micrometers{4'000}}, geometry::NodeType::Corner, {}, {}},
        {Vec2um{Micrometers{0}, Micrometers{4'000}}, geometry::NodeType::Corner, {}, {}},
    };
    const auto rails = rails_from_contour(rect);
    REQUIRE(rails.has_value());
    // Les deux rails doivent produire un satin coherent (largeur ~4 mm).
    SatinConfig cfg;
    cfg.density = Micrometers{1'000};
    const auto result = fill_satin(rails->first, rails->second, cfg);
    REQUIRE_FALSE(result.satin.empty());
    CHECK(result.max_width_um > 3'000.0);
    CHECK(result.max_width_um < 6'000.0);
}

TEST_CASE("rails_from_contour : grand contour segmente reste lineaire en memoire") {
    // 14 000 sommets : l'ancienne recherche de deux points extremaux faisait
    // pres de 100 millions de comparaisons et bloquait Studio.
    geometry::Path contour;
    contour.closed = true;
    constexpr std::int32_t half = 7'000;
    contour.nodes.reserve(2 * half);
    for (std::int32_t i = 0; i < half; ++i) {
        contour.nodes.push_back({v(i * 8, 0), geometry::NodeType::Corner, {}, {}});
    }
    for (std::int32_t i = half; i-- > 0;) {
        contour.nodes.push_back({v(i * 8, 3'000), geometry::NodeType::Corner, {}, {}});
    }
    const auto rails = rails_from_contour(contour);
    REQUIRE(rails.has_value());
    CHECK(rails->first.nodes.size() + rails->second.nodes.size() == contour.nodes.size() + 2);
    CHECK(rails_from_contour(contour) == rails); // deterministic geometry
}

TEST_CASE("rails_from_contour : courbes Bezier utilisent les indices aplatis") {
    geometry::Path contour;
    contour.closed = true;
    contour.nodes = {
        {v(0, 0), geometry::NodeType::Corner, {}, {}},
        {v(20'000, 0), geometry::NodeType::Corner, {}, {}},
        {v(20'000, 4'000), geometry::NodeType::Corner, {}, {}},
        {v(0, 4'000), geometry::NodeType::Corner, {}, {}},
    };
    contour.nodes[0].tan_out = v(5'000, -6'000);
    contour.nodes[1].tan_in = v(-5'000, -6'000);
    const auto flat = geometry::flatten(contour, Micrometers{30});
    REQUIRE(flat.points.size() > contour.nodes.size());
    const auto rails = rails_from_contour(contour);
    REQUIRE(rails.has_value());
    CHECK(rails->first.nodes.size() + rails->second.nodes.size() == flat.points.size() + 2);
}

TEST_CASE("rails_from_contour : contour trop petit -> nullopt") {
    geometry::Path tri;
    tri.closed = true;
    tri.nodes = {{Vec2um{Micrometers{0}, Micrometers{0}}, geometry::NodeType::Corner, {}, {}}};
    CHECK_FALSE(rails_from_contour(tri).has_value());
}

// --- HP-ENG-003 / HP-ENG-005 : espacement automatique et coins vifs ------------

namespace {

std::vector<SatinStation> straight_stations(std::int32_t halfWidth) {
    std::vector<SatinStation> s;
    for (std::int32_t x = 0; x <= 20'000; x += 400) {
        s.push_back({v(x, halfWidth), v(x, -halfWidth), false, false});
    }
    return s;
}

// Branche horizontale (x = 0..10 mm, largeur 2 mm), éventail de 5 fils sur le coin, puis branche
// verticale : l'axe tourne de 90 degrés au point (10 mm, 0).
std::vector<SatinStation> corner_stations() {
    std::vector<SatinStation> s;
    for (std::int32_t x = 0; x <= 10'000; x += 400) {
        s.push_back({v(x, 1'000), v(x, -1'000), false, false});
    }
    constexpr double kPi = 3.14159265358979323846;
    for (int deg = 15; deg <= 75; deg += 15) {
        const double r = deg * kPi / 180.0;
        const auto sx = static_cast<std::int32_t>(std::lround(1'000.0 * std::sin(r)));
        const auto cy = static_cast<std::int32_t>(std::lround(1'000.0 * std::cos(r)));
        s.push_back({v(10'000 - sx, cy), v(10'000 + sx, -cy), false, false});
    }
    for (std::int32_t y = 400; y <= 10'000; y += 400) {
        s.push_back({v(9'000, y), v(11'000, y), false, false});
    }
    return s;
}

bool has_point(const SatinResult& r, Vec2um p) {
    for (const auto& q : r.satin) {
        if (q == p) {
            return true;
        }
    }
    return false;
}

} // namespace

TEST_CASE("satin espacement auto : etroit plus lache, large plus serre, defaut inchange") {
    SatinConfig base;
    base.density = Micrometers{400};
    SatinConfig autoCfg = base;
    autoCfg.auto_spacing = true;

    const auto narrow = straight_stations(500);   // 1 mm
    const auto wide = straight_stations(4'000);   // 8 mm
    const auto medium = straight_stations(2'000); // 4 mm : facteur 1

    const auto nBase = finish_satin_stations(narrow, base);
    const auto nAuto = finish_satin_stations(narrow, autoCfg);
    CHECK(nAuto.satin.size() < nBase.satin.size());

    const auto wBase = finish_satin_stations(wide, base);
    const auto wAuto = finish_satin_stations(wide, autoCfg);
    CHECK(wAuto.satin.size() > wBase.satin.size());

    const auto mBase = finish_satin_stations(medium, base);
    const auto mAuto = finish_satin_stations(medium, autoCfg);
    CHECK(mAuto.satin.size() == mBase.satin.size());

    // Déterministe, et les bouts de colonne restent exacts.
    const auto again = finish_satin_stations(wide, autoCfg);
    CHECK(again.satin == wAuto.satin);
    CHECK(wAuto.satin.front() == v(0, 4'000));
    CHECK(wAuto.satin.back() == v(20'000, -4'000));
}

TEST_CASE("satin espacement auto : un barreau est traverse exactement") {
    auto stations = straight_stations(500);
    stations[25].anchor = true; // x = 10 mm
    SatinConfig cfg;
    cfg.density = Micrometers{400};
    cfg.auto_spacing = true;
    const auto result = finish_satin_stations(stations, cfg);
    CHECK(has_point(result, v(10'000, 500)));
    CHECK(has_point(result, v(10'000, -500)));
}

TEST_CASE("satin coins vifs : onglet, chevauchement et coupe") {
    const auto stations = corner_stations();
    REQUIRE(stations.size() == 56);

    SatinConfig none;
    const auto base = finish_satin_stations(stations, none);
    CHECK(base.satin.size() == 112);
    CHECK(base.jump_before.empty());

    SatinConfig miter;
    miter.corner_mode = SatinCornerMode::Miter;
    const auto m = finish_satin_stations(stations, miter);
    CHECK(m.satin.size() == 104); // 4 fils d'éventail retirés, la bissectrice reste
    CHECK(has_point(m, v(9'293, 707)));
    CHECK(m.jump_before.empty());

    SatinConfig overlap;
    overlap.corner_mode = SatinCornerMode::Overlap;
    const auto o = finish_satin_stations(stations, overlap);
    CHECK(o.satin.size() == 102); // la bissectrice est retirée aussi
    CHECK_FALSE(has_point(o, v(9'293, 707)));

    SatinConfig cut;
    cut.corner_mode = SatinCornerMode::Cut;
    const auto c = finish_satin_stations(stations, cut);
    CHECK(c.satin.size() == 112);
    REQUIRE(c.jump_before.size() == 1);
    CHECK(c.jump_before.front() == 58);

    // Déterministe.
    CHECK(finish_satin_stations(stations, miter).satin == m.satin);
}

TEST_CASE("satin coins vifs : seuls les fils contigus empiles sur la bissectrice sont retires") {
    // Défaut du 2026-12-01 (auto-satin du lettrage) : tout fil non perpendiculaire à moins d'une
    // longueur de bissectrice était retiré, même loin du coin et sans la toucher. Ici un fil de la
    // seconde branche (y = 1,6 mm, à 1,6 mm du coin) est incliné de ~11 degrés : il ne
    // s'empile pas sur la bissectrice et doit rester.
    auto stations = corner_stations();
    REQUIRE(stations[34].a == v(9'000, 1'600));
    stations[34].a = v(9'000, 1'400);
    stations[34].b = v(11'000, 1'800);
    for (const auto mode : {SatinCornerMode::Miter, SatinCornerMode::Overlap}) {
        SatinConfig cfg;
        cfg.corner_mode = mode;
        const auto r = finish_satin_stations(stations, cfg);
        CHECK(r.satin.size() == (mode == SatinCornerMode::Miter ? 104U : 102U));
        CHECK(has_point(r, v(9'000, 1'400)));
        CHECK(has_point(r, v(11'000, 1'800)));
    }
}

TEST_CASE("satin coins vifs : le seuil de cap decide ce qui est un coin") {
    const auto stations = corner_stations();
    SatinConfig none;
    const auto base = finish_satin_stations(stations, none);

    SatinConfig strict;
    strict.corner_mode = SatinCornerMode::Miter;
    strict.corner_angle_deg = 120.0; // le coin de 90 degres n'en est plus un
    CHECK(finish_satin_stations(stations, strict).satin == base.satin);

    SatinConfig sensitive;
    sensitive.corner_mode = SatinCornerMode::Miter;
    sensitive.corner_angle_deg = 45.0;
    CHECK(finish_satin_stations(stations, sensitive).satin.size() == 104);
}

TEST_CASE("satin coins vifs : une colonne droite n'est pas modifiee") {
    const auto stations = straight_stations(1'000);
    SatinConfig none;
    const auto base = finish_satin_stations(stations, none);
    for (const auto mode :
         {SatinCornerMode::Miter, SatinCornerMode::Overlap, SatinCornerMode::Cut}) {
        SatinConfig cfg;
        cfg.corner_mode = mode;
        const auto r = finish_satin_stations(stations, cfg);
        CHECK(r.satin == base.satin);
        CHECK(r.jump_before.empty());
    }
}

TEST_CASE("satin bord irregulier : defaut inchange, effet, determinisme et borne de largeur") {
    const auto stations = straight_stations(1'000);
    SatinConfig none;
    const auto base = finish_satin_stations(stations, none);

    SatinConfig explicitNone;
    explicitNone.jagged = SatinJaggedMode::None;
    explicitNone.jagged_amplitude = Micrometers{4'000};
    CHECK(finish_satin_stations(stations, explicitNone).satin == base.satin);

    SatinConfig a;
    a.jagged = SatinJaggedMode::SideA;
    a.jagged_amplitude = Micrometers{600};
    const auto ra = finish_satin_stations(stations, a);
    REQUIRE(ra.satin.size() == base.satin.size());
    CHECK(ra.satin != base.satin);
    // Octet pour octet, et la graine change le motif.
    CHECK(finish_satin_stations(stations, a).satin == ra.satin);
    SatinConfig a2 = a;
    a2.jagged_seed = 7;
    CHECK(finish_satin_stations(stations, a2).satin != ra.satin);

    // Seul le cote A bouge : les points du cote B sont ceux de la colonne de base.
    std::size_t moved = 0;
    for (std::size_t i = 0; i < ra.satin.size(); ++i) {
        const bool sideB = base.satin[i].y.value < 0;
        if (sideB) {
            CHECK(ra.satin[i] == base.satin[i]);
        } else if (ra.satin[i] != base.satin[i]) {
            ++moved;
            CHECK(ra.satin[i].y.value <= 1'000);
            CHECK(ra.satin[i].y.value >= 1'000 - 600 - 1);
        }
    }
    CHECK(moved > 0);

    // Amplitude enorme sur une colonne etroite (0,8 mm) : jamais moins de 0,4 mm de large.
    const auto narrow = straight_stations(400);
    SatinConfig both;
    both.jagged = SatinJaggedMode::Both;
    both.jagged_amplitude = Micrometers{6'000};
    const auto rn = finish_satin_stations(narrow, both);
    REQUIRE(rn.satin.size() >= 2);
    for (std::size_t i = 0; i + 1 < rn.satin.size(); i += 2) {
        const double dx = static_cast<double>(rn.satin[i].x.value - rn.satin[i + 1].x.value);
        const double dy = static_cast<double>(rn.satin[i].y.value - rn.satin[i + 1].y.value);
        CHECK(std::sqrt(dx * dx + dy * dy) >= 399.0);
    }
}

TEST_CASE("satin bevel: both rails progress to exact terminal rung without a fan", "[satin]") {
    const auto a = open_path({{0, 0}, {8000, 0}});
    const auto b = open_path({{0, 2000}, {12000, 2000}});
    const std::vector<SatinRungSeg> rungs{rung(0, 0, 0, 2000), rung(8000, 0, 12000, 2000)};
    const auto stations = satin_stations(a, b, rungs, Micrometers{400});
    REQUIRE(stations.size() == 31);
    CHECK(stations.front().a == v(0, 0));
    CHECK(stations.back().a == v(8000, 0));
    CHECK(stations.back().b == v(12000, 2000));
    CHECK(stations.back().anchor);
    for (std::size_t i = 1; i < stations.size(); ++i) {
        CHECK(stations[i].a.x.value - stations[i - 1].a.x.value >= 100);
        CHECK(stations[i].b.x.value - stations[i - 1].b.x.value == 400);
    }
    SatinConfig cfg;
    cfg.density = Micrometers{400};
    const auto legacy = fill_satin(a, b, cfg);
    REQUIRE(legacy.satin.size() == 62);
    const auto generated = default_rungs(a, b, Micrometers{400});
    REQUIRE(generated.size() == stations.size());
    CHECK(generated.back().first == v(8000, 0));
    CHECK(generated.back().second == v(12000, 2000));
    const auto repeat = satin_stations(a, b, rungs, Micrometers{400});
    REQUIRE(repeat.size() == stations.size());
    for (std::size_t i = 0; i < repeat.size(); ++i) {
        CHECK(repeat[i].a == stations[i].a);
        CHECK(repeat[i].b == stations[i].b);
    }
}

TEST_CASE("satin: an isolated sweep crossing remains a sewn pass", "[satin]") {
    const std::vector<SatinStation> stations{{v(0, 0), v(1000, 0), false, false}};
    SatinConfig cfg;
    cfg.underlay_zigzag = true;
    const auto result = finish_satin_stations(stations, cfg);
    REQUIRE(result.satin.size() == 2);
    CHECK(result.satin.front() == v(0, 0));
    CHECK(result.satin.back() == v(1000, 0));
    CHECK(result.underlays.empty());
}

TEST_CASE("satin: sweep finishing never erases a sampled row", "[satin]") {
    std::vector<SatinStation> stations;
    for (int i = 0; i < 10; ++i) {
        stations.push_back({v(i * 50, 0), v(i * 400, 2000), false, false});
    }
    SatinConfig cfg;
    cfg.preserve_sweep_rows = true;
    cfg.auto_spacing = true;
    cfg.corner_mode = SatinCornerMode::Overlap;
    cfg.short_stitch = ShortStitchMode::RemoveAndRedistribute;
    cfg.track_stations = true;
    const auto result = finish_satin_stations(stations, cfg);
    REQUIRE(result.station_ends.size() == stations.size());
    for (std::size_t i = 0; i < stations.size(); ++i) {
        CHECK(result.satin[result.station_ends[i] - 1] == stations[i].b);
    }
}

TEST_CASE("satin: a hand-drawn column is never lifted at a rounded end", "[stitch][satin]") {
    // Jambage de 4 mm de large qui se referme en pointe arrondie : deux rails convergents.
    const auto rail = [](std::vector<std::pair<int, int>> points) {
        geometry::Path path;
        path.closed = false;
        for (const auto& [x, y] : points) {
            path.nodes.push_back({Vec2um{Micrometers{x}, Micrometers{y}},
                                  geometry::NodeType::Corner, std::nullopt, std::nullopt});
        }
        return path;
    };
    const auto a = rail({{0, 0}, {0, 6'000}, {500, 8'000}, {1'700, 9'000}});
    const auto b = rail({{4'000, 0}, {4'000, 6'000}, {3'500, 8'000}, {2'300, 9'000}});
    const std::vector<SatinRungSeg> rungs = {{a.nodes[0].pos, b.nodes[0].pos},
                                             {a.nodes[1].pos, b.nodes[1].pos},
                                             {a.nodes[3].pos, b.nodes[3].pos}};
    SatinConfig config;
    const auto guarded = fill_satin_columns(a, b, rungs, config);
    CHECK_FALSE(guarded.jump_before.empty());
    config.continuous = true;
    const auto whole = fill_satin_columns(a, b, rungs, config);
    CHECK(whole.jump_before.empty());
    CHECK(whole.satin.size() > guarded.satin.size());
}
