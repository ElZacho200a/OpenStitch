// SPDX-License-Identifier: Apache-2.0
// Opérations de forme, de transformation, de fusion/découpe et d'auto-satin du moteur
// piloté sans IHM. Chaque opération construit UNE `commands::ICommand` (annulable en un pas)
// avec les fabriques existantes ; aucun algorithme géométrique n'est réimplémenté ici.
// Repère des arguments : millimètres, centre du canevas, Y vers le haut ; conversion en
// micromètres entiers à la frontière uniquement.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "carry_settings.hpp"
#include "op_registry.hpp"
#include "openstitch/auto_satin/skeleton_satin.hpp"
#include "openstitch/autodigitize/fill_angle.hpp"
#include "openstitch/commands/composite_command.hpp"
#include "openstitch/commands/project_commands.hpp"
#include "openstitch/commands/satin_guide_follow.hpp"
#include "openstitch/commands/transform_ops.hpp"
#include "openstitch/commands/vector_ops.hpp"
#include "openstitch/document/shape_kind.hpp"
#include "openstitch/geometry/path.hpp"
#include "openstitch/geometry/polyline.hpp"
#include "openstitch/geometry/primitives.hpp"
#include "openstitch/project_ops/auto_satin_service.hpp"
#include "openstitch/project_ops/satin_dir_guides.hpp"
#include "openstitch/stitch/sequence.hpp"
#include "openstitch/stitch_analysis/uncovered_pockets.hpp"
#include "openstitch/stitch_generation/directional_fill.hpp"
#include "openstitch/stitch_generation/overrides.hpp"

