// SPDX-License-Identifier: Apache-2.0
// Opérations d'import et de lettrage : `import_svg`, `add_text`, `set_text`, `remove_text`.
// Aucun algorithme ici : lecture SVG (`formats::read_svg_file`), classification automatique
// (`autodigitize::auto_digitize_vectors`), lettrage (`lettering::build_text_objects`) et
// commandes existantes (`AddObjectBatchCommand`, `SetTextObjectCommand`).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <memory>
#include <numbers>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "op_registry.hpp"
#include "openstitch/autodigitize/autodigitize.hpp"
#include "openstitch/commands/project_commands.hpp"
#include "openstitch/commands/text_commands.hpp"
#include "openstitch/commands/transform_ops.hpp"
#include "openstitch/formats/dxf.hpp"
#include "openstitch/formats/svg_import.hpp"
#include "openstitch/geometry/boolean.hpp"
#include "openstitch/geometry/layers.hpp"
#include "openstitch/image/image.hpp"
#include "openstitch/lettering/font.hpp"
#include "openstitch/lettering/lettering.hpp"
#include "openstitch/project_ops/inspect.hpp"
#include "openstitch/project_ops/text_preview.hpp"
#include "openstitch/thread_palette/color_reduction.hpp"

namespace openstitch::project_ops::detail {

namespace {

using nlohmann::json;
namespace fs = std::filesystem;

ArgSpec arg(std::string name, std::string type, std::string description, bool required = false,
            std::string unit = {}, std::string range = {}) {
    return ArgSpec{std::move(name),        std::move(type), std::move(unit),
                   std::move(description), required,        std::move(range)};
}

bool read_point(const json& v, Vec2um& out) {
    if (!v.is_array() || v.size() != 2 || !v[0].is_number() || !v[1].is_number()) {
        return false;
    }
    const double x = v[0].get<double>();
    const double y = v[1].get<double>();
    if (!(std::abs(x) <= 1000.0) || !(std::abs(y) <= 1000.0)) {
        return false;
    }
    out = Vec2um{to_micrometers(Millimeters{x}), to_micrometers(Millimeters{y})};
    return true;
}

OpStatus out_of_range(const std::string& message, const std::string& hint = {}) {
    return OpStatus::failure(code::kOutOfRange, message, hint);
}

// --- import_svg ---------------------------------------------------------------------------

// Une forme à créer : une surface (remplissage ou trait épais) ou une ligne (trait fin).
struct SvgPiece {
    std::vector<geometry::PathSet> paths;
    std::array<std::uint8_t, 3> rgb{};
    bool area{true};
    std::string label; // groupe <g> ou id de l'élément : repère pour le nom de l'objet
};

// Sous cette opacité cumulée, un remplissage ou un trait est un voile (ombre, reflet) : il ne
// devient pas un objet brodé (même seuil que le rendu d'étiquettes du worker unlimited-svg).
constexpr double kMinOpacity = 0.35;
// Trait plus fin : une ligne au point droit ; plus épais : une surface (satin/tatami ensuite).
constexpr Micrometers kStrokeAsAreaFrom{1000};

geometry::PathSet open_line(const geometry::Path& path) {
    geometry::Path line = path;
    if (line.closed && !line.nodes.empty()) {
        line.closed = false;
        line.nodes.push_back(line.nodes.front()); // un contour fermé brodé d'un seul tenant
    }
    return geometry::PathSet{std::move(line), {}};
}

Result<std::vector<SvgPiece>> svg_pieces(const formats::SvgImportResult& svg, bool useColors,
                                         std::array<std::uint8_t, 3> single, json& warnings) {
    std::vector<SvgPiece> out;
    std::size_t veils = 0;
    std::size_t unpainted = 0;
    for (std::size_t i = 0; i < svg.objects.size(); ++i) {
        const auto& shape = svg.objects[i];
        if (!useColors || i >= svg.styles.size()) {
            out.push_back(SvgPiece{{shape}, single, shape.outer.closed, {}});
            continue;
        }
        const auto& style = svg.styles[i];
        const std::string label = !style.group.empty() ? style.group : style.element_id;
        const bool fill = style.fill && shape.outer.closed;
        const bool stroke = style.stroke && style.stroke_width.value > 0;
        if (fill && style.fill_opacity >= kMinOpacity) {
            out.push_back(SvgPiece{{shape}, *style.fill, true, label});
        }
        if (stroke && style.stroke_opacity >= kMinOpacity) {
            std::vector<const geometry::Path*> outlines{&shape.outer};
            for (const auto& hole : shape.holes) {
                outlines.push_back(&hole);
            }
            for (const auto* outline : outlines) {
                if (style.stroke_width < kStrokeAsAreaFrom) {
                    out.push_back(SvgPiece{{open_line(*outline)}, *style.stroke, false, label});
                    continue;
                }
                auto band = geometry::stroke_path(*outline, style.stroke_width);
                if (!band) {
                    return std::unexpected(band.error());
                }
                if (!band->empty()) {
                    out.push_back(SvgPiece{std::move(*band), *style.stroke, true, label});
                }
            }
        }
        if ((fill && style.fill_opacity < kMinOpacity) ||
            (stroke && style.stroke_opacity < kMinOpacity)) {
            ++veils;
        } else if (!fill && !stroke) {
            ++unpainted;
        }
    }
    if (veils > 0) {
        warnings.push_back(std::to_string(veils) +
                           " remplissage(s) ou trait(s) presque transparent(s) non brodé(s)");
    }
    if (unpainted > 0) {
        warnings.push_back(std::to_string(unpainted) +
                           " forme(s) sans remplissage ni trait ignorée(s)");
    }
    return out;
}

// Réduit les couleurs des formes (CIEDE2000, poids = aire ; une ligne pèse peu).
void reduce_piece_colors(std::vector<SvgPiece>& pieces, std::size_t maxColors, double mergeDistance,
                         json& warnings) {
    std::vector<thread_palette::WeightedColor> colors;
    colors.reserve(pieces.size());
    for (const auto& piece : pieces) {
        double weight = 1.0;
        if (piece.area) {
            for (const auto& set : piece.paths) {
                weight += geometry::path_set_area_um2(set) / 1e6;
            }
        }
        colors.push_back({piece.rgb, weight});
    }
    const auto reduced = thread_palette::reduce_colors(colors, maxColors, mergeDistance);
    std::set<std::array<std::uint8_t, 3>> before;
    for (std::size_t i = 0; i < pieces.size(); ++i) {
        before.insert(pieces[i].rgb);
        pieces[i].rgb = reduced.palette[reduced.mapping[i]];
    }
    if (reduced.palette.size() < before.size()) {
        warnings.push_back(std::to_string(before.size()) + " couleurs du SVG ramenées à " +
                           std::to_string(reduced.palette.size()) + " fils");
    }
}

void scale_path(geometry::Path& path, double factor) {
    const auto s = [factor](Micrometers v) {
        return Micrometers{static_cast<std::int32_t>(std::lround(v.value * factor))};
    };
    for (auto& n : path.nodes) {
        n.pos = Vec2um{s(n.pos.x), s(n.pos.y)};
        if (n.tan_in) {
            n.tan_in = Vec2um{s(n.tan_in->x), s(n.tan_in->y)};
        }
        if (n.tan_out) {
            n.tan_out = Vec2um{s(n.tan_out->x), s(n.tan_out->y)};
        }
    }
}

void scale_path_set(geometry::PathSet& set, double factor) {
    scale_path(set.outer, factor);
    for (auto& hole : set.holes) {
        scale_path(hole, factor);
    }
}

// Ne garde que ce qui est dans la vue `w` x `h` µm centrée sur l'origine : surfaces découpées,
// lignes gardées si un de leurs nœuds est dans la vue (une ligne n'est pas découpée).
Result<void> clip_pieces_to_view(std::vector<SvgPiece>& pieces, std::int32_t w, std::int32_t h) {
    geometry::Path view;
    view.closed = true;
    for (const auto& [x, y] : {std::pair{-w / 2, -h / 2}, std::pair{w - w / 2, -h / 2},
                               std::pair{w - w / 2, h - h / 2}, std::pair{-w / 2, h - h / 2}}) {
        view.nodes.push_back(geometry::PathNode{Vec2um{Micrometers{x}, Micrometers{y}},
                                                geometry::NodeType::Corner, std::nullopt,
                                                std::nullopt});
    }
    const std::vector<geometry::PathSet> viewSet{geometry::PathSet{view, {}}};
    for (auto& piece : pieces) {
        if (piece.area) {
            auto inside = geometry::intersect_polygons(piece.paths, viewSet);
            if (!inside) {
                return std::unexpected(inside.error());
            }
            piece.paths = std::move(*inside);
            continue;
        }
        const bool visible = std::ranges::any_of(piece.paths, [&](const geometry::PathSet& set) {
            return std::ranges::any_of(set.outer.nodes, [&](const geometry::PathNode& n) {
                return std::abs(n.pos.x.value) <= w / 2 && std::abs(n.pos.y.value) <= h / 2;
            });
        });
        if (!visible) {
            piece.paths.clear();
        }
    }
    return {};
}

// Ordre du peintre : chaque surface perd ce que les surfaces suivantes recouvrent (moins
// `overlap`, gardé dessous pour qu'aucun jour n'apparaisse). Les lignes restent entières.
Result<void> flatten_svg_pieces(std::vector<SvgPiece>& pieces, Micrometers overlap,
                                double minAreaUm2, json& warnings) {
    std::vector<geometry::PathSet> layers;
    std::vector<std::size_t> owner;
    for (std::size_t p = 0; p < pieces.size(); ++p) {
        if (!pieces[p].area) {
            continue;
        }
        for (const auto& set : pieces[p].paths) {
            layers.push_back(set);
            owner.push_back(p);
        }
    }
    geometry::LayerFlattenOptions options;
    options.overlap = overlap;
    options.min_area_um2 = minAreaUm2;
    auto visible = geometry::flatten_layers(layers, options);
    if (!visible) {
        return std::unexpected(visible.error());
    }
    for (auto& piece : pieces) {
        if (piece.area) {
            piece.paths.clear();
        }
    }
    for (std::size_t k = 0; k < layers.size(); ++k) {
        auto& target = pieces[owner[k]].paths;
        target.insert(target.end(), (*visible)[k].begin(), (*visible)[k].end());
    }
    const auto hidden = std::count_if(pieces.begin(), pieces.end(),
                                      [](const SvgPiece& p) { return p.area && p.paths.empty(); });
    if (hidden > 0) {
        warnings.push_back(std::to_string(hidden) +
                           " forme(s) entièrement cachée(s) par d'autres, non importée(s)");
    }
    return {};
}

OpStatus import_svg(OpContext& ctx) {
    const std::string file = ctx.args.at("file").get<std::string>();
    const std::string type = ctx.args.value("stitch_type", std::string("auto"));
    if (type != "auto" && type != "tatami" && type != "running") {
        return out_of_range("stitch_type « " + type + " » inconnu",
                            "valeurs : auto, tatami, running");
    }
    std::array<std::uint8_t, 3> rgb{80, 120, 200}; // comme l'import SVG du bureau
    if (ctx.args.contains("rgb")) {
        const auto parsed = rgb_from_hex(ctx.args.at("rgb").get<std::string>());
        if (!parsed) {
            return out_of_range("rgb invalide", "format attendu : #RRGGBB");
        }
        rgb = *parsed;
    }
    // `rgb` explicite = une seule couleur (comportement historique) ; sinon couleurs du SVG.
    const std::string colors =
        ctx.args.value("colors", std::string(ctx.args.contains("rgb") ? "single" : "svg"));
    if (colors != "svg" && colors != "single") {
        return out_of_range("colors « " + colors + " » inconnu", "valeurs : svg, single");
    }
    const std::string layers = ctx.args.value("layers", std::string("stack"));
    if (layers != "stack" && layers != "flatten") {
        return out_of_range("layers « " + layers + " » inconnu", "valeurs : stack, flatten");
    }
    const double overlapMm = ctx.args.value("overlap_mm", 0.3);
    const double minAreaMm2 = ctx.args.value("min_area_mm2", 0.5);
    if (!(overlapMm >= 0.0 && overlapMm <= 2.0) || !(minAreaMm2 >= 0.0 && minAreaMm2 <= 100.0)) {
        return out_of_range("overlap_mm attendu dans [0 ; 2], min_area_mm2 dans [0 ; 100]");
    }
    const std::string prefix = ctx.args.value("name", std::string("Import SVG"));
    if (prefix.empty() || prefix.size() > 128) {
        return out_of_range("name : 1 à 128 caractères attendus");
    }

    std::error_code ec;
    if (!fs::is_regular_file(fs::path(file), ec)) {
        return OpStatus::failure(code::kIo, "fichier SVG introuvable : " + file,
                                 "chemin relatif au dossier courant ou absolu");
    }
    auto imported = formats::read_svg_file(fs::path(file));
    if (!imported) {
        return OpStatus::failure(code::kRefused, "SVG illisible : " + imported.error().message);
    }
    if (imported->objects.empty()) {
        std::string why = "le SVG ne contient aucune forme importable";
        for (const auto& w : imported->warnings) {
            why += " ; " + w;
        }
        return OpStatus::failure(code::kRefused, why,
                                 "formes prises en charge : path, rect, circle, ellipse, line, "
                                 "polyline, polygon (voir docs/source/cli-project.md)");
    }
    if (imported->objects.size() > 5000) {
        return out_of_range("le SVG contient plus de 5000 formes", "simplifiez le dessin");
    }

    json warnings = json::array();
    for (const auto& w : imported->warnings) {
        warnings.push_back(w);
    }
    // Largeur physique imposée (ex. dessin d'un backend IA à superposer exactement à l'image
    // source) : tout le dessin est mis à l'échelle autour de l'origine, proportions gardées.
    double factor = 1.0;
    if (ctx.args.contains("width_mm")) {
        const double widthMm = ctx.args.at("width_mm").get<double>();
        if (!(widthMm > 0.0 && widthMm <= 5000.0) || imported->view_width.value <= 0) {
            return out_of_range("width_mm attendu dans ]0 ; 5000]");
        }
        factor = widthMm * 1000.0 / static_cast<double>(imported->view_width.value);
        for (auto& set : imported->objects) {
            scale_path_set(set, factor);
        }
        for (auto& style : imported->styles) {
            style.stroke_width = Micrometers{
                static_cast<std::int32_t>(std::lround(style.stroke_width.value * factor))};
        }
    }
    auto pieces = svg_pieces(*imported, colors == "svg", rgb, warnings);
    if (!pieces) {
        return OpStatus::failure(code::kRefused, pieces.error().message);
    }
    // Fils : teintes quasi identiques fusionnées et/ou palette limitée à N couleurs (le plus gros
    // aplat garde sa teinte exacte), avant l'aplatissement.
    const auto maxColors = ctx.args.value("max_colors", 0);
    const double mergeDistance = ctx.args.value("merge_distance", 0.0);
    if (maxColors < 0 || maxColors > 256 || !(mergeDistance >= 0.0 && mergeDistance <= 50.0)) {
        return out_of_range("max_colors attendu dans [0 ; 256], merge_distance dans [0 ; 50]");
    }
    if (maxColors > 0 || mergeDistance > 0.0) {
        reduce_piece_colors(*pieces, static_cast<std::size_t>(maxColors), mergeDistance, warnings);
    }
    if (ctx.args.value("clip_to_view", false)) {
        const auto w = static_cast<std::int32_t>(std::lround(imported->view_width.value * factor));
        const auto h = static_cast<std::int32_t>(std::lround(imported->view_height.value * factor));
        if (auto clipped = clip_pieces_to_view(*pieces, w, h); !clipped) {
            return OpStatus::failure(code::kRefused,
                                     "découpe à la vue impossible : " + clipped.error().message);
        }
    }
    // Fond du dessin (rectangle sous tout le reste, que les modèles d'image -> SVG dessinent
    // presque toujours) : c'est le tissu, il ne se brode pas.
    if (ctx.args.value("drop_background", false) && imported->view_width.value > 0) {
        const double viewArea = static_cast<double>(imported->view_width.value) * factor *
                                static_cast<double>(imported->view_height.value) * factor;
        const auto first = std::find_if(pieces->begin(), pieces->end(), [](const SvgPiece& p) {
            return p.area && !p.paths.empty();
        });
        if (first != pieces->end()) {
            double area = 0.0;
            for (const auto& set : first->paths) {
                area += geometry::path_set_area_um2(set);
            }
            if (area >= 0.9 * viewArea) {
                first->paths.clear();
                warnings.push_back("fond du dessin (sous toutes les formes) non brodé");
            }
        }
    }
    if (layers == "flatten") {
        if (auto flat = flatten_svg_pieces(*pieces, to_micrometers(Millimeters{overlapMm}),
                                           minAreaMm2 * 1e6, warnings);
            !flat) {
            return OpStatus::failure(code::kRefused, "aplatissement des calques impossible : " +
                                                         flat.error().message);
        }
    }

    std::vector<document::VectorObject> vectors;
    for (auto& piece : *pieces) {
        if (piece.paths.empty()) {
            continue;
        }
        document::VectorObject v;
        v.id = ctx.project.object_ids.next();
        v.name = prefix + " " + std::to_string(vectors.size() + 1);
        if (!piece.label.empty()) {
            v.name += " (" + piece.label + ")";
        }
        v.rgb = piece.rgb;
        v.paths = std::move(piece.paths);
        vectors.push_back(std::move(v));
    }
    if (vectors.empty()) {
        return OpStatus::failure(code::kRefused,
                                 "aucune forme visible à importer (remplissages et traits absents, "
                                 "transparents ou entièrement cachés)");
    }

    std::vector<document::EmbroideryObject> embroideries;
    if (type == "auto") {
        // Même classification que l'auto-numérisation : tatami pour les zones, contour pour
        // les petites formes.
        autodigitize::AutoOptions options;
        options.mm_per_px = ctx.project.imageSource().mm_per_px;
        auto built = autodigitize::auto_digitize_vectors(vectors, ctx.project.object_ids, options);
        if (!built) {
            return OpStatus::failure(code::kRefused, "numérisation des formes impossible : " +
                                                         built.error().message);
        }
        embroideries = std::move(built->embroideries);
        for (const auto& w : built->warnings) {
            warnings.push_back(w);
        }
    } else {
        for (const auto& v : vectors) {
            document::EmbroideryObject e;
            e.id = ctx.project.object_ids.next();
            e.name = v.name;
            e.source_vector = v.id;
            e.rgb = rgb;
            e.intent = document::EmbroideryIntent::ForcedUserChoice;
            if (type == "running") {
                e.params = document::RunningStitchParams{};
            } else {
                e.params = document::TatamiParams{};
            }
            embroideries.push_back(std::move(e));
        }
    }
    if (embroideries.empty()) {
        return OpStatus::failure(code::kRefused, "aucun objet de broderie produit par ce SVG");
    }
    // Fil de la couleur de sa forme (couleur du SVG, ou la couleur unique demandée).
    for (auto& e : embroideries) {
        const auto source = std::find_if(vectors.begin(), vectors.end(),
                                         [&](const auto& v) { return v.id == e.source_vector; });
        e.rgb = source != vectors.end() ? source->rgb : rgb;
    }
    json vectorIds = json::array();
    for (const auto& v : vectors) {
        vectorIds.push_back(v.id.value);
    }
    json created = json::array();
    for (const auto& e : embroideries) {
        created.push_back(e.id.value);
    }
    const std::uint64_t first = embroideries.front().id.value;
    ctx.stack.execute(std::make_unique<commands::AddObjectBatchCommand>(
                          std::move(vectors), std::move(embroideries), "Importer un SVG"),
                      ctx.project);
    return OpStatus::success({{"id", first},
                              {"created", created},
                              {"vector_ids", vectorIds},
                              {"shapes", created.size()},
                              {"warnings", warnings}});
}

// --- import_dxf ---------------------------------------------------------------------------

OpStatus import_dxf(OpContext& ctx) {
    const std::string file = ctx.args.at("file").get<std::string>();
    std::array<std::uint8_t, 3> rgb{80, 120, 200}; // comme l'import DXF du bureau
    if (ctx.args.contains("rgb")) {
        const auto parsed = rgb_from_hex(ctx.args.at("rgb").get<std::string>());
        if (!parsed) {
            return out_of_range("rgb invalide", "format attendu : #RRGGBB");
        }
        rgb = *parsed;
    }
    const std::string prefix = ctx.args.value("name", std::string("Import DXF"));
    if (prefix.empty() || prefix.size() > 128) {
        return out_of_range("name : 1 à 128 caractères attendus");
    }
    std::error_code ec;
    if (!fs::is_regular_file(fs::path(file), ec)) {
        return OpStatus::failure(code::kIo, "fichier DXF introuvable : " + file,
                                 "chemin relatif au dossier courant ou absolu");
    }
    auto paths = formats::read_dxf_file(fs::path(file));
    if (!paths) {
        return OpStatus::failure(code::kRefused, "DXF illisible : " + paths.error().message);
    }
    if (paths->empty()) {
        return OpStatus::failure(code::kRefused, "le DXF ne contient aucun tracé importable");
    }
    if (paths->size() > 5000) {
        return out_of_range("le DXF contient plus de 5000 tracés", "simplifiez le dessin");
    }
    std::vector<document::VectorObject> vectors;
    json ids = json::array();
    for (auto& path : *paths) {
        document::VectorObject v;
        v.id = ctx.project.object_ids.next();
        v.name = prefix + " " + std::to_string(vectors.size() + 1);
        v.rgb = rgb;
        v.paths.push_back(geometry::PathSet{std::move(path), {}});
        ids.push_back(v.id.value);
        vectors.push_back(std::move(v));
    }
    const auto count = vectors.size();
    ctx.stack.execute(
        std::make_unique<commands::AddObjectBatchCommand>(
            std::move(vectors), std::vector<document::EmbroideryObject>{}, "Importer un DXF"),
        ctx.project);
    return OpStatus::success({{"vector_ids", ids}, {"shapes", count}});
}

// --- lettrage -----------------------------------------------------------------------------

const char* align_name(document::TextAlign a) {
    switch (a) {
    case document::TextAlign::Left:
        return "left";
    case document::TextAlign::Center:
        return "center";
    case document::TextAlign::Right:
        return "right";
    case document::TextAlign::Justify:
        return "justify";
    }
    return "left";
}

// Lit les champs communs d'un texte dans `t` (mise à jour partielle) ; refus nommé sinon.
OpStatus read_text_fields(const json& args, document::TextObject& t, bool& originGiven) {
    originGiven = false;
    if (args.contains("text")) {
        const auto text = args.at("text").get<std::string>();
        if (text.empty() || text.size() > 2000) {
            return out_of_range("text : 1 à 2000 caractères attendus");
        }
        t.text = text;
    }
    const auto number = [&](const char* key, double lo, double hi, double& out) -> OpStatus {
        if (!args.contains(key)) {
            return OpStatus::success();
        }
        const double v = args.at(key).get<double>();
        if (!(v >= lo && v <= hi)) {
            return out_of_range(std::string(key) + " : " + std::to_string(v) + " hors plage [" +
                                std::to_string(lo) + " ; " + std::to_string(hi) + "]");
        }
        out = v;
        return OpStatus::success();
    };
    double v = 0.0;
    if (args.contains("cap_height_mm")) {
        if (auto s = number("cap_height_mm", 1.0, 500.0, v); !s.ok) {
            return s;
        }
        t.cap_height = to_micrometers(Millimeters{v});
    }
    if (args.contains("letter_spacing_mm")) {
        if (auto s = number("letter_spacing_mm", -20.0, 50.0, v); !s.ok) {
            return s;
        }
        t.letter_spacing = to_micrometers(Millimeters{v});
    }
    if (args.contains("word_spacing_mm")) {
        if (auto s = number("word_spacing_mm", -20.0, 100.0, v); !s.ok) {
            return s;
        }
        t.word_spacing = to_micrometers(Millimeters{v});
    }
    if (args.contains("line_spacing")) {
        if (auto s = number("line_spacing", 0.5, 5.0, v); !s.ok) {
            return s;
        }
        t.line_spacing = v;
    }
    if (args.contains("density_mm")) {
        if (auto s = number("density_mm", 0.2, 2.0, v); !s.ok) {
            return s;
        }
        t.density = to_micrometers(Millimeters{v});
    }
    if (args.contains("max_satin_width_mm")) {
        if (auto s = number("max_satin_width_mm", 1.0, 20.0, v); !s.ok) {
            return s;
        }
        t.max_satin_width = to_micrometers(Millimeters{v});
    }
    if (args.contains("rotation_deg")) {
        if (auto s = number("rotation_deg", -360.0, 360.0, v); !s.ok) {
            return s;
        }
        t.rotation = Angle{v * std::numbers::pi / 180.0};
    }
    if (args.contains("kerning")) {
        t.kerning = args.at("kerning").get<bool>();
    }
    if (args.contains("align")) {
        const auto a = args.at("align").get<std::string>();
        if (a == "left") {
            t.align = document::TextAlign::Left;
        } else if (a == "center") {
            t.align = document::TextAlign::Center;
        } else if (a == "right") {
            t.align = document::TextAlign::Right;
        } else {
            return out_of_range("align « " + a + " » inconnu", "valeurs : left, center, right");
        }
    }
    if (args.contains("fill")) {
        const auto f = args.at("fill").get<std::string>();
        if (f == "auto") {
            t.fill = document::TextFill::Auto;
        } else if (f == "satin") {
            t.fill = document::TextFill::Satin;
        } else if (f == "tatami") {
            t.fill = document::TextFill::Tatami;
        } else if (f == "contour") {
            t.fill = document::TextFill::Contour;
        } else {
            return out_of_range("fill « " + f + " » inconnu",
                                "valeurs : auto, satin, tatami, contour");
        }
    }
    if (args.contains("base")) {
        const auto b = args.at("base").get<std::string>();
        if (b == "line") {
            t.base.kind = document::TextBaseKind::Line;
        } else if (b == "arc") {
            t.base.kind = document::TextBaseKind::Arc;
        } else if (b == "circle") {
            t.base.kind = document::TextBaseKind::Circle;
        } else if (b == "path") {
            t.base.kind = document::TextBaseKind::Path;
        } else {
            return out_of_range("base « " + b + " » inconnue", "valeurs : line, arc, circle, path");
        }
    }
    if (args.contains("base_radius_mm")) {
        if (auto s = number("base_radius_mm", 1.0, 1000.0, v); !s.ok) {
            return s;
        }
        t.base.radius = to_micrometers(Millimeters{v});
    }
    if (args.contains("base_inside")) {
        t.base.inside = args.at("base_inside").get<bool>();
    }
    if (args.contains("base_path_mm")) {
        const auto& pts = args.at("base_path_mm");
        if (!pts.is_array() || pts.size() > 500) {
            return out_of_range("base_path_mm : tableau de [x, y] (500 points au plus) attendu");
        }
        t.base.path.clear();
        for (const auto& pj : pts) {
            Vec2um p;
            if (!read_point(pj, p)) {
                return out_of_range(
                    "base_path_mm : points [x, y] en mm (|coord| <= 1000) attendus");
            }
            t.base.path.push_back(p);
        }
    }
    if (t.base.kind == document::TextBaseKind::Path && t.base.path.size() < 2) {
        return out_of_range("base path : base_path_mm doit contenir au moins 2 points");
    }
    for (const char* key : {"letter_connector", "word_connector"}) {
        if (!args.contains(key)) {
            continue;
        }
        const auto c = args.at(key).get<std::string>();
        document::ConnectorMode mode = document::ConnectorMode::Inherit;
        if (c == "trim") {
            mode = document::ConnectorMode::AlwaysTrim;
        } else if (c == "no_trim") {
            mode = document::ConnectorMode::NeverTrim;
        } else if (c != "inherit") {
            return out_of_range(std::string(key) + " « " + c + " » inconnu",
                                "valeurs : inherit, trim, no_trim");
        }
        (std::string_view(key) == "letter_connector" ? t.letter_connector : t.word_connector) =
            mode;
    }
    if (args.contains("glyph_edits")) {
        const auto& edits = args.at("glyph_edits");
        if (!edits.is_array() || edits.size() > 2000) {
            return out_of_range("glyph_edits : tableau d'objets {index, dx_mm, dy_mm, "
                                "rotation_deg, scale, rgb} attendu");
        }
        t.glyph_edits.clear();
        for (const auto& ej : edits) {
            if (!ej.is_object() || !ej.contains("index") || !ej.at("index").is_number_integer() ||
                ej.at("index").get<long long>() < 0) {
                return out_of_range("glyph_edits : chaque entrée porte un `index` >= 0");
            }
            document::GlyphEdit e;
            e.index = ej.at("index").get<std::uint32_t>();
            e.dx = to_micrometers(Millimeters{ej.value("dx_mm", 0.0)});
            e.dy = to_micrometers(Millimeters{ej.value("dy_mm", 0.0)});
            e.rotation = Angle{ej.value("rotation_deg", 0.0) * std::numbers::pi / 180.0};
            e.scale = ej.value("scale", 1.0);
            if (!(e.scale >= 0.1 && e.scale <= 10.0)) {
                return out_of_range("glyph_edits : scale hors plage [0.1 ; 10]");
            }
            if (ej.contains("rgb")) {
                const auto parsed = rgb_from_hex(ej.at("rgb").get<std::string>());
                if (!parsed) {
                    return out_of_range("glyph_edits : rgb invalide", "format attendu : #RRGGBB");
                }
                e.rgb = *parsed;
            }
            t.glyph_edits.push_back(e);
        }
        std::sort(t.glyph_edits.begin(), t.glyph_edits.end(),
                  [](const auto& a, const auto& b) { return a.index < b.index; });
        t.glyph_edits.erase(
            std::unique(t.glyph_edits.begin(), t.glyph_edits.end(),
                        [](const auto& a, const auto& b) { return a.index == b.index; }),
            t.glyph_edits.end());
    }
    if (args.contains("rgb")) {
        const auto parsed = rgb_from_hex(args.at("rgb").get<std::string>());
        if (!parsed) {
            return out_of_range("rgb invalide", "format attendu : #RRGGBB");
        }
        t.rgb = *parsed;
    }
    if (args.contains("origin_mm")) {
        Vec2um origin;
        if (!read_point(args.at("origin_mm"), origin)) {
            return out_of_range("origin_mm : [x, y] en mm (|coord| <= 1000) attendu");
        }
        t.origin = origin;
        originGiven = true;
    }
    return OpStatus::success();
}

fs::path font_path(const std::string& file) {
    return fs::path(std::u8string(reinterpret_cast<const char8_t*>(file.data()), file.size()));
}

OpStatus load_font(const std::string& file, int faceIndex, std::optional<lettering::Font>& out) {
    std::error_code ec;
    if (file.empty()) {
        return OpStatus::failure(
            code::kUsage,
            "font_file obligatoire : chemin d'un fichier de police TrueType/OpenType ou d'une "
            "police de broderie .osfont",
            "les polices intégrées de l'application ne sont pas accessibles en ligne de commande");
    }
    if (!fs::is_regular_file(font_path(file), ec)) {
        return OpStatus::failure(code::kIo, "fichier de police introuvable : " + file);
    }
    auto font = lettering::Font::from_file(font_path(file), faceIndex);
    if (!font) {
        return OpStatus::failure(code::kRefused, "police illisible : " + font.error().message,
                                 "attendu : un fichier TrueType, OpenType ou .osfont valide");
    }
    out.emplace(std::move(*font));
    return OpStatus::success();
}

json warnings_json(const std::vector<lettering::TextWarning>& warnings) {
    json out = json::array();
    for (const auto& w : warnings) {
        out.push_back({{"code", w.code}, {"message", w.message}});
    }
    return out;
}

// Construit les lettres et applique le texte (création ou remplacement).
OpStatus apply_text(OpContext& ctx, document::TextObject text, const lettering::Font& font,
                    bool isNew) {
    lettering::BuildOptions buildOptions;
    buildOptions.layout = lettering::layout_options_for(text);
    auto built = lettering::build_text_objects(font, text, ctx.project.object_ids, buildOptions);
    if (!built) {
        return OpStatus::failure(code::kRefused, "lettrage impossible : " + built.error().message);
    }
    if (built->vectors.empty()) {
        return OpStatus::failure(
            code::kRefused,
            "aucune lettre à broder : le texte est vide ou la police n'en contient aucune");
    }
    if (!isNew) {
        const auto attached = std::ranges::find_if(
            ctx.project.vector_objects,
            [&](const document::VectorObject& vector) { return vector.text_owner == text.id; });
        if (attached != ctx.project.vector_objects.end()) {
            for (auto& vector : built->vectors) {
                vector.calque = attached->calque;
                vector.group = attached->group;
                vector.visible = attached->visible;
            }
        }
    } else {
        for (auto& vector : built->vectors) {
            vector.calque = ctx.project.active_calque;
        }
    }
    json letters = json::array();
    for (const auto& e : built->embroideries) {
        letters.push_back(e.id.value);
    }
    json vectorIds = json::array();
    for (const auto& v : built->vectors) {
        vectorIds.push_back(v.id.value);
    }
    const std::size_t count = built->layout.glyphs.size();
    json warnings = warnings_json(built->warnings);
    ctx.stack.execute(std::make_unique<commands::SetTextObjectCommand>(
                          text, std::move(built->vectors), std::move(built->embroideries),
                          isNew ? "Créer un texte" : "Modifier le texte"),
                      ctx.project);
    return OpStatus::success({{"id", text.id.value},
                              {"letters", count},
                              {"embroidery_ids", letters},
                              {"vector_ids", vectorIds},
                              {"warnings", warnings}});
}

std::vector<ArgSpec> text_style_args() {
    return {
        arg("text", "string", "texte UTF-8 ('\\n' sépare les lignes)", false, {},
            "1 à 2000 caractères"),
        arg("cap_height_mm", "number", "hauteur de capitale (défaut 10)", false, "mm", "[1 ; 500]"),
        arg("letter_spacing_mm", "number", "espacement ajouté entre lettres", false, "mm",
            "[-20 ; 50]"),
        arg("word_spacing_mm", "number", "espacement ajouté aux espaces", false, "mm",
            "[-20 ; 100]"),
        arg("line_spacing", "number", "interligne en multiple de la capitale (défaut 1.5)", false,
            {}, "[0.5 ; 5]"),
        arg("kerning", "boolean", "crénage de la police (défaut true)"),
        arg("align", "string", "left | center | right", false, {}, "left | center | right"),
        arg("origin_mm", "array", "point de la ligne de base [x,y] (défaut [0,0])", false, "mm",
            "|coord| <= 1000"),
        arg("rotation_deg", "number", "rotation du texte autour de l'origine", false, "deg",
            "[-360 ; 360]"),
        arg("rgb", "string", "couleur de fil #RRGGBB (défaut #000000)"),
        arg("fill", "string",
            "auto | satin | tatami | contour (défaut auto) ; sans effet avec une police .osfont",
            false, {}, "auto | satin | tatami | contour"),
        arg("density_mm", "number", "écart des traversées satin / rangées tatami (défaut 0.4)",
            false, "mm", "[0.2 ; 2]"),
        arg("max_satin_width_mm", "number", "au-delà, la lettre passe en tatami (défaut 6)", false,
            "mm", "[1 ; 20]"),
        arg("base", "string", "base du texte : line | arc | circle | path (défaut line)", false, {},
            "line | arc | circle | path"),
        arg("base_radius_mm", "number", "rayon de la base arc / circle (défaut 50)", false, "mm",
            "[1 ; 1000]"),
        arg("base_inside", "boolean", "arc / circle : texte en dessous, sommets vers le centre"),
        arg("base_path_mm", "array", "base path : points [[x,y],...] relatifs à l'origine", false,
            "mm", "2 à 500 points"),
        arg("letter_connector", "string", "entre lettres d'un mot : inherit | trim | no_trim",
            false, {}, "inherit | trim | no_trim"),
        arg("word_connector", "string", "entre mots / lignes : inherit | trim | no_trim", false, {},
            "inherit | trim | no_trim"),
        arg("glyph_edits", "array",
            "éditions par lettre [{index, dx_mm, dy_mm, rotation_deg, scale, rgb}] (index = rang "
            "de la lettre, espaces exclus)",
            false, {}, "scale [0.1 ; 10]")};
}

OpStatus prepare_text(const document::Project& project, const document::TextObject* before,
                      const json& args, document::TextObject& text,
                      std::optional<lettering::Font>& font) {
    if (before) {
        text = *before;
    }
    bool originGiven = false;
    if (auto st = read_text_fields(args, text, originGiven); !st.ok) {
        return st;
    }
    const auto file = args.value("font_file", text.font.file);
    const int face = args.value("face_index", text.font.face_index);
    if (auto st = load_font(file, face, font); !st.ok) {
        if (before && file.empty()) {
            return OpStatus::failure(code::kUsage,
                                     "ce texte utilise une police intégrée : fournissez font_file",
                                     "chemin d'un fichier TrueType/OpenType");
        }
        return st;
    }
    if (!before || args.contains("font_file") || args.contains("face_index")) {
        text.font.family = font->family_name();
        const auto encoded = fs::absolute(font_path(file)).u8string();
        text.font.file.assign(reinterpret_cast<const char*>(encoded.data()), encoded.size());
        text.font.builtin.clear();
        text.font.face_index = face;
    }
    if (before && !originGiven) {
        // Si la police change, mesurer le décalage sur l'ancienne géométrie.
        std::optional<lettering::Font> oldFont;
        const bool sameFont = file == before->font.file && face == before->font.face_index;
        if (!sameFont) {
            (void)load_font(before->font.file, before->font.face_index, oldFont);
        }
        const auto* original = sameFont ? &*font : (oldFont ? &*oldFont : nullptr);
        if (original) {
            if (const auto moved = lettering::text_displacement(
                    project, *before, *original, lettering::layout_options_for(*before))) {
                text.origin = text.origin + *moved;
            }
        }
    }
    return OpStatus::success();
}

OpSpec op_add_text() {
    OpSpec s;
    s.name = "add_text";
    s.summary = "Crée un texte brodé (lettrage) : une lettre = un objet vectoriel + un objet de "
                "broderie éditables. `id` du résultat = identifiant de l'objet TEXTE.";
    s.args = text_style_args();
    s.args.push_back(
        arg("font_file", "string",
            "fichier de police TrueType/OpenType, ou police de broderie .osfont dont "
            "les lettres sont déjà numérisées (resources/fonts/OpenStitchSatin.osfont, "
            "OpenStitchFil.osfont)",
            true));
    s.args.push_back(arg("face_index", "integer", "visage d'une collection .ttc (défaut 0)"));
    for (auto& a : s.args) {
        if (a.name == "text") {
            a.required = true;
        }
    }
    s.example =
        R"({"op":"add_text","as":"titre","text":"Bonjour","font_file":"resources/fonts/VeraBd.ttf",)"
        R"("cap_height_mm":12,"align":"center","rgb":"#204080"})";
    s.apply = [](OpContext& ctx) -> OpStatus {
        document::TextObject text;
        std::optional<lettering::Font> font;
        if (auto st = prepare_text(ctx.project, nullptr, ctx.args, text, font); !st.ok) {
            return st;
        }
        text.id = ctx.project.object_ids.next();
        return apply_text(ctx, std::move(text), *font, true);
    };
    return s;
}

OpSpec op_set_text() {
    OpSpec s;
    s.name = "set_text";
    s.summary =
        "Modifie un texte existant (mise à jour partielle) : les lettres sont régénérées "
        "en un seul pas d'annulation, depuis leur position visible si origin_mm est absent.";
    s.args = text_style_args();
    s.args.insert(s.args.begin(),
                  arg("text_object", "object_id", "identifiant de l'objet texte", true));
    s.args.push_back(
        arg("font_file", "string", "autre fichier de police (défaut : celui du texte)"));
    s.args.push_back(arg("face_index", "integer", "visage d'une collection .ttc"));
    s.example = R"({"op":"set_text","text_object":12,"text":"Salut","cap_height_mm":15})";
    s.apply = [](OpContext& ctx) -> OpStatus {
        const ObjectId id{ctx.args.at("text_object").get<std::uint64_t>()};
        const document::TextObject* existing = ctx.project.findText(id);
        if (existing == nullptr) {
            return OpStatus::failure(code::kUnknownObject,
                                     "objet texte " + std::to_string(id.value) + " introuvable",
                                     "voir `project inspect --json` (text_objects)");
        }
        const document::TextObject before = *existing;
        document::TextObject text;
        std::optional<lettering::Font> font;
        if (auto st = prepare_text(ctx.project, &before, ctx.args, text, font); !st.ok) {
            return st;
        }
        return apply_text(ctx, std::move(text), *font, false);
    };
    return s;
}

// Transforme la géométrie existante sans régénérer les lettres. La pose du texte
// suit la même commande afin que sa prochaine réédition conserve la transformation.
class TransformTextBlock final : public commands::ICommand {
public:
    TransformTextBlock(document::TextObject before, document::TextObject after,
                       std::unique_ptr<commands::ICommand> geometry)
        : before_(std::move(before)), after_(std::move(after)), geometry_(std::move(geometry)) {}

