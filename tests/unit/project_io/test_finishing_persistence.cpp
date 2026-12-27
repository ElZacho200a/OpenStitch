// SPDX-License-Identifier: Apache-2.0
//
// Persistance de Project::finishing (Lots E/F, audit marine plein cadre
// 2026-09-22) : coupes automatiques, points d'arrêt, points courts. Bloc
// additif : un .osp antérieur sans ce bloc est relu SANS finitions (séquence
// strictement identique à avant), un projet nouveau les a activées.
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <map>
#include <string>

#include "archive.hpp"
#include "openstitch/project_io/project_io.hpp"

using namespace openstitch;
namespace fs = std::filesystem;

TEST_CASE("finishing : round-trip exact via l'API publique") {
    document::Project project;
    project.original.width = 1;
    project.original.height = 1;
    project.original.rgba.assign(4, 255);
    project.finishing.trim_threshold = Micrometers{4'500};
    project.finishing.trim_before_color_change = false;
    project.finishing.lock_type = document::LockStitch::Triangle;
    project.finishing.lock_length = Micrometers{650};
    project.finishing.lock_passes = 3;
    project.finishing.filter_short_stitches = false;
    project.finishing.min_stitch_length = Micrometers{400};

    const auto path = fs::temp_directory_path() / "openstitch_finishing_roundtrip.osp";
    REQUIRE(project_io::save_project(path, project).has_value());
    const auto loaded = project_io::load_project(path);
    REQUIRE(loaded.has_value());
    CHECK(loaded->finishing == project.finishing);
    fs::remove(path);
}

TEST_CASE("finishing : projet anterieur sans le bloc -> finitions desactivees") {
    const std::string json =
        R"({"schemaVersion":3,"document":{"mmPerPx":0.5,"objectIdLast":0,"ops":[],)"
        R"("vectorObjects":[],"embroideryObjects":[]}})";
    const auto path = fs::temp_directory_path() / "openstitch_finishing_legacy.osp";
    std::map<std::string, project_io::detail::Blob> entries;
    entries.emplace("project.json", project_io::detail::Blob(json.begin(), json.end()));
    REQUIRE(project_io::detail::write_zip(path, entries).has_value());

    const auto loaded = project_io::load_project(path);
    REQUIRE(loaded.has_value());
    CHECK_FALSE(loaded->finishing.enabled);
    CHECK(loaded->finishing == document::SequenceFinishing::legacy());
    // Un projet NOUVEAU, lui, a les finitions activées.
    CHECK(document::Project{}.finishing.enabled);
    fs::remove(path);
}

TEST_CASE("finishing : ponts caches -- round-trip, defaut active, ancien bloc relu") {
    // Défaut d'un NOUVEAU projet : activé depuis le 2026-11-20 (le mode avancé reste coupé).
    CHECK(document::Project{}.finishing.hidden_travel.enabled);
    CHECK_FALSE(document::Project{}.finishing.hidden_travel.reorder_regions); // avancé
    CHECK_FALSE(document::SequenceFinishing::legacy().hidden_travel.enabled);

    document::Project project;
    project.original.width = 1;
    project.original.height = 1;
    project.original.rgba.assign(4, 255);
    auto& h = project.finishing.hidden_travel;
    h.enabled = true;
    h.max_hidden_jump = Micrometers{1'500};
    h.max_bridge_length = Micrometers{22'000};
    h.bridge_stitch_length = Micrometers{3'000};
    h.cover_thread_width = Micrometers{500};
    h.cover_margin = Micrometers{250};
    h.between_objects = false;
    h.within_object = true;
    h.reorder_underlay = false;
    h.reorder_regions = true;
    // HP-SEQ-009 : finitions de vitesse.
    auto& s = project.finishing.speed;
    s.short_run_single_lock = Micrometers{15'000};
    s.direct_link = Micrometers{500};
    s.hidden_max_stitch = Micrometers{4'000};
    s.straight_max_stitch = Micrometers{4'500};
    s.min_underlay_run = Micrometers{3'000};
    s.min_island = Micrometers{2'500};
    s.drop_hidden_runs = true;
    s.reorder_islands = true;
    const auto path = fs::temp_directory_path() / "openstitch_hidden_travel_roundtrip.osp";
    REQUIRE(project_io::save_project(path, project).has_value());
    const auto loaded = project_io::load_project(path);
    REQUIRE(loaded.has_value());
    CHECK(loaded->finishing.hidden_travel == project.finishing.hidden_travel);
    CHECK(loaded->finishing.speed == project.finishing.speed);
    fs::remove(path);

    // Valeur enregistrée `enabled: false` (défaut d'avant le 2026-11-20) : relue telle quelle, le
    // projet produit le même fichier machine qu'avant le changement de défaut.
    project.finishing.hidden_travel = document::HiddenTravel{};
    project.finishing.hidden_travel.enabled = false;
    REQUIRE(project_io::save_project(path, project).has_value());
    const auto savedOff = project_io::load_project(path);
    REQUIRE(savedOff.has_value());
    CHECK_FALSE(savedOff->finishing.hidden_travel.enabled);
    fs::remove(path);

    // Bloc `finishing` d'avant cette fonction (sans `hiddenTravel`) : ponts désactivés, même si
    // le défaut d'un nouveau projet est désormais activé.
    const std::string json =
        R"({"schemaVersion":3,"document":{"mmPerPx":0.5,"objectIdLast":0,"ops":[],)"
        R"("vectorObjects":[],"embroideryObjects":[],)"
        R"("finishing":{"enabled":true,"trimThreshold":3000}}})";
    const auto legacy = fs::temp_directory_path() / "openstitch_hidden_travel_legacy.osp";
    std::map<std::string, project_io::detail::Blob> entries;
    entries.emplace("project.json", project_io::detail::Blob(json.begin(), json.end()));
    REQUIRE(project_io::detail::write_zip(legacy, entries).has_value());
    const auto old = project_io::load_project(legacy);
    REQUIRE(old.has_value());
    CHECK(old->finishing.enabled);
    CHECK_FALSE(old->finishing.hidden_travel.enabled);
    CHECK(old->finishing.speed == document::SpeedFinishing{});
    fs::remove(legacy);
}
