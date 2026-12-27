// SPDX-License-Identifier: Apache-2.0
// Les handlers sont testés DIRECTEMENT (OpContext construit ici) : aucune dépendance au
// dispatcher `apply_batch`.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <numbers>

#include <algorithm>
#include <cmath>
#include <sstream>
#include <string>
#include <vector>

#include "../../../libs/project_ops/src/op_registry.hpp"
#include "openstitch/commands/transform_ops.hpp"
#include "openstitch/commands/undo_stack.hpp"
#include "openstitch/document/project.hpp"
#include "openstitch/geometry/boolean.hpp"
#include "openstitch/geometry/curve_fit.hpp"
#include "openstitch/geometry/primitives.hpp"
#include "openstitch/project_ops/auto_satin_service.hpp"
#include "openstitch/project_ops/inspect.hpp"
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
        return v;
    }();
    return specs;
}

// Changements de type : hors du catalogue géométrique compté plus bas.
const std::vector<OpSpec>& param_registry() {
    static const std::vector<OpSpec> specs = [] {
        std::vector<OpSpec> v;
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
        for (const auto& spec : param_registry()) {
            if (found == nullptr && spec.name == op) {
                found = &spec;
            }
        }
        INFO("operation : " << op);
        REQUIRE(found != nullptr);
        OpContext ctx{project, stack, args};
        return found->apply(ctx);
    }
};

// Empreinte exacte de l'état géométrique et des types de points du document.
std::string signature(const document::Project& project) {
    std::ostringstream out;
    for (const auto& v : project.vector_objects) {
        out << "V" << v.id.value << ":";
        for (const auto& set : v.paths) {
            out << "[";
            for (const auto& n : set.outer.nodes) {
                out << n.pos.x.value << "," << n.pos.y.value << ";";
            }
            for (const auto& h : set.holes) {
                out << "h";
                for (const auto& n : h.nodes) {
                    out << n.pos.x.value << "," << n.pos.y.value << ";";
                }
            }
            out << "]";
        }
    }
    for (const auto& e : project.embroidery_objects) {
        out << "E" << e.id.value << ":" << e.source_vector.value << ":" << e.params.index() << ":"
            << e.name << ":" << int(e.rgb[0]) << int(e.rgb[1]) << int(e.rgb[2]) << ";";
    }
    return out.str();
}

ObjectId add_rect(Env& env, double cx, double cy, double w, double h,
                  const std::string& type = "tatami") {
    const auto st = env.run("add_shape", json{{"shape", "rect"},
                                              {"width_mm", w},
                                              {"height_mm", h},
                                              {"center_mm", json::array({cx, cy})},
                                              {"stitch_type", type}});
    REQUIRE(st.ok);
    return ObjectId{st.result["id"].get<std::uint64_t>()};
}

commands::BoundsUm bounds_of(const Env& env, ObjectId emb) {
    const auto* e = env.project.findEmbroidery(emb);
    REQUIRE(e != nullptr);
    const auto b = commands::objects_bounds(env.project, {e->source_vector});
    REQUIRE(b.has_value());
    return *b;
}

double mm(Micrometers v) {
    return to_millimeters(v).value;
}

} // namespace

TEST_CASE("geometry_ops catalogue complet et exemples valides", "[project_ops][geometry]") {
    const std::vector<std::string> expected{
        "add_shape",    "duplicate_object", "translate",     "rotate",
        "scale",        "mirror",           "merge",         "split",
        "split_path",   "break_apart",      "remove_holes",  "fill_block_holes",
        "set_geometry", "auto_satin",       "improve_satins"};
    REQUIRE(registry().size() == expected.size());
    for (const auto& name : expected) {
        const OpSpec* found = nullptr;
        for (const auto& s : registry()) {
            if (s.name == name) {
                found = &s;
            }
        }
        REQUIRE(found != nullptr);
        CHECK_FALSE(found->summary.empty());
        const json example = json::parse(found->example); // doit etre du JSON valide
        CHECK(example.at("op") == name);
        for (const auto& arg : found->args) {
            CHECK_FALSE(arg.description.empty());
            CHECK_FALSE(arg.type.empty());
            if (arg.required) {
                CHECK(example.contains(arg.name));
            }
        }
        CHECK(static_cast<bool>(found->apply));
    }
}

TEST_CASE("add_shape cree rectangle ellipse et polygone", "[project_ops][geometry]") {
    Env env;
    const auto r = env.run("add_shape", json{{"shape", "rect"},
                                             {"width_mm", 30.0},
                                             {"height_mm", 10.0},
                                             {"center_mm", json::array({5.0, -2.0})},
                                             {"rgb", "#FF0000"},
                                             {"name", "Bande"}});
    REQUIRE(r.ok);
    CHECK(env.project.vector_objects.size() == 1);
    CHECK(env.project.embroidery_objects.size() == 1);
    const auto& emb = env.project.embroidery_objects[0];
    CHECK(emb.id.value == r.result["id"].get<std::uint64_t>());
    CHECK(emb.source_vector.value == r.result["vector_id"].get<std::uint64_t>());
    CHECK(emb.is_tatami());
    CHECK(emb.rgb[0] == 255);
    CHECK(emb.name == "Bande");
    const auto b = bounds_of(env, emb.id);
    CHECK(mm(b.min.x) == -10.0);
    CHECK(mm(b.max.x) == 20.0);
    CHECK(mm(b.min.y) == -7.0);
    CHECK(mm(b.max.y) == 3.0);

    const auto e = env.run("add_shape", json{{"shape", "ellipse"},
                                             {"width_mm", 8.0},
                                             {"height_mm", 8.0},
                                             {"stitch_type", "running"}});
    REQUIRE(e.ok);
    CHECK(
        env.project.findEmbroidery(ObjectId{e.result["id"].get<std::uint64_t>()})->params.index() ==
        0);

    const auto p = env.run(
        "add_shape", json{{"points_mm", json::array({json::array({0, 0}), json::array({10, 0}),
                                                     json::array({5, 8})})},
                          {"stitch_type", "directional"}});
    REQUIRE(p.ok);
    CHECK(env.project.findEmbroidery(ObjectId{p.result["id"].get<std::uint64_t>()})
              ->is_directional());
    CHECK(env.project.embroidery_objects.size() == 3);
    // Ids strictement croissants et distincts.
    CHECK(r.result["id"].get<std::uint64_t>() < e.result["id"].get<std::uint64_t>());
}

TEST_CASE("add_shape annulation exacte", "[project_ops][geometry]") {
    Env env;
    add_rect(env, 0, 0, 10, 10);
    const std::string before = signature(env.project);
    add_rect(env, 20, 0, 10, 10);
    CHECK(env.project.embroidery_objects.size() == 2);
    REQUIRE(env.stack.undo(env.project));
    CHECK(signature(env.project) == before);
}

TEST_CASE("add_shape refus nommes", "[project_ops][geometry]") {
    Env env;
    const auto bowtie =
        env.run("add_shape",
                json{{"points_mm", json::array({json::array({0, 0}), json::array({10, 10}),
                                                json::array({10, 0}), json::array({0, 10})})}});
    CHECK_FALSE(bowtie.ok);
    CHECK(bowtie.error.code == "E_REFUSED");

    const auto two =
        env.run("add_shape",
                json{{"points_mm", json::array({json::array({0, 0}), json::array({10, 10})})}});
    CHECK(two.error.code == "E_USAGE");

    const auto flat = env.run(
        "add_shape", json{{"points_mm", json::array({json::array({0, 0}), json::array({10, 0}),
                                                     json::array({20, 0})})}});
    CHECK(flat.error.code == "E_REFUSED");

    CHECK(env.run("add_shape", json{{"shape", "rect"}, {"width_mm", 10.0}}).error.code ==
          "E_USAGE");
    CHECK(env.run("add_shape", json{{"shape", "rect"}, {"width_mm", 0.0}, {"height_mm", 5.0}})
              .error.code == "E_OUT_OF_RANGE");
    CHECK(env.run("add_shape", json{{"shape", "star"}, {"width_mm", 5.0}, {"height_mm", 5.0}})
              .error.code == "E_OUT_OF_RANGE");
    CHECK(env.run("add_shape", json{{"shape", "rect"},
                                    {"width_mm", 5.0},
                                    {"height_mm", 5.0},
                                    {"stitch_type", "satin"}})
              .error.code == "E_OUT_OF_RANGE");
    CHECK(env.run("add_shape",
                  json{{"shape", "rect"}, {"width_mm", 5.0}, {"height_mm", 5.0}, {"rgb", "rouge"}})
              .error.code == "E_USAGE");
    CHECK(env.run("add_shape", json{{"width_mm", 5.0}}).error.code == "E_USAGE");
    CHECK(env.run("add_shape", json{{"shape", "rect"},
                                    {"width_mm", 5.0},
                                    {"height_mm", 5.0},
                                    {"points_mm", json::array()}})
              .error.code == "E_USAGE");
    // Aucun refus n'a laisse de trace dans le document ni dans la pile.
    CHECK(env.project.vector_objects.empty());
    CHECK_FALSE(env.stack.canUndo());
}