    void apply(document::Project& project) override {
        geometry_->apply(project);
        if (auto* text = project.findText(after_.id)) {
            *text = after_;
        }
    }

    void revert(document::Project& project) override {
        geometry_->revert(project);
        if (auto* text = project.findText(before_.id)) {
            *text = before_;
        }
    }

    [[nodiscard]] std::string name() const override { return geometry_->name(); }

private:
    document::TextObject before_;
    document::TextObject after_;
    std::unique_ptr<commands::ICommand> geometry_;
};

OpSpec op_transform_text_block() {
    OpSpec s;
    s.name = "transform_text_block";
    s.summary = "Pivote ou redimensionne un bloc de texte autour d'un point, sans changer "
                "les identifiants de ses lettres et tout en conservant la pose pour la réédition.";
    s.args = {arg("text_object", "object_id", "objet texte visé", true),
              arg("center_mm", "array", "pivot [x, y] en mm", true),
              arg("angle_deg", "number", "rotation anti-horaire en degrés", false),
              arg("factor", "number", "facteur d'échelle uniforme", false)};
    s.example =
        R"({"op":"transform_text_block","text_object":12,"center_mm":[5,8],"angle_deg":25})";
    s.apply = [](OpContext& ctx) -> OpStatus {
        const ObjectId id{ctx.args.at("text_object").get<std::uint64_t>()};
        const auto* original = ctx.project.findText(id);
        if (!original) {
            return OpStatus::failure(code::kUnknownObject, "Texte introuvable.");
        }
        Vec2um pivot;
        const double degrees = ctx.args.value("angle_deg", 0.0);
        const double factor = ctx.args.value("factor", 1.0);
        if (!read_point(ctx.args.at("center_mm"), pivot) || !(std::abs(degrees) <= 360.0) ||
            !(factor >= 0.05 && factor <= 20.0) || (degrees != 0.0 && factor != 1.0)) {
            return out_of_range("Transformation du texte : pivot, rotation ou échelle invalide.");
        }
        std::vector<ObjectId> shapes;
        for (const auto& vector : ctx.project.vector_objects) {
            if (vector.text_owner != id) {
                continue;
            }
            if (ctx.project.shapeEditLocked(vector.id)) {
                return OpStatus::failure(code::kRefused,
                                         "Une lettre ou son calque est verrouillé.");
            }
            shapes.push_back(vector.id);
        }
        if (factor == 1.0 && degrees == 0.0) {
            return OpStatus::success({{"id", id.value}});
        }
        const Angle angle{degrees * std::numbers::pi / 180.0};
        const auto transform = degrees != 0.0 ? commands::AffineTransform::rotation(pivot, angle)
                                              : commands::AffineTransform::scale(pivot, factor);
        const auto scaled = [factor](Micrometers length) {
            const auto value = static_cast<double>(length.value) * factor;
            return Micrometers{static_cast<std::int32_t>(std::lround(
                std::clamp(value, static_cast<double>(std::numeric_limits<std::int32_t>::min()),
                           static_cast<double>(std::numeric_limits<std::int32_t>::max()))))};
        };
        auto text = *original;
        // Les textes modifiés avec une version antérieure peuvent porter un déplacement dans
        // leurs contours uniquement ; le convertir en position avant de transformer le bloc.
        std::optional<lettering::Font> font;
        if (load_font(text.font.file, text.font.face_index, font).ok) {
            if (const auto delta = lettering::text_displacement(
                    ctx.project, text, *font, lettering::layout_options_for(text))) {
                text.origin = text.origin + *delta;
            }
        }
        text.origin = transform.apply(text.origin);
        text.rotation =
            Angle{std::remainder(text.rotation.radians + angle.radians, 2.0 * std::numbers::pi)};
        text.cap_height = scaled(text.cap_height);
        if (text.cap_height.value < 1000 || text.cap_height.value > 500000) {
            return out_of_range("La taille des lettres doit rester entre 1 et 500 mm.");
        }
        text.letter_spacing = scaled(text.letter_spacing);
        text.word_spacing = scaled(text.word_spacing);
        text.justify_width = scaled(text.justify_width);
        text.base.radius = scaled(text.base.radius);
        for (auto& point : text.base.path) {
            point = {scaled(point.x), scaled(point.y)};
        }
        for (auto& pair : text.kerning_pairs) {
            pair.adjust = scaled(pair.adjust);
        }
        for (auto& glyph : text.glyph_edits) {
            const auto offset = transform.apply_vector({glyph.dx, glyph.dy});
            glyph.dx = offset.x;
            glyph.dy = offset.y;
        }
        auto geometry = commands::make_transform_command(
            ctx.project, shapes, transform,
            degrees != 0.0 ? "Pivoter le texte" : "Redimensionner le texte");
        if (!geometry) {
            return OpStatus::failure(code::kRefused, "Aucune lettre à transformer.");
        }
        ctx.stack.execute(
            std::make_unique<TransformTextBlock>(*original, std::move(text), std::move(geometry)),
            ctx.project);
        return OpStatus::success({{"id", id.value}});
    };
    return s;
}

OpSpec op_remove_text() {
    OpSpec s;
    s.name = "remove_text";
    s.summary = "Supprime un texte et toutes ses lettres (vecteurs et broderies).";
    s.args = {arg("text_object", "object_id", "identifiant de l'objet texte", true)};
    s.example = R"({"op":"remove_text","text_object":12})";
    s.apply = [](OpContext& ctx) -> OpStatus {
        const ObjectId id{ctx.args.at("text_object").get<std::uint64_t>()};
        if (ctx.project.findText(id) == nullptr) {
            return OpStatus::failure(code::kUnknownObject,
                                     "objet texte " + std::to_string(id.value) + " introuvable",
                                     "voir `project inspect --json` (text_objects)");
        }
        ctx.stack.execute(std::make_unique<commands::RemoveTextObjectCommand>(id), ctx.project);
        return OpStatus::success({{"id", id.value}});
    };
    return s;
}

// --- set_source_image ---------------------------------------------------------------------

// Remplace l'image source et la résolution de travail, rien d'autre : objets, vecteurs et
// identifiants ne sont pas touchés. Annulable en un pas (état précédent restitué à l'identique).
class SetSourceImageCommand final : public commands::ICommand {
public:
    SetSourceImageCommand(image::Image image, double mm_per_px)
        : image_(std::move(image)), mm_per_px_(mm_per_px) {}

