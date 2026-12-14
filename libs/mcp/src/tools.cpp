// SPDX-License-Identifier: Apache-2.0
#include "tools.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <exception>
#include <format>
#include <fstream>
#include <map>
#include <set>
#include <string_view>

#include "guide.hpp"
#include "openstitch/ai_segmentation/backend_registry.hpp"
#include "openstitch/core/atomic_file.hpp"
#include "openstitch/project_io/machine_file.hpp"
#include "openstitch/project_ops/analysis.hpp"
#include "openstitch/project_ops/auto_satin_service.hpp"
#include "openstitch/project_ops/errors.hpp"
#include "openstitch/project_ops/factory.hpp"
#include "openstitch/project_ops/inspect.hpp"
#include "openstitch/project_ops/operations.hpp"
#include "openstitch/project_ops/project_file.hpp"
#include "openstitch/project_ops/quality.hpp"
#include "openstitch/project_ops/render.hpp"
#include "openstitch/project_ops/report.hpp"
#include "openstitch/project_ops/semantic.hpp"
#include "openstitch/stitch/sequence.hpp"
#include "openstitch/stitch_generation/overrides.hpp"

namespace openstitch::mcp {

namespace po = openstitch::project_ops;
namespace fs = std::filesystem;

namespace {

constexpr const char* kNoProject = "E_NO_PROJECT";
constexpr const char* kUnsaved = "E_UNSAVED_CHANGES";

// Erreur d'usage levée par les assistants d'arguments ; convertie en résultat d'outil.
struct UsageError {
    std::string message;
    std::string hint;
    std::string code{po::code::kUsage};
};

ToolResult text_result(std::string text, bool is_error = false) {
    return ToolResult{{json{{"type", "text"}, {"text", std::move(text)}}}, is_error};
}

ToolResult error_result(const std::string& tool, const std::string& code,
                        const std::string& message, const std::string& hint = {}) {
    return text_result(po::error_json(tool, code, message, hint), true);
}

ToolResult engine_error(const std::string& tool, const std::string& code, const Error& error) {
    return error_result(tool, code, error.message);
}

std::string req_string(const json& a, const char* key) {
    if (!a.contains(key) || !a.at(key).is_string() || a.at(key).get<std::string>().empty()) {
        throw UsageError{std::format("argument « {} » obligatoire (chaîne non vide)", key),
                         "voir inputSchema de l'outil"};
    }
    return a.at(key).get<std::string>();
}

std::string opt_string(const json& a, const char* key, std::string fallback = {}) {
    return a.contains(key) && !a.at(key).is_null() ? a.at(key).get<std::string>() : fallback;
}

bool opt_bool(const json& a, const char* key, bool fallback) {
    return a.contains(key) && !a.at(key).is_null() ? a.at(key).get<bool>() : fallback;
}

double opt_double(const json& a, const char* key, double fallback) {
    return a.contains(key) && !a.at(key).is_null() ? a.at(key).get<double>() : fallback;
}

// Les chaînes JSON sont en UTF-8 ; `fs::path(std::string)` les lirait en page de code ANSI sous
// Windows (chemins accentués illisibles). On passe donc par `char8_t` dans les deux sens.
fs::path to_path(const std::string& utf8) {
    return fs::path(std::u8string(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size()));
}

std::string path_text(const fs::path& path) {
    const auto text = path.generic_u8string();
    return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}

// Identifiant d'objet : entier >= 1 (un flottant, un négatif ou 0 sont des erreurs d'usage).
ObjectId object_arg(const json& a, const char* key) {
    const auto& v = a.at(key);
    if (!v.is_number_unsigned() || v.get<std::uint64_t>() == 0) {
        throw UsageError{std::format("« {} » : identifiant entier >= 1 attendu", key),
                         "listez les identifiants avec project_inspect"};
    }
    return ObjectId{v.get<std::uint64_t>()};
}

document::Project& need_project(Session& s) {
    if (!s.project) {
        throw UsageError{"aucun projet ouvert dans la session",
                         "appelez d'abord project_open, project_new ou project_digitize",
                         kNoProject};
    }
    return *s.project;
}

std::string base64(const std::vector<std::uint8_t>& bytes) {
    static constexpr std::string_view kAlphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < bytes.size(); i += 3) {
        const std::uint32_t b0 = bytes[i];
        const std::uint32_t b1 = i + 1 < bytes.size() ? bytes[i + 1] : 0;
        const std::uint32_t b2 = i + 2 < bytes.size() ? bytes[i + 2] : 0;
        const std::uint32_t v = (b0 << 16) | (b1 << 8) | b2;
        out += kAlphabet[(v >> 18) & 63];
        out += kAlphabet[(v >> 12) & 63];
        out += i + 1 < bytes.size() ? kAlphabet[(v >> 6) & 63] : '=';
        out += i + 2 < bytes.size() ? kAlphabet[v & 63] : '=';
    }
    return out;
}

// État de la session + inspection compacte (sans les points) : réponse commune aux outils qui
// ouvrent ou créent un projet.
ToolResult session_state(Session& s, const std::string& tool, json extra = json::object()) {
    po::InspectOptions options;
    options.with_stitches = false;
    const auto inspected = po::inspect_project_json(need_project(s), options);
    if (!inspected) {
        return engine_error(tool, po::code::kInternal, inspected.error());
    }
    json out{{"schema", "openstitch.mcp-session/1"},
             {"ok", true},
             {"path", path_text(s.path)},
             {"dirty", s.dirty},
             {"project", json::parse(*inspected)}};
    for (auto& [k, v] : extra.items()) {
        out[k] = v;
    }
    return text_result(out.dump(2));
}

// Cadre ajusté au motif : l'origine est au centre du cadre, donc la demi-largeur couvre
// l'abscisse la plus éloignée ; `margin_mm` est la marge de sécurité du cadre, auquel s'ajoute
// 1 mm de jeu. Passe par l'opération `set_canvas` (donc par une `ICommand`).
json fit_canvas(document::Project& project, double margin_mm) {
    if (!(margin_mm >= 0.0) || margin_mm > 100.0) {
        throw UsageError{"« margin_mm » doit être dans [0, 100]", ""};
    }
    const auto seq = stitch_generation::effective_sequence(project);
    if (!seq) {
        throw UsageError{seq.error().message, "", po::code::kRefused};
    }
    const auto stats = stitch::compute_stats(*seq);
    if (stats.stitches == 0) {
        throw UsageError{"aucun point : rien à cadrer", "ajoutez des objets avant de cadrer",
                         po::code::kNothingToDo};
    }
    const auto& b = stats.bounds;
    const double half_w = std::max(std::abs(b.min.x.value), std::abs(b.max.x.value)) / 1000.0;
    const double half_h = std::max(std::abs(b.min.y.value), std::abs(b.max.y.value)) / 1000.0;
    const auto round_up = [](double v) { return std::ceil(v * 10.0) / 10.0; };
    const double width = round_up(2.0 * (half_w + margin_mm + 1.0));
    const double height = round_up(2.0 * (half_h + margin_mm + 1.0));
    const json op{
        {"op", "set_canvas"}, {"width_mm", width}, {"height_mm", height}, {"margin_mm", margin_mm}};
    const auto report = po::apply_operation(project, op.dump());
    if (!report.ok) {
        throw UsageError{report.outcomes.empty() ? report.error_message
                                                 : report.outcomes[0].message,
                         "", po::code::kRefused};
    }
    return json{{"width_mm", width}, {"height_mm", height}, {"margin_mm", margin_mm}};
}

// Vue compacte de `project_inspect` : l'inspection complète pèse ~100 Ko pour un projet de
// 100 objets (contours, paramètres, régions), trop pour le contexte d'un agent. On garde le
// cadre, la séquence, les comptes et les objets groupés par type puis couleur (identifiants).
json summarize_inspection(const json& full) {
    json out = json::object();
    for (const char* key :
         {"schema", "canvas", "resolution", "image", "sequence", "counts", "warnings"}) {
        if (full.contains(key)) {
            out[key] = full.at(key);
        }
    }
    json groups = json::object();
    std::size_t objects = 0;
    for (const auto& o : full.value("embroidery_objects", json::array())) {
        groups[o.value("type", "?")][o.value("color", "?")].push_back(o.at("id"));
        ++objects;
    }
    out["embroidery_objects"] = objects;
    out["groups"] = groups;
    out["detail"] = "summary";
    out["hint"] = "detail=full : inspection complète (volumineuse) ; object=ID : un seul objet ; "
                  "project_select : filtrer par couleur, type, aire, zone";
    return out;
}

void check_discard(const Session& s, const json& a) {
    if (s.project && s.dirty && !opt_bool(a, "discard_changes", false)) {
        throw UsageError{"projet non enregistre : abandon des modifications refuse",
                         "appelez project_save ou passez discard_changes=true pour confirmer",
                         kUnsaved};
    }
}

ToolResult tool_status(Session& s, const json&) {
    json names = json::array();
    for (const auto& entry : s.checkpoints) {
        names.push_back(entry.first);
    }
    json state{{"schema", "openstitch.mcp-status/1"},
               {"has_project", s.project.has_value()},
               {"dirty", s.dirty},
               {"path", path_text(s.path)},
               {"checkpoints", names}};
    if (s.project) {
        state["embroidery_objects"] = s.project->embroidery_objects.size();
        state["vector_objects"] = s.project->vector_objects.size();
    }
    return text_result(state.dump(2));
}

ToolResult tool_close(Session& s, const json& a) {
    check_discard(s, a);
    s.project.reset();
    s.info.reset();
    s.path.clear();
    s.dirty = false;
    s.checkpoints.clear();
    return tool_status(s, json::object());
}

// ---- Outils ------------------------------------------------------------------------------

ToolResult tool_operations(Session&, const json&) {
    return text_result(po::operations_catalog_json());
}

ToolResult tool_new(Session& s, const json& a) {
    check_discard(s, a);
    po::NewProjectOptions options;
    options.width_mm = opt_double(a, "width_mm", options.width_mm);
    options.height_mm = opt_double(a, "height_mm", options.height_mm);
    options.margin_mm = opt_double(a, "margin_mm", options.margin_mm);
    options.trim_threshold_mm = opt_double(a, "trim_threshold_mm", options.trim_threshold_mm);
    options.lock = opt_string(a, "lock", options.lock);
    auto created = po::create_empty_project(options);
    if (!created) {
        return error_result("project_new", po::code::kUsage, created.error().message,
                            "lock : none|backforth|triangle|zigzag ; dimensions > 0");
    }
    const fs::path path = to_path(opt_string(a, "path"));
    if (!path.empty()) {
        if (auto w =
                po::write_project(path, *created, nullptr, {}, opt_bool(a, "no_clobber", false));
            !w) {
            return engine_error("project_new", po::code::kIo, w.error());
        }
    }
    s.project = std::move(*created);
    s.checkpoints.clear();
    s.info.reset();
    s.path = path;
    s.dirty = path.empty();
    return session_state(s, "project_new");
}

ToolResult tool_open(Session& s, const json& a) {
    check_discard(s, a);
    const fs::path path = to_path(req_string(a, "path"));
    auto opened = po::open_project(path);
    if (!opened) {
        return engine_error("project_open", po::code::kInvalidProject, opened.error());
    }
    s.project = std::move(opened->project);
    s.checkpoints.clear();
    s.info = opened->info;
    s.path = path;
    s.dirty = false;
    return session_state(s, "project_open");
}

// Réglages de numérisation acceptés dans `settings` (mêmes noms et défauts que les options de
// `openstitch-cli project digitize`, `-` remplacé par `_`).
void read_settings(const json& j, po::DigitizeSettings& s) {
    if (!j.is_object()) {
        throw UsageError{"« settings » doit être un objet", ""};
    }
    const auto positive = [](const char* key, double v) {
        if (!(v > 0.0)) {
            throw UsageError{std::format("« {} » doit être > 0", key), ""};
        }
        return v;
    };
    const auto non_negative = [](const char* key, double v) {
        if (v < 0.0) {
            throw UsageError{std::format("« {} » doit être >= 0", key), ""};
        }
        return v;
    };
    const auto member = [](const char* key, const std::string& v,
                           std::initializer_list<const char*> allowed) {
        for (const char* ok : allowed) {
            if (v == ok) {
                return v;
            }
        }
        std::string list;
        for (const char* ok : allowed) {
            list += (list.empty() ? "" : "|") + std::string(ok);
        }
        throw UsageError{std::format("« {} » : valeur « {} » inconnue", key, v),
                         "valeurs : " + list};
    };
    static constexpr std::string_view kKeys =
        "dpi, max_colors, keep_colors, min_region_px, smoothing_px, skip_background, "
        "min_feature_mm, "
        "min_region_mm2, mode, detail, technique, curve_tolerance_mm, satin_bands, satin_compare, "
        "satin_min_coverage, satin_compact_max_mm, satin_compare_max_stitch_mm, "
        "single_path, "
        "coherent_lines, pre, dark_lines, dark_lines_width_mm, dark_lines_lightness, "
        "island_cleanup_mm2, fill_inset_mm, fill_overlap_mm, solid_block, rings_satin, flow_fill, "
        "trim_threshold_mm, lock";
    for (const auto& [key, v] : j.items()) {
        if (key == "dpi") {
            s.dpi = positive("dpi", v.get<double>());
        } else if (key == "max_colors") {
            s.max_colors = v.get<int>();
            if (s.max_colors < 2 || s.max_colors > 64) {
                throw UsageError{"« max_colors » doit être dans [2, 64]", ""};
            }
        } else if (key == "keep_colors") {
            // SEG-PALETTE-01 : mêmes couleurs épinglées que `--keep-color`.
            for (const auto& item : v) {
                const auto rgb = segmentation::parse_hex_color(item.get<std::string>());
                if (!rgb) {
                    throw UsageError{"« keep_colors » : couleur « #RRGGBB » attendue", ""};
                }
                (void)segmentation::add_pick(s.keep_colors, *rgb, 64,
                                             segmentation::PickDecision::KeepSeparate);
            }
        } else if (key == "min_region_px") {
            s.min_region_px = static_cast<int>(positive("min_region_px", v.get<double>()));
        } else if (key == "smoothing_px") {
            s.smoothing_px = static_cast<int>(non_negative("smoothing_px", v.get<double>()));
        } else if (key == "skip_background") {
            const auto b =
                member("skip_background", v.get<std::string>(), {"auto", "yes", "no", "outer"});
            s.skip_background = b == "auto" ? -1 : b == "yes" ? 1 : b == "outer" ? 2 : 0;
        } else if (key == "min_feature_mm") {
            s.min_feature_mm = non_negative("min_feature_mm", v.get<double>());
        } else if (key == "min_region_mm2") {
            s.min_region_mm2 = non_negative("min_region_mm2", v.get<double>());
        } else if (key == "mode") {
            s.mode = member("mode", v.get<std::string>(), {"shapes", "contours", "stipple"});
        } else if (key == "detail") {
            s.detail = non_negative("detail", v.get<double>());
        } else if (key == "technique") {
            s.technique =
                member("technique", v.get<std::string>(), {"auto", "running", "legacy-satin"});
        } else if (key == "curve_tolerance_mm") {
            s.curve_tolerance_mm = non_negative("curve_tolerance_mm", v.get<double>());
        } else if (key == "satin_bands") {
            s.satin_bands = v.get<bool>();
        } else if (key == "satin_compare") {
            s.satin_compare = v.get<bool>();
        } else if (key == "satin_min_coverage") {
            s.satin_min_coverage = non_negative("satin_min_coverage", v.get<double>());
        } else if (key == "satin_compact_max_mm") {
            s.satin_compact_max_mm = non_negative("satin_compact_max_mm", v.get<double>());
        } else if (key == "satin_compare_max_stitch_mm") {
            s.satin_compare_max_stitch_mm =
                non_negative("satin_compare_max_stitch_mm", v.get<double>());
        } else if (key == "single_path") {
            s.single_path = v.get<bool>();
        } else if (key == "coherent_lines") {
            s.coherent_lines = v.get<bool>();
        } else if (key == "pre") {
            s.pre = v.get<std::string>();
            if (auto ok = po::validate_pre_spec(s.pre); !ok) {
                throw UsageError{ok.error().message, "ex. « median:1+flatten:2 »"};
            }
        } else if (key == "dark_lines") {
            s.dark_lines = v.get<bool>();
        } else if (key == "dark_lines_width_mm") {
            s.dark_lines_width_mm = positive("dark_lines_width_mm", v.get<double>());
        } else if (key == "dark_lines_lightness") {
            s.dark_lines_lightness = non_negative("dark_lines_lightness", v.get<double>());
        } else if (key == "island_cleanup_mm2") {
            s.island_cleanup_mm2 = non_negative("island_cleanup_mm2", v.get<double>());
        } else if (key == "fill_inset_mm") {
            s.fill_inset_mm = non_negative("fill_inset_mm", v.get<double>());
        } else if (key == "fill_overlap_mm") {
            s.fill_overlap_mm = non_negative("fill_overlap_mm", v.get<double>());
        } else if (key == "solid_block") {
            s.solid_block = v.get<bool>();
        } else if (key == "rings_satin") {
            s.rings_satin = v.get<bool>();
        } else if (key == "flow_fill") {
            s.flow_fill = v.get<bool>();
        } else if (key == "trim_threshold_mm") {
            s.trim_threshold_mm = positive("trim_threshold_mm", v.get<double>());
        } else if (key == "lock") {
            s.lock =
                member("lock", v.get<std::string>(), {"none", "backforth", "triangle", "zigzag"});
        } else {
            throw UsageError{std::format("réglage inconnu « {} »", key),
                             "réglages valides : " + std::string(kKeys)};
        }
    }
}

// Levée par le rappel d'état de la numérisation quand l'appel est annulé (HP-PERF-020) : elle
// traverse le moteur, dont le projet est local à l'outil, donc la session reste intacte.
struct CancelledSignal {};

ToolResult tool_digitize(Session& s, const json& a) {
    check_discard(s, a);
    const std::string image = req_string(a, "image");
    po::DigitizeSettings settings;
    if (a.contains("settings")) {
        read_settings(a.at("settings"), settings);
    }
    const std::string out = opt_string(a, "out");
    const fs::path out_path = to_path(out);
    const bool no_clobber = opt_bool(a, "no_clobber", false);
    const bool fit = opt_bool(a, "fit_canvas", true);
    const double margin_mm = opt_double(a, "margin_mm", 3.0);
    if (!(margin_mm >= 0.0) || margin_mm > 100.0) { // avant la numérisation, qui peut être longue
        throw UsageError{"« margin_mm » doit être dans [0, 100]", ""};
    }
    if (!out.empty()) {
        const fs::path parent = out_path.parent_path();
        if (!parent.empty() && !fs::is_directory(parent)) {
            return error_result("project_digitize", po::code::kIo,
                                std::format("dossier de sortie absent : {}", path_text(parent)),
                                "créez le dossier avant la numérisation");
        }
        if (no_clobber && fs::exists(out_path)) {
            return error_result("project_digitize", po::code::kIo,
                                std::format("« {} » existe déjà (no_clobber)", out));
        }
    }
    auto created = po::create_empty_project({});
    if (!created) {
        return engine_error("project_digitize", po::code::kInternal, created.error());
    }
    document::Project project = std::move(*created);
    const auto status = [&s](std::string_view line) {
        if (s.on_status) {
            s.on_status(line);
        }
        if (s.task.cancelled()) {
            throw CancelledSignal{};
        }
    };
    const auto cancelled_result = [] {
        return error_result("project_digitize", "E_CANCELLED", "numérisation annulée",
                            "aucun changement : le projet de la session est intact");
    };
    if (s.task.cancelled()) {
        return cancelled_result();
    }
    Result<po::DigitizeReport> report = std::unexpected(Error{});
    try {
        report = po::digitize_image_into(project, to_path(image), settings, status);
    } catch (const CancelledSignal&) {
        return cancelled_result();
    }
    if (s.task.cancelled()) {
        return cancelled_result();
    }
    if (!report) {
        return engine_error("project_digitize", po::code::kRefused, report.error());
    }
    if (report->embroidery_objects == 0) {
        return error_result(
            "project_digitize", po::code::kNothingToDo,
            std::format("aucun objet de broderie généré ({} région(s) segmentée(s))",
                        report->regions),
            "essayez min_region_px plus petit, max_colors plus grand, ou skip_background « no » "
            "si le fond a été ignoré");
    }
    const auto seq = stitch_generation::effective_sequence(project);
    if (!seq) {
        return engine_error("project_digitize", po::code::kRefused, seq.error());
    }
    if (stitch::compute_stats(*seq).stitches == 0) {
        return error_result("project_digitize", po::code::kNothingToDo, "aucun point généré",
                            "modifiez min_region_px ou max_colors");
    }
    json canvas_fit;
    if (fit) { // avant l'écriture : le .osp porte directement le bon cadre
        canvas_fit = fit_canvas(project, margin_mm);
    }
    if (!out.empty()) {
        if (auto w = po::write_project(out_path, project, nullptr, {}, no_clobber); !w) {
            return engine_error("project_digitize", po::code::kIo, w.error());
        }
    }
    const auto doc = po::digitize_report_json(project, *report, settings, image, out);
    if (!doc) {
        return engine_error("project_digitize", po::code::kInternal, doc.error());
    }
    json result = json::parse(*doc);
    json notes = json::array();
    if (fit) {
        result["canvas_fit"] = canvas_fit;
    } else {
        notes.push_back(
            "fit_canvas=false : le cadre reste à 100 x 100 mm ; si le motif est plus "
            "grand, project_check signalera des points hors cadre (project_fit_canvas)");
    }
    if (settings.rings_satin && !settings.dark_lines) {
        notes.push_back("rings_satin n'agit qu'avec dark_lines=true (anneaux SOMBRES reconnus sur "
                        "le masque des pixels sombres)");
    } else if (settings.rings_satin && report->rings_satin == 0) {
        notes.push_back("rings_satin n'a produit aucun anneau : il ne couvre que les anneaux "
                        "sombres ; pour des formes claires allongées, utilisez project_select "
                        "puis project_apply auto_satin");
    }
    if (!notes.empty()) {
        result["notes"] = notes;
    }
    s.project = std::move(project);
    s.checkpoints.clear();
    s.info.reset();
    s.path = out_path;
    s.dirty = out.empty();
    return text_result(result.dump(2));
}

ToolResult tool_inspect(Session& s, const json& a) {
    const auto& project = need_project(s);
    po::InspectOptions options;
    options.with_stitches = opt_bool(a, "stitches", false);
    options.with_geometry = opt_bool(a, "geometry", false);
    if (a.contains("object") && !a.at("object").is_null()) {
        const ObjectId id = object_arg(a, "object");
        const auto doc = po::inspect_object_json(project, id, options);
        if (!doc) {
            return error_result("project_inspect", po::code::kUnknownObject, doc.error().message,
                                "listez les identifiants avec project_inspect sans « object »");
        }
        return text_result(*doc);
    }
    const std::string detail = opt_string(a, "detail", "summary");
    if (detail != "summary" && detail != "full") {
        throw UsageError{"« detail » : summary|full", ""};
    }
    if (detail == "summary") {
        options.with_stitches = true; // dimensions et nombre de points du résumé
        options.full_params = false;
    }
    const auto doc = po::inspect_project_json(project, options);
    if (!doc) {
        return engine_error("project_inspect", po::code::kInternal, doc.error());
    }
    if (detail == "full") {
        return text_result(*doc);
    }
    return text_result(summarize_inspection(json::parse(*doc)).dump(2));
}

ToolResult tool_select(Session& s, const json& a) {
    const auto& project = need_project(s);
    if (!a.contains("where") || !a.at("where").is_array()) {
        throw UsageError{"argument « where » obligatoire (tableau de critères)",
                         "ex. [\"color=#E8DBB0\", \"type=tatami\", \"area_gt=20\"]"};
    }
    const auto ids = po::select_objects(project, a.at("where").get<std::vector<std::string>>());
    if (!ids) {
        return error_result("project_select", po::code::kUsage, ids.error().message,
                            "critères : id, color, type, visible, locked, name, area_gt, area_lt, "
                            "within=x0,y0,x1,y1 (mm)");
    }
    json list = json::array();
    for (const auto id : *ids) {
        list.push_back(id.value);
    }
    return text_result(
        json{{"schema", po::kSelectionSchema}, {"count", list.size()}, {"ids", list}}.dump());
}

ToolResult tool_guide(Session&, const json& a) {
    const std::string topic = opt_string(a, "topic");
    if (topic.empty()) {
        return text_result(guide_index_text());
    }
    const GuideTopic* found = find_topic(topic);
    if (found == nullptr) {
        std::string names;
        for (const auto& t : guide_topics()) {
            names += (names.empty() ? "" : ", ") + t.name;
        }
        return error_result("digitize_guide", po::code::kUsage,
                            std::format("sujet inconnu : {}", topic), "sujets : " + names);
    }
    return text_result(found->text);
}

// Palette réellement cousue, dans l'ordre de couture (équivalent de `osp_palette.py --report`
// du skill) : un « bloc » commence à chaque changement de couleur entre deux objets visibles
// consécutifs. À consulter AVANT de juger un rendu.
ToolResult tool_palette(Session& s, const json&) {
    po::InspectOptions options;
    options.with_stitches = false;
    const auto inspected = po::inspect_project_json(need_project(s), options);
    if (!inspected) {
        return engine_error("project_palette", po::code::kInternal, inspected.error());
    }
    const json full = json::parse(*inspected);
    std::map<std::uint64_t, double> area;
    for (const auto& v : full.value("vector_objects", json::array())) {
        area[v.at("id").get<std::uint64_t>()] = v.value("area_mm2", 0.0);
    }
    std::vector<const json*> visible;
    // Références dans `full` (pas dans une copie temporaire : les pointeurs survivent à la boucle).
    if (full.contains("embroidery_objects") && full.at("embroidery_objects").is_array()) {
        for (const auto& e : full.at("embroidery_objects")) {
            if (e.value("visible", true)) {
                visible.push_back(&e);
            }
        }
    }
    std::stable_sort(visible.begin(), visible.end(), [](const json* x, const json* y) {
        return x->value("order", 0) < y->value("order", 0);
    });
    json blocks = json::array();
    std::map<std::string, std::pair<std::size_t, double>> per_color; // objets, aire
    std::string last;
    for (const json* e : visible) {
        const std::string color = e->value("color", "?");
        if (blocks.empty() || last != color) {
            blocks.push_back(color);
            last = color;
        }
        auto& [count, sum] = per_color[color];
        ++count;
        sum += area[e->value("source_vector", std::uint64_t{0})];
    }
    std::map<std::string, double> pixels;
    double total_pixels = 0.0;
    // Sans image source, `segmentation` n'est pas un objet : pas de parts, seulement les comptes.
    if (full.contains("segmentation") && full.at("segmentation").is_object() &&
        full.at("segmentation").contains("regions")) {
        for (const auto& r : full.at("segmentation").at("regions")) {
            pixels[r.value("color", "?")] += r.value("pixels", 0.0);
            total_pixels += r.value("pixels", 0.0);
        }
    }
    for (const auto& [color, ignored] : pixels) {
        per_color.try_emplace(color, std::pair<std::size_t, double>{0, 0.0});
    }
    json colors = json::array();
    for (const auto& [color, entry] : per_color) {
        colors.push_back(json{
            {"color", color},
            {"objects", entry.first},
            {"area_mm2", std::round(entry.second)},
            {"segmentation_pct",
             total_pixels > 0.0 ? std::round(1000.0 * pixels[color] / total_pixels) / 10.0 : 0.0}});
    }
    std::sort(colors.begin(), colors.end(), [](const json& x, const json& y) {
        return x.at("segmentation_pct").get<double>() > y.at("segmentation_pct").get<double>();
    });
    return text_result(json{{"schema", "openstitch.mcp-palette/1"},
                            {"block_count", blocks.size()},
                            {"blocks_in_sewing_order", blocks},
                            {"colors", colors},
                            {"hint", "une couleur à 0 objet mais présente dans la segmentation "
                                     "n'est pas cousue : fond ignoré, ou région fusionnée"}}
                           .dump(2));
}

ToolResult tool_fit_canvas(Session& s, const json& a) {
    auto& project = need_project(s);
    const json canvas = fit_canvas(project, opt_double(a, "margin_mm", 3.0));
    s.dirty = true;
    return text_result(json{{"ok", true}, {"canvas", canvas}}.dump());
}

ToolResult tool_apply(Session& s, const json& a) {
    auto& project = need_project(s);
    if (!a.contains("operations") || !a.at("operations").is_array()) {
        throw UsageError{"argument « operations » obligatoire (tableau)",
                         "chaque élément : {\"op\":\"...\", ...} ; catalogue : project_operations"};
    }
    po::BatchOptions options;
    options.dry_run = opt_bool(a, "dry_run", false);
    const auto make_batch = [](const json& ops) {
        return json{{"schema", po::kBatchSchema}, {"operations", ops}}.dump();
    };
    if (!opt_bool(a, "skip_refused", false)) {
        const auto report = po::apply_batch(project, make_batch(a.at("operations")), options);
        if (report.applied) {
            s.dirty = true;
        }
        return text_result(report.to_json(), !report.ok);
    }

    // skip_refused : le moteur s'arrête à la première opération refusée (tout ou rien). On
    // simule, on écarte l'opération fautive, on recommence, puis on applique le reste d'un coup.
    // Les écartées sont listées avec leur code, message et hint (rien n'est perdu en silence).
    if (a.at("operations").size() > 500) {
        throw UsageError{"skip_refused : 500 opérations au plus par appel",
                         "découpez le lot (chaque refus coûte une simulation complète)"};
    }
    json kept = a.at("operations");
    std::vector<std::size_t> origin(kept.size());
    for (std::size_t i = 0; i < origin.size(); ++i) {
        origin[i] = i;
    }
    json skipped = json::array();
    po::BatchOptions dry;
    dry.dry_run = true;
    while (!kept.empty()) {
        const auto probe = po::apply_batch(project, make_batch(kept), dry);
        if (probe.ok) {
            break;
        }
        const auto bad = std::find_if(probe.outcomes.begin(), probe.outcomes.end(),
                                      [](const po::OperationOutcome& o) { return !o.ok; });
        if (bad == probe.outcomes.end()) { // erreur globale (schéma…) : rien à écarter
            return text_result(probe.to_json(), true);
        }
        skipped.push_back(json{{"index", origin[bad->index]},
                               {"op", bad->op},
                               {"code", bad->code},
                               {"message", bad->message},
                               {"hint", bad->hint}});
        kept.erase(kept.begin() + static_cast<std::ptrdiff_t>(bad->index));
        origin.erase(origin.begin() + static_cast<std::ptrdiff_t>(bad->index));
    }
    json out = json{{"ok", !kept.empty()}, {"applied", false}, {"dry_run", options.dry_run}};
    if (!kept.empty()) {
        const auto report = po::apply_batch(project, make_batch(kept), options);
        out = json::parse(report.to_json());
        if (report.applied) {
            s.dirty = true;
        }
    }
    out["skipped"] = skipped;
    out["requested"] = a.at("operations").size();
    return text_result(out.dump(2), !out.value("ok", false));
}

ToolResult tool_check(Session& s, const json& a) {
    const auto& project = need_project(s);
    po::QualityOptions options;
    if (a.contains("object") && !a.at("object").is_null()) {
        options.only_object = object_arg(a, "object");
        if (project.findEmbroidery(options.only_object) == nullptr) {
            return error_result(
                "project_check", po::code::kUnknownObject,
                std::format("objet de broderie {} introuvable", options.only_object.value),
                "listez les identifiants avec project_inspect");
        }
    }
    const auto report = po::build_quality_report(project, options);
    if (!report) {
        return engine_error("project_check", po::code::kRefused, report.error());
    }
    return text_result(report->json);
}

ToolResult tool_render(Session& s, const json& a) {
    const auto& project = need_project(s);
    po::RenderOptions options;
    options.px_per_mm = opt_double(a, "px_per_mm", 3.0);
    if (!(options.px_per_mm > 0.0) || options.px_per_mm > 50.0) {
        throw UsageError{"« px_per_mm » doit être dans ]0, 50]", ""};
    }
    options.max_pixels = 1'500'000; // PNG ~1,5 Mo : raisonnable pour un contexte d'agent
    if (a.contains("crop") && !a.at("crop").is_null()) {
        const auto& c = a.at("crop");
        if (!c.is_array() || c.size() != 4) {
            throw UsageError{"« crop » : tableau de 4 nombres [x0,y0,x1,y1] dans [0,1]", ""};
        }
        for (std::size_t i = 0; i < 4; ++i) {
            options.crop[i] = c.at(i).get<double>();
        }
        const auto& k = options.crop;
        if (!(k[0] >= 0.0 && k[1] >= 0.0 && k[2] <= 1.0 && k[3] <= 1.0 && k[0] < k[2] &&
              k[1] < k[3])) {
            throw UsageError{"« crop » : 0 <= x0 < x1 <= 1 et 0 <= y0 < y1 <= 1", ""};
        }
    }
    if (a.contains("fabric") && !a.at("fabric").is_null()) {
        const auto rgb = po::rgb_from_hex(a.at("fabric").get<std::string>());
        if (!rgb) {
            throw UsageError{"« fabric » : couleur « #RRGGBB » attendue", ""};
        }
        options.fabric_rgb = *rgb;
    }
    const auto png = po::render_realistic_png(project, options);
    if (!png) {
        return engine_error("project_render", po::code::kRefused, png.error());
    }
    const json meta{{"width_px", png->width},
                    {"height_px", png->height},
                    {"px_per_mm", png->px_per_mm},
                    {"crop", options.crop}};
    ToolResult result;
    result.content.push_back(
        json{{"type", "image"}, {"data", base64(png->png)}, {"mimeType", "image/png"}});
    result.content.push_back(json{{"type", "text"}, {"text", meta.dump()}});
    return result;
}

ToolResult tool_save(Session& s, const json& a) {
    const auto& project = need_project(s);
    const fs::path target = a.contains("path") ? to_path(req_string(a, "path")) : s.path;
    if (target.empty()) {
        throw UsageError{"aucun chemin connu pour ce projet", "passez « path »"};
    }
    const bool same = !s.path.empty() && target.lexically_normal() == s.path.lexically_normal();
    if (auto w = po::write_project(target, project, same && s.info ? &*s.info : nullptr,
                                   same ? s.path : fs::path{}, opt_bool(a, "no_clobber", false));
        !w) {
        return engine_error("project_save", po::code::kIo, w.error());
    }
    s.path = target;
    s.info.reset();
    s.dirty = false;
    return text_result(json{{"ok", true}, {"path", path_text(target)}}.dump());
}

ToolResult tool_export(Session& s, const json& a) {
    const auto& project = need_project(s);
    const fs::path target = to_path(req_string(a, "path"));
    // Format : énumération fermée (DST, PES, JEF, EXP, SVG ; minuscules acceptées), refusée
    // sinon avec E_UNSUPPORTED_FORMAT par validate_args (HP-QA-020).
    std::string format = opt_string(a, "format", "dst");
    std::transform(format.begin(), format.end(), format.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (format == "svg") {
        po::QualitySvgOptions options;
        options.directions = false;
        options.findings = false;
        const auto svg = po::render_quality_svg(project, options);
        if (!svg) {
            return engine_error("project_export", po::code::kRefused, svg.error());
        }
        if (const auto w = write_file_atomic(target, std::string_view(*svg)); !w) {
            return engine_error("project_export", po::code::kIo, w.error());
        }
    } else if (auto w = project_io::export_machine_file(
                   project, format, target,
                   formats::MachineExportOptions{.start = project_io::project_start(project)});
               !w) {
        return engine_error("project_export", po::code::kIo, w.error());
    }
    return text_result(json{{"ok", true}, {"format", format}, {"path", path_text(target)}}.dump());
}

// ---- Comparaison et validation (mêmes JSON que `project diff` / `project validate`) ------

// Projet d'une des entrées : fichier `path` s'il est donné, sinon projet de la session.
const document::Project& project_or_file(Session& s, const json& a, const char* key,
                                         std::optional<po::OpenedProject>& holder) {
    if (a.contains(key) && !a.at(key).is_null()) {
        auto opened = po::open_project(to_path(req_string(a, key)));
        if (!opened) {
            throw UsageError{opened.error().message, "chemin d'un .osp lisible",
                             po::code::kInvalidProject};
        }
        holder = std::move(*opened);
        return holder->project;
    }
    return need_project(s);
}

ToolResult tool_diff(Session& s, const json& a) {
    std::optional<po::OpenedProject> holder_a;
    std::optional<po::OpenedProject> holder_b;
    const auto& pa = project_or_file(s, a, "a", holder_a);
    const auto& pb = project_or_file(s, a, "b", holder_b);
    const auto diff = po::diff_projects_json(pa, pb);
    if (!diff) {
        return engine_error("project_diff", po::code::kRefused, diff.error());
    }
    return text_result(*diff);
}

ToolResult tool_validate(Session& s, const json& a) {
    std::optional<po::OpenedProject> holder;
    const auto& project = project_or_file(s, a, "path", holder);
    const auto report = po::build_validation_report(project);
    if (!report) {
        return engine_error("project_validate", po::code::kRefused, report.error());
    }
    // Contrairement à la CLI (code 2), un projet invalide reste une réponse normale : le
    // verdict est dans « valid ».
    return text_result(report->json);
}

// ---- Sémantique ----------------------------------------------------------------------------

// Applique UNE opération au projet de la session par le dispatcher transactionnel (donc les
// mêmes refus et le même retour arrière que `project apply` de la CLI).
ToolResult run_session_op(Session& s, const json& op, bool dry_run) {
    auto& project = need_project(s);
    po::BatchOptions options;
    options.dry_run = dry_run;
    const auto report = po::apply_operation(project, op.dump(), options);
    if (report.applied) {
        s.dirty = true;
    }
    return text_result(report.to_json(), !report.ok);
}

ToolResult tool_semantic_validate(Session&, const json& a) {
    const std::string doc = po::validate_semantic_manifest(to_path(req_string(a, "manifest")),
                                                           opt_bool(a, "skip_files", false));
    return text_result(doc, !json::parse(doc).value("ok", false));
}

ToolResult tool_semantic_import(Session& s, const json& a) {
    json op{{"op", "semantic_import"}, {"manifest", req_string(a, "manifest")}};
    for (const char* key : {"auto_satin_strategy", "satin_fallback"}) {
        if (a.contains(key)) {
            op[key] = a.at(key);
        }
    }
    return run_session_op(s, op, opt_bool(a, "dry_run", false));
}

ToolResult tool_semantic_replace(Session& s, const json& a) {
    json op{{"op", "semantic_replace"},
            {"manifest", req_string(a, "manifest")},
            {"semantic_id", req_string(a, "semantic_id")}};
    for (const char* key : {"mask", "auto_satin_strategy", "satin_fallback"}) {
        if (a.contains(key)) {
            op[key] = a.at(key);
        }
    }
    return run_session_op(s, op, opt_bool(a, "dry_run", false));
}

ToolResult tool_semantic_map(Session& s, const json&) {
    return text_result(po::semantic_map_json(need_project(s)));
}

// ---- Backends IA --------------------------------------------------------------------------
// Lecture seule. Les backends viennent EXCLUSIVEMENT du fichier désigné par la variable
// OPENSTITCH_AI_BACKENDS (maîtrisé par l'utilisateur) : un agent ne peut ni choisir ni injecter
// la commande lancée. Chaque sonde lance le worker déclaré puis l'arrête.
ToolResult tool_ai_backends(Session&, const json& a) {
    namespace ai = openstitch::ai_segmentation;
    const std::string path = ai::backend_settings_env_path();
    ai::BackendSettings settings;
    if (!path.empty()) {
        auto loaded = ai::load_backend_settings(path);
        if (!loaded) {
            return error_result("ai_backends", po::code::kUsage, loaded.error().message,
                                loaded.error().detail);
        }
        settings = std::move(*loaded);
    }
    const auto kind = ai::prompt_kind_from_name(opt_string(a, "prompt", "automatic"));
    if (!kind) {
        return error_result("ai_backends", po::code::kUsage, "invite inconnue",
                            "automatic | box | point | text | exemplar");
    }
    if (const std::string prefer = opt_string(a, "prefer", ""); !prefer.empty()) {
        settings.preferred_id = prefer;
    }
    const auto statuses = ai::discover_backends(settings, ai::process_transport_factory());
    return text_result(ai::backends_report_json(
        statuses, ai::resolve_backend(statuses, settings.preferred_id, *kind)));
}

// ---- Diagnostics ---------------------------------------------------------------------------

// Résultat d'une analyse qui ne peut pas s'appliquer à ce projet : ce n'est ni un défaut du
// projet ni une erreur d'usage, donc `unsupported` (jamais une métrique inventée).
ToolResult unsupported(const char* tool, const std::string& reason) {
    return text_result(json{
        {"schema", "openstitch.mcp-status/1"},
        {"tool", tool},
        {"status", "unsupported"},
        {"reason", reason}}.dump(2));
}

constexpr const char* kNoImage =
    "aucune image source embarquée dans ce projet (créé par project_new ou importé) : la mesure "
    "se fait contre l'image source ; numérisez avec project_digitize pour l'obtenir";

void add_png(ToolResult& result, const std::vector<std::uint8_t>& png) {
    if (!png.empty()) {
        result.content.push_back(
            json{{"type", "image"}, {"data", base64(png)}, {"mimeType", "image/png"}});
    }
}

ToolResult tool_diagnose(Session& s, const json&) {
    const auto report = po::diagnose_project(need_project(s));
    if (!report) {
        return engine_error("project_diagnose", po::code::kRefused, report.error());
    }
    return text_result(report->json);
}

ToolResult tool_density(Session& s, const json& a) {
    po::DensityOptions options;
    options.cell_mm = opt_double(a, "cell_mm", options.cell_mm);
    options.heatmap = opt_bool(a, "heatmap", false);
    if (!(options.cell_mm >= 0.2 && options.cell_mm <= 10.0)) {
        throw UsageError{"« cell_mm » doit être dans [0.2, 10]", ""};
    }
    const auto report = po::measure_density(need_project(s), options);
    if (!report) {
        return engine_error("project_density", po::code::kRefused, report.error());
    }
    ToolResult result = text_result(report->json);
    add_png(result, report->heatmap_png);
    return result;
}

ToolResult tool_fidelity(Session& s, const json& a) {
    const auto& project = need_project(s);
    if (po::working_size(project) == std::pair<int, int>{0, 0}) {
        return unsupported("project_fidelity", kNoImage);
    }
    po::FidelityOptions options;
    options.error_map = opt_bool(a, "error_map", false);
    const auto report = po::measure_fidelity(project, options);
    if (!report) {
        return engine_error("project_fidelity", po::code::kRefused, report.error());
    }
    ToolResult result = text_result(report->json);
    add_png(result, report->error_map_png);
    return result;
}

ToolResult tool_fabric_risk(Session& s, const json& a) {
    po::FabricRiskOptions options;
    options.fabric = opt_string(a, "fabric", options.fabric);
    options.heatmap = opt_bool(a, "heatmap", false);
    if (options.fabric != "woven" && options.fabric != "jersey" && options.fabric != "felt") {
        throw UsageError{"« fabric » : woven | jersey | felt", ""};
    }
    const auto report = po::measure_fabric_risk(need_project(s), options);
    if (!report) {
        return engine_error("project_fabric_risk", po::code::kRefused, report.error());
    }
    ToolResult result = text_result(report->json);
    add_png(result, report->heatmap_png);
    return result;
}

ToolResult tool_locate(Session& s, const json& a) {
    po::LocateQuery query;
    query.x_mm = a.at("x_mm").get<double>();
    query.y_mm = a.at("y_mm").get<double>();
    query.radius_mm = opt_double(a, "radius_mm", query.radius_mm);
    if (!(query.radius_mm > 0.0 && query.radius_mm <= 50.0)) {
        throw UsageError{"« radius_mm » doit être dans ]0, 50]", ""};
    }
    const auto report = po::locate_objects(need_project(s), query);
    if (!report) {
        return engine_error("project_locate", po::code::kRefused, report.error());
    }
    return text_result(report->json);
}

const char* status_name(std::size_t errors, std::size_t warnings) {
    return errors > 0 ? "error" : warnings > 0 ? "warning" : "pass";
}

int status_rank(const std::string& status) {
    return status == "error" ? 3 : status == "warning" ? 2 : status == "pass" ? 1 : 0;
}

// Bilan en un appel : chaque analyse a un statut explicite (pass | warning | error | not_run |
// unsupported), les dimensions réelles, les coupes et les changements de fil, et les défauts
// localisés par objet. Les seuils de `fidelity` sont indicatifs (rien n'est fabriqué : ce sont
// les mesures du moteur, classées par seuil).
ToolResult tool_report(Session& s, const json& a) {
    const auto& project = need_project(s);
    std::set<std::string> wanted{"check", "diagnose", "density", "fidelity", "fabric_risk"};
    if (a.contains("only")) {
        wanted.clear();
        for (const auto& name : a.at("only")) {
            const std::string n = name.get<std::string>();
            if (n != "check" && n != "diagnose" && n != "density" && n != "fidelity" &&
                n != "fabric_risk") {
                throw UsageError{"« only » : check | diagnose | density | fidelity | fabric_risk",
                                 ""};
            }
            wanted.insert(n);
        }
    }
    constexpr double kRatioWarning = 0.02; // trous intérieurs / détail perdu : seuil indicatif
    json analyses = json::object();
    json by_object = json::object();
    json totals = json::object();
    std::string overall = "not_run";
    const auto record = [&](const std::string& name, const std::string& status, json summary) {
        analyses[name] = json{{"status", status}, {"summary", std::move(summary)}};
        if (status_rank(status) > status_rank(overall)) {
            overall = status;
        }
    };
    const auto skipped = [&](const std::string& name) {
        analyses[name] = json{{"status", "not_run"}, {"reason", "exclu par « only »"}};
    };
    const auto cannot = [&](const std::string& name, const std::string& reason) {
        analyses[name] = json{{"status", "unsupported"}, {"reason", reason}};
    };

    if (wanted.contains("check")) {
        const auto q = po::build_quality_report(project);
        if (q) {
            record("check", status_name(q->errors, q->warnings),
                   json{{"errors", q->errors}, {"warnings", q->warnings}});
        } else {
            cannot("check", q.error().message);
        }
    } else {
        skipped("check");
    }
    if (wanted.contains("diagnose")) {
        const auto d = po::diagnose_project(project);
        if (d) {
            record("diagnose", status_name(d->errors, d->warnings),
                   json{{"errors", d->errors},
                        {"warnings", d->warnings},
                        {"infos", d->infos},
                        {"connector_ratio", d->connector_ratio}});
            totals = json{{"width_mm", d->motif_width_mm},
                          {"height_mm", d->motif_height_mm},
                          {"stitches", d->stitches},
                          {"jumps", d->jumps},
                          {"trims", d->trims},
                          {"color_changes", d->color_changes},
                          {"thread_m", d->thread_m}};
            for (const auto& f : d->findings) {
                for (const auto id : f.objects) {
                    by_object[std::to_string(id)].push_back(
                        json{{"severity", f.severity}, {"code", f.code}, {"message", f.message}});
                }
            }
        } else {
            cannot("diagnose", d.error().message);
        }
    } else {
        skipped("diagnose");
    }
    if (wanted.contains("density")) {
        const auto d = po::measure_density(project);
        if (d) {
            record("density", d->hotspot_area_mm2 > 0.0 ? "warning" : "pass",
                   json{{"layers_max", d->layers_max},
                        {"layers_p99", d->layers_p99},
                        {"hotspot_area_mm2", d->hotspot_area_mm2}});
        } else {
            cannot("density", d.error().message);
        }
    } else {
        skipped("density");
    }
    if (wanted.contains("fidelity")) {
        if (po::working_size(project) == std::pair<int, int>{0, 0}) {
            cannot("fidelity", kNoImage);
        } else if (const auto f = po::measure_fidelity(project); f) {
            const bool warn =
                f->interior_hole_ratio > kRatioWarning || f->lost_detail_ratio > kRatioWarning;
            record("fidelity", warn ? "warning" : "pass",
                   json{{"interior_hole_ratio", f->interior_hole_ratio},
                        {"lost_detail_ratio", f->lost_detail_ratio},
                        {"missing_mm2", f->missing_mm2},
                        {"warning_threshold", kRatioWarning}});
        } else {
            cannot("fidelity", f.error().message);
        }
    } else {
        skipped("fidelity");
    }
    if (wanted.contains("fabric_risk")) {
        const auto r = po::measure_fabric_risk(project);
        if (r) {
            record("fabric_risk", r->hotspot_area_mm2 > 0.0 ? "warning" : "pass",
                   json{{"max_score", r->max_score},
                        {"p99_score", r->p99_score},
                        {"hotspot_area_mm2", r->hotspot_area_mm2},
                        {"note", "estimation heuristique non calibrée, pas un essai textile"}});
        } else {
            cannot("fabric_risk", r.error().message);
        }
    } else {
        skipped("fabric_risk");
    }
    return text_result(json{
        {"schema", "openstitch.mcp-report/1"},
        {"overall", overall},
        {"analyses", analyses},
        {"totals", totals},
        {"findings_by_object", by_object},
        {"note",
         "0 erreur ne prouve pas la brodabilité : essai textile "
         "nécessaire"}}.dump(2));
}

// ---- Points de contrôle, comparaison, benchmark des satins ----------------------------------

constexpr std::size_t kMaxCheckpoints = 12;

void check_name(const std::string& name) {
    const bool ok = !name.empty() && name.size() <= 40 &&
                    std::all_of(name.begin(), name.end(), [](unsigned char c) {
                        return std::isalnum(c) != 0 || c == '_' || c == '-' || c == '.';
                    });
    if (!ok || name == "current") {
        throw UsageError{"nom de variante invalide : « " + name + " »",
                         "1 à 40 caractères parmi lettres, chiffres, _ - . ; « current » est "
                         "réservé au projet de la session"};
    }
}

json checkpoint_list(const Session& s) {
    json list = json::array();
    for (const auto& [name, project] : s.checkpoints) {
        list.push_back(json{{"name", name},
                            {"embroidery_objects", project.embroidery_objects.size()},
                            {"vector_objects", project.vector_objects.size()}});
    }
    return list;
}

ToolResult tool_checkpoint(Session& s, const json& a) {
    const auto& project = need_project(s);
    const std::string name = req_string(a, "name");
    check_name(name);
    const bool exists = s.checkpoints.contains(name);
    if (exists && !opt_bool(a, "overwrite", false)) {
        return error_result("project_checkpoint", po::code::kIo,
                            "la variante « " + name + " » existe déjà",
                            "overwrite=true pour la remplacer, ou un autre nom");
    }
    if (!exists && s.checkpoints.size() >= kMaxCheckpoints) {
        return error_result("project_checkpoint", po::code::kOutOfRange,
                            "trop de variantes en mémoire (" + std::to_string(kMaxCheckpoints) +
                                " au plus)",
                            "exportez-en avec « path » ou restaurez puis écrasez-en une");
    }
    if (a.contains("path") && !a.at("path").is_null()) {
        const fs::path file = to_path(req_string(a, "path"));
        // Jamais d'écrasement implicite : un fichier existant est refusé.
        if (auto w = po::write_project(file, project, nullptr, {}, /*no_clobber=*/true); !w) {
            return engine_error("project_checkpoint", po::code::kIo, w.error());
        }
    }
    s.checkpoints[name] = project;
    return text_result(json{
        {"ok", true}, {"name", name}, {"replaced", exists}, {"checkpoints", checkpoint_list(s)}}
                           .dump(2));
}

ToolResult tool_restore(Session& s, const json& a) {
    const std::string name = req_string(a, "name");
    const auto it = s.checkpoints.find(name);
    if (it == s.checkpoints.end()) {
        return error_result("project_restore", po::code::kUnknownObject,
                            "variante inconnue : " + name, "variantes : project_checkpoints");
    }
    // Filet : l'état courant est gardé avant d'être remplacé (rien ne se perd en silence).
    if (s.project && name != "_avant_restauration") {
        s.checkpoints["_avant_restauration"] = *s.project;
    }
    s.project = it->second;
    s.dirty = true;
    return session_state(
        s, "project_restore",
        json{{"restored", name}, {"previous_state_saved_as", "_avant_restauration"}});
}

ToolResult tool_checkpoints(Session& s, const json&) {
    return text_result(
        json{{"schema", "openstitch.mcp-checkpoints/1"}, {"checkpoints", checkpoint_list(s)}}.dump(
            2));
}

const document::Project& variant(const Session& s, const std::string& name) {
    if (name == "current") {
        if (!s.project) {
            throw UsageError{"aucun projet ouvert dans la session", "", kNoProject};
        }
        return *s.project;
    }
    const auto it = s.checkpoints.find(name);
    if (it == s.checkpoints.end()) {
        throw UsageError{"variante inconnue : " + name,
                         "« current » ou un nom de project_checkpoints"};
    }
    return it->second;
}

json sequence_stats(const document::Project& project) {
    const auto seq = stitch_generation::effective_sequence(project);
    if (!seq) {
        return json{{"error", seq.error().message}};
    }
    const auto st = stitch::compute_stats(*seq);
    return json{{"stitches", st.stitches},
                {"jumps", st.jumps},
                {"trims", st.trims},
                {"color_changes", st.color_changes},
                {"thread_m", st.thread_length_um / 1.0e6},
                {"width_mm", (st.bounds.max.x.value - st.bounds.min.x.value) / 1000.0},
                {"height_mm", (st.bounds.max.y.value - st.bounds.min.y.value) / 1000.0}};
}

// Compare deux variantes (checkpoints ou « current ») : statistiques côte à côte, différences
// par objet (diff du moteur) et rendus réels à MÊME échelle et même zone.
ToolResult tool_compare(Session& s, const json& a) {
    const std::string name_a = opt_string(a, "a", "current");
    const std::string name_b = req_string(a, "b");
    const auto& pa = variant(s, name_a);
    const auto& pb = variant(s, name_b);
    const json stats_a = sequence_stats(pa);
    const json stats_b = sequence_stats(pb);
    json delta = json::object();
    for (const char* key :
         {"stitches", "jumps", "trims", "color_changes", "thread_m", "width_mm", "height_mm"}) {
        if (stats_a.contains(key) && stats_b.contains(key)) {
            delta[key] = stats_b.at(key).get<double>() - stats_a.at(key).get<double>();
        }
    }
    const auto diff = po::diff_projects_json(pa, pb);
    if (!diff) {
        return engine_error("project_compare", po::code::kRefused, diff.error());
    }
    ToolResult result;
    result.content.push_back(json{{"type", "text"},
                                  {"text", json{{"schema", "openstitch.mcp-compare/1"},
                                                {"a", {{"name", name_a}, {"stats", stats_a}}},
                                                {"b", {{"name", name_b}, {"stats", stats_b}}},
                                                {"delta_b_minus_a", delta},
                                                {"diff", json::parse(*diff)}}
                                               .dump(2)}});
    if (opt_bool(a, "render", true)) {
        po::RenderOptions options;
        options.px_per_mm = opt_double(a, "px_per_mm", 3.0);
        if (!(options.px_per_mm > 0.0) || options.px_per_mm > 50.0) {
            throw UsageError{"« px_per_mm » doit être dans ]0, 50]", ""};
        }
        options.max_pixels = 1'000'000;
        if (a.contains("crop") && a.at("crop").is_array() && a.at("crop").size() == 4) {
            for (std::size_t i = 0; i < 4; ++i) {
                options.crop[i] = a.at("crop").at(i).get<double>();
            }
        }
        json meta = json::array();
        for (const auto& [label, project] :
             {std::pair<const std::string&, const document::Project&>{name_a, pa},
              std::pair<const std::string&, const document::Project&>{name_b, pb}}) {
            const auto png = po::render_realistic_png(project, options);
            if (!png) {
                meta.push_back(json{{"variant", label}, {"error", png.error().message}});
                continue;
            }
            result.content.push_back(
                json{{"type", "image"}, {"data", base64(png->png)}, {"mimeType", "image/png"}});
            meta.push_back(json{{"variant", label},
                                {"width_px", png->width},
                                {"height_px", png->height},
                                {"px_per_mm", png->px_per_mm}});
        }
        result.content.push_back(json{{"type", "text"},
                                      {"text", json{{"images_in_order", meta},
                                                    {"note", "même échelle et même zone pour "
                                                             "les deux ; l'écart de taille "
                                                             "signale un cadre différent"}}
                                                   .dump()}});
    }
    return result;
}

std::size_t stitches_of(const stitch::StitchSequence& seq, ObjectId id) {
    return static_cast<std::size_t>(std::count_if(
        seq.commands.begin(), seq.commands.end(), [&](const stitch::StitchCommand& c) {
            return c.type == stitch::CommandType::Stitch && c.source == id;
        }));
}

// Essaie skeleton / parallel_sweep / medial_axis sur la MÊME géométrie, chacun dans une copie
// isolée du projet (le projet de la session n'est jamais modifié). Aucun « meilleur » n'est
// choisi sur le seul nombre de points : couverture, refus, absence de points et sauts sont
// donnés tels quels, avec les motifs de rejet explicites.
ToolResult tool_satin_compare(Session& s, const json& a) {
    const auto& project = need_project(s);
    if (!a.contains("objects") || !a.at("objects").is_array() || a.at("objects").empty() ||
        a.at("objects").size() > 20) {
        throw UsageError{"« objects » : 1 à 20 identifiants d'objets de broderie", ""};
    }
    std::vector<std::string> strategies{"skeleton", "parallel_sweep", "medial_axis"};
    if (a.contains("strategies")) {
        strategies = a.at("strategies").get<std::vector<std::string>>();
        for (const auto& st : strategies) {
            if (!document::parse_auto_satin_strategy(st)) {
                throw UsageError{"stratégie inconnue : " + st,
                                 "skeleton | parallel_sweep | medial_axis"};
            }
        }
    }
    json objects = json::array();
    for (const auto& item : a.at("objects")) {
        if (!item.is_number_unsigned() || item.get<std::uint64_t>() == 0) {
            throw UsageError{"« objects » : identifiants entiers >= 1", ""};
        }
        const ObjectId id{item.get<std::uint64_t>()};
        const auto* emb = project.findEmbroidery(id);
        if (emb == nullptr) {
            return error_result("project_satin_compare", po::code::kUnknownObject,
                                std::format("objet de broderie {} introuvable", id.value),
                                "identifiants : project_inspect / project_select");
        }
        json trials = json::array();
        for (const auto& strategy : strategies) {
            json trial{{"strategy", strategy}};
            po::AutoSatinPlanRequest request;
            request.strategy = *document::parse_auto_satin_strategy(strategy);
            const auto plan = po::plan_auto_satin(project, emb->source_vector, request);
            if (plan) {
                trial["columns"] = plan->columns;
                trial["coverage_ratio"] =
                    plan->coverage_measured ? json(plan->coverage_ratio) : json(nullptr);
                trial["satinability"] = plan->satinability_status;
            }
            document::Project copy = project; // isolation : jamais d'effet sur la session
            const json op{{"op", "auto_satin"}, {"object", id.value}, {"strategy", strategy}};
            const auto applied = po::apply_operation(copy, op.dump());
            if (!applied.ok) {
                const auto& out =
                    applied.outcomes.empty() ? po::OperationOutcome{} : applied.outcomes[0];
                trial["status"] = "refused";
                trial["code"] = out.code;
                trial["message"] = out.message;
                trial["hint"] = out.hint;
                trial["rejected_because"] = json::array({"refus du moteur"});
                trials.push_back(std::move(trial));
                continue;
            }
            const auto seq = stitch_generation::effective_sequence(copy);
            if (!seq) {
                trial["status"] = "error";
                trial["message"] = seq.error().message;
                trials.push_back(std::move(trial));
                continue;
            }
            const auto totals = stitch::compute_stats(*seq);
            // L'objet garde son identifiant après conversion : on compte ses points.
            const std::size_t own = stitches_of(*seq, id);
            trial["status"] = own == 0 ? "no_points" : "ok";
            trial["object_stitches"] = own;
            trial["project_stitches"] = totals.stitches;
            trial["project_jumps"] = totals.jumps;
            trial["project_trims"] = totals.trims;
            json rejected = json::array();
            if (own == 0) {
                rejected.push_back("aucun point produit");
            }
            if (plan && plan->coverage_measured && plan->coverage_ratio < 0.85) {
                rejected.push_back("couverture faible (< 85 %)");
            }
            trial["rejected_because"] = rejected;
            trials.push_back(std::move(trial));
        }
        objects.push_back(json{{"object", id.value},
                               {"current_type", po::stitch_type_name(*emb)},
                               {"trials", trials}});
    }
    return text_result(json{{"schema", "openstitch.mcp-satin-compare/1"},
                            {"objects", objects},
                            {"note", "aucun choix automatique : comparez couverture, refus, "
                                     "sauts et rendu (project_checkpoint, project_apply "
                                     "auto_satin, project_render zoomé) avant de décider"}}
                           .dump(2));
}

// `outputSchema` des outils stables (HP-QA-020) : contrat MINIMAL (schéma versionné + champs
// toujours présents) ; les schémas complets de la CLI sont dans docs/schemas/. Les résultats
// d'erreur (isError) portent l'enveloppe openstitch.error/1 et ne portent pas de
// structuredContent.
constexpr const char* kOutExport =
    R"({"type":"object","required":["ok","format","path"],"properties":{"ok":{"const":true},)"
    R"("format":{"enum":["dst","pes","jef","exp","svg"]},"path":{"type":"string"}}})";
constexpr const char* kOutDiff =
    R"({"type":"object","required":["schema","identical"],"properties":{)"
    R"("schema":{"const":"openstitch.project-diff/1"},"identical":{"type":"boolean"}}})";
constexpr const char* kOutValidate =
    R"({"type":"object","required":["schema","valid","integrity","quality"],"properties":{)"
    R"("schema":{"const":"openstitch.validation/1"},"valid":{"type":"boolean"},)"
    R"("integrity":{"type":"array","items":{"type":"string"}},"quality":{"type":"object"}}})";
constexpr const char* kOutCheck = R"({"type":"object","required":["schema"],"properties":{)"
                                  R"("schema":{"const":"openstitch.quality/1"}}})";
constexpr const char* kOutSelect =
    R"({"type":"object","required":["schema","count","ids"],"properties":{)"
    R"("schema":{"const":"openstitch.selection/1"},"count":{"type":"integer"},)"
    R"("ids":{"type":"array","items":{"type":"integer"}}}})";
constexpr const char* kOutOperations = R"({"type":"object","required":["schema"],"properties":{)"
                                       R"("schema":{"const":"openstitch.operations/1"}}})";
constexpr const char* kOutDiagnose = R"({"type":"object","required":["schema"],"properties":{)"
                                     R"("schema":{"const":"openstitch.diagnose/1"}}})";

const std::vector<Tool> kTools = {
    {"project_status", "Statut compact de la session, modifications non sauvegardees et variantes.",
     R"({"type":"object","properties":{}})", tool_status},
    {"project_close", "Ferme le projet ; exige discard_changes=true si dirty.",
     R"({"type":"object","properties":{"discard_changes":{"type":"boolean"}}})", tool_close},
    {"digitize_guide",
     "Guide de numérisation textile OpenStitch (méthode éprouvée : lecture sémantique, choix "
     "satin/tatami/contour, comparaison des trois satins, retouches, mesures, livrables). À "
     "APPELER AVANT de numériser une image. Sans « topic » : le sommaire ; topic=workflow : la "
     "méthode complète ; topic=mcp : correspondance avec les outils ; autres sujets au sommaire.",
     R"({"type":"object","properties":{"topic":{"type":"string"}}})", tool_guide},
    {"project_operations",
     "Catalogue des opérations de modification (nom, arguments, unités, plages, exemple). À lire "
     "avant project_apply.",
     R"({"type":"object","properties":{}})", tool_operations, kOutOperations},
    {"project_new", "Crée un projet vide en mémoire (écrit sur disque si « path » est donné).",
     R"({"type":"object","properties":{"path":{"type":"string","description":"fichier .osp à écrire"},)"
     R"("width_mm":{"type":"number"},"height_mm":{"type":"number"},"margin_mm":{"type":"number"},)"
     R"("trim_threshold_mm":{"type":"number"},)"
     R"("lock":{"enum":["none","backforth","triangle","zigzag"]},"no_clobber":{"type":"boolean"},)"
     R"("discard_changes":{"type":"boolean"}}})",
     tool_new},
    {"project_open", "Ouvre un projet .osp existant (remplace le projet de la session).",
     R"({"type":"object","properties":{"path":{"type":"string"},)"
     R"("discard_changes":{"type":"boolean"}},"required":["path"]})",
     tool_open},
    {"project_digitize",
     "Numérise une image en projet .osp éditable (remplace le projet de la session). Retourne le "
     "rapport de numérisation. « settings » : mode (shapes|contours|stipple), max_colors, "
     "keep_colors (liste « #RRGGBB » gardées exactement), "
     "min_region_px, smoothing_px, skip_background (auto|yes|no|outer), min_region_mm2, "
     "min_feature_mm, pre, dark_lines, rings_satin, flow_fill, fill_overlap_mm, dpi, lock… "
     "(noms et défauts de la CLI, tirets remplacés par _). Le cadre est ajusté au motif par défaut "
     "(fit_canvas=false pour l'éviter, margin_mm=3). rings_satin exige dark_lines et ne couvre "
     "que les anneaux sombres ; pour du satin sur des formes claires allongées : project_select "
     "puis project_apply auto_satin. Petits détails (trous d'anneaux, points < 3 mm²) : le défaut "
     "min_region_mm2=3 les fusionne avec leur voisin ; abaisser à 0.3 pour les garder.",
     R"({"type":"object","properties":{"image":{"type":"string"},"out":{"type":"string",)"
     R"("description":"fichier .osp à écrire, dans un dossier existant"},)"
     R"("settings":{"type":"object"},"no_clobber":{"type":"boolean"},)"
     R"("fit_canvas":{"type":"boolean"},"margin_mm":{"type":"number"},)"
     R"("discard_changes":{"type":"boolean"}},"required":["image"]})",
     tool_digitize},
    {"project_inspect",
     "Structure du projet. Par défaut un RÉSUMÉ compact : cadre, dimensions, nombre de points, "
     "objets groupés par type puis couleur (identifiants). detail=full : inspection complète "
     "(~100 Ko, à éviter) ; object=ID : un seul objet (geometry : contours en mm ; stitches : "
     "points).",
     R"({"type":"object","properties":{"object":{"type":"integer","minimum":1},)"
     R"("detail":{"enum":["summary","full"]},"geometry":{"type":"boolean"},)"
     R"("stitches":{"type":"boolean"}}})",
     tool_inspect},
    {"project_select",
     "Identifiants d'objets filtrés (critères combinés en ET) : id, color=#RRGGBB, "
     "type=running|tatami|satin|directional|auto_satin, visible, locked, name, area_gt / area_lt "
     "(mm²), within=x0,y0,x1,y1 (mm). Sert à cibler un lot project_apply.",
     R"({"type":"object","properties":{"where":{"type":"array","items":{"type":"string"}}},)"
     R"("required":["where"]})",
     tool_select, kOutSelect},
    {"project_palette",
     "Palette réellement cousue dans l'ordre de couture (blocs de couleur), avec par couleur le "
     "nombre d'objets, l'aire et la part de la segmentation. À lire avant de juger un rendu.",
     R"({"type":"object","properties":{}})", tool_palette},
    {"semantic_validate",
     "Valide un manifeste sémantique openstitch.semantic/1 (identifiants stables, parents, "
     "occlusions sans cycle, masques PNG présents et de la taille de l'image source) SANS rien "
     "modifier. skip_files=true : structure seule.",
     R"({"type":"object","properties":{"manifest":{"type":"string"},"skip_files":{"type":"boolean"}},)"
     R"("required":["manifest"]})",
     tool_semantic_validate},
    {"semantic_import",
     "Importe les masques d'un manifeste sémantique : un objet distinct par contour et par "
     "identifiant (jamais fusionné sur la seule couleur de fil), nommé « sem:<id> <n> », créé dans "
     "l'ordre d'occlusion. Tout ou rien : un refus laisse le projet inchangé. dry_run = "
     "simulation. Retourne la correspondance identifiant sémantique -> objets.",
     R"({"type":"object","properties":{"manifest":{"type":"string"},"dry_run":{"type":"boolean"},)"
     R"("auto_satin_strategy":{"enum":["skeleton","parallel_sweep","medial_axis"]},)"
     R"("satin_fallback":{"enum":["fail","tatami","running"]}},)"
     R"("required":["manifest"]})",
     tool_semantic_import},
    {"semantic_replace",
     "Remplace UN objet logique (semantic_id) à partir d'un masque corrigé, à la même place dans "
     "l'ordre de couture ; les autres objets restent strictement identiques. dry_run = "
     "simulation ; refus nommés ; faites un project_checkpoint avant.",
     R"({"type":"object","properties":{"manifest":{"type":"string"},"semantic_id":{"type":"string"},)"
     R"("mask":{"type":"string"},"dry_run":{"type":"boolean"},)"
     R"("auto_satin_strategy":{"enum":["skeleton","parallel_sweep","medial_axis"]},)"
     R"("satin_fallback":{"enum":["fail","tatami","running"]}},)"
     R"("required":["manifest","semantic_id"]})",
     tool_semantic_replace},
    {"semantic_map",
     "Provenance sémantique du projet : identifiant sémantique -> objets de broderie et formes "
     "sources (portée par le nom « sem:<id> <n> », sauvegardée dans le .osp).",
     R"({"type":"object","properties":{}})", tool_semantic_map},
    {"ai_backends",
     "Diagnostic des backends de vision IA déclarés par l'utilisateur (protocole "
     "openstitch.ai.backend/1) : découverte, capacités, licences code/poids, santé, et choix ou "
     "repli sur la segmentation classique. Lecture seule ; ne lance que les commandes du fichier "
     "OPENSTITCH_AI_BACKENDS.",
     R"({"type":"object","properties":{"prefer":{"type":"string"},)"
     R"("prompt":{"enum":["automatic","box","point","text","exemplar"]}}})",
     tool_ai_backends},
    {"project_report",
     "Bilan en un appel : statut explicite par analyse (pass | warning | error | not_run | "
     "unsupported) pour check, diagnose, density, fidelity, fabric_risk ; dimensions réelles, "
     "points, coupes, changements de fil ; défauts localisés par objet. « only » filtre. "
     "0 erreur ne prouve pas la brodabilité.",
     R"({"type":"object","properties":{"only":{"type":"array","items":{"enum":["check","diagnose",)"
     R"("density","fidelity","fabric_risk"]}}}})",
     tool_report},
    {"project_diagnose",
     "Constats détaillés avec suggestions et localisation par objet (openstitch.diagnose/1).",
     R"({"type":"object","properties":{}})", tool_diagnose, kOutDiagnose},
    {"project_density",
     "Épaisseur de fil par zone (couches, surépaisseurs) ; heatmap=true joint la carte PNG.",
     R"({"type":"object","properties":{"cell_mm":{"type":"number"},"heatmap":{"type":"boolean"}}})",
     tool_density},
    {"project_fidelity",
     "Fidélité de la couture à l'image source embarquée (trous intérieurs, détail perdu). Sans "
     "image source : statut « unsupported », jamais de valeur inventée. error_map=true joint la "
     "carte d'erreurs.",
     R"({"type":"object","properties":{"error_map":{"type":"boolean"}}})", tool_fidelity},
    {"project_fabric_risk",
     "Risque textile heuristique non calibré (woven | jersey | felt) ; heatmap=true joint la "
     "carte.",
     R"({"type":"object","properties":{"fabric":{"enum":["woven","jersey","felt"]},)"
     R"("heatmap":{"type":"boolean"}}})",
     tool_fabric_risk},
    {"project_locate",
     "Quels objets ont cousu autour d'un point (mm, origine au centre, Y vers le haut), du dernier "
     "cousu au premier.",
     R"({"type":"object","properties":{"x_mm":{"type":"number"},"y_mm":{"type":"number"},)"
     R"("radius_mm":{"type":"number"}},"required":["x_mm","y_mm"]})",
     tool_locate},
    {"project_checkpoint",
     "Garde l'état courant sous un nom (variante en mémoire, 12 au plus) ; « path » l'écrit aussi "
     "en .osp sans jamais écraser un fichier. À faire avant une retouche risquée.",
     R"({"type":"object","properties":{"name":{"type":"string"},"overwrite":{"type":"boolean"},)"
     R"("path":{"type":"string"}},"required":["name"]})",
     tool_checkpoint},
    {"project_restore",
     "Revient à une variante (project_checkpoint). L'état courant est gardé sous "
     "« _avant_restauration » : rien n'est perdu en silence.",
     R"({"type":"object","properties":{"name":{"type":"string"}},"required":["name"]})",
     tool_restore},
    {"project_checkpoints", "Liste les variantes gardées en mémoire.",
     R"({"type":"object","properties":{}})", tool_checkpoints},
    {"project_compare",
     "Compare deux variantes (« current » ou un nom de checkpoint) : statistiques côte à côte, "
     "différences par objet, et deux rendus réels à même échelle et même zone (crop, px_per_mm).",
     R"({"type":"object","properties":{"a":{"type":"string"},"b":{"type":"string"},)"
     R"("render":{"type":"boolean"},"px_per_mm":{"type":"number"},)"
     R"("crop":{"type":"array","items":{"type":"number"},"minItems":4,"maxItems":4}},)"
     R"("required":["b"]})",
     tool_compare},
    {"project_satin_compare",
     "Essaie skeleton / parallel_sweep / medial_axis sur la MÊME géométrie dans des copies "
     "isolées (la session n'est pas modifiée) : couverture, colonnes, points, sauts, refus et "
     "motifs de rejet. Aucun choix automatique.",
     R"({"type":"object","properties":{"objects":{"type":"array","items":{"type":"integer","minimum":1},)"
     R"("minItems":1,"maxItems":20},"strategies":{"type":"array","items":{"enum":["skeleton",)"
     R"("parallel_sweep","medial_axis"]}}},"required":["objects"]})",
     tool_satin_compare},
    {"project_fit_canvas",
     "Ajuste le cadre au motif (origine au centre) avec une marge de sécurité ; supprime les "
     "erreurs « hors-cadre » de project_check.",
     R"({"type":"object","properties":{"margin_mm":{"type":"number"}}})", tool_fit_canvas},
    {"project_apply",
     "Applique un lot d'opérations de façon transactionnelle sur le projet de la session : tout ou "
     "rien, refus nommé (code, message, hint) et opération fautive désignée. dry_run = simulation. "
     "skip_refused=true : écarte les opérations refusées (listées dans « skipped ») et applique le "
     "reste. "
     "Les opérations peuvent porter « as »:\"alias\" et réutiliser « $alias » ensuite. Ne "
     "sauvegarde pas : utiliser project_save.",
     R"({"type":"object","properties":{"operations":{"type":"array","items":{"type":"object",)"
     R"("properties":{"op":{"type":"string"}},"required":["op"]}},"dry_run":{"type":"boolean"},)"
     R"("skip_refused":{"type":"boolean"}},)"
     R"("required":["operations"]})",
     tool_apply},
    {"project_check",
     "Contrôle qualité (points trop courts/longs, sauts, hors cadre…) : constats par objet. "
     "Appeler "
     "après chaque lot de modifications.",
     R"({"type":"object","properties":{"object":{"type":"integer","minimum":1}}})", tool_check,
     kOutCheck},
    {"project_render",
     "Rendu réaliste du projet (image PNG) pour VOIR le résultat. crop = [x0,y0,x1,y1] dans [0,1] "
     "pour zoomer sur une zone ; px_per_mm (défaut 3) est abaissé si l'image dépasse 1,5 Mpx.",
     R"({"type":"object","properties":{"px_per_mm":{"type":"number"},"crop":{"type":"array",)"
     R"("items":{"type":"number"},"minItems":4,"maxItems":4},"fabric":{"type":"string",)"
     R"("description":"couleur du tissu #RRGGBB"}}})",
     tool_render},
    {"project_save",
     "Écrit le projet de la session en .osp (atomique). Sans « path » : le chemin d'ouverture.",
     R"({"type":"object","properties":{"path":{"type":"string"},"no_clobber":{"type":"boolean"}}})",
     tool_save},
    {"project_export",
     "Exporte le projet en fichier machine (format « DST » par défaut ; DST, PES, JEF, EXP ou "
     "SVG). Tout autre format est refusé (E_UNSUPPORTED_FORMAT).",
     R"({"type":"object","properties":{"path":{"type":"string"},"format":{"type":"string",)"
     R"("enum":["DST","PES","JEF","EXP","SVG","dst","pes","jef","exp","svg"],)"
     R"("x-error-code":"E_UNSUPPORTED_FORMAT"}},"required":["path"]})",
     tool_export, kOutExport},
    {"project_diff",
     "Différences entre deux projets (cadre, finitions, objets, paramètres, séquence) : même JSON "
     "openstitch.project-diff/1 que `openstitch-cli project diff`. « b » : .osp à comparer ; « a » "
     ": .osp de référence (défaut : le projet de la session). Lecture seule.",
     R"({"type":"object","properties":{"a":{"type":"string"},"b":{"type":"string"}},)"
     R"("required":["b"]})",
     tool_diff, kOutDiff},
    {"project_validate",
     "Validation automatisée (intégrité des références + contrôle qualité) : même JSON "
     "openstitch.validation/1 que `openstitch-cli project validate` ; le verdict est dans « valid "
     "». « path » : .osp à valider (défaut : le projet de la session). Lecture seule.",
     R"({"type":"object","properties":{"path":{"type":"string"}}})", tool_validate, kOutValidate},
};

} // namespace

const std::vector<Tool>& tools() {
    return kTools;
}

void validate_args(const Tool& tool, const json& args) {
    const json spec = json::parse(tool.input_schema);
    const json props = spec.value("properties", json::object());
    for (const auto& required : spec.value("required", json::array())) {
        const std::string key = required.get<std::string>();
        if (!args.contains(key)) {
            throw UsageError{"argument manquant : " + key, "voir tools/list"};
        }
    }
    const auto type_ok = [](const json& v, const std::string& t) {
        return (t == "string" && v.is_string()) || (t == "boolean" && v.is_boolean()) ||
               (t == "object" && v.is_object()) || (t == "array" && v.is_array()) ||
               (t == "number" && v.is_number()) || (t == "integer" && v.is_number_integer());
    };
    for (const auto& [key, v] : args.items()) {
        if (!props.contains(key)) {
            throw UsageError{"argument inconnu : " + key, "voir tools/list"};
        }
        const json& field = props.at(key);
        if (v.is_null()) {
            continue;
        }
        if (field.contains("type") && !type_ok(v, field.at("type").get<std::string>())) {
            throw UsageError{"type invalide : " + key, "voir tools/list"};
        }
        if (field.contains("enum") && std::find(field.at("enum").begin(), field.at("enum").end(),
                                                v) == field.at("enum").end()) {
            // « x-error-code » : code d'erreur stable propre au champ (ex. E_UNSUPPORTED_FORMAT).
            throw UsageError{"valeur invalide : " + key, field.at("enum").dump(),
                             field.value("x-error-code", std::string(po::code::kUsage))};
        }
        if (v.is_number() && field.contains("minimum") &&
            v.get<double>() < field.at("minimum").get<double>()) {
            throw UsageError{"valeur trop petite : " + key, "voir tools/list"};
        }
        if (v.is_array()) {
            if ((field.contains("minItems") &&
                 v.size() < field.at("minItems").get<std::size_t>()) ||
                (field.contains("maxItems") &&
                 v.size() > field.at("maxItems").get<std::size_t>())) {
                throw UsageError{"taille de liste invalide : " + key, "voir tools/list"};
            }
            if (field.contains("items")) {
                const json& item = field.at("items");
                for (const auto& x : v) {
                    if ((item.contains("type") &&
                         !type_ok(x, item.at("type").get<std::string>())) ||
                        (item.contains("enum") &&
                         std::find(item.at("enum").begin(), item.at("enum").end(), x) ==
                             item.at("enum").end())) {
                        throw UsageError{"element invalide : " + key, "voir tools/list"};
                    }
                }
            }
        }
    }
}

ToolResult call_tool(Session& session, const std::string& name, const json& args) {
    for (const auto& tool : tools()) {
        if (name != tool.name) {
            continue;
        }
        try {
            if (!args.is_null() && !args.is_object()) {
                throw UsageError{"« arguments » doit être un objet JSON",
                                 "voir inputSchema de l'outil"};
            }
            const json checked = args.is_null() ? json::object() : args;
            validate_args(tool, checked);
            return tool.run(session, checked);
        } catch (const UsageError& e) {
            return error_result(name, e.code, e.message, e.hint);
        } catch (const json::exception& e) {
            return error_result(name, po::code::kUsage, e.what(),
                                "types des arguments : voir inputSchema de l'outil");
        } catch (const std::exception& e) {
            return error_result(name, po::code::kInternal, e.what());
        }
    }
    return error_result(name, "E_UNKNOWN_TOOL", std::format("outil inconnu : {}", name),
                        "liste : tools/list");
}

} // namespace openstitch::mcp
