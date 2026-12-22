// SPDX-License-Identifier: Apache-2.0
#include "view_controller.hpp"
#include "perf_log.hpp"

#include "change_gate.hpp"
#include "task_pump.hpp"

#include "inspector_model.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <sstream>
#include <unordered_map>
#include <variant>

#include "openstitch/stitch_analysis/color_blocks.hpp"
#include "openstitch/stitch_generation/overrides.hpp"
#include "openstitch/stitch_render/segments.hpp"

namespace openstitch::desktop_v2::studio {

struct ViewController::SimData {
    std::shared_ptr<const document::Project> project;
    std::shared_ptr<const stitch::StitchSequence> sequence;
    SimulationMarks marks;
    QVariantList tracks;
    std::set<std::uint64_t> visible;
    bool imported{false};
    std::vector<OverlayJump> jumps;
    std::vector<OverlayTrim> trims;
    std::vector<std::uint32_t> stitchesBefore; // size = commands + 1
    std::vector<std::uint32_t> segmentsBefore; // visible segments prefix, size = commands + 1
    std::vector<std::size_t> layerMarks;       // positions where a new calque rank begins (0 exclu)
    std::uint64_t revision{0};
};

namespace {
constexpr std::size_t kMaxJumpLines = 20'000;

std::string valueOf(const std::string& text, const std::string& key) {
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (line.rfind(key + "=", 0) == 0) {
            return line.substr(key.size() + 1);
        }
    }
    return {};
}

bool flag(const std::string& text, const std::string& key, bool fallback) {
    const auto v = valueOf(text, key);
    return v == "1" ? true : v == "0" ? false : fallback;
}

double number(const std::string& text, const std::string& key, double fallback, double lo,
              double hi) {
    const auto v = valueOf(text, key);
    if (v.empty()) {
        return fallback;
    }
    try {
        const double parsed = std::stod(v);
        return std::isfinite(parsed) && parsed >= lo && parsed <= hi ? parsed : fallback;
    } catch (...) {
        return fallback;
    }
}

QString clock(double seconds) {
    const int total = static_cast<int>(std::lround(std::max(0.0, seconds)));
    return QStringLiteral("%1:%2").arg(total / 60).arg(total % 60, 2, 10, QLatin1Char('0'));
}
} // namespace

ViewController::ViewController(StudioController& studio, std::filesystem::path configDir,
                               QObject* parent)
    : QObject(parent), studio_(studio) {
    if (!configDir.empty()) {
        configFile_ = configDir / "studio-view.txt";
        load();
    }
    gateStamp_ = contentStamp(studio_);
    connect(&studio_, &StudioController::changed, this, [this] {
        // Filtres et compteurs : ni un statut ni un clic de sélection ne les changent.
        const auto stamp = contentStamp(studio_);
        if (stamp != gateStamp_) {
            gateStamp_ = stamp;
            emit changed();
        }
    });
    connect(&studio_, &StudioController::sceneChanged, this, &ViewController::onSceneChanged);
    attachTaskPump(tasks_, this);
    playTimer_.setInterval(33);
    connect(&playTimer_, &QTimer::timeout, this, [this] { advance(33); });
    if (studio_.scene()) {
        rebuildSimData();
    }
}

ViewController::~ViewController() {
    playTimer_.stop();
    tasks_.cancelAll();
}

void ViewController::load() {
    std::ifstream in(configFile_);
    if (!in) {
        return;
    }
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    grid_ = flag(text, "grid", grid_);
    gridStep_ = number(text, "grid_step_mm", gridStep_, 0.5, 500.0);
    guidesVisible_ = flag(text, "guides", guidesVisible_);
    rulers_ = flag(text, "rulers", rulers_);
    layerStitches_ = flag(text, "layer_stitches", layerStitches_);
    layerJumps_ = flag(text, "layer_jumps", layerJumps_);
    layerHoop_ = flag(text, "layer_hoop", layerHoop_);
    layerDensity_ = flag(text, "layer_density", layerDensity_);
    layerRisk_ = flag(text, "layer_risk", layerRisk_);
    pxPerMm100_ = number(text, "px_per_mm_100", pxPerMm100_, 1.0, 40.0);
    spm_ = static_cast<int>(number(text, "machine_spm", spm_, 100, 1500));
    speed_ = number(text, "sim_speed", speed_, 0.25, 256.0);
}

