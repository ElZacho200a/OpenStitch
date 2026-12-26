// SPDX-License-Identifier: Apache-2.0
// Vignettes de l'Explorateur : octets -> image, sans COM.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>

#include "fixtures.hpp"
#include "thumbnail.hpp"

using namespace thumbnail_fixtures;
namespace st = openstitch::shell_thumbnails;

namespace {

std::array<int, 3> pixel(const st::Thumbnail& t, int x, int y) {
    const auto i = static_cast<std::size_t>(y * t.size + x) * 4;
    return {t.rgba[i], t.rgba[i + 1], t.rgba[i + 2]};
}

bool same(const std::array<int, 3>& a, const std::array<int, 3>& b) {
    return a == b;
}

} // namespace

TEST_CASE("vignette : DST valide, cadre, opaque et deterministe") {
    const auto bytes = machine_bytes("dst");
    for (const int size : {96, 256, 1024}) {
        const auto t = st::render_thumbnail(bytes, "motif.DST", size);
        REQUIRE(t.has_value());
        REQUIRE(t->size == size);
        REQUIRE(t->rgba.size() == static_cast<std::size_t>(size) * size * 4);
        for (std::size_t i = 3; i < t->rgba.size(); i += 4) {
            REQUIRE(t->rgba[i] == 255);
        }
        // Motif de 40 x 20 mm : bandes de fond en haut et en bas, deux couleurs au milieu.
        const auto background = pixel(*t, 0, 0);
        CHECK(same(pixel(*t, size / 2, size / 8), background));
        CHECK(same(pixel(*t, size / 2, size - 1 - size / 8), background));
        const auto left = pixel(*t, size / 4, size / 2);
        const auto right = pixel(*t, size * 3 / 4, size / 2);
        CHECK(left[0] > left[2] + 40);   // premier bloc rouge
        CHECK(right[2] > right[0] + 40); // second bloc bleu
        CHECK(st::render_thumbnail(bytes, "motif.DST", size)->rgba == t->rgba);
    }
}

TEST_CASE("vignette : projet OSP valide, couleur de l'objet") {
    const auto t = st::render_thumbnail(project_bytes(), "projet.osp", 256);
    REQUIRE(t.has_value());
    const auto centre = pixel(*t, 128, 128);
    CHECK(centre[1] > centre[0] + 30);
    CHECK(centre[1] > centre[2] + 30);
    CHECK_FALSE(same(pixel(*t, 1, 1), centre));
}

TEST_CASE("vignette : tous les formats machine lus") {
    for (const auto& format : formats::registered_formats()) {
        INFO(format.id);
        const auto bytes = machine_bytes(format.id);
        CHECK(st::render_thumbnail(bytes, "motif." + format.id, 96).has_value());
    }
}

TEST_CASE("vignette : la signature l'emporte sur le nom") {
    CHECK(st::detect_format(project_bytes(), "renomme.dst") == "osp");
    CHECK(st::detect_format(machine_bytes("pes"), "") == "pes");
    CHECK(st::detect_format(machine_bytes("vp3"), "") == "vp3");
    CHECK(st::detect_format(machine_bytes("dst"), "") == "dst");
    CHECK(st::detect_format(machine_bytes("dst"), "sans-extension").compare("dst") == 0);
    CHECK(st::detect_format(machine_bytes("jef"), "a.b.JEF") == "jef");
    CHECK(st::detect_format(Bytes{1, 2, 3}, "notes.txt").empty());
    // Bibliothèque d'exports de Visual Studio, pas un motif Melco.
    CHECK(st::detect_format(Bytes{0x64, 0x86, 3, 0}, "openstitch.exp").empty());
}

