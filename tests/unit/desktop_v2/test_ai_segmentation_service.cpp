// SPDX-License-Identifier: Apache-2.0
// Segmentation IA du Studio : repli explicite sur CIELAB, jamais d'échec silencieux.
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "ai_segmentation_service.hpp"
#include "openstitch/document/project.hpp"
#include "openstitch/image/image.hpp"

using namespace openstitch;
using namespace openstitch::desktop_v2;

namespace {

document::ImageSource threeBands() {
    document::ImageSource source;
    auto& img = source.original;
    img.width = 60;
    img.height = 40;
    img.rgba.assign(static_cast<std::size_t>(img.width) * img.height * 4, 255);
    for (int y = 0; y < img.height; ++y) {
        for (int x = 0; x < img.width; ++x) {
            auto* p = &img.rgba[(static_cast<std::size_t>(y) * img.width + x) * 4];
            const int band = x / 20;
            p[0] = band == 0 ? 220 : 20;
            p[1] = band == 1 ? 200 : 20;
            p[2] = band == 2 ? 220 : 20;
            p[3] = 255;
        }
    }
    return source;
}

bool has(const std::string& text, const char* needle) {
    return text.find(needle) != std::string::npos;
}

std::filesystem::path writeSettings(const char* name, const std::string& json) {
    const auto path = std::filesystem::temp_directory_path() / name;
    std::ofstream(path) << json;
    return path;
}

} // namespace

TEST_CASE("classical engine segments by CIELAB colour without any backend") {
    AiSegmentationRequest request;
    request.engine = kAiEngineClassical;
    request.max_colors = 3;
    const auto out = segmentWithAi(threeBands(), request, TaskContext{});
    REQUIRE(out.has_value());
    CHECK_FALSE(out->used_backend);
    CHECK(out->notice.empty());
    CHECK(out->segmentation.region_count() >= 3);
}

TEST_CASE("an undeclared backend falls back to CIELAB with the reason") {
    AiSegmentationRequest request;
    request.settings_file = std::filesystem::temp_directory_path() / "os_absent_ai_backends.json";
    request.max_colors = 3;
    const auto out = segmentWithAi(threeBands(), request, TaskContext{});
    REQUIRE(out.has_value());
    CHECK_FALSE(out->used_backend);
    CHECK(has(out->notice, "CIELAB"));
    CHECK(out->segmentation.region_count() >= 3);
}

TEST_CASE("a backend that cannot start falls back with its name in the reason") {
    const auto settings = writeSettings(
        "os_ai_service_backends.json",
        R"({"schema":"openstitch.ai.backends/1","preferred":"fake","backends":[{"id":"fake","display_name":"Faux SAM","command":"python","args":[]}]})");
    AiSegmentationRequest request;
    request.settings_file = settings;
    request.max_colors = 3;
    request.job_root = std::filesystem::temp_directory_path() / "os_ai_service_jobs";
    const auto factory = [](const ai_segmentation::BackendConfig&)
        -> ai_segmentation::AiResult<std::unique_ptr<ai_segmentation::ITransport>> {
        return std::unexpected(ai_segmentation::AiError{
            ai_segmentation::AiErrorCode::WorkerStartFailed, "introuvable", "x"});
    };
    const auto out = segmentWithAi(threeBands(), request, TaskContext{}, factory);
    std::filesystem::remove(settings);
    std::filesystem::remove_all(request.job_root);
    REQUIRE(out.has_value());
    CHECK_FALSE(out->used_backend);
    CHECK(has(out->notice, "Faux SAM"));
    CHECK(has(out->notice, "CIELAB"));
    CHECK(out->segmentation.region_count() >= 3);
}

TEST_CASE("a cancelled task stops before any work") {
    std::stop_source source;
    source.request_stop();
    TaskContext task;
    task.stop = source.get_token();
    AiSegmentationRequest request;
    request.engine = kAiEngineClassical;
    const auto out = segmentWithAi(threeBands(), request, task);
    REQUIRE_FALSE(out.has_value());
    CHECK(out.error().category == ErrorCategory::Cancelled);
}