void ViewController::save() const {
    if (configFile_.empty()) {
        return;
    }
    std::error_code ec;
    std::filesystem::create_directories(configFile_.parent_path(), ec);
    const auto temp = configFile_.string() + ".tmp";
    {
        std::ofstream out(temp, std::ios::trunc);
        if (!out) {
            return;
        }
        out << "grid=" << grid_ << "\ngrid_step_mm=" << gridStep_ << "\nguides=" << guidesVisible_
            << "\nrulers=" << rulers_ << "\nlayer_stitches=" << layerStitches_
            << "\nlayer_jumps=" << layerJumps_ << "\nlayer_hoop=" << layerHoop_
            << "\nlayer_density=" << layerDensity_ << "\nlayer_risk=" << layerRisk_
            << "\npx_per_mm_100=" << pxPerMm100_ << "\nmachine_spm=" << spm_
            << "\nsim_speed=" << speed_ << "\n";
    }
    std::filesystem::rename(temp, configFile_, ec);
}

void ViewController::attachCanvas(QObject* canvas) {
    auto* next = qobject_cast<GpuCanvas*>(canvas);
    if (canvas_ == next) {
        return;
    }
    if (canvas_) {
        disconnect(canvas_, nullptr, this, nullptr);
        // Sans cela, le dernier rendu publié (image du mode réaliste, cartes) resterait par-dessus
        // ce que ce canevas affiche ensuite, par exemple l'image de départ du mode Simple.
        canvas_->setOverlays(nullptr);
    }
    canvas_ = next;
    if (canvas_) {
        connect(canvas_, &GpuCanvas::destroyed, this, [this] { canvas_.clear(); });
        connect(canvas_, &GpuCanvas::diagnosticsChanged, this, [this] {
            // Le backend n'est connu qu'après le premier rendu : republier si le chemin bascule.
            if (realistic_ && realisticOnGpu() != lastRealisticGpu_) {
                lastRealisticGpu_ = realisticOnGpu();
                publish();
            }
            emit realisticModeChanged();
        });
    }
    publish();
}

void ViewController::setRealistic(bool value) {
    if (realistic_ == value) {
        return;
    }
    realistic_ = value;
    publish(); // GPU : le calque est masqué / affiché, rien n'est recalculé si la scène est la même
    emit realisticChanged();
    emit realisticModeChanged();
}

QString ViewController::realisticMode() const {
    if (!realistic_) {
        return {};
    }
    return realisticOnGpu() ? QStringLiteral("Réaliste · GPU")
                            : QStringLiteral("Réaliste · CPU (repli)");
}

void ViewController::setRealisticStyle(const RenderSettings& settings) {
    const auto style = realisticStyleFrom(settings);
    if (style == realisticStyle_) {
        return;
    }
    realisticStyle_ = style;
    if (realistic_) {
        publish();
    }
}

void ViewController::say(const QString& text) {
    message_ = text;
    emit messageChanged();
}

int ViewController::hiddenCount() const {
    return static_cast<int>(hiddenObjectCount(studio_.session().project()));
}

// --- Filters -----------------------------------------------------------------------------------

bool ViewController::showOnlyColour(const QString& hex) {
    const QColor colour(hex);
    if (!colour.isValid()) {
        say(QStringLiteral("Couleur invalide : %1").arg(hex));
        return false;
    }
    const auto result =
        desktop_v2::showOnlyColour(studio_.session(), {static_cast<std::uint8_t>(colour.red()),
                                                       static_cast<std::uint8_t>(colour.green()),
                                                       static_cast<std::uint8_t>(colour.blue())});
    say(result.ok ? QStringLiteral("Seule la couleur %1 est affichée").arg(colour.name())
                  : QString::fromStdString(result.message));
    return result.ok;
}

bool ViewController::showOnlyType(const QString& typeId) {
    const auto result = desktop_v2::showOnlyType(studio_.session(), typeId.toStdString());
    say(result.ok ? QStringLiteral("Seuls les points « %1 » sont affichés").arg(typeId)
                  : QString::fromStdString(result.message));
    return result.ok;
}

namespace {
QVariantMap groupMap(const FilterGroup& g, const QString& label) {
    return {{QStringLiteral("id"), QString::fromStdString(g.key)},
            {QStringLiteral("label"), label},
            {QStringLiteral("total"), g.total},
            {QStringLiteral("visible"), g.visible},
            {QStringLiteral("checked"), g.visible > 0},
            {QStringLiteral("partial"), g.visible > 0 && g.visible < g.total}};
}

QString typeLabelOf(const std::string& typeId) {
    const std::string settable = settableIdOf(typeId);
    for (const auto& t : settableStitchTypes()) {
        if (t.id == settable) {
            return QString::fromUtf8(t.label.data(), static_cast<qsizetype>(t.label.size()));
        }
    }
    return typeId == "satin" ? QStringLiteral("Satin (colonnes)") : QString::fromStdString(typeId);
}
} // namespace

