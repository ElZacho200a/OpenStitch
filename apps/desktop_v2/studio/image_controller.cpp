// SPDX-License-Identifier: Apache-2.0
#include "image_controller.hpp"

#include "segmentation_settings.hpp"
#include "task_pump.hpp"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>

#include <QColor>
#include <functional>
#include <map>
#include <set>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>

#include "ai_segmentation_service.hpp"
#include "openstitch/ai_segmentation/backend_registry.hpp"
#include "openstitch/commands/composite_command.hpp"
#include "openstitch/commands/project_commands.hpp"
#include "segmentation_preview.hpp"
#include "source_image_tools.hpp"

namespace openstitch::desktop_v2::studio {

namespace {

struct SegmentedLayers {
    std::vector<std::pair<ObjectId, segmentation::Segmentation>> layers;
    int skippedTransparent{0};
};

QString fromUtf8(const std::string& text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

constexpr auto kAiSettingsKey = "ai/backendsFile";
// Nom des objets du dessin IA, suivi d'un numéro : court, pour que le numéro reste lisible dans la
// liste des objets.
constexpr auto kAiDrawingName = "Dessin IA";

// Fichier de backends effectif : celui des réglages du Studio, sinon OPENSTITCH_AI_BACKENDS.
std::filesystem::path effectiveBackendsFile(const QString& chosen) {
    const QString trimmed = chosen.trimmed();
    if (!trimmed.isEmpty()) {
        return std::filesystem::path(trimmed.toStdWString());
    }
    return std::filesystem::path(ai_segmentation::backend_settings_env_path());
}

// Objets de broderie que le dessin IA de l'image active remplace : ceux nés de ses régions, et le
// dessin IA précédent (reconnu à son nom : renommé, il est gardé). Un objet verrouillé ou dessiné
// à la main n'en fait jamais partie.
std::vector<ObjectId> aiReplacedObjects(const document::Project& project) {
    std::vector<ObjectId> out;
    for (const auto& object : project.embroidery_objects) {
        const auto* shape = project.findObject(object.source_vector);
        if (shape == nullptr || project.shapeEditLocked(shape->id)) {
            continue;
        }
        const bool previousDrawing = !shape->source_region &&
                                     shape->calque == project.active_calque &&
                                     shape->name.rfind(std::string(kAiDrawingName) + " ", 0) == 0;
        if (project.fromActiveImage(*shape) || previousDrawing) {
            out.push_back(object.id);
        }
    }
    return out;
}

QString errorText(const Error& error) {
    QString text = fromUtf8(error.message);
    if (!error.detail.empty()) {
        text += QStringLiteral(" ") + fromUtf8(error.detail);
    }
    return text;
}

double numberOr(const QVariantMap& map, const char* key, double fallback) {
    const auto found = map.find(QLatin1String(key));
    if (found == map.end()) {
        return fallback;
    }
    bool ok = false;
    const double value = found->toDouble(&ok);
    return ok ? value : fallback;
}

QImage toQImage(const image::Image& img) {
    if (img.empty()) {
        return {};
    }
    return QImage(img.rgba.data(), img.width, img.height, img.width * 4, QImage::Format_RGBA8888)
        .copy();
}

std::uint64_t originalKey(const document::Project& project) {
    // Empreinte légère de l'image source : taille + quelques octets échantillonnés.
    const auto& o = project.imageSource().original;
    std::uint64_t key = (static_cast<std::uint64_t>(o.width) << 32) ^
                        static_cast<std::uint64_t>(o.height) ^ o.rgba.size();
    const std::size_t step = std::max<std::size_t>(1, o.rgba.size() / 61);
    for (std::size_t i = 0; i < o.rgba.size(); i += step) {
        key = key * 1099511628211ULL + o.rgba[i];
    }
    return key;
}

ServiceResult refuse(std::string why) {
    return {false, std::move(why)};
}

bool inRange(double v, double lo, double hi) {
    return std::isfinite(v) && v >= lo && v <= hi;
}

// Exécute le traitement demandé sur `session` (UNE commande). Source unique du chemin « appliquer »
// et du chemin « aperçu » (qui l'exécute sur une copie jetable du projet).
ServiceResult runPrep(DocumentSession& session, const QString& kind, const QVariantMap& p) {
    PrepRequest request;
    if (kind == QLatin1String("brightness_contrast")) {
        request.kind = PrepKind::BrightnessContrast;
        request.a = numberOr(p, "brightness", 0.0);
        request.b = numberOr(p, "contrast", 0.0);
    } else if (kind == QLatin1String("grayscale")) {
        request.kind = PrepKind::Grayscale;
    } else if (kind == QLatin1String("sharpen")) {
        request.kind = PrepKind::Sharpen;
        request.a = numberOr(p, "amount", 1.0);
    } else if (kind == QLatin1String("clahe")) {
        request.kind = PrepKind::Clahe;
        request.a = numberOr(p, "clip", 2.0);
    } else if (kind == QLatin1String("flip_h")) {
        request.kind = PrepKind::FlipHorizontal;
    } else if (kind == QLatin1String("flip_v")) {
        request.kind = PrepKind::FlipVertical;
    } else if (kind == QLatin1String("rotate_right")) {
        request.kind = PrepKind::RotateRight;
    } else if (kind == QLatin1String("rotate_left")) {
        request.kind = PrepKind::RotateLeft;
    } else if (kind == QLatin1String("rotate_180")) {
        request.kind = PrepKind::Rotate180;
    } else if (kind == QLatin1String("crop")) {
        request.kind = PrepKind::Crop;
        request.x = static_cast<int>(numberOr(p, "x", 0));
        request.y = static_cast<int>(numberOr(p, "y", 0));
        request.w = static_cast<int>(numberOr(p, "w", 0));
        request.h = static_cast<int>(numberOr(p, "h", 0));
    } else if (kind == QLatin1String("median") || kind == QLatin1String("bilateral") ||
               kind == QLatin1String("flatten")) {
        if (!session.project().hasActiveImage()) {
            return refuse("Le projet n'a pas d'image source.");
        }
        const double raw = numberOr(p, "strength", 1.0);
        const int maxStrength = kind == QLatin1String("median") ? 2 : 3;
        if (!inRange(raw, 1, maxStrength)) {
            return refuse("La force doit être comprise entre 1 et " + std::to_string(maxStrength) +
                          ".");
        }
        const int strength = static_cast<int>(std::lround(raw));
        image::ImageOp op = kind == QLatin1String("median")
                                ? image::ImageOp{image::MedianDenoiseOp{strength}}
                            : kind == QLatin1String("bilateral")
                                ? image::ImageOp{image::BilateralDenoiseOp{strength}}
                                : image::ImageOp{image::FlattenOp{strength}};
        session.execute(std::make_unique<commands::AppendImageOpCommand>(std::move(op)));
        return {true, {}};
    } else if (kind == QLatin1String("quantize")) {
        if (!session.project().hasActiveImage()) {
            return refuse("Le projet n'a pas d'image source.");
        }
        const double raw = numberOr(p, "colors", 8.0);
        if (!inRange(raw, 2, 64)) {
            return refuse("Le nombre de couleurs doit être compris entre 2 et 64.");
        }
        session.execute(std::make_unique<commands::AppendImageOpCommand>(
            image::QuantizeOp{static_cast<int>(std::lround(raw))}));
        return {true, {}};
    } else {
        return refuse("Traitement d'image inconnu : " + kind.toStdString());
    }
    return applyImagePrep(session, request);
}

QVariantMap field(const char* key, const QString& label, double lo, double hi, double def,
                  double step) {
    return {{QStringLiteral("key"), QLatin1String(key)},
            {QStringLiteral("label"), label},
            {QStringLiteral("min"), lo},
            {QStringLiteral("max"), hi},
            {QStringLiteral("value"), def},
            {QStringLiteral("step"), step}};
}

QVariantMap entry(const char* kind, const QString& label, const QString& group,
                  QVariantList fields = {}) {
    return {{QStringLiteral("kind"), QLatin1String(kind)},
            {QStringLiteral("label"), label},
            {QStringLiteral("group"), group},
            {QStringLiteral("fields"), fields}};
}

struct ImagePair {
    QImage before;
    QImage after;
};

} // namespace

// --- Stockage et fournisseur d'images ------------------------------------------------------

void PrepareImages::set(const QString& key, const QImage& image) {
    const std::lock_guard lock(mutex_);
    for (auto& [k, v] : images_) {
        if (k == key) {
            v = image;
            return;
        }
    }
    images_.emplace_back(key, image);
}

QImage PrepareImages::get(const QString& key) const {
    const std::lock_guard lock(mutex_);
    for (const auto& [k, v] : images_) {
        if (k == key) {
            return v;
        }
    }
    return {};
}

QImage PrepareImageProvider::requestImage(const QString& id, QSize* size,
                                          const QSize& requestedSize) {
    const QString key = id.left(id.indexOf(QLatin1Char('?')));
    QImage image = images_->get(key);
    if (image.isNull()) {
        image = QImage(1, 1, QImage::Format_ARGB32);
        image.fill(Qt::transparent);
    } else if (requestedSize.isValid() && requestedSize.width() > 0 && requestedSize.height() > 0 &&
               (image.width() > requestedSize.width() || image.height() > requestedSize.height())) {
        image = image.scaled(requestedSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    if (size != nullptr) {
        *size = image.size();
    }
    return image;
}

// --- Contrôleur ---------------------------------------------------------------------------

ImageController::ImageController(StudioController& studio, QObject* parent)
    : QObject(parent), studio_(studio) {
    attachTaskPump(tasks_, this);
    aiSettingsFile_ = QSettings().value(QLatin1String(kAiSettingsKey)).toString();
    refreshTimer_.setSingleShot(true);
    refreshTimer_.setInterval(0);
    connect(&refreshTimer_, &QTimer::timeout, this, [this] { refreshNow(); });
    aiProgressTimer_.setInterval(500);
    connect(&aiProgressTimer_, &QTimer::timeout, this, [this] {
        for (const auto& info : tasks_.running()) {
            if (info.id != aiRunTask_) {
                continue;
            }
            setBusy(true, aiProgressLabel(aiStage_, aiStageClock_.elapsed() / 1000, info.done,
                                          info.total));
        }
    });
    token_ = studio_.session().subscribe([this](ChangeKind kind) {
        const auto source = studio_.session().project().imageSourceId();
        if (kind == ChangeKind::Replaced || source != observedImageSource_) {
            observedImageSource_ = source;
            lastOriginalKey_ = 0;
            lastOps_.clear();
            if (refreshTask_ != 0) {
                (void)tasks_.cancel(refreshTask_);
                refreshTask_ = 0;
            }
            const bool hadImage = width_ > 0 && height_ > 0;
            width_ = height_ = 0;
            images_->set(QStringLiteral("before"), {});
            images_->set(QStringLiteral("after"), {});
            clearPrepPreview();
            cancelSegmentationPreview();
            if (hadImage) {
                ++imageRevision_;
                emit imagesChanged();
            }
        }
        syncPaletteFromDocument(kind == ChangeKind::Replaced);
        scheduleRefresh();
    });
    scheduleRefresh();
}

ImageController::~ImageController() {
    tasks_.cancelAll();
    studio_.session().unsubscribe(token_);
}

bool ImageController::hasImage() const {
    return studio_.session().project().hasActiveImage();
}

QStringList ImageController::imageLayers() const {
    const auto& project = studio_.session().project();
    QStringList layers;
    if (!project.original.empty()) {
        layers.append(tr("Image source"));
    }
    for (const auto& calque : project.calques) {
        if (project.findImageSource(calque.id) != nullptr) {
            layers.append(fromUtf8(calque.name));
        }
    }
    return layers;
}

QVariantList ImageController::imageLayerIds() const {
    const auto& project = studio_.session().project();
    QVariantList ids;
    if (!project.original.empty()) {
        ids.append(QVariant::fromValue<qulonglong>(0));
    }
    for (const auto& calque : project.calques) {
        if (project.findImageSource(calque.id) != nullptr) {
            ids.append(QVariant::fromValue<qulonglong>(calque.id.value));
        }
    }
    return ids;
}

bool ImageController::isLayerSegmented(qulonglong sourceId) const {
    const auto& project = studio_.session().project();
    const auto* source = project.findImageSource(ObjectId{sourceId});
    return source != nullptr && source->segmentation.has_value();
}

bool ImageController::isLayerLocked(qulonglong sourceId) const {
    if (sourceId == 0) {
        return false; // l'image source sans calque ne se verrouille pas.
    }
    const auto& project = studio_.session().project();
    for (const auto& calque : project.calques) {
        if (calque.id.value == sourceId) {
            return calque.locked;
        }
    }
    return false;
}

int ImageController::imageLayerIndex() const {
    const auto& project = studio_.session().project();
    const auto selected = project.imageSourceId();
    int index = project.original.empty() ? 0 : 1;
    if (!selected.valid()) {
        return index == 0 ? -1 : 0;
    }
    for (const auto& calque : project.calques) {
        if (calque.id == selected) {
            return index;
        }
        if (project.findImageSource(calque.id) != nullptr) {
            ++index;
        }
    }
    return -1;
}

void ImageController::selectImageLayer(int index) {
    if (index < 0) {
        return;
    }
    auto& session = studio_.session();
    const auto& project = session.project();
    if (!project.original.empty() && index-- == 0) {
        session.selectImageSource({});
        return;
    }
    for (const auto& calque : project.calques) {
        if (project.findImageSource(calque.id) != nullptr && index-- == 0) {
            session.selectImageSource(calque.id);
            return;
        }
    }
}

bool ImageController::preserveLinework() const {
    return studio_.session().project().imageSource().preserve_linework;
}

void ImageController::setPreserveLinework(bool enabled) {
    auto& session = studio_.session();
    if (session.project().imageSource().preserve_linework == enabled) {
        return;
    }
    session.execute(std::make_unique<commands::SetPreserveLineworkCommand>(enabled));
    emit changed();
}

bool ImageController::hasSegmentation() const {
    return studio_.session().project().imageSource().segmentation.has_value();
}

int ImageController::regionCount() const {
    const auto& seg = studio_.session().project().imageSource().segmentation;
    return seg ? static_cast<int>(seg->region_count()) : 0;
}

double ImageController::mmPerPx() const {
    return studio_.session().project().imageSource().mm_per_px.value;
}

int ImageController::colorCount() const {
    const auto& seg = studio_.session().project().imageSource().segmentation;
    if (!seg) {
        return 0;
    }
    std::set<std::uint32_t> colours;
    for (const auto& slot : seg->region_slots) {
        if (slot) {
            colours.insert((static_cast<std::uint32_t>(slot->rgb[0]) << 16) |
                           (static_cast<std::uint32_t>(slot->rgb[1]) << 8) | slot->rgb[2]);
        }
    }
    return static_cast<int>(colours.size());
}

QVariantList ImageController::prepCatalog() const {
    const QString tone = QStringLiteral("Tons");
    const QString clean = QStringLiteral("Nettoyage");
    const QString geom = QStringLiteral("Géométrie");
    QVariantList out;
    out.append(entry("brightness_contrast", QStringLiteral("Luminosité / contraste"), tone,
                     {field("brightness", QStringLiteral("Luminosité"), -100, 100, 0, 1),
                      field("contrast", QStringLiteral("Contraste"), -100, 100, 0, 1)}));
    out.append(entry("grayscale", QStringLiteral("Niveaux de gris"), tone));
    out.append(entry("clahe", QStringLiteral("Contraste local (CLAHE)"), tone,
                     {field("clip", QStringLiteral("Limite"), 1, 8, 2, 0.5)}));
    out.append(entry("sharpen", QStringLiteral("Netteté"), tone,
                     {field("amount", QStringLiteral("Force"), 0.05, 3, 1, 0.05)}));
    out.append(entry("median", QStringLiteral("Débruitage médian"), clean,
                     {field("strength", QStringLiteral("Force"), 1, 2, 1, 1)}));
    out.append(entry("bilateral", QStringLiteral("Lissage bilatéral"), clean,
                     {field("strength", QStringLiteral("Force"), 1, 3, 2, 1)}));
    out.append(entry("flatten", QStringLiteral("Aplatir les zones"), clean,
                     {field("strength", QStringLiteral("Force"), 1, 3, 2, 1)}));
    out.append(entry("quantize", QStringLiteral("Réduire les couleurs"), clean,
                     {field("colors", QStringLiteral("Couleurs"), 2, 64, 8, 1)}));
    out.append(entry("rotate_right", QStringLiteral("Pivoter à droite"), geom));
    out.append(entry("rotate_left", QStringLiteral("Pivoter à gauche"), geom));
    out.append(entry("rotate_180", QStringLiteral("Pivoter de 180°"), geom));
    out.append(entry("flip_h", QStringLiteral("Retourner horizontalement"), geom));
    out.append(entry("flip_v", QStringLiteral("Retourner verticalement"), geom));
    out.append(entry("crop", QStringLiteral("Recadrer"), geom,
                     {field("x", QStringLiteral("X (px)"), 0, 100000, 0, 1),
                      field("y", QStringLiteral("Y (px)"), 0, 100000, 0, 1),
                      field("w", QStringLiteral("Largeur (px)"), 8, 100000, 8, 1),
                      field("h", QStringLiteral("Hauteur (px)"), 8, 100000, 8, 1)}));
    return out;
}

QVariantMap ImageController::segmentationDefaults() const {
    const segmentation::SegmentationOptions defaults;
    return {{QStringLiteral("max_colors"), defaults.max_colors},
            {QStringLiteral("min_region_px"), defaults.min_region_px},
            {QStringLiteral("smoothing_radius_px"), 3},
            {QStringLiteral("blend_zones"), false},
            {QStringLiteral("blend_threads"), 12},
            {QStringLiteral("fine_structures"), false}};
}

QVariantMap ImageController::lastSegmentationOptions() const {
    QVariantMap options =
        lastSegmentationOptions_.isEmpty() ? segmentationDefaults() : lastSegmentationOptions_;
    // La palette est celle qui est APPLIQUÉE au document (elle survit à la fermeture et suit
    // l'annulation), pas celle de la dernière demande.
    options.remove(QStringLiteral("references"));
    if (const auto& palette = studio_.session().project().imageSource().palette) {
        QVariantList references;
        for (const auto& r : palette->references) {
            const auto hex = [](const segmentation::PaletteRgb& c) {
                return QColor(c[0], c[1], c[2]).name();
            };
            QStringList samples;
            for (const auto& s : r.samples) {
                samples << hex(s);
            }
            references.push_back(QVariantMap{{QStringLiteral("id"), r.id},
                                             {QStringLiteral("rgb"), hex(r.rgb)},
                                             {QStringLiteral("samples"), samples}});
        }
        options.insert(QStringLiteral("references"), references);
        options.insert(QStringLiteral("max_colors"), palette->max_colors);
    }
    return options;
}

void ImageController::setMessage(const QString& text, bool error) {
    message_ = text;
    messageIsError_ = error;
    emit messageChanged();
}

void ImageController::setBusy(bool busy, const QString& label) {
    if (busy_ == busy && busyLabel_ == label) {
        return;
    }
    busy_ = busy;
    busyLabel_ = busy ? label : QString();
    emit busyChanged();
}

void ImageController::scheduleRefresh() {
    refreshTimer_.start();
}

void ImageController::trackOps() {
    const auto& project = studio_.session().project();
    ops_.clear();
    for (const auto& name : imagePrepNames(project)) {
        ops_.append(fromUtf8(name));
    }
}

void ImageController::refreshNow() {
    const auto& project = studio_.session().project();
    const std::uint64_t key = project.hasActiveImage() ? originalKey(project) : 0;
    const bool same = key == lastOriginalKey_ && project.imageSource().ops == lastOps_;
    trackOps();
    if (same) {
        emit changed();
        return;
    }
    lastOriginalKey_ = key;
    lastOps_ = project.imageSource().ops;
    if (refreshTask_ != 0) {
        (void)tasks_.cancel(refreshTask_);
        refreshTask_ = 0;
    }
    if (!project.hasActiveImage()) {
        width_ = height_ = 0;
        images_->set(QStringLiteral("before"), {});
        images_->set(QStringLiteral("after"), {});
        ++imageRevision_;
        emit changed();
        emit imagesChanged();
        return;
    }
    const auto snapshot = studio_.session().snapshot();
    refreshTask_ = tasks_.submit<ImagePair>(
        "Image de travail",
        [snapshot](const TaskContext& task) -> Result<ImagePair> {
            auto after = processedImage(*snapshot);
            if (!after) {
                return std::unexpected(after.error());
            }
            if (task.cancelled()) {
                return cancelled_error();
            }
            return ImagePair{toQImage(snapshot->imageSource().original), toQImage(*after)};
        },
        [this](Result<ImagePair>&& r) {
            refreshTask_ = 0;
            if (!r) {
                setMessage(QStringLiteral("Image de travail illisible : ") + errorText(r.error()),
                           true);
                return;
            }
            images_->set(QStringLiteral("before"), r->before);
            images_->set(QStringLiteral("after"), r->after);
            width_ = r->after.width();
            height_ = r->after.height();
            ++imageRevision_;
            emit changed();
            emit imagesChanged();
        });
    emit changed();
}

QString ImageController::applyPrep(const QString& kind, const QVariantMap& params) {
    clearPrepPreview();
    const auto result = runPrep(studio_.session(), kind, params);
    if (!result.ok) {
        const auto text = fromUtf8(result.message);
        setMessage(text, true);
        return text;
    }
    // Les objets déjà générés viennent de l'ancienne image : ils sont obsolètes.
    setMessage(QStringLiteral("Traitement appliqué (Ctrl+Z pour annuler). La segmentation et les "
                              "objets sont à régénérer."),
               false);
    emit prepApplied(kind);
    return {};
}

void ImageController::previewPrep(const QString& kind, const QVariantMap& params) {
    if (prepTask_ != 0) {
        (void)tasks_.cancel(prepTask_);
        prepTask_ = 0;
    }
    if (!hasImage()) {
        setMessage(QStringLiteral("Le projet n'a pas d'image source."), true);
        return;
    }
    const auto snapshot = studio_.session().snapshot();
    setBusy(true, QStringLiteral("Aperçu du traitement"));
    prepTask_ = tasks_.submit<QImage>(
        "Aperçu du traitement",
        [snapshot, kind, params](const TaskContext& task) -> Result<QImage> {
            // Copie jetable du projet : le document vivant n'est jamais touché.
            DocumentSession scratch;
            scratch.replaceProject(*snapshot, true);
            const auto done = runPrep(scratch, kind, params);
            if (!done.ok) {
                return fail(ErrorCategory::OperationImpossible, done.message);
            }
            if (task.cancelled()) {
                return cancelled_error();
            }
            auto after = processedImage(scratch.project());
            if (!after) {
                return std::unexpected(after.error());
            }
            return toQImage(*after);
        },
        [this](Result<QImage>&& r) {
            prepTask_ = 0;
            setBusy(false);
            if (!r) {
                prepPreview_ = false;
                setMessage(errorText(r.error()), true);
                emit previewChanged();
                return;
            }
            images_->set(QStringLiteral("preview"), *r);
            prepPreview_ = true;
            ++imageRevision_;
            setMessage(QStringLiteral("Aperçu : rien n'est appliqué tant que vous ne validez pas."),
                       false);
            emit previewChanged();
            emit imagesChanged();
        });
}

void ImageController::clearPrepPreview() {
    if (prepTask_ != 0) {
        (void)tasks_.cancel(prepTask_);
        prepTask_ = 0;
        setBusy(false);
    }
    if (prepPreview_) {
        prepPreview_ = false;
        images_->set(QStringLiteral("preview"), {});
        ++imageRevision_;
        emit previewChanged();
        emit imagesChanged();
    }
}

segmentation::SegmentationOptions ImageController::optionsFrom(const QVariantMap& map) const {
    const auto chosen = segmentationSettingsFrom(map, {});
    segmentation::SegmentationOptions options;
    options.max_colors = chosen.max_colors;
    options.min_region_px = chosen.min_region_px;
    options.smoothing_radius_px = chosen.smoothing_radius_px;
    if (chosen.fine_structures) {
        options.fine_structures = segmentation::FineStructureOptions{};
    }
    options.references = chosen.references;
    return options;
}

void ImageController::previewSegmentation(const QVariantMap& optionsMap) {
    if (segTask_ != 0) {
        (void)tasks_.cancel(segTask_);
        segTask_ = 0;
    }
    if (!hasImage()) {
        setMessage(QStringLiteral("Le projet n'a pas d'image source."), true);
        return;
    }
    const auto options = optionsFrom(optionsMap);
    const auto snapshot = studio_.session().snapshot();
    // Zones de fondu (expérimental) : au pas de l'image de travail.
    const std::optional<Millimeters> blendAt =
        segmentationSettingsFrom(optionsMap, {}).blend_zones
            ? std::optional<Millimeters>{snapshot->imageSource().mm_per_px}
            : std::nullopt;
    setBusy(true, QStringLiteral("Aperçu de la segmentation"));
    segTask_ = tasks_.submit<SegmentationPreview>(
        "Aperçu de la segmentation",
        [snapshot, options, blendAt](const TaskContext& task) -> Result<SegmentationPreview> {
            auto working = processedImage(*snapshot);
            if (!working) {
                return std::unexpected(working.error());
            }
            // Même règle que l'application : l'aperçu montre ce que donnera le masque de détail.
            auto withDetail = options;
            withDetail.detail_mask =
                usableDetailMask(snapshot->imageSource(), working->width, working->height);
            return desktop_v2::previewSegmentation(*working, withDetail, task, blendAt);
        },
        [this](Result<SegmentationPreview>&& r) {
            segTask_ = 0;
            setBusy(false);
            if (!r) {
                segPreview_ = false;
                setMessage(QStringLiteral("Aperçu impossible : ") + errorText(r.error()), true);
                emit previewChanged();
                return;
            }
            images_->set(
                QStringLiteral("segmentation"),
                QImage(r->rgba.data(), r->width, r->height, r->width * 4, QImage::Format_RGBA8888)
                    .copy());
            segPreview_ = true;
            std::map<std::uint32_t, std::size_t> previewColours;
            for (std::size_t i = 0; i + 3 < r->rgba.size(); i += 4) {
                if (r->rgba[i + 3] != 0) {
                    ++previewColours[(static_cast<std::uint32_t>(r->rgba[i]) << 16) |
                                     (static_cast<std::uint32_t>(r->rgba[i + 1]) << 8) |
                                     r->rgba[i + 2]];
                }
            }
            std::vector<std::pair<std::uint32_t, std::size_t>> byArea(previewColours.begin(),
                                                                      previewColours.end());
            std::ranges::stable_sort(byArea, std::greater{},
                                     &std::pair<std::uint32_t, std::size_t>::second);
            previewColors_.clear();
            for (const auto& [colour, area] : byArea) {
                previewColors_ << QStringLiteral("#%1").arg(colour, 6, 16, QLatin1Char('0'));
            }
            segInfo_ = QStringLiteral("%1 régions, %2 couleurs, la plus petite %3 px (%4 s)")
                           .arg(r->regions)
                           .arg(previewColours.size())
                           .arg(r->smallestRegionPx)
                           .arg(r->seconds, 0, 'f', 2);
            ++imageRevision_;
            emit previewChanged();
            emit imagesChanged();
        });
}

void ImageController::cancelSegmentationPreview() {
    if (segTask_ != 0) {
        (void)tasks_.cancel(segTask_);
        segTask_ = 0;
        setBusy(false);
    }
    if (segPreview_) {
        segPreview_ = false;
        segInfo_.clear();
        previewColors_.clear();
        images_->set(QStringLiteral("segmentation"), {});
        ++imageRevision_;
        emit imagesChanged();
    }
    emit previewChanged();
}

void ImageController::applySegmentation(const QVariantMap& options) {
    startSegmentation(options, false);
}

void ImageController::applySegmentationToAllLayers(const QVariantMap& options) {
    startSegmentation(options, true);
}

void ImageController::applySegmentationToLayers(const QVariantMap& options,
                                                const QVariantList& ids) {
    std::vector<ObjectId> sources;
    sources.reserve(static_cast<std::size_t>(ids.size()));
    for (const auto& id : ids) {
        sources.emplace_back(ObjectId{id.value<qulonglong>()});
    }
    if (sources.empty()) {
        setMessage(tr("Aucun calque choisi : rien à segmenter."), true);
        return;
    }
    startSegmentation(options, true, std::move(sources));
}

void ImageController::startSegmentation(const QVariantMap& optionsMap, bool allLayers,
                                        std::vector<ObjectId> explicitSources) {
    if (!hasImage()) {
        setMessage(tr("Le projet n'a pas d'image source."), true);
        return;
    }
    if (applyTask_ != 0) {
        (void)tasks_.cancel(applyTask_);
        applyTask_ = 0;
    }
    cancelSegmentationPreview();
    const auto options = optionsFrom(optionsMap);
    const bool blendZones = segmentationSettingsFrom(optionsMap, {}).blend_zones;
    // Palette épinglée enregistrée avec la segmentation (rien en zones de fondu).
    std::optional<segmentation::SegmentationPalette> palette;
    if (!blendZones && !options.references.empty()) {
        palette = segmentation::SegmentationPalette{options.max_colors, options.references};
    }
    // « Mettre à jour les formes » reprend ces réglages (zones de fondu comprises).
    lastSegmentationOptions_ = optionsMap;
    auto& session = studio_.session();
    const auto snapshot = session.snapshot();
    const auto revision = session.revision();

    std::vector<ObjectId> sources;
    if (!explicitSources.empty()) {
        sources = std::move(explicitSources);
    } else if (allLayers) {
        if (snapshot->hasImage()) {
            sources.emplace_back();
        }
        for (const auto& calque : snapshot->calques) {
            if (snapshot->findImageSource(calque.id) != nullptr) {
                sources.push_back(calque.id);
            }
        }
    } else {
        sources.push_back(snapshot->imageSourceId());
    }
    const auto label = allLayers ? tr("Segmentation des calques") : tr("Segmentation de l'image");
    setBusy(true, label);
    applyTask_ = tasks_.submit<SegmentedLayers>(
        label.toStdString(),
        [snapshot, options, blendZones, sources = std::move(sources),
         allLayers](const TaskContext& task) -> Result<SegmentedLayers> {
            SegmentedLayers result;
            result.layers.reserve(sources.size());
            for (const ObjectId id : sources) {
                auto seg =
                    segmentImageSource(*snapshot->findImageSource(id), options, task, blendZones);
                if (!seg) {
                    if (allLayers && seg.error().code == segmentation::kTransparentImage) {
                        ++result.skippedTransparent;
                        continue;
                    }
                    auto error = std::move(seg.error());
                    if (allLayers && id.valid() && error.category != ErrorCategory::Cancelled) {
                        error.message = snapshot->findCalque(id)->name + " : " + error.message;
                    }
                    return std::unexpected(std::move(error));
                }
                result.layers.emplace_back(id, std::move(*seg));
            }
            return result;
        },
        [this, revision, allLayers, palette](Result<SegmentedLayers>&& result) {
            applyTask_ = 0;
            setBusy(false);
            if (!result) {
                setMessage(tr("Segmentation impossible : %1").arg(errorText(result.error())), true);
                return;
            }
            auto& current = studio_.session();
            if (current.revision() != revision) {
                setMessage(tr("Le document a changé pendant le calcul : relancez la segmentation."),
                           true);
                return;
            }
            if (result->layers.empty()) {
                setMessage(
                    tr("Aucun calque à segmenter : les images sont entièrement transparentes."),
                    true);
                return;
            }
            if (allLayers) {
                auto command =
                    std::make_unique<commands::CompositeCommand>("Segmenter les calques");
                for (auto& [source, seg] : result->layers) {
                    command->add(
                        std::make_unique<commands::SetSegmentationCommand>(std::move(seg), source));
                    command->add(
                        std::make_unique<commands::SetSegmentationPaletteCommand>(palette, source));
                }
                current.execute(std::move(command));
                auto message = tr("%n calque(s) segmenté(s). Ctrl+Z pour annuler.", nullptr,
                                  static_cast<int>(result->layers.size()));
                if (result->skippedTransparent > 0) {
                    message += QStringLiteral(" ") + tr("%n calque(s) transparent(s) ignoré(s).",
                                                        nullptr, result->skippedTransparent);
                }
                setMessage(message);
            } else {
                auto& [source, seg] = result->layers.front();
                const int regions = static_cast<int>(seg.region_count());
                auto command = std::make_unique<commands::CompositeCommand>("Segmenter l'image");
                command->add(
                    std::make_unique<commands::SetSegmentationCommand>(std::move(seg), source));
                command->add(
                    std::make_unique<commands::SetSegmentationPaletteCommand>(palette, source));
                current.execute(std::move(command));
                setMessage(tr("Image segmentée en %1 régions (Ctrl+Z pour annuler). Les objets "
                              "sont à régénérer.")
                               .arg(regions));
            }
            for (const auto& layer : result->layers) {
                emit segmentationAppliedToLayer(layer.first);
            }
            emit segmentationApplied(regionCount());
        });
}

void ImageController::setAiSettingsFile(const QString& path) {
    if (path == aiSettingsFile_) {
        return;
    }
    aiSettingsFile_ = path;
    QSettings().setValue(QLatin1String(kAiSettingsKey), path);
    emit aiChanged();
}

void ImageController::applyAiSegmentation(const QVariantMap& options) {
    if (!hasImage()) {
        setMessage(tr("Le projet n'a pas d'image source."), true);
        return;
    }
    if (aiRunTask_ != 0) {
        return;
    }
    cancelSegmentationPreview();
    desktop_v2::AiSegmentationRequest request;
    request.engine = options.value(QStringLiteral("engine")).toString().toStdString();
    request.settings_file = effectiveBackendsFile(aiSettingsFile_);
    request.refine_by_color = options.value(QStringLiteral("refine"), true).toBool();
    request.max_colors = static_cast<int>(numberOr(options, "max_colors", request.max_colors));
    request.min_region_px =
        static_cast<int>(numberOr(options, "min_region_px", request.min_region_px));
    auto& session = studio_.session();
    const auto snapshot = session.snapshot();
    const auto revision = session.revision();
    const ObjectId target = snapshot->imageSourceId();
    const bool classicalOnly = request.engine == desktop_v2::kAiEngineClassical;
    // « Vecteurs » : un backend qui rend un dessin (unlimited-svg) est importé en objets ; les
    // autres, et tout échec de l'import, retombent sur les régions.
    const bool toVectors =
        options.value(QStringLiteral("destination")).toString() == QLatin1String("vectors");
    request.keep_poor_drawing = toVectors;
    const double mmPerPx = snapshot->imageSource().mm_per_px.value;
    const int maxThreads =
        std::clamp(static_cast<int>(numberOr(options, "max_threads", 12)), 0, 256);
    const auto label =
        classicalOnly ? tr("Segmentation couleur (CIELAB)") : tr("Segmentation par IA");
    aiBusy_ = true;
    emit aiChanged();
    setBusy(true, label);
    if (!classicalOnly) {
        aiStage_.clear();
        aiStageClock_.start();
        aiProgressTimer_.start();
        request.on_stage = [this](std::string stage) {
            QMetaObject::invokeMethod(
                this,
                [this, stage = QString::fromStdString(stage)] {
                    if (aiRunTask_ == 0 || stage == aiStage_) {
                        return; // analyse finie ou annulée : message en retard
                    }
                    aiStage_ = stage;
                    aiStageClock_.restart();
                    emit aiPreviewChanged();
                },
                Qt::QueuedConnection);
        };
        // Aperçu progressif : écrit dans un fichier temporaire propre à chaque image reçue (le
        // nom change, QML ne garde pas une ancienne version en cache), sur le fil de l'interface.
        request.on_preview = [this](std::vector<std::uint8_t> png) {
            QMetaObject::invokeMethod(
                this,
                [this, png = std::move(png)] {
                    if (!aiBusy_) {
                        return;
                    }
                    const QString path = QDir::temp().filePath(
                        QStringLiteral("openstitch-ai-preview-%1.png").arg(++aiPreviewCount_ % 2));
                    QFile file(path);
                    if (file.open(QIODevice::WriteOnly)) {
                        file.write(reinterpret_cast<const char*>(png.data()),
                                   static_cast<qint64>(png.size()));
                        file.close();
                        aiPreview_ = QUrl::fromLocalFile(path);
                        aiPreview_.setQuery(QStringLiteral("n=%1").arg(aiPreviewCount_));
                        emit aiPreviewChanged();
                    }
                },
                Qt::QueuedConnection);
        };
    }
    aiRunTask_ = tasks_.submit<desktop_v2::AiSegmentationOutcome>(
        label.toStdString(),
        [snapshot, request](const TaskContext& task) -> Result<desktop_v2::AiSegmentationOutcome> {
            return desktop_v2::segmentWithAi(snapshot->imageSource(), request, task);
        },
        [this, revision, target, toVectors, mmPerPx,
         maxThreads](Result<desktop_v2::AiSegmentationOutcome>&& result) {
            aiProgressTimer_.stop();
            aiRunTask_ = 0;
            aiStage_.clear();
            aiPreview_.clear();
            emit aiPreviewChanged();
            aiBusy_ = false;
            setBusy(false);
            emit aiChanged();
            if (!result) {
                if (result.error().category == ErrorCategory::Cancelled) {
                    setMessage(tr("Analyse annulée : le document est intact."));
                } else {
                    setMessage(tr("Segmentation impossible : %1").arg(errorText(result.error())),
                               true);
                }
                return;
            }
            auto& current = studio_.session();
            if (current.revision() != revision) {
                setMessage(tr("Le document a changé pendant le calcul : relancez la segmentation."),
                           true);
                return;
            }
            auto outcome = std::move(*result);
            QString vectorRefusal;
            if (toVectors && !outcome.svg_layers.empty()) {
                vectorRefusal = importAiDrawing(outcome, mmPerPx, maxThreads);
                if (vectorRefusal.isEmpty()) {
                    return;
                }
                if (outcome.approximate) { // un dessin raté ne devient jamais des régions
                    setMessage(tr("Dessin IA impossible à importer (%1) : le document est intact.")
                                   .arg(vectorRefusal),
                               true);
                    return;
                }
            }
            const int regions = static_cast<int>(outcome.segmentation.region_count());
            auto command = std::make_unique<commands::CompositeCommand>("Segmenter l'image");
            command->add(std::make_unique<commands::SetSegmentationCommand>(
                std::move(outcome.segmentation), target));
            // La segmentation IA n'est pas guidée : l'ancienne palette ne la décrit plus.
            command->add(
                std::make_unique<commands::SetSegmentationPaletteCommand>(std::nullopt, target));
            current.execute(std::move(command));
            QString text = tr("%1 : image segmentée en %2 régions (Ctrl+Z pour annuler). Les "
                              "objets sont à régénérer.")
                               .arg(fromUtf8(outcome.engine_label))
                               .arg(regions);
            if (!outcome.notice.empty()) {
                text = fromUtf8(outcome.notice) + QStringLiteral(" ") + text;
            }
            if (toVectors) {
                text +=
                    outcome.svg_layers.empty()
                        ? tr(" Ce moteur ne rend pas de dessin vectoriel : résultat en régions.")
                        : tr(" Import en vecteurs impossible (%1) : résultat en régions.")
                              .arg(vectorRefusal);
            }
            // Un repli (backend demandé mais indisponible) reste visible comme avertissement.
            setMessage(text, false);
            emit segmentationAppliedToLayer(target);
            emit segmentationApplied(regionCount());
        });
}

QString ImageController::importAiDrawing(const desktop_v2::AiSegmentationOutcome& outcome,
                                         double mmPerPx, int maxThreads) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path file =
        fs::temp_directory_path(ec) /
        ("openstitch-ai-drawing-" + std::to_string(studio_.session().revision()) + ".svg");
    {
        std::ofstream out(file, std::ios::binary);
        out << outcome.svg_layers;
        if (!out) {
            return tr("fichier temporaire impossible à écrire");
        }
    }
    // Vue du dessin = image de travail : même largeur physique, centrée sur l'origine comme elle.
    QJsonObject op{{QStringLiteral("op"), QStringLiteral("import_svg")},
                   {QStringLiteral("file"), QString::fromStdString(file.generic_string())},
                   {QStringLiteral("stitch_type"), QStringLiteral("auto")},
                   {QStringLiteral("layers"), QStringLiteral("flatten")},
                   {QStringLiteral("clip_to_view"), true},
                   {QStringLiteral("drop_background"), true},
                   {QStringLiteral("width_mm"), outcome.working_width * mmPerPx},
                   // Les nuances d'un même aplat (dégradés du modèle) deviennent un seul fil.
                   {QStringLiteral("merge_distance"), 3.0},
                   {QStringLiteral("max_colors"), maxThreads},
                   {QStringLiteral("name"), QString::fromLatin1(kAiDrawingName)}};
    auto& session = studio_.session();
    const auto replaced = aiReplacedObjects(session.project());
    QJsonArray operations;
    for (const ObjectId id : replaced) {
        operations.append(QJsonObject{{QStringLiteral("op"), QStringLiteral("remove_object")},
                                      {QStringLiteral("object"), static_cast<qint64>(id.value)},
                                      {QStringLiteral("with_source"), true}});
    }
    operations.append(op);
    const QJsonObject batch{{QStringLiteral("schema"), QStringLiteral("openstitch.batch/1")},
                            {QStringLiteral("operations"), operations}};
    const auto kept = session.project().embroidery_objects.size() - replaced.size();
    const auto applied =
        session.applyBatch(QJsonDocument(batch).toJson(QJsonDocument::Compact).toStdString(),
                           "Importer le dessin IA en objets");
    fs::remove(file, ec);
    if (!applied.committed) {
        const auto& r = applied.report;
        return r.error_message.empty() ? tr("import refusé") : fromUtf8(r.error_message);
    }
    const auto created = session.project().embroidery_objects.size() - kept;
    QString text = created > 1 ? tr("Dessin importé : %1 objets.").arg(created)
                               : tr("Dessin importé : 1 objet.");
    if (!replaced.empty()) {
        text += QLatin1Char(' ') +
                (replaced.size() > 1
                     ? tr("Il remplace les %1 objets déjà tirés de l'image.").arg(replaced.size())
                     : tr("Il remplace l'objet déjà tiré de l'image."));
    }
    if (kept > 0) {
        text += QLatin1Char(' ') + (kept > 1 ? tr("%1 autres objets sont gardés.").arg(kept)
                                             : tr("Un autre objet est gardé."));
    }
    text += QLatin1Char(' ') + tr("Ctrl+Z pour annuler.");
    if (!outcome.approximate_notice.empty()) {
        text = fromUtf8(outcome.approximate_notice) + QLatin1Char(' ') + text;
    }
    setMessage(text, false);
    emit aiDrawingImported(static_cast<int>(created));
    return {};
}

QString ImageController::aiProgressLabel(const QString& stage, qint64 seconds, std::size_t done,
                                         std::size_t total) {
    const auto base = tr("Segmentation par IA");
    if (total > 0) {
        return tr("%1 — %2 %").arg(base).arg(done * 100 / total);
    }
    const auto what = stage == QLatin1String("starting_server") ? tr("démarrage du moteur")
                                                                : tr("préparation du modèle");
    return QStringLiteral("%1 — %2, %3:%4")
        .arg(base, what)
        .arg(seconds / 60)
        .arg(seconds % 60, 2, 10, QLatin1Char('0'));
}

QString ImageController::aiHint() const {
    return aiStage_ == QLatin1String("starting_server")
               ? tr("Le premier lancement prend environ 3 minutes : le moteur charge son modèle. "
                    "Les analyses suivantes démarrent tout de suite. Ne modifiez pas le projet en "
                    "attendant : le résultat serait refusé.")
               : QString();
}

void ImageController::cancelTask() {
    for (TaskId* id : {&refreshTask_, &prepTask_, &segTask_, &applyTask_, &aiTask_, &aiRunTask_}) {
        if (*id != 0) {
            (void)tasks_.cancel(*id);
            *id = 0;
        }
    }
    aiProgressTimer_.stop();
    aiStage_.clear();
    aiPreview_.clear();
    emit aiPreviewChanged();
    aiBusy_ = false;
    setBusy(false);
    emit aiChanged();
    setMessage(QStringLiteral("Calcul annulé : le document est intact."), false);
}

void ImageController::refreshAiBackends() {
    if (aiTask_ != 0) {
        return;
    }
    aiBusy_ = true;
    emit aiChanged();
    using namespace ai_segmentation;
    struct Report {
        QVariantList backends;
        QString summary;
    };
    aiTask_ = tasks_.submit<Report>(
        "Backends de segmentation IA",
        [file = aiSettingsFile_](const TaskContext&) -> Result<Report> {
            Report report;
            const auto path = effectiveBackendsFile(file);
            if (path.empty()) {
                report.summary = QStringLiteral(
                    "Aucun backend IA déclaré : indiquez le fichier de backends ci-dessous. "
                    "La segmentation classique par couleurs (CIELAB) reste disponible.");
                return report;
            }
            auto settings = load_backend_settings(path);
            if (!settings) {
                report.summary = QStringLiteral("Réglages IA illisibles : ") +
                                 fromUtf8(settings.error().message) +
                                 QStringLiteral(" Segmentation classique utilisée.");
                return report;
            }
            const auto statuses = discover_backends(*settings, process_transport_factory());
            for (const auto& status : statuses) {
                report.backends.append(QVariantMap{
                    {QStringLiteral("id"), fromUtf8(status.config.id)},
                    {QStringLiteral("name"), fromUtf8(status.config.display_name)},
                    {QStringLiteral("state"),
                     fromUtf8(std::string(backend_state_name(status.state)))},
                    {QStringLiteral("available"), status.state == BackendState::Available},
                    {QStringLiteral("diagnostics"), fromUtf8(status.diagnostics)}});
            }
            const auto resolution = resolve_backend(statuses, settings->preferred_id);
            report.summary = fromUtf8(resolution.reason);
            if (resolution.classical_fallback) {
                report.summary += QStringLiteral(" Repli : segmentation classique.");
            }
            return report;
        },
        [this](Result<Report>&& r) {
            aiTask_ = 0;
            aiBusy_ = false;
            if (r) {
                ai_ = r->backends;
                aiSummary_ = r->summary;
            } else {
                ai_.clear();
                aiSummary_ = QStringLiteral("Sondage IA impossible : ") + errorText(r.error());
            }
            emit aiChanged();
        });
}

} // namespace openstitch::desktop_v2::studio