namespace openstitch::project_ops::detail {

namespace {

using nlohmann::json;

// Coordonnée maximale acceptée en argument (mm) : très au-delà de tout cadre de broderie, très
// en deçà du dépassement du `int32` de µm.
constexpr double kMaxCoordMm = 1000.0;
// Borne des coordonnées résultantes d'une transformation (µm), marge sous 2^31.
constexpr double kMaxResultUm = 2.0e9;
constexpr std::size_t kMaxPolygonPoints = 2000;
constexpr double kMinPolygonAreaMm2 = 0.01;

OpStatus usage(std::string message, std::string hint = {}) {
    return OpStatus::failure(code::kUsage, std::move(message), std::move(hint));
}

OpStatus out_of_range(std::string message, std::string hint = {}) {
    return OpStatus::failure(code::kOutOfRange, std::move(message), std::move(hint));
}

OpStatus refused(std::string message, std::string hint = {}) {
    return OpStatus::failure(code::kRefused, std::move(message), std::move(hint));
}

// --- Lecture d'arguments --------------------------------------------------------------

// Nombre fini dans [lo ; hi] ; `present` indique si la clé existe.
OpStatus read_number(const OpContext& ctx, const char* key, double lo, double hi, bool required,
                     double& out, bool& present) {
    present = false;
    const auto it = ctx.args.find(key);
    if (it == ctx.args.end() || it->is_null()) {
        if (required) {
            return usage(std::string("argument « ") + key + " » obligatoire (nombre)");
        }
        return OpStatus::success();
    }
    if (!it->is_number()) {
        return usage(std::string("argument « ") + key + " » : un nombre est attendu");
    }
    const double v = it->get<double>();
    if (!std::isfinite(v) || v < lo || v > hi) {
        return out_of_range(std::string("argument « ") + key + " » = " + std::to_string(v) +
                                " hors plage [" + std::to_string(lo) + " ; " + std::to_string(hi) +
                                "]",
                            "");
    }
    out = v;
    present = true;
    return OpStatus::success();
}

OpStatus point_from(const json& j, const std::string& what, Vec2um& out) {
    if (!j.is_array() || j.size() != 2 || !j[0].is_number() || !j[1].is_number()) {
        return usage(what + " : un point [x, y] en millimètres est attendu");
    }
    const double x = j[0].get<double>();
    const double y = j[1].get<double>();
    if (!std::isfinite(x) || !std::isfinite(y) || std::abs(x) > kMaxCoordMm ||
        std::abs(y) > kMaxCoordMm) {
        return out_of_range(what + " : coordonnées hors plage [-" +
                            std::to_string(static_cast<int>(kMaxCoordMm)) + " ; " +
                            std::to_string(static_cast<int>(kMaxCoordMm)) + "] mm");
    }
    out = Vec2um{to_micrometers(Millimeters{x}), to_micrometers(Millimeters{y})};
    return OpStatus::success();
}

OpStatus read_point(const OpContext& ctx, const char* key, bool required, Vec2um& out,
                    bool& present) {
    present = false;
    const auto it = ctx.args.find(key);
    if (it == ctx.args.end() || it->is_null()) {
        if (required) {
            return usage(std::string("argument « ") + key + " » obligatoire : [x, y] en mm");
        }
        return OpStatus::success();
    }
    auto st = point_from(*it, std::string("argument « ") + key + " »", out);
    present = st.ok;
    return st;
}

OpStatus read_point_array(const json& value, const std::string& label, std::size_t min_count,
                          std::size_t max_count, std::vector<Vec2um>& out) {
    if (!value.is_array()) {
        return usage(label + " : tableau de points [x, y] attendu");
    }
    if (value.size() < min_count) {
        return usage(label + " : au moins " + std::to_string(min_count) + " points sont requis (" +
                     std::to_string(value.size()) + " donné(s))");
    }
    if (value.size() > max_count) {
        return out_of_range(label + " : au plus " + std::to_string(max_count) + " points");
    }
    out.clear();
    out.reserve(value.size());
    for (std::size_t i = 0; i < value.size(); ++i) {
        Vec2um p;
        const auto st = point_from(value[i], label + "[" + std::to_string(i) + "]", p);
        if (!st.ok) {
            return st;
        }
        out.push_back(p);
    }
    return OpStatus::success();
}

OpStatus read_points(const OpContext& ctx, const char* key, std::size_t min_count,
                     std::size_t max_count, std::vector<Vec2um>& out) {
    const auto it = ctx.args.find(key);
    if (it == ctx.args.end()) {
        return usage(std::string("argument « ") + key +
                     " » obligatoire : tableau de points [x, y]");
    }
    return read_point_array(*it, key, min_count, max_count, out);
}

OpStatus read_enum(const OpContext& ctx, const char* key,
                   std::initializer_list<const char*> allowed, bool required, std::string& out,
                   bool& present) {
    present = false;
    const auto it = ctx.args.find(key);
    std::string list;
    for (const char* a : allowed) {
        list += (list.empty() ? "" : "|");
        list += a;
    }
    if (it == ctx.args.end() || it->is_null()) {
        if (required) {
            return usage(std::string("argument « ") + key + " » obligatoire (" + list + ")");
        }
        return OpStatus::success();
    }
    if (!it->is_string()) {
        return usage(std::string("argument « ") + key + " » : texte attendu (" + list + ")");
    }
    const std::string v = it->get<std::string>();
    for (const char* a : allowed) {
        if (v == a) {
            out = v;
            present = true;
            return OpStatus::success();
        }
    }
    return out_of_range(std::string("argument « ") + key + " » = « " + v + " » inconnu",
                        "valeurs : " + list);
}

// « #RRGGBB » ou « RRGGBB » strict.
OpStatus read_rgb(const OpContext& ctx, std::array<std::uint8_t, 3>& out, bool& present) {
    present = false;
    const auto it = ctx.args.find("rgb");
    if (it == ctx.args.end() || it->is_null()) {
        return OpStatus::success();
    }
    if (!it->is_string()) {
        return usage("argument « rgb » : texte « #RRGGBB » attendu");
    }
    std::string s = it->get<std::string>();
    if (!s.empty() && s.front() == '#') {
        s.erase(s.begin());
    }
    const auto hex = [](char c) -> int {
        if (c >= '0' && c <= '9') {
            return c - '0';
        }
        if (c >= 'a' && c <= 'f') {
            return c - 'a' + 10;
        }
        if (c >= 'A' && c <= 'F') {
            return c - 'A' + 10;
        }
        return -1;
    };
    if (s.size() != 6) {
        return usage("argument « rgb » = « " + it->get<std::string>() +
                     " » : format #RRGGBB attendu");
    }
    for (std::size_t i = 0; i < 3; ++i) {
        const int hi = hex(s[2 * i]);
        const int lo = hex(s[2 * i + 1]);
        if (hi < 0 || lo < 0) {
            return usage("argument « rgb » = « " + it->get<std::string>() +
                         " » : format #RRGGBB attendu");
        }
        out[i] = static_cast<std::uint8_t>(hi * 16 + lo);
    }
    present = true;
    return OpStatus::success();
}

OpStatus read_name(const OpContext& ctx, std::string& out, bool& present) {
    present = false;
    const auto it = ctx.args.find("name");
    if (it == ctx.args.end() || it->is_null()) {
        return OpStatus::success();
    }
    if (!it->is_string() || it->get<std::string>().empty() || it->get<std::string>().size() > 128) {
        return usage("argument « name » : texte de 1 à 128 caractères attendu");
    }
    out = it->get<std::string>();
    present = true;
    return OpStatus::success();
}

// --- Cible d'une opération ------------------------------------------------------------

struct Target {
    ObjectId embroidery{};
    ObjectId vector{};
    commands::BoundsUm bounds;
};

// Objet de broderie `key` -> son objet vectoriel source (et sa boîte englobante).
OpStatus resolve_target(const OpContext& ctx, const char* key, Target& out) {
    const document::EmbroideryObject* emb = nullptr;
    auto st = require_embroidery(ctx, key, emb);
    if (!st.ok) {
        return st;
    }
    const auto* vec = ctx.project.findObject(emb->source_vector);
    if (vec == nullptr) {
        return OpStatus::failure(code::kUnknownObject,
                                 "l'objet de broderie " + std::to_string(emb->id.value) +
                                     " n'a pas d'objet vectoriel source",
                                 "projet incohérent : voir `project check`");
    }
    const auto bounds = commands::objects_bounds(ctx.project, {vec->id});
    if (!bounds) {
        return refused("l'objet " + std::to_string(emb->id.value) + " n'a aucune géométrie");
    }
    out.embroidery = emb->id;
    out.vector = vec->id;
    out.bounds = *bounds;
    return OpStatus::success();
}

// Comme `resolve_target`, mais accepte aussi une forme vectorielle pas encore convertie en
// broderie (`embroidery` reste alors invalide) : les opérations purement géométriques (couper,
// déplacer, retourner…) ne doivent pas exiger que la forme soit déjà brodée.
OpStatus resolve_shape_target(const OpContext& ctx, const char* key, Target& out) {
    const auto it = ctx.args.find(key);
    if (it == ctx.args.end() || !it->is_number_unsigned() ||
        ctx.project.findEmbroidery(ObjectId{it->get<std::uint64_t>()}) != nullptr ||
        ctx.project.findObject(ObjectId{it->get<std::uint64_t>()}) == nullptr) {
        return resolve_target(ctx, key, out);
    }
    const ObjectId vector{it->get<std::uint64_t>()};
    const auto bounds = commands::objects_bounds(ctx.project, {vector});
    if (!bounds) {
        return refused("la forme " + std::to_string(vector.value) + " n'a aucune géométrie");
    }
    out.embroidery = {};
    out.vector = vector;
    out.bounds = *bounds;
    return OpStatus::success();
}

// Identifiant rendu dans « id » : l'objet de broderie, sinon la forme vectorielle elle-même.
std::uint64_t shape_id(const Target& target) {
    return target.embroidery.valid() ? target.embroidery.value : target.vector.value;
}

json point_json(Vec2um p) {
    return json::array({to_millimeters(p.x).value, to_millimeters(p.y).value});
}

json bounds_json(const commands::BoundsUm& b) {
    return json{{"min_mm", point_json(b.min)}, {"max_mm", point_json(b.max)}};
}

std::vector<std::uint64_t> embroidery_ids(const document::Project& project) {
    std::vector<std::uint64_t> ids;
    ids.reserve(project.embroidery_objects.size());
    for (const auto& e : project.embroidery_objects) {
        ids.push_back(e.id.value);
    }
    return ids;
}

std::vector<std::uint64_t> vector_ids(const document::Project& project) {
    std::vector<std::uint64_t> ids;
    ids.reserve(project.vector_objects.size());
    for (const auto& v : project.vector_objects) {
        ids.push_back(v.id.value);
    }
    return ids;
}

// Éléments de `after` absents de `before`, dans l'ordre de `after`.
std::vector<std::uint64_t> new_ids(const std::vector<std::uint64_t>& before,
                                   const std::vector<std::uint64_t>& after) {
    std::vector<std::uint64_t> out;
    for (const auto id : after) {
        if (std::find(before.begin(), before.end(), id) == before.end()) {
            out.push_back(id);
        }
    }
    return out;
}

// --- Transformations ------------------------------------------------------------------

// Borne le résultat d'une transformation pour ne jamais déborder le `int32` de µm.
bool transform_in_range(const commands::AffineTransform& t, const commands::BoundsUm& b) {
    const std::array<Vec2um, 4> corners{b.min, b.max, Vec2um{b.min.x, b.max.y},
                                        Vec2um{b.max.x, b.min.y}};
    for (const auto& c : corners) {
        const double dx = static_cast<double>(c.x.value) - t.pivot.x.value;
        const double dy = static_cast<double>(c.y.value) - t.pivot.y.value;
        const double x = t.pivot.x.value + t.m00 * dx + t.m01 * dy + t.translation.x.value;
        const double y = t.pivot.y.value + t.m10 * dx + t.m11 * dy + t.translation.y.value;
        if (std::abs(x) > kMaxResultUm || std::abs(y) > kMaxResultUm) {
            return false;
        }
    }
    return true;
}

OpStatus run_transform(OpContext& ctx, const Target& target, const commands::AffineTransform& tr,
                       const std::string& label) {
    if (!transform_in_range(tr, target.bounds)) {
        return out_of_range(
            "la transformation sortirait l'objet de la plage des coordonnées du modèle");
    }
    auto command = commands::make_transform_command(ctx.project, {target.vector}, tr, label);
    if (!command) {
        return refused("transformation impossible : objet vectoriel introuvable");
    }
    ctx.stack.execute(std::move(command), ctx.project);
    const auto bounds = commands::objects_bounds(ctx.project, {target.vector});
    json result{{"id", shape_id(target)}, {"vector_id", target.vector.value}};
    if (bounds) {
        result["bounds_mm"] = bounds_json(*bounds);
    }
    return OpStatus::success(std::move(result));
}

// Pivot optionnel `center_mm`, sinon centre de la boîte englobante de l'objet.
OpStatus read_pivot(const OpContext& ctx, const Target& target, Vec2um& pivot) {
    bool present = false;
    Vec2um p;
    auto st = read_point(ctx, "center_mm", false, p, present);
    if (!st.ok) {
        return st;
    }
    pivot = present ? p : target.bounds.center();
    return OpStatus::success();
}

OpStatus op_translate(OpContext& ctx) {
    Target target;
    if (auto st = resolve_shape_target(ctx, "object", target); !st.ok) {
        return st;
    }
    double dx = 0.0;
    double dy = 0.0;
    bool present = false;
    if (auto st =
            read_number(ctx, "dx_mm", -2.0 * kMaxCoordMm, 2.0 * kMaxCoordMm, true, dx, present);
        !st.ok) {
        return st;
    }
    if (auto st =
            read_number(ctx, "dy_mm", -2.0 * kMaxCoordMm, 2.0 * kMaxCoordMm, true, dy, present);
        !st.ok) {
        return st;
    }
    const Vec2um delta{to_micrometers(Millimeters{dx}), to_micrometers(Millimeters{dy})};
    return run_transform(ctx, target, commands::AffineTransform::translate(delta), "Déplacer");
}

OpStatus op_rotate(OpContext& ctx) {
    Target target;
    if (auto st = resolve_shape_target(ctx, "object", target); !st.ok) {
        return st;
    }
    double angle_deg = 0.0;
    bool present = false;
    if (auto st = read_number(ctx, "angle_deg", -360.0, 360.0, true, angle_deg, present); !st.ok) {
        return st;
    }
    Vec2um pivot;
    if (auto st = read_pivot(ctx, target, pivot); !st.ok) {
        return st;
    }
    const Angle angle{angle_deg * std::numbers::pi / 180.0};
    return run_transform(ctx, target, commands::AffineTransform::rotation(pivot, angle), "Pivoter");
}

OpStatus op_scale(OpContext& ctx) {
    Target target;
    if (auto st = resolve_shape_target(ctx, "object", target); !st.ok) {
        return st;
    }
    double factor = 1.0;
    bool present = false;
    if (auto st = read_number(ctx, "factor", 0.05, 20.0, true, factor, present); !st.ok) {
        return st;
    }
    Vec2um pivot;
    if (auto st = read_pivot(ctx, target, pivot); !st.ok) {
        return st;
    }
    return run_transform(ctx, target, commands::AffineTransform::scale(pivot, factor),
                         "Mettre à l'échelle");
}

OpStatus op_mirror(OpContext& ctx) {
    Target target;
    if (auto st = resolve_shape_target(ctx, "object", target); !st.ok) {
        return st;
    }
    std::string axis;
    bool present = false;
    if (auto st = read_enum(ctx, "axis", {"horizontal", "vertical"}, true, axis, present); !st.ok) {
        return st;
    }
    Vec2um pivot;
    if (auto st = read_pivot(ctx, target, pivot); !st.ok) {
        return st;
    }
    // « horizontal » = retournement gauche/droite (axe vertical passant par le pivot).
    return run_transform(ctx, target,
                         commands::AffineTransform::mirror(pivot, axis == "horizontal"), "Miroir");
}

// --- Création de formes ---------------------------------------------------------------

// Polygone simple exploitable : sommets consécutifs distincts, aire non dégénérée, aucune
// auto-intersection (arêtes non adjacentes qui se croisent).
OpStatus validate_polygon(const std::vector<Vec2um>& pts) {
    const std::size_t n = pts.size();
    if (n < 3) {
        return usage("un polygone exige au moins 3 sommets");
    }
    for (std::size_t i = 0; i < n; ++i) {
        if (pts[i] == pts[(i + 1) % n]) {
            return refused("polygone invalide : deux sommets consécutifs identiques (sommet " +
                           std::to_string(i) + ")");
        }
    }
    geometry::Path path = geometry::polygon_path(pts);
    const double area_mm2 = std::abs(geometry::signed_area_um2(path)) / 1e6;
    if (area_mm2 < kMinPolygonAreaMm2) {
        return refused("polygone dégénéré : aire " + std::to_string(area_mm2) + " mm² (minimum " +
                       std::to_string(kMinPolygonAreaMm2) + " mm²)");
    }
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = i + 1; j < n; ++j) {
            const bool adjacent = (j == i + 1) || (i == 0 && j == n - 1);
            if (adjacent) {
                continue;
            }
            const std::vector<Vec2um> a{pts[i], pts[(i + 1) % n]};
            const std::vector<Vec2um> b{pts[j], pts[(j + 1) % n]};
            if (geometry::polylines_cross(a, b)) {
                return refused("polygone auto-intersectant (les arêtes " + std::to_string(i) +
                                   " et " + std::to_string(j) + " se croisent)",
                               "ordonner les sommets le long du contour");
            }
        }
    }
    return OpStatus::success();
}

