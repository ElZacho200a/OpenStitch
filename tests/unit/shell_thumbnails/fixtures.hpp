// SPDX-License-Identifier: Apache-2.0
// Fichiers de broderie minimaux, communs aux tests du rendu et de la DLL.
#pragma once

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "openstitch/document/project.hpp"
#include "openstitch/formats/dst.hpp"
#include "openstitch/formats/format_registry.hpp"
#include "openstitch/project_io/project_io.hpp"
#include "openstitch/stitch/sequence.hpp"

namespace thumbnail_fixtures {

using namespace openstitch;
using Bytes = std::vector<std::uint8_t>;

inline Vec2um um(std::int32_t x, std::int32_t y) {
    return Vec2um{Micrometers{x}, Micrometers{y}};
}

// Deux carrés remplis de lignes, cousus l'un à côté de l'autre dans deux couleurs.
inline stitch::StitchSequence two_squares() {
    stitch::StitchSequence s;
    const auto square = [&s](std::int32_t x0) {
        s.commands.push_back({um(x0, 0), stitch::CommandType::Jump, ObjectId{}});
        for (std::int32_t y = 0; y <= 20'000; y += 300) {
            const bool forward = (y / 300) % 2 == 0;
            for (std::int32_t k = 0; k <= 20'000; k += 2'500) {
                s.commands.push_back({um(x0 + (forward ? k : 20'000 - k), y),
                                      stitch::CommandType::Stitch, ObjectId{}});
            }
        }
    };
    square(0);
    s.commands.push_back({s.commands.back().pos, stitch::CommandType::ColorChange, ObjectId{}});
    square(20'000);
    s.commands.push_back({s.commands.back().pos, stitch::CommandType::End, ObjectId{}});
    return s;
}

inline Bytes machine_bytes(const std::string& format) {
    const auto bytes = formats::find_format(format)->encode(two_squares());
    REQUIRE(bytes.has_value());
    return *bytes;
}

// Un carré de tatami vert de 30 mm, avec une image et sa carte d'étiquettes comme un vrai projet.
inline Bytes project_bytes() {
    document::Project project;
    document::VectorObject shape;
    shape.id = project.object_ids.next();
    geometry::PathSet square;
    square.outer.closed = true;
    for (const Vec2um p : {um(0, 0), um(30'000, 0), um(30'000, 30'000), um(0, 30'000)}) {
        square.outer.nodes.push_back({p, geometry::NodeType::Corner, std::nullopt, std::nullopt});
    }
    shape.paths = {square};
    project.vector_objects.push_back(shape);
    document::EmbroideryObject fill;
    fill.id = project.object_ids.next();
    fill.source_vector = shape.id;
    fill.rgb = {20, 160, 60};
    fill.params = document::TatamiParams{};
    project.embroidery_objects.push_back(fill);
    project.original.width = 4;
    project.original.height = 4;
    project.original.rgba.assign(4 * 4 * 4, 255);
    segmentation::Segmentation seg;
    seg.width = 4;
    seg.height = 4;
    seg.labels.assign(16, 0);
    project.segmentation = seg;

    const auto path = std::filesystem::temp_directory_path() / "openstitch_vignette_test.osp";
    REQUIRE(project_io::save_project(path, project).has_value());
    std::ifstream file(path, std::ios::binary);
    Bytes bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    file.close();
    std::filesystem::remove(path);
    return bytes;
}

} // namespace thumbnail_fixtures