    void apply(document::Project& project) override {
        previous_image_ = std::move(project.imageSource().original);
        previous_mm_per_px_ = project.imageSource().mm_per_px;
        project.imageSource().original = image_;
        project.imageSource().mm_per_px = Millimeters{mm_per_px_};
    }
    void revert(document::Project& project) override {
        project.imageSource().original = std::move(previous_image_);
        project.imageSource().mm_per_px = previous_mm_per_px_;
        previous_image_ = image::Image{};
    }
    [[nodiscard]] std::string name() const override { return "Définir l'image source"; }

private:
    image::Image image_;
    double mm_per_px_;
    image::Image previous_image_;
    Millimeters previous_mm_per_px_{};
};

} // namespace

OpStatus load_source_image(const document::Project& project, const std::string& path,
                           std::optional<double> mm_per_px, SourceImagePlan& out) {
    if (path.empty()) {
        return OpStatus::failure(code::kUsage, "chemin de l'image source vide");
    }
    const fs::path file(std::u8string(reinterpret_cast<const char8_t*>(path.data()), path.size()));
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) {
        return OpStatus::failure(code::kIo, "image source introuvable : " + path,
                                 "chemin relatif au dossier courant ou absolu (PNG, JPEG, BMP, "
                                 "TIFF)");
    }
    auto loaded = image::load_image(file);
    if (!loaded || loaded->empty()) {
        return OpStatus::failure(code::kRefused,
                                 "image source illisible : " +
                                     (loaded ? std::string("image vide") : loaded.error().message),
                                 "formats pris en charge : PNG, JPEG, BMP, TIFF");
    }
    double scale = 0.0;
    if (mm_per_px) {
        scale = *mm_per_px;
        if (!std::isfinite(scale) || scale < 0.001 || scale > 100.0) {
            return out_of_range("mm_per_px = " + std::to_string(scale) +
                                " hors plage [0.001 ; 100]");
        }
    } else {
        // L'image remplit le cadre sans déformation : plus grande échelle telle que l'image tienne
        // dans les deux dimensions. Comparaison en entiers (µm x px), une seule division finale.
        const std::int64_t cw = project.canvas.width.value;
        const std::int64_t ch = project.canvas.height.value;
        const std::int64_t w = loaded->width;
        const std::int64_t h = loaded->height;
        if (cw <= 0 || ch <= 0) {
            return OpStatus::failure(code::kRefused, "le cadre du projet est de taille nulle",
                                     "définir le cadre par set_canvas ou passer mm_per_px");
        }
        scale = cw * h <= ch * w ? static_cast<double>(cw) / (static_cast<double>(w) * 1000.0)
                                 : static_cast<double>(ch) / (static_cast<double>(h) * 1000.0);
    }
    out.image = std::move(*loaded);
    out.mm_per_px = scale;
    return OpStatus::success();
}