OpStatus op_add_shape(OpContext& ctx) {
    std::string shape;
    bool has_shape = false;
    if (auto st = read_enum(ctx, "shape", {"polygon", "rect", "ellipse"}, false, shape, has_shape);
        !st.ok) {
        return st;
    }
    const bool has_points = ctx.args.contains("points_mm") && !ctx.args.at("points_mm").is_null();
    if (!has_shape) {
        if (!has_points) {
            return usage("préciser « shape » (rect|ellipse|polygon) ou « points_mm »");
        }
        shape = "polygon";
    }

    geometry::Path path;
    std::string default_name;
    if (shape == "polygon") {
        for (const char* forbidden : {"width_mm", "height_mm", "center_mm"}) {
            if (ctx.args.contains(forbidden)) {
                return usage(std::string("argument « ") + forbidden +
                             " » incompatible avec shape=polygon (utiliser points_mm)");
            }
        }
        std::vector<Vec2um> pts;
        if (auto st = read_points(ctx, "points_mm", 3, kMaxPolygonPoints, pts); !st.ok) {
            return st;
        }
        if (auto st = validate_polygon(pts); !st.ok) {
            return st;
        }
        path = geometry::polygon_path(pts);
        default_name = "Forme";
    } else {
        if (has_points) {
            return usage("argument « points_mm » incompatible avec shape=" + shape +
                         " (utiliser width_mm et height_mm)");
        }
        double w = 0.0;
        double h = 0.0;
        bool present = false;
        if (auto st = read_number(ctx, "width_mm", 0.1, 2.0 * kMaxCoordMm, true, w, present);
            !st.ok) {
            return st;
        }
        if (auto st = read_number(ctx, "height_mm", 0.1, 2.0 * kMaxCoordMm, true, h, present);
            !st.ok) {
            return st;
        }
        Vec2um center{};
        if (auto st = read_point(ctx, "center_mm", false, center, present); !st.ok) {
            return st;
        }
        const double cx = to_millimeters(center.x).value;
        const double cy = to_millimeters(center.y).value;
        const Vec2um c1{to_micrometers(Millimeters{cx - w / 2.0}),
                        to_micrometers(Millimeters{cy - h / 2.0})};
        const Vec2um c2{to_micrometers(Millimeters{cx + w / 2.0}),
                        to_micrometers(Millimeters{cy + h / 2.0})};
        if (c1.x == c2.x || c1.y == c2.y) {
            return refused("forme dégénérée après arrondi au micromètre");
        }
        path = shape == "rect" ? geometry::rectangle_path(c1, c2) : geometry::ellipse_path(c1, c2);
        default_name = shape == "rect" ? "Rectangle" : "Ellipse";
    }

    std::string stitch_type = "tatami";
    bool present = false;
    if (auto st = read_enum(ctx, "stitch_type", {"tatami", "running", "directional"}, false,
                            stitch_type, present);
        !st.ok) {
        return st;
    }
    std::array<std::uint8_t, 3> rgb{80, 120, 200}; // même teinte par défaut que le bureau
    if (auto st = read_rgb(ctx, rgb, present); !st.ok) {
        return st;
    }
    std::string name = default_name;
    if (auto st = read_name(ctx, name, present); !st.ok) {
        return st;
    }

    document::VectorObject vec;
    vec.id = ctx.project.object_ids.next();
    vec.name = name;
    vec.rgb = rgb;
    vec.paths.push_back(geometry::PathSet{std::move(path), {}});

    document::EmbroideryObject emb;
    emb.id = ctx.project.object_ids.next();
    emb.name = name;
    emb.source_vector = vec.id;
    emb.rgb = rgb;
    emb.intent = document::EmbroideryIntent::ForcedUserChoice; // forme voulue par l'utilisateur
    if (stitch_type == "running") {
        emb.params = document::RunningStitchParams{};
    } else if (stitch_type == "directional") {
        emb.params = stitch_generation::directional_from_tatami(
            document::TatamiParams{}, vec.paths, static_cast<std::uint32_t>(emb.id.value));
    } else {
        document::TatamiParams tatami;
        tatami.angle = autodigitize::fill_angle_for(ctx.project, vec.paths, vec.id);
        emb.params = tatami;
    }

    const ObjectId vec_id = vec.id;
    const ObjectId emb_id = emb.id;
    ctx.stack.execute(std::make_unique<commands::AddObjectBatchCommand>(
                          std::vector<document::VectorObject>{std::move(vec)},
                          std::vector<document::EmbroideryObject>{std::move(emb)},
                          "Ajouter une forme"),
                      ctx.project);
    json result{{"id", emb_id.value}, {"vector_id", vec_id.value}, {"stitch_type", stitch_type}};
    if (const auto b = commands::objects_bounds(ctx.project, {vec_id})) {
        result["bounds_mm"] = bounds_json(*b);
    }
    return OpStatus::success(std::move(result));
}

// --- Barreaux du satin directionnel après une modification du contour (SATIN-DIR-01 L4) -----
// Les commandes qui réécrivent un contour recollent ou invalident elles-mêmes les barreaux
// (`commands::SatinGuideFollower`) ; l'opération en rend compte dans son résultat, sans jamais
// rien corriger de plus : `satin_guides` = {moved, invalidated, message} si un barreau a bougé ou
// se trouve à plus de la tolérance de son nouveau bord.
using BarSnapshot = std::vector<std::pair<ObjectId, std::vector<document::AutoSatinGuide>>>;

BarSnapshot snapshot_bars(const document::Project& project) {
    BarSnapshot out;
    for (const auto& emb : project.embroidery_objects) {
        if (const auto* p = std::get_if<document::AutoSatinParams>(&emb.params)) {
            out.emplace_back(emb.id, p->guides);
        }
    }
    return out;
}