// Recette avec un VRAI backend : activée seulement si OPENSTITCH_AI_TEST_SETTINGS désigne un
// fichier de backends et OPENSTITCH_AI_TEST_ENGINE le backend à lancer (ex. « fake », « sam2 »).
TEST_CASE("real backend end to end (opt-in)", "[.integration]") {
    const char* settings = std::getenv("OPENSTITCH_AI_TEST_SETTINGS");
    const char* engine = std::getenv("OPENSTITCH_AI_TEST_ENGINE");
    if (settings == nullptr || engine == nullptr) {
        SKIP("OPENSTITCH_AI_TEST_SETTINGS / OPENSTITCH_AI_TEST_ENGINE non définis");
    }
    AiSegmentationRequest request;
    request.settings_file = settings;
    request.engine = engine;
    request.max_colors = 4;
    const auto out = segmentWithAi(threeBands(), request, TaskContext{});
    REQUIRE(out.has_value());
    INFO("notice: " << out->notice);
    CHECK(out->used_backend);
    CHECK(out->mask_count > 0);
    CHECK(out->segmentation.region_count() >= 1);
}

// --- Objet cliqué (SEG-ENTITY-01 L7) ---------------------------------------------------------

#include "document_session.hpp"
#include "fake_point_backend.hpp"
#include "region_edit.hpp"

TEST_CASE("a click gives the backend candidates, smallest first, best confidence suggested",
          "[desktop_v2][ai][layers]") {
    ObjectPickRequest request;
    request.settings_file =
        test_support::writeFakePointSettings(std::filesystem::temp_directory_path());
    request.points = {{30, 20}};
    request.labels = {1};
    const auto out =
        pickObjectWithAi(threeBands(), request, TaskContext{}, test_support::fakePointBackend());
    REQUIRE(out.has_value());
    REQUIRE(out->candidates.size() == 3);
    CHECK(out->candidates[0].area < out->candidates[1].area);
    CHECK(out->candidates[1].area < out->candidates[2].area);
    CHECK(out->suggested == 1); // confiance 0,95
    CHECK(out->candidates[0].mask[20 * 60 + 30] == 1);
    CHECK(out->width == 60);
}

TEST_CASE("an approximate drawing is shown when asked for, never turned into regions",
          "[desktop_v2][ai]") {
    AiSegmentationRequest request;
    request.settings_file =
        test_support::writeFakePointSettings(std::filesystem::temp_directory_path());
    request.engine = "fake";
    request.max_colors = 3;
    const auto run = [&](const char* bad) {
        auto out = segmentWithAi(threeBands(), request, TaskContext{},
                                 test_support::fakeDrawingBackend(bad));
        REQUIRE(out.has_value());
        INFO("notice: " << out->notice);
        return *out;
    };
    // Régions demandées : repli sur les couleurs, avec la mesure.
    const auto regions = run("0.26");
    CHECK_FALSE(regions.used_backend);
    CHECK(has(regions.notice, "26 %"));
    // Dessin demandé (« Vecteurs ») : rendu, avec l'écart annoncé.
    // Les étapes du moteur parviennent à l'interface, dans l'ordre (démarrage long compris).
    std::vector<std::string> stages;
    request.on_stage = [&](std::string stage) { stages.push_back(std::move(stage)); };
    request.keep_poor_drawing = true;
    const auto drawing = run("0.26");
    CHECK(stages == std::vector<std::string>{"starting_server", "generating_svg"});
    request.on_stage = nullptr;
    CHECK(drawing.used_backend);
    CHECK(drawing.approximate);
    CHECK(drawing.svg_layers == "<svg/>");
    CHECK(has(drawing.notice, "Dessin approximatif : 26 %"));
    // Dessin fidèle : aucun avertissement.
    CHECK_FALSE(has(run("0.02").notice, "approximatif"));
}

