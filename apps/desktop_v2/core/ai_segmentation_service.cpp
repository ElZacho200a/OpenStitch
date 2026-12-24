// SPDX-License-Identifier: Apache-2.0
#include "ai_segmentation_service.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iterator>
#include <mutex>
#include <optional>
#include <stop_token>
#include <system_error>

#include "openstitch/ai_segmentation/backend_run.hpp"
#include "openstitch/ai_segmentation/backend_session.hpp"
#include "openstitch/ai_segmentation/color_refine.hpp"
#include "openstitch/ai_segmentation/label_map.hpp"
#include "openstitch/ai_segmentation/topology_cleanup.hpp"
#include "openstitch/image/image.hpp"
#include "openstitch/segmentation/color_merge.hpp"
#include "segmentation_preview.hpp"

namespace openstitch::desktop_v2 {

namespace {

constexpr const char* kClassicalLabel = "Segmentation couleur (CIELAB, sans IA)";

// Dossier de tâche supprimé en sortie, quoi qu'il arrive (le masque PNG n'a aucune valeur après).
class JobDir {
public:
    explicit JobDir(std::filesystem::path path) : path_(std::move(path)) {}
    JobDir(const JobDir&) = delete;
    JobDir& operator=(const JobDir&) = delete;
    ~JobDir() {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
    }
    [[nodiscard]] const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

Result<AiSegmentationOutcome> classical(const document::ImageSource& source,
                                        const AiSegmentationRequest& request,
                                        const TaskContext& task, std::string reason) {
    segmentation::SegmentationOptions options;
    options.max_colors = request.max_colors;
    options.min_region_px = request.min_region_px;
    auto seg = segmentImageSource(source, options, task);
    if (!seg) {
        return std::unexpected(seg.error());
    }
    AiSegmentationOutcome out;
    out.segmentation = std::move(*seg);
    out.used_backend = false;
    out.engine_label = kClassicalLabel;
    out.notice = std::move(reason);
    return out;
}

std::string uniqueName() {
    const auto ticks = std::chrono::steady_clock::now().time_since_epoch().count();
    return "job-" + std::to_string(ticks);
}

} // namespace

Result<AiSegmentationOutcome> segmentWithAi(const document::ImageSource& source,
                                            const AiSegmentationRequest& request,
                                            const TaskContext& task,
                                            const ai_segmentation::TransportFactory& factory) {
    using namespace ai_segmentation;
    if (task.cancelled()) {
        return cancelled_error();
    }
    if (request.engine == kAiEngineClassical) {
        return classical(source, request, task, {});
    }

    // 1) Quel backend ? Toute impasse est un repli expliqué, jamais un échec silencieux.
    const std::filesystem::path settingsPath =
        request.settings_file.empty() ? std::filesystem::path(backend_settings_env_path())
                                      : request.settings_file;
    if (settingsPath.empty()) {
        return classical(source, request, task,
                         "Aucun backend IA déclaré (fichier de réglages ou variable "
                         "OPENSTITCH_AI_BACKENDS) — segmentation couleur (CIELAB).");
    }
    auto settings = load_backend_settings(settingsPath);
    if (!settings) {
        return classical(source, request, task,
                         "Réglages IA illisibles (" + settings.error().message +
                             ") — segmentation couleur (CIELAB).");
    }
    const std::string wanted = request.engine.empty() ? settings->preferred_id : request.engine;
    if (wanted.empty()) {
        return classical(source, request, task,
                         "Aucun backend IA préféré — segmentation couleur (CIELAB).");
    }
    const auto found = std::find_if(settings->backends.begin(), settings->backends.end(),
                                    [&](const BackendConfig& b) { return b.id == wanted; });
    if (found == settings->backends.end()) {
        return classical(source, request, task,
                         "Backend IA « " + wanted +
                             " » non déclaré dans les réglages — segmentation couleur (CIELAB).");
    }
    if (!found->enabled) {
        return classical(source, request, task,
                         "Backend IA « " + found->display_name +
                             " » désactivé dans les réglages — segmentation couleur (CIELAB).");
    }
    const std::string name = found->display_name.empty() ? found->id : found->display_name;

    // 2) Image de travail -> dossier de tâche.
    auto working = image::apply_pipeline(source.original, source.ops);
    if (!working) {
        return std::unexpected(working.error());
    }
    auto png = image::encode_png(*working);
    if (!png) {
        return std::unexpected(png.error());
    }
    const std::filesystem::path root =
        request.job_root.empty() ? std::filesystem::temp_directory_path() / "OpenStitch" / "ai-jobs"
                                 : request.job_root;
    const JobDir job(root / uniqueName());
    std::error_code ec;
    std::filesystem::create_directories(job.path(), ec);
    {
        std::ofstream out(job.path() / "input.png", std::ios::binary);
        if (ec || !out ||
            !out.write(reinterpret_cast<const char*>(png->data()),
                       static_cast<std::streamsize>(png->size()))) {
            return fail(ErrorCategory::OperationImpossible,
                        "Impossible de préparer l'image pour le backend IA : le dossier "
                        "temporaire n'est pas accessible en écriture.");
        }
    }

    // 3) Analyse par le backend (annulable : le jeton d'arrêt de la tâche arme `cancel`).
    BackendRunRequest run;
    run.backend = *found;
    run.prompt = PromptKind::Automatic;
    run.job_dir = job.path();
    if (!request.profile.empty()) {
        run.options.emplace_back("profile", request.profile);
    }
    if (request.max_resolution > 0) {
        run.options.emplace_back("max_resolution", std::to_string(request.max_resolution));
    }
    run.expected_size = std::pair{working->width, working->height};
    // PyTorch et les poids se chargent avant le `hello` : délai de démarrage large.
    run.session.start_timeout = std::chrono::seconds{180};
    std::atomic<bool> cancel{false};
    const std::stop_callback onStop(task.stop, [&cancel] { cancel = true; });
    // Progression du backend (fraction 0..1) relayée en pour mille ; sans fraction (chargement
    // du modèle), total = 0 : l'interface affiche l'étape sans pourcentage inventé.
    const auto jobPath = job.path();
    const auto onProgress = [&task, &request, jobPath](const ai_segmentation::ProgressMsg& p) {
        if (request.on_stage) {
            request.on_stage(p.stage);
        }
        if (p.preview && request.on_preview) {
            // Même garde que les masques : un aperçu ne se lit que dans le dossier de tâche.
            const std::filesystem::path rel(*p.preview);
            const bool safe =
                !rel.empty() && rel.is_relative() && !rel.has_root_name() &&
                std::none_of(rel.begin(), rel.end(), [](const auto& part) { return part == ".."; });
            if (safe) {
                std::ifstream in(jobPath / rel, std::ios::binary);
                std::vector<std::uint8_t> bytes(std::istreambuf_iterator<char>(in), {});
                if (!bytes.empty()) {
                    request.on_preview(std::move(bytes));
                }
            }
        }
        if (p.fraction) {
            task.report(static_cast<std::size_t>(std::clamp(*p.fraction, 0.0, 1.0) * 1000.0), 1000);
        } else {
            task.report(0, 0);
        }
    };
    auto outcome = run_backend_segmentation(run, factory, onProgress, &cancel);

    if (outcome.status == BackendRunStatus::Cancelled || task.cancelled()) {
        return cancelled_error();
    }
    if (outcome.status == BackendRunStatus::FellBack) {
        return classical(source, request, task, outcome.fallback_reason);
    }
    if (outcome.masks.masks.empty()) {
        return classical(source, request, task,
                         "Backend IA « " + name +
                             " » : aucun masque proposé — segmentation couleur (CIELAB).");
    }
    // Un dessin qui ne ressemble pas à l'image ne devient jamais des régions : repli explicite sur
    // la segmentation couleur, avec la mesure du backend. Demandé comme dessin, il est montré.
    const bool poor = outcome.bad_fraction && *outcome.bad_fraction > kPoorFidelity;
    if (poor && !(request.keep_poor_drawing && outcome.svg_artifact)) {
        return classical(
            source, request, task,
            "Backend IA « " + name + " » : dessin peu fidèle (" +
                std::to_string(static_cast<int>(std::lround(*outcome.bad_fraction * 100.0))) +
                " % de l'image mal redessinée) — segmentation couleur (CIELAB).");
    }

    // 4) Masques -> carte de labels sans chevauchement (tous retenus, ordre par numéro).
    std::vector<LabelMaskInput> inputs;
    inputs.reserve(outcome.masks.masks.size());
    for (const auto& entry : outcome.masks.masks) {
        auto bitmap = image::load_image(job.path() / entry.file);
        if (!bitmap || bitmap->width != working->width || bitmap->height != working->height) {
            return classical(source, request, task,
                             "Backend IA « " + name + " » : masque " + std::to_string(entry.id) +
                                 " illisible ou de mauvaise taille — segmentation couleur "
                                 "(CIELAB).");
        }
        LabelMaskInput input;
        input.mask_id = entry.id;
        input.pixels.resize(static_cast<std::size_t>(bitmap->width) * bitmap->height);
        for (std::size_t i = 0; i < input.pixels.size(); ++i) {
            input.pixels[i] = bitmap->rgba[i * 4] > 127 ? 1 : 0;
        }
        input.rgb = {static_cast<std::uint8_t>((entry.id * 53) % 180 + 60),
                     static_cast<std::uint8_t>((entry.id * 97) % 180 + 60),
                     static_cast<std::uint8_t>((entry.id * 151) % 180 + 60)};
        input.predicted_iou = entry.predicted_iou;
        input.stability_score = entry.stability_score;
        inputs.push_back(std::move(input));
    }
    std::sort(inputs.begin(), inputs.end(),
              [](const auto& a, const auto& b) { return a.mask_id < b.mask_id; });
    if (task.cancelled()) {
        return cancelled_error();
    }

    auto labelMap = build_label_map(inputs, LabelMapOptions{working->width, working->height});
    if (!labelMap) {
        return classical(source, request, task,
                         "Backend IA « " + name + " » : carte de labels impossible (" +
                             labelMap.error().message + ") — segmentation couleur (CIELAB).");
    }
    TopologyCleanupOptions cleanup;
    cleanup.mm_per_px = source.mm_per_px.value;
    cleanup.min_island_area_mm2 = request.min_island_mm2;
    cleanup.min_hole_area_mm2 = request.min_hole_mm2;
    if (auto report = cleanup_topology(*labelMap, cleanup); !report) {
        return classical(source, request, task,
                         "Backend IA « " + name + " » : nettoyage topologique impossible (" +
                             report.error().message + ") — segmentation couleur (CIELAB).");
    }

    AiSegmentationOutcome result;
    result.used_backend = true;
    result.mask_count = inputs.size();
    result.engine_label = name;
    result.notice = std::to_string(inputs.size()) + " forme(s) proposée(s) par " + name +
                    " (modèle " + outcome.report.model_id + ").";
    // Dessin vectoriel du backend (unlimited-svg) lu avant que le dossier de tâche disparaisse.
    if (outcome.svg_artifact) {
        std::ifstream svg(*outcome.svg_artifact, std::ios::binary);
        result.svg_layers.assign(std::istreambuf_iterator<char>(svg), {});
    }
    if (poor) {
        result.approximate = true;
        result.approximate_notice =
            "Dessin approximatif : " +
            std::to_string(static_cast<int>(std::lround(*outcome.bad_fraction * 100.0))) +
            " % de l'image diffère. Corrigez les formes, ou annulez.";
        result.notice += " " + result.approximate_notice;
    }
    result.working_width = working->width;
    result.working_height = working->height;

    // 5) Formes -> blocs de couleur (CIELAB). Un échec ici garde les formes IA telles quelles.
    bool refinedOk = false;
    if (request.refine_by_color) {
        ColorRefineOptions colorOptions;
        colorOptions.max_colors = request.max_colors;
        colorOptions.min_region_px = request.min_region_px;
        auto refined = refine_label_map_by_color(*labelMap, *working, colorOptions);
        if (refined) {
            result.segmentation = std::move(*refined);
            refinedOk = true;
        } else {
            result.notice += " Découpe par couleur impossible (" + refined.error().message +
                             ") : formes IA conservées telles quelles.";
        }
    }
    if (!refinedOk) {
        result.segmentation = std::move(*labelMap);
        // Les formes IA portent des teintes de repère : on les remplace par la couleur moyenne.
        segmentation::assign_region_mean_colors(result.segmentation, *working);
    }
    return result;
}

struct ObjectPickSession::State {
    std::mutex mutex;
    std::optional<ai_segmentation::BackendSession> session;
    std::string key;
    std::string model_id;
};

ObjectPickSession::ObjectPickSession(ai_segmentation::TransportFactory factory)
    : factory_(std::move(factory)), state_(std::make_unique<State>()) {}

ObjectPickSession::~ObjectPickSession() {
    close();
}

void ObjectPickSession::close() {
    std::lock_guard lock(state_->mutex);
    state_->session.reset(); // `shutdown` puis arrêt du worker
    state_->key.clear();
    open_ = false;
}

Result<ObjectPickOutcome> ObjectPickSession::pick(const document::ImageSource& source,
                                                  const ObjectPickRequest& request,
                                                  const TaskContext& task) {
    using namespace ai_segmentation;
    if (task.cancelled()) {
        return cancelled_error();
    }
    const auto included = std::count(request.labels.begin(), request.labels.end(), 1);
    if (request.points.empty() || request.points.size() != request.labels.size() || included == 0) {
        return fail(ErrorCategory::UserInput, "Cliquez d'abord sur l'objet à séparer.");
    }
    constexpr const char* kHint =
        "Déclarez SAM 2 dans les réglages IA (Préférences > IA) : il accepte les clics.";
    const std::filesystem::path settingsPath =
        request.settings_file.empty() ? std::filesystem::path(backend_settings_env_path())
                                      : request.settings_file;
    if (settingsPath.empty()) {
        return fail(ErrorCategory::OperationImpossible, "Aucun modèle IA n'est déclaré.", kHint);
    }
    auto settings = load_backend_settings(settingsPath);
    if (!settings) {
        return fail(ErrorCategory::OperationImpossible,
                    "Réglages IA illisibles : " + settings.error().message, kHint);
    }
    const std::string wanted = request.engine.empty() ? settings->preferred_id : request.engine;
    const auto found = std::find_if(settings->backends.begin(), settings->backends.end(),
                                    [&](const BackendConfig& b) { return b.id == wanted; });
    if (wanted.empty() || found == settings->backends.end() || !found->enabled) {
        return fail(ErrorCategory::OperationImpossible,
                    "Aucun modèle IA actif pour séparer les objets.", kHint);
    }
    const std::string name = found->display_name.empty() ? found->id : found->display_name;

    auto working = image::apply_pipeline(source.original, source.ops);
    if (!working) {
        return std::unexpected(working.error());
    }
    for (const auto& point : request.points) {
        if (point[0] < 0 || point[1] < 0 || point[0] >= working->width ||
            point[1] >= working->height) {
            return fail(ErrorCategory::UserInput, "Le clic est en dehors de l'image.");
        }
    }
    auto png = image::encode_png(*working);
    if (!png) {
        return std::unexpected(png.error());
    }
    const std::filesystem::path root =
        request.job_root.empty() ? std::filesystem::temp_directory_path() / "OpenStitch" / "ai-jobs"
                                 : request.job_root;
    const JobDir job(root / uniqueName());
    std::error_code ec;
    std::filesystem::create_directories(job.path(), ec);
    {
        std::ofstream out(job.path() / "input.png", std::ios::binary);
        if (ec || !out ||
            !out.write(reinterpret_cast<const char*>(png->data()),
                       static_cast<std::streamsize>(png->size()))) {
            return fail(ErrorCategory::OperationImpossible,
                        "Impossible de préparer l'image pour le modèle IA : le dossier "
                        "temporaire n'est pas accessible en écriture.");
        }
    }

    std::lock_guard lock(state_->mutex);
    const auto dropSession = [&] {
        state_->session.reset();
        state_->key.clear();
        open_ = false;
    };
    const std::string key = settingsPath.generic_string() + "|" + found->id;
    if (state_->session && state_->key != key) {
        dropSession(); // autre modèle demandé
    }
    if (!state_->session) {
        auto transport = factory_(*found);
        if (!transport) {
            return fail(ErrorCategory::OperationImpossible,
                        "Modèle IA « " + name + " » : " + transport.error().message, kHint);
        }
        SessionOptions options;
        options.start_timeout = std::chrono::seconds{180}; // PyTorch et poids avant le `hello`
        auto opened = BackendSession::open(std::move(*transport), options);
        if (!opened) {
            return fail(ErrorCategory::OperationImpossible,
                        "Modèle IA « " + name + " » : " + opened.error().message, kHint);
        }
        auto caps = opened->capabilities();
        if (!caps) {
            return fail(ErrorCategory::OperationImpossible,
                        "Modèle IA « " + name + " » : " + caps.error().message, kHint);
        }
        if (!caps->supports(PromptKind::Point)) {
            return fail(ErrorCategory::OperationImpossible,
                        "Le modèle IA « " + name + " » ne sait pas traiter les clics.", kHint);
        }
        auto health = opened->health();
        if (!health || health->state != "ready") {
            return fail(ErrorCategory::OperationImpossible,
                        "Modèle IA « " + name + " » indisponible" +
                            (health && !health->detail.empty() ? " (" + health->detail + ")"
                                                               : std::string()),
                        kHint);
        }
        state_->session.emplace(std::move(*opened));
        state_->key = key;
        state_->model_id = caps->model_id;
        open_ = true;
        ++starts_;
    }

    PredictRequest predict;
    predict.id = "desktop-object-pick";
    predict.job_dir = job.path().generic_string();
    predict.image_file = "input.png";
    Prompt prompt;
    prompt.kind = PromptKind::Point;
    prompt.points = request.points;
    prompt.labels = request.labels;
    predict.prompts = {prompt};
    std::atomic<bool> cancel{false};
    const std::stop_callback onStop(task.stop, [&cancel] { cancel = true; });
    auto result = state_->session->predict(predict, {}, &cancel);
    if (!result) {
        if (result.error().code == AiErrorCode::Cancelled) {
            return cancelled_error(); // le worker a confirmé : il reste ouvert
        }
        // Plantage, délai, réponse illisible : worker oublié, relancé au prochain clic.
        dropSession();
        return fail(ErrorCategory::OperationImpossible, "Modèle IA « " + name +
                                                            " » : " + result.error().message +
                                                            " Recliquez : le modèle sera relancé.");
    }
    if (task.cancelled()) {
        return cancelled_error();
    }
    if (result->transform.source_width != working->width ||
        result->transform.source_height != working->height) {
        return fail(ErrorCategory::OperationImpossible,
                    "Modèle IA « " + name + " » : masques d'une autre taille que l'image.");
    }
    auto masks = masks_from_predict(*result, state_->model_id);
    if (!masks) {
        return fail(ErrorCategory::OperationImpossible,
                    "Modèle IA « " + name + " » : " + masks.error().message);
    }

    ObjectPickOutcome out;
    out.width = working->width;
    out.height = working->height;
    out.engine_label = name;
    for (const auto& entry : masks->masks) {
        auto bitmap = image::load_image(job.path() / entry.file);
        if (!bitmap || bitmap->width != working->width || bitmap->height != working->height) {
            return fail(ErrorCategory::OperationImpossible,
                        "Modèle IA « " + name + " » : masque illisible ou de mauvaise taille.");
        }
        ObjectCandidate candidate;
        candidate.mask.resize(static_cast<std::size_t>(bitmap->width) * bitmap->height);
        for (std::size_t i = 0; i < candidate.mask.size(); ++i) {
            candidate.mask[i] = bitmap->rgba[i * 4] > 127 ? 1 : 0;
            candidate.area += candidate.mask[i];
        }
        if (entry.iou_reported) {
            candidate.confidence = entry.predicted_iou;
        }
        if (candidate.area > 0) {
            out.candidates.push_back(std::move(candidate));
        }
    }
    if (out.candidates.empty()) {
        return fail(ErrorCategory::OperationImpossible,
                    "Le modèle IA n'a rien trouvé sous ce clic : cliquez au milieu de l'objet.");
    }
    std::stable_sort(out.candidates.begin(), out.candidates.end(),
                     [](const auto& a, const auto& b) { return a.area < b.area; });
    double best = -1.0;
    for (std::size_t i = 0; i < out.candidates.size(); ++i) {
        const double score = out.candidates[i].confidence.value_or(-1.0);
        if (score > best) {
            best = score;
            out.suggested = i;
        }
    }
    return out;
}

Result<ObjectPickOutcome> pickObjectWithAi(const document::ImageSource& source,
                                           const ObjectPickRequest& request,
                                           const TaskContext& task,
                                           const ai_segmentation::TransportFactory& factory) {
    ObjectPickSession session(factory);
    return session.pick(source, request, task);
}

} // namespace openstitch::desktop_v2