// `touched` : objets vectoriels dont l'opération a changé le contour.
void attach_bar_report(json& result, const document::Project& project, const BarSnapshot& before,
                       const std::vector<ObjectId>& touched) {
    json moved = json::array();
    json invalidated = json::array();
    std::vector<commands::SatinGuideFollowReport> reports;
    for (const auto& emb : project.embroidery_objects) {
        const auto* p = std::get_if<document::AutoSatinParams>(&emb.params);
        const auto* vec = project.findObject(emb.source_vector);
        if (p == nullptr || vec == nullptr ||
            std::find(touched.begin(), touched.end(), emb.source_vector) == touched.end()) {
            continue;
        }
        const auto it = std::find_if(before.begin(), before.end(),
                                     [&](const auto& item) { return item.first == emb.id; });
        commands::SatinGuideFollowReport report{emb.id, {}, {}};
        for (const auto& g : p->guides) {
            if (!g.bar_end || it == before.end()) {
                continue;
            }
            const auto old = std::find_if(
                it->second.begin(), it->second.end(),
                [&](const document::AutoSatinGuide& o) { return o.bar_end && o.id == g.id; });
            if (old != it->second.end() && (old->anchor != g.anchor || old->bar_end != g.bar_end)) {
                report.moved.push_back(g.id.value_or(0U));
                moved.push_back(json{{"object", emb.id.value}, {"guide", g.id.value_or(0U)}});
            }
        }
        for (const std::uint32_t id :
             commands::reassociate_satin_bars(*p, vec->paths).invalidated) {
            report.invalidated.push_back(id);
            invalidated.push_back(json{{"object", emb.id.value}, {"guide", id}});
        }
        if (!report.moved.empty() || !report.invalidated.empty()) {
            reports.push_back(std::move(report));
        }
    }
    if (!moved.empty() || !invalidated.empty()) {
        result["satin_guides"] = json{{"moved", moved},
                                      {"invalidated", invalidated},
                                      {"message", commands::describe_satin_guide_follow(reports)}};
    }
}

OpStatus op_set_geometry(OpContext& ctx) {
    Target target;
    if (auto st = resolve_shape_target(ctx, "object", target); !st.ok) {
        return st;
    }
    bool closed = true;
    if (const auto it = ctx.args.find("closed"); it != ctx.args.end() && !it->is_null()) {
        if (!it->is_boolean()) {
            return usage("argument « closed » : booléen attendu");
        }
        closed = it->get<bool>();
    }
    std::vector<Vec2um> pts;
    if (auto st = read_points(ctx, "points_mm", closed ? 3 : 2, kMaxPolygonPoints, pts); !st.ok) {
        return st;
    }
    if (closed) {
        if (auto st = validate_polygon(pts); !st.ok) {
            return st;
        }
    } else {
        // Ligne ouverte (document/shape_kind.hpp) : aucun objet de broderie qui la suit ne doit
        // demander une surface.
        for (const auto& emb : ctx.project.embroidery_objects) {
            if (emb.source_vector == target.vector && document::stitch_needs_area(emb.params)) {
                return refused("une ligne ouverte ne peut pas porter un remplissage",
                               "changez d'abord le type de points (running, blanket ou motif_run)");
            }
        }
    }
    const auto* source = ctx.project.findObject(target.vector);
    std::size_t dropped_pieces = source->paths.empty() ? 0 : source->paths.size() - 1;
    std::size_t dropped_holes = 0;
    for (const auto& set : source->paths) {
        dropped_holes += set.holes.size();
    }
    std::vector<geometry::PathSet> paths;
    geometry::Path outline;
    if (closed) {
        outline = geometry::polygon_path(pts);
    } else {
        outline.closed = false;
        for (const Vec2um& p : pts) {
            outline.nodes.push_back(
                geometry::PathNode{p, geometry::NodeType::Corner, std::nullopt, std::nullopt});
        }
    }
    paths.push_back(geometry::PathSet{std::move(outline), {}});
    const BarSnapshot bars_before = snapshot_bars(ctx.project);
    ctx.stack.execute(std::make_unique<commands::SetVectorPathsCommand>(
                          target.vector, std::move(paths), "Remplacer le contour"),
                      ctx.project);
    json result{{"id", shape_id(target)},
                {"vector_id", target.vector.value},
                {"dropped_pieces", dropped_pieces},
                {"dropped_holes", dropped_holes}};
    attach_bar_report(result, ctx.project, bars_before, {target.vector});
    if (const auto b = commands::objects_bounds(ctx.project, {target.vector})) {
        result["bounds_mm"] = bounds_json(*b);
    }
    return OpStatus::success(std::move(result));
}

// --- Duplication, fusion, découpe -----------------------------------------------------

OpStatus op_duplicate(OpContext& ctx) {
    Target target;
    if (auto st = resolve_shape_target(ctx, "object", target); !st.ok) {
        return st;
    }
    Vec2um offset{};
    bool present = false;
    if (auto st = read_point(ctx, "offset_mm", true, offset, present); !st.ok) {
        return st;
    }
    // Rang de l'objet visé parmi les broderies qui partagent son vecteur (ordre du document).
    std::size_t rank = 0;
    for (const auto& e : ctx.project.embroidery_objects) {
        if (e.source_vector == target.vector) {
            if (e.id == target.embroidery) {
                break;
            }
            ++rank;
        }
    }
    const auto fragment = commands::collect_fragment(ctx.project, {target.vector});
    if (fragment.empty()) {
        return refused("rien à dupliquer : fragment vide");
    }
    auto paste = commands::make_paste_command(ctx.project, fragment, offset, "Dupliquer");
    if (!paste.command || paste.pasted.empty()) {
        return refused("duplication impossible");
    }
    const ObjectId new_vector = paste.pasted.front();
    ctx.stack.execute(std::move(paste.command), ctx.project);

    std::vector<std::uint64_t> created;
    for (const auto& e : ctx.project.embroidery_objects) {
        if (e.source_vector == new_vector) {
            created.push_back(e.id.value);
        }
    }
    // Une forme pas encore convertie se duplique en forme seule, sans objet de broderie.
    if (created.empty() && target.embroidery.valid()) {
        return OpStatus::failure(code::kInternal, "duplication sans objet de broderie résultant");
    }
    const std::uint64_t main_id =
        created.empty() ? new_vector.value : created[std::min(rank, created.size() - 1)];
    json result{{"id", main_id}, {"vector_id", new_vector.value}, {"created", created}};
    if (const auto b = commands::objects_bounds(ctx.project, {new_vector})) {
        result["bounds_mm"] = bounds_json(*b);
    }
    return OpStatus::success(std::move(result));
}

OpStatus op_merge(OpContext& ctx) {
    const auto it = ctx.args.find("objects");
    if (it == ctx.args.end() || !it->is_array()) {
        return usage(
            "argument « objects » obligatoire : tableau d'identifiants d'objets de broderie");
    }
    if (it->size() < 2 || it->size() > 1000) {
        return usage("argument « objects » : entre 2 et 1000 objets (" +
                     std::to_string(it->size()) + " donné(s))");
    }
    std::string mode_name = "union";
    bool present = false;
    if (auto st = read_enum(ctx, "mode", {"union", "subtract", "intersect", "exclude"}, false,
                            mode_name, present);
        !st.ok) {
        return st;
    }
    // Écart maximal soudé par l'union entre formes juxtaposées (vectorisation : fentes de
    // quelques dixièmes de millimètre entre régions voisines).
    double weld_mm = 0.3;
    if (auto st = read_number(ctx, "weld_mm", 0.0, 5.0, false, weld_mm, present); !st.ok) {
        return st;
    }
    std::vector<ObjectId> vectors;
    std::vector<std::uint64_t> seen;
    for (std::size_t i = 0; i < it->size(); ++i) {
        const auto& item = (*it)[i];
        if (!item.is_number_unsigned()) {
            return usage("objects[" + std::to_string(i) + "] : identifiant entier attendu");
        }
        const std::uint64_t id = item.get<std::uint64_t>();
        // Objet de broderie ou forme vectorielle pas encore convertie.
        const ObjectId vector = shape_vector_of(ctx.project, id);
        if (!vector.valid()) {
            return OpStatus::failure(code::kUnknownObject,
                                     "objet " + std::to_string(id) +
                                         " introuvable (ni broderie ni forme vectorielle)",
                                     "voir `project inspect --json` pour les identifiants");
        }
        if (std::find(seen.begin(), seen.end(), vector.value) != seen.end()) {
            return refused(
                "l'objet " + std::to_string(id) +
                " apparaît deux fois ou partage son contour avec un autre objet de la liste");
        }
        seen.push_back(vector.value);
        vectors.push_back(vector);
    }
    commands::BooleanOp op = commands::BooleanOp::Union;
    if (mode_name == "subtract") {
        op = commands::BooleanOp::Subtract;
    } else if (mode_name == "intersect") {
        op = commands::BooleanOp::Intersect;
    } else if (mode_name == "exclude") {
        op = commands::BooleanOp::Exclude;
    }

    const auto before_emb = embroidery_ids(ctx.project);
    const BarSnapshot bars_before = snapshot_bars(ctx.project);
    auto made = commands::make_boolean_command(
        ctx.project, op, vectors,
        Micrometers{static_cast<std::int32_t>(std::lround(weld_mm * 1000.0))});
    if (!made.command) {
        return refused(made.error.empty() ? "fusion impossible" : made.error);
    }
    ctx.stack.execute(std::move(made.command), ctx.project);

    // Objet conservé : le premier vecteur d'entrée qui existe encore.
    ObjectId kept_vector{};
    for (const auto v : vectors) {
        if (ctx.project.findObject(v) != nullptr) {
            kept_vector = v;
            break;
        }
    }
    json result = json::object();
    const auto after_emb = embroidery_ids(ctx.project);
    std::vector<std::uint64_t> removed;
    for (const auto id : before_emb) {
        if (std::find(after_emb.begin(), after_emb.end(), id) == after_emb.end()) {
            removed.push_back(id);
        }
    }
    result["removed"] = removed;
    result["resulting_objects"] = made.resulting_objects;
    if (kept_vector.valid()) {
        result["vector_id"] = kept_vector.value;
        for (const auto& e : ctx.project.embroidery_objects) {
            if (e.source_vector == kept_vector) {
                result["id"] = e.id.value;
                break;
            }
        }
        if (const auto b = commands::objects_bounds(ctx.project, {kept_vector})) {
            result["bounds_mm"] = bounds_json(*b);
        }
        attach_bar_report(result, ctx.project, bars_before, {kept_vector});
    }
    return OpStatus::success(std::move(result));
}