TEST_CASE("translate rotate scale mirror modifient la boite englobante",
          "[project_ops][geometry]") {
    Env env;
    const ObjectId obj = add_rect(env, 0, 0, 20, 10);
    const std::string original = signature(env.project);

    REQUIRE(env.run("translate", json{{"object", obj.value}, {"dx_mm", 5.0}, {"dy_mm", -2.5}}).ok);
    auto b = bounds_of(env, obj);
    CHECK(mm(b.min.x) == -5.0);
    CHECK(mm(b.max.x) == 15.0);
    CHECK(mm(b.min.y) == -7.5);
    REQUIRE(env.stack.undo(env.project));
    CHECK(signature(env.project) == original);

    const auto rot = env.run("rotate", json{{"object", obj.value}, {"angle_deg", 90.0}});
    REQUIRE(rot.ok);
    b = bounds_of(env, obj);
    CHECK(std::abs(mm(b.max.x) - mm(b.min.x) - 10.0) < 0.01);
    CHECK(std::abs(mm(b.max.y) - mm(b.min.y) - 20.0) < 0.01);
    CHECK(rot.result.contains("bounds_mm"));
    REQUIRE(env.stack.undo(env.project));
    CHECK(signature(env.project) == original);

    REQUIRE(env.run("scale", json{{"object", obj.value}, {"factor", 2.0}}).ok);
    b = bounds_of(env, obj);
    CHECK(mm(b.max.x) - mm(b.min.x) == 40.0);
    CHECK(mm(b.max.y) - mm(b.min.y) == 20.0);
    REQUIRE(env.stack.undo(env.project));
    CHECK(signature(env.project) == original);

    // Miroir autour d'un axe decale : la forme change de cote.
    REQUIRE(env.run("mirror", json{{"object", obj.value},
                                   {"axis", "horizontal"},
                                   {"center_mm", json::array({20.0, 0.0})}})
                .ok);
    b = bounds_of(env, obj);
    CHECK(mm(b.min.x) == 30.0);
    CHECK(mm(b.max.x) == 50.0);
    REQUIRE(env.stack.undo(env.project));
    CHECK(signature(env.project) == original);
}

TEST_CASE("transformations refus nommes", "[project_ops][geometry]") {
    Env env;
    const ObjectId obj = add_rect(env, 0, 0, 20, 10);
    CHECK(
        env.run("translate", json{{"object", 9999u}, {"dx_mm", 1.0}, {"dy_mm", 1.0}}).error.code ==
        "E_UNKNOWN_OBJECT");
    CHECK(env.run("translate", json{{"object", obj.value}, {"dx_mm", 1.0}}).error.code ==
          "E_USAGE");
    CHECK(env.run("translate", json{{"dx_mm", 1.0}, {"dy_mm", 1.0}}).error.code == "E_USAGE");
    CHECK(env.run("translate", json{{"object", obj.value}, {"dx_mm", 1.0e6}, {"dy_mm", 0.0}})
              .error.code == "E_OUT_OF_RANGE");
    CHECK(env.run("scale", json{{"object", obj.value}, {"factor", 0.0}}).error.code ==
          "E_OUT_OF_RANGE");
    CHECK(env.run("scale", json{{"object", obj.value}, {"factor", 21.0}}).error.code ==
          "E_OUT_OF_RANGE");
    CHECK(env.run("scale", json{{"object", obj.value}, {"factor", 0.01}}).error.code ==
          "E_OUT_OF_RANGE");
    CHECK(env.run("scale", json{{"object", obj.value}, {"factor", "deux"}}).error.code ==
          "E_USAGE");
    CHECK(env.run("rotate", json{{"object", obj.value}, {"angle_deg", 1000.0}}).error.code ==
          "E_OUT_OF_RANGE");
    CHECK(env.run("mirror", json{{"object", obj.value}, {"axis", "diagonal"}}).error.code ==
          "E_OUT_OF_RANGE");
    CHECK(env.run("mirror", json{{"object", obj.value}}).error.code == "E_USAGE");
    CHECK(env.run("rotate", json{{"object", obj.value}, {"angle_deg", 10.0}, {"center_mm", 5}})
              .error.code == "E_USAGE");
    CHECK(env.stack.undoNames().size() == 1);
}

TEST_CASE("duplicate_object copie avec decalage", "[project_ops][geometry]") {
    Env env;
    const ObjectId obj = add_rect(env, 0, 0, 10, 10);
    const std::string original = signature(env.project);
    const auto r = env.run("duplicate_object",
                           json{{"object", obj.value}, {"offset_mm", json::array({15.0, 0.0})}});
    REQUIRE(r.ok);
    CHECK(env.project.vector_objects.size() == 2);
    CHECK(env.project.embroidery_objects.size() == 2);
    const ObjectId copy{r.result["id"].get<std::uint64_t>()};
    CHECK(copy != obj);
    const auto b = bounds_of(env, copy);
    CHECK(mm(b.min.x) == 10.0);
    CHECK(mm(b.max.x) == 20.0);
    // L'original n'a pas bouge.
    CHECK(mm(bounds_of(env, obj).min.x) == -5.0);
    CHECK(env.project.findEmbroidery(copy)->is_tatami());
    REQUIRE(env.stack.undo(env.project));
    CHECK(signature(env.project) == original);

    CHECK(env.run("duplicate_object", json{{"object", obj.value}}).error.code == "E_USAGE");
    CHECK(env.run("duplicate_object", json{{"object", 777u}, {"offset_mm", json::array({1, 1})}})
              .error.code == "E_UNKNOWN_OBJECT");
}

TEST_CASE("merge union soustraction et refus", "[project_ops][geometry]") {
    Env env;
    const ObjectId a = add_rect(env, 0, 0, 10, 10);
    const ObjectId b = add_rect(env, 5, 0, 10, 10);
    const ObjectId far_away = add_rect(env, 100, 0, 5, 5);
    const std::string original = signature(env.project);

    const auto u =
        env.run("merge", json{{"objects", json::array({a.value, b.value})}, {"mode", "union"}});
    REQUIRE(u.ok);
    CHECK(env.project.vector_objects.size() == 2);
    CHECK(u.result["removed"].size() == 1);
    CHECK(u.result["id"].get<std::uint64_t>() == b.value); // le dernier est le principal
    const auto merged = bounds_of(env, ObjectId{u.result["id"].get<std::uint64_t>()});
    CHECK(mm(merged.min.x) == -5.0);
    CHECK(mm(merged.max.x) == 10.0);
    REQUIRE(env.stack.undo(env.project));
    CHECK(signature(env.project) == original);

    const auto s =
        env.run("merge", json{{"objects", json::array({a.value, b.value})}, {"mode", "subtract"}});
    REQUIRE(s.ok);
    CHECK(env.project.vector_objects.size() == 2);
    REQUIRE(env.stack.undo(env.project));
    CHECK(signature(env.project) == original);

    // Intersection vide : refus du moteur, document intact.
    const auto empty = env.run(
        "merge", json{{"objects", json::array({a.value, far_away.value})}, {"mode", "intersect"}});
    CHECK_FALSE(empty.ok);
    CHECK(empty.error.code == "E_REFUSED");
    CHECK(signature(env.project) == original);

    CHECK(env.run("merge", json{{"objects", json::array({a.value})}}).error.code == "E_USAGE");
    CHECK(env.run("merge", json{{"objects", json::array({a.value, a.value})}}).error.code ==
          "E_REFUSED");
    CHECK(env.run("merge", json{{"objects", json::array({a.value, 4242u})}}).error.code ==
          "E_UNKNOWN_OBJECT");
    CHECK(env.run("merge", json{{"objects", json::array({a.value, b.value})}, {"mode", "xor"}})
              .error.code == "E_OUT_OF_RANGE");
}