QVariantList ViewController::filterTypes() const {
    QVariantList out;
    for (const auto& g : typeGroups(studio_.session().project())) {
        out.push_back(groupMap(g, typeLabelOf(g.key)));
    }
    return out;
}

QVariantList ViewController::filterColours() const {
    QVariantList out;
    for (const auto& g : colourGroups(studio_.session().project())) {
        out.push_back(groupMap(g, QString::fromStdString(g.key)));
    }
    return out;
}

bool ViewController::setTypeVisible(const QString& typeId, bool visible) {
    const auto result =
        desktop_v2::setTypeVisible(studio_.session(), typeId.toStdString(), visible);
    say(result.ok ? (visible ? QStringLiteral("Type de points affiché")
                             : QStringLiteral("Type de points masqué"))
                  : QString::fromStdString(result.message));
    return result.ok;
}

bool ViewController::setColourVisible(const QString& hex, bool visible) {
    const QColor colour(hex);
    if (!colour.isValid()) {
        say(QStringLiteral("Couleur invalide : %1").arg(hex));
        return false;
    }
    const auto result = desktop_v2::setColourVisible(studio_.session(),
                                                     {static_cast<std::uint8_t>(colour.red()),
                                                      static_cast<std::uint8_t>(colour.green()),
                                                      static_cast<std::uint8_t>(colour.blue())},
                                                     visible);
    say(result.ok
            ? (visible ? QStringLiteral("Couleur affichée") : QStringLiteral("Couleur masquée"))
            : QString::fromStdString(result.message));
    return result.ok;
}

bool ViewController::setAllColours(const QString& mode) {
    const auto result = desktop_v2::setAllColours(studio_.session(), mode.toStdString());
    say(result.ok ? QStringLiteral("Couleurs mises à jour")
                  : QString::fromStdString(result.message));
    return result.ok;
}

bool ViewController::hideSmallerThan(double minAreaMm2) {
    const auto result = desktop_v2::hideSmallerThan(studio_.session(), minAreaMm2);
    say(result.ok ? QStringLiteral("Petites zones masquées")
                  : QString::fromStdString(result.message));
    return result.ok;
}

bool ViewController::showAll() {
    const auto result = desktop_v2::showAllObjects(studio_.session());
    say(result.ok ? QStringLiteral("Tous les objets sont affichés")
                  : QString::fromStdString(result.message));
    return result.ok;
}

// --- Grid, guides, layers ------------------------------------------------------------------------

void ViewController::setGridVisible(bool value) {
    if (value != grid_) {
        grid_ = value;
        save();
        publish();
        emit displayChanged();
    }
}

void ViewController::setGridStepMm(double value) {
    if (!std::isfinite(value) || value < 0.5 || value > 500.0) {
        say(QStringLiteral("Pas de grille refusé : entre 0,5 et 500 mm"));
        return;
    }
    if (value != gridStep_) {
        gridStep_ = value;
        save();
        publish();
        emit displayChanged();
    }
}

void ViewController::setGuidesVisible(bool value) {
    if (value != guidesVisible_) {
        guidesVisible_ = value;
        save();
        publish();
        emit displayChanged();
    }
}

void ViewController::setRulersVisible(bool value) {
    if (value != rulers_) {
        rulers_ = value;
        save();
        emit displayChanged();
    }
}

QVariantList ViewController::guides() const {
    QVariantList list;
    for (const double x : guidesX_) {
        list.push_back(
            QVariantMap{{QStringLiteral("vertical"), true}, {QStringLiteral("positionMm"), x}});
    }
    for (const double y : guidesY_) {
        list.push_back(
            QVariantMap{{QStringLiteral("vertical"), false}, {QStringLiteral("positionMm"), y}});
    }
    return list;
}

bool ViewController::addGuide(bool vertical, double positionMm) {
    if (!std::isfinite(positionMm) || std::abs(positionMm) > 5000.0) {
        say(QStringLiteral("Position de guide invalide"));
        return false;
    }
    auto& list = vertical ? guidesX_ : guidesY_;
    if (std::find(list.begin(), list.end(), positionMm) != list.end()) {
        say(QStringLiteral("Un guide existe déjà à cette position"));
        return false;
    }
    list.push_back(positionMm);
    std::sort(list.begin(), list.end());
    guidesVisible_ = true;
    publish();
    emit displayChanged();
    return true;
}

