// SPDX-License-Identifier: Apache-2.0
#include "openstitch/formats/svg_import.hpp"

#include <pugixml.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "openstitch/geometry/polyline.hpp"
#include "svg_geometry.hpp"

namespace openstitch::formats {

using namespace svg;

namespace {

// --- Contexte de parcours récursif du DOM -------------------------------

struct ParseContext {
    // Un groupe par élément de forme top-level (<path>/<rect>/<circle>/...),
    // DÉJÀ transformé en unités utilisateur globales. Un <path> peut
    // contenir PLUSIEURS sous-tracés dans un même groupe (plusieurs M...Z --
    // c'est exactement le cas où la reconstruction extérieur/trous a un
    // sens) ; toute autre forme ne produit jamais qu'un seul sous-tracé par
    // groupe. Regroupement PAR ÉLÉMENT (jamais global) : deux <path>
    // distincts qui se chevauchent ne sont volontairement PAS analysés pour
    // une relation trou/extérieur entre eux (§ portée "basique", cf. doc de
    // svg_import.hpp).
    std::vector<std::vector<DPath>> shapeGroups;
    // Apparence résolue de chaque groupe (même indice que `shapeGroups`).
    std::vector<SvgShapeStyle> shapeStyles;
    // Épaisseur du trait en unités utilisateur globales, convertie en µm par `decode_svg` une
    // fois l'échelle du document connue (même indice).
    std::vector<double> strokeWidthsUserUnits;
    std::vector<std::string> warnings;
    // HP-FMT-014 : éléments portant un `id` (cibles de <use>), et profondeur de <use> en cours
    // (garde contre les références circulaires).
    std::map<std::string, pugi::xml_node> ids;
    int useDepth{0};
};

void collect_ids(const pugi::xml_node& node, ParseContext& ctx) {
    for (const auto& child : node.children()) {
        if (child.type() != pugi::node_element)
            continue;
        if (const auto id = child.attribute("id"); id && !ctx.ids.contains(id.value())) {
            ctx.ids.emplace(id.value(), child);
        }
        collect_ids(child, ctx);
    }
}

// `style="...;display:none;..."` : même effet que l'attribut `display`.
bool style_hides(const pugi::xml_node& node) {
    const auto style = node.attribute("style");
    if (!style)
        return false;
    std::string text = style.value();
    text.erase(
        std::remove_if(text.begin(), text.end(), [](unsigned char c) { return std::isspace(c); }),
        text.end());
    return text.find("display:none") != std::string::npos;
}

void warn_unsupported(ParseContext& ctx, const pugi::xml_node& node) {
    const std::string_view name = node.name();
    static const std::vector<std::string_view> kNoisy = {
        "defs", "title", "desc", "metadata", "sodipodi:namedview", "style", "namedview"};
    for (const auto& n : kNoisy) {
        if (name == n)
            return; // définitions/métadonnées : jamais un manque visible, pas de diagnostic
    }
    std::string message = "élément SVG non pris en charge ignoré : <" + std::string(name) + ">";
    if (const auto id = node.attribute("id"); id) {
        message += " (id=\"" + std::string(id.value()) + "\")";
    }
    ctx.warnings.push_back(std::move(message));
}

// --- Apparence (remplissage, trait, opacité) héritée le long de l'arbre ---------------------

struct StyleState {
    std::string fill{"black"}; // valeur SVG brute : couleur, url(#id) ou none
    std::string stroke{"none"};
    double strokeWidth{1.0}; // unités utilisateur, avant transformation
    double opacity{1.0};     // produit des `opacity` des ancêtres et de l'élément
    double fillOpacity{1.0};
    double strokeOpacity{1.0};
    bool hidden{false}; // visibility:hidden
    std::string group;
};

double parse_fraction(const std::string& raw, double fallback) {
    std::size_t i = 0;
    const auto v = parse_number(raw, i);
    if (!v)
        return fallback;
    const bool percent = i < raw.size() && raw[i] == '%';
    return std::clamp(percent ? *v / 100.0 : *v, 0.0, 1.0);
}

// Peinture -> aplat : couleur directe, ou moyenne des arrêts d'un dégradé (`href` suivi pour
// les dégradés qui héritent leurs arrêts). `none` ou référence inconnue -> absent.
std::optional<Rgb> resolve_paint(const std::string& paint, const ParseContext& ctx) {
    if (paint.empty() || paint == "none" || paint == "transparent")
        return std::nullopt;
    if (!paint.starts_with("url(")) {
        return parse_color(paint);
    }
    const auto hash = paint.find('#');
    const auto close = paint.find(')');
    if (hash == std::string::npos || close == std::string::npos || close < hash)
        return std::nullopt;
    std::string id = trim(std::string_view(paint).substr(hash + 1, close - hash - 1));
    for (int depth = 0; depth < 8; ++depth) {
        const auto it = ctx.ids.find(id);
        if (it == ctx.ids.end())
            return std::nullopt;
        double sum[3] = {0.0, 0.0, 0.0};
        int count = 0;
        for (const auto& stop : it->second.children("stop")) {
            if (const auto color = presentation(stop, "stop-color")) {
                if (const auto rgb = parse_color(*color)) {
                    for (int k = 0; k < 3; ++k)
                        sum[k] += (*rgb)[k];
                    ++count;
                }
            }
        }
        if (count > 0) {
            Rgb out{};
            for (int k = 0; k < 3; ++k)
                out[k] = static_cast<std::uint8_t>(std::lround(sum[k] / count));
            return out;
        }
        auto href = it->second.attribute("href");
        if (!href)
            href = it->second.attribute("xlink:href");
        const std::string_view ref = href ? std::string_view(href.value()) : std::string_view();
        if (ref.size() < 2 || ref.front() != '#')
            return std::nullopt;
        id = std::string(ref.substr(1));
    }
    return std::nullopt;
}

StyleState inherit_style(const StyleState& parent, const pugi::xml_node& node) {
    StyleState s = parent;
    const auto take = [&](std::string_view name, std::string& field) {
        if (const auto v = presentation(node, name); v && *v != "inherit")
            field = *v;
    };
    take("fill", s.fill);
    take("stroke", s.stroke);
    if (const auto v = presentation(node, "stroke-width"); v && *v != "inherit")
        s.strokeWidth = parse_length(*v, s.strokeWidth).user_units;
    if (const auto v = presentation(node, "fill-opacity"); v && *v != "inherit")
        s.fillOpacity = parse_fraction(*v, s.fillOpacity);
    if (const auto v = presentation(node, "stroke-opacity"); v && *v != "inherit")
        s.strokeOpacity = parse_fraction(*v, s.strokeOpacity);
    if (const auto v = presentation(node, "opacity"))
        s.opacity *= parse_fraction(*v, 1.0);
    if (const auto v = presentation(node, "visibility"); v && *v != "inherit")
        s.hidden = (*v == "hidden" || *v == "collapse");
    if (std::string_view(node.name()) == "g") {
        if (const auto id = node.attribute("id"); id)
            s.group = id.value();
    }
    return s;
}

void add_shape(ParseContext& ctx, std::vector<DPath> group, const Affine& transform,
               const StyleState& style, const pugi::xml_node& node) {
    if (style.hidden)
        return;
    SvgShapeStyle out;
    out.fill = resolve_paint(style.fill, ctx);
    out.stroke = resolve_paint(style.stroke, ctx);
    out.fill_opacity = style.opacity * style.fillOpacity;
    out.stroke_opacity = style.opacity * style.strokeOpacity;
    out.layer = ctx.shapeGroups.size();
    out.group = style.group;
    if (const auto id = node.attribute("id"); id)
        out.element_id = id.value();
    // Échelle moyenne de la transformation (racine du déterminant) appliquée à l'épaisseur.
    const double scale = std::sqrt(std::abs(transform.a * transform.d - transform.b * transform.c));
    ctx.shapeGroups.push_back(std::move(group));
    ctx.shapeStyles.push_back(std::move(out));
    ctx.strokeWidthsUserUnits.push_back(std::max(0.0, style.strokeWidth * scale));
}

void walk(const pugi::xml_node& node, const Affine& parentTransform, const StyleState& parentStyle,
          ParseContext& ctx);

void walk_children(const pugi::xml_node& node, const Affine& transform, const StyleState& style,
                   ParseContext& ctx) {
    for (const auto& child : node.children()) {
        if (child.type() == pugi::node_element)
            walk(child, transform, style, ctx);
    }
}

double attr_len(const pugi::xml_node& node, const char* name, double fallback = 0.0) {
    const auto a = node.attribute(name);
    if (!a)
        return fallback;
    return parse_length(a.value(), fallback).user_units;
}

void walk(const pugi::xml_node& node, const Affine& parentTransform, const StyleState& parentStyle,
          ParseContext& ctx) {
    const std::string_view tag = node.name();
    const StyleState style = inherit_style(parentStyle, node);
    Affine transform = parentTransform;
    if (const auto t = node.attribute("transform"); t) {
        transform = compose(parentTransform, parse_transform(t.value()));
    }
    // `display="none"` : élément explicitement masqué, jamais importé (mais
    // pas non plus un diagnostic -- c'est une intention normale de l'auteur,
    // pas une fonctionnalité manquante).
    if (const auto display = node.attribute("display");
        (display && std::string_view(display.value()) == "none") || style_hides(node)) {
        return;
    }
    // <defs> et <symbol> ne se rendent pas directement : seul un <use> les instancie.
    if (tag == "defs" || tag == "symbol" || tag == "clipPath" || tag == "mask" ||
        tag == "pattern" || tag == "marker") {
        return;
    }
    if (tag == "use") {
        auto href = node.attribute("href");
        if (!href)
            href = node.attribute("xlink:href");
        const std::string_view ref = href ? std::string_view(href.value()) : std::string_view();
        if (ref.size() < 2 || ref.front() != '#') {
            ctx.warnings.push_back("<use> : référence externe ou absente ignorée");
            return;
        }
        const auto it = ctx.ids.find(std::string(ref.substr(1)));
        if (it == ctx.ids.end() || ctx.useDepth >= 16) {
            ctx.warnings.push_back("<use> : cible introuvable ou récursive (" + std::string(ref) +
                                   ")");
            return;
        }
        const Affine shift{1.0, 0.0, 0.0, 1.0, attr_len(node, "x"), attr_len(node, "y")};
        const Affine placed = compose(transform, shift);
        ++ctx.useDepth;
        if (std::string_view(it->second.name()) == "symbol") {
            walk_children(it->second, placed, style, ctx);
        } else {
            walk(it->second, placed, style, ctx);
        }
        --ctx.useDepth;
        return;
    }

    if (tag == "svg" || tag == "g" || tag == "a") {
        walk_children(node, transform, style, ctx);
        return;
    }
    if (tag == "path") {
        const auto d = node.attribute("d");
        if (!d)
            return;
        auto subpaths = parse_path_data(d.value(), ctx.warnings);
        if (subpaths.empty())
            return;
        std::vector<DPath> group;
        group.reserve(subpaths.size());
        for (auto& sp : subpaths)
            group.push_back(transform_path(sp, transform));
        add_shape(ctx, std::move(group), transform, style, node);
        return;
    }
    if (tag == "rect") {
        const double x = attr_len(node, "x");
        const double y = attr_len(node, "y");
        const double w = attr_len(node, "width");
        const double h = attr_len(node, "height");
        if (w <= 0.0 || h <= 0.0)
            return;
        if (node.attribute("rx") || node.attribute("ry")) {
            ctx.warnings.push_back("<rect> : coins arrondis (rx/ry) aplatis en rectangle droit");
        }
        add_shape(ctx, {transform_path(rect_shape(x, y, w, h), transform)}, transform, style, node);
        return;
    }
    if (tag == "circle") {
        const double cx = attr_len(node, "cx");
        const double cy = attr_len(node, "cy");
        const double r = attr_len(node, "r");
        if (r <= 0.0)
            return;
        add_shape(ctx, {transform_path(ellipse_shape({cx, cy}, r, r), transform)}, transform, style,
                  node);
        return;
    }
    if (tag == "ellipse") {
        const double cx = attr_len(node, "cx");
        const double cy = attr_len(node, "cy");
        const double rx = attr_len(node, "rx");
        const double ry = attr_len(node, "ry");
        if (rx <= 0.0 || ry <= 0.0)
            return;
        add_shape(ctx, {transform_path(ellipse_shape({cx, cy}, rx, ry), transform)}, transform,
                  style, node);
        return;
    }
    if (tag == "line") {
        DPath path;
        path.closed = false;
        path.nodes = {
            DNode{{attr_len(node, "x1"), attr_len(node, "y1")}, false, std::nullopt, std::nullopt},
            DNode{{attr_len(node, "x2"), attr_len(node, "y2")}, false, std::nullopt, std::nullopt}};
        add_shape(ctx, {transform_path(path, transform)}, transform, style, node);
        return;
    }
    if (tag == "polyline" || tag == "polygon") {
        const auto points = node.attribute("points");
        if (!points)
            return;
        auto path = polyline_shape(points.value(), /*close=*/tag == "polygon", ctx.warnings);
        if (path.nodes.size() < 2)
            return;
        add_shape(ctx, {transform_path(path, transform)}, transform, style, node);
        return;
    }
    warn_unsupported(ctx, node);
}

} // namespace

Result<SvgImportResult> decode_svg(std::span<const std::uint8_t> bytes) {
    pugi::xml_document doc;
    const auto parseResult =
        doc.load_buffer(bytes.data(), bytes.size(), pugi::parse_default, pugi::encoding_utf8);
    if (!parseResult) {
        return fail(ErrorCategory::InvalidFile, "SVG invalide (XML mal formé)",
                    parseResult.description());
    }
    const pugi::xml_node root = doc.child("svg");
    if (!root) {
        return fail(ErrorCategory::InvalidFile, "Aucun élément racine <svg> trouvé");
    }

    // --- Taille physique et système d'unités utilisateur (cf. doc de
    // svg_import.hpp pour les 3 cas couverts) --------------------------
    const auto widthAttr = root.attribute("width");
    const auto heightAttr = root.attribute("height");
    const auto viewBoxAttr = root.attribute("viewBox");

    double vbMinX = 0.0, vbMinY = 0.0, vbWidth = 0.0, vbHeight = 0.0;
    bool haveViewBox = false;
    if (viewBoxAttr) {
        const std::string_view vb = viewBoxAttr.value();
        std::size_t i = 0;
        const auto a = [&] {
            skip_ws_and_commas(vb, i);
            return parse_number(vb, i);
        };
        const auto x0 = a(), y0 = a(), w0 = a(), h0 = a();
        if (x0 && y0 && w0 && h0 && *w0 > 0.0 && *h0 > 0.0) {
            vbMinX = *x0;
            vbMinY = *y0;
            vbWidth = *w0;
            vbHeight = *h0;
            haveViewBox = true;
        }
    }

    const ParsedLength widthLen = widthAttr ? parse_length(widthAttr.value()) : ParsedLength{};
    const ParsedLength heightLen = heightAttr ? parse_length(heightAttr.value()) : ParsedLength{};
    const bool haveWidth = widthAttr && !widthLen.had_percent && widthLen.user_units > 0.0;
    const bool haveHeight = heightAttr && !heightLen.had_percent && heightLen.user_units > 0.0;

    double userUnitsWidth, userUnitsHeight; // étendue du contenu, en unités utilisateur (== espace
                                            // des coordonnées de `d`)
    double physicalWidthUserUnits; // largeur physique CIBLE, dans la MÊME base (userUnits == px
                                   // @96dpi)
    if (haveViewBox) {
        userUnitsWidth = vbWidth;
        userUnitsHeight = vbHeight;
        physicalWidthUserUnits =
            haveWidth ? widthLen.user_units
                      : (haveHeight ? heightLen.user_units * (vbWidth / vbHeight) : vbWidth);
    } else if (haveWidth && haveHeight) {
        // Pas de viewBox : les coordonnées du fichier sont directement dans
        // l'unité déclarée par width/height (cas courant des SVG générés
        // simplement, ex. exports de script) -- userUnits == cette unité.
        userUnitsWidth = widthLen.user_units;
        userUnitsHeight = heightLen.user_units;
        physicalWidthUserUnits = userUnitsWidth;
    } else {
        // Ni viewBox ni taille exploitable : repli sur la boîte englobante
        // du contenu, calculée après le parcours (cf. plus bas). 96 px/pouce
        // par défaut (valeur normative), 1 unité utilisateur == 1 px.
        userUnitsWidth = 0.0; // recalculé après coup
        userUnitsHeight = 0.0;
        physicalWidthUserUnits = 0.0;
    }

    // --- Parcours du DOM : accumule tous les sous-tracés en unités
    // utilisateur (espace du viewBox, ou espace direct de `d` si pas de
    // viewBox -- la Affine identité initiale ne fait aucune distinction,
    // c'est la conversion finale ci-dessous qui applique l'échelle et le
    // centrage). ----------------------------------------------------------
    ParseContext ctx;
    collect_ids(root, ctx);
    walk_children(root, Affine{}, inherit_style(StyleState{}, root), ctx);

    if (userUnitsWidth <= 0.0 || userUnitsHeight <= 0.0) {
        double minX = std::numeric_limits<double>::max(), minY = std::numeric_limits<double>::max();
        double maxX = std::numeric_limits<double>::lowest(),
               maxY = std::numeric_limits<double>::lowest();
        for (const auto& group : ctx.shapeGroups) {
            for (const auto& p : group) {
                for (const auto& n : p.nodes) {
                    minX = std::min(minX, n.pos.x);
                    maxX = std::max(maxX, n.pos.x);
                    minY = std::min(minY, n.pos.y);
                    maxY = std::max(maxY, n.pos.y);
                }
            }
        }
        if (minX > maxX) {
            return fail(ErrorCategory::UserInput, "Aucune géométrie exploitable dans ce SVG");
        }
        vbMinX = minX;
        vbMinY = minY;
        userUnitsWidth = maxX - minX;
        userUnitsHeight = maxY - minY;
        physicalWidthUserUnits = userUnitsWidth;
        haveViewBox = true; // réutilise le même chemin de centrage ci-dessous
    }

    // mm par unité utilisateur : physicalWidthUserUnits est déjà en "unités
    // utilisateur == px @96dpi" (cf. parse_length) -- convertit vers mm.
    constexpr double kMmPerUserUnit96dpi = 25.4 / 96.0;
    const double scaleUserUnitsToMm =
        (physicalWidthUserUnits / userUnitsWidth) * kMmPerUserUnit96dpi;

    const V2 center{vbMinX + userUnitsWidth * 0.5, vbMinY + userUnitsHeight * 0.5};

    // Par groupe (== par élément SVG top-level) : les sous-tracés FERMÉS
    // sont reconstruits en hiérarchie extérieur/trous (`group_by_nesting`,
    // qui préserve les tangentes -- jamais `geometry::clean_to_path_sets`,
    // qui les détruit purement et simplement en passant par Clipper2). Les
    // sous-tracés OUVERTS (une simple ligne/courbe, jamais une surface)
    // deviennent chacun leur propre PathSet sans trou, sans passer par
    // aucune reconstruction de hiérarchie (qui ne fait sens que pour une
    // surface fermée).
    std::vector<geometry::PathSet> objects;
    std::vector<SvgShapeStyle> styles;
    for (std::size_t g = 0; g < ctx.shapeGroups.size(); ++g) {
        const auto& group = ctx.shapeGroups[g];
        SvgShapeStyle style = ctx.shapeStyles[g];
        style.stroke_width =
            to_micrometers(Millimeters{ctx.strokeWidthsUserUnits[g] * scaleUserUnitsToMm});
        const std::size_t before = objects.size();
        std::vector<geometry::Path> closed;
        for (const auto& p : group) {
            if (p.nodes.size() < 2)
                continue;
            geometry::Path converted = to_geometry_path(p, scaleUserUnitsToMm, center);
            if (converted.closed) {
                closed.push_back(std::move(converted));
            } else {
                objects.push_back(geometry::PathSet{std::move(converted), {}});
            }
        }
        if (!closed.empty()) {
            auto nested = group_by_nesting(closed);
            for (auto& ps : nested)
                objects.push_back(std::move(ps));
        }
        styles.insert(styles.end(), objects.size() - before, style);
    }
    if (objects.empty()) {
        return fail(ErrorCategory::UserInput, "Aucune géométrie exploitable dans ce SVG");
    }

    SvgImportResult result;
    result.objects = std::move(objects);
    result.styles = std::move(styles);
    result.view_width = to_micrometers(Millimeters{userUnitsWidth * scaleUserUnitsToMm});
    result.view_height = to_micrometers(Millimeters{userUnitsHeight * scaleUserUnitsToMm});
    result.warnings = std::move(ctx.warnings);
    return result;
}

Result<SvgImportResult> read_svg_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return fail(ErrorCategory::UserInput,
                    "Fichier introuvable ou illisible : " + path.string());
    }
    std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(file)),
                                    std::istreambuf_iterator<char>());
    return decode_svg(bytes);
}

} // namespace openstitch::formats
