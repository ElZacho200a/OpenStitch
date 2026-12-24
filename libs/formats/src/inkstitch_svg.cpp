// SPDX-License-Identifier: Apache-2.0
#include "openstitch/formats/inkstitch_svg.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iterator>
#include <utility>

#include <pugixml.hpp>

#include "svg_geometry.hpp"

namespace openstitch::formats {

using namespace svg;

namespace {

constexpr std::string_view kLayerPrefix = "GlyphLayer-";
constexpr std::string_view kInkstitchNs = "http://inkstitch.org/namespace";
constexpr std::string_view kInkscapeNs = "http://www.inkscape.org/namespaces/inkscape";
constexpr int kMaxDepth = 64;

struct Command {
    std::string kind; // starting_point, ending_point, trim...
    V2 at;
};

struct Inherited {
    std::string fill{"black"};
    std::string stroke{"none"};
    double stroke_width{1.0};
};

struct Reader {
    std::string stitch_prefix{"inkstitch:"};
    std::string inkscape_prefix{"inkscape:"};
    double baseline{0.0};                              // ordonnée SVG (Y vers le bas)
    std::map<std::string, Command> commands;           // id du symbole -> commande
    std::multimap<std::string, std::string> connected; // id du tracé -> id du symbole
    std::vector<std::string> warnings;
};

// Préfixes réels des espaces de noms : rien n'oblige un fichier à employer les noms usuels.
void collect_prefixes(const pugi::xml_node& root, Reader& reader) {
    for (const auto& a : root.attributes()) {
        const std::string_view name = a.name();
        if (!name.starts_with("xmlns:")) {
            continue;
        }
        const std::string prefix = std::string(name.substr(6)) + ":";
        if (std::string_view(a.value()) == kInkstitchNs) {
            reader.stitch_prefix = prefix;
        } else if (std::string_view(a.value()) == kInkscapeNs) {
            reader.inkscape_prefix = prefix;
        }
    }
}

std::string_view local_name(const pugi::xml_node& node) {
    const std::string_view name = node.name();
    const auto colon = name.find(':');
    return colon == std::string_view::npos ? name : name.substr(colon + 1);
}

std::string label_of(const pugi::xml_node& node, const Reader& reader) {
    return node.attribute((reader.inkscape_prefix + "label").c_str()).value();
}

// Page : pixels CSS par unité de dessin (une police dessinée en millimètres a un viewBox en
// millimètres, mais ses chasses restent en pixels) et bas de la page en unités de dessin.
struct Page {
    double zoom{1.0};
    double bottom{0.0};
};

Page read_page(const pugi::xml_node& root) {
    const auto size = [&](const char* name) {
        const auto length = parse_length(root.attribute(name).value());
        return length.had_percent ? 0.0 : length.user_units;
    };
    Page page{1.0, size("height")};
    const std::string_view s = root.attribute("viewBox").value();
    std::size_t i = 0;
    double v[4]{};
    for (double& x : v) {
        skip_ws_and_commas(s, i);
        const auto n = parse_number(s, i);
        if (!n) {
            return page;
        }
        x = *n;
    }
    page.bottom = v[1] + v[3];
    // Proportions gardées (`preserveAspectRatio` par défaut) : la plus petite des deux échelles.
    const double width = size("width");
    const double height = size("height");
    if (width > 0.0 && height > 0.0 && v[2] > 0.0 && v[3] > 0.0) {
        page.zoom = std::clamp(std::min(width / v[2], height / v[3]), 1e-3, 1e3);
    }
    return page;
}

// Repère horizontal « baseline » : les guides Inkscape se mesurent depuis le bas de la page.
bool find_baseline(const pugi::xml_node& root, const Page& page, Reader& reader) {
    for (const auto& view : root.children()) {
        if (local_name(view) != "namedview") {
            continue;
        }
        for (const auto& guide : view.children()) {
            if (local_name(guide) != "guide" || label_of(guide, reader) != "baseline") {
                continue;
            }
            const std::string_view s = guide.attribute("position").value();
            std::size_t i = 0;
            const auto x = parse_number(s, i);
            skip_ws_and_commas(s, i);
            const auto y = parse_number(s, i);
            if (x && y) {
                reader.baseline = (page.bottom - *y) * page.zoom;
                return true;
            }
        }
    }
    return false;
}

Affine placed(const pugi::xml_node& node, const Affine& parent) {
    const auto t = node.attribute("transform");
    return t ? compose(parent, parse_transform(t.value())) : parent;
}

// Symboles de commande (départ, arrivée, coupe) et connecteurs qui les attachent à un tracé.
void collect_commands(const pugi::xml_node& node, const Affine& parent, Reader& reader, int depth) {
    if (depth > kMaxDepth) {
        return;
    }
    const Affine here = placed(node, parent);
    if (local_name(node) == "use") {
        auto href = node.attribute("xlink:href");
        if (!href) {
            href = node.attribute("href");
        }
        constexpr std::string_view kSymbol = "#inkstitch_";
        if (const std::string_view ref = href.value(); ref.starts_with(kSymbol)) {
            const V2 at{parse_length(node.attribute("x").value()).user_units,
                        parse_length(node.attribute("y").value()).user_units};
            reader.commands[node.attribute("id").value()] = {
                std::string(ref.substr(kSymbol.size())), here.apply_point(at)};
        }
    }
    const std::string_view from =
        node.attribute((reader.inkscape_prefix + "connection-start").c_str()).value();
    const std::string_view to =
        node.attribute((reader.inkscape_prefix + "connection-end").c_str()).value();
    if (from.size() > 1 && to.size() > 1) {
        reader.connected.emplace(to.substr(1), from.substr(1));
    }
    for (const auto& child : node.children()) {
        if (child.type() == pugi::node_element) {
            collect_commands(child, here, reader, depth + 1);
        }
    }
}

std::optional<std::array<std::uint8_t, 3>> paint(const std::string& value) {
    if (value.empty() || value == "none" || value == "transparent") {
        return std::nullopt;
    }
    // Dégradé ou motif : la couleur exacte est sans importance (un seul fil), pas son existence.
    return parse_color(value).value_or(Rgb{0, 0, 0});
}

void read_shapes(const pugi::xml_node& node, const Affine& parent, Inherited style,
                 InkstitchLayer& layer, Reader& reader, int depth) {
    if (depth > kMaxDepth) {
        return;
    }
    const std::string_view tag = local_name(node);
    // Le calque lui-même est masqué dans presque toutes les polices ; ses éléments, eux, comptent.
    if (depth > 0 && presentation(node, "display").value_or("") == "none") {
        return;
    }
    if (tag == "defs" || tag == "symbol" || tag == "clipPath" || tag == "marker") {
        return;
    }
    for (const auto& [name, field] :
         {std::pair{"fill", &style.fill}, std::pair{"stroke", &style.stroke}}) {
        if (const auto v = presentation(node, name); v && *v != "inherit") {
            *field = *v;
        }
    }
    if (const auto v = presentation(node, "stroke-width"); v && *v != "inherit") {
        style.stroke_width = parse_length(*v, style.stroke_width).user_units;
    }
    const Affine here = placed(node, parent);
    if (tag != "path") {
        for (const auto& child : node.children()) {
            if (child.type() == pugi::node_element) {
                read_shapes(child, here, style, layer, reader, depth + 1);
            }
        }
        return;
    }
    if (node.attribute((reader.inkscape_prefix + "connection-start").c_str())) {
        return; // trait de liaison d'un symbole de commande, jamais cousu
    }

    InkstitchShape shape;
    shape.id = node.attribute("id").value();
    const V2 origin{0.0, reader.baseline};
    for (const auto& sub : parse_path_data(node.attribute("d").value(), reader.warnings)) {
        shape.subpaths.push_back(
            to_geometry_path(transform_path(sub, here), kInkstitchUnitMm, origin));
    }
    if (shape.subpaths.empty()) {
        return;
    }
    shape.fill = paint(style.fill);
    shape.stroke = paint(style.stroke);
    if (shape.fill) { // un tracé ouvert se remplit comme s'il était fermé
        std::vector<geometry::Path> closed;
        for (geometry::Path sub : shape.subpaths) {
            sub.closed = true;
            if (sub.nodes.size() > 2 || sub.nodes.front().tan_out) {
                closed.push_back(std::move(sub));
            }
        }
        shape.regions = group_by_nesting(closed);
    }
    const double zoom = std::sqrt(std::abs(here.a * here.d - here.b * here.c));
    shape.stroke_width = to_micrometers(
        Millimeters{std::clamp(style.stroke_width * zoom * kInkstitchUnitMm, 0.0, 1'000.0)});
    const std::string clip = presentation(node, "clip-path").value_or("none");
    shape.clipped = !clip.empty() && clip != "none";
    for (const auto& a : node.attributes()) {
        if (const std::string_view name = a.name(); name.starts_with(reader.stitch_prefix)) {
            shape.settings[std::string(name.substr(reader.stitch_prefix.size()))] = trim(a.value());
        }
    }
    const auto [first, last] = reader.connected.equal_range(shape.id);
    for (auto it = first; it != last; ++it) {
        const auto command = reader.commands.find(it->second);
        if (command == reader.commands.end()) {
            continue;
        }
        const auto& [kind, at] = command->second;
        const DPath point{{DNode{at, false, std::nullopt, std::nullopt}}, false};
        const Vec2um where = to_geometry_path(point, kInkstitchUnitMm, origin).nodes.front().pos;
        if (kind == "starting_point") {
            shape.start_point = where;
        } else if (kind == "ending_point") {
            shape.end_point = where;
        } else if (kind == "trim") {
            shape.trim_after = true;
        }
    }
    shape.trim_after = shape.trim_after || shape.flag("trim_after", false);
    layer.shapes.push_back(std::move(shape));
}

void find_layers(const pugi::xml_node& node, const Affine& parent, InkstitchGlyphs& out,
                 Reader& reader, int depth) {
    if (depth > kMaxDepth) {
        return;
    }
    if (local_name(node) == "defs") {
        return;
    }
    if (std::string label = label_of(node, reader);
        local_name(node) == "g" && label.starts_with(kLayerPrefix)) {
        InkstitchLayer layer;
        layer.label = label.substr(kLayerPrefix.size());
        read_shapes(node, parent, {}, layer, reader, 0);
        out.layers.push_back(std::move(layer));
        return;
    }
    const Affine here = placed(node, parent);
    for (const auto& child : node.children()) {
        if (child.type() == pugi::node_element) {
            find_layers(child, here, out, reader, depth + 1);
        }
    }
}

} // namespace

std::string InkstitchShape::setting(std::string_view name) const {
    const auto it = settings.find(name);
    return it != settings.end() ? it->second : std::string();
}

bool InkstitchShape::flag(std::string_view name, bool fallback) const {
    std::string v = setting(name);
    std::ranges::transform(v, v.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (v.empty()) {
        return fallback;
    }
    return v == "true" || v == "yes" || v == "y" || v == "t" || v == "1";
}

double InkstitchShape::number(std::string_view name, double fallback) const {
    const std::string v = setting(name);
    std::size_t i = 0;
    skip_ws_and_commas(v, i);
    return parse_number(v, i).value_or(fallback);
}

Result<InkstitchGlyphs> decode_inkstitch_glyphs(std::span<const std::uint8_t> bytes) {
    pugi::xml_document doc;
    if (const auto parsed =
            doc.load_buffer(bytes.data(), bytes.size(), pugi::parse_default, pugi::encoding_utf8);
        !parsed) {
        return fail(ErrorCategory::InvalidFile, "SVG invalide (XML mal formé)",
                    parsed.description());
    }
    const pugi::xml_node root = doc.document_element();
    if (local_name(root) != "svg") {
        return fail(ErrorCategory::InvalidFile, "Aucun élément racine <svg> trouvé");
    }
    Reader reader;
    collect_prefixes(root, reader);
    InkstitchGlyphs out;
    const Page page = read_page(root);
    const Affine base{page.zoom, 0.0, 0.0, page.zoom, 0.0, 0.0};
    out.has_baseline = find_baseline(root, page, reader);
    collect_commands(root, base, reader, 0);
    find_layers(root, base, out, reader, 0);
    if (out.layers.empty()) {
        return fail(ErrorCategory::UnsupportedFormat,
                    "Ce SVG n'est pas une police Ink/Stitch : aucun calque « GlyphLayer- ».");
    }
    out.warnings = std::move(reader.warnings);
    return out;
}

Result<InkstitchGlyphs> read_inkstitch_glyphs(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return fail(ErrorCategory::UserInput, "Fichier SVG de la police introuvable ou illisible.");
    }
    const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(file)),
                                          std::istreambuf_iterator<char>());
    return decode_inkstitch_glyphs(bytes);
}

} // namespace openstitch::formats
