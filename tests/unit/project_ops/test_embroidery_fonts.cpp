// SPDX-License-Identifier: Apache-2.0
// Construire sa police de broderie depuis un projet, puis écrire avec (HP-TXT-002).
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <variant>

#include <nlohmann/json.hpp>

#include "openstitch/commands/transform_ops.hpp"
#include "openstitch/project_ops/embroidery_fonts.hpp"
#include "openstitch/project_ops/factory.hpp"
#include "openstitch/project_ops/operations.hpp"
#include "openstitch/stitch_generation/overrides.hpp"

using namespace openstitch;
namespace po = openstitch::project_ops;
namespace fs = std::filesystem;

namespace {

fs::path temp_dir(const std::string& name) {
    const auto dir = fs::temp_directory_path() / ("openstitch_osfont_" + name);
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

document::Project empty_project() {
    auto created = po::create_empty_project({});
    REQUIRE(created);
    return std::move(*created);
}

// Un rectangle de 6 x 20 mm posé loin de l'origine : la lettre « I » d'une police de 20 mm.
document::Project drawn_letter() {
    auto project = empty_project();
    const auto report = po::apply_operation(
        project, R"({"op":"add_shape","points_mm":[[20,10],[26,10],[26,30],[20,30]]})");
    INFO(report.to_json());
    REQUIRE(report.ok);
    REQUIRE(project.embroidery_objects.size() == 1);
    return project;
}

po::FontGlyphRequest request_for(const fs::path& font, const std::string& character) {
    po::FontGlyphRequest r;
    r.font = font;
    r.character = character;
    r.cap_height = Micrometers{20'000};
    r.bearing = Micrometers{1'000};
    return r;
}

std::string content(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

} // namespace

TEST_CASE("a digitized shape becomes a letter and can be written with", "[project_ops][osfont]") {
    const auto font = temp_dir("ecriture") / "sous-dossier" / "ma police.osfont";
    const auto source = drawn_letter();
    auto request = request_for(font, "I");
    request.author = "Zoé";
    const auto saved = po::save_font_glyph(source, request);
    INFO((saved ? std::string() : saved.error().message));
    REQUIRE(saved);
    CHECK(saved->created_font);
    CHECK_FALSE(saved->replaced);
    CHECK(saved->font_name == "ma police");
    CHECK(saved->glyphs == 1);
    CHECK(saved->advance == Micrometers{8'000}); // 6 mm + 1 mm de chaque côté

    // Deuxième lettre, dessinée deux fois plus petite : ramenée à l'échelle de la police.
    auto half = request_for(font, "l");
    half.cap_height = Micrometers{40'000};
    const auto second = po::save_font_glyph(source, half);
    REQUIRE(second);
    CHECK_FALSE(second->created_font);
    CHECK(second->glyphs == 2);
    CHECK(second->advance == Micrometers{4'000});
    const auto again = po::save_font_glyph(source, request);
    REQUIRE(again);
    CHECK(again->replaced);
    CHECK(again->glyphs == 2);

    const auto info = po::embroidery_font_info(font);
    REQUIRE(info);
    CHECK(info->characters == "Il");
    CHECK(info->author == "Zoé");
    CHECK(info->cap_height == Micrometers{20'000});

    auto project = empty_project();
    const auto u8 = font.u8string();
    const auto report = po::apply_operation(
        project, nlohmann::json{{"op", "add_text"},
                                {"text", "II"},
                                {"font_file", std::string(u8.begin(), u8.end())},
                                {"cap_height_mm", 10}}
                     .dump());
    INFO(report.to_json());
    REQUIRE(report.ok);
    REQUIRE(project.embroidery_objects.size() == 2);
    CHECK(project.embroidery_objects[0].params.index() ==
          source.embroidery_objects[0].params.index());
    const auto box = commands::objects_bounds(project, commands::all_object_ids(project));
    REQUIRE(box);
    CHECK(box->max.y.value - box->min.y.value == 10'000); // capitale de 10 mm
    CHECK(box->max.x.value - box->min.x.value == 7'000);  // chasse 4 mm + lettre de 3 mm
    CHECK(stitch_generation::effective_sequence(project));

    // Le texte reste modifiable, avec la même police.
    const auto edited = po::apply_operation(
        project, R"({"op":"set_text","text":"Ill","text_object":)" +
                     std::to_string(project.text_objects.front().id.value) + "}");
    INFO(edited.to_json());
    REQUIRE(edited.ok);
    CHECK(project.embroidery_objects.size() == 3);
}

TEST_CASE("the baseline can be above the bottom of the letter", "[project_ops][osfont]") {
    const auto font = temp_dir("ligne") / "p.osfont";
    auto request = request_for(font, "p");
    request.baseline = Micrometers{15'000}; // 5 mm de jambage
    REQUIRE(po::save_font_glyph(drawn_letter(), request));
    auto project = empty_project();
    REQUIRE(po::apply_operation(project, nlohmann::json{{"op", "add_text"},
                                                        {"text", "p"},
                                                        {"font_file", font.string()},
                                                        {"cap_height_mm", 20},
                                                        {"origin_mm", {0, 0}}}
                                             .dump())
                .ok);
    const auto box = commands::objects_bounds(project, commands::all_object_ids(project));
    REQUIRE(box);
    CHECK(box->min.y - project.text_objects.front().origin.y == Micrometers{-5'000});
}

TEST_CASE("saving a letter refuses bad input and never damages a file", "[project_ops][osfont]") {
    const auto dir = temp_dir("refus");
    const auto font = dir / "f.osfont";
    const auto source = drawn_letter();
    for (const char* character : {"", " ", "AB", "\xFF"}) {
        CHECK_FALSE(po::save_font_glyph(source, request_for(font, character)));
    }
    auto tooSmall = request_for(font, "A");
    tooSmall.cap_height = Micrometers{10};
    CHECK_FALSE(po::save_font_glyph(source, tooSmall));
    auto unknown = request_for(font, "A");
    unknown.objects = {ObjectId{987'654}};
    CHECK_FALSE(po::save_font_glyph(source, unknown));
    CHECK_FALSE(po::save_font_glyph(empty_project(), request_for(font, "A")));
    CHECK_FALSE(fs::exists(font)); // aucun refus ne laisse de fichier

    const auto other = dir / "notes.osfont";
    std::ofstream(other, std::ios::binary) << "mes notes";
    CHECK_FALSE(po::save_font_glyph(source, request_for(other, "A")));
    CHECK(content(other) == "mes notes");
    CHECK_FALSE(po::embroidery_font_info(other));
    CHECK_FALSE(po::embroidery_font_info(dir / "absente.osfont"));
}