TEST_CASE("split coupe une forme et annule exactement", "[project_ops][geometry]") {
    Env env;
    const ObjectId obj = add_rect(env, 0, 0, 20, 10);
    const std::string original = signature(env.project);
    const auto r = env.run(
        "split",
        json{{"object", obj.value},
             {"line_mm", json::array({json::array({0.0, -20.0}), json::array({0.0, 20.0})})}});
    REQUIRE(r.ok);
    CHECK(env.project.embroidery_objects.size() == 2);
    CHECK(env.project.vector_objects.size() == 2);
    REQUIRE(r.result["created"].size() == 1);
    CHECK(r.result["id"] == r.result["created"][0]);
    REQUIRE(env.stack.undo(env.project));
    CHECK(signature(env.project) == original);

    // Droite qui ne traverse pas la forme.
    const auto miss = env.run(
        "split",
        json{{"object", obj.value},
             {"line_mm", json::array({json::array({50.0, -20.0}), json::array({50.0, 20.0})})}});
    CHECK(miss.error.code == "E_REFUSED");
    CHECK(env.run("split", json{{"object", obj.value},
                                {"line_mm",
                                 json::array({json::array({1.0, 1.0}), json::array({1.0, 1.0})})}})
              .error.code == "E_REFUSED");
    CHECK(env.run("split",
                  json{{"object", obj.value}, {"line_mm", json::array({json::array({1, 1})})}})
              .error.code == "E_USAGE");
    CHECK(signature(env.project) == original);
}

TEST_CASE("split_path coupe selon un trace libre et annule exactement", "[project_ops][geometry]") {
    Env env;
    const ObjectId obj = add_rect(env, 0, 0, 20, 10);
    const std::string original = signature(env.project);
    const auto pt = [](double x, double y) { return json::array({x, y}); };
    const auto r =
        env.run("split_path", json{{"object", obj.value},
                                   {"path_mm", json::array({pt(-12, 8), pt(0, -2), pt(12, 8)})}});
    // Trace en V qui ressort par le meme bord : detache le triangle entre ses branches.
    REQUIRE(r.ok);
    CHECK(env.project.embroidery_objects.size() == 2);
    REQUIRE(r.result["created"].size() == 1);
    REQUIRE(env.stack.undo(env.project));
    CHECK(signature(env.project) == original);

    // Trace de part en part, coude.
    const auto through =
        env.run("split_path", json{{"object", obj.value},
                                   {"path_mm", json::array({pt(-3, -8), pt(1, 0), pt(-3, 8)})}});
    REQUIRE(through.ok);
    CHECK(env.project.embroidery_objects.size() == 2);
    REQUIRE(env.stack.undo(env.project));
    CHECK(signature(env.project) == original);

    // Refus : hors forme, entaille borgne, tracé dégénéré ; usage : un seul point.
    CHECK(env.run("split_path",
                  json{{"object", obj.value}, {"path_mm", json::array({pt(50, -20), pt(50, 20)})}})
              .error.code == "E_REFUSED");
    CHECK(env.run("split_path",
                  json{{"object", obj.value}, {"path_mm", json::array({pt(-12, 0), pt(-2, 0)})}})
              .error.code == "E_REFUSED");
    CHECK(env.run("split_path",
                  json{{"object", obj.value}, {"path_mm", json::array({pt(1, 1), pt(1, 1)})}})
              .error.code == "E_REFUSED");
    CHECK(env.run("split_path", json{{"object", obj.value}, {"path_mm", json::array({pt(1, 1)})}})
              .error.code == "E_USAGE");
    CHECK(signature(env.project) == original);
}

TEST_CASE("break_apart et remove_holes", "[project_ops][geometry]") {
    Env env;
    const ObjectId obj = add_rect(env, 0, 0, 20, 20);
    const ObjectId vec = env.project.findEmbroidery(obj)->source_vector;
    // Geometrie construite a la main : deux morceaux, le premier avec un trou de 4 mm2.
    auto& v = *env.project.findObject(vec);
    v.paths[0].holes.push_back(
        geometry::rectangle_path(Vec2um{Micrometers{-1000}, Micrometers{-1000}},
                                 Vec2um{Micrometers{1000}, Micrometers{1000}}));
    v.paths.push_back(
        geometry::PathSet{geometry::rectangle_path(Vec2um{Micrometers{30000}, Micrometers{0}},
                                                   Vec2um{Micrometers{40000}, Micrometers{10000}}),
                          {}});
    const std::string original = signature(env.project);

    // Seuil plus petit que le trou : rien a retirer -> refus.
    CHECK(env.run("remove_holes", json{{"object", obj.value}, {"max_area_mm2", 1.0}}).error.code ==
          "E_REFUSED");
    CHECK(signature(env.project) == original);

    const auto rh = env.run("remove_holes", json{{"object", obj.value}, {"max_area_mm2", 5.0}});
    REQUIRE(rh.ok);
    CHECK(rh.result["holes_removed"] == 1);
    CHECK(env.project.findObject(vec)->paths[0].holes.empty());
    REQUIRE(env.stack.undo(env.project));
    CHECK(signature(env.project) == original);

    const auto ba = env.run("break_apart", json{{"object", obj.value}});
    REQUIRE(ba.ok);
    CHECK(env.project.vector_objects.size() == 2);
    CHECK(env.project.embroidery_objects.size() == 2);
    CHECK(ba.result["created"].size() == 1);
    REQUIRE(env.stack.undo(env.project));
    CHECK(signature(env.project) == original);

    CHECK(env.run("remove_holes", json{{"object", obj.value}, {"max_area_mm2", -3.0}}).error.code ==
          "E_OUT_OF_RANGE");

    // Un objet d'un seul morceau et sans trou : refus nommes.
    const ObjectId plain = add_rect(env, 100, 0, 5, 5);
    CHECK(env.run("break_apart", json{{"object", plain.value}}).error.code == "E_REFUSED");
    CHECK(env.run("remove_holes", json{{"object", plain.value}}).error.code == "E_REFUSED");
}

TEST_CASE("shape ops accept raw vector shapes", "[project_ops][geometry]") {
    Env env;
    // Deux formes vectorielles pas encore converties : on retire leur objet de broderie.
    const ObjectId a = env.project.findEmbroidery(add_rect(env, 0, 0, 20, 20))->source_vector;
    const ObjectId b = env.project.findEmbroidery(add_rect(env, 10, 0, 20, 20))->source_vector;
    env.project.embroidery_objects.clear();
    const std::string original = signature(env.project);

    const auto u = env.run("merge", json{{"objects", json::array({a.value, b.value})}});
    REQUIRE(u.ok);
    CHECK(env.project.vector_objects.size() == 1);
    CHECK(env.project.embroidery_objects.empty());
    REQUIRE(env.stack.undo(env.project));
    CHECK(signature(env.project) == original);

    // Deux morceaux disjoints sur une forme brute : séparation sans objet de broderie.
    env.project.findObject(a)->paths.push_back(
        geometry::PathSet{geometry::rectangle_path(Vec2um{Micrometers{60000}, Micrometers{0}},
                                                   Vec2um{Micrometers{70000}, Micrometers{10000}}),
                          {}});
    const auto ba = env.run("break_apart", json{{"object", a.value}});
    REQUIRE(ba.ok);
    CHECK(env.project.vector_objects.size() == 3);
    CHECK(ba.result["vector_ids"].size() == 1);
    CHECK(ba.result["id"] == ba.result["vector_ids"][0]);

    CHECK(env.run("merge", json{{"objects", json::array({a.value, std::uint64_t{999999}})}})
              .error.code == "E_UNKNOWN_OBJECT");
}

TEST_CASE("knife and transforms accept raw vector shapes", "[project_ops][geometry]") {
    Env env;
    // Forme vectorielle pas encore convertie en broderie : couteau, déplacement, miroir,
    // duplication n'exigent pas qu'elle soit déjà brodée.
    const ObjectId v = env.project.findEmbroidery(add_rect(env, 0, 0, 20, 10))->source_vector;
    env.project.embroidery_objects.clear();
    const std::string original = signature(env.project);

    const auto cut = env.run("split", json{{"object", v.value}, {"line_mm", {{0, -20}, {0, 20}}}});
    REQUIRE(cut.ok);
    CHECK(env.project.embroidery_objects.empty());
    CHECK(env.project.vector_objects.size() == 2);
    CHECK(cut.result["original"] == v.value);
    REQUIRE(env.stack.undo(env.project));
    CHECK(signature(env.project) == original);

    const auto path =
        env.run("split_path", json{{"object", v.value}, {"path_mm", {{0, -20}, {1, 0}, {0, 20}}}});
    REQUIRE(path.ok);
    CHECK(env.project.vector_objects.size() == 2);
    REQUIRE(env.stack.undo(env.project));

    const auto moved =
        env.run("translate", json{{"object", v.value}, {"dx_mm", 5.0}, {"dy_mm", 0.0}});
    REQUIRE(moved.ok);
    CHECK(moved.result["id"] == v.value);
    CHECK(env.run("mirror", json{{"object", v.value}, {"axis", "horizontal"}}).ok);

    const auto dup = env.run("duplicate_object", json{{"object", v.value}, {"offset_mm", {30, 0}}});
    REQUIRE(dup.ok);
    CHECK(dup.result["created"].empty());
    CHECK(dup.result["id"] == dup.result["vector_id"]);
    CHECK(env.project.embroidery_objects.empty());
    CHECK(env.project.vector_objects.size() == 2);

    // Les opérations de points (auto-satin) exigent toujours un objet de broderie.
    CHECK(env.run("auto_satin", json{{"object", v.value}}).error.code == "E_UNKNOWN_OBJECT");
}