OpStatus apply_source_image(OpContext& ctx, SourceImagePlan&& plan) {
    json result{{"width_px", plan.image.width},
                {"height_px", plan.image.height},
                {"mm_per_px", plan.mm_per_px},
                {"width_mm", plan.image.width * plan.mm_per_px},
                {"height_mm", plan.image.height * plan.mm_per_px}};
    ctx.stack.execute(
        std::make_unique<SetSourceImageCommand>(std::move(plan.image), plan.mm_per_px),
        ctx.project);
    return OpStatus::success(std::move(result));
}

namespace {

OpStatus set_source_image(OpContext& ctx) {
    const auto& path = ctx.args.at("path");
    if (!path.is_string()) {
        return OpStatus::failure(code::kUsage, "argument « path » : chaîne attendue");
    }
    std::optional<double> mm_per_px;
    if (const auto it = ctx.args.find("mm_per_px"); it != ctx.args.end() && !it->is_null()) {
        if (!it->is_number()) {
            return OpStatus::failure(code::kUsage,
                                     "argument « mm_per_px » : un nombre est attendu");
        }
        mm_per_px = it->get<double>();
    }
    SourceImagePlan plan;
    if (auto st = load_source_image(ctx.project, path.get<std::string>(), mm_per_px, plan);
        !st.ok) {
        return st;
    }
    return apply_source_image(ctx, std::move(plan));
}

} // namespace