bool ViewController::removeGuide(int index) {
    if (index < 0 || index >= static_cast<int>(guidesX_.size() + guidesY_.size())) {
        return false;
    }
    if (index < static_cast<int>(guidesX_.size())) {
        guidesX_.erase(guidesX_.begin() + index);
    } else {
        guidesY_.erase(guidesY_.begin() + (index - static_cast<int>(guidesX_.size())));
    }
    publish();
    emit displayChanged();
    return true;
}

void ViewController::clearGuides() {
    if (guidesX_.empty() && guidesY_.empty()) {
        say(QStringLiteral("Aucun guide à effacer"));
        return;
    }
    guidesX_.clear();
    guidesY_.clear();
    publish();
    emit displayChanged();
}

void ViewController::setGuideColor(const QColor& color) {
    if (color.isValid() && color != guideColor_) {
        guideColor_ = color;
        publish();
        emit displayChanged();
    }
}

#define OS_LAYER_SETTER(Name, member)                                                              \
    void ViewController::set##Name(bool value) {                                                   \
        if (value != member) {                                                                     \
            member = value;                                                                        \
            save();                                                                                \
            publish();                                                                             \
            emit displayChanged();                                                                 \
        }                                                                                          \
    }
OS_LAYER_SETTER(LayerStitches, layerStitches_)
OS_LAYER_SETTER(LayerJumps, layerJumps_)
OS_LAYER_SETTER(LayerTrims, layerTrims_)
OS_LAYER_SETTER(LayerHoop, layerHoop_)
OS_LAYER_SETTER(LayerDensity, layerDensity_)
OS_LAYER_SETTER(LayerRisk, layerRisk_)
#undef OS_LAYER_SETTER

void ViewController::setAnalysisImage(const QString& key, std::optional<OverlayImage> image) {
    if (image) {
        images_[key] = std::move(*image);
    } else {
        images_.erase(key);
    }
    publish();
    emit displayChanged();
}

void ViewController::setMarkers(std::vector<OverlayMarker> markers) {
    markers_ = std::move(markers);
    publish();
}

// --- Zoom ------------------------------------------------------------------------------------

void ViewController::zoomRectangle() {
    if (!canvas_) {
        say(QStringLiteral("Aucun canevas pour zoomer"));
        return;
    }
    canvas_->setZoomRectMode(true);
    say(QStringLiteral("Tracez un rectangle pour zoomer"));
}

bool ViewController::zoomSelection() {
    const bool ok = canvas_ && canvas_->zoomToSelection();
    if (!ok) {
        say(QStringLiteral("Sélectionnez d'abord un objet à cadrer"));
    }
    return ok;
}

void ViewController::zoomActualSize() {
    if (canvas_) {
        canvas_->zoomToScale(pxPerMm100_);
    }
}

bool ViewController::zoomPreviousView() {
    const bool ok = canvas_ && canvas_->zoomPrevious();
    if (!ok) {
        say(QStringLiteral("Pas de vue précédente"));
    }
    return ok;
}

bool ViewController::calibrateZoom100(double measuredMm, double referenceMm) {
    if (!canvas_ || !std::isfinite(measuredMm) || !std::isfinite(referenceMm) || measuredMm < 1.0 ||
        referenceMm < 1.0) {
        say(QStringLiteral("Mesure invalide : indiquez la longueur réelle en mm"));
        return false;
    }
    const double ppm = canvas_->zoom() * referenceMm / measuredMm;
    if (ppm < 1.0 || ppm > 40.0) {
        say(QStringLiteral("Mesure incohérente avec l'écran (1 à 40 px/mm attendus)"));
        return false;
    }
    pxPerMm100_ = ppm;
    save();
    emit displayChanged();
    say(QStringLiteral("Zoom 100 % étalonné : %1 px/mm").arg(ppm, 0, 'f', 2));
    return true;
}

void ViewController::centerOnModel(double xMm, double yMm) {
    if (canvas_) {
        canvas_->centerOnScene(xMm, -yMm);
    }
}

// --- Simulation ----------------------------------------------------------------------------------

void ViewController::onSceneChanged() {
    const PerfScope perf("view.onSceneChanged");
    const auto& scene = studio_.scene();
    // Never apply offsets from the previous sequence to the new canvas while
    // its simulation data is still being prepared.
    if (!scene || (sim_ && sim_->revision != scene->revision)) {
        sim_.reset();
        stopSimulation();
        timing_ = {};
        carry_ = 0.0;
        emit scoreChanged();
    }
    if (!scene) {
        tasks_.cancelAll();
        return;
    }
    rebuildSimData();
    if (realistic_ && !realisticOnGpu()) {
        emit realisticRefreshRequested();
    }
}

