// SPDX-License-Identifier: Apache-2.0
// Import des polices Ink/Stitch (HP-TXT-015). Les polices de ces tests sont fabriquées ici.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <variant>

#include <nlohmann/json.hpp>

#include "openstitch/formats/inkstitch_svg.hpp"
#include "openstitch/lettering/embroidery_font.hpp"
#include "openstitch/project_ops/factory.hpp"
#include "openstitch/project_ops/font_import.hpp"
#include "openstitch/project_ops/operations.hpp"
#include "openstitch/stitch_generation/overrides.hpp"

using namespace openstitch;
namespace po = openstitch::project_ops;
namespace fs = std::filesystem;
using nlohmann::json;

namespace {

fs::path fresh_dir(const std::string& name) {
    const auto dir = fs::temp_directory_path() / ("openstitch_inkfont_" + name);
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

void write(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

std::string content(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::string layer(const std::string& name, const std::string& body) {
    return "<g inkscape:label=\"GlyphLayer-" + name + "\" style=\"display:none\">" + body + "</g>";
}

// Page de 100 unités, ligne de base à 20 du bas (y = 80 dans le SVG).
std::string page(const std::string& body,
                 const std::string& root = "width=\"100\" height=\"100\"") {
    return "<svg xmlns=\"http://www.w3.org/2000/svg\" "
           "xmlns:inkscape=\"http://www.inkscape.org/namespaces/inkscape\" "
           "xmlns:sodipodi=\"http://sodipodi.sourceforge.net/DTD/sodipodi-0.dtd\" "
           "xmlns:xlink=\"http://www.w3.org/1999/xlink\" "
           "xmlns:inkstitch=\"http://inkstitch.org/namespace\" " +
           root +
           "><sodipodi:namedview><sodipodi:guide position=\"0,20\" orientation=\"0,1\" "
           "inkscape:label=\"baseline\"/></sodipodi:namedview>" +
           body + "</svg>";
}

const std::string kStroke = "style=\"fill:none;stroke:#000000\" ";
// « I » de 60 unités : le barreau est écrit AVANT les rails, et le second rail est à l'envers.
const std::string kSatinI =
    "<path " + kStroke +
    "d=\"M 5,50 H 25 M 10,20 V 80 M 20,80 V 20\" inkstitch:satin_column=\"True\" "
    "inkstitch:zigzag_spacing_mm=\"0.5\" inkstitch:pull_compensation_mm=\"0.2\" "
    "inkstitch:center_walk_underlay=\"True\"/>";

json metadata() {
    return {{"name", "Essai été"},
            {"font_license", "SIL Open Font License v1.1"},
            {"original_font", "Modèle"},
            {"default_variant", "ltr"},
            {"size", 15},
            {"min_scale", 0.5},
            {"max_scale", 2},
            {"horiz_adv_x", {{"I", 30}}},
            {"horiz_adv_x_default", nullptr},
            {"horiz_adv_x_space", 20},
            {"kerning_pairs", {{"I l", 4}, {"Il", 9}, {"lI", -2}, {"I Z", 3}}}};
}

fs::path make_font(const std::string& name, const std::string& svg, const json& meta) {
    const auto dir = fresh_dir(name);
    write(dir / "font.json", meta.dump());
    write(dir / "ltr.svg", svg);
    return dir;
}

lettering::EmbroideryFont load(const fs::path& path) {
    const auto font = lettering::parse_embroidery_font(content(path));
    INFO((font ? std::string() : font.error().message));
    REQUIRE(font);
    return *font;
}

double mm(Micrometers v) {
    return to_millimeters(v).value;
}
bool near(double a, double b, double tolerance = 0.02) {
    return std::abs(a - b) <= tolerance;
}

constexpr double kUnit = formats::kInkstitchUnitMm;

} // namespace

TEST_CASE("an Ink/Stitch font becomes a usable embroidery font", "[project_ops][inkstitch]") {
    const std::string line = "<path " + kStroke +
                             "d=\"M 5,20 V 80\" inkstitch:running_stitch_length_mm=\"1.5\" "
                             "inkstitch:bean_stitch_repeats=\"1\"/>";
    const std::string cross = "<path style=\"fill:#000000\" d=\"M 0,0 H 9 V 9 Z\" "
                              "inkstitch:fill_method=\"cross_stitch\"/>";
    const auto dir = make_font("complet",
                               page(layer("I", kSatinI) + layer("l", line) + layer("x", cross) +
                                    layer("é", line) + layer(".notdef", line)),
                               metadata());
    const auto out = dir / "sortie" / "essai.osfont";
    const auto report = po::import_inkstitch_font({.source = dir, .output = out, .replace = false});
    INFO((report ? std::string() : report.error().message));
    REQUIRE(report);
    CHECK(report->glyphs == 3);
    CHECK(report->skipped == 1);
    CHECK(report->skipped_characters == "x");
    REQUIRE(report->notes.size() == 1);
    CHECK(report->notes[0].find("point de croix") != std::string::npos);

    const auto font = load(out);
    CHECK(font.name == "Essai été");
    CHECK(font.license == "SIL Open Font License v1.1");
    CHECK(font.author.find("Modèle") != std::string::npos);
    CHECK(near(mm(font.cap_height), 60 * kUnit));
    CHECK(near(mm(font.min_cap_height), 30 * kUnit));
    CHECK(near(mm(font.max_cap_height), 120 * kUnit));
    CHECK(near(mm(font.space_advance), 20 * kUnit));
    // « A B » prime sur « AB », positif = rapproché, et les lettres absentes sont ignorées.
    REQUIRE(font.kerning.size() == 2);
    CHECK(near(mm(font.kerning.at({U'I', U'l'})), -4 * kUnit));
    CHECK(near(mm(font.kerning.at({U'l', U'I'})), 2 * kUnit));

    const auto& capital = font.glyphs.at(U'I');
    CHECK(near(mm(capital.advance), 30 * kUnit));
    REQUIRE(capital.objects.embroideries.size() == 1);
    const auto& satin =
        std::get<document::SatinParams>(capital.objects.embroideries.front().params);
    CHECK(satin.density == Micrometers{500});
    CHECK(satin.pull_compensation == Micrometers{200});
    CHECK(satin.center_underlay);
    CHECK_FALSE(satin.underlay_edge);
    CHECK(satin.continuous);
    // Le tracé horizontal est bien le barreau : les deux rails sont verticaux, dans le même sens.
    REQUIRE(satin.rungs.size() == 3);
    for (const auto& rung : satin.rungs) {
        CHECK(near(mm(rung.a.x), 10 * kUnit));
        CHECK(near(mm(rung.b.x), 20 * kUnit));
        CHECK(near(mm(rung.a.y), mm(rung.b.y)));
    }
    CHECK(near(mm(satin.rungs[0].a.y), 60 * kUnit)); // haut de la lettre, au-dessus de la base
    CHECK(near(mm(satin.rungs[1].a.y), 30 * kUnit));
    CHECK(near(mm(satin.rungs[2].a.y), 0.0));

    const auto& run = std::get<document::RunningStitchParams>(
        font.glyphs.at(U'l').objects.embroideries.front().params);
    CHECK(run.stitch_length == Micrometers{1'500});
    CHECK(run.style == document::RunningStyle::Bean);
    CHECK(near(mm(font.glyphs.at(U'l').advance), 5 * kUnit)); // sans chasse : bord droit du dessin

    // La lettre se coud, à une autre taille aussi.
    auto project = po::create_empty_project({});
    REQUIRE(project);
    const auto u8 = out.u8string();
    const auto written =
        po::apply_operation(*project, json{{"op", "add_text"},
                                           {"text", "Il é"},
                                           {"font_file", std::string(u8.begin(), u8.end())},
                                           {"cap_height_mm", 10}}
                                          .dump());
    INFO(written.to_json());
    REQUIRE(written.ok);
    CHECK(project->embroidery_objects.size() == 3);
    const auto sequence = stitch_generation::effective_sequence(*project);
    REQUIRE(sequence);
    CHECK(sequence->commands.size() > 40);
}

TEST_CASE("an imported font is never overwritten silently", "[project_ops][inkstitch]") {
    auto meta = metadata();
    meta["font_license"] = "CC BY-NC-SA 4.0";
    const auto dir = make_font("deja", page(layer("I", kSatinI)), meta);
    const auto out = dir / "essai.osfont";
    const auto first = po::import_inkstitch_font({.source = dir / "font.json", .output = out});
    REQUIRE(first);
    CHECK_FALSE(first->already_present);
    CHECK(std::ranges::any_of(first->notes, [](const std::string& n) {
        return n.find("commercial interdit") != std::string::npos;
    }));
    const auto before = content(out);

    write(dir / "ltr.svg", page(layer("I", kSatinI) + layer("H", kSatinI)));
    const auto again = po::import_inkstitch_font({.source = dir, .output = out});
    REQUIRE(again);
    CHECK(again->already_present);
    CHECK(again->glyphs == 1);
    CHECK(content(out) == before);
    const auto replaced =
        po::import_inkstitch_font({.source = dir, .output = out, .replace = true});
    REQUIRE(replaced);
    CHECK(replaced->glyphs == 2);

    // Un fichier qui n'est pas une police n'est pas pris pour une police déjà importée.
    write(out, "autre chose");
    CHECK_FALSE(po::import_inkstitch_font({.source = dir, .output = out}));
    CHECK(content(out) == "autre chose");
}

TEST_CASE("fonts that cannot be reproduced are refused with a reason", "[project_ops][inkstitch]") {
    const auto refused = [](const fs::path& source, const std::string& reason) {
        const auto out = source.parent_path() / "openstitch_inkfont_refus.osfont";
        fs::remove(out);
        const auto report = po::import_inkstitch_font({.source = source, .output = out});
        REQUIRE_FALSE(report);
        INFO(report.error().message);
        CHECK(report.error().message.find(reason) != std::string::npos);
        CHECK_FALSE(fs::exists(out));
    };
    const std::string fill = "<path style=\"fill:#000000\" d=\"M 0,0 H 9 V 9 Z\" ";
    refused(make_font("tartan", page(layer("A", fill + "inkstitch:fill_method=\"tartan_fill\"/>")),
                      metadata()),
            "tartan");
    refused(
        make_font("arabe",
                  page(layer("ب.init", kSatinI) + layer("ب.fina", kSatinI) + layer("1", kSatinI)),
                  metadata()),
        "arabe");
    refused(make_font("casse", "<svg", metadata()), "XML");
    refused(make_font("dessin", page("<path d=\"M 0,0 H 9\"/>"), metadata()), "GlyphLayer");
    refused(fresh_dir("vide"), "font.json");
    const auto unreadable = fresh_dir("illisible");
    write(unreadable / "font.json", "{");
    refused(unreadable, "illisible");
    const auto empty = fresh_dir("sans_svg");
    write(empty / "font.json", metadata().dump());
    refused(empty, "SVG");
}

TEST_CASE("a font folder collection is listed", "[project_ops][inkstitch]") {
    const auto dir = fresh_dir("collection");
    for (const auto* name : {"b", "a"}) {
        write(dir / "src" / name / "font.json", metadata().dump());
    }
    const auto fonts = po::find_inkstitch_fonts(dir);
    REQUIRE(fonts.size() == 2);
    CHECK(fonts[0].filename() == "a");
    CHECK(po::find_inkstitch_fonts(dir / "src" / "b").size() == 1);
    CHECK(po::is_inkstitch_font(dir / "src" / "b" / "font.json"));
    CHECK_FALSE(po::is_inkstitch_font(dir));
}

TEST_CASE("Ink/Stitch layers keep their page scale, commands and hidden parts",
          "[formats][inkstitch]") {
    const auto decode = [](const std::string& svg) {
        const auto read = formats::decode_inkstitch_glyphs(
            {reinterpret_cast<const std::uint8_t*>(svg.data()), svg.size()});
        INFO((read ? std::string() : read.error().message));
        REQUIRE(read);
        return *read;
    };
    const std::string body =
        "<path id=\"t\" " + kStroke +
        "d=\"M 5,20 V 80\" inkstitch:trim_after=\"True\"/>"
        "<path style=\"display:none;stroke:#000000\" d=\"M 0,0 H 9\"/>"
        "<use id=\"c\" xlink:href=\"#inkstitch_starting_point\" x=\"5\" y=\"80\"/>"
        "<path d=\"M 5,80 H 6\" inkscape:connection-start=\"#c\" inkscape:connection-end=\"#t\"/>";
    const auto plain = decode(page(layer("I", body)));
    CHECK(plain.has_baseline);
    REQUIRE(plain.layers.size() == 1);
    REQUIRE(plain.layers[0].shapes.size() == 1); // ni le tracé masqué, ni le connecteur
    const auto& shape = plain.layers[0].shapes[0];
    CHECK(shape.trim_after);
    CHECK_FALSE(shape.fill);
    REQUIRE(shape.start_point);
    CHECK(near(mm(shape.start_point->x), 5 * kUnit));
    CHECK(near(mm(shape.start_point->y), 0.0));
    CHECK(near(mm(shape.subpaths[0].nodes[0].pos.y), 60 * kUnit));

    // Dessin en millimètres : une unité de page vaut un millimètre.
    const auto metric =
        decode(page(layer("I", body), "width=\"100mm\" height=\"100mm\" viewBox=\"0 0 100 100\""));
    CHECK(near(mm(metric.layers[0].shapes[0].subpaths[0].nodes[0].pos.y), 60.0));
    // Page décalée : le bas de la page suit l'origine du viewBox.
    const auto shifted =
        decode(page(layer("I", body), "width=\"100\" height=\"100\" viewBox=\"0 10 100 100\""));
    CHECK(near(mm(shifted.layers[0].shapes[0].subpaths[0].nodes[0].pos.y), 70 * kUnit));
}