void register_import_ops(std::vector<OpSpec>& out) {
    OpSpec src;
    src.name = "set_source_image";
    src.summary =
        "Définit l'image source du projet (et sa résolution) sans toucher aux objets : permet de "
        "mesurer la fidélité d'un projet construit à la main (import_svg, semantic_import). "
        "Annulable.";
    src.args = {arg("path", "string", "image PNG, JPEG, BMP ou TIFF", true),
                arg("mm_per_px", "number",
                    "taille d'un pixel (défaut : l'image remplit le cadre du projet sans "
                    "déformation)",
                    false, "mm", "[0.001 ; 100]")};
    src.example = R"({"op":"set_source_image","path":"source.png"})";
    src.apply = set_source_image;
    out.push_back(std::move(src));

    OpSpec svg;
    svg.name = "import_svg";
    svg.summary = "Importe les formes d'un fichier SVG comme objets vectoriels et de broderie "
                  "éditables (tracé direct, sans image ni segmentation).";
    svg.args = {
        arg("file", "string", "fichier .svg (path, rect, circle, ellipse, line, polyline, polygon)",
            true),
        arg("stitch_type", "string", "auto (tatami/contour selon la taille) | tatami | running",
            false, {}, "auto | tatami | running"),
        arg("rgb", "string",
            "couleur de fil unique #RRGGBB (impose colors=single ; défaut #5078C8)"),
        arg("colors", "string",
            "svg : fil de la couleur de chaque forme (dégradé = moyenne, traits fins en point "
            "droit, traits épais en surface, voiles < 35 % ignorés) | single : une couleur",
            false, {}, "svg | single"),
        arg("layers", "string",
            "stack : formes superposées telles quelles | flatten : chaque forme perd ce que "
            "les suivantes recouvrent (ordre du peintre)",
            false, {}, "stack | flatten"),
        arg("overlap_mm", "number", "flatten : recouvrement gardé sous la forme du dessus (0,3)",
            false, "mm", "[0 ; 2]"),
        arg("min_area_mm2", "number", "flatten : miettes plus petites écartées (0,5)", false, "mm2",
            "[0 ; 100]"),
        arg("width_mm", "number",
            "largeur physique imposée à la vue du SVG (proportions gardées, centrée sur "
            "l'origine comme l'image source)",
            false, "mm", "]0 ; 5000]"),
        arg("clip_to_view", "boolean",
            "ne garder que ce qui est dans la vue (viewBox) du SVG (défaut false)"),
        arg("drop_background", "boolean",
            "ne pas broder la forme du fond (la plus basse, si elle couvre au moins 90 % de la "
            "vue) : le tissu (défaut false)"),
        arg("max_colors", "integer",
            "colors=svg : au plus N fils (fusion des teintes les plus proches, CIEDE2000 ; 0 = "
            "sans limite)",
            false, {}, "[0 ; 256]"),
        arg("merge_distance", "number",
            "colors=svg : fusionner aussi les teintes à moins de cette distance CIEDE2000 (0)",
            false, {}, "[0 ; 50]"),
        arg("name", "string", "préfixe du nom des objets (défaut « Import SVG »)", false, {},
            "1 à 128 caractères")};
    svg.example =
        R"({"op":"import_svg","file":"dessin.svg","stitch_type":"auto","layers":"flatten"})";
    svg.apply = import_svg;
    out.push_back(std::move(svg));
    OpSpec dxf;
    dxf.name = "import_dxf";
    dxf.summary = "Importe les tracés d'un fichier DXF comme objets vectoriels éditables (sans "
                  "points : numérisez-les ensuite). Annulable en une étape.";
    dxf.args = {arg("file", "string", "fichier .dxf (polylignes, lignes, cercles, arcs)", true),
                arg("rgb", "string", "couleur #RRGGBB des objets (défaut #5078C8)"),
                arg("name", "string", "préfixe du nom des objets (défaut « Import DXF »)", false,
                    {}, "1 à 128 caractères")};
    dxf.example = R"({"op":"import_dxf","file":"plan.dxf"})";
    dxf.apply = import_dxf;
    out.push_back(std::move(dxf));
    out.push_back(op_add_text());
    out.push_back(op_set_text());
    out.push_back(op_transform_text_block());
    out.push_back(op_remove_text());
}

} // namespace openstitch::project_ops::detail