void ViewController::rebuildSimData() {
    const auto scene = studio_.scene();
    if (!scene) {
        return;
    }
    tasks_.cancelAll();
    const auto revision = scene->revision;
    const auto project = scene->project;
    tasks_.submit<std::shared_ptr<const SimData>>(
        "studio.simulation",
        [project, revision, cachedSequence = scene->effectiveSequence](
            const TaskContext& task) -> Result<std::shared_ptr<const SimData>> {
            // Reuse the sequence used to build the scene. Empty scenes without stitches
            // retain the original fallback behaviour.
            auto sequence = cachedSequence;
            if (!sequence) {
                auto generated = stitch_generation::effective_sequence(*project, task);
                if (!generated) {
                    return std::unexpected(generated.error());
                }
                sequence = std::make_shared<const stitch::StitchSequence>(std::move(*generated));
            }
            auto data = std::make_shared<SimData>();
            data->project = project;
            data->revision = revision;
            data->imported = project->imported_design.has_value();
            for (const auto& object : project->embroidery_objects) {
                if (object.visible && project->calqueVisible(object)) {
                    data->visible.insert(object.id.value);
                }
            }
            data->sequence = std::move(sequence);
            data->marks = simulationMarks(*data->sequence);
            const auto& commands = data->sequence->commands;
            data->stitchesBefore.reserve(commands.size() + 1);
            data->segmentsBefore.reserve(commands.size() + 1);
            // Rang de calque (0 = fond) de chaque objet de broderie, calculé une fois : la
            // navigation par calque de la simulation s'appuie sur ce rang, pas sur l'objet.
            std::unordered_map<std::uint64_t, std::size_t> layerRankOf;
            layerRankOf.reserve(project->embroidery_objects.size());
            for (const auto& object : project->embroidery_objects) {
                layerRankOf.emplace(object.id.value, project->calqueRankOf(object));
            }
            std::uint32_t stitches = 0;
            std::uint32_t segments = 0;
            bool hasPos = false;
            float lastX = 0.0F;
            float lastY = 0.0F;
            std::uint64_t lastSource = 0;
            bool firstLayer = true;
            std::size_t lastLayerRank = 0;
            for (std::size_t i = 0; i < commands.size(); ++i) {
                data->stitchesBefore.push_back(stitches);
                data->segmentsBefore.push_back(segments);
                const auto& cmd = commands[i];
                const bool sews = cmd.type == stitch::CommandType::Stitch;
                const bool jumps = cmd.type == stitch::CommandType::Jump;
                if (sews) {
                    ++stitches;
                }
                if (!sews && !jumps) {
                    hasPos = false;
                } else {
                    // Reproduit exactement les règles de build_thread_segments : même
                    // source, mêmes conversions float mm, saut/coupe/couleur qui rompt
                    // la continuité. Le coût est payé UNE fois sur le worker.
                    const float x = static_cast<float>(cmd.pos.x.value / 1000.0);
                    const float y = static_cast<float>(-cmd.pos.y.value / 1000.0);
                    const auto source = cmd.source.value;
                    const bool moved = x != lastX || y != lastY;
                    const bool visible =
                        data->visible.contains(source) || (source == 0 && data->imported);
                    if (sews && hasPos && lastSource == source && moved && visible) {
                        ++segments;
                    }
                    lastX = x;
                    lastY = y;
                    lastSource = source;
                    hasPos = true;
                    // Même convention que les marques d'objet de simulationMarks() : une
                    // marque de calque au premier point qui change de rang, position 0 exclue.
                    const auto rankIt = layerRankOf.find(source);
                    const auto rank = rankIt != layerRankOf.end() ? rankIt->second : 0;
                    if (firstLayer || rank != lastLayerRank) {
                        if (!firstLayer && i > 0) {
                            data->layerMarks.push_back(i);
                        }
                        lastLayerRank = rank;
                        firstLayer = false;
                    }
                }
                if (commands[i].type == stitch::CommandType::Jump && i > 0 &&
                    data->jumps.size() < kMaxJumpLines) {
                    const auto& a = commands[i - 1].pos;
                    const auto& b = commands[i].pos;
                    data->jumps.push_back({a.x.value / 1000.0, -a.y.value / 1000.0,
                                           b.x.value / 1000.0, -b.y.value / 1000.0});
                }
                if ((i % 8192) == 0 && task.cancelled()) {
                    return cancelled_error();
                }
            }
            data->stitchesBefore.push_back(stitches);
            data->segmentsBefore.push_back(segments);
            // Same boundaries as the colour film, including stops and repeated threads.
            // Positions count machine commands; the label counts needle penetrations only.
            // A thread keeps its lane when it returns. A catalogue reference is
            // distinct from a free RGB colour, even when both look identical.
            using Thread = std::variant<thread_palette::ThreadKey, std::array<std::uint8_t, 3>>;
            std::map<Thread, int> lanes;
            for (const auto& block : stitch_analysis::color_blocks(*project, *data->sequence)) {
                const auto count =
                    data->stitchesBefore[block.end] - data->stitchesBefore[block.start];
                if (!count) {
                    continue;
                }
                const QColor color(block.rgb[0], block.rgb[1], block.rgb[2]);
                const auto& key = block.thread_key;
                const auto lane = lanes
                                      .try_emplace(key ? Thread{*key} : Thread{block.rgb},
                                                   static_cast<int>(lanes.size()))
                                      .first->second;
                const auto label = key ? QString::fromStdString(key->chart_id + " " + key->code)
                                       : color.name().toUpper();
                data->tracks.append(QVariantMap{{"color", color},
                                                {"lane", lane},
                                                {"label", label},
                                                {"start", static_cast<int>(block.start)},
                                                {"end", static_cast<int>(block.end)},
                                                {"firstStitch", data->stitchesBefore[block.start]},
                                                {"stitches", count}});
            }
            return std::shared_ptr<const SimData>(std::move(data));
        },
        [this, revision](Result<std::shared_ptr<const SimData>>&& result) {
            const auto scene = studio_.scene();
            if (!result || !scene || scene->revision != revision) {
                return;
            }
            sim_ = std::move(*result);
            soloTrack_ = -1;
            rebuildTiming();
            position_ = std::min<std::size_t>(position_, sim_->sequence->commands.size());
            publish();
            emit scoreChanged();
            emit simChanged();
        });
}

