// SPDX-License-Identifier: Apache-2.0
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>

#include "openstitch/auto_satin/graph_cleanup.hpp"
#include "openstitch/auto_satin/medial_axis_satin.hpp"
#include "openstitch/auto_satin/satin_strategy.hpp"
#include "openstitch/auto_satin/shapes.hpp"
#include "openstitch/auto_satin/skeleton_satin.hpp"

using namespace openstitch;
using namespace openstitch::auto_satin;

namespace {

Vec2um um(double x, double y) {
    return Vec2um{Micrometers{static_cast<std::int32_t>(std::lround(x))},
                  Micrometers{static_cast<std::int32_t>(std::lround(y))}};
}

// Jonction J (rayon rJ) a l'origine, trois branches terminales :
//   0 : longue (axe +x), 1 : longue (axe -x), 2 : rameau de (longueur, rayon) donnes.
SkeletonGraph make_tee(double rJ, double hairLength, double hairRadius) {
    SkeletonGraph g;
    const auto node = [&](double x, double y, double r, SkeletonNodeType t) {
        SkeletonNode n;
        n.id = static_cast<std::uint32_t>(g.nodes.size());
        n.position = um(x, y);
        n.type = t;
        n.local_radius_um = r;
        g.nodes.push_back(n);
        return n.id;
    };
    const auto edge = [&](std::uint32_t a, std::uint32_t b, double rA, double rB) {
        SkeletonEdge e;
        e.id = static_cast<std::uint32_t>(g.edges.size());
        e.from = a;
        e.to = b;
        e.centerline = {g.nodes[a].position, g.nodes[b].position};
        e.length_um = length_um(g.nodes[b].position - g.nodes[a].position);
        e.local_radii_um = {rA, rB};
        g.edges.push_back(e);
    };
    const auto j = node(0, 0, rJ, SkeletonNodeType::Junction);
    const auto a = node(20'000, 0, rJ, SkeletonNodeType::Endpoint);
    const auto b = node(-20'000, 0, rJ, SkeletonNodeType::Endpoint);
    const auto c = node(0, hairLength, hairRadius, SkeletonNodeType::Endpoint);
    edge(j, a, rJ, rJ);
    edge(j, b, rJ, rJ);
    edge(j, c, rJ, hairRadius);
    return g;
}

GraphCleanupParameters only_bounded(double abs_um, double ratio) {
    GraphCleanupParameters p;
    p.minimum_branch_length = Micrometers{0}; // coupe l'ancienne regle
    p.minimum_length_to_radius_ratio = 0.0;
    p.max_protrusion = Micrometers{static_cast<std::int32_t>(abs_um)};
    p.max_protrusion_to_radius = ratio;
    return p;
}

} // namespace

TEST_CASE("elagage borne : desactive par defaut, graphe inchange") {
    const SkeletonGraph g = make_tee(1'000, 300, 200);
    GraphCleanupParameters p;
    p.minimum_branch_length = Micrometers{0};
    p.minimum_length_to_radius_ratio = 0.0;
    const auto out = prune_graph(g, p);
    CHECK(out.graph.edges.size() == 3);
    CHECK(out.removed.empty());
}

TEST_CASE("elagage borne : un rameau qui ne depasse pas le disque de la jonction disparait") {
    // L + rE - rJ = 300 + 200 - 1000 < 0 : le rameau est dans le disque de la jonction.
    const auto out = prune_graph(make_tee(1'000, 300, 200), only_bounded(100, 0.0));
    CHECK(out.graph.edges.size() == 2);
    // La branche, puis le diagnostic habituel du noeud devenu orphelin.
    REQUIRE(out.removed.size() == 2);
    CHECK(out.removed[0].reason.rfind("branche terminale", 0) == 0);
    // La jonction redevient une continuation (degre 2).
    std::size_t junctions = 0;
    for (const auto& n : out.graph.nodes) {
        junctions += n.type == SkeletonNodeType::Junction ? 1U : 0U;
    }
    CHECK(junctions == 0);
}

TEST_CASE("elagage borne : un rameau qui porte un vrai detail est garde, meme court") {
    // Court (1,2 mm) mais epais et saillant : h = 1200 + 800 - 1000 = 1000 µm.
    // L'ancienne regle (longueur < 1,5 mm) l'aurait retire.
    GraphCleanupParameters legacy;
    const auto g = make_tee(1'000, 1'200, 800);
    CHECK(prune_graph(g, legacy).graph.edges.size() == 2);
    const auto kept = prune_graph(g, only_bounded(300, 0.1));
    CHECK(kept.graph.edges.size() == 3);
    CHECK(kept.removed.empty());
}

TEST_CASE("elagage borne : le seuil est monotone, la saillie decide") {
    // Rameau de saillie h = 600 : retire des que le seuil absolu atteint 600.
    const SkeletonGraph g = make_tee(1'000, 1'400, 200); // h = 1400 + 200 - 1000 = 600
    CHECK(prune_graph(g, only_bounded(599, 0.0)).graph.edges.size() == 3);
    CHECK(prune_graph(g, only_bounded(600, 0.0)).graph.edges.size() == 2);
    // Seuil relatif : 0,6 * rJ = 600.
    CHECK(prune_graph(g, only_bounded(0, 0.59)).graph.edges.size() == 3);
    CHECK(prune_graph(g, only_bounded(0, 0.60)).graph.edges.size() == 2);
}

TEST_CASE("elagage du moteur : un bout de trait court mais saillant n'est pas retire par la "
          "longueur") {
    // Reglages reels du moteur : la regle de longueur (1,5 mm) tourne AVANT l'elagage borne.
    // Rameau de 1,2 mm, saillie h = 1200 + 800 - 1000 = 1000 µm : un vrai bout de trait (fut
    // du t au-dessus de la barre). Avant le correctif, la longueur le retirait et le moteur
    // couvrait la jonction par un eventail de cordes qui debordent (lettrage, 2026-12-01).
    const GraphCleanupParameters cleanup = SkeletonSatinParameters{}.analysis.cleanup;
    const auto out = prune_graph(make_tee(1'000, 1'200, 800), cleanup);
    CHECK(out.graph.edges.size() == 3);
    CHECK(out.removed.empty());
}

TEST_CASE("elagage du moteur : un rameau de coin droit ou obtus reste retire") {
    const GraphCleanupParameters cleanup = SkeletonSatinParameters{}.analysis.cleanup;
    // Un coin droit depasse du disque de la jonction d'au plus (sqrt2 - 1) rJ = 414 µm.
    // h = 1100 + 300 - 1000 = 400 : rameau de coin, retire comme avant.
    CHECK(prune_graph(make_tee(1'000, 1'100, 300), cleanup).graph.edges.size() == 2);
    // h = 430, au-dela de la borne du coin droit, mais le rayon chute de 0,62 par µm (coin
    // d'environ 76 degres) : c'est encore un rayon vers un coin, pas un bras. Garde avant
    // corner_ray_slope, il faisait devier l'axe d'une croix inclinee vers ses coins.
    CHECK(prune_graph(make_tee(1'000, 1'130, 300), cleanup).graph.edges.size() == 2);
    // Chute de 0,43 par µm : pointe effilee, donc une branche ; gardee.
    CHECK(prune_graph(make_tee(1'000, 1'400, 400), cleanup).graph.edges.size() == 3);
    // Reglages historiques (sans elagage borne) : comportement inchange.
    CHECK(prune_graph(make_tee(1'000, 1'200, 800), GraphCleanupParameters{}).graph.edges.size() ==
          2);
}

TEST_CASE("satin du moteur : le t de Vera Bold garde fut et bras, sans eventail a la jonction") {
    // Contour du glyphe « t » de VeraBd.ttf a 10 mm de capitale (lettrage), en µm, Y vers le haut.
    static constexpr double kT[][2] = {
        {6035, 0},    {6035, 1715}, {4802, 1715}, {4437, 1735}, {4162, 1795}, {3979, 1896},
        {3863, 2058}, {3794, 2294}, {3771, 2605}, {3771, 5787}, {6242, 5787}, {6242, 7502},
        {3771, 7502}, {3771, 9632}, {1373, 9632}, {1373, 7502}, {181, 7502},  {181, 5787},
        {1373, 5787}, {1373, 2605}, {1397, 2070}, {1467, 1601}, {1585, 1198}, {1750, 861},
        {1962, 589},  {2234, 377},  {2571, 212},  {2974, 94},   {3444, 24},   {3979, 0}};
    geometry::PathSet t;
    t.outer.closed = true;
    for (const auto& p : kT) {
        t.outer.nodes.push_back(
            {um(p[0], p[1]), geometry::NodeType::Corner, std::nullopt, std::nullopt});
    }
    SkeletonSatinParameters params;
    params.measure_coverage = true;
    const auto r = generate_skeleton_satin(t, params);
    REQUIRE(r.has_value());
    // Fut haut, bras gauche, bras droit, fut et crochet : quatre colonnes (une seule avant le
    // correctif, avec 6 cordes d'eventail et 95,8 % de couverture estimee).
    CHECK(r->columns.size() == 4);
    CHECK(r->diagnostics.fan_chords <= 1);
    CHECK(r->diagnostics.coverage_ratio > 0.98);

    // Axe médian vectoriel : la jonction y est dédoublée (deux nœuds de degré 3 reliés par une
    // arête courte) ; le fût et le bras gauche doivent rester des colonnes quand même.
    const auto m = generate_satin(SatinStrategy::MedialAxis, t, params);
    REQUIRE(m.has_value());
    CAPTURE(m->columns.size(), m->diagnostics.fan_chords, m->diagnostics.coverage_ratio);
    CHECK(m->columns.size() >= 4);
    CHECK(m->diagnostics.fan_chords <= 1);
    CHECK(m->diagnostics.coverage_ratio > 0.98);
}

TEST_CASE("compress_continuations : une branche decoupee en morceaux redevient une arete") {
    // Jonction J (0,0) ; branche a droite en deux morceaux via la continuation C (1000,0) ;
    // deux branches directes vers le haut et le bas.
    SkeletonGraph g;
    const auto node = [&](double x, double y, double r) {
        SkeletonNode n;
        n.id = static_cast<std::uint32_t>(g.nodes.size());
        n.position = um(x, y);
        n.local_radius_um = r;
        g.nodes.push_back(n);
        return n.id;
    };
    const auto edge = [&](std::uint32_t a, std::uint32_t b) {
        SkeletonEdge e;
        e.id = static_cast<std::uint32_t>(g.edges.size());
        e.from = a;
        e.to = b;
        e.centerline = {g.nodes[a].position, g.nodes[b].position};
        e.local_radii_um = {g.nodes[a].local_radius_um, g.nodes[b].local_radius_um};
        e.length_um = length_um(g.nodes[b].position - g.nodes[a].position);
        g.edges.push_back(e);
    };
    const auto j = node(0, 0, 800);
    const auto c = node(1'000, 0, 700);
    const auto r = node(2'500, 0, 600);
    const auto up = node(0, 5'000, 800);
    const auto down = node(0, -5'000, 800);
    edge(c, j); // morceau orienté vers la jonction : doit être retourné
    edge(c, r);
    edge(j, up);
    edge(j, down);
    const SkeletonGraph out = compress_continuations(g);
    CHECK(out.nodes.size() == 4);
    REQUIRE(out.edges.size() == 3);
    const auto it = std::find_if(out.edges.begin(), out.edges.end(),
                                 [](const SkeletonEdge& e) { return e.length_um > 2'000.0; });
    REQUIRE(it != out.edges.end());
    CHECK(it->length_um == 2'500.0);
    REQUIRE(it->centerline.size() == 3); // J, C, R : le point partagé n'est pas doublé
    CHECK(it->centerline.front() == g.nodes[j].position);
    CHECK(it->centerline.back() == g.nodes[r].position);
    CHECK(it->local_radii_um == std::vector<double>{800, 700, 600});
    // Déterministe.
    const SkeletonGraph again = compress_continuations(g);
    REQUIRE(again.edges.size() == out.edges.size());
    for (std::size_t i = 0; i < out.edges.size(); ++i) {
        CHECK(again.edges[i].centerline == out.edges[i].centerline);
    }
}

TEST_CASE("elagage borne : borne de Hausdorff verifiee sur les disques de la branche") {
    // Pour tout point c de la branche (s = abscisse, r(s) rayon) : le disque
    // (c, r) reste dans le disque de la jonction agrandi de h.
    const double rJ = 1'000.0;
    const double L = 1'400.0;
    const double rE = 200.0;
    const double h = L + rE - rJ;
    for (int i = 0; i <= 20; ++i) {
        const double s = L * i / 20.0;
        const double r = rJ + (rE - rJ) * i / 20.0; // rayon qui decroit lineairement
        REQUIRE(r >= rJ - s);                       // 1-lipschitz
        CHECK(s + r <= rJ + h + 1e-9);
    }
}

TEST_CASE("elagage borne : ne supprime jamais tout le graphe, deterministe") {
    SkeletonGraph g = make_tee(5'000, 100, 100);
    const auto p = only_bounded(100'000, 1.0);
    const auto a = prune_graph(g, p);
    const auto b = prune_graph(g, p);
    CHECK(a.graph.edges.size() >= 1);
    CHECK(a.graph.edges.size() == b.graph.edges.size());
    CHECK(a.removed.size() == b.removed.size());
}

TEST_CASE("elagage borne : contour propre inchange, defaut du moteur = analyse stable") {
    const SkeletonSatinParameters params;
    CHECK(params.analysis.cleanup.max_protrusion.value == 400);
    CHECK(params.analysis.cleanup.max_protrusion_to_radius == 0.15);
    // AutoSatinParameters seul reste a l'ancien comportement.
    CHECK(AutoSatinParameters{}.cleanup.max_protrusion.value == 0);
}

namespace {

// Densifie un contour (un point tous les `step` µm) puis le bruite de ±amp
// (generateur congruentiel entier : reproductible partout).
geometry::PathSet noisy(const geometry::PathSet& in, double step, double amp) {
    std::uint32_t s = 7;
    const auto rnd = [&] {
        s = s * 1664525U + 1013904223U;
        return (static_cast<double>(s >> 8) / 16777216.0) * 2.0 - 1.0;
    };
    const auto dens = [&](const geometry::Path& p) {
        geometry::Path o;
        o.closed = true;
        for (std::size_t i = 0; i < p.nodes.size(); ++i) {
            const Vec2um a = p.nodes[i].pos;
            const Vec2um b = p.nodes[(i + 1) % p.nodes.size()].pos;
            const int n = std::max(1, static_cast<int>(length_um(b - a) / step));
            for (int k = 0; k < n; ++k) {
                const double t = static_cast<double>(k) / n;
                o.nodes.push_back({um(a.x.value + (b.x.value - a.x.value) * t + rnd() * amp,
                                      a.y.value + (b.y.value - a.y.value) * t + rnd() * amp),
                                   geometry::NodeType::Corner, std::nullopt, std::nullopt});
            }
        }
        return o;
    };
    geometry::PathSet out;
    out.outer = dens(in.outer);
    for (const auto& h : in.holes) {
        out.holes.push_back(dens(h));
    }
    return out;
}

} // namespace

TEST_CASE(
    "elagage borne : contour bruite -> moins de colonnes parasites qu'avec l'ancienne regle") {
    std::size_t legacyTotal = 0;
    std::size_t stableTotal = 0;
    for (const char* name : {"capsule", "cross", "h", "comb", "E"}) {
        const auto clean = make_shape(name);
        REQUIRE(clean.has_value());
        const geometry::PathSet region = noisy(*clean, 400.0, 200.0);

        SkeletonSatinParameters legacy;
        legacy.analysis = AutoSatinParameters{}; // ancien comportement
        const SkeletonSatinParameters stable;    // defaut du moteur
        const auto a = generate_skeleton_satin(region, legacy);
        const auto b = generate_skeleton_satin(region, stable);
        REQUIRE(a.has_value());
        REQUIRE(b.has_value());
        INFO(name);
        CHECK(b->columns.size() <= a->columns.size());
        legacyTotal += a->columns.size();
        stableTotal += b->columns.size();
    }
    CHECK(stableTotal < legacyTotal);
}

TEST_CASE("fusion des jonctions : arete courte contractee, arete longue gardee") {
    // Deux jonctions de rayon 1000 separees de `gap`, deux branches chacune.
    const auto twin = [](double gap) {
        SkeletonGraph g = make_tee(1'000, 20'000, 1'000);
        SkeletonNode k = g.nodes[0];
        k.id = 4;
        k.position = um(gap, 0);
        SkeletonNode tip = g.nodes[3];
        tip.id = 5;
        tip.position = um(gap, -20'000);
        g.nodes.push_back(k);
        g.nodes.push_back(tip);
        g.edges[0].from = 4; // la branche +x part de la seconde jonction
        g.edges[0].centerline = {um(gap, 0), um(20'000, 0)};
        SkeletonEdge link = g.edges[0];
        link.id = 3;
        link.from = 0;
        link.to = 4;
        link.centerline = {um(0, 0), um(gap, 0)};
        link.length_um = gap;
        SkeletonEdge down = link;
        down.id = 4;
        down.from = 4;
        down.to = 5;
        down.centerline = {um(gap, 0), um(gap, -20'000)};
        down.length_um = 20'000;
        g.edges.push_back(link);
        g.edges.push_back(down);
        return g;
    };
    const auto merged = merge_close_junctions(twin(400));
    CHECK(merged.edges.size() == 4);
    CHECK(merged.nodes.size() == 5);
    for (const auto& e : merged.edges) {
        // Toutes les branches partent du milieu de l'arete contractee, listes synchrones.
        CHECK((e.centerline.front() == um(200, 0) || e.centerline.back() == um(200, 0)));
        CHECK(e.centerline.size() == e.local_radii_um.size());
    }
    CHECK(merge_close_junctions(twin(600)).edges.size() == 5); // > 0,5 r : deux jonctions
}

TEST_CASE("trous d'epingle : comptes dans les diagnostics") {
    const auto square = [](double x0, double y0, double x1, double y1) {
        geometry::Path p;
        p.closed = true;
        for (const auto& q : {um(x0, y0), um(x1, y0), um(x1, y1), um(x0, y1)}) {
            p.nodes.push_back({q, geometry::NodeType::Corner, std::nullopt, std::nullopt});
        }
        return p;
    };
    geometry::PathSet r;
    r.outer = square(0, 0, 30'000, 4'000);
    r.holes.push_back(square(14'900, 1'900, 15'100, 2'100));
    const auto a = generate_skeleton_satin(r, {});
    const auto b = generate_satin(SatinStrategy::MedialAxis, r, {});
    REQUIRE(a.has_value());
    REQUIRE(b.has_value());
    CHECK(a->diagnostics.ignored_pinholes == 1);
    CHECK(b->diagnostics.ignored_pinholes == 1);
}