// SPDX-License-Identifier: Apache-2.0
// Opérations de style, de paramètres de couture, d'ordre et de projet.
//
// Chaque opération mute le document UNIQUEMENT par une `ICommand` empilée sur la pile locale du
// lot (jamais d'écriture directe). Les refus passent par `Refusal` (exception interne, jamais
// propagée : `guarded` la convertit en `OpStatus::failure`).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <numbers>
#include <optional>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "carry_settings.hpp"
#include "op_registry.hpp"
#include "openstitch/autodigitize/fill_angle.hpp"
#include "openstitch/commands/composite_command.hpp"
#include "openstitch/commands/finishing_commands.hpp"
#include "openstitch/commands/machine_commands.hpp"
#include "openstitch/commands/project_commands.hpp"
#include "openstitch/commands/thread_commands.hpp"
#include "openstitch/document/hoop_library.hpp"
#include "openstitch/document/machine_profile.hpp"
#include "openstitch/document/shape_kind.hpp"
#include "openstitch/document/stitch_recipes.hpp"
#include "openstitch/geometry/boolean.hpp"
#include "openstitch/geometry/polyline.hpp"
#include "openstitch/optimization/order.hpp"
#include "openstitch/project_ops/boundary_blend.hpp"
#include "openstitch/project_ops/boundary_blend_proposals.hpp"
#include "openstitch/project_ops/satin_dir_guides.hpp"
#include "openstitch/project_ops/speed_plan.hpp"
#include "openstitch/stitch/sequence.hpp"
#include "openstitch/stitch_generation/directional_fill.hpp"
#include "openstitch/stitch_generation/overrides.hpp"
#include "openstitch/thread_palette/thread_library.hpp"