QVariantList ViewController::scoreTracks() const {
    return sim_ ? sim_->tracks : QVariantList{};
}

int ViewController::scorePosition() const {
    return sim_ && simActive_ ? static_cast<int>(sim_->stitchesBefore[position_]) : 0;
}

void ViewController::seekScore(int stitches) {
    if (!sim_) {
        return;
    }
    pause();
    const auto& prefix = sim_->stitchesBefore;
    const auto target = static_cast<std::uint32_t>(std::max(0, stitches));
    if (target >= prefix.back()) {
        goTo(sim_->sequence->commands.size());
        return;
    }
    // At a colour boundary skip non-sewing commands up to the next penetration.
    const auto next = std::upper_bound(prefix.begin(), prefix.end(), target);
    goTo(target == 0 ? 0 : static_cast<std::size_t>(next - prefix.begin() - 1));
}

void ViewController::isolateTrack(int index) {
    if (!sim_ || index < 0 || index >= sim_->tracks.size()) {
        return;
    }
    pause();
    soloTrack_ = index;
    simActive_ = true;
    position_ = sim_->tracks.at(index).toMap().value("end").toUInt();
    publish();
    emit simChanged();
}

int ViewController::simTotal() const {
    return sim_ ? static_cast<int>(sim_->sequence->commands.size()) : 0;
}

std::size_t ViewController::segmentsAt(std::size_t position) const {
    if (!sim_ || position >= sim_->sequence->commands.size()) {
        return CanvasOverlays::all;
    }
    // O(1) pendant la lecture et le scrub ; auparavant O(position) et allocation
    // d'une liste complète de segments à chaque frame de 33 ms.
    return sim_->segmentsBefore[position];
}

void ViewController::goTo(std::size_t position) {
    if (!sim_) {
        return;
    }
    position = std::min(position, sim_->sequence->commands.size());
    if (position == position_ && simActive_ && soloTrack_ < 0) {
        return;
    }
    soloTrack_ = -1;
    position_ = position;
    carry_ = 0.0;
    simActive_ = true;
    publish();
    emit simChanged();
}

void ViewController::startSimulation() {
    if (!sim_) {
        say(studio_.busy() ? QStringLiteral("La simulation se prépare…")
                           : QStringLiteral("Rien à simuler : ouvrez une broderie"));
        return;
    }
    soloTrack_ = -1;
    simActive_ = true;
    position_ = 0;
    carry_ = 0.0;
    publish();
    emit simChanged();
}