// Résultat commun de split / break_apart : objets créés (diff des identifiants).
OpStatus pieces_result(const OpContext& ctx, const Target& target,
                       const std::vector<std::uint64_t>& before_emb,
                       const std::vector<std::uint64_t>& before_vec) {
    const auto created = new_ids(before_emb, embroidery_ids(ctx.project));
    const auto created_vec = new_ids(before_vec, vector_ids(ctx.project));
    json result{{"original", shape_id(target)}, {"created", created}, {"vector_ids", created_vec}};
    if (!created.empty()) {
        result["id"] = created.front();
    } else if (!created_vec.empty()) {
        result["id"] = created_vec.front(); // forme non convertie : seuls des vecteurs naissent
    }
    return OpStatus::success(std::move(result));
}

OpStatus op_split(OpContext& ctx) {
    Target target;
    if (auto st = resolve_shape_target(ctx, "object", target); !st.ok) {
        return st;
    }
    std::vector<Vec2um> line;
    if (auto st = read_points(ctx, "line_mm", 2, 2, line); !st.ok) {
        return st;
    }
    if (length_um(line[1] - line[0]) < 10.0) {
        return refused("ligne de coupe dégénérée : les deux points sont (quasi) confondus");
    }
    const auto before_emb = embroidery_ids(ctx.project);
    const auto before_vec = vector_ids(ctx.project);
    auto made = commands::make_split_command(ctx.project, {target.vector}, line[0], line[1]);
    if (!made.command) {
        return refused(made.error.empty() ? "découpe impossible" : made.error);
    }
    ctx.stack.execute(std::move(made.command), ctx.project);
    return pieces_result(ctx, target, before_emb, before_vec);
}

// Coupe en tracé libre : même résultat que `split`, le long d'une polyligne (couteau main levée).
OpStatus op_split_path(OpContext& ctx) {
    Target target;
    if (auto st = resolve_shape_target(ctx, "object", target); !st.ok) {
        return st;
    }
    std::vector<Vec2um> path;
    if (auto st = read_points(ctx, "path_mm", 2, 2000, path); !st.ok) {
        return st;
    }
    double length = 0.0;
    for (std::size_t i = 1; i < path.size(); ++i) {
        length += length_um(path[i] - path[i - 1]);
    }
    if (length < 10.0) {
        return refused("tracé de coupe dégénéré : les points sont (quasi) confondus");
    }
    const auto before_emb = embroidery_ids(ctx.project);
    const auto before_vec = vector_ids(ctx.project);
    auto made = commands::make_polyline_split_command(ctx.project, {target.vector}, path);
    if (!made.command) {
        return refused(made.error.empty() ? "découpe impossible" : made.error);
    }
    ctx.stack.execute(std::move(made.command), ctx.project);
    return pieces_result(ctx, target, before_emb, before_vec);
}

OpStatus op_break_apart(OpContext& ctx) {
    Target target;
    if (auto st = resolve_shape_target(ctx, "object", target); !st.ok) {
        return st;
    }
    const auto before_emb = embroidery_ids(ctx.project);
    const auto before_vec = vector_ids(ctx.project);
    auto made = commands::make_break_apart_command(ctx.project, target.vector);
    if (!made.command) {
        return refused(made.error.empty() ? "séparation impossible" : made.error);
    }
    ctx.stack.execute(std::move(made.command), ctx.project);
    return pieces_result(ctx, target, before_emb, before_vec);
}

OpStatus op_remove_holes(OpContext& ctx) {
    Target target;
    if (auto st = resolve_shape_target(ctx, "object", target); !st.ok) {
        return st;
    }
    double max_area_mm2 = 0.0;
    bool present = false;
    if (auto st = read_number(ctx, "max_area_mm2", 0.0001, 1.0e6, false, max_area_mm2, present);
        !st.ok) {
        return st;
    }
    auto made = commands::make_remove_holes_command(ctx.project, {target.vector},
                                                    present ? max_area_mm2 * 1.0e6 : 0.0);
    if (!made.command) {
        return refused(made.error.empty() ? "aucun trou à retirer" : made.error);
    }
    const std::size_t removed = made.resulting_objects;
    const BarSnapshot bars_before = snapshot_bars(ctx.project);
    ctx.stack.execute(std::move(made.command), ctx.project);
    json result{
        {"id", shape_id(target)}, {"vector_id", target.vector.value}, {"holes_removed", removed}};
    attach_bar_report(result, ctx.project, bars_before, {target.vector});
    return OpStatus::success(std::move(result));
}

OpStatus op_fill_block_holes(OpContext& ctx) {
    const auto it = ctx.args.find("objects");
    if (it == ctx.args.end() || !it->is_array()) {
        return usage(
            "argument « objects » obligatoire : tableau d'identifiants d'objets de broderie");
    }
    if (it->empty() || it->size() > 1000) {
        return usage("argument « objects » : entre 1 et 1000 objets (" +
                     std::to_string(it->size()) + " donné(s))");
    }
    std::vector<ObjectId> vectors;
    for (std::size_t i = 0; i < it->size(); ++i) {
        const auto& item = (*it)[i];
        if (!item.is_number_unsigned()) {
            return usage("objects[" + std::to_string(i) + "] : identifiant entier attendu");
        }
        const std::uint64_t id = item.get<std::uint64_t>();
        const auto* emb = ctx.project.findEmbroidery(ObjectId{id});
        if (emb == nullptr) {
            return OpStatus::failure(code::kUnknownObject,
                                     "objet de broderie " + std::to_string(id) + " introuvable",
                                     "voir `project inspect --json` pour les identifiants");
        }
        if (std::find(vectors.begin(), vectors.end(), emb->source_vector) == vectors.end()) {
            vectors.push_back(emb->source_vector);
        }
    }
    stitch_analysis::UncoveredPocketOptions options;
    double gap_mm = 0.0;
    bool present = false;
    if (auto st = read_number(ctx, "closing_gap_mm", 0.0, 20.0, false, gap_mm, present); !st.ok) {
        return st;
    }
    if (present) {
        options.closing_gap = Micrometers{static_cast<std::int32_t>(std::lround(gap_mm * 1000.0))};
    }
    double max_area_mm2 = 0.0;
    if (auto st = read_number(ctx, "max_area_mm2", 0.0001, 1.0e6, false, max_area_mm2, present);
        !st.ok) {
        return st;
    }
    if (present) {
        options.max_area_um2 = max_area_mm2 * 1.0e6;
    }

    const auto sequence = stitch_generation::effective_sequence(ctx.project);
    if (!sequence) {
        return refused(sequence.error().message);
    }
    const auto pockets =
        stitch_analysis::find_uncovered_pockets(ctx.project, *sequence, vectors, options);
    if (!pockets) {
        return refused(pockets.error().message);
    }
    const std::size_t found = pockets->size();
    const auto before_emb = embroidery_ids(ctx.project);
    auto made = commands::make_fill_pockets_command(ctx.project, vectors, *pockets);
    if (!made.command) {
        return refused(made.error.empty() ? "aucun vide à combler" : made.error);
    }
    const std::size_t filled = made.resulting_objects;
    ctx.stack.execute(std::move(made.command), ctx.project);
    std::vector<std::uint64_t> created;
    for (const auto id : embroidery_ids(ctx.project)) {
        if (std::find(before_emb.begin(), before_emb.end(), id) == before_emb.end()) {
            created.push_back(id);
        }
    }
    return OpStatus::success(
        json{{"pockets_found", found}, {"pockets_filled", filled}, {"created", created}});
}

