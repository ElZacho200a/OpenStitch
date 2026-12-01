// SPDX-License-Identifier: Apache-2.0
// Coins vifs (HP-ENG-005) sur l'auto-satin du lettrage : onglet et chevauchement ne doivent ni
// faire sortir les fils de la lettre ni vider ses arrondis (défaut constaté le 2026-12-01 sur
// « ntrh » en Vera Bold, 10 mm).
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <variant>

#include "openstitch/geometry/polyline.hpp"
#include "openstitch/stitch_generation/overrides.hpp"
#include "test_support.hpp"

using namespace lettering_test;

namespace {

// Distance (µm) dont un point sort de la région (0 s'il est dedans) : pair-impair sur tous les
// anneaux aplatis, distance au bord la plus proche sinon.
double outside_distance(const std::vector<geometry::PathSet>& sets, double px, double py) {
    bool inside = false;
    double best = 1e300;
    const auto ring = [&](const geometry::Path& path) {
        const auto& n = path.nodes;
        for (std::size_t i = 0, j = n.size() - 1; i < n.size(); j = i++) {
            const double xi = n[i].pos.x.value, yi = n[i].pos.y.value;
            const double xj = n[j].pos.x.value, yj = n[j].pos.y.value;
            if ((yi > py) != (yj > py) && px < (xj - xi) * (py - yi) / (yj - yi) + xi) {
                inside = !inside;
            }
            const double dx = xj - xi, dy = yj - yi;
            const double l2 = dx * dx + dy * dy;
            const double t =
                l2 > 0.0 ? std::clamp(((px - xi) * dx + (py - yi) * dy) / l2, 0.0, 1.0) : 0.0;
            best = std::min(best, std::hypot(px - (xi + t * dx), py - (yi + t * dy)));
        }
    };
    for (const auto& s : sets) {
        ring(s.outer);
        for (const auto& h : s.holes) {
            ring(h);
        }
    }
    return inside ? 0.0 : best;
}

struct Measure {
    double excursion{0.0}; // plus grande sortie de la lettre (µm) d'un segment cousu du dessus
    int top{0};            // points du dessus
};

// Mesure, objet par objet, les segments continus du dessus (sauts exclus) échantillonnés tous les
// 50 µm contre la région de la lettre.
Measure measure(const stitch::StitchSequence& seq, const document::Project& project,
                ObjectId object) {
    const document::EmbroideryObject* emb = nullptr;
    for (const auto& e : project.embroidery_objects) {
        if (e.id == object) {
            emb = &e;
        }
    }
    REQUIRE(emb != nullptr);
    std::vector<geometry::PathSet> flat;
    for (const auto& v : project.vector_objects) {
        if (v.id == emb->source_vector) {
            for (const auto& s : v.paths) {
                flat.push_back(geometry::flatten_to_polygon(s, Micrometers{20}));
            }
        }
    }
    REQUIRE_FALSE(flat.empty());
    Measure m;
    for (std::size_t i = 1; i < seq.commands.size(); ++i) {
        const auto& p = seq.commands[i - 1];
        const auto& c = seq.commands[i];
        if (c.source != object || c.type != stitch::CommandType::Stitch ||
            c.pass != stitch::StitchPass::TopStitch) {
            continue;
        }
        ++m.top;
        if (p.source != object || p.type != stitch::CommandType::Stitch) {
            continue;
        }
        const double dx = c.pos.x.value - p.pos.x.value;
        const double dy = c.pos.y.value - p.pos.y.value;
        const int steps = std::max(1, static_cast<int>(std::hypot(dx, dy) / 50.0));
        for (int s = 0; s <= steps; ++s) {
            const double t = static_cast<double>(s) / steps;
            m.excursion = std::max(m.excursion, outside_distance(flat, p.pos.x.value + t * dx,
                                                                 p.pos.y.value + t * dy));
        }
    }
    return m;
}

} // namespace

TEST_CASE("text auto-satin corners: miter and overlap keep threads inside the letters") {
    IdGenerator<ObjectId> ids;
    ids.reset(1);
    const auto t = make_text("ntrh", 10'000);
    lettering::BuildOptions options;
    auto built = lettering::build_text_objects(vera_bold(), t, ids, options);
    REQUIRE(built.has_value());
    document::Project base;
    base.text_objects.push_back(t);
    base.vector_objects = built->vectors;
    base.embroidery_objects = built->embroideries;

    const auto seqNone = stitch_generation::effective_sequence(base);
    REQUIRE(seqNone.has_value());
    for (const auto mode : {document::SatinCorner::Miter, document::SatinCorner::Overlap}) {
        document::Project project = base;
        int satins = 0;
        for (auto& e : project.embroidery_objects) {
            if (auto* p = std::get_if<document::AutoSatinParams>(&e.params)) {
                p->corner_mode = mode;
                ++satins;
            }
        }
        REQUIRE(satins == 4);
        const auto seq = stitch_generation::effective_sequence(project);
        REQUIRE(seq.has_value());
        for (const auto& e : project.embroidery_objects) {
            const Measure before = measure(*seqNone, base, e.id);
            const Measure after = measure(*seq, project, e.id);
            INFO("object " << e.id.value << " mode " << static_cast<int>(mode) << " excursion "
                           << before.excursion << " -> " << after.excursion << " top " << before.top
                           << " -> " << after.top);
            // Pas plus hors de la lettre que sans coins (tolérance : compensation de tirage).
            CHECK(after.excursion <= before.excursion + 100.0);
            // Les coins retirent quelques fils d'éventail, jamais un pan de la lettre (avant le
            // correctif, le « t » perdait 46 % de ses points : 81 -> 44 en onglet).
            CHECK(after.top * 5 >= before.top * 4);
        }
    }
}