namespace openstitch::project_ops::detail {

namespace {

using json = nlohmann::json;

// --- Refus ---------------------------------------------------------------------------------

struct Refusal {
    std::string code;
    std::string message;
    std::string hint;
};

[[noreturn]] void refuse(const char* code, std::string message, std::string hint = {}) {
    throw Refusal{code, std::move(message), std::move(hint)};
}

// Ligne ouverte (document/shape_kind.hpp) : aucun intérieur, donc aucun remplissage. Refus
// explicite plutôt qu'un remplissage de la corde entre les extrémités.
void refuse_area_on_open_line(const document::Project& project,
                              const document::EmbroideryObject& emb,
                              const document::StitchParams& params) {
    const auto* source = project.findObject(emb.source_vector);
    if (source != nullptr && document::is_open_line(*source) &&
        document::stitch_needs_area(params)) {
        refuse(code::kRefused,
               "la forme est une ligne ouverte : un remplissage demande une surface fermée",
               "types possibles sur une ligne ouverte : running, blanket ou motif_run");
    }
}

OpHandler guarded(std::function<OpStatus(OpContext&)> fn) {
    return [fn = std::move(fn)](OpContext& ctx) -> OpStatus {
        try {
            return fn(ctx);
        } catch (const Refusal& r) {
            return OpStatus::failure(r.code, r.message, r.hint);
        }
    };
}

// --- Aides d'arguments ---------------------------------------------------------------------

std::string num(double v) {
    std::ostringstream os;
    os << v;
    return os.str();
}

std::string join(const std::vector<std::string>& items, const char* sep = ", ") {
    std::string out;
    for (const auto& s : items) {
        if (!out.empty()) {
            out += sep;
        }
        out += s;
    }
    return out;
}

const document::EmbroideryObject& need_emb(OpContext& ctx, const char* key) {
    const document::EmbroideryObject* found = nullptr;
    const OpStatus s = require_embroidery(ctx, key, found);
    if (!s.ok) {
        throw Refusal{s.error.code, s.error.message, s.error.hint};
    }
    return *found;
}

std::string need_string(const json& args, const char* key) {
    const auto it = args.find(key);
    if (it == args.end() || !it->is_string()) {
        refuse(code::kUsage, std::string("argument « ") + key + " » obligatoire (chaîne)");
    }
    return it->get<std::string>();
}

bool need_bool(const json& args, const char* key) {
    const auto it = args.find(key);
    if (it == args.end() || !it->is_boolean()) {
        refuse(code::kUsage, std::string("argument « ") + key + " » obligatoire (booléen)");
    }
    return it->get<bool>();
}

template <class E> using EnumTable = std::vector<std::pair<std::string, E>>;

template <class E> std::vector<std::string> enum_names(const EnumTable<E>& table) {
    std::vector<std::string> names;
    for (const auto& [name, value] : table) {
        names.push_back(name);
    }
    return names;
}

template <class E>
E parse_enum(const EnumTable<E>& table, const std::string& text, const std::string& what) {
    for (const auto& [name, value] : table) {
        if (name == text) {
            return value;
        }
    }
    refuse(code::kOutOfRange, what + " : valeur « " + text + " » inconnue",
           "valeurs valides : " + join(enum_names(table)));
}

template <class E> std::string enum_name(const EnumTable<E>& table, E value) {
    for (const auto& [name, v] : table) {
        if (v == value) {
            return name;
        }
    }
    return "?";
}

const EnumTable<document::JoinMode>& join_table() {
    static const EnumTable<document::JoinMode> t{{"inherit", document::JoinMode::Inherit},
                                                 {"auto", document::JoinMode::Auto},
                                                 {"off", document::JoinMode::Off}};
    return t;
}
const EnumTable<document::ConnectorMode>& connector_table() {
    static const EnumTable<document::ConnectorMode> t{
        {"inherit", document::ConnectorMode::Inherit},
        {"always_trim", document::ConnectorMode::AlwaysTrim},
        {"never_trim", document::ConnectorMode::NeverTrim}};
    return t;
}
const EnumTable<document::LockStitch>& lock_stitch_table() {
    static const EnumTable<document::LockStitch> t{
        {"none", document::LockStitch::None},
        {"backforth", document::LockStitch::BackAndForth},
        {"triangle", document::LockStitch::Triangle},
        {"zigzag", document::LockStitch::MicroZigzag}};
    return t;
}
const EnumTable<document::SatinLock>& satin_lock_table() {
    static const EnumTable<document::SatinLock> t{{"none", document::SatinLock::None},
                                                  {"backforth", document::SatinLock::BackAndForth},
                                                  {"triangle", document::SatinLock::Triangle},
                                                  {"zigzag", document::SatinLock::MicroZigzag}};
    return t;
}
const EnumTable<document::SatinShortStitch>& short_stitch_table() {
    static const EnumTable<document::SatinShortStitch> t{
        {"disabled", document::SatinShortStitch::Disabled},
        {"remove_and_redistribute", document::SatinShortStitch::RemoveAndRedistribute},
        {"single_inset", document::SatinShortStitch::SingleInset},
        {"multi_level_inset", document::SatinShortStitch::MultiLevelInset}};
    return t;
}
const EnumTable<document::RunningStyle>& running_style_table() {
    static const EnumTable<document::RunningStyle> t{
        {"run", document::RunningStyle::Run},
        {"bean", document::RunningStyle::Bean},
        {"backstitch", document::RunningStyle::Backstitch},
        {"stem", document::RunningStyle::Stem}};
    return t;
}
const EnumTable<document::BlanketStyle>& blanket_style_table() {
    static const EnumTable<document::BlanketStyle> t{{"blanket", document::BlanketStyle::Blanket},
                                                     {"zigzag", document::BlanketStyle::Zigzag}};
    return t;
}
const EnumTable<document::AppliqueTack>& applique_tack_table() {
    static const EnumTable<document::AppliqueTack> t{{"straight", document::AppliqueTack::Straight},
                                                     {"zigzag", document::AppliqueTack::Zigzag},
                                                     {"blanket", document::AppliqueTack::Blanket}};
    return t;
}
const EnumTable<document::BlanketSide>& blanket_side_table() {
    static const EnumTable<document::BlanketSide> t{{"left", document::BlanketSide::Left},
                                                    {"right", document::BlanketSide::Right},
                                                    {"center", document::BlanketSide::Center}};
    return t;
}
const EnumTable<document::MotifId>& motif_table() {
    static const EnumTable<document::MotifId> t{
        {"wave", document::MotifId::Wave},       {"zigzag", document::MotifId::Zigzag},
        {"leaf", document::MotifId::Leaf},       {"heart", document::MotifId::Heart},
        {"diamond", document::MotifId::Diamond}, {"scallop", document::MotifId::Scallop},
        {"seed", document::MotifId::Seed}};
    return t;
}
const EnumTable<document::SatinSplit>& split_table() {
    static const EnumTable<document::SatinSplit> t{
        {"disabled", document::SatinSplit::Disabled},
        {"simple", document::SatinSplit::Simple},
        {"staggered", document::SatinSplit::Staggered},
        {"deterministic_jitter", document::SatinSplit::DeterministicJitter}};
    return t;
}
const EnumTable<document::SatinCorner>& satin_corner_table() {
    static const EnumTable<document::SatinCorner> t{{"none", document::SatinCorner::None},
                                                    {"miter", document::SatinCorner::Miter},
                                                    {"overlap", document::SatinCorner::Overlap},
                                                    {"cut", document::SatinCorner::Cut}};
    return t;
}
const EnumTable<document::SatinJagged>& satin_jagged_table() {
    static const EnumTable<document::SatinJagged> t{{"none", document::SatinJagged::None},
                                                    {"side_a", document::SatinJagged::SideA},
                                                    {"side_b", document::SatinJagged::SideB},
                                                    {"both", document::SatinJagged::Both}};
    return t;
}
const EnumTable<document::SatinCap>& cap_table() {
    static const EnumTable<document::SatinCap> t{{"flat", document::SatinCap::Flat},
                                                 {"rounded", document::SatinCap::Rounded},
                                                 {"tapered", document::SatinCap::Tapered},
                                                 {"automatic", document::SatinCap::Automatic}};
    return t;
}
const EnumTable<document::UnderlayMode>& underlay_mode_table() {
    static const EnumTable<document::UnderlayMode> t{{"manual", document::UnderlayMode::Manual},
                                                     {"auto", document::UnderlayMode::Auto}};
    return t;
}
const EnumTable<document::PullMode>& pull_mode_table() {
    static const EnumTable<document::PullMode> t{{"manual", document::PullMode::Manual},
                                                 {"auto", document::PullMode::Auto},
                                                 {"adaptive", document::PullMode::Adaptive},
                                                 {"predicted", document::PullMode::Predicted}};
    return t;
}
const EnumTable<document::BoundaryBlendRows>& boundary_blend_rows_table() {
    using Rows = document::BoundaryBlendRows;
    static const EnumTable<Rows> t{{"per_zone", Rows::PerZone},
                                   {"shared", Rows::Shared},
                                   {"rotating", Rows::Rotating},
                                   {"interlaced", Rows::Interlaced}};
    return t;
}

const EnumTable<document::DensityCurve>& density_curve_table() {
    using Curve = document::DensityCurve;
    static const EnumTable<Curve> t{{"linear", Curve::Linear},
                                    {"smooth", Curve::Smooth},
                                    {"steep", Curve::Steep},
                                    {"ease_in", Curve::EaseIn},
                                    {"ease_out", Curve::EaseOut},
                                    {"convex", Curve::Convex},
                                    {"concave", Curve::Concave},
                                    {"convex_concave", Curve::ConvexConcave},
                                    {"concave_convex", Curve::ConcaveConvex}};
    return t;
}
const EnumTable<document::AutoSatinStrategy>& auto_satin_strategy_table() {
    static const EnumTable<document::AutoSatinStrategy> t{
        {"skeleton", document::AutoSatinStrategy::Skeleton},
        {"parallel_sweep", document::AutoSatinStrategy::ParallelSweep},
        {"medial_axis", document::AutoSatinStrategy::MedialAxis},
        {"guided_satin", document::AutoSatinStrategy::Guided},
        {"directional_satin", document::AutoSatinStrategy::Directional}};
    return t;
}
const EnumTable<document::GradientMethod>& gradient_method_table() {
    static const EnumTable<document::GradientMethod> t{
        {"directional", document::GradientMethod::Directional},
        {"satin_interlaced", document::GradientMethod::SatinInterlaced},
        {"long_and_short", document::GradientMethod::LongAndShort},
        {"controlled_scatter", document::GradientMethod::ControlledScatter},
        {"cross_hatching", document::GradientMethod::CrossHatching}};
    return t;
}
const EnumTable<optimization::OrderStrategy>& strategy_table() {
    static const EnumTable<optimization::OrderStrategy> t{
        {"document", optimization::OrderStrategy::Document},
        {"by_color", optimization::OrderStrategy::ByColor},
        {"by_proximity", optimization::OrderStrategy::ByProximity},
        {"color_then_proximity", optimization::OrderStrategy::ColorThenProximity},
        {"layered", optimization::OrderStrategy::LayeredColorThenProximity}};
    return t;
}

ArgSpec arg(std::string name, std::string type, std::string description, bool required = false,
            std::string unit = {}, std::string range = {}) {
    ArgSpec a;
    a.name = std::move(name);
    a.type = std::move(type);
    a.description = std::move(description);
    a.required = required;
    a.unit = std::move(unit);
    a.range = std::move(range);
    return a;
}

std::string hex_color(const std::array<std::uint8_t, 3>& rgb) {
    static constexpr char digits[] = "0123456789ABCDEF";
    std::string out = "#";
    for (const std::uint8_t c : rgb) {
        out += digits[c >> 4];
        out += digits[c & 0x0F];
    }
    return out;
}

std::array<std::uint8_t, 3> parse_hex_color(const std::string& text) {
    const auto digit = [&](char c) -> int {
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
    bool ok = text.size() == 7 && text[0] == '#';
    std::array<std::uint8_t, 3> rgb{};
    for (std::size_t i = 0; ok && i < 3; ++i) {
        const int hi = digit(text[1 + 2 * i]);
        const int lo = digit(text[2 + 2 * i]);
        if (hi < 0 || lo < 0) {
            ok = false;
        } else {
            rgb[i] = static_cast<std::uint8_t>(hi * 16 + lo);
        }
    }
    if (!ok) {
        refuse(code::kOutOfRange, "rgb « " + text + " » invalide", "format attendu : #RRGGBB");
    }
    return rgb;
}

const char* stitch_type_name(const document::StitchParams& p) {
    static constexpr const char* names[] = {
        "running",     "tatami",          "satin",        "directional", "auto_satin",
        "blanket",     "contour_fill",    "motif_run",    "motif_fill",  "radial_fill",
        "spiral_fill", "crosshatch_fill", "cross_stitch", "applique",    "multicolor_gradient"};
    return names[p.index()];
}

json id_array(const std::vector<ObjectId>& ids) {
    json a = json::array();
    for (const ObjectId id : ids) {
        a.push_back(id.value);
    }
    return a;
}

std::vector<ObjectId> current_order(const document::Project& project) {
    std::vector<ObjectId> order;
    for (const auto& e : project.embroidery_objects) {
        order.push_back(e.id);
    }
    return order;
}

// --- Champs de paramètres (set_params / set_finishing) -------------------------------------

template <class P> struct Field {
    std::string name;
    std::string type; // type JSON attendu
    std::string unit;
    std::string range; // texte « [lo ; hi] » ou liste de valeurs
    std::function<void(P&, const json&)> set;
    std::function<json(const P&)> get;
};

double number_in_range(const std::string& name, const json& v, double lo, double hi,
                       const std::string& unit) {
    if (!v.is_number()) {
        refuse(code::kUsage, "champ « " + name + " » : nombre attendu");
    }
    const double d = v.get<double>();
    if (!(d >= lo && d <= hi)) {
        refuse(code::kOutOfRange, "champ « " + name + " » : " + num(d) + " hors plage [" + num(lo) +
                                      " ; " + num(hi) + "]" + (unit.empty() ? "" : " " + unit));
    }
    return d;
}

double round6(double v) {
    return std::round(v * 1e6) / 1e6;
}

template <class P, class Proj>
Field<P> mm_field(std::string name, Proj proj, double lo, double hi) {
    Field<P> f;
    f.name = name;
    f.type = "number";
    f.unit = "mm";
    f.range = "[" + num(lo) + " ; " + num(hi) + "]";
    f.set = [=](P& p, const json& v) {
        const double d = number_in_range(name, v, lo, hi, "mm");
        std::invoke(proj, p) = to_micrometers(Millimeters{d});
    };
    f.get = [=](const P& p) { return json(to_millimeters(std::invoke(proj, p)).value); };
    return f;
}

template <class P, class Proj>
Field<P> deg_field(std::string name, Proj proj, double lo, double hi) {
    Field<P> f;
    f.name = name;
    f.type = "number";
    f.unit = "deg";
    f.range = "[" + num(lo) + " ; " + num(hi) + "]";
    f.set = [=](P& p, const json& v) {
        const double d = number_in_range(name, v, lo, hi, "deg");
        std::invoke(proj, p) = Angle{d * std::numbers::pi / 180.0};
    };
    f.get = [=](const P& p) {
        return json(round6(std::invoke(proj, p).radians * 180.0 / std::numbers::pi));
    };
    return f;
}

// Angle facultatif en degrés : `null` l'efface (comportement automatique).
template <class P, class Proj>
Field<P> optional_deg_field(std::string name, Proj proj, double lo, double hi) {
    Field<P> f;
    f.name = name;
    f.type = "number|null";
    f.unit = "deg";
    f.range = "[" + num(lo) + " ; " + num(hi) + "] ou null (automatique)";
    f.set = [=](P& p, const json& v) {
        if (v.is_null()) {
            std::invoke(proj, p).reset();
            return;
        }
        const double d = number_in_range(name, v, lo, hi, "deg");
        std::invoke(proj, p) = Angle{d * std::numbers::pi / 180.0};
    };
    f.get = [=](const P& p) {
        const auto& a = std::invoke(proj, p);
        return a ? json(round6(a->radians * 180.0 / std::numbers::pi)) : json(nullptr);
    };
    return f;
}

template <class P, class Proj>
Field<P> ratio_field(std::string name, Proj proj, double lo, double hi) {
    Field<P> f;
    f.name = name;
    f.type = "number";
    f.range = "[" + num(lo) + " ; " + num(hi) + "]";
    f.set = [=](P& p, const json& v) {
        std::invoke(proj, p) = number_in_range(name, v, lo, hi, "");
    };
    f.get = [=](const P& p) { return json(std::invoke(proj, p)); };
    return f;
}

template <class P, class Proj>
Field<P> int_field(std::string name, Proj proj, long long lo, long long hi) {
    using T = std::remove_cvref_t<std::invoke_result_t<Proj, P&>>;
    Field<P> f;
    f.name = name;
    f.type = "integer";
    f.range = "[" + std::to_string(lo) + " ; " + std::to_string(hi) + "]";
    f.set = [=](P& p, const json& v) {
        if (!v.is_number_integer()) {
            refuse(code::kUsage, "champ « " + name + " » : entier attendu");
        }
        const long long d = v.get<long long>();
        if (d < lo || d > hi) {
            refuse(code::kOutOfRange, "champ « " + name + " » : " + std::to_string(d) +
                                          " hors plage [" + std::to_string(lo) + " ; " +
                                          std::to_string(hi) + "]");
        }
        std::invoke(proj, p) = static_cast<T>(d);
    };
    f.get = [=](const P& p) { return json(static_cast<long long>(std::invoke(proj, p))); };
    return f;
}

template <class P, class Proj> Field<P> bool_field(std::string name, Proj proj) {
    Field<P> f;
    f.name = name;
    f.type = "boolean";
    f.range = "true | false";
    f.set = [=](P& p, const json& v) {
        if (!v.is_boolean()) {
            refuse(code::kUsage, "champ « " + name + " » : booléen attendu");
        }
        std::invoke(proj, p) = v.get<bool>();
    };
    f.get = [=](const P& p) { return json(static_cast<bool>(std::invoke(proj, p))); };
    return f;
}

template <class P, class Proj, class E>
Field<P> enum_field(std::string name, Proj proj, const EnumTable<E>& table) {
    Field<P> f;
    f.name = name;
    f.type = "string";
    f.range = join(enum_names(table), " | ");
    f.set = [=](P& p, const json& v) {
        if (!v.is_string()) {
            refuse(code::kUsage, "champ « " + name + " » : chaîne attendue");
        }
        std::invoke(proj, p) = parse_enum(table, v.get<std::string>(), "champ « " + name + " »");
    };
    f.get = [=](const P& p) { return json(enum_name(table, std::invoke(proj, p))); };
    return f;
}

// Point optionnel exprimé en mm : [x, y] ou null (efface).
template <class P, class Proj> Field<P> point_field(std::string name, Proj proj) {
    Field<P> f;
    f.name = name;
    f.type = "array";
    f.unit = "mm";
    f.range = "[x, y] dans ±5000, ou null pour effacer";
    f.set = [=](P& p, const json& v) {
        if (v.is_null()) {
            std::invoke(proj, p).reset();
            return;
        }
        if (!v.is_array() || v.size() != 2 || !v[0].is_number() || !v[1].is_number()) {
            refuse(code::kUsage, "champ « " + name + " » : [x_mm, y_mm] ou null attendu");
        }
        const double x = number_in_range(name, v[0], -5000.0, 5000.0, "mm");
        const double y = number_in_range(name, v[1], -5000.0, 5000.0, "mm");
        std::invoke(proj, p) =
            Vec2um{to_micrometers(Millimeters{x}), to_micrometers(Millimeters{y})};
    };
    f.get = [=](const P& p) {
        const auto& pt = std::invoke(proj, p);
        if (!pt) {
            return json(nullptr);
        }
        return json::array({to_millimeters(pt->x).value, to_millimeters(pt->y).value});
    };
    return f;
}

// --- Géométrie des guides, ruptures, rails et dégradés (polylignes en mm) ---------------------
// Les chemins se lisent/écrivent en POLYLIGNES de sommets [x_mm, y_mm] (repère du modèle). Un
// chemin dont les sommets sont inchangés est conservé tel quel (tangentes de Bézier comprises) :
// relire l'inspection puis la réécrire ne dégrade jamais une courbe. Un chemin modifié devient
// une polyligne.

json polyline_json(const geometry::Path& path) {
    json out = json::array();
    for (const auto& n : path.nodes) {
        out.push_back(json::array({to_millimeters(n.pos.x).value, to_millimeters(n.pos.y).value}));
    }
    return out;
}

json point_json(Vec2um p) {
    return json::array({to_millimeters(p.x).value, to_millimeters(p.y).value});
}

Vec2um point_from_json(const std::string& name, const json& v) {
    if (!v.is_array() || v.size() != 2 || !v[0].is_number() || !v[1].is_number()) {
        refuse(code::kUsage, "champ « " + name + " » : point [x_mm, y_mm] attendu");
    }
    const double x = number_in_range(name, v[0], -5000.0, 5000.0, "mm");
    const double y = number_in_range(name, v[1], -5000.0, 5000.0, "mm");
    return Vec2um{to_micrometers(Millimeters{x}), to_micrometers(Millimeters{y})};
}

geometry::Path path_from_json(const std::string& name, const json& v,
                              const geometry::Path* existing, std::size_t minPoints) {
    if (!v.is_array() || v.size() < minPoints || v.size() > 2000) {
        refuse(code::kUsage, "champ « " + name + " » : polyligne [[x_mm,y_mm],...] de " +
                                 std::to_string(minPoints) + " à 2000 points attendue");
    }
    geometry::Path path;
    path.closed = false;
    for (const auto& p : v) {
        geometry::PathNode node;
        node.pos = point_from_json(name, p);
        path.nodes.push_back(node);
    }
    if (existing != nullptr && existing->nodes.size() == path.nodes.size()) {
        bool same = true;
        for (std::size_t i = 0; i < path.nodes.size(); ++i) {
            same = same && existing->nodes[i].pos == path.nodes[i].pos;
        }
        if (same) {
            return *existing;
        }
    }
    return path;
}

// std::vector<geometry::Path> (guides et lignes de rupture du remplissage directionnel).
template <class P, class Proj> Field<P> paths_field(std::string name, Proj proj) {
    Field<P> f;
    f.name = name;
    f.type = "array";
    f.unit = "mm";
    f.range = "liste (au plus 64) de polylignes [[x,y],...] d'au moins 2 points, [] pour effacer";
    f.set = [=](P& p, const json& v) {
        if (!v.is_array() || v.size() > 64) {
            refuse(code::kUsage, "champ « " + name + " » : liste de polylignes (64 au plus)");
        }
        auto& target = std::invoke(proj, p);
        std::vector<geometry::Path> out;
        for (std::size_t i = 0; i < v.size(); ++i) {
            out.push_back(path_from_json(name, v[i], i < target.size() ? &target[i] : nullptr, 2));
        }
        target = std::move(out);
    };
    f.get = [=](const P& p) {
        json out = json::array();
        for (const auto& path : std::invoke(proj, p)) {
            out.push_back(polyline_json(path));
        }
        return out;
    };
    return f;
}

// Un rail de satin (Path) : polyligne d'au moins 2 points.
template <class P, class Proj> Field<P> rail_field(std::string name, Proj proj) {
    Field<P> f;
    f.name = name;
    f.type = "array";
    f.unit = "mm";
    f.range = "polyligne [[x,y],...] de 2 à 2000 points";
    f.set = [=](P& p, const json& v) {
        auto& target = std::invoke(proj, p);
        target = path_from_json(name, v, &target, 2);
    };
    f.get = [=](const P& p) { return polyline_json(std::invoke(proj, p)); };
    return f;
}

// Barreaux d'un satin : [{a_mm:[x,y], b_mm:[x,y]}]. Un barreau inchangé garde son lien.
template <class P, class Proj> Field<P> rungs_field(std::string name, Proj proj) {
    Field<P> f;
    f.name = name;
    f.type = "array";
    f.unit = "mm";
    f.range = "liste (au plus 2000) de {a_mm:[x,y], b_mm:[x,y]}";
    f.set = [=](P& p, const json& v) {
        if (!v.is_array() || v.size() > 2000) {
            refuse(code::kUsage, "champ « " + name + " » : liste de {a_mm, b_mm} (2000 au plus)");
        }
        auto& target = std::invoke(proj, p);
        std::vector<document::SatinRung> out;
        for (std::size_t i = 0; i < v.size(); ++i) {
            if (!v[i].is_object() || !v[i].contains("a_mm") || !v[i].contains("b_mm")) {
                refuse(code::kUsage, "champ « " + name + " » : chaque barreau est {a_mm, b_mm}");
            }
            document::SatinRung rung;
            rung.a = point_from_json(name, v[i]["a_mm"]);
            rung.b = point_from_json(name, v[i]["b_mm"]);
            if (i < target.size() && target[i].a == rung.a && target[i].b == rung.b) {
                rung.link_id = target[i].link_id;
            }
            out.push_back(rung);
        }
        target = std::move(out);
    };
    f.get = [=](const P& p) {
        json out = json::array();
        for (const auto& r : std::invoke(proj, p)) {
            out.push_back({{"a_mm", point_json(r.a)}, {"b_mm", point_json(r.b)}});
        }
        return out;
    };
    return f;
}

// Guides d'orientation de l'auto-satin : [{anchor_mm:[x,y], angle_deg, absolute?}].
template <class P> Field<P> auto_satin_guides_field(std::string name) {
    Field<P> f;
    f.name = name;
    f.type = "array";
    f.unit = "mm / deg";
    f.range = "au plus 64 guides {anchor_mm:[x,y], angle_deg, absolute?, bar_end_mm?, id?, "
              "origin?, terminal?}, [] pour effacer";
    f.set = [=](P& p, const json& v) {
        if (!v.is_array() || v.size() > 64) {
            refuse(code::kUsage, "champ « " + name + " » : liste de guides (64 au plus)");
        }
        std::vector<document::AutoSatinGuide> out;
        for (const auto& g : v) {
            if (!g.is_object()) {
                refuse(code::kUsage, "champ « " + name + " » : guide objet attendu");
            }
            document::AutoSatinGuide guide;
            if (g.contains("path_mm")) {
                if (!g["path_mm"].is_array() || g["path_mm"].size() < 2 ||
                    g["path_mm"].size() > 1024) {
                    refuse(code::kUsage, "champ « " + name + " » : path_mm exige 2..1024 points");
                }
                for (const auto& point : g["path_mm"]) {
                    const Vec2um pt = point_from_json(name, point);
                    if (guide.path.empty() || guide.path.back() != pt) {
                        guide.path.push_back(pt);
                    }
                }
                if (guide.path.size() < 2) {
                    refuse(code::kUsage, "champ « " + name + " » : tracé dégénéré");
                }
            }
            if (!g.contains("anchor_mm") && guide.path.empty()) {
                refuse(code::kUsage, "champ « " + name + " » : anchor_mm ou path_mm requis");
            }
            if (guide.path.empty() && !g.contains("angle_deg") && !g.contains("bar_end_mm")) {
                refuse(code::kUsage, "champ « " + name + " » : angle_deg requis sans path_mm");
            }
            guide.anchor = g.contains("anchor_mm") ? point_from_json(name, g["anchor_mm"])
                                                   : guide.path.front();
            const double a = g.contains("angle_deg")
                                 ? number_in_range(name, g["angle_deg"], -360.0, 360.0, "deg")
                                 : 0.0;
            guide.angle = Angle{a * std::numbers::pi / 180.0};
            guide.absolute = g.value("absolute", !guide.path.empty());
            // SATIN-DIR-01 : barreau bord à bord, provenance, terminalité, identité stable.
            if (g.contains("id")) {
                if (!g["id"].is_number_unsigned()) {
                    refuse(code::kUsage, "champ « " + name + " » : id entier positif attendu");
                }
                guide.id = g["id"].get<std::uint32_t>();
            }
            const std::string origin = g.value("origin", std::string{"manual"});
            if (origin != "manual" && origin != "automatic") {
                refuse(code::kUsage,
                       "champ « " + name + " » : origin « manual » ou « automatic » attendu");
            }
            guide.origin = origin == "automatic" ? document::GuideOrigin::Automatic
                                                 : document::GuideOrigin::Manual;
            guide.terminal = g.value("terminal", false);
            if (g.contains("bar_end_mm")) {
                if (!g.contains("anchor_mm") || g.contains("path_mm")) {
                    refuse(code::kUsage,
                           "champ « " + name + " » : bar_end_mm exige anchor_mm et exclut path_mm");
                }
                auto bar = make_satin_dir_bar(guide.anchor, point_from_json(name, g["bar_end_mm"]),
                                              0U, guide.origin, guide.terminal);
                if (!bar) {
                    refuse(code::kUsage, "champ « " + name + " » : " + bar.error().message);
                }
                bar->id = guide.id;
                guide = std::move(*bar);
            }
            out.push_back(std::move(guide));
        }
        // Identités : uniques ; un barreau sans id reçoit le suivant libre, dans l'ordre.
        if (auto ids = assign_satin_dir_guide_ids(out); !ids) {
            refuse(code::kUsage, "champ « " + name + " » : " + ids.error().message);
        }
        p.guides = std::move(out);
    };
    f.get = [=](const P& p) {
        json out = json::array();
        for (const auto& g : p.guides) {
            json item{{"anchor_mm", point_json(g.anchor)},
                      {"angle_deg", round6(g.angle.radians * 180.0 / std::numbers::pi)},
                      {"absolute", g.absolute}};
            if (!g.path.empty()) {
                item["path_mm"] = json::array();
                for (const Vec2um pt : g.path) {
                    item["path_mm"].push_back(point_json(pt));
                }
            }
            if (g.bar_end) {
                item["bar_end_mm"] = point_json(*g.bar_end);
            }
            if (g.id) {
                item["id"] = *g.id;
            }
            if (g.origin == document::GuideOrigin::Automatic) {
                item["origin"] = "automatic";
            }
            if (g.terminal) {
                item["terminal"] = true;
            }
            out.push_back(std::move(item));
        }
        return out;
    };
    return f;
}

// Dégradé de densité du remplissage directionnel (ou null pour le retirer).
template <class P> Field<P> gradient_field(std::string name) {
    Field<P> f;
    f.name = name;
    f.type = "object";
    f.unit = "mm";
    f.range = "{from_mm:[x,y], to_mm:[x,y], spacing_from_mm, spacing_to_mm [0,1 ; 5], "
              "interpolate_density?, curve? (linear | smooth | steep)} ou null";
    f.set = [=](P& p, const json& v) {
        if (v.is_null()) {
            p.density_gradient.reset();
            return;
        }
        if (!v.is_object()) {
            refuse(code::kUsage, "champ « " + name + " » : objet ou null attendu");
        }
        for (const char* key : {"from_mm", "to_mm", "spacing_from_mm", "spacing_to_mm"}) {
            if (!v.contains(key)) {
                refuse(code::kUsage, "champ « " + name + " » : « " + key + " » manquant");
            }
        }
        document::DensityGradient g;
        g.from = point_from_json(name, v["from_mm"]);
        g.to = point_from_json(name, v["to_mm"]);
        g.spacing_from = to_micrometers(
            Millimeters{number_in_range(name, v["spacing_from_mm"], 0.1, 5.0, "mm")});
        g.spacing_to =
            to_micrometers(Millimeters{number_in_range(name, v["spacing_to_mm"], 0.1, 5.0, "mm")});
        g.interpolate_density = v.value("interpolate_density", false);
        if (v.contains("curve")) {
            if (!v["curve"].is_string()) {
                refuse(code::kUsage, "champ « " + name + " » : « curve » doit être une chaîne");
            }
            g.curve = parse_enum(density_curve_table(), v["curve"].get<std::string>(),
                                 "champ « " + name + " » : curve");
        }
        p.density_gradient = g;
    };
    f.get = [=](const P& p) {
        if (!p.density_gradient) {
            return json(nullptr);
        }
        const auto& g = *p.density_gradient;
        return json{{"from_mm", point_json(g.from)},
                    {"to_mm", point_json(g.to)},
                    {"spacing_from_mm", to_millimeters(g.spacing_from).value},
                    {"spacing_to_mm", to_millimeters(g.spacing_to).value},
                    {"interpolate_density", g.interpolate_density},
                    {"curve", enum_name(density_curve_table(), g.curve)}};
    };
    return f;
}

template <class P> std::vector<std::string> field_names(const std::vector<Field<P>>& fields) {
    std::vector<std::string> names;
    for (const auto& f : fields) {
        names.push_back(f.name);
    }
    return names;
}

template <class P>
const Field<P>* find_field(const std::vector<Field<P>>& fields, const std::string& n) {
    for (const auto& f : fields) {
        if (f.name == n) {
            return &f;
        }
    }
    return nullptr;
}

// Champs communs au satin à rails et à l'auto-satin (mêmes noms, mêmes plages).
template <class P> void add_satin_common(std::vector<Field<P>>& v) {
    v.push_back(mm_field<P>("pull_compensation_mm", &P::pull_compensation, 0.0, 2.0));
    v.push_back(enum_field<P>("pull_mode", &P::pull_mode, pull_mode_table()));
    v.push_back(bool_field<P>("center_underlay", &P::center_underlay));
    v.push_back(bool_field<P>("underlay_edge", &P::underlay_edge));
    v.push_back(bool_field<P>("underlay_zigzag", &P::underlay_zigzag));
    v.push_back(mm_field<P>("pull_left_mm", &P::pull_left, 0.0, 3.0));
    v.push_back(mm_field<P>("pull_right_mm", &P::pull_right, 0.0, 3.0));
    v.push_back(mm_field<P>("push_start_mm", &P::push_start, 0.0, 3.0));
    v.push_back(mm_field<P>("push_end_mm", &P::push_end, 0.0, 3.0));
    v.push_back(enum_field<P>("cap_start", &P::cap_start, cap_table()));
    v.push_back(enum_field<P>("cap_end", &P::cap_end, cap_table()));
    v.push_back(enum_field<P>("lock_start", &P::lock_start, satin_lock_table()));
    v.push_back(enum_field<P>("lock_end", &P::lock_end, satin_lock_table()));
    v.push_back(mm_field<P>("lock_length_mm", &P::lock_length, 0.2, 3.0));
    v.push_back(int_field<P>("lock_passes", &P::lock_passes, 1, 4));
    v.push_back(point_field<P>("entry_point_mm", &P::entry_point));
    v.push_back(point_field<P>("exit_point_mm", &P::exit_point));
    v.push_back(enum_field<P>("underlay_mode", &P::underlay_mode, underlay_mode_table()));
    v.push_back(enum_field<P>("short_stitch", &P::short_stitch, short_stitch_table()));
    v.push_back(enum_field<P>("split_stitch", &P::split_stitch, split_table()));
    v.push_back(bool_field<P>("auto_spacing", &P::auto_spacing));
    v.push_back(enum_field<P>("corner_mode", &P::corner_mode, satin_corner_table()));
    v.push_back(deg_field<P>("corner_threshold_deg", &P::corner_threshold, 15.0, 150.0));
    v.push_back(enum_field<P>("jagged", &P::jagged, satin_jagged_table()));
    v.push_back(mm_field<P>("jagged_amplitude_mm", &P::jagged_amplitude, 0.2, 6.0));
    v.push_back(int_field<P>("jagged_seed", &P::jagged_seed, 0, 4294967295LL));
}

template <class P> const std::vector<Field<P>>& fields_of();

template <>
const std::vector<Field<document::RunningStitchParams>>&
fields_of<document::RunningStitchParams>() {
    using P = document::RunningStitchParams;
    static const auto fields = [] {
        std::vector<Field<P>> v;
        v.push_back(mm_field<P>("stitch_length_mm", &P::stitch_length, 0.5, 20.0));
        v.push_back(mm_field<P>("min_length_mm", &P::min_length, 0.1, 20.0));
        v.push_back(int_field<P>("repeats", &P::repeats, 1, 3));
        v.push_back(enum_field<P>("style", &P::style, running_style_table()));
        v.push_back(mm_field<P>("stem_offset_mm", &P::stem_offset, 0.1, 2.0));
        v.push_back(mm_field<P>("chord_tolerance_mm", &P::chord_tolerance, 0.0, 0.5));
        return v;
    }();
    return fields;
}

template <> const std::vector<Field<document::TatamiParams>>& fields_of<document::TatamiParams>() {
    using P = document::TatamiParams;
    static const auto fields = [] {
        std::vector<Field<P>> v;
        v.push_back(deg_field<P>("angle_deg", &P::angle, -360.0, 360.0));
        v.push_back(mm_field<P>("row_spacing_mm", &P::row_spacing, 0.1, 5.0));
        v.push_back(mm_field<P>("stitch_length_mm", &P::stitch_length, 1.0, 10.0));
        v.push_back(mm_field<P>("inset_mm", &P::inset, 0.0, 5.0));
        v.push_back(int_field<P>("stagger", &P::stagger, 1, 8));
        v.push_back(bool_field<P>("underlay_edge", &P::underlay_edge));
        v.push_back(bool_field<P>("underlay_parallel", &P::underlay_parallel));
        v.push_back(bool_field<P>("underlay_zigzag", &P::underlay_zigzag));
        v.push_back(mm_field<P>("underlay_inset_mm", &P::underlay_inset, 0.0, 5.0));
        v.push_back(mm_field<P>("underlay_spacing_mm", &P::underlay_spacing, 0.1, 10.0));
        v.push_back(bool_field<P>("hidden_underpath", &P::hidden_underpath));
        v.push_back(mm_field<P>("pull_compensation_mm", &P::pull_compensation, 0.0, 3.0));
        v.push_back(enum_field<P>("pull_mode", &P::pull_mode, pull_mode_table()));
        v.push_back(enum_field<P>("underlay_mode", &P::underlay_mode, underlay_mode_table()));
        v.push_back(mm_field<P>("row_end_clip_mm", &P::row_end_clip, 0.0, 5.0));
        v.push_back(bool_field<P>("edge_outline", &P::edge_outline));
        v.push_back(point_field<P>("entry_point_mm", &P::entry_point));
        v.push_back(mm_field<P>("couching_spacing_mm", &P::couching_spacing, 0.0, 20.0));
        v.push_back(mm_field<P>("couching_tie_spacing_mm", &P::couching_tie_spacing, 1.0, 7.0));
        return v;
    }();
    return fields;
}

template <>
const std::vector<Field<document::DirectionalFillParams>>&
fields_of<document::DirectionalFillParams>() {
    using P = document::DirectionalFillParams;
    static const auto fields = [] {
        std::vector<Field<P>> v;
        v.push_back(mm_field<P>("row_spacing_mm", &P::row_spacing, 0.1, 5.0));
        v.push_back(ratio_field<P>("spacing_regularity", &P::spacing_regularity, 0.0, 1.0));
        v.push_back(bool_field<P>("smooth_field", &P::smooth_field));
        v.push_back(mm_field<P>("stitch_length_mm", &P::stitch_length, 1.0, 7.0));
        v.push_back(ratio_field<P>("edge_weight", &P::edge_weight, 0.0, 1.0));
        v.push_back(mm_field<P>("inset_mm", &P::inset, 0.0, 5.0));
        v.push_back(int_field<P>("stagger", &P::stagger, 1, 8));
        v.push_back(bool_field<P>("underlay_edge", &P::underlay_edge));
        v.push_back(bool_field<P>("underlay_parallel", &P::underlay_parallel));
        v.push_back(bool_field<P>("underlay_zigzag", &P::underlay_zigzag));
        v.push_back(mm_field<P>("pull_compensation_mm", &P::pull_compensation, 0.0, 3.0));
        v.push_back(enum_field<P>("pull_mode", &P::pull_mode, pull_mode_table()));
        v.push_back(mm_field<P>("underlay_inset_mm", &P::underlay_inset, 0.0, 5.0));
        v.push_back(mm_field<P>("underlay_spacing_mm", &P::underlay_spacing, 0.1, 10.0));
        v.push_back(bool_field<P>("hidden_underpath", &P::hidden_underpath));
        v.push_back(mm_field<P>("sector_overlap_mm", &P::sector_overlap, 0.0, 1.0));
        v.push_back(bool_field<P>("handmade", &P::handmade));
        v.push_back(int_field<P>("handmade_intensity", &P::handmade_intensity, 0, 100));
        v.push_back(int_field<P>("seed", &P::seed, 0, 4'294'967'295LL));
        v.push_back(enum_field<P>("underlay_mode", &P::underlay_mode, underlay_mode_table()));
        v.push_back(bool_field<P>("edge_outline", &P::edge_outline));
        v.push_back(paths_field<P>("guides", &P::guides));
        v.push_back(paths_field<P>("break_lines", &P::break_lines));
        v.push_back(gradient_field<P>("density_gradient"));
        return v;
    }();
    return fields;
}

template <> const std::vector<Field<document::SatinParams>>& fields_of<document::SatinParams>() {
    using P = document::SatinParams;
    static const auto fields = [] {
        std::vector<Field<P>> v;
        v.push_back(mm_field<P>("density_mm", &P::density, 0.1, 2.0));
        v.push_back(mm_field<P>("max_width_mm", &P::max_width, 1.0, 60.0));
        v.push_back(mm_field<P>("max_width_hard_mm", &P::max_width_hard, 1.0, 60.0));
        v.push_back(bool_field<P>("continuous", &P::continuous));
        v.push_back(mm_field<P>("max_stitch_length_mm", &P::max_stitch_length, 1.0, 15.0));
        v.push_back(rail_field<P>("rail_a", &P::rail_a));
        v.push_back(rail_field<P>("rail_b", &P::rail_b));
        v.push_back(rungs_field<P>("rungs", &P::rungs));
        add_satin_common<P>(v);
        return v;
    }();
    return fields;
}

template <>
const std::vector<Field<document::AutoSatinParams>>& fields_of<document::AutoSatinParams>() {
    using P = document::AutoSatinParams;
    static const auto fields = [] {
        std::vector<Field<P>> v;
        v.push_back(mm_field<P>("spacing_mm", &P::spacing, 0.1, 2.0));
        v.push_back(mm_field<P>("split_threshold_mm", &P::split_threshold, 1.0, 20.0));
        v.push_back(mm_field<P>("split_length_mm", &P::split_length, 0.5, 20.0));
        v.push_back(bool_field<P>("compact_axis", &P::compact_axis));
        v.push_back(enum_field<P>("strategy", &P::strategy, auto_satin_strategy_table()));
        v.push_back(optional_deg_field<P>("sweep_angle_deg", &P::sweep_angle, -360.0, 360.0));
        v.push_back(auto_satin_guides_field<P>("guides"));
        add_satin_common<P>(v);
        return v;
    }();
    return fields;
}

template <>
const std::vector<Field<document::BlanketStitchParams>>&
fields_of<document::BlanketStitchParams>() {
    using P = document::BlanketStitchParams;
    static const auto fields = [] {
        std::vector<Field<P>> v;
        v.push_back(enum_field<P>("style", &P::style, blanket_style_table()));
        v.push_back(mm_field<P>("width_mm", &P::width, 0.2, 20.0));
        v.push_back(mm_field<P>("spacing_mm", &P::spacing, 0.3, 20.0));
        v.push_back(enum_field<P>("side", &P::side, blanket_side_table()));
        return v;
    }();
    return fields;
}

template <>
const std::vector<Field<document::AppliqueParams>>& fields_of<document::AppliqueParams>() {
    using P = document::AppliqueParams;
    static const auto fields = [] {
        std::vector<Field<P>> v;
        v.push_back(mm_field<P>("placement_length_mm", &P::placement_length, 1.0, 7.0));
        v.push_back(enum_field<P>("tack", &P::tack, applique_tack_table()));
        v.push_back(mm_field<P>("tack_width_mm", &P::tack_width, 0.2, 20.0));
        v.push_back(mm_field<P>("tack_spacing_mm", &P::tack_spacing, 0.3, 20.0));
        v.push_back(mm_field<P>("cover_width_mm", &P::cover_width, 0.5, 20.0));
        v.push_back(mm_field<P>("cover_density_mm", &P::cover_density, 0.2, 1.5));
        v.push_back(mm_field<P>("cut_offset_mm", &P::cut_offset, -5.0, 5.0));
        v.push_back(bool_field<P>("stops", &P::stops));
        return v;
    }();
    return fields;
}

template <>
const std::vector<Field<document::ContourFillParams>>& fields_of<document::ContourFillParams>() {
    using P = document::ContourFillParams;
    static const auto fields = [] {
        std::vector<Field<P>> v;
        v.push_back(mm_field<P>("row_spacing_mm", &P::row_spacing, 0.1, 10.0));
        v.push_back(mm_field<P>("stitch_length_mm", &P::stitch_length, 1.0, 7.0));
        v.push_back(mm_field<P>("min_length_mm", &P::min_length, 0.0, 7.0));
        v.push_back(mm_field<P>("inset_mm", &P::inset, 0.0, 10.0));
        v.push_back(bool_field<P>("spiral", &P::spiral));
        v.push_back(point_field<P>("center_mm", &P::center));
        v.push_back(bool_field<P>("hidden_underpath", &P::hidden_underpath));
        v.push_back(mm_field<P>("pull_compensation_mm", &P::pull_compensation, 0.0, 3.0));
        v.push_back(enum_field<P>("pull_mode", &P::pull_mode, pull_mode_table()));
        return v;
    }();
    return fields;
}

template <>
const std::vector<Field<document::MotifRunParams>>& fields_of<document::MotifRunParams>() {
    using P = document::MotifRunParams;
    static const auto fields = [] {
        std::vector<Field<P>> v;
        v.push_back(enum_field<P>("motif", &P::motif, motif_table()));
        v.push_back(mm_field<P>("size_mm", &P::size, 0.5, 40.0));
        v.push_back(mm_field<P>("spacing_mm", &P::spacing, 1.0, 100.0));
        v.push_back(mm_field<P>("stitch_length_mm", &P::stitch_length, 1.0, 7.0));
        v.push_back(mm_field<P>("min_length_mm", &P::min_length, 0.0, 7.0));
        v.push_back(bool_field<P>("alternate", &P::alternate));
        return v;
    }();
    return fields;
}

template <>
const std::vector<Field<document::MotifFillParams>>& fields_of<document::MotifFillParams>() {
    using P = document::MotifFillParams;
    static const auto fields = [] {
        std::vector<Field<P>> v;
        v.push_back(enum_field<P>("motif", &P::motif, motif_table()));
        v.push_back(mm_field<P>("size_mm", &P::size, 0.5, 40.0));
        v.push_back(mm_field<P>("spacing_mm", &P::spacing, 1.0, 100.0));
        v.push_back(deg_field<P>("angle_deg", &P::angle, -360.0, 360.0));
        v.push_back(bool_field<P>("stagger", &P::stagger));
        v.push_back(mm_field<P>("inset_mm", &P::inset, 0.0, 10.0));
        v.push_back(mm_field<P>("stitch_length_mm", &P::stitch_length, 1.0, 7.0));
        v.push_back(mm_field<P>("min_length_mm", &P::min_length, 0.0, 7.0));
        v.push_back(bool_field<P>("hidden_underpath", &P::hidden_underpath));
        v.push_back(mm_field<P>("pull_compensation_mm", &P::pull_compensation, 0.0, 3.0));
        v.push_back(enum_field<P>("pull_mode", &P::pull_mode, pull_mode_table()));
        v.push_back(ratio_field<P>("scatter", &P::scatter, 0.0, 1.0));
        return v;
    }();
    return fields;
}

template <>
const std::vector<Field<document::RadialFillParams>>& fields_of<document::RadialFillParams>() {
    using P = document::RadialFillParams;
    static const auto fields = [] {
        std::vector<Field<P>> v;
        v.push_back(mm_field<P>("row_spacing_mm", &P::row_spacing, 0.1, 10.0));
        v.push_back(mm_field<P>("stitch_length_mm", &P::stitch_length, 1.0, 7.0));
        v.push_back(mm_field<P>("min_length_mm", &P::min_length, 0.0, 7.0));
        v.push_back(mm_field<P>("inset_mm", &P::inset, 0.0, 10.0));
        v.push_back(point_field<P>("center_mm", &P::center));
        v.push_back(bool_field<P>("hidden_underpath", &P::hidden_underpath));
        v.push_back(mm_field<P>("pull_compensation_mm", &P::pull_compensation, 0.0, 3.0));
        v.push_back(enum_field<P>("pull_mode", &P::pull_mode, pull_mode_table()));
        return v;
    }();
    return fields;
}

template <>
const std::vector<Field<document::SpiralFillParams>>& fields_of<document::SpiralFillParams>() {
    using P = document::SpiralFillParams;
    static const auto fields = [] {
        std::vector<Field<P>> v;
        v.push_back(mm_field<P>("row_spacing_mm", &P::row_spacing, 0.1, 10.0));
        v.push_back(mm_field<P>("stitch_length_mm", &P::stitch_length, 1.0, 7.0));
        v.push_back(mm_field<P>("min_length_mm", &P::min_length, 0.0, 7.0));
        v.push_back(mm_field<P>("inset_mm", &P::inset, 0.0, 10.0));
        v.push_back(point_field<P>("center_mm", &P::center));
        v.push_back(bool_field<P>("clockwise", &P::clockwise));
        v.push_back(bool_field<P>("hidden_underpath", &P::hidden_underpath));
        v.push_back(mm_field<P>("pull_compensation_mm", &P::pull_compensation, 0.0, 3.0));
        v.push_back(enum_field<P>("pull_mode", &P::pull_mode, pull_mode_table()));
        return v;
    }();
    return fields;
}

template <>
const std::vector<Field<document::CrosshatchFillParams>>&
fields_of<document::CrosshatchFillParams>() {
    using P = document::CrosshatchFillParams;
    static const auto fields = [] {
        std::vector<Field<P>> v;
        v.push_back(deg_field<P>("angle_deg", &P::angle, -360.0, 360.0));
        v.push_back(int_field<P>("layers", &P::layers, 2, 3));
        v.push_back(mm_field<P>("row_spacing_mm", &P::row_spacing, 0.3, 10.0));
        v.push_back(mm_field<P>("stitch_length_mm", &P::stitch_length, 1.0, 7.0));
        v.push_back(mm_field<P>("inset_mm", &P::inset, 0.0, 10.0));
        v.push_back(bool_field<P>("hidden_underpath", &P::hidden_underpath));
        v.push_back(mm_field<P>("pull_compensation_mm", &P::pull_compensation, 0.0, 3.0));
        v.push_back(enum_field<P>("pull_mode", &P::pull_mode, pull_mode_table()));
        v.push_back(mm_field<P>("tie_down_mm", &P::tie_down, 0.0, 4.0));
        return v;
    }();
    return fields;
}

template <>
const std::vector<Field<document::CrossStitchParams>>& fields_of<document::CrossStitchParams>() {
    using P = document::CrossStitchParams;
    static const auto fields = [] {
        std::vector<Field<P>> v;
        v.push_back(mm_field<P>("cell_mm", &P::cell, 1.0, 8.0));
        v.push_back(deg_field<P>("grid_angle_deg", &P::grid_angle, -360.0, 360.0));
        v.push_back(bool_field<P>("full_cross", &P::full_cross));
        v.push_back(int_field<P>("passes", &P::passes, 1, 3));
        v.push_back(bool_field<P>("hidden_underpath", &P::hidden_underpath));
        return v;
    }();
    return fields;
}

// Palette et transition (axe, courbe, géométrie) restent hors de ce mécanisme générique par
// champ : elles se modifient par la commande dédiée (spec complète, comme les rails satin ou les
// guides auto-satin le sont par leurs propres champs `rail_field`/`auto_satin_guides_field`, mais
// la palette mélange rgb/fil/courbe par couche -- pas un simple scalaire ou vecteur de points).
template <>
const std::vector<Field<document::MulticolorGradientParams>>&
fields_of<document::MulticolorGradientParams>() {
    using P = document::MulticolorGradientParams;
    static const auto fields = [] {
        std::vector<Field<P>> v;
        v.push_back(enum_field<P>("method", &P::method, gradient_method_table()));
        v.push_back(bool_field<P>("complementary", &P::complementary));
        v.push_back(mm_field<P>("satin_density_mm", &P::satin_density, 0.1, 2.0));
        v.push_back(int_field<P>("crosshatch_layers", &P::crosshatch_layers, 2, 3));
        v.push_back(deg_field<P>("crosshatch_angle_deg", &P::crosshatch_angle, -360.0, 360.0));
        v.push_back(ratio_field<P>("end_density", &P::end_density, 0.0, 1.0));
        return v;
    }();
    return fields;
}

// Types de points (noms) qui possèdent le champ `name`.
std::vector<std::string> types_having(const std::string& name) {
    std::vector<std::string> out;
    if (find_field(fields_of<document::RunningStitchParams>(), name) != nullptr) {
        out.emplace_back("running");
    }
    if (find_field(fields_of<document::TatamiParams>(), name) != nullptr) {
        out.emplace_back("tatami");
    }
    if (find_field(fields_of<document::SatinParams>(), name) != nullptr) {
        out.emplace_back("satin");
    }
    if (find_field(fields_of<document::DirectionalFillParams>(), name) != nullptr) {
        out.emplace_back("directional");
    }
    if (find_field(fields_of<document::AutoSatinParams>(), name) != nullptr) {
        out.emplace_back("auto_satin");
    }
    if (find_field(fields_of<document::BlanketStitchParams>(), name) != nullptr) {
        out.emplace_back("blanket");
    }
    if (find_field(fields_of<document::ContourFillParams>(), name) != nullptr) {
        out.emplace_back("contour_fill");
    }
    if (find_field(fields_of<document::MotifRunParams>(), name) != nullptr) {
        out.emplace_back("motif_run");
    }
    if (find_field(fields_of<document::MotifFillParams>(), name) != nullptr) {
        out.emplace_back("motif_fill");
    }
    if (find_field(fields_of<document::RadialFillParams>(), name) != nullptr) {
        out.emplace_back("radial_fill");
    }
    if (find_field(fields_of<document::SpiralFillParams>(), name) != nullptr) {
        out.emplace_back("spiral_fill");
    }
    if (find_field(fields_of<document::CrosshatchFillParams>(), name) != nullptr) {
        out.emplace_back("crosshatch_fill");
    }
    if (find_field(fields_of<document::CrossStitchParams>(), name) != nullptr) {
        out.emplace_back("cross_stitch");
    }
    if (find_field(fields_of<document::AppliqueParams>(), name) != nullptr) {
        out.emplace_back("applique");
    }
    if (find_field(fields_of<document::MulticolorGradientParams>(), name) != nullptr) {
        out.emplace_back("multicolor_gradient");
    }
    return out;
}

std::string params_catalog_text() {
    std::string out = "objet des champs à modifier (mise à jour partielle) ; champs par type — ";
    out += "running : " + join(field_names(fields_of<document::RunningStitchParams>())) + " ; ";
    out += "tatami : " + join(field_names(fields_of<document::TatamiParams>())) + " ; ";
    out +=
        "directional : " + join(field_names(fields_of<document::DirectionalFillParams>())) + " ; ";
    out += "satin : " + join(field_names(fields_of<document::SatinParams>())) + " ; ";
    out += "auto_satin : " + join(field_names(fields_of<document::AutoSatinParams>())) + " ; ";
    out += "blanket : " + join(field_names(fields_of<document::BlanketStitchParams>())) + " ; ";
    out += "contour_fill : " + join(field_names(fields_of<document::ContourFillParams>())) + " ; ";
    out += "motif_run : " + join(field_names(fields_of<document::MotifRunParams>())) + " ; ";
    out += "motif_fill : " + join(field_names(fields_of<document::MotifFillParams>())) + " ; ";
    out += "radial_fill : " + join(field_names(fields_of<document::RadialFillParams>())) + " ; ";
    out += "spiral_fill : " + join(field_names(fields_of<document::SpiralFillParams>())) + " ; ";
    out += "crosshatch_fill : " + join(field_names(fields_of<document::CrosshatchFillParams>())) +
           " ; ";
    out += "cross_stitch : " + join(field_names(fields_of<document::CrossStitchParams>())) + " ; ";
    out += "applique : " + join(field_names(fields_of<document::AppliqueParams>())) + " ; ";
    out += "multicolor_gradient : " +
           join(field_names(fields_of<document::MulticolorGradientParams>())) + " ; ";
    out += "Suffixe _mm = millimètres, _deg = degrés ; énumérations en chaîne. Palette et "
           "transition du fondu multicolore : commande dédiée, hors set_params";
    return out;
}

// Applique `req` (objet {champ: valeur}) à `target` ; renvoie {champ: {from, to}}.
template <class P>
json apply_fields(P& target, const json& req, const std::vector<Field<P>>& fields,
                  const std::string& type_label) {
    for (const auto& [key, value] : req.items()) {
        if (find_field(fields, key) == nullptr) {
            const bool isFinishing = type_label == "finition";
            const auto owners = isFinishing ? std::vector<std::string>{} : types_having(key);
            std::string hint =
                "champs valides pour « " + type_label + " » : " + join(field_names(fields));
            std::string message =
                "champ « " + key + " » inexistant pour le type de points « " + type_label + " »";
            if (!owners.empty()) {
                // Le message (seul texte relayé par certains clients) nomme les types porteurs
                // de la clé et l'opération à utiliser ; la clé n'est PAS acceptée pour autant.
                const std::string ownerText = "« " + key + " » existe pour : " + join(owners) +
                                              " (changez d'abord le type avec set_stitch_type)";
                message += " ; " + ownerText + " ; champs valides pour « " + type_label +
                           " » : " + join(field_names(fields));
                hint += " ; " + ownerText;
            } else {
                message += " ; champs valides : " + join(field_names(fields));
            }
            refuse(code::kWrongType, message, hint);
        }
    }
    json changes = json::object();
    for (const auto& [key, value] : req.items()) {
        const Field<P>& f = *find_field(fields, key);
        const json before = f.get(target);
        f.set(target, value);
        changes[key] = {{"from", before}, {"to", f.get(target)}};
    }
    return changes;
}

// --- Opérations : style ---------------------------------------------------------------------

OpSpec op_set_color() {
    OpSpec s;
    s.name = "set_color";
    s.summary = "Change la couleur de fil d'un objet : couleur libre (rgb) ou fil de nuancier "
                "(chart + code).";
    s.args = {arg("object", "object_id", "objet de broderie à recolorer", true),
              arg("rgb", "string", "couleur libre au format #RRGGBB (exclusif avec chart/code)",
                  false, {}, "#000000 .. #FFFFFF"),
              arg("chart", "string", "identifiant du nuancier (ex. generic) ; avec code"),
              arg("code", "string", "référence du fil dans le nuancier ; avec chart")};
    s.example = R"({"op":"set_color","object":2,"rgb":"#FF0000"})";
    s.apply = guarded([](OpContext& ctx) {
        const auto& emb = need_emb(ctx, "object");
        const ObjectId id = emb.id;
        const auto previous = emb.rgb;
        const bool has_rgb = ctx.args.contains("rgb");
        const bool has_chart = ctx.args.contains("chart");
        const bool has_code = ctx.args.contains("code");
        if (has_rgb == (has_chart || has_code)) {
            refuse(code::kUsage, "indiquez soit « rgb », soit « chart » + « code » (un seul mode)",
                   "exemples : {\"rgb\":\"#FF0000\"} ou {\"chart\":\"generic\",\"code\":\"...\"}");
        }
        std::array<std::uint8_t, 3> rgb{};
        std::optional<thread_palette::ThreadKey> key;
        std::string thread_name;
        if (has_rgb) {
            rgb = parse_hex_color(need_string(ctx.args, "rgb"));
        } else {
            if (!(has_chart && has_code)) {
                refuse(code::kUsage, "« chart » et « code » vont ensemble");
            }
            thread_palette::ThreadKey k{need_string(ctx.args, "chart"),
                                        need_string(ctx.args, "code")};
            static const thread_palette::ThreadLibrary library =
                thread_palette::ThreadLibrary::with_builtin();
            const auto thread = library.find(k);
            if (!thread) {
                std::vector<std::string> charts;
                for (const auto& c : library.charts()) {
                    charts.push_back(c.chart_id);
                }
                refuse(code::kRefused,
                       "fil « " + k.code + " » introuvable dans le nuancier « " + k.chart_id + " »",
                       "nuanciers intégrés : " + join(charts));
            }
            rgb = thread->rgb;
            thread_name = thread->name;
            key = std::move(k);
        }
        ctx.stack.execute(std::make_unique<commands::SetObjectThreadCommand>(
                              std::vector<ObjectId>{id}, key, rgb, std::string{}),
                          ctx.project);
        json r = {{"id", id.value}, {"rgb", hex_color(rgb)}, {"previous_rgb", hex_color(previous)}};
        if (key) {
            r["thread"] = {{"chart", key->chart_id}, {"code", key->code}, {"name", thread_name}};
        } else {
            r["thread"] = nullptr;
        }
        return OpStatus::success(std::move(r));
    });
    return s;
}

// --- Opérations : fondu à la frontière (docs/studio-fondu-frontiere-spec.md §7) -------------

OpSpec op_blend_boundary() {
    OpSpec s;
    s.name = "blend_boundary";
    s.summary = "Pose ou modifie un fondu à la frontière entre deux zones remplies voisines : "
                "les deux fils s'entremêlent sur une bande de part et d'autre de leur limite.";
    s.args = {arg("a", "object_id", "première zone (tatami ou directionnel)", true),
              arg("b", "object_id", "zone voisine (tatami ou directionnel)", true),
              arg("width_a", "number", "demi-bande dans la zone a", false, "mm", "[0.5 ; 15]"),
              arg("width_b", "number", "demi-bande dans la zone b", false, "mm", "[0.5 ; 15]"),
              arg("curve", "string", "profil de transition", false, {},
                  join(enum_names(density_curve_table()), " | ")),
              arg("frontier", "array",
                  "frontière tracée à la main, liste de points [x, y] (au moins deux) ; [] : "
                  "frontière calculée là où les zones se touchent",
                  false, "mm"),
              arg("rows", "string",
                  "sens des rangées dans la bande : chaque zone son angle, angle commun, ou "
                  "rangées qui tournent d'un angle à l'autre",
                  false, {}, join(enum_names(boundary_blend_rows_table()), " | "))};
    s.example = R"({"op":"blend_boundary","a":2,"b":4,"width_a":2.5,"width_b":2.5})";
    s.apply = guarded([](OpContext& ctx) {
        const ObjectId a = need_emb(ctx, "a").id;
        const ObjectId b = need_emb(ctx, "b").id;
        project_ops::BoundaryBlendOptions options;
        // Valeurs actuelles en cas de réédition partielle.
        if (const auto info = project_ops::boundary_blend_info(ctx.project, a, b)) {
            options = info->options;
        }
        const auto mm = [&](const char* key, Micrometers fallback) {
            if (!ctx.args.contains(key)) {
                return fallback;
            }
            const double d = number_in_range(key, ctx.args.at(key), 0.5, 15.0, "mm");
            return Micrometers{static_cast<std::int32_t>(std::lround(d * 1000.0))};
        };
        options.width_a = mm("width_a", options.width_a);
        options.width_b = mm("width_b", options.width_b);
        if (ctx.args.contains("curve")) {
            options.curve =
                parse_enum(density_curve_table(), need_string(ctx.args, "curve"), "curve");
        }
        if (ctx.args.contains("rows")) {
            options.rows =
                parse_enum(boundary_blend_rows_table(), need_string(ctx.args, "rows"), "rows");
        }
        if (ctx.args.contains("frontier")) {
            const json& pts = ctx.args.at("frontier");
            if (!pts.is_array()) {
                refuse(code::kUsage, "champ « frontier » : liste de points [x, y] attendue");
            }
            options.manual_frontier.clear();
            for (const json& pt : pts) {
                if (!pt.is_array() || pt.size() != 2) {
                    refuse(code::kUsage, "champ « frontier » : chaque point est [x, y] en mm");
                }
                const double x = number_in_range("frontier.x", pt.at(0), -1000.0, 1000.0, "mm");
                const double y = number_in_range("frontier.y", pt.at(1), -1000.0, 1000.0, "mm");
                options.manual_frontier.push_back(
                    Vec2um{Micrometers{static_cast<std::int32_t>(std::lround(x * 1000.0))},
                           Micrometers{static_cast<std::int32_t>(std::lround(y * 1000.0))}});
            }
        }
        auto cmd = project_ops::make_boundary_blend_command(ctx.project, a, b, options);
        if (!cmd) {
            return OpStatus::failure(cmd.error().code.empty() ? code::kRefused : cmd.error().code,
                                     cmd.error().message, cmd.error().hint);
        }
        ctx.stack.execute(std::move(*cmd), ctx.project);
        const auto info = project_ops::boundary_blend_info(ctx.project, a, b);
        double frontier_mm = 0.0;
        if (info) {
            for (const auto& line : info->frontier) {
                frontier_mm += geometry::polyline_length(line.points) / 1000.0;
            }
        }
        return OpStatus::success({{"a", a.value},
                                  {"b", b.value},
                                  {"width_a", options.width_a.value / 1000.0},
                                  {"width_b", options.width_b.value / 1000.0},
                                  {"curve", enum_name(density_curve_table(), options.curve)},
                                  {"manual_frontier", !options.manual_frontier.empty()},
                                  {"rows", enum_name(boundary_blend_rows_table(), options.rows)},
                                  {"frontier_mm", round6(frontier_mm)}});
    });
    return s;
}

OpSpec op_propose_boundary_blends() {
    OpSpec s;
    s.name = "propose_boundary_blends";
    s.summary = "Cherche dans l'image source les limites douces entre zones voisines et propose "
                "un fondu à la frontière pour chacune (apply : les pose toutes en une étape).";
    s.args = {arg("apply", "boolean", "poser les fondus proposés (faux : simple liste)"),
              arg("min_transition", "number",
                  "transition minimale dans l'image pour proposer un fondu", false, "mm",
                  "[0.3 ; 15]")};
    s.example = R"({"op":"propose_boundary_blends","apply":false})";
    s.apply = guarded([](OpContext& ctx) {
        project_ops::BoundaryBlendProposalOptions options;
        if (ctx.args.contains("min_transition")) {
            const double d =
                number_in_range("min_transition", ctx.args.at("min_transition"), 0.3, 15.0, "mm");
            options.min_transition = Micrometers{static_cast<std::int32_t>(std::lround(d * 1000))};
        }
        const bool apply = ctx.args.contains("apply") && need_bool(ctx.args, "apply");
        auto proposals = project_ops::propose_boundary_blends(ctx.project, options);
        if (!proposals) {
            return OpStatus::failure(proposals.error().code.empty() ? code::kRefused
                                                                    : proposals.error().code,
                                     proposals.error().message, proposals.error().hint);
        }
        json list = json::array();
        for (const auto& p : *proposals) {
            list.push_back({{"a", p.a.value},
                            {"b", p.b.value},
                            {"width_a", p.options.width_a.value / 1000.0},
                            {"width_b", p.options.width_b.value / 1000.0},
                            {"transition_mm", round6(p.transition_mm)},
                            {"profiles", p.profiles},
                            {"profiles_total", p.profiles_total}});
        }
        if (apply) {
            auto cmd =
                project_ops::make_apply_boundary_blend_proposals_command(ctx.project, *proposals);
            if (!cmd) {
                return OpStatus::failure(cmd.error().code.empty() ? code::kRefused
                                                                  : cmd.error().code,
                                         cmd.error().message, cmd.error().hint);
            }
            ctx.stack.execute(std::move(*cmd), ctx.project);
        }
        return OpStatus::success({{"proposals", std::move(list)}, {"applied", apply}});
    });
    return s;
}

OpSpec op_unblend_boundary() {
    OpSpec s;
    s.name = "unblend_boundary";
    s.summary = "Retire le fondu à la frontière d'une zone avec une voisine (et le lien de cette "
                "voisine) ; les autres fondus de la zone restent.";
    s.args = {arg("object", "object_id", "zone qui porte le fondu", true),
              arg("partner", "object_id",
                  "voisine du fondu à retirer (obligatoire si la zone a plusieurs fondus, sinon "
                  "refus E_BLEND_AMBIGUOUS)")};
    s.example = R"({"op":"unblend_boundary","object":2,"partner":4})";
    s.apply = guarded([](OpContext& ctx) {
        const ObjectId id = need_emb(ctx, "object").id;
        const bool hasPartner = ctx.args.contains("partner");
        const ObjectId partner = hasPartner ? need_emb(ctx, "partner").id : ObjectId{};
        auto cmd = hasPartner
                       ? project_ops::make_remove_boundary_blend_command(ctx.project, id, partner)
                       : project_ops::make_remove_boundary_blend_command(ctx.project, id);
        if (!cmd) {
            return OpStatus::failure(cmd.error().code.empty() ? code::kRefused : cmd.error().code,
                                     cmd.error().message, cmd.error().hint);
        }
        ctx.stack.execute(std::move(*cmd), ctx.project);
        if (hasPartner) {
            return OpStatus::success({{"id", id.value}, {"partner", partner.value}});
        }
        return OpStatus::success({{"id", id.value}});
    });
    return s;
}

OpSpec op_rename() {
    OpSpec s;
    s.name = "rename";
    s.summary = "Renomme un objet de broderie.";
    s.args = {arg("object", "object_id", "objet de broderie", true),
              arg("name", "string", "nouveau nom (non vide)", true)};
    s.example = R"({"op":"rename","object":2,"name":"Fond bleu"})";
    s.apply = guarded([](OpContext& ctx) {
        const auto& emb = need_emb(ctx, "object");
        const ObjectId id = emb.id;
        const std::string previous = emb.name;
        const std::string name = need_string(ctx.args, "name");
        if (name.empty()) {
            refuse(code::kRefused, "le nom ne peut pas être vide");
        }
        ctx.stack.execute(std::make_unique<commands::RenameEmbroideryCommand>(id, name),
                          ctx.project);
        return OpStatus::success({{"id", id.value}, {"name", name}, {"previous_name", previous}});
    });
    return s;
}

OpSpec op_set_semantic() {
    OpSpec s;
    s.name = "set_semantic";
    s.summary = "Enregistre l'identité visuelle dans le OSP, sans nouvelle analyse "
                "tant que le contour source ne change pas.";
    s.args = {arg("object", "object_id", "objet de broderie", true),
              arg("role", "string", "identité visuelle (ex. voile, phare, reflet)"),
              arg("family", "string", "famille (ex. bateau, architecture)"),
              arg("confidence", "number", "confiance 0..1 (défaut 0.5)", false, {}, "[0 ; 1]"),
              arg("clear", "boolean", "effacer l'annotation")};
    s.example = R"({"op":"set_semantic","object":2,"role":"voile",)"
                R"("family":"bateau","confidence":0.9})";
    s.apply = guarded([](OpContext& ctx) {
        const auto& emb = need_emb(ctx, "object");
        const ObjectId id = emb.id;
        const bool clear = ctx.args.value("clear", false);
        std::optional<document::SemanticAnnotation> annotation;
        if (!clear) {
            const std::string role = need_string(ctx.args, "role");
            const std::string family = ctx.args.value("family", std::string{});
            const double confidence = ctx.args.value("confidence", 0.5);
            const auto* shape = ctx.project.findObject(emb.source_vector);
            if (!shape || role.empty() || role.size() > 200 || family.size() > 120 ||
                !std::isfinite(confidence) || confidence < 0.0 || confidence > 1.0) {
                refuse(code::kUsage, "annotation invalide : role, famille et confiance 0..1");
            }
            annotation = document::SemanticAnnotation{
                role, family, confidence, document::semantic_geometry_fingerprint(*shape)};
        }
        ctx.stack.execute(std::make_unique<commands::SetEmbroiderySemanticCommand>(id, annotation),
                          ctx.project);
        return OpStatus::success({{"id", id.value}, {"cached", annotation.has_value()}});
    });
    return s;
}

OpSpec op_set_visible() {
    OpSpec s;
    s.name = "set_visible";
    s.summary = "Affiche ou masque un objet de broderie (un objet masqué n'est pas cousu).";
    s.args = {arg("object", "object_id", "objet de broderie", true),
              arg("visible", "boolean", "true = affiché, false = masqué", true)};
    s.example = R"({"op":"set_visible","object":2,"visible":false})";
    s.apply = guarded([](OpContext& ctx) {
        const auto& emb = need_emb(ctx, "object");
        const ObjectId id = emb.id;
        const bool previous = emb.visible;
        const bool visible = need_bool(ctx.args, "visible");
        ctx.stack.execute(std::make_unique<commands::SetEmbroideryVisibleCommand>(id, visible),
                          ctx.project);
        return OpStatus::success(
            {{"id", id.value}, {"visible", visible}, {"previous_visible", previous}});
    });
    return s;
}

OpSpec op_set_locked() {
    OpSpec s;
    s.name = "set_locked";
    s.summary = "Verrouille ou libère la position d'un objet (l'optimisation d'ordre ne déplace "
                "pas un objet verrouillé).";
    s.args = {arg("object", "object_id", "objet de broderie", true),
              arg("locked", "boolean", "true = position figée", true)};
    s.example = R"({"op":"set_locked","object":2,"locked":true})";
    s.apply = guarded([](OpContext& ctx) {
        const auto& emb = need_emb(ctx, "object");
        const ObjectId id = emb.id;
        const bool previous = emb.locked;
        const bool locked = need_bool(ctx.args, "locked");
        ctx.stack.execute(std::make_unique<commands::SetEmbroideryLockCommand>(id, locked),
                          ctx.project);
        return OpStatus::success(
            {{"id", id.value}, {"locked", locked}, {"previous_locked", previous}});
    });
    return s;
}

OpSpec op_set_join() {
    OpSpec s;
    s.name = "set_join";
    s.summary = "Entrée/sortie automatiques d'un objet : suit le projet, forcées ou désactivées.";
    s.args = {arg("object", "object_id", "objet de broderie", true),
              arg("mode", "string", "inherit | auto | off", true, {}, "inherit | auto | off")};
    s.example = R"({"op":"set_join","object":2,"mode":"auto"})";
    s.apply = guarded([](OpContext& ctx) {
        const auto& emb = need_emb(ctx, "object");
        const ObjectId id = emb.id;
        const auto previous = emb.join;
        const auto mode = parse_enum(join_table(), need_string(ctx.args, "mode"), "mode");
        ctx.stack.execute(std::make_unique<commands::SetEmbroideryJoinModeCommand>(id, mode),
                          ctx.project);
        return OpStatus::success({{"id", id.value},
                                  {"mode", enum_name(join_table(), mode)},
                                  {"previous_mode", enum_name(join_table(), previous)}});
    });
    return s;
}

OpSpec op_set_connector() {
    OpSpec s;
    s.name = "set_connector";
    s.summary = "Connecteur après l'objet : règles du projet, coupe forcée ou jamais de coupe.";
    s.args = {arg("object", "object_id", "objet de broderie", true),
              arg("mode", "string", "inherit | always_trim | never_trim", true, {},
                  "inherit | always_trim | never_trim")};
    s.example = R"({"op":"set_connector","object":2,"mode":"always_trim"})";
    s.apply = guarded([](OpContext& ctx) {
        const auto& emb = need_emb(ctx, "object");
        const ObjectId id = emb.id;
        const auto previous = emb.connector;
        const auto mode = parse_enum(connector_table(), need_string(ctx.args, "mode"), "mode");
        ctx.stack.execute(std::make_unique<commands::SetEmbroideryConnectorModeCommand>(id, mode),
                          ctx.project);
        return OpStatus::success({{"id", id.value},
                                  {"mode", enum_name(connector_table(), mode)},
                                  {"previous_mode", enum_name(connector_table(), previous)}});
    });
    return s;
}

// --- Opérations : type et paramètres de couture ----------------------------------------------

OpSpec op_set_stitch_type() {
    OpSpec s;
    s.name = "set_stitch_type";
    s.summary =
        "Change le type de points : running, tatami, directional, spiral_fill "
        "(spirale d'Archimède centrable par set_params.center_mm) ou cross_stitch "
        "(point de croix, grille réglable par set_params) ou applique "
        "(placement, arrêt, maintien, arrêt, satin de couverture ; HP-SPEC-001), "
        "ainsi que blanket (boutonnière), contour_fill (concentrique), radial_fill, "
        "crosshatch_fill (croisé), motif_run (motif le long du contour) et motif_fill "
        "(remplissage à motif), réglages par défaut (tatami : angle choisi selon la forme et ses "
        "voisines). Le satin passe par auto_satin.";
    s.args = {arg("object", "object_id", "objet de broderie", true),
              arg("type", "string",
                  "running | tatami | directional | spiral_fill | cross_stitch | applique | "
                  "blanket | contour_fill | radial_fill | crosshatch_fill | motif_run | "
                  "motif_fill",
                  true, {},
                  "running | tatami | directional | spiral_fill | cross_stitch | applique | "
                  "blanket | contour_fill | radial_fill | crosshatch_fill | motif_run | "
                  "motif_fill")};
    s.example = R"({"op":"set_stitch_type","object":2,"type":"running"})";
    s.apply = guarded([](OpContext& ctx) {
        const auto& emb = need_emb(ctx, "object");
        const ObjectId id = emb.id;
        const std::string type = need_string(ctx.args, "type");
        if (type == "satin" || type == "auto_satin") {
            refuse(code::kRefused, "le type « " + type + " » n'est pas disponible ici",
                   "utilisez l'opération auto_satin");
        }
        static const char* const kSimpleTypes[] = {"blanket",         "contour_fill", "radial_fill",
                                                   "crosshatch_fill", "motif_run",    "motif_fill"};
        const bool simple = std::find(std::begin(kSimpleTypes), std::end(kSimpleTypes), type) !=
                            std::end(kSimpleTypes);
        if (type != "running" && type != "tatami" && type != "directional" &&
            type != "spiral_fill" && type != "cross_stitch" && type != "applique" && !simple) {
            refuse(code::kOutOfRange, "type de points « " + type + " » inconnu",
                   "valeurs valides : running, tatami, directional, spiral_fill, cross_stitch, "
                   "applique, blanket, contour_fill, radial_fill, crosshatch_fill, motif_run, "
                   "motif_fill (satin : opération auto_satin)");
        }
        const std::string from = stitch_type_name(emb.params);
        if (from == type) {
            return OpStatus::success(
                {{"id", id.value}, {"from", from}, {"to", type}, {"changed", false}});
        }
        // Mêmes règles que `MainWindow::stitchParamsForType` (le bureau reste un simple câblage).
        document::StitchParams params;
        std::string label;
        if (type == "running") {
            document::RunningStitchParams rp;
            rp.repeats = 3;
            params = rp;
            label = "Type : contour";
        } else if (type == "tatami") {
            document::TatamiParams tatami;
            const auto* source = ctx.project.findObject(emb.source_vector);
            if (source != nullptr && !source->paths.empty()) {
                // Angle selon la forme et ses voisines, jamais 0° partout (lignes visibles).
                tatami.angle = autodigitize::fill_angle_for(ctx.project, source->paths, source->id);
            }
            params = tatami;
            label = "Type : tatami";
        } else if (type == "blanket") {
            params = document::BlanketStitchParams{};
            label = "Type : boutonnière";
        } else if (type == "contour_fill") {
            params = document::ContourFillParams{};
            label = "Type : remplissage concentrique";
        } else if (type == "radial_fill") {
            params = document::RadialFillParams{};
            label = "Type : remplissage radial";
        } else if (type == "crosshatch_fill") {
            params = document::CrosshatchFillParams{};
            label = "Type : remplissage croisé";
        } else if (type == "motif_run") {
            params = document::MotifRunParams{};
            label = "Type : motif le long du contour";
        } else if (type == "motif_fill") {
            params = document::MotifFillParams{};
            label = "Type : remplissage à motif";
        } else if (type == "applique") {
            const auto* source = ctx.project.findObject(emb.source_vector);
            if (source == nullptr || source->paths.empty()) {
                refuse(code::kRefused, "aucun contour source pour l'appliqué");
            }
            params = document::AppliqueParams{};
            label = "Type : appliqué";
        } else if (type == "cross_stitch") {
            const auto* source = ctx.project.findObject(emb.source_vector);
            if (source == nullptr || source->paths.empty()) {
                refuse(code::kRefused, "aucun contour source pour le point de croix");
            }
            params = document::CrossStitchParams{};
            label = "Type : point de croix";
        } else if (type == "spiral_fill") {
            const auto* source = ctx.project.findObject(emb.source_vector);
            if (source == nullptr || source->paths.empty()) {
                refuse(code::kRefused, "aucun contour source pour le remplissage en spirale");
            }
            document::SpiralFillParams spiral;
            if (const auto* tatami = std::get_if<document::TatamiParams>(&emb.params)) {
                spiral.row_spacing = tatami->row_spacing;
                spiral.stitch_length = tatami->stitch_length;
                spiral.inset = tatami->inset;
                spiral.hidden_underpath = tatami->hidden_underpath;
            }
            params = spiral;
            label = "Type : remplissage en spirale";
        } else {
            const auto* source = ctx.project.findObject(emb.source_vector);
            if (source == nullptr || source->paths.empty()) {
                refuse(code::kRefused, "aucun contour source pour le remplissage directionnel");
            }
            document::TatamiParams base; // réglages du tatami repris s'il y a lieu
            if (const auto* tatami = std::get_if<document::TatamiParams>(&emb.params)) {
                base = *tatami;
            }
            params = stitch_generation::directional_from_tatami(
                base, source->paths, static_cast<std::uint32_t>(id.value));
            label = "Type : remplissage directionnel";
        }
        detail::apply_carried(detail::carried_settings(emb.params), params);
        refuse_area_on_open_line(ctx.project, emb, params);
        const std::size_t before = ctx.project.embroidery_objects.size();
        ctx.stack.execute(
            std::make_unique<commands::ConvertFillGroupCommand>(id, std::move(params), label),
            ctx.project);
        return OpStatus::success(
            {{"id", id.value},
             {"from", from},
             {"to", type},
             {"changed", true},
             {"removed_sections", before - ctx.project.embroidery_objects.size()}});
    });
    return s;
}

OpSpec op_auto_fill_angle() {
    OpSpec s;
    s.name = "auto_fill_angle";
    s.summary = "Réoriente des tatamis : chacun suit l'axe de sa forme (45° si ronde ou carrée), "
                "écarté d'au moins 20° des tatamis qui le touchent. Les objets d'un autre type "
                "sont ignorés. Déterministe.";
    s.args = {arg("objects", "array", "objets de broderie à réorienter", true)};
    s.example = R"({"op":"auto_fill_angle","objects":[2,4]})";
    s.apply = guarded([](OpContext& ctx) {
        const auto it = ctx.args.find("objects");
        if (it == ctx.args.end() || !it->is_array() || it->empty()) {
            refuse(code::kUsage, "argument « objects » obligatoire (identifiants)");
        }
        std::vector<ObjectId> targets;
        for (const auto& item : *it) {
            if (!item.is_number_unsigned()) {
                refuse(code::kUsage, "« objects » : identifiants entiers >= 1");
            }
            const ObjectId id{item.get<std::uint64_t>()};
            const auto* emb = ctx.project.findEmbroidery(id);
            if (emb == nullptr) {
                refuse(code::kUnknownObject,
                       "objet de broderie " + std::to_string(id.value) + " inconnu");
            }
            if (emb->is_tatami() &&
                std::find(targets.begin(), targets.end(), id) == targets.end()) {
                targets.push_back(id);
            }
        }
        if (targets.empty()) {
            refuse(code::kRefused, "aucun tatami parmi les objets visés");
        }
        auto group = std::make_unique<commands::CompositeCommand>("Angle automatique");
        for (const auto& [id, angle] : autodigitize::plan_fill_angles(ctx.project, targets)) {
            auto params = ctx.project.findEmbroidery(id)->params;
            auto& tatami = std::get<document::TatamiParams>(params);
            if (tatami.angle == angle) {
                continue;
            }
            tatami.angle = angle;
            group->add(std::make_unique<commands::SetStitchParamsCommand>(id, std::move(params)));
        }
        const bool changed = !group->empty();
        if (changed) {
            ctx.stack.execute(std::move(group), ctx.project);
        }
        return OpStatus::success({{"objects", targets.size()}, {"changed", changed}});
    });
    return s;
}

// STCH-CROS-01 / ADR 0007 : recette du catalogue intégré. Même conversion qu'un changement de
// type (groupe de sections compris), un seul pas d'annulation ; seuls les paramètres restent.
OpSpec op_apply_recipe() {
    OpSpec s;
    s.name = "apply_recipe";
    s.summary = "Applique une recette de points du catalogue intégré (point de tige, Holbein, "
                "point de croix, passé empiétant…) : type et réglages de l'objet sont remplacés. "
                "Liste : openstitch-cli recipes.";
    s.args = {arg("object", "object_id", "objet de broderie", true),
              arg("recipe", "string", "identifiant de recette (openstitch-cli recipes)", true)};
    s.example = R"({"op":"apply_recipe","object":2,"recipe":"stem-stitch"})";
    s.apply = guarded([](OpContext& ctx) {
        const auto& emb = need_emb(ctx, "object");
        const ObjectId id = emb.id;
        const std::string name = need_string(ctx.args, "recipe");
        const auto* recipe = document::find_stitch_recipe(name);
        if (recipe == nullptr) {
            refuse(code::kOutOfRange, "recette « " + name + " » inconnue",
                   "openstitch-cli recipes liste les identifiants");
        }
        if (emb.is_multicolor_gradient() || emb.multi_blend) {
            refuse(code::kRefused, "objet d'un fondu multicolore",
                   "retirez d'abord le fondu (remove_multicolor_gradient)");
        }
        const auto* source = ctx.project.findObject(emb.source_vector);
        if (source == nullptr || source->paths.empty()) {
            refuse(code::kRefused, "aucun contour source pour la recette");
        }
        document::StitchParams params = recipe->params;
        if (auto* directional = std::get_if<document::DirectionalFillParams>(&params)) {
            // Graine de l'aspect fait main propre à l'objet, comme `set_stitch_type`.
            directional->seed = static_cast<std::uint32_t>(id.value);
        }
        refuse_area_on_open_line(ctx.project, emb, params);
        const std::string from = stitch_type_name(emb.params);
        const std::size_t before = ctx.project.embroidery_objects.size();
        ctx.stack.execute(std::make_unique<commands::ConvertFillGroupCommand>(
                              id, std::move(params), "Recette : " + std::string(recipe->name_fr)),
                          ctx.project);
        const auto* after = ctx.project.findEmbroidery(id);
        return OpStatus::success(
            {{"id", id.value},
             {"recipe", std::string(recipe->id)},
             {"version", recipe->version},
             {"fidelity", std::string(document::recipe_fidelity_id(recipe->fidelity))},
             {"from", from},
             {"to", after != nullptr ? stitch_type_name(after->params) : from},
             {"removed_sections", before - ctx.project.embroidery_objects.size()}});
    });
    return s;
}

OpSpec op_directional_guides() {
    OpSpec s;
    s.name = "directional_guides";
    s.summary = "Remplissage directionnel guidé par la forme : convertit l'objet (tatami ou "
                "directionnel) et REMPLACE ses guides par ceux de l'axe médian de sa forme (même "
                "algorithme que « Générer un guide depuis la forme » du bureau). Les lignes de "
                "rupture sont conservées.";
    s.args = {arg("object", "object_id", "objet de broderie (tatami ou directionnel)", true),
              arg("simplify_mm", "number",
                  "simplification des guides (Douglas-Peucker) : peu de nœuds, retouchables "
                  "à la main ; absent ou 0 = un nœud tous les 2,5 mm (historique)",
                  false, "mm", "[0 ; 2]")};
    s.example = R"({"op":"directional_guides","object":28})";
    s.apply = guarded([](OpContext& ctx) {
        const auto& emb = need_emb(ctx, "object");
        const ObjectId id = emb.id;
        if (!(emb.is_tatami() || emb.is_directional())) {
            refuse(code::kRefused,
                   "seul un tatami ou un remplissage directionnel reçoit des guides",
                   "convertir d'abord avec set_stitch_type");
        }
        const auto* source = ctx.project.findObject(emb.source_vector);
        if (source == nullptr || source->paths.empty()) {
            refuse(code::kRefused, "aucun contour source pour le remplissage directionnel");
        }
        stitch_generation::DirectionalGuideOptions options;
        if (ctx.args.contains("simplify_mm")) {
            options.simplify_tolerance = to_micrometers(Millimeters{
                number_in_range("simplify_mm", ctx.args.at("simplify_mm"), 0.0, 2.0, "mm")});
        }
        std::vector<geometry::Path> guides;
        for (const auto& set : source->paths) {
            auto g = stitch_generation::directional_guides_from_region(set, options);
            guides.insert(guides.end(), std::make_move_iterator(g.begin()),
                          std::make_move_iterator(g.end()));
        }
        if (guides.empty()) {
            refuse(code::kRefused, "aucun axe exploitable pour cette forme",
                   "forme trop compacte ou trop étroite : garder le guide par défaut");
        }
        const bool wasDirectional = emb.is_directional();
        document::DirectionalFillParams params;
        if (const auto* d = std::get_if<document::DirectionalFillParams>(&emb.params)) {
            params = *d;
        } else {
            document::TatamiParams base;
            if (const auto* t = std::get_if<document::TatamiParams>(&emb.params)) {
                base = *t;
            }
            params = stitch_generation::directional_from_tatami(
                base, source->paths, static_cast<std::uint32_t>(id.value));
        }
        params.guides = std::move(guides);
        const std::size_t count = params.guides.size();
        if (wasDirectional) {
            ctx.stack.execute(std::make_unique<commands::EditDirectionalFillCommand>(
                                  id, std::move(params), "Générer un guide de direction"),
                              ctx.project);
        } else {
            ctx.stack.execute(std::make_unique<commands::ConvertFillGroupCommand>(
                                  id, document::StitchParams{std::move(params)},
                                  "Type : remplissage directionnel"),
                              ctx.project);
        }
        return OpStatus::success(
            {{"id", id.value}, {"guides", count}, {"converted", !wasDirectional}});
    });
    return s;
}

OpSpec op_set_params() {
    OpSpec s;
    s.name = "set_params";
    s.summary = "Modifie PARTIELLEMENT les paramètres de couture d'un objet (un seul pas "
                "d'annulation). Aucun champ n'est ignoré : champ inexistant pour le type = refus.";
    s.args = {arg("object", "object_id", "objet de broderie", true),
              arg("params", "object", params_catalog_text(), true)};
    s.example = R"({"op":"set_params","object":2,"params":{"row_spacing_mm":0.45,)"
                R"("angle_deg":30,"underlay_edge":true}})";
    s.apply = guarded([](OpContext& ctx) {
        const auto& emb = need_emb(ctx, "object");
        const ObjectId id = emb.id;
        const json& req = ctx.args.at("params");
        if (!req.is_object() || req.empty()) {
            refuse(code::kUsage, "« params » doit être un objet non vide {champ: valeur}");
        }
        document::StitchParams updated = emb.params;
        const std::string type = stitch_type_name(emb.params);
        json changes;
        std::visit(
            [&](auto& p) {
                using P = std::remove_cvref_t<decltype(p)>;
                changes = apply_fields<P>(p, req, fields_of<P>(), type);
                if constexpr (std::is_same_v<P, document::AutoSatinParams>) {
                    if (p.split_length > p.split_threshold) {
                        refuse(code::kOutOfRange,
                               "split_length_mm (" + num(to_millimeters(p.split_length).value) +
                                   ") ne peut pas dépasser split_threshold_mm (" +
                                   num(to_millimeters(p.split_threshold).value) + ")");
                    }
                }
            },
            updated);
        std::vector<std::string> names;
        for (const auto& [key, value] : req.items()) {
            names.push_back(key);
        }
        ctx.stack.execute(
            std::make_unique<commands::SetStitchParamsCommand>(id, std::move(updated), join(names)),
            ctx.project);
        return OpStatus::success({{"id", id.value}, {"type", type}, {"changed", changes}});
    });
    return s;
}

// --- Opérations : ordre ------------------------------------------------------------------------

OpSpec op_set_order() {
    OpSpec s;
    s.name = "set_order";
    s.summary = "Déplace un objet dans l'ordre de couture : position 0-based, avant/après un "
                "autre objet, ou au début/à la fin.";
    s.args = {arg("object", "object_id", "objet de broderie à déplacer", true),
              arg("position", "integer", "index final 0-based dans l'ordre de couture", false, {},
                  "[0 ; nombre d'objets - 1]"),
              arg("before", "object_id", "placer juste avant cet objet"),
              arg("after", "object_id", "placer juste après cet objet"),
              arg("to_front", "boolean", "true : en premier"),
              arg("to_back", "boolean", "true : en dernier")};
    s.example = R"({"op":"set_order","object":2,"to_back":true})";
    s.apply = guarded([](OpContext& ctx) {
        const auto& emb = need_emb(ctx, "object");
        const ObjectId id = emb.id;
        const char* modes[] = {"position", "before", "after", "to_front", "to_back"};
        std::vector<std::string> given;
        for (const char* m : modes) {
            if (ctx.args.contains(m)) {
                given.emplace_back(m);
            }
        }
        if (given.size() != 1) {
            refuse(code::kUsage,
                   "indiquez exactement un de : position, before, after, to_front, to_back",
                   "reçu : " + (given.empty() ? std::string("aucun") : join(given)));
        }
        const std::vector<ObjectId> order = current_order(ctx.project);
        std::vector<ObjectId> rest;
        std::size_t from = 0;
        for (std::size_t i = 0; i < order.size(); ++i) {
            if (order[i] == id) {
                from = i;
            } else {
                rest.push_back(order[i]);
            }
        }
        const auto index_in_rest = [&](ObjectId ref) {
            return static_cast<std::size_t>(std::find(rest.begin(), rest.end(), ref) -
                                            rest.begin());
        };
        std::size_t to = 0;
        const std::string mode = given.front();
        if (mode == "position") {
            const long long p = ctx.args.at("position").get<long long>();
            if (p < 0 || p >= static_cast<long long>(order.size())) {
                refuse(code::kOutOfRange, "position " + std::to_string(p) + " hors plage [0 ; " +
                                              std::to_string(order.size() - 1) + "]");
            }
            to = static_cast<std::size_t>(p);
        } else if (mode == "before" || mode == "after") {
            const auto& ref = need_emb(ctx, mode.c_str());
            if (ref.id == id) {
                refuse(code::kRefused, "« " + mode + " » désigne l'objet déplacé lui-même");
            }
            to = index_in_rest(ref.id) + (mode == "after" ? 1U : 0U);
        } else {
            if (!ctx.args.at(mode).get<bool>()) {
                refuse(code::kUsage, "« " + mode + " » doit valoir true");
            }
            to = mode == "to_front" ? 0 : rest.size();
        }
        std::vector<ObjectId> next = rest;
        next.insert(next.begin() + static_cast<std::ptrdiff_t>(to), id);
        const bool changed = next != order;
        if (changed) {
            ctx.stack.execute(std::make_unique<commands::ReorderEmbroideryCommand>(next),
                              ctx.project);
        }
        return OpStatus::success({{"id", id.value},
                                  {"from_position", from},
                                  {"to_position", to},
                                  {"changed", changed},
                                  {"order_before", id_array(order)},
                                  {"order_after", id_array(next)}});
    });
    return s;
}

// Centre représentatif d'un objet : même règle que le bureau (`MainWindow::embroideryCentroid`,
// non réutilisable : méthode d'une fenêtre Qt) -- satin : moyenne des nœuds des rails ; autres :
// moyenne des nœuds du contour extérieur du premier morceau de l'objet vectoriel source.
Vec2um embroidery_centroid(const document::Project& project,
                           const document::EmbroideryObject& obj) {
    std::int64_t sx = 0;
    std::int64_t sy = 0;
    std::int64_t n = 0;
    const auto accumulate = [&](const geometry::Path& path) {
        for (const auto& node : path.nodes) {
            sx += node.pos.x.value;
            sy += node.pos.y.value;
            ++n;
        }
    };
    if (const auto* satin = std::get_if<document::SatinParams>(&obj.params)) {
        accumulate(satin->rail_a);
        accumulate(satin->rail_b);
    } else if (const auto* vec = project.findObject(obj.source_vector);
               vec != nullptr && !vec->paths.empty()) {
        accumulate(vec->paths.front().outer);
    }
    if (n == 0) {
        return {};
    }
    return Vec2um{Micrometers{static_cast<std::int32_t>(sx / n)},
                  Micrometers{static_cast<std::int32_t>(sy / n)}};
}

std::vector<optimization::OrderItem> order_items(const document::Project& project) {
    std::vector<optimization::OrderItem> items;
    // HP-ENG-010 : extrémités réelles de couture (séquence effective) ; absentes en cas d'échec,
    // le centre sert alors de repli.
    std::vector<stitch::ObjectEndpoints> endpoints;
    if (auto seq = stitch_generation::effective_sequence(project); seq) {
        endpoints = stitch::object_endpoints(*seq);
    }
    for (const auto& obj : project.embroidery_objects) {
        optimization::OrderItem item;
        item.id = obj.id;
        item.rgb = obj.rgb;
        item.centroid = embroidery_centroid(project, obj);
        item.locked = obj.locked || project.shapeLockedByCalque(obj.source_vector);
        item.layer = project.calqueRankOf(obj);
        if (const auto it = std::find_if(endpoints.begin(), endpoints.end(),
                                         [&](const auto& e) { return e.id == obj.id; });
            it != endpoints.end()) {
            item.entry = it->first;
            item.exit = it->last;
        }
        if (const auto* vec =
                project.findObject(obj.source_vector)) { // aire : stratégie « layered »
            for (const auto& set : vec->paths) {
                item.area_mm2 += geometry::path_set_area_um2(set) / 1e6;
            }
        }
        items.push_back(item);
    }
    return items;
}

double round1(double v) {
    return std::round(v * 10.0) / 10.0;
}

OpSpec op_optimize_order() {
    OpSpec s;
    s.name = "optimize_order";
    s.summary = "Réordonne les objets pour réduire changements de fil et déplacements (les objets "
                "verrouillés ne bougent pas).";
    s.args = {arg("strategy", "string",
                  "document | by_color | by_proximity | color_then_proximity | layered", true, {},
                  "document | by_color | by_proximity | color_then_proximity | layered"),
              arg("improve", "boolean",
                  "amélioration locale 2-opt / Or-opt après la stratégie (borne déterministe)",
                  false, {}, "true | false (défaut false)")};
    s.example = R"({"op":"optimize_order","strategy":"color_then_proximity"})";
    s.apply = guarded([](OpContext& ctx) {
        const std::string name = need_string(ctx.args, "strategy");
        const auto strategy = parse_enum(strategy_table(), name, "strategy");
        const auto items_before = order_items(ctx.project);
        const auto cost_before = optimization::compute_cost(items_before);
        const std::vector<ObjectId> before = current_order(ctx.project);
        // HP-SEQ-001/008 : amélioration locale optionnelle ; départ / arrivée du design.
        optimization::OrderOptions options;
        if (ctx.args.value("improve", false)) {
            options.improve_budget = optimization::kDefaultImproveBudget;
        }
        options.start = ctx.project.finishing.design_start;
        options.end = ctx.project.finishing.design_end;
        // Calques (HP-OBJ-024) : l'optimisation ne franchit pas les calques.
        const std::vector<ObjectId> next = ctx.project.groupedByCalque(
            optimization::optimize_order(items_before, strategy, options));
        const bool changed = !next.empty() && next != before;
        if (changed) {
            ctx.stack.execute(std::make_unique<commands::ReorderEmbroideryCommand>(next),
                              ctx.project);
        }
        const auto cost_after = optimization::compute_cost(order_items(ctx.project));
        return OpStatus::success({{"strategy", name},
                                  {"changed", changed},
                                  {"order_before", id_array(before)},
                                  {"order_after", id_array(current_order(ctx.project))},
                                  {"travel_mm_before", round1(cost_before.travel_um / 1000.0)},
                                  {"travel_mm_after", round1(cost_after.travel_um / 1000.0)},
                                  {"color_changes_before", cost_before.color_changes},
                                  {"color_changes_after", cost_after.color_changes}});
    });
    return s;
}

json speed_json(const SpeedMetrics& m) {
    return {{"seconds", round1(m.seconds)},
            {"stitches", m.stitches},
            {"trims", m.trims},
            {"jumps", m.jumps},
            {"color_changes", m.color_changes},
            {"jump_mm", round1(m.jump_mm)}};
}

// HP-SEQ-009 : plan « Vitesse maximale ».
OpSpec op_optimize_speed() {
    OpSpec s;
    s.name = "optimize_speed";
    s.summary = "Accélère la couture : essaie un catalogue d'optimisations (ordre, trajets cachés, "
                "points superflus), mesure chacune sur la séquence réelle et garde celles qui "
                "font gagner du temps. Une seule étape d'annulation.";
    s.args = {arg("level", "string",
                  "same_look : rien de visible ne change ; lighter : aussi moins de points "
                  "visibles (densité, longueur de point, sous-couches)",
                  false, {}, "same_look | lighter (défaut same_look)")};
    s.example = R"({"op":"optimize_speed","level":"same_look"})";
    s.apply = guarded([](OpContext& ctx) {
        const std::string name =
            ctx.args.contains("level") ? need_string(ctx.args, "level") : "same_look";
        if (name != "same_look" && name != "lighter") {
            refuse(code::kOutOfRange, "level : « " + name + " » inconnu", "same_look | lighter");
        }
        const auto plan =
            plan_speed(ctx.project, name == "lighter" ? SpeedLevel::Lighter : SpeedLevel::SameLook);
        if (!plan) {
            refuse(code::kRefused, plan.error().message, plan.error().detail);
        }
        json steps = json::array();
        for (const SpeedStep& step : plan->steps) {
            json item = {{"id", step.id}, {"label", step.label}, {"applied", step.applied}};
            if (step.tried) {
                item["before"] = speed_json(step.before);
                item["after"] = speed_json(step.after);
            }
            steps.push_back(std::move(item));
        }
        if (auto command = make_speed_command(ctx.project, *plan)) {
            ctx.stack.execute(std::move(command), ctx.project);
        }
        return OpStatus::success({{"level", name},
                                  {"changed", plan->changes()},
                                  {"applied", plan->applied_count()},
                                  {"before", speed_json(plan->before)},
                                  {"after", speed_json(plan->after)},
                                  {"steps", std::move(steps)}});
    });
    return s;
}

// --- Opérations : projet ---------------------------------------------------------------------

OpSpec op_remove_object() {
    OpSpec s;
    s.name = "remove_object";
    s.summary = "Supprime un objet de broderie. La forme vectorielle source est conservée (comme "
                "le bureau), sauf avec with_source=true et si plus aucun objet ne l'utilise.";
    s.args = {
        arg("object", "object_id", "objet de broderie à supprimer", true),
        arg("with_source", "boolean",
            "true : supprime aussi la forme source si elle n'est plus utilisée (défaut false)")};
    s.example = R"({"op":"remove_object","object":4})";
    s.apply = guarded([](OpContext& ctx) {
        const auto& emb = need_emb(ctx, "object");
        const ObjectId id = emb.id;
        const ObjectId source = emb.source_vector;
        bool with_source = false;
        if (const auto it = ctx.args.find("with_source"); it != ctx.args.end()) {
            with_source = need_bool(ctx.args, "with_source");
        }
        const auto* vec = ctx.project.findObject(source);
        const bool used_by_others = std::any_of(ctx.project.embroidery_objects.begin(),
                                                ctx.project.embroidery_objects.end(),
                                                [&](const document::EmbroideryObject& e) {
                                                    return e.id != id && e.source_vector == source;
                                                });
        std::string kept_reason;
        bool remove_source = false;
        if (vec != nullptr) {
            if (used_by_others) {
                kept_reason = "utilisée par d'autres objets de broderie";
            } else if (vec->text_owner) {
                kept_reason = "lettre d'un objet texte";
            } else if (with_source || !vec->visible) { // proxy invisible (satin manuel) : emporté
                remove_source = true;
            }
        }
        auto group = std::make_unique<commands::CompositeCommand>("Supprimer l'objet de broderie");
        group->add(std::make_unique<commands::RemoveEmbroideryObjectCommand>(id));
        if (remove_source) {
            group->add(std::make_unique<commands::RemoveVectorObjectCommand>(source));
        }
        ctx.stack.execute(std::move(group), ctx.project);
        json r = {
            {"id", id.value}, {"source_vector", source.value}, {"source_removed", remove_source}};
        if (with_source && !remove_source && !kept_reason.empty()) {
            r["source_kept_reason"] = kept_reason;
        }
        return OpStatus::success(std::move(r));
    });
    return s;
}

OpSpec op_discard_overrides() {
    OpSpec s;
    s.name = "discard_overrides";
    s.summary =
        "Abandonne les retouches manuelles de points d'un objet (retour aux points générés).";
    s.args = {arg("object", "object_id", "objet de broderie", true)};
    s.example = R"({"op":"discard_overrides","object":2})";
    s.apply = guarded([](OpContext& ctx) {
        const auto& emb = need_emb(ctx, "object");
        const ObjectId id = emb.id;
        const std::size_t count = emb.overrides.size();
        if (count > 0) {
            ctx.stack.execute(std::make_unique<commands::DiscardOverridesCommand>(id), ctx.project);
        }
        return OpStatus::success({{"id", id.value}, {"discarded", count}});
    });
    return s;
}

json canvas_json(const document::Canvas& c) {
    return {{"width_mm", to_millimeters(c.width).value},
            {"height_mm", to_millimeters(c.height).value},
            {"margin_mm", to_millimeters(c.margin).value},
            {"shape", c.shape == document::HoopShape::Ellipse            ? "ellipse"
                      : c.shape == document::HoopShape::RoundedRectangle ? "rounded"
                                                                         : "rectangle"},
            {"corner_radius_mm", to_millimeters(c.corner_radius).value}};
}

OpSpec op_set_canvas() {
    OpSpec s;
    s.name = "set_canvas";
    s.summary = "Définit le cadre de broderie (largeur, hauteur, marge de sécurité). Au moins un "
                "argument ; les absents gardent leur valeur.";
    s.args = {arg("width_mm", "number", "largeur du cadre", false, "mm", "]0 ; 2000]"),
              arg("height_mm", "number", "hauteur du cadre", false, "mm", "]0 ; 2000]"),
              arg("margin_mm", "number", "marge de sécurité sur chaque côté", false, "mm",
                  "[0 ; 500], 2 x marge < min(largeur, hauteur)"),
              arg("hoop", "string",
                  "identifiant d'un cadre de la bibliothèque (taille et forme), ex. round-150 ; "
                  "width_mm / height_mm / shape donnés en plus l'emportent",
                  false, "", "voir document::hoop_library()"),
              arg("shape", "string", "forme du cadre : rectangle, ellipse (rond ou ovale), rounded",
                  false, "", "rectangle | ellipse | rounded"),
              arg("corner_radius_mm", "number", "rayon des coins (forme rounded)", false, "mm",
                  "[0 ; 500]")};
    s.example = R"({"op":"set_canvas","width_mm":160,"height_mm":260,"margin_mm":5})";
    s.apply = guarded([](OpContext& ctx) {
        if (!ctx.args.contains("width_mm") && !ctx.args.contains("height_mm") &&
            !ctx.args.contains("margin_mm") && !ctx.args.contains("hoop") &&
            !ctx.args.contains("shape") && !ctx.args.contains("corner_radius_mm")) {
            refuse(code::kUsage,
                   "indiquez au moins un de : hoop, width_mm, height_mm, margin_mm, shape, "
                   "corner_radius_mm");
        }
        const document::Canvas before = ctx.project.canvas;
        document::Canvas next = before;
        if (const auto it = ctx.args.find("hoop"); it != ctx.args.end()) {
            const std::string id = it->get<std::string>();
            const document::HoopSpec* spec = document::find_hoop(id);
            if (spec == nullptr) {
                refuse(code::kOutOfRange, "cadre inconnu : « " + id + " »",
                       "voir la bibliothèque de cadres (hoop_library)");
            }
            next = document::canvas_from_hoop(*spec, before.margin);
        }
        if (const auto it = ctx.args.find("shape"); it != ctx.args.end()) {
            const std::string shape = it->get<std::string>();
            if (shape == "rectangle") {
                next.shape = document::HoopShape::Rectangle;
            } else if (shape == "ellipse") {
                next.shape = document::HoopShape::Ellipse;
            } else if (shape == "rounded") {
                next.shape = document::HoopShape::RoundedRectangle;
            } else {
                refuse(code::kOutOfRange, "« shape » : « " + shape + " » inconnue",
                       "rectangle, ellipse ou rounded");
            }
        }
        if (const auto it = ctx.args.find("corner_radius_mm"); it != ctx.args.end()) {
            const double d = it->get<double>();
            if (!(d >= 0.0 && d <= 500.0)) {
                refuse(code::kOutOfRange,
                       "« corner_radius_mm » : " + num(d) + " hors plage [0 ; 500] mm");
            }
            next.corner_radius = to_micrometers(Millimeters{d});
        }
        const auto dimension = [&](const char* key, Micrometers& target) {
            if (const auto it = ctx.args.find(key); it != ctx.args.end()) {
                const double d = it->get<double>();
                if (!(d > 0.0 && d <= 2000.0)) {
                    refuse(code::kOutOfRange,
                           std::string("« ") + key + " » : " + num(d) + " hors plage ]0 ; 2000] mm",
                           "la dimension du cadre doit être strictement positive");
                }
                target = to_micrometers(Millimeters{d});
                if (target.value <= 0) {
                    refuse(code::kOutOfRange,
                           std::string("« ") + key + " » : " + num(d) + " mm arrondi à 0 µm");
                }
            }
        };
        dimension("width_mm", next.width);
        dimension("height_mm", next.height);
        if (const auto it = ctx.args.find("margin_mm"); it != ctx.args.end()) {
            const double d = it->get<double>();
            if (!(d >= 0.0 && d <= 500.0)) {
                refuse(code::kOutOfRange, "« margin_mm » : " + num(d) + " hors plage [0 ; 500] mm");
            }
            next.margin = to_micrometers(Millimeters{d});
        }
        if (2 * static_cast<std::int64_t>(next.margin.value) >=
            std::min(next.width.value, next.height.value)) {
            refuse(code::kOutOfRange,
                   "la marge (" + num(to_millimeters(next.margin).value) +
                       " mm de chaque côté) ne laisse aucune zone brodable",
                   "réduisez margin_mm ou agrandissez le cadre");
        }
        ctx.stack.execute(std::make_unique<commands::SetCanvasCommand>(next), ctx.project);
        return OpStatus::success({{"before", canvas_json(before)}, {"after", canvas_json(next)}});
    });
    return s;
}

OpSpec op_set_machine() {
    OpSpec s;
    s.name = "set_machine";
    s.summary = "Choisit le profil machine du projet (champ, cadres, aiguilles, formats : sert aux "
                "vérifications avant export). Chaîne vide = aucune machine.";
    s.args = {arg("machine", "string", "identifiant du profil, ex. generic-multi-6 ; vide = aucune",
                  true, "", "voir document::machine_profiles()")};
    s.example = R"({"op":"set_machine","machine":"generic-multi-6"})";
    s.apply = guarded([](OpContext& ctx) {
        const std::string id = ctx.args.at("machine").get<std::string>();
        if (!id.empty() && document::find_machine(id) == nullptr) {
            refuse(code::kOutOfRange, "machine inconnue : « " + id + " »",
                   "voir les profils machine disponibles (machine_profiles)");
        }
        const std::string before = ctx.project.machine_id;
        ctx.stack.execute(std::make_unique<commands::SetMachineCommand>(id), ctx.project);
        return OpStatus::success({{"before", before}, {"after", id}});
    });
    return s;
}

const std::vector<Field<document::SequenceFinishing>>& finishing_fields() {
    using P = document::SequenceFinishing;
    static const auto fields = [] {
        std::vector<Field<P>> v;
        v.push_back(bool_field<P>("enabled", &P::enabled));
        v.push_back(mm_field<P>("trim_threshold_mm", &P::trim_threshold, 0.5, 100.0));
        v.push_back(bool_field<P>("trim_before_color_change", &P::trim_before_color_change));
        v.push_back(enum_field<P>("lock", &P::lock_type, lock_stitch_table()));
        v.push_back(mm_field<P>("lock_length_mm", &P::lock_length, 0.2, 3.0));
        v.push_back(int_field<P>("lock_passes", &P::lock_passes, 1, 4));
        v.push_back(bool_field<P>("filter_short_stitches", &P::filter_short_stitches));
        v.push_back(mm_field<P>("min_stitch_length_mm", &P::min_stitch_length, 0.1, 2.0));
        v.push_back(bool_field<P>("split_long_stitches", &P::split_long_stitches));
        v.push_back(mm_field<P>("max_stitch_length_mm", &P::max_stitch_length, 1.0, 12.1));
        v.push_back(bool_field<P>("auto_join", &P::auto_join));
        const auto ht = [](auto member) {
            return [member](auto& f) -> auto& { return f.hidden_travel.*member; };
        };
        using H = document::HiddenTravel;
        v.push_back(bool_field<P>("hidden_travel", ht(&H::enabled)));
        v.push_back(mm_field<P>("hidden_travel_max_jump_mm", ht(&H::max_hidden_jump), 0.0, 20.0));
        v.push_back(
            mm_field<P>("hidden_travel_max_bridge_mm", ht(&H::max_bridge_length), 0.0, 100.0));
        v.push_back(
            mm_field<P>("hidden_travel_bridge_stitch_mm", ht(&H::bridge_stitch_length), 0.5, 7.0));
        v.push_back(mm_field<P>("hidden_travel_cover_thread_width_mm", ht(&H::cover_thread_width),
                                0.1, 2.0));
        v.push_back(mm_field<P>("hidden_travel_cover_margin_mm", ht(&H::cover_margin), 0.0, 2.0));
        v.push_back(bool_field<P>("hidden_travel_between_objects", ht(&H::between_objects)));
        v.push_back(bool_field<P>("hidden_travel_within_object", ht(&H::within_object)));
        v.push_back(bool_field<P>("hidden_travel_reorder_underlay", ht(&H::reorder_underlay)));
        v.push_back(bool_field<P>("hidden_travel_reorder_regions", ht(&H::reorder_regions)));
        v.push_back(
            bool_field<P>("hidden_travel_same_color_surface", ht(&H::allow_same_color_surface)));
        v.push_back(mm_field<P>("hidden_travel_underlap_mm", ht(&H::underlap), 0.0, 3.0));
        // HP-SEQ-009 : finitions de vitesse.
        const auto sp = [](auto member) {
            return [member](auto& f) -> auto& { return f.speed.*member; };
        };
        using S = document::SpeedFinishing;
        v.push_back(mm_field<P>("speed_short_run_single_lock_mm", sp(&S::short_run_single_lock),
                                0.0, 50.0));
        v.push_back(mm_field<P>("speed_direct_link_mm", sp(&S::direct_link), 0.0, 2.0));
        v.push_back(mm_field<P>("speed_hidden_max_stitch_mm", sp(&S::hidden_max_stitch), 0.0, 7.0));
        v.push_back(
            mm_field<P>("speed_straight_max_stitch_mm", sp(&S::straight_max_stitch), 0.0, 7.0));
        v.push_back(mm_field<P>("speed_min_underlay_run_mm", sp(&S::min_underlay_run), 0.0, 20.0));
        v.push_back(mm_field<P>("speed_min_island_mm", sp(&S::min_island), 0.0, 20.0));
        v.push_back(bool_field<P>("speed_drop_hidden_runs", sp(&S::drop_hidden_runs)));
        v.push_back(bool_field<P>("speed_reorder_islands", sp(&S::reorder_islands)));
        return v;
    }();
    return fields;
}

OpSpec op_set_finishing() {
    OpSpec s;
    s.name = "set_finishing";
    s.summary = "Modifie les finitions de la séquence du projet (coupes, points d'arrêt, points "
                "courts, ponts cachés). Mise à jour partielle : au moins un argument.";
    for (const auto& f : finishing_fields()) {
        s.args.push_back(arg(f.name, f.type,
                             "réglage de finition « " + f.name + " »" +
                                 (f.unit.empty() ? "" : " (" + f.unit + ")"),
                             false, f.unit, f.range));
    }
    s.example = R"({"op":"set_finishing","trim_threshold_mm":4,"lock":"triangle",)"
                R"("hidden_travel":true})";
    s.apply = guarded([](OpContext& ctx) {
        json req = json::object();
        for (const auto& [key, value] : ctx.args.items()) {
            if (key != "op") {
                req[key] = value;
            }
        }
        if (req.empty()) {
            refuse(code::kUsage, "indiquez au moins un réglage à modifier",
                   "réglages : " + join(field_names(finishing_fields())));
        }
        document::SequenceFinishing next = ctx.project.finishing;
        const json changes =
            apply_fields<document::SequenceFinishing>(next, req, finishing_fields(), "finition");
        ctx.stack.execute(std::make_unique<commands::SetFinishingCommand>(next), ctx.project);
        return OpStatus::success({{"changed", changes}});
    });
    return s;
}

// HP-SEQ-008 : points de départ / d'arrivée du design (mm, repère document, Y vers le haut).
OpSpec op_set_design_points() {
    OpSpec s;
    s.name = "set_design_points";
    s.summary = "Définit (ou efface) les points de départ et d'arrivée du design, utilisés par "
                "l'optimisation de l'ordre de couture. Au moins un argument.";
    s.args = {arg("start_x_mm", "number", "départ X", false, "mm", "-1000..1000"),
              arg("start_y_mm", "number", "départ Y", false, "mm", "-1000..1000"),
              arg("end_x_mm", "number", "arrivée X", false, "mm", "-1000..1000"),
              arg("end_y_mm", "number", "arrivée Y", false, "mm", "-1000..1000"),
              arg("clear", "string", "start | end | both : efface ce point", false, {},
                  "start | end | both")};
    s.example = R"({"op":"set_design_points","start_x_mm":0,"start_y_mm":0,"end_x_mm":10,)"
                R"("end_y_mm":0})";
    s.apply = guarded([](OpContext& ctx) {
        document::SequenceFinishing next = ctx.project.finishing;
        const auto read_point = [&](const char* kx, const char* ky,
                                    std::optional<Vec2um>& target) -> bool {
            const bool hasX = ctx.args.contains(kx);
            const bool hasY = ctx.args.contains(ky);
            if (!hasX && !hasY) {
                return false;
            }
            if (!hasX || !hasY) {
                refuse(code::kUsage, std::string("indiquez ") + kx + " ET " + ky,
                       "un point se donne par ses deux coordonnées");
            }
            const double x = ctx.args.at(kx).get<double>();
            const double y = ctx.args.at(ky).get<double>();
            if (!(x >= -1000.0 && x <= 1000.0 && y >= -1000.0 && y <= 1000.0)) {
                refuse(code::kOutOfRange, "coordonnée hors de -1000..1000 mm", "valeurs en mm");
            }
            target = Vec2um{Micrometers{static_cast<std::int32_t>(std::lround(x * 1000.0))},
                            Micrometers{static_cast<std::int32_t>(std::lround(y * 1000.0))}};
            return true;
        };
        bool any = read_point("start_x_mm", "start_y_mm", next.design_start);
        any = read_point("end_x_mm", "end_y_mm", next.design_end) || any;
        if (ctx.args.contains("clear")) {
            const std::string c = ctx.args.at("clear").get<std::string>();
            if (c != "start" && c != "end" && c != "both") {
                refuse(code::kOutOfRange, "clear : « " + c + " » inconnu", "start | end | both");
            }
            if (c != "end") {
                next.design_start.reset();
            }
            if (c != "start") {
                next.design_end.reset();
            }
            any = true;
        }
        if (!any) {
            refuse(code::kUsage, "indiquez un point à définir ou clear", "voir les arguments");
        }
        ctx.stack.execute(std::make_unique<commands::SetFinishingCommand>(next), ctx.project);
        return OpStatus::success({{"has_start", next.design_start.has_value()},
                                  {"has_end", next.design_end.has_value()}});
    });
    return s;
}

// HP-SEQ-008 : point zéro de l'aiguille (origine du fichier machine, mm, repère document). Absent
// des deux arguments = retour au centre de la broderie.
OpSpec op_set_needle_origin() {
    OpSpec s;
    s.name = "set_needle_origin";
    s.summary = "Définit le point zéro de l'aiguille : où elle est posée AVANT de lancer la "
                "broderie (origine du fichier machine), distinct du premier point cousu. Sans "
                "argument : efface le point (retour au centre de la broderie). Les deux "
                "coordonnées vont ensemble.";
    s.args = {arg("needle_x_mm", "number", "point zéro X", false, "mm", "-1000..1000"),
              arg("needle_y_mm", "number", "point zéro Y", false, "mm", "-1000..1000")};
    s.example = R"({"op":"set_needle_origin","needle_x_mm":-25,"needle_y_mm":12.5})";
    s.apply = guarded([](OpContext& ctx) {
        const bool hasX = ctx.args.contains("needle_x_mm");
        const bool hasY = ctx.args.contains("needle_y_mm");
        if (hasX != hasY) {
            refuse(code::kUsage, "indiquez needle_x_mm ET needle_y_mm",
                   "un point se donne par ses deux coordonnées ; aucun des deux efface le point");
        }
        document::SequenceFinishing next = ctx.project.finishing;
        if (hasX) {
            const double x = ctx.args.at("needle_x_mm").get<double>();
            const double y = ctx.args.at("needle_y_mm").get<double>();
            if (!(x >= -1000.0 && x <= 1000.0 && y >= -1000.0 && y <= 1000.0)) {
                refuse(code::kOutOfRange, "coordonnée hors de -1000..1000 mm", "valeurs en mm");
            }
            next.needle_origin =
                Vec2um{Micrometers{static_cast<std::int32_t>(std::lround(x * 1000.0))},
                       Micrometers{static_cast<std::int32_t>(std::lround(y * 1000.0))}};
        } else {
            next.needle_origin.reset();
        }
        ctx.stack.execute(std::make_unique<commands::SetFinishingCommand>(next), ctx.project);
        return OpStatus::success({{"has_needle_origin", next.needle_origin.has_value()}});
    });
    return s;
}

} // namespace

void register_param_ops(std::vector<OpSpec>& out) {
    out.push_back(op_set_color());
    out.push_back(op_blend_boundary());
    out.push_back(op_unblend_boundary());
    out.push_back(op_propose_boundary_blends());
    out.push_back(op_rename());
    out.push_back(op_set_semantic());
    out.push_back(op_set_visible());
    out.push_back(op_set_locked());
    out.push_back(op_set_join());
    out.push_back(op_set_connector());
    out.push_back(op_set_stitch_type());
    out.push_back(op_auto_fill_angle());
    out.push_back(op_apply_recipe());
    out.push_back(op_directional_guides());
    out.push_back(op_set_params());
    out.push_back(op_set_order());
    out.push_back(op_optimize_order());
    out.push_back(op_optimize_speed());
    out.push_back(op_remove_object());
    out.push_back(op_discard_overrides());
    out.push_back(op_set_canvas());
    out.push_back(op_set_machine());
    out.push_back(op_set_finishing());
    out.push_back(op_set_design_points());
    out.push_back(op_set_needle_origin());
}

} // namespace openstitch::project_ops::detail