TEST_CASE("set_geometry remplace le contour et refuse les polygones invalides",
          "[project_ops][geometry]") {
    Env env;
    const ObjectId obj = add_rect(env, 0, 0, 20, 10);
    const std::string original = signature(env.project);
    const auto r =
        env.run("set_geometry",
                json{{"object", obj.value},
                     {"points_mm", json::array({json::array({-5, -5}), json::array({5, -5}),
                                                json::array({5, 5}), json::array({-5, 5})})}});
    REQUIRE(r.ok);
    const auto b = bounds_of(env, obj);
    CHECK(mm(b.min.x) == -5.0);
    CHECK(mm(b.max.x) == 5.0);
    REQUIRE(env.stack.undo(env.project));
    CHECK(signature(env.project) == original);

    const auto bowtie =
        env.run("set_geometry",
                json{{"object", obj.value},
                     {"points_mm", json::array({json::array({0, 0}), json::array({10, 10}),
                                                json::array({10, 0}), json::array({0, 10})})}});
    CHECK(bowtie.error.code == "E_REFUSED");
    CHECK(env.run("set_geometry",
                  json{{"object", obj.value},
                       {"points_mm", json::array({json::array({0, 0}), json::array({1, 1})})}})
              .error.code == "E_USAGE");
    CHECK(env.run("set_geometry", json{{"object", obj.value}}).error.code == "E_USAGE");
    CHECK(signature(env.project) == original);
}

TEST_CASE("auto_satin convertit une bande et annule exactement",
          "[project_ops][geometry][auto_satin]") {
    Env env;
    const ObjectId obj = add_rect(env, 0, 0, 30, 2);
    const std::string original = signature(env.project);
    const auto r = env.run("auto_satin", json{{"object", obj.value}, {"spacing_mm", 0.5}});
    REQUIRE(r.ok);
    CHECK(r.result["columns"].get<std::size_t>() > 0);
    CHECK(r.result["id"].get<std::uint64_t>() == obj.value);
    const auto* emb = env.project.findEmbroidery(obj);
    REQUIRE(emb != nullptr);
    REQUIRE(emb->is_auto_satin());
    const auto& params = std::get<document::AutoSatinParams>(emb->params);
    CHECK(params.spacing.value == 500);
    CHECK(emb->intent == document::EmbroideryIntent::ForcedUserChoice);
    REQUIRE(env.stack.undo(env.project));
    CHECK(signature(env.project) == original);
    CHECK(env.project.findEmbroidery(obj)->is_tatami());
}

TEST_CASE("auto_satin refuse un disque avec le refus du moteur",
          "[project_ops][geometry][auto_satin]") {
    Env env;
    const auto shape =
        env.run("add_shape", json{{"shape", "ellipse"}, {"width_mm", 10.0}, {"height_mm", 10.0}});
    REQUIRE(shape.ok);
    const std::uint64_t id = shape.result["id"].get<std::uint64_t>();
    const std::string original = signature(env.project);
    // Le squelette refuse un disque ; le balayage (methode par defaut) le couvre.
    const auto r = env.run("auto_satin", json{{"object", id}, {"strategy", "skeleton"}});
    CHECK_FALSE(r.ok);
    CHECK(r.error.code == "E_REFUSED");
    CHECK(r.error.message.find("Aucune colonne satin") != std::string::npos);
    // La piste structurée (`hint`) est la suggestion du plan, aussi reprise dans le message.
    CHECK_FALSE(r.error.hint.empty());
    CHECK(r.error.message.find("[reason_code=") != std::string::npos);
    CHECK(r.error.message.find(r.error.hint) != std::string::npos);
    CHECK(signature(env.project) == original); // jamais de repli silencieux
    CHECK(env.project.findEmbroidery(ObjectId{id})->is_tatami());

    const auto compact = env.run(
        "auto_satin", json{{"object", id}, {"strategy", "skeleton"}, {"compact_axis", true}});
    REQUIRE(compact.ok);
    CHECK(env.project.findEmbroidery(ObjectId{id})->is_auto_satin());
}

TEST_CASE("auto_satin utilise le balayage par defaut et couvre un disque",
          "[project_ops][geometry][auto_satin]") {
    Env env;
    const auto shape =
        env.run("add_shape", json{{"shape", "ellipse"}, {"width_mm", 10.0}, {"height_mm", 10.0}});
    REQUIRE(shape.ok);
    const std::uint64_t id = shape.result["id"].get<std::uint64_t>();
    const auto r = env.run("auto_satin", json{{"object", id}});
    REQUIRE(r.ok);
    const auto* emb = env.project.findEmbroidery(ObjectId{id});
    REQUIRE(emb != nullptr);
    const auto& params = std::get<document::AutoSatinParams>(emb->params);
    CHECK(params.strategy == document::AutoSatinStrategy::ParallelSweep);
}

TEST_CASE("auto_satin valide ses arguments", "[project_ops][geometry][auto_satin]") {
    Env env;
    const ObjectId obj = add_rect(env, 0, 0, 30, 2);
    CHECK(env.run("auto_satin", json{{"object", obj.value}, {"spacing_mm", 5.0}}).error.code ==
          "E_OUT_OF_RANGE");
    CHECK(env.run("auto_satin", json{{"object", obj.value}, {"spacing_mm", 0.01}}).error.code ==
          "E_OUT_OF_RANGE");
    CHECK(env.run("auto_satin", json{{"object", obj.value}, {"compact_axis", "oui"}}).error.code ==
          "E_USAGE");
    CHECK(env.run("auto_satin", json{{"object", obj.value}, {"guides", 3}}).error.code ==
          "E_USAGE");
    CHECK(env.run("auto_satin",
                  json{{"object", obj.value},
                       {"guides", json::array({json{{"anchor_mm", json::array({0, 0})}}})}})
              .error.code == "E_USAGE");
    CHECK(env.run("auto_satin", json{{"object", 31415u}}).error.code == "E_UNKNOWN_OBJECT");
    CHECK(env.stack.undoNames().size() == 1);

    const auto guided =
        env.run("auto_satin", json{{"object", obj.value},
                                   {"guides", json::array({json{{"anchor_mm", json::array({0, 0})},
                                                                {"angle_deg", 10.0},
                                                                {"absolute", true}}})}});
    REQUIRE(guided.ok);
    const auto& params =
        std::get<document::AutoSatinParams>(env.project.findEmbroidery(obj)->params);
    REQUIRE(params.guides.size() == 1);
    CHECK(params.guides[0].absolute);
}

TEST_CASE("auto_satin accepts directional bar guides with the set_params keys",
          "[project_ops][geometry][auto_satin][satin_dir]") {
    Env env;
    const ObjectId obj = add_rect(env, 0, 0, 30, 4);
    const auto bar = json{{"anchor_mm", json::array({0, -2})},
                          {"bar_end_mm", json::array({1, 2})},
                          {"origin", "automatic"},
                          {"terminal", true}};
    REQUIRE(env.run("auto_satin", json{{"object", obj.value}, {"guides", json::array({bar})}}).ok);
    const auto& params =
        std::get<document::AutoSatinParams>(env.project.findEmbroidery(obj)->params);
    REQUIRE(params.guides.size() == 1);
    const auto& g = params.guides[0];
    REQUIRE(g.bar_end.has_value());
    CHECK(*g.bar_end == Vec2um{Micrometers{1'000}, Micrometers{2'000}});
    CHECK(g.absolute);
    CHECK(g.id == std::optional<std::uint32_t>{1U});
    CHECK(g.origin == document::GuideOrigin::Automatic);
    CHECK(g.terminal);
    // Barreau avec courbe ou id en double : refus d'usage.
    auto curved = bar;
    curved["path_mm"] = json::array({json::array({0, 0}), json::array({1, 1})});
    CHECK(env.run("auto_satin", json{{"object", obj.value}, {"guides", json::array({curved})}})
              .error.code == "E_USAGE");
    auto a = bar;
    a["id"] = 3;
    CHECK(env.run("auto_satin", json{{"object", obj.value}, {"guides", json::array({a, a})}})
              .error.code == "E_USAGE");
}

