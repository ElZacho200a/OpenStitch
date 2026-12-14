// SPDX-License-Identifier: Apache-2.0
//
// SEG-PALETTE-01 : la palette epinglee fait l'aller-retour exact dans le .osp ; un projet sans
// palette n'ecrit aucune cle.
#include <catch2/catch_test_macros.hpp>

#include <filesystem>

#include "openstitch/project_io/project_io.hpp"

using namespace openstitch;
namespace fs = std::filesystem;

namespace {

document::Project round_trip(const document::Project& project, const char* name) {
    const auto path = fs::temp_directory_path() / name;
    REQUIRE(project_io::save_project(path, project).has_value());
    auto loaded = project_io::load_project(path);
    fs::remove(path);
    REQUIRE(loaded.has_value());
    return std::move(*loaded);
}

document::Project make_project() {
    document::Project project;
    project.original.width = 4;
    project.original.height = 4;
    project.original.rgba.assign(4 * 4 * 4, 255);
    return project;
}

} // namespace

TEST_CASE("segmentation palette: exact round trip, absent by default") {
    auto project = make_project();
    CHECK_FALSE(round_trip(project, "openstitch_palette_none.osp").palette.has_value());

    segmentation::SegmentationPalette palette;
    palette.max_colors = 6;
    palette.references = {{1, {216, 34, 34}, {{210, 40, 40}}}, {4, {0, 0, 0}, {}}};
    project.palette = palette;
    const auto loaded = round_trip(project, "openstitch_palette_roundtrip.osp");
    CHECK(loaded.palette == project.palette);
}