TEST_CASE("vignette : fichiers vides, tronques ou corrompus refuses sans exception") {
    for (const char* name : {"x.osp", "x.dst", "x.pes", "x.jef", "x.vp3", "x.exp", ""}) {
        INFO(name);
        CHECK_FALSE(st::render_thumbnail({}, name, 256).has_value());
        CHECK_FALSE(st::render_thumbnail(Bytes{'P'}, name, 256).has_value());
    }
    const auto dst = machine_bytes("dst");
    const auto osp = project_bytes();
    CHECK_FALSE(st::render_thumbnail(Bytes(dst.begin(), dst.begin() + 700), "x.dst", 96));
    // Au-delà de la moitié, project.json peut être intact : l'archive est alors récupérable.
    for (std::size_t cut = 1; cut < 8; ++cut) {
        const auto end = static_cast<std::ptrdiff_t>(osp.size() * cut / 8);
        const auto t = st::render_thumbnail(Bytes(osp.begin(), osp.begin() + end), "x.osp", 96);
        CHECK((!t || cut > 4));
    }
    // Octets abîmés un peu partout : le résultat importe peu, le processus doit survivre.
    for (const auto& [bytes, name] :
         {std::pair{dst, "x.dst"}, std::pair{osp, "x.osp"},
          std::pair{machine_bytes("pes"), "x.pes"}, std::pair{machine_bytes("jef"), "x.jef"},
          std::pair{machine_bytes("vp3"), "x.vp3"}, std::pair{machine_bytes("exp"), "x.exp"}}) {
        for (std::size_t seed = 1; seed <= 60; ++seed) {
            auto damaged = bytes;
            for (std::size_t k = 0; k < 12; ++k) {
                damaged[(seed * 7919 + k * k * 104'729) % damaged.size()] ^=
                    static_cast<std::uint8_t>(seed * 37 + k * 11 + 1);
            }
            const auto t = st::render_thumbnail(damaged, name, 64);
            CHECK((!t || t->rgba.size() == 64U * 64U * 4U));
        }
    }
}

TEST_CASE("vignette : dimensions enormes, image toujours bornee") {
    // 40 000 enregistrements de +12,1 mm : 484 m de long.
    Bytes dst(512, 0x20);
    const Bytes header{'L', 'A', ':'};
    std::copy(header.begin(), header.end(), dst.begin());
    stitch::StitchSequence longLine;
    longLine.commands = {{um(0, 0), stitch::CommandType::Stitch, ObjectId{}},
                         {um(12'100, 0), stitch::CommandType::Stitch, ObjectId{}},
                         {um(12'100, 0), stitch::CommandType::End, ObjectId{}}};
    const auto encoded = formats::encode_dst(longLine);
    REQUIRE(encoded.has_value());
    const Bytes step(encoded->end() - 6, encoded->end() - 3);
    for (int i = 0; i < 40'000; ++i) {
        dst.insert(dst.end(), step.begin(), step.end());
    }
    dst.insert(dst.end(), {0x00, 0x00, 0xF3});
    const auto t = st::render_thumbnail(dst, "long.dst", 256);
    REQUIRE(t.has_value());
    CHECK(t->size == 256);
    CHECK(st::render_thumbnail(dst, "long.dst", 1'000'000)->size == st::kMaxSize);
    CHECK(st::render_thumbnail(dst, "long.dst", -5)->size == st::kMinSize);

    // Trop de points, puis trop d'octets : refus avant tout dessin.
    Bytes many(dst.begin(), dst.begin() + 512);
    for (std::size_t i = 0; i <= st::kMaxCommands; ++i) {
        many.insert(many.end(), step.begin(), step.end());
    }
    many.insert(many.end(), {0x00, 0x00, 0xF3});
    CHECK_FALSE(st::render_thumbnail(many, "trop.dst", 256).has_value());
    many.resize(st::kMaxMachineBytes + 1);
    CHECK_FALSE(st::render_thumbnail(many, "trop.dst", 256).has_value());
}

TEST_CASE("vignette : ligne droite et point unique") {
    stitch::StitchSequence line;
    line.commands = {{um(0, 0), stitch::CommandType::Stitch, ObjectId{}},
                     {um(5'000, 0), stitch::CommandType::Stitch, ObjectId{}},
                     {um(5'000, 0), stitch::CommandType::End, ObjectId{}}};
    CHECK(st::render_thumbnail(*formats::encode_dst(line), "ligne.dst", 96).has_value());
    line.commands.erase(line.commands.begin() + 1);
    CHECK_FALSE(st::render_thumbnail(*formats::encode_dst(line), "point.dst", 96).has_value());
}

TEST_CASE("vignette : delai epuise, abandon propre") {
    const auto t = st::render_thumbnail(project_bytes(), "x.osp", 96, std::chrono::milliseconds{0});
    // Un petit projet peut finir avant le minuteur ; sinon, refus sans exception.
    CHECK((!t || t->size == 96));
}