TEST_CASE("auto_satin accepts a central guide during conversion",
          "[project_ops][geometry][auto_satin]") {
    Env env;
    const ObjectId obj = add_rect(env, 0, 0, 30, 4);
    const auto convert = [&](const json& path) {
        return env.run("auto_satin", json{{"object", obj.value},
                                          {"strategy", "guided_satin"},
                                          {"guides", json::array({json{{"path_mm", path}}})}});
    };
    CHECK(convert({{0, 0}, {0, 0}}).error.code == "E_USAGE");
    CHECK(env.stack.undoNames().size() == 1);

    const auto converted = convert({{-12, 0}, {0, 0.5}, {12, 0}});
    REQUIRE(converted.ok);
    CHECK(env.stack.undoNames().size() == 2);
    const auto& params =
        std::get<document::AutoSatinParams>(env.project.findEmbroidery(obj)->params);
    CHECK(params.strategy == document::AutoSatinStrategy::Guided);
    REQUIRE(params.guides.size() == 1);
    CHECK(params.guides.front().path.size() == 3);
    REQUIRE(env.stack.undo(env.project));
    CHECK_FALSE(env.project.findEmbroidery(obj)->is_auto_satin());
}

TEST_CASE("geometry_ops sont deterministes", "[project_ops][geometry]") {
    const auto scenario = [] {
        Env env;
        const ObjectId a = add_rect(env, 0, 0, 30, 2);
        const ObjectId b = add_rect(env, 40, 0, 12, 12);
        REQUIRE(env.run("auto_satin", json{{"object", a.value}}).ok);
        REQUIRE(env.run("rotate", json{{"object", b.value}, {"angle_deg", 33.0}}).ok);
        REQUIRE(env.run("scale", json{{"object", b.value}, {"factor", 1.7}}).ok);
        REQUIRE(env.run("duplicate_object",
                        json{{"object", b.value}, {"offset_mm", json::array({0.0, 20.0})}})
                    .ok);
        return env.project;
    };
    const auto p1 = scenario();
    const auto p2 = scenario();
    CHECK(signature(p1) == signature(p2));
    const auto* s1 = p1.findEmbroidery(ObjectId{2});
    const auto* s2 = p2.findEmbroidery(ObjectId{2});
    REQUIRE(s1 != nullptr);
    REQUIRE(s2 != nullptr);
    CHECK(s1->params == s2->params);
}

TEST_CASE("auto_satin accepte une methode et la pose sur l'objet",
          "[project_ops][geometry][auto_satin]") {
    Env env;
    const auto shape =
        env.run("add_shape", json{{"shape", "ellipse"}, {"width_mm", 10.0}, {"height_mm", 10.0}});
    REQUIRE(shape.ok);
    const std::uint64_t id = shape.result["id"].get<std::uint64_t>();
    const std::string original = signature(env.project);

    // Methode inconnue ou mal typee : erreur d'usage, document intact.
    CHECK(env.run("auto_satin", json{{"object", id}, {"strategy", "voronoi_v9"}}).error.code ==
          "E_USAGE");
    CHECK(env.run("auto_satin", json{{"object", id}, {"strategy", 3}}).error.code == "E_USAGE");
    CHECK(env.run("auto_satin", json{{"object", id}, {"sweep_angle_deg", 900.0}}).error.code ==
          "E_OUT_OF_RANGE");
    CHECK(signature(env.project) == original);

    const auto r =
        env.run("auto_satin",
                json{{"object", id}, {"strategy", "parallel_sweep"}, {"sweep_angle_deg", 30.0}});
    REQUIRE(r.ok);
    const auto& params =
        std::get<document::AutoSatinParams>(env.project.findEmbroidery(ObjectId{id})->params);
    CHECK(params.strategy == document::AutoSatinStrategy::ParallelSweep);
    REQUIRE(params.sweep_angle.has_value());
    CHECK(params.sweep_angle->radians == std::numbers::pi / 6.0);
    REQUIRE(env.stack.undo(env.project));
    CHECK(signature(env.project) == original);

    // Le meme champ se regle ensuite par set_params, et se relit par inspect.
    const auto again = env.run("auto_satin", json{{"object", id}, {"strategy", "medial_axis"}});
    REQUIRE(again.ok);
    CHECK(std::get<document::AutoSatinParams>(env.project.findEmbroidery(ObjectId{id})->params)
              .strategy == document::AutoSatinStrategy::MedialAxis);
}

TEST_CASE("fill_block_holes comble la fente entre deux zones d'un bloc",
          "[project_ops][geometry]") {
    Env env;
    // Deux tatamis de 10 x 10 mm separes par 1,2 mm : le retrait de contour et la largeur de trace
    // laissent un jour visible entre eux.
    const ObjectId left = add_rect(env, 0, 0, 10, 10);
    const ObjectId right = add_rect(env, 11.2, 0, 10, 10);
    const std::string original = signature(env.project);

    const auto ok =
        env.run("fill_block_holes",
                json{{"objects", json::array({left.value, right.value})}, {"closing_gap_mm", 2.0}});
    REQUIRE(ok.ok);
    CHECK(ok.result["pockets_found"].get<std::size_t>() >= 1);
    CHECK(ok.result["pockets_filled"].get<std::size_t>() >= 1);
    CHECK(signature(env.project) != original);
    REQUIRE(env.stack.undo(env.project));
    CHECK(signature(env.project) == original);

    // Identifiant inconnu : echec nomme, projet inchange.
    CHECK_FALSE(env.run("fill_block_holes", json{{"objects", json::array({9999})}}).ok);
    CHECK(signature(env.project) == original);

    CHECK(env.run("fill_block_holes", json{{"objects", json::array()}}).error.code != "");
    CHECK(env.run("fill_block_holes",
                  json{{"objects", json::array({left.value})}, {"closing_gap_mm", -1.0}})
              .error.code == "E_OUT_OF_RANGE");
}

TEST_CASE("auto_satin best garde la mieux notee et les reglages de l'objet",
          "[project_ops][geometry][auto_satin]") {
    Env env;
    const auto shape =
        env.run("add_shape", json{{"shape", "rect"}, {"width_mm", 30.0}, {"height_mm", 5.0}});
    REQUIRE(shape.ok);
    const std::uint64_t id = shape.result["id"].get<std::uint64_t>();

    const auto r = env.run("auto_satin", json{{"object", id}, {"strategy", "best"}});
    REQUIRE(r.ok);
    CHECK(r.result["coverage_ratio"].get<double>() > 0.8);
    CHECK(r.result["max_crossing_mm"].get<double>() < 8.0);

    std::get<document::AutoSatinParams>(env.project.findEmbroidery(ObjectId{id})->params).spacing =
        Micrometers{550};
    REQUIRE(env.run("auto_satin", json{{"object", id}, {"strategy", "best"}}).ok);
    CHECK(std::get<document::AutoSatinParams>(env.project.findEmbroidery(ObjectId{id})->params)
              .spacing == Micrometers{550});
}