// --- Auto-satin -----------------------------------------------------------------------

// Angle modulo pi ramené dans (-pi/2 ; pi/2], comme le bureau.
double wrap_half_pi(double a) {
    a = std::fmod(a, std::numbers::pi);
    if (a > std::numbers::pi / 2.0) {
        a -= std::numbers::pi;
    } else if (a <= -std::numbers::pi / 2.0) {
        a += std::numbers::pi;
    }
    return a;
}

OpStatus read_guides(const OpContext& ctx, std::vector<document::AutoSatinGuide>& out) {
    const auto it = ctx.args.find("guides");
    if (it == ctx.args.end() || it->is_null()) {
        return OpStatus::success();
    }
    if (!it->is_array()) {
        return usage("argument « guides » : tableau de guides {path_mm} ou {anchor_mm, angle_deg}");
    }
    if (it->size() > 64) {
        return out_of_range("argument « guides » : au plus 64 guides");
    }
    for (std::size_t i = 0; i < it->size(); ++i) {
        const auto& g = (*it)[i];
        const std::string where = "guides[" + std::to_string(i) + "]";
        if (!g.is_object()) {
            return usage(where + " : objet guide attendu");
        }
        for (const auto& [key, value] : g.items()) {
            (void)value;
            if (key != "anchor_mm" && key != "angle_deg" && key != "absolute" && key != "path_mm" &&
                key != "bar_end_mm" && key != "id" && key != "origin" && key != "terminal") {
                return usage(where + " : clé inconnue « " + key + " »");
            }
        }
        document::AutoSatinGuide guide;
        if (const auto path = g.find("path_mm"); path != g.end()) {
            if (auto st = read_point_array(*path, where + ".path_mm", 2, 1024, guide.path);
                !st.ok) {
                return st;
            }
            guide.path.erase(std::unique(guide.path.begin(), guide.path.end()), guide.path.end());
            if (guide.path.size() < 2) {
                return usage(where + ".path_mm : au moins deux points distincts sont requis");
            }
            guide.anchor = guide.path.front();
            const auto end = guide.path[1];
            guide.angle = Angle{wrap_half_pi(std::atan2(end.y.value - guide.anchor.y.value,
                                                        end.x.value - guide.anchor.x.value))};
            guide.absolute = true;
        } else if (!g.contains("anchor_mm") ||
                   (!g.contains("angle_deg") && !g.contains("bar_end_mm"))) {
            return usage(where + " : « path_mm », « anchor_mm » et « angle_deg », ou « anchor_mm » "
                                 "et « bar_end_mm » requis");
        }
        if (const auto anchor = g.find("anchor_mm"); anchor != g.end()) {
            if (auto st = point_from(*anchor, where + ".anchor_mm", guide.anchor); !st.ok) {
                return st;
            }
        }
        if (const auto angle = g.find("angle_deg"); angle != g.end()) {
            if (!angle->is_number()) {
                return usage(where + ".angle_deg : un nombre est attendu");
            }
            const double deg = angle->get<double>();
            if (!std::isfinite(deg) || deg < -360.0 || deg > 360.0) {
                return out_of_range(where + ".angle_deg hors plage [-360 ; 360]");
            }
            guide.angle = Angle{wrap_half_pi(deg * std::numbers::pi / 180.0)};
        }
        if (g.contains("absolute")) {
            if (!g["absolute"].is_boolean()) {
                return usage(where + ".absolute : booléen attendu");
            }
            guide.absolute = g["absolute"].get<bool>();
        }
        // SATIN-DIR-01 : mêmes clés que le champ « guides » de set_params et qu'inspect.
        if (const auto id = g.find("id"); id != g.end()) {
            if (!id->is_number_unsigned()) {
                return usage(where + ".id : entier positif attendu");
            }
            guide.id = id->get<std::uint32_t>();
        }
        if (const auto origin = g.find("origin"); origin != g.end()) {
            if (!origin->is_string() || (*origin != "manual" && *origin != "automatic")) {
                return usage(where + ".origin : « manual » ou « automatic » attendu");
            }
            guide.origin = *origin == "automatic" ? document::GuideOrigin::Automatic
                                                  : document::GuideOrigin::Manual;
        }
        if (const auto terminal = g.find("terminal"); terminal != g.end()) {
            if (!terminal->is_boolean()) {
                return usage(where + ".terminal : booléen attendu");
            }
            guide.terminal = terminal->get<bool>();
        }
        if (const auto end = g.find("bar_end_mm"); end != g.end()) {
            if (g.contains("path_mm")) {
                return usage(where + " : « bar_end_mm » exclut « path_mm »");
            }
            Vec2um b{};
            if (auto st = point_from(*end, where + ".bar_end_mm", b); !st.ok) {
                return st;
            }
            auto bar = make_satin_dir_bar(guide.anchor, b, 0U, guide.origin, guide.terminal);
            if (!bar) {
                return usage(where + " : " + bar.error().message);
            }
            bar->id = guide.id;
            guide = std::move(*bar);
        }
        out.push_back(guide);
    }
    if (auto ids = assign_satin_dir_guide_ids(out); !ids) {
        return usage("argument « guides » : " + ids.error().message);
    }
    return OpStatus::success();
}

OpStatus op_auto_satin(OpContext& ctx) {
    Target target;
    if (auto st = resolve_target(ctx, "object", target); !st.ok) {
        return st;
    }
    if (const auto* shape = ctx.project.findObject(target.vector);
        shape != nullptr && document::is_open_line(*shape)) {
        return refused("la forme est une ligne ouverte : l'auto-satin demande une surface fermée",
                       "types possibles sur une ligne ouverte : running, blanket ou motif_run");
    }
    AutoSatinPlanRequest request;
    double spacing_mm = 0.0;
    bool present = false;
    if (auto st = read_number(ctx, "spacing_mm", 0.1, 1.5, false, spacing_mm, present); !st.ok) {
        return st;
    }
    if (present) {
        request.spacing = to_micrometers(Millimeters{spacing_mm});
    }
    if (const auto it = ctx.args.find("compact_axis"); it != ctx.args.end() && !it->is_null()) {
        if (!it->is_boolean()) {
            return usage("argument « compact_axis » : booléen attendu");
        }
        request.compact_axis = it->get<bool>();
    }
    bool best = false;
    if (const auto it = ctx.args.find("strategy"); it != ctx.args.end() && !it->is_null()) {
        best = it->is_string() && it->get<std::string>() == "best";
    }
    if (const auto it = ctx.args.find("strategy");
        !best && it != ctx.args.end() && !it->is_null()) {
        const auto parsed = it->is_string()
                                ? document::parse_auto_satin_strategy(it->get<std::string>())
                                : std::nullopt;
        if (!parsed) {
            return usage("argument « strategy » : « skeleton », « parallel_sweep », "
                         "« medial_axis », « guided_satin », « directional_satin » ou « best » "
                         "attendu");
        }
        request.strategy = *parsed;
    }
    double sweep_deg = 0.0;
    bool sweep_present = false;
    if (auto st =
            read_number(ctx, "sweep_angle_deg", -360.0, 360.0, false, sweep_deg, sweep_present);
        !st.ok) {
        return st;
    }
    if (sweep_present) {
        request.sweep_angle = Angle{sweep_deg * std::numbers::pi / 180.0};
    }
    if (auto st = read_guides(ctx, request.guides); !st.ok) {
        return st;
    }

    // « best » sur un satin existant ne change que la méthode : espacement, sous-couches,
    // compensation et guides réglés par l'utilisateur sont gardés.
    bool existing = false;
    if (best) {
        if (const auto* emb = ctx.project.findEmbroidery(target.embroidery)) {
            if (const auto* satin = std::get_if<document::AutoSatinParams>(&emb->params)) {
                existing = true;
                request.base = *satin;
                if (!request.sweep_angle) {
                    request.sweep_angle = satin->sweep_angle;
                }
                if (request.guides.empty()) {
                    request.guides = satin->guides;
                }
                // Rechoisir la méthode ne retouche jamais la forme d'un satin déjà posé.
                request.use_pristine_contour = false;
            }
        }
    }

    // Conversion depuis un autre type : l'écart et la compensation réglés suivent l'objet.
    detail::CarriedSettings carried;
    if (!existing) {
        if (const auto* emb = ctx.project.findEmbroidery(target.embroidery)) {
            carried = detail::carried_settings(emb->params);
        }
        if (request.spacing) {
            carried.spacing.reset(); // demandé explicitement : l'emporte
        } else {
            request.spacing = carried.spacing;
        }
    }

    const auto plan = best ? plan_best_auto_satin(ctx.project, target.vector, request)
                           : plan_auto_satin(ctx.project, target.vector, request);
    if (!plan) {
        return OpStatus::failure(code::kInternal, plan.error().message);
    }
    if (!plan->accepted) {
        return refused(
            plan->refusal,
            plan->suggestion.empty()
                ? "forme compacte : essayer compact_axis=true ; sinon un remplissage tatami"
                : plan->suggestion);
    }

    // Même construction que le bureau (`setStitchType`, type satin) : conversion du groupe de
    // sections, avec le contour brut de la région quand il existe (un seul pas d'annulation).
    document::AutoSatinParams chosen = plan->params;
    if (!existing) {
        document::StitchParams params = chosen;
        detail::apply_carried(carried, params);
        chosen = std::get<document::AutoSatinParams>(params);
    }
    auto convert = std::make_unique<commands::ConvertFillGroupCommand>(target.embroidery, chosen,
                                                                       "Type : satin");
    if (existing && chosen == request.base) {
        // Déjà la meilleure méthode : rien à enregistrer.
    } else if (plan->restored_contour) {
        auto group = std::make_unique<commands::CompositeCommand>("Type : satin");
        group->add(std::make_unique<commands::SetVectorPathsCommand>(
            target.vector, *plan->restored_contour, "Contour brut de la région"));
        group->add(std::move(convert));
        ctx.stack.execute(std::move(group), ctx.project);
    } else {
        ctx.stack.execute(std::move(convert), ctx.project);
    }

    json result{{"id", shape_id(target)},
                {"vector_id", target.vector.value},
                {"columns", plan->columns},
                {"satinability", plan->satinability_status},
                {"contour_restored", plan->restored_contour.has_value()},
                {"strategy", std::string(document::auto_satin_strategy_id(chosen.strategy))},
                {"compact_axis", chosen.compact_axis},
                {"max_crossing_mm", plan->max_crossing_mm},
                {"pinched_ratio", plan->pinched_ratio},
                {"slant_ratio", plan->slant_ratio},
                {"spacing_mm", static_cast<double>(chosen.spacing.value) / 1000.0},
                {"messages", plan->messages}};
    if (std::find(plan->messages.begin(), plan->messages.end(), auto_satin::kMicroSatinMessage) !=
        plan->messages.end()) {
        result["micro_satin"] = true;
    }
    if (plan->coverage_measured) {
        result["coverage_ratio"] = plan->coverage_ratio;
    }
    return OpStatus::success(std::move(result));
}

