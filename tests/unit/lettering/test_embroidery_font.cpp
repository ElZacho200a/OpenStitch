// SPDX-License-Identifier: Apache-2.0
// Polices de broderie `.osfont` (HP-TXT-002) : lecture, mise en page et points des lettres déjà
// numérisées, puis acceptation des deux polices livrées.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <numbers>
#include <set>
#include <variant>

#include "openstitch/commands/transform_ops.hpp"
#include "openstitch/lettering/embroidery_font.hpp"
#include "openstitch/stitch_generation/overrides.hpp"
#include "test_support.hpp"

using namespace lettering_test;

namespace {

const lettering::Font& satin_font() {
    return font("OpenStitchSatin.osfont");
}
const lettering::Font& thread_font() {
    return font("OpenStitchFil.osfont");
}

std::string file_text(const std::string& name) {
    std::ifstream in(std::string(OPENSTITCH_FONT_DIR) + "/" + name, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

lettering::TextBuild build(const lettering::Font& f, const document::TextObject& t) {
    IdGenerator<ObjectId> ids;
    ids.reset(100);
    auto built = lettering::build_text_objects(f, t, ids);
    REQUIRE(built.has_value());
    return std::move(*built);
}

document::Project project_of(const document::TextObject& t, const lettering::TextBuild& built) {
    document::Project project;
    project.text_objects.push_back(t);
    project.vector_objects = built.vectors;
    project.embroidery_objects = built.embroideries;
    return project;
}

commands::BoundsUm box_of(const document::Project& project) {
    const auto box = commands::objects_bounds(project, commands::all_object_ids(project));
    REQUIRE(box.has_value());
    return *box;
}

bool warned(const std::vector<lettering::TextWarning>& warnings, const std::string& code) {
    return std::ranges::any_of(warnings, [&](const auto& w) { return w.code == code; });
}

// Une police minuscule : le « A » est un trait droit de 6 mm, chasse de 8 mm.
lettering::EmbroideryFont tiny_font() {
    lettering::EmbroideryFont f;
    f.name = "Essai";
    f.author = "Moi";
    f.cap_height = Micrometers{10'000};
    f.min_cap_height = Micrometers{5'000};
    f.max_cap_height = Micrometers{20'000};
    f.kerning[{U'A', U'A'}] = Micrometers{-1'000};
    lettering::EmbroideryGlyph glyph;
    glyph.advance = Micrometers{8'000};
    document::VectorObject v;
    v.id = ObjectId{1};
    v.name = "trait";
    geometry::PathSet set;
    set.outer.closed = false;
    for (const std::int32_t y : {0, 6'000}) {
        geometry::PathNode node;
        node.pos = Vec2um{Micrometers{4'000}, Micrometers{y}};
        set.outer.nodes.push_back(node);
    }
    v.paths = {set};
    document::EmbroideryObject e;
    e.id = ObjectId{2};
    e.name = "trait";
    e.source_vector = v.id;
    e.params = document::RunningStitchParams{};
    glyph.objects.vectors = {v};
    glyph.objects.embroideries = {e};
    f.glyphs[U'A'] = std::move(glyph);
    return f;
}

std::string replaced(std::string text, const std::string& from, const std::string& to) {
    const auto at = text.find(from);
    REQUIRE(at != std::string::npos);
    return text.replace(at, from.size(), to);
}

} // namespace

TEST_CASE("an embroidery font survives a write and a read", "[osfont]") {
    const auto text = lettering::embroidery_font_to_json(tiny_font());
    CHECK(lettering::looks_like_embroidery_font(text));
    CHECK_FALSE(lettering::looks_like_embroidery_font(file_text("Vera.ttf")));
    const auto back = lettering::parse_embroidery_font(text);
    REQUIRE(back.has_value());
    CHECK(back->name == "Essai");
    CHECK(back->author == "Moi");
    CHECK(back->max_cap_height == Micrometers{20'000});
    CHECK(back->kerning.at({U'A', U'A'}) == Micrometers{-1'000});
    REQUIRE(back->glyphs.contains(U'A'));
    CHECK(back->glyphs.at(U'A').advance == Micrometers{8'000});
    CHECK(lettering::embroidery_font_to_json(*back) == text); // déterministe
    // Une seule casse dans la police : l'autre la remplace.
    CHECK(back->resolve(U'a') == U'A');
    CHECK(back->resolve(U'b') == 0);
}

TEST_CASE("a damaged embroidery font is refused with a clear message", "[osfont]") {
    const auto good = lettering::embroidery_font_to_json(tiny_font());
    const auto refused = [](const std::string& text) {
        const auto r = lettering::parse_embroidery_font(text);
        REQUIRE_FALSE(r.has_value());
        CHECK_FALSE(r.error().message.empty());
        return r.error().message;
    };
    refused("");
    refused("{");
    refused("{}");
    refused(good.substr(0, good.size() / 2));
    refused(replaced(good, "\"openstitch-font\"", "\"autre\""));
    CHECK(refused(replaced(good, "\"version\":1", "\"version\":99")).find("récente") !=
          std::string::npos);
    refused(replaced(good, "\"capHeight\":10000", "\"capHeight\":0"));
    refused(replaced(good, "\"capHeight\":10000", "\"capHeight\":\"x\""));
    refused(replaced(good, "\"AA\":-1000", "\"AAA\":-1000"));
    refused(replaced(good, "\"glyphs\":{\"A\"", "\"glyphs\":{\"AB\""));
    CHECK(refused(replaced(good, "\"advance\":8000", "\"advance\":-5")).find("« A »") !=
          std::string::npos); // la lettre en cause est nommée
    CHECK(refused(replaced(good, "\"embroideryObjects\":[", "\"embroideryObjects\":[7,"))
              .find("« A »") != std::string::npos);
}

TEST_CASE("letters keep their digitized stitches, scaled to the text size", "[osfont]") {
    const auto& f = satin_font();
    REQUIRE(f.embroidery() != nullptr);
    const auto t10 = make_text("H", f.embroidery()->cap_height.value);
    auto t20 = t10;
    t20.cap_height = Micrometers{2 * t10.cap_height.value};
    const auto a = build(f, t10);
    const auto b = build(f, t20);
    const auto& source = f.embroidery()->glyphs.at(U'H').objects.embroideries;
    REQUIRE(a.embroideries.size() == source.size());
    REQUIRE(b.embroideries.size() == source.size());
    for (std::size_t i = 0; i < source.size(); ++i) {
        CHECK(a.embroideries[i].params.index() == source[i].params.index());
    }
    CHECK(std::ranges::any_of(a.embroideries, [](const auto& e) {
        return std::holds_alternative<document::SatinParams>(e.params);
    }));
    const auto boxA = box_of(project_of(t10, a));
    const auto boxB = box_of(project_of(t20, b));
    CHECK(std::abs(boxA.max.y.value - boxA.min.y.value - t10.cap_height.value) <= 300);
    CHECK(std::abs(boxB.max.y.value - 2 * boxA.max.y.value) <= 4);
    // La densité ne grandit pas avec la lettre.
    for (std::size_t i = 0; i < source.size(); ++i) {
        const auto* small = std::get_if<document::SatinParams>(&a.embroideries[i].params);
        const auto* big = std::get_if<document::SatinParams>(&b.embroideries[i].params);
        if (small != nullptr) {
            REQUIRE(big != nullptr);
            CHECK(small->density == big->density);
        }
    }
    // Repérage lettre par lettre et appartenance au texte, comme pour une police TrueType.
    CHECK(a.vectors.front().name == "Lettre H");
    CHECK(a.vectors.at(1).name == "Lettre H (2)");
    std::set<std::uint64_t> ids;
    for (const auto& v : a.vectors) {
        CHECK(v.text_owner == t10.id);
        CHECK(ids.insert(v.id.value).second);
    }
    for (const auto& e : a.embroideries) {
        CHECK(ids.insert(e.id.value).second);
    }
}

TEST_CASE("text density scales the density chosen by the font author", "[osfont]") {
    auto t = make_text("I", 12'000);
    const auto normal = build(satin_font(), t);
    t.density = Micrometers{t.density.value * 3 / 2};
    const auto open = build(satin_font(), t);
    int columns = 0;
    for (std::size_t i = 0; i < normal.embroideries.size(); ++i) {
        const auto* a = std::get_if<document::SatinParams>(&normal.embroideries[i].params);
        const auto* b = std::get_if<document::SatinParams>(&open.embroideries[i].params);
        if (a != nullptr && b != nullptr) {
            ++columns;
            CHECK(std::abs(b->density.value - a->density.value * 3 / 2) <= 1);
        }
    }
    CHECK(columns >= 1);
}

TEST_CASE("rotation, curved base and per-letter edits carry the stitches along", "[osfont]") {
    auto t = make_text("L", 12'000);
    const auto flat = box_of(project_of(t, build(satin_font(), t)));
    t.rotation = Angle{std::numbers::pi / 2.0};
    const auto turned = box_of(project_of(t, build(satin_font(), t)));
    // Quart de tour : la hauteur devient la largeur, et les rails suivent les formes.
    CHECK(std::abs((turned.max.x.value - turned.min.x.value) -
                   (flat.max.y.value - flat.min.y.value)) <= 4);

    t.rotation = Angle{0.0};
    t.text = "ABCDE";
    t.base.kind = document::TextBaseKind::Arc;
    t.base.radius = Micrometers{60'000};
    document::GlyphEdit edit;
    edit.index = 1;
    edit.dy = Micrometers{4'000};
    edit.rgb = std::array<std::uint8_t, 3>{255, 0, 0};
    t.glyph_edits = {edit};
    const auto curved = build(satin_font(), t);
    const auto project = project_of(t, curved);
    CHECK(std::ranges::any_of(curved.vectors, [](const auto& v) {
        return v.name == "Lettre B" && v.rgb == std::array<std::uint8_t, 3>{255, 0, 0};
    }));
    const auto box = box_of(project);
    const auto seq = stitch_generation::effective_sequence(project);
    REQUIRE(seq.has_value());
    std::size_t stitches = 0;
    for (const auto& c : seq->commands) {
        if (c.type != stitch::CommandType::Stitch) {
            continue;
        }
        ++stitches;
        CHECK(c.pos.x.value >= box.min.x.value - 600);
        CHECK(c.pos.x.value <= box.max.x.value + 600);
        CHECK(c.pos.y.value >= box.min.y.value - 600);
        CHECK(c.pos.y.value <= box.max.y.value + 600);
    }
    CHECK(stitches > 200);
}

TEST_CASE("a moved text made with an embroidery font is found again", "[osfont]") {
    const auto t = make_text("Abc", 12'000);
    auto project = project_of(t, build(satin_font(), t));
    commands::AffineTransform move;
    move.translation = Vec2um{Micrometers{7'000}, Micrometers{-3'000}};
    auto command =
        commands::make_transform_command(project, commands::all_object_ids(project), move, {});
    REQUIRE(command != nullptr);
    command->apply(project);
    const auto shift = lettering::text_displacement(project, t, satin_font());
    REQUIRE(shift.has_value());
    CHECK(shift->x == Micrometers{7'000});
    CHECK(shift->y == Micrometers{-3'000});
}

TEST_CASE("embroidery font warnings: size range, unused fill, missing letters", "[osfont]") {
    auto t = make_text("AB", 12'000);
    CHECK(lettering::embroidery_font_warnings(satin_font(), t).empty());
    CHECK(lettering::embroidery_font_warnings(vera(), t).empty());
    t.cap_height = Micrometers{3'000};
    CHECK(warned(build(satin_font(), t).warnings, "taille-hors-police"));
    t.cap_height = Micrometers{12'000};
    t.fill = document::TextFill::Tatami;
    CHECK(warned(build(satin_font(), t).warnings, "remplissage-police"));
    t.fill = document::TextFill::Auto;
    t.text = "l’été"; // l'apostrophe typographique se replie sur la droite
    CHECK(build(satin_font(), t).layout.glyphs.size() == 5);
    t.text = "A\xE4\xB8\xAD"; // un idéogramme, absent de la police
    CHECK(warned(build(satin_font(), t).warnings, "glyphe-absent"));
}

// Acceptation des polices livrées : tout l'alphabet français cousu, sans débordement ni point
// quasi nul à l'intérieur d'une lettre, aux deux bouts de la plage de tailles annoncée.
TEST_CASE("every letter of the bundled embroidery fonts is fully sewn", "[osfont]") {
    const std::u32string required =
        U"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789"
        U"àâäçéèêëîïôöùûüÿœæÀÂÇÉÈÊËÎÏÔÙÛŒÆ.,;:!?'\"()-–«»&@€$%+=/°";
    for (const auto* name : {"OpenStitchSatin.osfont", "OpenStitchFil.osfont"}) {
        const auto& f = font(name);
        REQUIRE(f.embroidery() != nullptr);
        CHECK(f.embroidery()->license == "Apache-2.0");
        for (const char32_t cp : required) {
            INFO(name << " " << lettering::encode_utf8(cp));
            CHECK(f.has_glyph(cp));
        }
        for (const auto cap : {f.embroidery()->min_cap_height, f.embroidery()->max_cap_height}) {
            for (const auto& [cp, glyph] : f.embroidery()->glyphs) {
                INFO(name << " " << lettering::encode_utf8(cp) << " " << cap.value);
                const auto t = make_text(lettering::encode_utf8(cp), cap.value);
                const auto project = project_of(t, build(f, t));
                const auto box = box_of(project);
                const auto seq = stitch_generation::effective_sequence(project);
                REQUIRE(seq.has_value());
                std::size_t stitches = 0;
                bool inside = true;
                for (const auto& c : seq->commands) {
                    if (c.type != stitch::CommandType::Stitch) {
                        continue;
                    }
                    ++stitches;
                    inside = inside && c.pos.x.value >= box.min.x.value - 600 &&
                             c.pos.x.value <= box.max.x.value + 600 &&
                             c.pos.y.value >= box.min.y.value - 600 &&
                             c.pos.y.value <= box.max.y.value + 600;
                }
                CHECK(inside);
                CHECK(stitches >= 3);
            }
        }
    }
}

TEST_CASE("the thread font sews small letters without any column", "[osfont]") {
    const auto built = build(thread_font(), make_text("Merci", 5'000));
    CHECK(built.warnings.empty());
    for (const auto& e : built.embroideries) {
        CHECK(std::holds_alternative<document::RunningStitchParams>(e.params));
    }
}

TEST_CASE("the font card is read without the letters", "[lettering][osfont]") {
    const auto dir = std::filesystem::temp_directory_path() / "openstitch_osfont_fiche";
    std::filesystem::create_directories(dir);
    const auto path = dir / "essai.osfont";
    auto font = tiny_font();
    font.description = "piège : ,\"glyphs\":{ dans le texte";
    REQUIRE(lettering::save_embroidery_font(path, font));
    const auto card = lettering::read_embroidery_font_header(path);
    REQUIRE(card);
    CHECK(card->name == font.name);
    CHECK(card->description == font.description);
    CHECK(card->min_cap_height == font.min_cap_height);
    CHECK(card->max_cap_height == font.max_cap_height);
    CHECK(card->glyphs.empty());
    CHECK(lettering::parse_embroidery_font(lettering::embroidery_font_to_json(font)));

    // Lettres abîmées : la fiche se lit encore, la police non.
    auto text = lettering::embroidery_font_to_json(font);
    text.resize(text.size() - 20);
    std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
    CHECK(lettering::read_embroidery_font_header(path));
    CHECK_FALSE(lettering::load_embroidery_font(path));
    // Polices livrées (clés dans un autre ordre) : même fiche par la lecture complète.
    const auto bundled = lettering::read_embroidery_font_header(
        std::filesystem::path(OPENSTITCH_FONT_DIR) / "OpenStitchSatin.osfont");
    REQUIRE(bundled);
    CHECK(bundled->name == "OpenStitch Satin");
    CHECK_FALSE(lettering::read_embroidery_font_header(dir / "absente.osfont"));
}