// Regression 2026-12-22 : passer un tatami en satin remettait 0,40 mm et aucune compensation, en
// silence. Le tissu se voyait entre des fils que l'utilisateur avait demandes a 0,25 mm.
TEST_CASE("changer de type de points garde l'ecart et la compensation regles",
          "[project_ops][geometry][auto_satin]") {
    Env env;
    const auto shape =
        env.run("add_shape", json{{"shape", "rect"}, {"width_mm", 30.0}, {"height_mm", 5.0}});
    REQUIRE(shape.ok);
    const ObjectId id{shape.result["id"].get<std::uint64_t>()};
    auto& tatami = std::get<document::TatamiParams>(env.project.findEmbroidery(id)->params);
    tatami.row_spacing = Micrometers{250};
    tatami.pull_mode = document::PullMode::Auto;
    tatami.pull_compensation = Micrometers{120};

    SECTION("vers le satin, methode au mieux") {
        REQUIRE(env.run("auto_satin", json{{"object", id.value}, {"strategy", "best"}}).ok);
        const auto& satin =
            std::get<document::AutoSatinParams>(env.project.findEmbroidery(id)->params);
        CHECK(satin.spacing == Micrometers{250});
        CHECK(satin.pull_mode == document::PullMode::Auto);
        CHECK(satin.pull_compensation == Micrometers{120});
    }
    SECTION("un ecart demande explicitement l'emporte") {
        REQUIRE(env.run("auto_satin", json{{"object", id.value}, {"spacing_mm", 0.5}}).ok);
        const auto& satin =
            std::get<document::AutoSatinParams>(env.project.findEmbroidery(id)->params);
        CHECK(satin.spacing == Micrometers{500});
        CHECK(satin.pull_mode == document::PullMode::Auto);
    }
    SECTION("aller-retour satin puis tatami puis directionnel") {
        REQUIRE(env.run("auto_satin", json{{"object", id.value}, {"strategy", "best"}}).ok);
        REQUIRE(env.run("set_stitch_type", json{{"object", id.value}, {"type", "tatami"}}).ok);
        const auto& back = std::get<document::TatamiParams>(env.project.findEmbroidery(id)->params);
        CHECK(back.row_spacing == Micrometers{250});
        CHECK(back.pull_mode == document::PullMode::Auto);
        REQUIRE(env.run("auto_satin", json{{"object", id.value}, {"strategy", "best"}}).ok);
        REQUIRE(env.run("set_stitch_type", json{{"object", id.value}, {"type", "directional"}}).ok);
        CHECK(std::get<document::DirectionalFillParams>(env.project.findEmbroidery(id)->params)
                  .row_spacing == Micrometers{250});
    }
    SECTION("un reglage jamais touche garde le defaut du nouveau type") {
        std::get<document::TatamiParams>(env.project.findEmbroidery(id)->params) = {};
        REQUIRE(
            env.run("set_stitch_type", json{{"object", id.value}, {"type", "crosshatch_fill"}}).ok);
        CHECK(std::get<document::CrosshatchFillParams>(env.project.findEmbroidery(id)->params) ==
              document::CrosshatchFillParams{});
    }
}

TEST_CASE("best satin sews a toothed arch in one piece, by automatic bars",
          "[project_ops][geometry][auto_satin][edge_pairing]") {
    // Arche de 5 mm aux dents creusées dans son bord intérieur (dessous de chapeau) : toutes les
    // autres méthodes la découpent dent par dent.
    Env env;
    constexpr double pi = std::numbers::pi;
    constexpr int kTeeth = 6;
    json points = json::array();
    const auto add = [&](double radius, double turn) {
        points.push_back({radius * std::cos(pi * turn), radius * std::sin(pi * turn)});
    };
    for (int k = 0; k <= 40; ++k) {
        add(10.0, k / 40.0);
    }
    for (int k = kTeeth - 1; k >= 0; --k) {
        add(5.0, (k + 1.0) / kTeeth);
        add(5.0, (k + 0.55) / kTeeth);
        add(7.0, (k + 0.45) / kTeeth);
        add(7.0, (k + 0.05) / kTeeth);
    }
    const auto added = env.run("add_shape", json{{"points_mm", points}});
    INFO(added.error.message);
    REQUIRE(added.ok);
    const ObjectId obj = env.project.embroidery_objects.back().id;
    const auto params = [&] {
        return std::get<document::AutoSatinParams>(env.project.findEmbroidery(obj)->params);
    };
    const auto chopped =
        env.run("auto_satin", json{{"object", obj.value}, {"strategy", "skeleton"}});
    REQUIRE(chopped.ok);
    REQUIRE(chopped.result["columns"].get<int>() >= 4);

    const auto best = env.run("auto_satin", json{{"object", obj.value}, {"strategy", "best"}});
    REQUIRE(best.ok);
    CHECK(best.result["columns"].get<int>() == 1);
    CHECK(best.result["coverage_ratio"].get<double>() > 0.95);
    CHECK(params().strategy == document::AutoSatinStrategy::Directional);
    REQUIRE_FALSE(params().guides.empty());
    for (const auto& g : params().guides) {
        CHECK(g.origin == document::GuideOrigin::Automatic);
        CHECK(g.id.has_value());
    }

    SECTION("recalculer ne change rien et n'enregistre rien") {
        const auto before = params();
        const auto depth = env.stack.undoNames().size();
        REQUIRE(env.run("auto_satin", json{{"object", obj.value}, {"strategy", "best"}}).ok);
        CHECK(params() == before);
        CHECK(env.stack.undoNames().size() == depth);
    }
    SECTION("une seule annulation rend le satin precedent") {
        env.stack.undo(env.project);
        CHECK(params().strategy == document::AutoSatinStrategy::Skeleton);
        CHECK(params().guides.empty());
    }
    SECTION("un barreau pose a la main n'est jamais remplace") {
        auto mine = params();
        mine.guides.resize(1);
        mine.guides.front().origin = document::GuideOrigin::Manual;
        std::get<document::AutoSatinParams>(env.project.findEmbroidery(obj)->params) = mine;
        REQUIRE(env.run("auto_satin", json{{"object", obj.value}, {"strategy", "best"}}).ok);
        CHECK(params().guides == mine.guides);
    }
}

TEST_CASE("improve_satins reprend les satins abimes et eux seuls",
          "[project_ops][geometry][auto_satin][improve_satins]") {
    Env env;
    const auto satin = [&](ObjectId id) -> document::AutoSatinParams& {
        return std::get<document::AutoSatinParams>(env.project.findEmbroidery(id)->params);
    };
    const auto add_satin = [&](const json& points) {
        REQUIRE(env.run("add_shape", json{{"points_mm", points}}).ok);
        const ObjectId id = env.project.embroidery_objects.back().id;
        REQUIRE(env.run("auto_satin", json{{"object", id.value}, {"strategy", "skeleton"}}).ok);
        return id;
    };
    // Bande droite : rien a redire. Croix : le squelette y casse la direction des fils.
    const json cross{{0, 4},  {4, 4}, {4, 0},  {7, 0},  {7, 4}, {11, 4},
                     {11, 7}, {7, 7}, {7, 11}, {4, 11}, {4, 7}, {0, 7}};
    const ObjectId clean = add_satin(json{{20, 0}, {40, 0}, {40, 4}, {20, 4}});
    const ObjectId damaged = add_satin(cross);
    satin(damaged).spacing = Micrometers{350};
    const auto before = env.project.embroidery_objects;
    const auto depth = env.stack.undoNames().size();

    const auto r = env.run("improve_satins", json::object());
    REQUIRE(r.ok);
    CHECK(r.result["examined"] == 2);
    REQUIRE(r.result["changed"].size() == 1);
    CHECK(r.result["changed"][0]["id"] == damaged.value);
    CHECK(satin(damaged) != std::get<document::AutoSatinParams>(before[1].params));
    CHECK(satin(damaged).spacing == Micrometers{350});
    CHECK(satin(clean) == std::get<document::AutoSatinParams>(before[0].params));

    SECTION("une seconde passe ne change rien et n'enregistre rien") {
        const auto again = env.run("improve_satins", json::object());
        REQUIRE(again.ok);
        CHECK(again.result["changed"].empty());
        CHECK(env.stack.undoNames().size() == depth + 1);
    }
    SECTION("une seule annulation rend tous les satins") {
        env.stack.undo(env.project);
        CHECK(satin(damaged) == std::get<document::AutoSatinParams>(before[1].params));
    }
    SECTION("un satin guide a la main n'est pas touche") {
        env.stack.undo(env.project);
        document::AutoSatinGuide guide;
        guide.anchor = {Micrometers{5500}, Micrometers{5500}};
        satin(damaged).guides = {guide};
        CHECK(env.run("improve_satins", json::object()).result["changed"].empty());
    }
}