void ViewController::stopSimulation() {
    pause();
    soloTrack_ = -1;
    simActive_ = false;
    position_ = sim_ ? sim_->sequence->commands.size() : 0;
    publish();
    emit simChanged();
}

void ViewController::play() {
    if (!sim_) {
        return;
    }
    if (soloTrack_ >= 0) {
        position_ = sim_->tracks.at(soloTrack_).toMap().value("start").toUInt();
        soloTrack_ = -1;
    }
    if (!simActive_ || position_ >= sim_->sequence->commands.size()) {
        position_ = 0;
        simActive_ = true;
    }
    playing_ = true;
    carry_ = 0;
    playTimer_.start();
    publish();
    emit simChanged();
}

void ViewController::pause() {
    if (playing_) {
        playing_ = false;
        playTimer_.stop();
        emit simChanged();
    }
}

void ViewController::advance(int milliseconds) {
    if (!sim_ || !playing_ || milliseconds <= 0) {
        return;
    }
    const auto total = sim_->sequence->commands.size();
    const double target =
        timing_.elapsed_seconds(position_) + carry_ + speed_ * milliseconds / 1000.0;
    const auto& prefix = timing_.prefix_seconds;
    const auto it = std::upper_bound(prefix.begin(), prefix.end(), target);
    const auto next = std::min(total, static_cast<std::size_t>(it - prefix.begin() - 1));
    carry_ = std::max(0.0, target - timing_.elapsed_seconds(next));
    position_ = next;
    if (next >= total) {
        playing_ = false;
        playTimer_.stop();
    }
    publish();
    emit simChanged();
}

void ViewController::step(int delta) {
    if (!sim_) {
        return;
    }
    pause();
    const auto current =
        static_cast<std::int64_t>(simActive_ ? position_ : sim_->sequence->commands.size());
    const auto target = std::clamp<std::int64_t>(
        current + delta, 0, static_cast<std::int64_t>(sim_->sequence->commands.size()));
    simActive_ = false; // force goTo to publish even at the same position
    goTo(static_cast<std::size_t>(target));
}

void ViewController::setSimPosition(int value) {
    if (value < 0) {
        return;
    }
    simActive_ = false;
    goTo(static_cast<std::size_t>(value));
}

void ViewController::nextObject() {
    if (sim_) {
        pause();
        simActive_ = false;
        goTo(nextMark(sim_->marks.objects, position_, sim_->marks.total));
    }
}

void ViewController::previousObject() {
    if (sim_) {
        pause();
        simActive_ = false;
        goTo(previousMark(sim_->marks.objects, position_));
    }
}

void ViewController::nextColour() {
    if (sim_) {
        pause();
        simActive_ = false;
        goTo(nextMark(sim_->marks.colours, position_, sim_->marks.total));
    }
}

void ViewController::previousColour() {
    if (sim_) {
        pause();
        simActive_ = false;
        goTo(previousMark(sim_->marks.colours, position_));
    }
}

void ViewController::nextLayer() {
    if (sim_) {
        pause();
        simActive_ = false;
        goTo(nextMark(sim_->layerMarks, position_, sim_->marks.total));
    }
}

void ViewController::previousLayer() {
    if (sim_) {
        pause();
        simActive_ = false;
        goTo(previousMark(sim_->layerMarks, position_));
    }
}

void ViewController::toEnd() {
    if (sim_) {
        pause();
        simActive_ = false;
        goTo(sim_->marks.total);
    }
}

void ViewController::toStart() {
    if (sim_) {
        pause();
        simActive_ = false;
        goTo(0);
    }
}

void ViewController::setSimSpeed(double value) {
    if (!std::isfinite(value) || value < 0.25 || value > 256.0) {
        say(QStringLiteral("Vitesse refusée : entre ×0,25 et ×256"));
        return;
    }
    speed_ = value;
    save();
    emit simChanged();
}

void ViewController::setMachineSpm(int value) {
    if (value < 100 || value > 1500) {
        say(QStringLiteral("Vitesse machine refusée : 100 à 1500 points/min"));
        return;
    }
    spm_ = value;
    rebuildTiming();
    save();
    emit simChanged();
}

QString ViewController::simTimeText() const {
    if (!sim_) {
        return QStringLiteral("–");
    }
    const auto at = simActive_ ? position_ : sim_->sequence->commands.size();
    return QStringLiteral("%1 / %2 points")
        .arg(sim_->stitchesBefore[at])
        .arg(sim_->stitchesBefore.back());
}