bool is_shown_auto_satin(const document::EmbroideryObject& object) {
    return object.is_auto_satin() && object.visible;
}

// Meilleur satin de chaque objet à reprendre, par identifiant d'objet.
using SatinPlans = std::map<std::uint64_t, AutoSatinPlan>;

Result<SatinPlans> plan_satin_improvements(const document::Project& project) {
    SatinPlans plans;
    for (const auto& object : project.embroidery_objects) {
        if (!is_shown_auto_satin(object)) {
            continue;
        }
        auto better = plan_satin_improvement(project, object);
        if (!better) {
            return std::unexpected(better.error());
        }
        if (*better) {
            plans.emplace(object.id.value, std::move(**better));
        }
    }
    return plans;
}

document::Project with_satin_plans(document::Project project, const SatinPlans& plans) {
    for (const auto& [id, plan] : plans) {
        auto& object = *project.findEmbroidery(ObjectId{id});
        object.params = plan.params;
        if (plan.restored_contour) {
            project.findObject(object.source_vector)->paths = *plan.restored_contour;
        }
    }
    return project;
}

OpStatus op_improve_satins(OpContext& ctx) {
    const json option = ctx.args.value("convert_unsuited", json(false));
    if (!option.is_boolean()) {
        return OpStatus::failure(code::kUsage, "« convert_unsuited » : true ou false");
    }
    const bool convert = option.get<bool>();
    const auto plans = plan_satin_improvements(ctx.project);
    if (!plans) {
        return OpStatus::failure(code::kInternal, plans.error().message);
    }
    // Ce qui reste se juge sur les points réels du projet amélioré.
    const document::Project improved = with_satin_plans(ctx.project, *plans);
    const auto sequence = stitch_generation::effective_sequence(improved);
    if (!sequence) {
        return OpStatus::failure(code::kInternal, sequence.error().message);
    }
    auto sewn = stitch::commands_by_object(*sequence);

    auto group = std::make_unique<commands::CompositeCommand>("Améliorer les satins");
    json changed = json::array();
    json unsuited = json::array();
    std::size_t examined = 0;
    for (const auto& object : improved.embroidery_objects) {
        if (!is_shown_auto_satin(object)) {
            continue;
        }
        ++examined;
        const ObjectId id = object.id;
        const auto fallback = plan_satin_fallback(improved, object, sewn[id.value],
                                                  *ctx.project.findObject(object.source_vector));
        if (fallback) {
            const auto& instead = fallback->instead;
            const bool fill = instead && std::holds_alternative<document::TatamiParams>(*instead);
            const bool converted = convert && instead;
            unsuited.push_back(
                {{"id", id.value},
                 {"reason", fallback->no_stitches ? "no_stitches" : "defects"},
                 {"suggested", instead ? json(fill ? "tatami" : "running") : json(nullptr)},
                 {"converted", converted}});
            if (converted) {
                group->add(std::make_unique<commands::SetStitchParamsCommand>(
                    id, *instead, fill ? "Type : tatami" : "Type : point droit"));
                continue;
            }
        }
        const auto plan = plans->find(id.value);
        if (plan == plans->end()) {
            continue;
        }
        const AutoSatinPlan& better = plan->second;
        const auto& contour = better.restored_contour;
        if (contour) {
            group->add(std::make_unique<commands::SetVectorPathsCommand>(
                object.source_vector, *contour, "Contour adapté au satin"));
        }
        changed.push_back(
            {{"id", id.value},
             {"strategy", std::string(document::auto_satin_strategy_id(better.params.strategy))},
             {"columns", better.columns},
             {"contour_changed", contour.has_value()}});
        group->add(
            std::make_unique<commands::SetStitchParamsCommand>(id, better.params, "Type : satin"));
    }
    const bool converted =
        std::ranges::any_of(unsuited, [](const json& u) { return u["converted"].get<bool>(); });
    if (converted || !changed.empty()) {
        ctx.stack.execute(std::move(group), ctx.project);
    }
    return OpStatus::success({{"examined", examined},
                              {"changed", std::move(changed)},
                              {"unsuited", std::move(unsuited)}});
}

// --- Catalogue ------------------------------------------------------------------------

ArgSpec object_arg(const char* description = "objet de broderie visé") {
    return ArgSpec{"object", "object_id", "", description, true, ""};
}

} // namespace