TEST_CASE("a click without a declared AI model is refused with what to install",
          "[desktop_v2][ai][layers]") {
    ObjectPickRequest request;
    request.settings_file = writeSettings("os_no_point_backend.json",
                                          R"({"schema":"openstitch.ai.backends/1","backends":[]})");
    request.points = {{1, 1}};
    request.labels = {1};
    const auto out =
        pickObjectWithAi(threeBands(), request, TaskContext{}, test_support::fakePointBackend());
    REQUIRE_FALSE(out.has_value());
    CHECK(has(out.error().detail, "SAM 2")); // quoi installer, affiché avec le message
    request.labels = {0};                    // rien à inclure
    CHECK_FALSE(
        pickObjectWithAi(threeBands(), request, TaskContext{}, test_support::fakePointBackend())
            .has_value());
}

TEST_CASE("detaching a clicked object moves its pixels into a new calque, in one undo step",
          "[desktop_v2][ai][layers]") {
    DocumentSession session;
    document::Project project;
    static_cast<document::ImageSource&>(project) = threeBands();
    session.replaceProject(std::move(project), true);
    std::vector<std::uint8_t> mask(60 * 40, 0);
    for (int y = 10; y < 30; ++y) {
        for (int x = 25; x < 35; ++x) {
            mask[static_cast<std::size_t>(y * 60 + x)] = 1;
        }
    }
    const auto depth = session.undoNames().size();
    REQUIRE(detachObjectToLayer(session, mask, 60, 40, "").ok);
    CHECK(session.undoNames().size() == depth + 1);
    const auto& p = session.project();
    REQUIRE(p.calques.size() == 2); // « Calque 1 » matérialisé pour l'image d'origine
    CHECK(p.calques[1].name == "Objet 1");
    const auto* object = p.findImageSource(p.calques[1].id);
    REQUIRE(object != nullptr);
    const auto at = [](const image::Image& img, int x, int y) {
        return img.rgba[static_cast<std::size_t>((y * img.width + x) * 4 + 3)];
    };
    CHECK(at(object->original, 30, 20) == 255); // dans l'objet
    CHECK(at(object->original, 5, 5) == 0);     // hors de l'objet
    CHECK(at(p.original, 30, 20) == 0);         // le reste perd l'objet
    CHECK(at(p.original, 5, 5) == 255);
    // Le même objet ne se détache pas deux fois.
    CHECK_FALSE(detachObjectToLayer(session, mask, 60, 40, "").ok);
    REQUIRE(session.undo());
    CHECK(session.project().calques.empty());
    CHECK(at(session.project().original, 30, 20) == 255);
}

TEST_CASE("the object pick session keeps its worker between clicks and restarts a crashed one",
          "[desktop_v2][ai][layers]") {
    auto crashes = std::make_shared<int>(0);
    ObjectPickSession session(test_support::fakePointBackend(crashes));
    ObjectPickRequest request;
    request.settings_file =
        test_support::writeFakePointSettings(std::filesystem::temp_directory_path());
    request.points = {{30, 20}};
    request.labels = {1};
    REQUIRE(session.pick(threeBands(), request, TaskContext{}).has_value());
    request.points = {{10, 10}};
    REQUIRE(session.pick(threeBands(), request, TaskContext{}).has_value());
    CHECK(session.starts() == 1); // second clic : même worker, modèle déjà chargé
    CHECK(session.isOpen());

    *crashes = 1; // le worker tombe pendant le clic suivant
    const auto crashed = session.pick(threeBands(), request, TaskContext{});
    REQUIRE_FALSE(crashed.has_value());
    CHECK(has(crashed.error().message, "Recliquez"));
    CHECK_FALSE(session.isOpen());
    REQUIRE(session.pick(threeBands(), request, TaskContext{}).has_value()); // relancé
    CHECK(session.starts() == 2);

    session.close();
    CHECK_FALSE(session.isOpen());
}
