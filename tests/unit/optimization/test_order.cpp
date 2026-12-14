// SPDX-License-Identifier: Apache-2.0
#include <catch2/catch_test_macros.hpp>

#include "openstitch/optimization/order.hpp"

using namespace openstitch;
using namespace openstitch::optimization;

namespace {

OrderItem item(std::uint64_t id, std::array<std::uint8_t, 3> rgb, std::int32_t x, std::int32_t y,
               bool locked = false) {
    return OrderItem{ObjectId{id}, rgb, Vec2um{Micrometers{x}, Micrometers{y}}, locked};
}

std::vector<std::uint64_t> ids(const std::vector<ObjectId>& v) {
    std::vector<std::uint64_t> out;
    for (const auto& id : v) {
        out.push_back(id.value);
    }
    return out;
}

const std::array<std::uint8_t, 3> red{200, 0, 0};
const std::array<std::uint8_t, 3> blue{0, 0, 200};

} // namespace

TEST_CASE("cout : deplacements et changements de couleur") {
    // rouge(0,0) bleu(3,0) rouge(6,0) : 2 changements, 6 mm de trajet.
    const std::vector<OrderItem> items = {item(1, red, 0, 0), item(2, blue, 3'000, 0),
                                          item(3, red, 6'000, 0)};
    const auto cost = compute_cost(items);
    CHECK(cost.travel_um == 6'000.0);
    CHECK(cost.color_changes == 2);
}

TEST_CASE("ByColor : regroupe les couleurs, reduit les changements") {
    const std::vector<OrderItem> items = {item(1, red, 0, 0), item(2, blue, 1'000, 0),
                                          item(3, red, 2'000, 0), item(4, blue, 3'000, 0)};
    const auto order = optimize_order(items, OrderStrategy::ByColor);
    CHECK(ids(order) == std::vector<std::uint64_t>{1, 3, 2, 4}); // rouges puis bleus
}

TEST_CASE("ByProximity : plus proche voisin") {
    // Points en desordre ; proximite depuis le premier.
    const std::vector<OrderItem> items = {item(1, red, 0, 0), item(2, red, 10'000, 0),
                                          item(3, red, 1'000, 0), item(4, red, 9'000, 0)};
    const auto order = optimize_order(items, OrderStrategy::ByProximity);
    // 0 -> 1000(id3) -> 9000(id4) -> 10000(id2)
    CHECK(ids(order) == std::vector<std::uint64_t>{1, 3, 4, 2});
}

TEST_CASE("optimisation ameliore (ou egale) le cout") {
    const std::vector<OrderItem> items = {item(1, red, 0, 0), item(2, blue, 1'000, 0),
                                          item(3, red, 2'000, 0), item(4, blue, 3'000, 0)};
    const double before = compute_cost(items).score();

    std::vector<OrderItem> reordered;
    const auto order = optimize_order(items, OrderStrategy::ColorThenProximity);
    for (const auto& id : order) {
        for (const auto& it : items) {
            if (it.id == id) {
                reordered.push_back(it);
            }
        }
    }
    CHECK(compute_cost(reordered).score() <= before);
}

TEST_CASE("objets verrouilles gardent leur position") {
    // id2 verrouille en position 1 : il ne bouge pas.
    const std::vector<OrderItem> items = {item(1, blue, 0, 0), item(2, red, 1'000, 0, true),
                                          item(3, blue, 2'000, 0)};
    const auto order = optimize_order(items, OrderStrategy::ByColor);
    CHECK(order[1].value == 2); // le verrou reste en 2e position
}

TEST_CASE("strategie Document ne change rien") {
    const std::vector<OrderItem> items = {item(3, red, 0, 0), item(1, blue, 1'000, 0),
                                          item(2, red, 2'000, 0)};
    CHECK(ids(optimize_order(items, OrderStrategy::Document)) ==
          std::vector<std::uint64_t>{3, 1, 2});
}

TEST_CASE("deterministe") {
    const std::vector<OrderItem> items = {item(1, red, 0, 0), item(2, blue, 5'000, 3'000),
                                          item(3, red, 2'000, 8'000)};
    CHECK(ids(optimize_order(items, OrderStrategy::ColorThenProximity)) ==
          ids(optimize_order(items, OrderStrategy::ColorThenProximity)));
}

// Lot C (audit marine) : pour qu'un remplissage qui déborde sur ses voisins
// reste propre, les grandes régions « de fond » (mer, ciel) sont cousues
// AVANT les petites régions posées dessus.
TEST_CASE("LayeredColorThenProximity : couleurs des grandes regions d'abord") {
    auto sea = item(1, blue, 0, 0);
    sea.area_mm2 = 5'000.0;
    auto boat = item(2, red, 1'000, 0);
    boat.area_mm2 = 300.0;
    auto bird = item(3, red, 50'000, 0);
    bird.area_mm2 = 20.0;
    // Ordre document : rouge d'abord (première apparition) -- la stratégie
    // par couleur simple coudrait le bateau AVANT la mer qu'il chevauche.
    const std::vector<OrderItem> items = {boat, bird, sea};
    CHECK(ids(optimize_order(items, OrderStrategy::ColorThenProximity)) ==
          std::vector<std::uint64_t>{2, 3, 1});
    const auto order = optimize_order(items, OrderStrategy::LayeredColorThenProximity);
    CHECK(ids(order) == std::vector<std::uint64_t>{1, 2, 3});
    CHECK(compute_cost({sea, boat, bird}).color_changes == 1); // regroupement conservé
}

TEST_CASE("LayeredColorThenProximity : a couleur egale, grandes avant petites puis proximite") {
    std::vector<OrderItem> items = {item(1, blue, 0, 0), item(2, blue, 40'000, 0),
                                    item(3, blue, 2'000, 0), item(4, blue, 38'000, 0)};
    items[0].area_mm2 = 10.0;    // petite, près de l'origine
    items[1].area_mm2 = 4'000.0; // grande (fond)
    items[2].area_mm2 = 12.0;
    items[3].area_mm2 = 3'000.0; // grande
    const auto order = optimize_order(items, OrderStrategy::LayeredColorThenProximity);
    // Grandes (>= 25 % de la plus grande du groupe) par aire décroissante,
    // puis les petites par proximité depuis la dernière grande.
    CHECK(ids(order) == std::vector<std::uint64_t>{2, 4, 3, 1});
}

TEST_CASE("LayeredColorThenProximity : les objets verrouilles gardent leur place") {
    std::vector<OrderItem> items = {item(1, red, 0, 0, true), item(2, red, 1'000, 0),
                                    item(3, blue, 2'000, 0)};
    items[0].area_mm2 = 1.0;
    items[1].area_mm2 = 1.0;
    items[2].area_mm2 = 900.0;
    const auto order = optimize_order(items, OrderStrategy::LayeredColorThenProximity);
    CHECK(order.front().value == 1);
    CHECK(ids(order) == std::vector<std::uint64_t>{1, 3, 2});
}

TEST_CASE("extremites : le cout va de la sortie de l'objet au debut du suivant") {
    OrderItem a = item(1, red, 0, 0);
    a.entry = Vec2um{Micrometers{0}, Micrometers{0}};
    a.exit = Vec2um{Micrometers{10'000}, Micrometers{0}};
    OrderItem b = item(2, red, 20'000, 0);
    b.entry = Vec2um{Micrometers{12'000}, Micrometers{0}};
    b.exit = Vec2um{Micrometers{30'000}, Micrometers{0}};
    CHECK(compute_cost({a, b}).travel_um == 2'000.0); // et non 20 mm entre centres
}

TEST_CASE("extremites : un objet reversible est cousu dans le sens le plus proche") {
    OrderItem a = item(1, red, 0, 0);
    a.entry = Vec2um{Micrometers{0}, Micrometers{0}};
    a.exit = Vec2um{Micrometers{10'000}, Micrometers{0}};
    OrderItem b = item(2, red, 20'000, 0);
    b.entry = Vec2um{Micrometers{30'000}, Micrometers{0}};
    b.exit = Vec2um{Micrometers{11'000}, Micrometers{0}};
    b.reversible = true;
    const auto steps = plan_order({a, b}, OrderStrategy::ByProximity);
    REQUIRE(steps.size() == 2);
    CHECK(steps[0].id.value == 1);
    CHECK_FALSE(steps[0].reversed);
    CHECK(steps[1].id.value == 2);
    CHECK(steps[1].reversed);
}

TEST_CASE("extremites : la proximite choisit le voisin par ses extremites, pas son centre") {
    OrderItem a = item(1, red, 0, 0);
    a.exit = Vec2um{Micrometers{10'000}, Micrometers{0}};
    OrderItem near = item(2, red, 50'000, 0); // centre lointain, entree proche
    near.entry = Vec2um{Micrometers{10'500}, Micrometers{0}};
    OrderItem far = item(3, red, 12'000, 0); // centre proche, entree lointaine
    far.entry = Vec2um{Micrometers{40'000}, Micrometers{0}};
    CHECK(ids(optimize_order({a, far, near}, OrderStrategy::ByProximity)) ==
          std::vector<std::uint64_t>{1, 2, 3});
}

TEST_CASE("extremites : sans extremites le plan est celui de optimize_order") {
    const std::vector<OrderItem> items = {item(1, red, 0, 0), item(2, red, 9'000, 0),
                                          item(3, red, 1'000, 0)};
    const auto steps = plan_order(items, OrderStrategy::ByProximity);
    std::vector<ObjectId> planned;
    for (const auto& s : steps) {
        CHECK_FALSE(s.reversed);
        planned.push_back(s.id);
    }
    CHECK(ids(planned) == ids(optimize_order(items, OrderStrategy::ByProximity)));
}

TEST_CASE("contour ferme : depart au sommet le plus proche") {
    const std::vector<Vec2um> ring = {{Micrometers{0}, Micrometers{0}},
                                      {Micrometers{10'000}, Micrometers{0}},
                                      {Micrometers{10'000}, Micrometers{10'000}},
                                      {Micrometers{0}, Micrometers{10'000}}};
    CHECK(nearest_vertex_index(ring, {Micrometers{9'000}, Micrometers{9'500}}) == 2);
    CHECK(nearest_vertex_index({}, {}) == 0);
    // Egalite : le premier sommet gagne.
    CHECK(nearest_vertex_index(ring, {Micrometers{5'000}, Micrometers{0}}) == 0);
}

TEST_CASE("amelioration locale : 2-opt/Or-opt ne degrade jamais et gagne sur un zigzag") {
    // Ordre document en zigzag sur une ligne : 0, 9, 1, 8, 2, 7 (mm), meme couleur.
    const std::vector<OrderItem> items = {item(1, red, 0, 0),     item(2, red, 9'000, 0),
                                          item(3, red, 1'000, 0), item(4, red, 8'000, 0),
                                          item(5, red, 2'000, 0), item(6, red, 7'000, 0)};
    OrderOptions off;
    OrderOptions on;
    on.improve_budget = 5'000;
    const auto plain = optimize_order(items, OrderStrategy::Document, off);
    CHECK(ids(plain) == std::vector<std::uint64_t>{1, 2, 3, 4, 5, 6}); // inchange
    const auto better = optimize_order(items, OrderStrategy::Document, on);
    std::vector<OrderItem> byId;
    for (const auto id : better) {
        for (const auto& it : items) {
            if (it.id == id) {
                byId.push_back(it);
            }
        }
    }
    REQUIRE(byId.size() == items.size());
    CHECK(compute_cost(byId).travel_um < compute_cost(items).travel_um);
}

TEST_CASE("amelioration locale : deterministe, bornee, respecte les verrous") {
    std::vector<OrderItem> items = {item(1, red, 0, 0), item(2, red, 9'000, 0),
                                    item(3, red, 1'000, 0, true), item(4, red, 8'000, 0),
                                    item(5, red, 2'000, 0)};
    OrderOptions on;
    on.improve_budget = 3'000;
    const auto a = optimize_order(items, OrderStrategy::Document, on);
    const auto b = optimize_order(items, OrderStrategy::Document, on);
    CHECK(ids(a) == ids(b));
    CHECK(a[2].value == 3); // l'objet verrouille garde son emplacement

    OrderOptions tiny;
    tiny.improve_budget = 1; // un seul candidat evalue : borne en iterations, pas en temps
    const auto c = optimize_order(items, OrderStrategy::Document, tiny);
    CHECK(c.size() == items.size());
}

TEST_CASE("amelioration locale : retourne un objet reversible quand c'est gagnant") {
    OrderItem a = item(1, red, 0, 0);
    a.entry = Vec2um{Micrometers{0}, Micrometers{0}};
    a.exit = Vec2um{Micrometers{1'000}, Micrometers{0}};
    OrderItem b = item(2, red, 5'000, 0);
    b.entry = Vec2um{Micrometers{10'000}, Micrometers{0}};
    b.exit = Vec2um{Micrometers{2'000}, Micrometers{0}};
    b.reversible = true;
    OrderOptions on;
    on.improve_budget = 100;
    const auto steps = plan_order({a, b}, OrderStrategy::Document, on);
    REQUIRE(steps.size() == 2);
    CHECK(steps[1].reversed); // entree a 2 mm au lieu de 10 mm
}

TEST_CASE("depart et arrivee du design : ByProximity demarre au plus pres du depart") {
    const std::vector<OrderItem> items = {item(1, red, 0, 0), item(2, red, 5'000, 0),
                                          item(3, red, 10'000, 0)};
    OrderOptions o;
    o.start = Vec2um{Micrometers{11'000}, Micrometers{0}};
    const auto order = optimize_order(items, OrderStrategy::ByProximity, o);
    CHECK(order.front().value == 3);
    const auto cost = compute_cost(items, o.start, Vec2um{Micrometers{0}, Micrometers{0}});
    // 11 mm (depart -> 1er) + 5 + 5 (entre objets) + 10 (dernier -> arrivee).
    CHECK(cost.travel_um == 11'000.0 + 10'000.0 + 10'000.0);
}

TEST_CASE("amelioration : ne pas perdre une jonction pour gagner un millimetre") {
    std::vector<OrderItem> items{item(1, red, 0, 0), item(2, red, 3000, 0), item(3, red, 4000, 0)};
    for (auto& it : items)
        it.entry = it.centroid;
    items[0].exit = items[1].entry;
    items[1].exit = item(4, red, 1000, 0).centroid;
    items[2].exit = items[0].entry;
    OrderOptions opt;
    opt.improve_budget = 1;
    CHECK(ids(optimize_order(items, OrderStrategy::Document, opt)) ==
          std::vector<std::uint64_t>{1, 2, 3});
}

TEST_CASE("ordre : le verrou garde son rang dans le calque") {
    std::vector<OrderItem> items{item(1, red, 1000, 0), item(2, blue, 2000, 0, true),
                                 item(3, red, 3000, 0), item(4, blue, 0, 0)};
    items[3].layer = 1;
    OrderOptions opt;
    opt.start = items[3].centroid;
    opt.improve_budget = 100;
    CHECK(ids(optimize_order(items, OrderStrategy::ByProximity, opt)) ==
          std::vector<std::uint64_t>{1, 2, 3, 4});
}

TEST_CASE("ordre : amelioration conserve le fond avant les details") {
    auto base = item(1, red, 20000, 0);
    base.area_mm2 = 1000;
    auto detail = item(2, red, 0, 0);
    detail.area_mm2 = 1;
    OrderOptions opt;
    opt.start = detail.centroid;
    opt.improve_budget = 100;
    CHECK(ids(optimize_order({detail, base}, OrderStrategy::LayeredColorThenProximity, opt)) ==
          std::vector<std::uint64_t>{1, 2});
}