void ViewController::rebuildTiming() {
    carry_ = 0.0;
    stitch::MachineTiming profile;
    profile.stitches_per_minute = spm_;
    timing_ = sim_ ? stitch::estimate_timing(*sim_->sequence, profile) : stitch::TimingTimeline{};
}

QString ViewController::simEstimate() const {
    if (!sim_) {
        return {};
    }
    const auto at = simActive_ ? position_ : sim_->sequence->commands.size();
    return QStringLiteral("%1 / %2 à %3 points/min max (coupes et déplacements inclus)")
        .arg(clock(timing_.elapsed_seconds(at)))
        .arg(clock(timing_.totals.seconds()))
        .arg(spm_);
}

void ViewController::setPlainDisplay(bool value) {
    if (plain_ == value) {
        return;
    }
    plain_ = value;
    publish();
    emit displayChanged();
}

int ViewController::stitchCount() const {
    return sim_ ? static_cast<int>(sim_->stitchesBefore.back()) : 0;
}

double ViewController::sewingSeconds() const {
    return sim_ ? timing_.totals.seconds() : 0.0;
}

QVariantMap ViewController::designSize() const {
    const auto& scene = studio_.scene();
    if (!sim_ || !scene) {
        return {};
    }
    if (scene->objectBounds.empty()) { // broderie machine : des points, aucun objet
        if (!scene->effectiveSequence) {
            return {};
        }
        double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
        for (const auto& command : scene->effectiveSequence->commands) {
            if (command.type == stitch::CommandType::Stitch) {
                x0 = std::min(x0, command.pos.x.value / 1000.0);
                x1 = std::max(x1, command.pos.x.value / 1000.0);
                y0 = std::min(y0, command.pos.y.value / 1000.0);
                y1 = std::max(y1, command.pos.y.value / 1000.0);
            }
        }
        if (x1 < x0) {
            return {};
        }
        return {{QStringLiteral("widthMm"), x1 - x0}, {QStringLiteral("heightMm"), y1 - y0}};
    }
    auto box = scene->objectBounds.begin()->second;
    for (const auto& [id, bounds] : scene->objectBounds) {
        box.x0 = std::min(box.x0, bounds.x0);
        box.y0 = std::min(box.y0, bounds.y0);
        box.x1 = std::max(box.x1, bounds.x1);
        box.y1 = std::max(box.y1, bounds.y1);
    }
    return {{QStringLiteral("widthMm"), box.width()}, {QStringLiteral("heightMm"), box.height()}};
}

void ViewController::publish() {
    if (!canvas_) {
        return;
    }
    auto overlays = std::make_shared<CanvasOverlays>();
    // The realistic raster replaces the flat stitches while it is on; the canvas keeps its
    // geometry untouched so switching back is instantaneous.
    const auto realistic = images_.find(QStringLiteral("realistic"));
    const bool useRaster = !simActive_ && realistic != images_.end();
    overlays->showStitches = (plain_ || layerStitches_) && !useRaster;
    if (useRaster) {
        overlays->images.push_back(realistic->second);
    }
    overlays->showHoop = plain_ || layerHoop_;
    overlays->grid = grid_ && !plain_;
    overlays->gridStepMm = gridStep_;
    overlays->guideColor = guideColor_;
    if (guidesVisible_ && !plain_) {
        overlays->guidesX = guidesX_;
        for (const double y : guidesY_) {
            overlays->guidesY.push_back(-y); // model Y up -> scene Y down
        }
    }
    if (layerDensity_ && !plain_) {
        if (const auto found = images_.find(QStringLiteral("density")); found != images_.end()) {
            overlays->images.push_back(found->second);
        }
    }
    if (layerRisk_ && !plain_) {
        if (const auto found = images_.find(QStringLiteral("risk")); found != images_.end()) {
            overlays->images.push_back(found->second);
        }
    }
    if (!plain_) {
        overlays->markers = markers_;
    }
    if (layerJumps_ && !plain_ && sim_ && soloTrack_ < 0) {
        overlays->jumps = sim_->jumps;
    }
    if (layerTrims_ && !plain_ && sim_ && soloTrack_ < 0) {
        overlays->trims = sim_->trims;
    }
    overlays->visibleSegments = simActive_ ? segmentsAt(position_) : CanvasOverlays::all;
    if (soloTrack_ >= 0) {
        overlays->firstSegment =
            segmentsAt(sim_->tracks.at(soloTrack_).toMap().value("start").toUInt());
    }
    overlays->realistic = realistic_ && realisticOnGpu();
    overlays->realisticStyle = realisticStyle_;
    canvas_->setOverlays(std::move(overlays));
}

} // namespace openstitch::desktop_v2::studio