void register_geometry_ops(std::vector<OpSpec>& out) {
    out.push_back(OpSpec{
        "add_shape",
        "Crée une forme (rectangle, ellipse ou polygone) et son objet de broderie.",
        {
            {"shape", "string", "", "rect | ellipse | polygon (déduit de points_mm si absent)",
             false, "rect|ellipse|polygon"},
            {"points_mm", "array", "mm",
             "sommets [[x,y],...] du polygone (repère modèle, Y vers le haut), sans "
             "auto-intersection",
             false, "3 à 2000 points, |coord| <= 1000"},
            {"width_mm", "number", "mm", "largeur du rect/ellipse", false, "[0.1 ; 2000]"},
            {"height_mm", "number", "mm", "hauteur du rect/ellipse", false, "[0.1 ; 2000]"},
            {"center_mm", "array", "mm",
             "centre [x,y] du rect/ellipse (défaut : centre du canevas)", false, "|coord| <= 1000"},
            {"stitch_type", "string", "", "type de points (défaut tatami)", false,
             "tatami|running|directional"},
            {"rgb", "string", "", "couleur de fil « #RRGGBB » (défaut #5078C8)", false, ""},
            {"name", "string", "", "nom de l'objet", false, "1 à 128 caractères"},
        },
        R"({"op":"add_shape","shape":"rect","width_mm":30,"height_mm":10,"center_mm":[0,0],"stitch_type":"tatami","rgb":"#FF0000","name":"Bande"})",
        op_add_shape});

    out.push_back(
        OpSpec{"duplicate_object",
               "Duplique un objet (forme et broderies) avec un décalage.",
               {object_arg("objet de broderie ou forme vectorielle à dupliquer"),
                {"offset_mm", "array", "mm", "décalage [dx,dy] de la copie (Y vers le haut)", true,
                 "|coord| <= 1000"}},
               R"({"op":"duplicate_object","object":1,"offset_mm":[15,0]})",
               op_duplicate});

    out.push_back(OpSpec{
        "translate",
        "Déplace un objet (forme, rangées, guides, rails).",
        {object_arg(),
         {"dx_mm", "number", "mm", "déplacement horizontal (vers la droite)", true,
          "[-2000 ; 2000]"},
         {"dy_mm", "number", "mm", "déplacement vertical (vers le haut)", true, "[-2000 ; 2000]"}},
        R"({"op":"translate","object":1,"dx_mm":5,"dy_mm":-2.5})",
        op_translate});

    out.push_back(
        OpSpec{"rotate",
               "Fait pivoter un objet (sens anti-horaire pour un angle positif).",
               {object_arg(),
                {"angle_deg", "number", "deg", "angle de rotation", true, "[-360 ; 360]"},
                {"center_mm", "array", "mm", "pivot [x,y] (défaut : centre de la boîte englobante)",
                 false, "|coord| <= 1000"}},
               R"({"op":"rotate","object":1,"angle_deg":45})",
               op_rotate});

    out.push_back(
        OpSpec{"scale",
               "Met un objet à l'échelle (uniforme) autour d'un pivot.",
               {object_arg(),
                {"factor", "number", "", "facteur d'échelle", true, "[0.05 ; 20]"},
                {"center_mm", "array", "mm", "pivot [x,y] (défaut : centre de la boîte englobante)",
                 false, "|coord| <= 1000"}},
               R"({"op":"scale","object":1,"factor":1.5})",
               op_scale});

    out.push_back(OpSpec{"mirror",
                         "Retourne un objet : horizontal = gauche/droite, vertical = haut/bas.",
                         {object_arg(),
                          {"axis", "string", "", "horizontal (gauche/droite) | vertical (haut/bas)",
                           true, "horizontal|vertical"},
                          {"center_mm", "array", "mm",
                           "point de l'axe [x,y] (défaut : centre de la boîte englobante)", false,
                           "|coord| <= 1000"}},
                         R"({"op":"mirror","object":1,"axis":"horizontal"})",
                         op_mirror});

    out.push_back(OpSpec{
        "merge",
        "Fusionne des formes (union, soustraction, intersection, exclusion) ; le "
        "dernier de la liste est l'objet principal.",
        {{"objects", "array", "",
          "identifiants d'objets de broderie (au moins 2, contours distincts)", true,
          "2 à 1000 objets"},
         {"mode", "string", "", "opération booléenne (défaut union)", false,
          "union|subtract|intersect|exclude"},
         {"weld_mm", "number", "mm",
          "union : écart maximal soudé entre formes juxtaposées (défaut 0,3)", false, "0 à 5"}},
        R"({"op":"merge","objects":[1,2],"mode":"union"})",
        op_merge});

    out.push_back(OpSpec{"split",
                         "Découpe un objet le long d'une droite ; chaque morceau devient un objet.",
                         {object_arg(),
                          {"line_mm", "array", "mm",
                           "droite de coupe [[x1,y1],[x2,y2]] (prolongée au-delà de la forme)",
                           true, "2 points distincts"}},
                         R"({"op":"split","object":1,"line_mm":[[0,-20],[0,20]]})",
                         op_split});

    out.push_back(OpSpec{"split_path",
                         "Découpe un objet le long d'un tracé libre (polyligne) ; chaque morceau "
                         "devient un objet. Rien n'est prolongé au-delà du tracé.",
                         {object_arg(),
                          {"path_mm", "array", "mm", "tracé de coupe [[x1,y1],[x2,y2],...]", true,
                           "2 à 2000 points, pas tous confondus"}},
                         R"({"op":"split_path","object":1,"path_mm":[[-20,-5],[0,10],[20,-5]]})",
                         op_split_path});

    out.push_back(OpSpec{"break_apart",
                         "Sépare les morceaux disjoints d'un objet en objets distincts.",
                         {object_arg()},
                         R"({"op":"break_apart","object":1})",
                         op_break_apart});

    out.push_back(
        OpSpec{"remove_holes",
               "Retire les trous d'un objet (tous, ou seulement ceux dont l'aire ne dépasse pas un "
               "seuil).",
               {object_arg(),
                {"max_area_mm2", "number", "mm2",
                 "seuil d'aire des trous à combler (défaut : tous)", false, "[0.0001 ; 1000000]"}},
               R"({"op":"remove_holes","object":1,"max_area_mm2":2.0})",
               op_remove_holes});

    out.push_back(OpSpec{
        "fill_block_holes",
        "Comble les vides sans fil d'un bloc uni (zones voisines de couleurs ou de points "
        "différents) : détectés depuis les points cousus, rattachés au plus grand remplissage "
        "voisin.",
        {{"objects", "array", "id", "objets de broderie du bloc (au moins un)", true, "[1 ; 1000]"},
         {"closing_gap_mm", "number", "mm",
          "écart maximal entre deux formes du bloc soudé en un vide (défaut 1)", false, "[0 ; 20]"},
         {"max_area_mm2", "number", "mm2", "aire maximale d'un vide comblé (défaut : sans limite)",
          false, "[0.0001 ; 1000000]"}},
        R"({"op":"fill_block_holes","objects":[1,2,3],"closing_gap_mm":1.0})",
        op_fill_block_holes});

    out.push_back(OpSpec{
        "set_geometry",
        "Remplace TOUTE la géométrie de l'objet (morceaux et trous) par un polygone simple, ou "
        "par une ligne ouverte (closed=false).",
        {object_arg(),
         {"points_mm", "array", "mm",
          "sommets [[x,y],...] du nouveau contour, sans auto-intersection", true,
          "3 à 2000 points (2 pour une ligne ouverte), |coord| <= 1000"},
         {"closed", "boolean", "",
          "false = ligne ouverte (point droit, boutonnière ou motif seulement ; défaut true)",
          false, ""}},
        R"({"op":"set_geometry","object":1,"points_mm":[[-10,-5],[10,-5],[10,5],[-10,5]]})",
        op_set_geometry});

    out.push_back(OpSpec{
        "auto_satin",
        "Convertit un objet en auto-satin (squelette et traversées orientées) ; refusé comme dans "
        "l'application si le moteur ne construit aucune colonne.",
        {object_arg(),
         {"spacing_mm", "number", "mm", "espacement des traversées (défaut 0.4)", false,
          "[0.1 ; 1.5]"},
         {"compact_axis", "boolean", "", "forme compacte : axe synthétique au lieu d'un refus",
          false, ""},
         {"strategy", "string", "",
          "méthode : parallel_sweep (balayage parallèle, défaut), skeleton, medial_axis "
          "(axe médian vectoriel), guided_satin (guide courbe), directional_satin (barreaux "
          "bord à bord imposés, `guides` avec `bar_end_mm`) ou best (coud chaque méthode et garde "
          "celle qui a le moins de défauts visibles ; sur un satin existant, seuls la méthode et "
          "l'axe changent)",
          false,
          "skeleton | parallel_sweep | medial_axis | guided_satin | directional_satin | best"},
         {"sweep_angle_deg", "number", "°",
          "balayage parallèle : angle des traversées (défaut : automatique)", false,
          "[-360 ; 360]"},
         {"guides", "array", "",
          "guides d'orientation {anchor_mm, angle_deg, absolute?} ou "
          "tracés {path_mm:[[x,y],...]}",
          false, "au plus 64"}},
        R"({"op":"auto_satin","object":1,"spacing_mm":0.4})",
        op_auto_satin});

    out.push_back(OpSpec{
        "improve_satins",
        "Reprend tous les auto-satins visibles qui ont un défaut visible (trou, débord, cassure, "
        "surépaisseur, fils couchés) : chaque méthode est cousue, la meilleure n'est gardée que "
        "si elle fait nettement mieux. S'il reste un défaut, un contour en escalier de pixels peut "
        "être lissé et les branches séparées de leur tronc, sauf forme verrouillée ou partagée. "
        "Réglages, autres formes et satins guidés à la main inchangés. `unsuited` nomme les formes "
        "auxquelles le satin ne convient pas (aucun point, ou défaut au double de son seuil).",
        {{"convert_unsuited", "boolean", "",
          "les passer en point droit (filet) ou en tatami (défaut faux)", false, ""}},
        R"({"op":"improve_satins"})",
        op_improve_satins});
}

} // namespace openstitch::project_ops::detail