namespace openstitch::project_ops {

Result<TextPreview> preview_text(const document::Project& project, std::optional<ObjectId> id,
                                 std::string_view updates) {
    const auto* before = id ? project.findText(*id) : nullptr;
    if (id && !before) {
        return fail(ErrorCategory::UserInput, "Ce texte n'existe plus.");
    }
    const auto args = nlohmann::json::parse(updates, nullptr, false);
    if (!args.is_object()) {
        return fail(ErrorCategory::UserInput, "Réglages du texte invalides.");
    }
    document::TextObject text;
    std::optional<lettering::Font> font;
    try {
        if (auto st = detail::prepare_text(project, before, args, text, font); !st.ok) {
            return fail(ErrorCategory::UserInput, std::move(st.error.message));
        }
    } catch (const nlohmann::json::exception&) {
        return fail(ErrorCategory::UserInput, "Réglages du texte invalides.");
    }
    auto layout = lettering::layout_text(*font, text, lettering::layout_options_for(text));
    if (!layout) {
        return std::unexpected(layout.error());
    }
    for (auto& w : lettering::embroidery_font_warnings(*font, text)) {
        layout->warnings.push_back(std::move(w));
    }
    return TextPreview{text.origin, text.font.family, std::move(*layout)};
}

} // namespace openstitch::project_ops