TEST_CASE("improve_satins fait tourner les fils avec une arche, pas un balayage parallele",
          "[project_ops][geometry][auto_satin][improve_satins]") {
    // Arche de 3 mm de large, telle que la rend une image a 0,7 mm par pixel.
    Env env;
    constexpr double kPx = 0.7;
    const auto in = [&](int i, int j) {
        const double x = (i + 0.5) * kPx;
        const double y = (j + 0.5) * kPx;
        const double r = std::hypot(x, y);
        return y > 0 && r > 8.0 && r < 11.0;
    };
    // Bord exterieur puis bord interieur, colonne de pixels par colonne de pixels.
    json points = json::array();
    json back = json::array();
    for (int i = -20; i < 20; ++i) {
        int lo = -1;
        int hi = -1;
        for (int j = 0; j < 20; ++j) {
            if (in(i, j)) {
                lo = lo < 0 ? j : lo;
                hi = j + 1;
            }
        }
        if (lo < 0) {
            continue;
        }
        points.push_back({i * kPx, hi * kPx});
        points.push_back({(i + 1) * kPx, hi * kPx});
        back.push_back({i * kPx, lo * kPx});
        back.push_back({(i + 1) * kPx, lo * kPx});
    }
    for (auto it = back.rbegin(); it != back.rend(); ++it) {
        points.push_back(*it);
    }
    points.erase(std::unique(points.begin(), points.end()), points.end()); // marche nulle
    REQUIRE(env.run("add_shape", json{{"points_mm", points}}).ok);
    const ObjectId id = env.project.embroidery_objects.back().id;
    REQUIRE(env.run("auto_satin", json{{"object", id.value}, {"strategy", "skeleton"}}).ok);
    const ObjectId vector = env.project.findEmbroidery(id)->source_vector;
    const auto before = env.project.findObject(vector)->paths;

    const auto r = env.run("improve_satins", json::object());
    REQUIRE(r.ok);
    REQUIRE(r.result["changed"].size() == 1);
    CHECK(r.result["changed"][0]["strategy"] == "directional_satin");
    CHECK(r.result["changed"][0]["columns"] == 1);
    CHECK(env.project.findObject(vector)->paths == before); // le dessin reste celui d'avant
    const auto& params =
        std::get<document::AutoSatinParams>(env.project.findEmbroidery(id)->params);
    CHECK_FALSE(project_ops::is_hand_guided(params));
    CHECK(params.short_stitch == document::SatinShortStitch::MultiLevelInset);
    // Aux deux pieds de l'arche les fils sont a plat, au sommet ils sont debout.
    std::vector<double> flat;
    for (const auto& guide : params.guides) {
        REQUIRE(guide.bar_end);
        const double dx = std::abs(static_cast<double>((*guide.bar_end - guide.anchor).x.value));
        const double dy = std::abs(static_cast<double>((*guide.bar_end - guide.anchor).y.value));
        flat.push_back(std::atan2(dy, dx) * 180.0 / std::numbers::pi);
    }
    REQUIRE_FALSE(flat.empty());
    CHECK(*std::max_element(flat.begin(), flat.end()) > 70.0);
    CHECK(*std::min_element(flat.begin(), flat.end()) < 30.0);
}

TEST_CASE("improve_satins lisse un escalier de pixels, sauf forme verrouillee ou partagee",
          "[project_ops][geometry][auto_satin][improve_satins]") {
    // Trait en crochet releve sur une image, a 0,324 mm par pixel.
    Env env;
    constexpr double kPx = 0.324;
    json points = json::array();
    for (const auto& [x, y] : std::vector<std::pair<int, int>>{
             {0, 11}, {2, 11},  {2, 9},   {3, 9},   {3, 6},  {4, 6},  {4, 2},
             {5, 2},  {5, 0},   {7, 0},   {7, 2},   {6, 2},  {6, 5},  {5, 5},
             {5, 10}, {7, 10},  {7, 9},   {8, 9},   {8, 8},  {11, 8}, {11, 9},
             {14, 9}, {14, 11}, {10, 11}, {10, 12}, {2, 12}, {2, 13}, {0, 13}}) {
        points.push_back({x * kPx, y * kPx});
    }
    const auto added = env.run("add_shape", json{{"points_mm", points}});
    INFO(added.error.message);
    REQUIRE(added.ok);
    const ObjectId id = env.project.embroidery_objects.back().id;
    REQUIRE(env.run("auto_satin", json{{"object", id.value}, {"strategy", "skeleton"}}).ok);
    const ObjectId vector = env.project.findEmbroidery(id)->source_vector;
    const auto before = env.project.findObject(vector)->paths;

    SECTION("contour lisse, a 1,2 pixel pres, en une seule annulation") {
        const auto r = env.run("improve_satins", json::object());
        REQUIRE(r.ok);
        REQUIRE(r.result["changed"].size() == 1);
        CHECK(r.result["changed"][0]["contour_changed"] == true);
        const auto& after = env.project.findObject(vector)->paths;
        REQUIRE(after.size() == 1);
        CHECK(after.front().outer.nodes.size() < before.front().outer.nodes.size());
        CHECK(geometry::hausdorff_distance_um(after.front().outer, before.front().outer) <
              1.2 * 1000.0 * kPx);
        env.stack.undo(env.project);
        CHECK(env.project.findObject(vector)->paths == before);
    }
    SECTION("forme verrouillee") {
        env.project.findObject(vector)->locked = true;
        REQUIRE(env.run("improve_satins", json::object()).ok);
        CHECK(env.project.findObject(vector)->paths == before);
    }
    SECTION("forme partagee par un autre objet de broderie") {
        auto twin = *env.project.findEmbroidery(id);
        twin.id = env.project.object_ids.next();
        env.project.embroidery_objects.push_back(twin);
        REQUIRE(env.run("improve_satins", json::object()).ok);
        CHECK(env.project.findObject(vector)->paths == before);
    }
}

TEST_CASE("improve_satins separe les branches d'une lettre A",
          "[project_ops][geometry][auto_satin][improve_satins]") {
    Env env;
    const auto added = env.run(
        "add_shape",
        json{{"points_mm",
              {{0, 0}, {1.4, 0}, {2.1, 1}, {3.9, 1}, {4.6, 0}, {6, 0}, {3.9, 6}, {2.1, 6}}}});
    INFO(added.error.message);
    REQUIRE(added.ok);
    const ObjectId id = env.project.embroidery_objects.back().id;
    geometry::Path hole;
    hole.closed = true;
    for (const auto& [x, y] : {std::pair{2400, 2000}, {3000, 4400}, {3600, 2000}}) {
        hole.nodes.push_back({{Micrometers{x}, Micrometers{y}}});
    }
    env.project.findObject(env.project.findEmbroidery(id)->source_vector)
        ->paths.front()
        .holes.push_back(hole);
    REQUIRE(env.run("auto_satin", json{{"object", id.value}, {"strategy", "skeleton"}}).ok);
    const ObjectId vector = env.project.findEmbroidery(id)->source_vector;
    const auto before = env.project.findObject(vector)->paths;
    REQUIRE(before.front().holes.size() == 1);
    const auto r = env.run("improve_satins", json::object());
    REQUIRE(r.ok);
    REQUIRE(r.result["changed"].size() == 1);
    CHECK(r.result["changed"][0]["contour_changed"] == true);
    const auto& after = env.project.findObject(vector)->paths;
    CHECK(after != before);
    double area = 0.0;
    for (const auto& piece : after) {
        area += geometry::path_set_area_um2(piece);
    }
    CHECK(area > 0.98 * geometry::path_set_area_um2(before.front())); // rien n'est perdu
    env.stack.undo(env.project);
    CHECK(env.project.findObject(vector)->paths == before);
}

TEST_CASE("improve_satins nomme les formes sans point et ne les convertit que sur demande",
          "[project_ops][geometry][auto_satin][improve_satins]") {
    Env env;
    // Courbe guide restee loin de la forme (projet mis a l'echelle par une ancienne version) : le
    // satin ne coud rien, et un guide pose a la main n'est jamais remplace.
    document::AutoSatinParams empty;
    empty.strategy = document::AutoSatinStrategy::Guided;
    document::AutoSatinGuide guide;
    guide.absolute = true;
    guide.path = {{Micrometers{-90'000}, Micrometers{-90'000}},
                  {Micrometers{-80'000}, Micrometers{-80'000}}};
    guide.anchor = guide.path.front();
    empty.guides = {guide};
    const auto add_satin = [&](const json& points, const document::AutoSatinParams& params) {
        REQUIRE(env.run("add_shape", json{{"points_mm", points}}).ok);
        auto& object = env.project.embroidery_objects.back();
        object.params = params;
        return object.id;
    };
    const auto params_of = [&](ObjectId id) { return env.project.findEmbroidery(id)->params; };
    const ObjectId band = add_satin(json{{20, 0}, {40, 0}, {40, 4}, {20, 4}}, {});
    const ObjectId fillet = add_satin(json{{0, 0}, {4, 0}, {4, 0.25}, {0, 0.25}}, empty);
    const ObjectId patch = add_satin(json{{0, 10}, {5, 10}, {5, 15}, {0, 15}}, empty);
    const document::StitchParams satin = empty;

    const auto told = env.run("improve_satins", json::object());
    REQUIRE(told.ok);
    INFO(told.result.dump());
    const auto& unsuited = told.result["unsuited"];
    REQUIRE(unsuited.size() == 2);
    CHECK(unsuited[0]["id"] == fillet.value);
    CHECK(unsuited[0]["reason"] == "no_stitches");
    CHECK(unsuited[0]["suggested"] == "running");
    CHECK(unsuited[0]["converted"] == false);
    CHECK(unsuited[1]["id"] == patch.value);
    CHECK(unsuited[1]["suggested"] == "tatami"); // son contour ne le couvre pas
    CHECK((params_of(fillet) == satin && params_of(patch) == satin));

    REQUIRE(env.run("improve_satins", json{{"convert_unsuited", true}}).ok);
    CHECK(std::holds_alternative<document::RunningStitchParams>(params_of(fillet)));
    CHECK(std::holds_alternative<document::TatamiParams>(params_of(patch)));
    CHECK(params_of(band) == document::StitchParams{document::AutoSatinParams{}});
    env.stack.undo(env.project);
    CHECK((params_of(fillet) == satin && params_of(patch) == satin));
    CHECK_FALSE(env.run("improve_satins", json{{"convert_unsuited", "oui"}}).ok);
}

TEST_CASE("un satin tres casse a un tatami de repli, pas un satin sain ni guide a la main",
          "[project_ops][auto_satin][improve_satins]") {
    Env env;
    const json cross{{0, 4},  {4, 4}, {4, 0},  {7, 0},  {7, 4}, {11, 4},
                     {11, 7}, {7, 7}, {7, 11}, {4, 11}, {4, 7}, {0, 7}};
    REQUIRE(env.run("add_shape", json{{"points_mm", cross}}).ok);
    auto& object = env.project.embroidery_objects.back();
    document::AutoSatinParams params; // le squelette y casse la direction des fils
    params.spacing = Micrometers{350};
    object.params = params;
    const document::VectorObject original = *env.project.findObject(object.source_vector);
    const auto judge = [&] {
        const auto sequence = stitch_generation::effective_sequence(env.project);
        REQUIRE(sequence);
        return project_ops::plan_satin_fallback(
            env.project, object, stitch::commands_by_object(*sequence)[object.id.value], original);
    };
    const auto fallback = judge();
    REQUIRE((fallback && fallback->instead));
    CHECK_FALSE(fallback->no_stitches);
    const auto* tatami = std::get_if<document::TatamiParams>(&*fallback->instead);
    REQUIRE(tatami != nullptr);
    CHECK(tatami->row_spacing == Micrometers{350});
    CHECK(tatami->inset.value == 0);

    const auto better = project_ops::plan_satin_improvement(env.project, object);
    REQUIRE((better && *better));
    object.params = (*better)->params;
    if ((*better)->restored_contour) {
        env.project.findObject(object.source_vector)->paths = *(*better)->restored_contour;
    }
    CHECK_FALSE(judge());

    document::AutoSatinGuide guide;
    guide.anchor = {Micrometers{5500}, Micrometers{5500}};
    params.guides = {guide};
    object.params = params;
    CHECK_FALSE(judge());
}

TEST_CASE("le tatami de repli recoit un contour quand ses rangees laissent des creux au bord",
          "[project_ops][auto_satin][improve_satins]") {
    Env env;
    // Deux anneaux carres qui se touchent : jonctions partout, bords fins dans deux directions.
    const json rings{{0, 0},     {8, 0},     {8, 5},     {0, 5},     {0, 0.7},
                     {0.7, 0.7}, {0.7, 4.3}, {3.6, 4.3}, {3.6, 0.7}, {4.3, 0.7},
                     {4.3, 4.3}, {7.3, 4.3}, {7.3, 0.6}, {0, 0.6}};
    REQUIRE(env.run("add_shape", json{{"points_mm", rings}}).ok);
    auto& object = env.project.embroidery_objects.back();
    object.params = document::AutoSatinParams{};
    const auto& shape = *env.project.findObject(object.source_vector);
    const auto sequence = stitch_generation::effective_sequence(env.project);
    REQUIRE(sequence);
    const auto fallback = project_ops::plan_satin_fallback(
        env.project, object, stitch::commands_by_object(*sequence)[object.id.value], shape);
    REQUIRE((fallback && fallback->instead));
    CHECK(std::get<document::TatamiParams>(*fallback->instead).edge_outline);
}

TEST_CASE("un bord irregulier voulu n'est pas mesure comme un trou",
          "[project_ops][geometry][auto_satin][improve_satins]") {
    Env env;
    const ObjectId id = add_rect(env, 0, 0, 30, 6);
    REQUIRE(env.run("auto_satin", json{{"object", id.value}, {"strategy", "parallel_sweep"}}).ok);
    auto& params = std::get<document::AutoSatinParams>(env.project.findEmbroidery(id)->params);
    params.jagged = document::SatinJagged::Both;
    params.jagged_amplitude = Micrometers{1500};
    CHECK(env.run("improve_satins", json::object()).result["changed"].empty());
}

TEST_CASE("auto_satin directional strategy sews the imposed bars, refuses without bars",
          "[project_ops][geometry][auto_satin][satin_dir]") {
    // SATIN-DIR-01 L2 : bande 30 x 4 mm centrée (bords y = -2 et 2 mm).
    Env env;
    const ObjectId obj = add_rect(env, 0, 0, 30, 4);
    const auto bar = [](double x0, double x1) {
        return json{{"anchor_mm", json::array({x0, -2})}, {"bar_end_mm", json::array({x1, 2})}};
    };
    // Sans barreau : refus nommé, rien n'est modifié.
    const auto depth = env.stack.undoNames().size();
    const auto none =
        env.run("auto_satin", json{{"object", obj.value}, {"strategy", "directional_satin"}});
    CHECK_FALSE(none.ok);
    CHECK(env.stack.undoNames().size() == depth);

    const auto ok =
        env.run("auto_satin", json{{"object", obj.value},
                                   {"strategy", "directional_satin"},
                                   {"guides", json::array({bar(-10, -6), bar(0, 0), bar(10, 6)})}});
    INFO(ok.error.message);
    REQUIRE(ok.ok);
    CHECK(ok.result["strategy"] == "directional_satin");
    CHECK(ok.result["columns"].get<int>() == 1);
    CHECK(ok.result["coverage_ratio"].get<double>() > 0.98);
    const auto& params =
        std::get<document::AutoSatinParams>(env.project.findEmbroidery(obj)->params);
    CHECK(params.strategy == document::AutoSatinStrategy::Directional);
    REQUIRE(params.guides.size() == 3);
    auto sequence = stitch_generation::effective_sequence(env.project);
    REQUIRE(sequence.has_value());
    // Les extrémités du barreau central (0, -2) et (0, 2) sont réellement cousues.
    bool low = false, high = false;
    for (const auto& c : sequence->commands) {
        if (c.type == stitch::CommandType::Stitch && c.pass == stitch::StitchPass::TopStitch &&
            c.pos.x.value == 0) {
            low = low || c.pos.y.value == -2'000;
            high = high || c.pos.y.value == 2'000;
        }
    }
    CHECK(low);
    CHECK(high);
}

TEST_CASE("inspect publishes the emitted thread orientation of satins only",
          "[project_ops][inspect][thread_orientation]") {
    // SATIN-RECETTE-01 L0 : un auto-satin droit tourne à ~0°/mm ; un tatami n'a pas de bloc.
    Env env;
    const ObjectId band = add_rect(env, 0, 0, 30, 4);
    REQUIRE(env.run("auto_satin", json{{"object", band.value}}).ok);
    const ObjectId fill = add_rect(env, 0, 20, 20, 20);
    const auto text = project_ops::inspect_project_json(env.project);
    REQUIRE(text.has_value());
    const json doc = json::parse(*text);
    bool satin_seen = false;
    for (const auto& o : doc["embroidery_objects"]) {
        if (o["id"] == band.value) {
            satin_seen = true;
            const auto& orientation = o["stitches"]["orientation"];
            REQUIRE(orientation.is_object());
            CHECK(orientation["threads"].get<int>() > 20);
            CHECK(orientation["p95_deg_per_mm"].get<double>() < 5.0);
            CHECK(orientation["over_15_deg_per_mm"].get<int>() == 0);
        } else if (o["id"] == fill.value) {
            CHECK_FALSE(o["stitches"].contains("orientation"));
        }
    }
    CHECK(satin_seen);
}
