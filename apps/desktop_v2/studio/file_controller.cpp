// SPDX-License-Identifier: Apache-2.0
#include "file_controller.hpp"

#include "task_pump.hpp"

#include <QColor>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QProcess>
#include <QProcessEnvironment>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <set>

#include "action_controller.hpp"
#include "digitize_pipeline.hpp"
#include "export_settings.hpp"
#include "file_io.hpp"
#include "openstitch/commands/calque_commands.hpp"
#include "openstitch/document/hoop_library.hpp"
#include "openstitch/formats/svg.hpp"
#include "openstitch/image/image.hpp"
#include "openstitch/project_io/openraster.hpp"
#include "openstitch/project_ops/factory.hpp"
#include "openstitch/stitch_analysis/placement_template.hpp"
#include "openstitch/stitch_generation/overrides.hpp"
#include "production_sheet.hpp"
#include "view_tools.hpp"

namespace openstitch::desktop_v2::studio {

namespace {

// Forme du cadre telle que la voit le QML : « rectangle », « ellipse », « rounded ».
QString hoopShapeName(document::HoopShape shape) {
    switch (shape) {
    case document::HoopShape::Ellipse:
        return QStringLiteral("ellipse");
    case document::HoopShape::RoundedRectangle:
        return QStringLiteral("rounded");
    case document::HoopShape::Rectangle:
        break;
    }
    return QStringLiteral("rectangle");
}
QString userHoopShapeName(UserHoopShape shape) {
    switch (shape) {
    case UserHoopShape::Ellipse:
        return QStringLiteral("ellipse");
    case UserHoopShape::RoundedRectangle:
        return QStringLiteral("rounded");
    case UserHoopShape::Rectangle:
        break;
    }
    return QStringLiteral("rectangle");
}

QString fromUtf8(const std::string& text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

std::string toUtf8(const QString& text) {
    const auto bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

std::filesystem::path toPath(const QString& text) {
    return std::filesystem::path(text.toStdWString());
}

QString fromPath(const std::filesystem::path& path) {
    return QString::fromStdWString(path.wstring());
}

QString lowerSuffix(const QString& path) {
    return QFileInfo(path).suffix().toLower();
}

QString errorText(const Error& error) {
    QString text = fromUtf8(error.message);
    if (!error.detail.empty()) {
        text += QStringLiteral(" ") + fromUtf8(error.detail);
    }
    return text;
}

bool isImageSuffix(const QString& suffix) {
    static const std::set<QString> known{QStringLiteral("png"),  QStringLiteral("jpg"),
                                         QStringLiteral("jpeg"), QStringLiteral("bmp"),
                                         QStringLiteral("tif"),  QStringLiteral("tiff"),
                                         QStringLiteral("webp"), QStringLiteral("gif")};
    return known.contains(suffix);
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

// Écriture atomique : l'ancien fichier reste intact si l'écriture échoue.
bool writeFileAtomic(const std::filesystem::path& path, const std::string& bytes) {
    auto temp = path;
    temp += ".part";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) {
            return false;
        }
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        if (!out) {
            return false;
        }
    }
    std::error_code ec;
    std::filesystem::rename(temp, path, ec);
    if (ec) {
        std::filesystem::remove(temp, ec);
        return false;
    }
    return true;
}

std::string lockId(LockKind kind) {
    switch (kind) {
    case LockKind::None:
        return "none";
    case LockKind::BackAndForth:
        return "backforth";
    case LockKind::Triangle:
        return "triangle";
    case LockKind::MicroZigzag:
        return "microzigzag";
    }
    return "none";
}

std::optional<LockKind> parseLock(const QString& id) {
    for (const auto kind :
         {LockKind::None, LockKind::BackAndForth, LockKind::Triangle, LockKind::MicroZigzag}) {
        if (fromUtf8(lockId(kind)) == id) {
            return kind;
        }
    }
    return std::nullopt;
}

struct MachineOutcome {
    stitch::StitchStats stats;
    std::string warning; // vide : le motif tient dans le cadre / le champ / le format
};

struct SheetJob {
    ProductionSheet sheet;
    std::filesystem::path png;
};

void layoutProductionPdf(const QString& pdfPath, const ProductionSheet& s, const QImage& preview,
                         const QString& title) {
    QPdfWriter writer(pdfPath);
    writer.setPageSize(QPageSize(QPageSize::A4));
    writer.setResolution(120);
    writer.setTitle(title);
    QPainter p(&writer);
    const int margin = 60;
    int y = margin;
    QFont f = p.font();
    f.setPointSize(16);
    f.setBold(true);
    p.setFont(f);
    p.drawText(margin, y + 24, title);
    y += 60;
    f.setPointSize(10);
    f.setBold(false);
    p.setFont(f);
    const auto line = [&](const QString& text) {
        p.drawText(margin, y, text);
        y += 22;
    };
    line(QObject::tr("Motif : %1 × %2 mm — cadre : %3 × %4 mm%5")
             .arg(s.designWidthMm, 0, 'f', 1)
             .arg(s.designHeightMm, 0, 'f', 1)
             .arg(s.hoopWidthMm, 0, 'f', 0)
             .arg(s.hoopHeightMm, 0, 'f', 0)
             .arg(s.fitsHoop ? QString() : QObject::tr("  ⚠ dépasse la zone brodable")));
    line(QObject::tr("%1 objets · %2 points · %3 sauts · %4 coupes · %5 changements de fil")
             .arg(s.objects)
             .arg(s.stitches)
             .arg(s.jumps)
             .arg(s.trims)
             .arg(s.colorChanges));
    line(QObject::tr("Fil : %1 m · durée estimée : %2 min (800 points/min)")
             .arg(s.threadMetres, 0, 'f', 1)
             .arg(s.minutesAt800spm, 0, 'f', 0));
    y += 10;
    if (!preview.isNull()) {
        const int maxW = writer.width() - 2 * margin;
        const QImage scaled =
            preview.scaled(maxW, 520, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        p.drawImage(margin, y, scaled);
        y += scaled.height() + 20;
    }
    f.setBold(true);
    p.setFont(f);
    line(QObject::tr("Plan de fils (ordre de couture)"));
    f.setBold(false);
    p.setFont(f);
    int n = 1;
    for (const auto& b : s.blocks) {
        if (y > writer.height() - margin) {
            writer.newPage();
            y = margin;
        }
        p.fillRect(margin, y - 14, 18, 14, QColor(b.rgb[0], b.rgb[1], b.rgb[2]));
        p.drawRect(margin, y - 14, 18, 14);
        p.drawText(margin + 28, y,
                   QObject::tr("%1. #%2%3%4 — %5 points, %6 mm — %7")
                       .arg(n++)
                       .arg(b.rgb[0], 2, 16, QLatin1Char('0'))
                       .arg(b.rgb[1], 2, 16, QLatin1Char('0'))
                       .arg(b.rgb[2], 2, 16, QLatin1Char('0'))
                       .arg(b.stitches)
                       .arg(b.lengthMm, 0, 'f', 0)
                       .arg(fromUtf8(b.objects)));
        y += 22;
    }
    p.end();
}

} // namespace

FileController::FileController(StudioController& studio, ActionController* actions,
                               const QString& stateDir, QObject* parent)
    : QObject(parent), studio_(studio), actions_(actions) {
    if (!stateDir.isEmpty()) {
        stateDir_ = toPath(stateDir);
        std::error_code ec;
        std::filesystem::create_directories(stateDir_, ec);
        recent_ = pruneMissingRecent(loadRecentList(stateDir_ / "recent.txt"));
        userHoops_ = loadUserHoops(stateDir_ / "hoops.txt");
        autosave_ = std::make_unique<AutosaveStore>(stateDir_ / "autosave");
        recoveryPending_ = autosave_->exists();
        // Le projet vide du démarrage part lui aussi du dernier cadre choisi.
        const auto& start = studio_.session().project();
        if (!studio_.hasPath() && !studio_.dirty() && !start.hasImage() &&
            start.vector_objects.empty() && start.embroidery_objects.empty()) {
            document::Project seed;
            seedHoop(seed);
            if (!(seed.canvas == start.canvas)) {
                studio_.newProject(std::move(seed));
            }
        }
    }
    wasDirty_ = studio_.dirty();
    connect(&studio_, &StudioController::changed, this, [this] {
        noteRecentFromStudio();
        const bool dirty = studio_.dirty();
        if (wasDirty_ && !dirty) {
            clearAutosaveFile(); // enregistré : plus rien à récupérer
        }
        wasDirty_ = dirty;
    });
    connect(&studio_, &StudioController::documentReplaced, this, [this] {
        if (!studio_.dirty()) {
            clearAutosaveFile();
        }
    });
    connect(&studio_, &StudioController::loadFinished, this, [this](bool ok) {
        if (!ok) {
            setMessage(studio_.status(), true);
        } else if (message_.startsWith(QStringLiteral("Ouverture de "))) {
            // loadFinished(true) also fires after every successful scene rebuild (any edit,
            // not just opening a project) : only replace the specific "Ouverture de X…"
            // message, which otherwise lingers up to 8 s after the document is already
            // visible (QA-STUDIO-001 POP-015/UX-11), never another in-progress message.
            setMessage(QStringLiteral("Projet ouvert."));
        }
    });
    attachTaskPump(tasks_, this);
    attachTaskPump(autosaveTasks_, this);
    autosaveTimer_.setInterval(60'000);
    connect(&autosaveTimer_, &QTimer::timeout, this, [this] { autosaveInBackground(); });
    if (autosave_) {
        autosaveTimer_.start();
    }
}

FileController::~FileController() {
    autosaveTimer_.stop();
    tasks_.cancelAll();
    autosaveTasks_.waitIdle(); // sauvegarde en cours : la laisser finir (fichier cohérent)
}

void FileController::setAutosaveIntervalMs(int ms) {
    autosaveTimer_.setInterval(std::max(10, ms));
    if (autosave_) {
        autosaveTimer_.start();
    }
}

// --- État commun -------------------------------------------------------------------------------

void FileController::setMessage(const QString& text, bool error) {
    message_ = text;
    messageIsError_ = error;
    emit messageChanged();
}

void FileController::setBusy(bool busy, const QString& label) {
    busy_ = busy;
    busyLabel_ = busy ? label : QString();
    emit busyChanged();
}

bool FileController::ensureCanStartTask() {
    if (busy_) {
        setMessage(QStringLiteral("Une opération est déjà en cours : patientez ou annulez-la."),
                   true);
        return false;
    }
    return true;
}

std::filesystem::path FileController::pathOf(const QUrl& url, const char* defaultSuffix) const {
    if (!url.isLocalFile()) {
        return {};
    }
    auto path = toPath(url.toLocalFile());
    if (defaultSuffix != nullptr && !path.empty() && !path.has_extension()) {
        path += std::string(".") + defaultSuffix;
    }
    return path;
}

void FileController::cancelTask() {
    if (!busy_) {
        return;
    }
    tasks_.cancelAll();
    ++loadGeneration_;
    currentTask_ = 0;
    setBusy(false);
    setMessage(QStringLiteral("Opération annulée."));
}

// --- Contrôle des modifications non enregistrées ------------------------------------------------

void FileController::guarded(const QString& reason, std::function<void()> action) {
    if (!studio_.dirty()) {
        action();
        return;
    }
    pending_ = std::move(action);
    pendingReason_ = reason;
    pendingSaveAs_ = false;
    emit guardChanged();
}

void FileController::finishGuard(bool proceed) {
    auto action = std::move(pending_);
    pending_ = nullptr;
    pendingReason_.clear();
    pendingSaveAs_ = false;
    emit guardChanged();
    if (proceed && action) {
        action();
    }
}

void FileController::resolveGuard(const QString& choice) {
    if (!pending_) {
        return;
    }
    if (choice == QLatin1String("discard")) {
        finishGuard(true);
    } else if (choice == QLatin1String("save")) {
        if (studio_.hasPath()) {
            if (studio_.saveProject()) {
                finishGuard(true);
            } else {
                setMessage(studio_.status(), true);
                finishGuard(false); // l'enregistrement a échoué : on ne perd rien, on s'arrête
            }
        } else {
            pendingSaveAs_ = true;
            emit saveAsRequested();
        }
    } else {
        finishGuard(false);
    }
}

void FileController::guardSaveAs(const QUrl& url) {
    if (!pending_ || !pendingSaveAs_) {
        return;
    }
    if (studio_.saveProjectAs(url)) {
        finishGuard(true);
    } else {
        setMessage(studio_.status(), true);
        finishGuard(false);
    }
}

void FileController::requestNew() {
    guarded(QStringLiteral("nouveau"), [this] { doNew(); });
}

void FileController::doNew() {
    document::Project seed;
    seedHoop(seed);
    studio_.newProject(std::move(seed));
    setMessage(QStringLiteral("Nouveau projet."));
}

bool FileController::requestQuit() {
    if (!studio_.dirty()) {
        clearAutosaveFile();
        return true;
    }
    guarded(QStringLiteral("quitter"), [this] {
        clearAutosaveFile();
        emit quitApproved();
    });
    return false;
}

// --- Ouvrir : récents, glisser-déposer, ligne de commande ---------------------------------------

QVariantList FileController::recent() const {
    QVariantList list;
    for (const auto& entry : recent_) {
        const QString path = fromUtf8(entry);
        const QFileInfo info(path);
        list.push_back(QVariantMap{{QStringLiteral("path"), path},
                                   {QStringLiteral("name"), info.fileName()},
                                   {QStringLiteral("folder"), info.absolutePath()}});
    }
    return list;
}

void FileController::persistRecent() {
    if (!stateDir_.empty()) {
        (void)saveRecentList(stateDir_ / "recent.txt", recent_);
    }
    emit recentChanged();
}

void FileController::noteRecentFromStudio() {
    const std::string path = toUtf8(studio_.path());
    if (path == lastNotedPath_) {
        return;
    }
    lastNotedPath_ = path;
    if (path.empty()) {
        return;
    }
    recent_ = pushRecent(std::move(recent_), path);
    persistRecent();
}

void FileController::clearRecent() {
    recent_.clear();
    persistRecent();
}

void FileController::requestOpenRecent(int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= recent_.size()) {
        return;
    }
    const QString path = fromUtf8(recent_[static_cast<std::size_t>(index)]);
    if (!QFileInfo::exists(path)) {
        recent_ = pruneMissingRecent(recent_);
        persistRecent();
        setMessage(QStringLiteral("Ce fichier n'existe plus : %1").arg(path), true);
        return;
    }
    openPath(path);
}

QString FileController::currentFolder() const {
    return studio_.hasPath() ? QFileInfo(studio_.path()).absolutePath() : QString();
}

void FileController::revealFolder() {
    const QString folder = currentFolder();
    if (folder.isEmpty()) {
        setMessage(QStringLiteral("Enregistrez d'abord le projet pour ouvrir son dossier."), true);
        return;
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}

void FileController::openUrl(const QUrl& url) {
    if (!url.isLocalFile()) {
        setMessage(QStringLiteral("Choisissez un fichier local."), true);
        return;
    }
    openPath(url.toLocalFile());
}

void FileController::openDropped(const QVariantList& urls) {
    if (urls.size() > 1 && std::ranges::all_of(urls, [](const auto& value) {
            const auto url = value.toUrl();
            const auto suffix = lowerSuffix(url.toLocalFile());
            return url.isLocalFile() && (isImageSuffix(suffix) || suffix == QLatin1String("ora"));
        })) {
        importImageLayers(urls);
        return;
    }
    for (const auto& value : urls) {
        const QUrl url = value.toUrl();
        if (url.isLocalFile()) {
            openPath(url.toLocalFile());
            return;
        }
    }
    setMessage(QStringLiteral("Seuls les fichiers locaux peuvent être déposés."), true);
}

void FileController::openPath(const QString& path) {
    if (!QFileInfo::exists(path)) {
        setMessage(QStringLiteral("Fichier introuvable : %1").arg(path), true);
        return;
    }
    const QString suffix = lowerSuffix(path);
    if (suffix == QLatin1String("osp")) {
        guarded(QStringLiteral("ouvrir"), [this, path] { doOpenOsp(path); });
    } else if (isMachineDesignFile(toPath(path))) {
        guarded(QStringLiteral("ouvrir"), [this, path] { doOpenMachine(path); });
    } else if (suffix == QLatin1String("ora")) {
        importImageLayers({QUrl::fromLocalFile(path)});
    } else if (isImageSuffix(suffix)) {
        // Opening a raster image starts in the Image space. Segmentation,
        // vectorization and stitch generation are separate, explicit steps.
        importImage(path, {});
    } else if (suffix == QLatin1String("svg") || suffix == QLatin1String("dxf")) {
        importVector(path);
    } else {
        setMessage(QStringLiteral("Format non pris en charge : .%1 (OSP, DST, PES, JEF, EXP, "
                                  "image, ORA, SVG ou DXF attendus)")
                       .arg(suffix),
                   true);
    }
}

void FileController::doOpenOsp(const QString& path) {
    setMessage(QStringLiteral("Ouverture de %1…").arg(QFileInfo(path).fileName()));
    studio_.openProject(QUrl::fromLocalFile(path));
}

template <typename T>
void FileController::runJob(const QString& label, std::function<Result<T>(const TaskContext&)> work,
                            std::function<void(T&&)> onOk, const QString& errorPrefix) {
    if (!ensureCanStartTask()) {
        return;
    }
    const auto generation = ++loadGeneration_;
    setBusy(true, label);
    currentTask_ = tasks_.submit<T>(
        toUtf8(label), std::move(work),
        [this, generation, onOk = std::move(onOk), errorPrefix](Result<T>&& result) {
            if (generation != loadGeneration_) {
                return;
            }
            currentTask_ = 0;
            setBusy(false);
            if (!result) {
                setMessage(errorPrefix + errorText(result.error()), true);
                return;
            }
            onOk(std::move(*result));
        });
}

void FileController::doOpenMachine(const QString& path) {
    const auto file = toPath(path);
    const QString name = QFileInfo(path).fileName();
    const auto revision = studio_.session().revision();
    setMessage(QStringLiteral("Import de %1…").arg(name));
    runJob<document::Project>(
        QStringLiteral("Import de %1").arg(name),
        [file](const TaskContext&) { return loadMachineProject(file); },
        [this, name, revision](document::Project&& project) {
            if (revision != studio_.session().revision()) {
                setMessage(QStringLiteral("Document modifié pendant l'import : résultat ignoré."),
                           true);
                return;
            }
            studio_.session().selection().clear();
            // Un design importé n'a pas encore de projet enregistré.
            studio_.adoptProject(std::move(project), {}, name, true);
            setMessage(QStringLiteral("%1 importé comme broderie machine : à numériser ou à "
                                      "exporter.")
                           .arg(name));
        },
        QStringLiteral("Import impossible : "));
}

// --- Imports -----------------------------------------------------------------------------------

QVariantMap FileController::imageImportDefaults() const {
    // Physical scale is a document property. Colour count, region smoothing and
    // stitch type are intentionally NOT import settings in the four-space Studio.
    return {{QStringLiteral("heightMm"), 100.0}};
}

namespace {
Millimeters fitImageScale(Millimeters scale, const image::Image& image,
                          const document::Canvas& canvas) {
    const auto width = to_millimeters(canvas.usable_width()).value;
    const auto height = to_millimeters(canvas.usable_height()).value;
    if (width <= 0 || height <= 0 || image.width <= 0 || image.height <= 0) {
        return scale;
    }
    const double bounded = std::min({scale.value, width / image.width, height / image.height});
    const auto containsCorner = [&](double mmPerPx) {
        return canvas.contains_usable({to_micrometers(Millimeters{image.width * mmPerPx / 2}),
                                       to_micrometers(Millimeters{image.height * mmPerPx / 2})});
    };
    if (canvas.shape == document::HoopShape::Rectangle || containsCorner(bounded)) {
        return Millimeters{bounded};
    }
    // The centered bounding rectangle fits once its corner fits the curved hoop.
    double lo = 0;
    double hi = bounded;
    for (int i = 0; i < 32; ++i) {
        const double mid = (lo + hi) / 2;
        if (containsCorner(mid)) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return Millimeters{lo};
}
} // namespace

void FileController::importImageLayers(const QVariantList& urls) {
    if (urls.empty()) {
        return;
    }
    std::vector<std::pair<std::filesystem::path, std::string>> files;
    for (const auto& value : urls) {
        const auto url = value.toUrl();
        const QFileInfo info(url.toLocalFile());
        const auto suffix = info.suffix().toLower();
        if (!url.isLocalFile() || !info.isFile() ||
            (!isImageSuffix(suffix) && suffix != QLatin1String("ora"))) {
            setMessage(tr("Image locale non prise en charge : %1").arg(url.toDisplayString()),
                       true);
            return;
        }
        files.emplace_back(toPath(info.filePath()), toUtf8(info.fileName()));
    }

    using Entry = commands::ImportImageLayersCommand::Entry;
    auto& session = studio_.session();
    const auto revision = session.revision();
    const auto scale = session.project().hasActiveImage()
                           ? session.project().imageSource().mm_per_px
                           : Millimeters{0};
    runJob<std::vector<Entry>>(
        tr("Chargement des images"),
        [files = std::move(files), scale](const TaskContext& task) -> Result<std::vector<Entry>> {
            std::vector<Entry> entries;
            entries.reserve(files.size());
            auto mmPerPx = scale;
            const auto append = [&](project_io::OpenRasterLayer layer) {
                if (mmPerPx.value <= 0) {
                    mmPerPx = Millimeters{100.0 / static_cast<double>(layer.image.height)};
                }
                Entry entry;
                entry.calque.name = std::move(layer.name);
                entry.calque.visible = layer.visible;
                entry.source.mm_per_px = mmPerPx;
                entry.source.original = std::move(layer.image);
                entries.push_back(std::move(entry));
            };
            for (const auto& [file, name] : files) {
                if (task.cancelled()) {
                    return cancelled_error();
                }
                if (lowerSuffix(fromPath(file)) == QLatin1String("ora")) {
                    auto layers = project_io::load_openraster(file);
                    if (!layers) {
                        auto error = layers.error();
                        error.message = name + " : " + error.message;
                        return std::unexpected(std::move(error));
                    }
                    for (auto& layer : *layers) {
                        append(std::move(layer));
                    }
                    continue;
                }
                auto image = image::load_image(file);
                if (!image) {
                    auto error = image.error();
                    error.message = name + " : " + error.message;
                    return std::unexpected(std::move(error));
                }
                if (image->empty() || image->height <= 0) {
                    return fail(ErrorCategory::InvalidFile, "Dimensions invalides : " + name);
                }
                append({name, std::move(*image), true});
            }
            return entries;
        },
        [this, revision, scale](std::vector<Entry>&& entries) {
            auto& current = studio_.session();
            if (current.revision() != revision) {
                setMessage(tr("Le document a changé pendant l'import. Relancez l'import."), true);
                return;
            }
            const auto& project = current.project();
            if (entries.empty()) {
                return;
            }
            const auto originalScale = entries.front().source.mm_per_px;
            auto fittedScale = originalScale;
            // Existing layers share a scale; don't break registration with them.
            if (scale.value <= 0) {
                for (const auto& entry : entries) {
                    fittedScale = fitImageScale(fittedScale, entry.source.original, project.canvas);
                }
            }
            const auto background =
                project.calques.empty() &&
                        (!project.vector_objects.empty() || !project.embroidery_objects.empty() ||
                         project.hasActiveImage())
                    ? current.allocateObjectId()
                    : ObjectId{};
            for (auto& entry : entries) {
                entry.calque.id = current.allocateObjectId();
                entry.source.mm_per_px = fittedScale;
            }
            const auto first = entries.front().calque.id;
            const auto count = static_cast<int>(entries.size());
            current.execute(std::make_unique<commands::ImportImageLayersCommand>(std::move(entries),
                                                                                 background));
            current.selectImageSource(first);
            emit imageImported();
            // Un objet par calque (SEG-ENTITY-01 L7) : dire où se trouve le geste qui les brode.
            QString message =
                fittedScale.value < originalScale.value
                    ? tr("%n image(s) importée(s) et ajustée(s) au cadre.", nullptr, count)
                    : tr("%n image(s) importée(s) en calques.", nullptr, count);
            if (count > 1) {
                message += tr(" Pour broder chaque calque avec ses propres couleurs : espace "
                              "Segmentation, « Numériser chaque calque séparément ».");
            }
            setMessage(message);
        },
        tr("Chargement des images impossible : "));
}

void FileController::importImage(const QString& path, const QVariantMap& options) {
    if (!QFileInfo::exists(path)) {
        setMessage(QStringLiteral("Image introuvable : %1").arg(path), true);
        return;
    }
    if (!isImageSuffix(lowerSuffix(path))) {
        setMessage(QStringLiteral("Ce fichier n'est pas une image raster prise en charge."), true);
        return;
    }
    const double targetHeightMm = numberOr(options, "heightMm", 100.0);
    if (!std::isfinite(targetHeightMm) || targetHeightMm < 5.0 || targetHeightMm > 1000.0) {
        setMessage(QStringLiteral("Hauteur de l'image : entre 5 et 1000 mm."), true);
        return;
    }
    const QString name = QFileInfo(path).fileName();
    const auto file = toPath(path);
    const bool autoFit = !options.contains(QStringLiteral("heightMm"));
    guarded(QStringLiteral("importer"), [this, file, name, targetHeightMm, autoFit] {
        const auto revision = studio_.session().revision();
        setMessage(QStringLiteral("Chargement de l'image %1…").arg(name));
        runJob<document::Project>(
            QStringLiteral("Chargement de %1").arg(name),
            [file, targetHeightMm](const TaskContext& task) -> Result<document::Project> {
                if (task.cancelled()) {
                    return cancelled_error();
                }
                auto source = image::load_image(file);
                if (!source) {
                    return std::unexpected(source.error());
                }
                if (task.cancelled()) {
                    return cancelled_error();
                }
                if (source->height <= 0 || source->width <= 0) {
                    return fail(ErrorCategory::InvalidFile, "Dimensions de l'image invalides.");
                }
                auto project = project_ops::create_empty_project({});
                if (!project) {
                    return std::unexpected(project.error());
                }
                // Keep the original pixels unmodified. The physical scale can be
                // edited later; no segmentation, vector, or stitch data is produced.
                project->mm_per_px =
                    Millimeters{targetHeightMm / static_cast<double>(source->height)};
                project->original = std::move(*source);
                return std::move(*project);
            },
            [this, name, revision, autoFit](document::Project&& project) {
                if (revision != studio_.session().revision()) {
                    setMessage(QStringLiteral("Document modifié pendant l'import : résultat "
                                              "ignoré."),
                               true);
                    return;
                }
                const auto width = project.original.width;
                const auto height = project.original.height;
                studio_.session().selection().clear();
                seedHoop(project);
                const auto originalScale = project.mm_per_px;
                if (autoFit) {
                    project.mm_per_px =
                        fitImageScale(originalScale, project.original, project.canvas);
                }
                const bool fitted = project.mm_per_px.value < originalScale.value;
                studio_.adoptProject(std::move(project), {}, name, false);
                // Route to Image only after a successful adoption, not on selection
                // of a file or after a cancelled/failed import.
                emit imageImported();
                if (fitted) {
                    setMessage(tr("%1 importée et ajustée au cadre. Modifiez sa taille dans "
                                  "le panneau Image si nécessaire.")
                                   .arg(name));
                } else {
                    setMessage(tr("%1 importée (%2 × %3 px). Préparez l'image, puis "
                                  "passez à la segmentation.")
                                   .arg(name)
                                   .arg(width)
                                   .arg(height));
                }
            },
            QStringLiteral("Chargement de l'image impossible : "));
    });
}

void FileController::importVector(const QString& path, const QString& stitchType) {
    if (actions_ == nullptr) {
        setMessage(QStringLiteral("Import vectoriel indisponible."), true);
        return;
    }
    if (!QFileInfo::exists(path)) {
        setMessage(QStringLiteral("Fichier introuvable : %1").arg(path), true);
        return;
    }
    const QString suffix = lowerSuffix(path);
    QString refusal;
    if (suffix == QLatin1String("svg")) {
        refusal = actions_->run(QStringLiteral("file.import_svg"),
                                {{QStringLiteral("file"), path},
                                 {QStringLiteral("stitch_type"),
                                  stitchType.isEmpty() ? QStringLiteral("auto") : stitchType}});
    } else if (suffix == QLatin1String("dxf")) {
        refusal =
            actions_->run(QStringLiteral("file.import_dxf"), {{QStringLiteral("file"), path}});
    } else {
        refusal = QStringLiteral("Seuls les fichiers SVG et DXF s'importent comme tracés.");
    }
    if (!refusal.isEmpty()) {
        setMessage(QStringLiteral("Import impossible : %1").arg(refusal), true);
        return;
    }
    setMessage(QStringLiteral("%1 importé : tracés ajoutés au projet (annulable).")
                   .arg(QFileInfo(path).fileName()));
}

QVariantMap FileController::insertDesignPreview(const QUrl& url) const {
    const QString path = url.isLocalFile() ? url.toLocalFile() : url.toString();
    const auto preview = previewDesignInsert(studio_.session().project(), toPath(path));
    return {{QStringLiteral("ok"), preview.ok},
            {QStringLiteral("message"), QString::fromStdString(preview.message)},
            {QStringLiteral("name"), QFileInfo(path).fileName()},
            {QStringLiteral("machine"), preview.machine},
            {QStringLiteral("shapes"), static_cast<qulonglong>(preview.shapes)},
            {QStringLiteral("embroideries"), static_cast<qulonglong>(preview.embroideries)},
            {QStringLiteral("texts"), static_cast<qulonglong>(preview.texts)},
            {QStringLiteral("stitches"), static_cast<qulonglong>(preview.stitches)},
            {QStringLiteral("colors"), static_cast<qulonglong>(preview.colors)},
            {QStringLiteral("widthMm"), preview.widthMm},
            {QStringLiteral("heightMm"), preview.heightMm}};
}

bool FileController::insertDesign(const QUrl& url) {
    const QString path = url.isLocalFile() ? url.toLocalFile() : url.toString();
    const auto result = desktop_v2::insertDesign(studio_.session(), toPath(path));
    if (!result.ok) {
        setMessage(QString::fromStdString(result.message), true);
        return false;
    }
    setMessage(QStringLiteral("Design inséré : %1 (annulable)").arg(QFileInfo(path).fileName()));
    return true;
}

// --- Exports -----------------------------------------------------------------------------------

QVariantList FileController::machineFormats() const {
    QVariantList list;
    for (const auto& format : exportFormats()) {
        list.push_back(QVariantMap{{QStringLiteral("extension"), fromUtf8(format.extension)},
                                   {QStringLiteral("label"), fromUtf8(format.label)},
                                   {QStringLiteral("carriesColors"), format.carriesColors}});
    }
    return list;
}

QVariantList FileController::readableFilters() const {
    QVariantList list;
    for (const auto& filter : readableMachineFormats()) {
        QStringList patterns;
        for (const auto& pattern : filter.patterns) {
            patterns << fromUtf8(pattern);
        }
        list.push_back(QVariantMap{{QStringLiteral("label"), fromUtf8(filter.label)},
                                   {QStringLiteral("filter"),
                                    QStringLiteral("%1 (%2)").arg(
                                        fromUtf8(filter.label), patterns.join(QLatin1Char(' ')))}});
    }
    return list;
}

QString FileController::lastExportName() const {
    return lastExport_.empty() ? QString() : fromPath(lastExport_.filename());
}

QVariantMap FileController::exportOptions() const {
    const auto o = exportOptionsOf(studio_.session().project());
    return {{QStringLiteral("finishingEnabled"), o.finishingEnabled},
            {QStringLiteral("trimThresholdMm"), o.trimThresholdMm},
            {QStringLiteral("trimBeforeColorChange"), o.trimBeforeColorChange},
            {QStringLiteral("lockKind"), fromUtf8(lockId(o.lockKind))},
            {QStringLiteral("lockLengthMm"), o.lockLengthMm},
            {QStringLiteral("lockPasses"), o.lockPasses},
            {QStringLiteral("filterShortStitches"), o.filterShortStitches},
            {QStringLiteral("minStitchMm"), o.minStitchMm},
            {QStringLiteral("splitLongStitches"), o.splitLongStitches},
            {QStringLiteral("maxStitchMm"), o.maxStitchMm},
            {QStringLiteral("autoJoin"), o.autoJoin},
            {QStringLiteral("hiddenTravel"), o.hiddenTravel}};
}

QString FileController::setExportOptions(const QVariantMap& v) {
    auto o = exportOptionsOf(studio_.session().project());
    const auto flag = [&](const char* key, bool& target) {
        if (v.contains(QLatin1String(key))) {
            target = v.value(QLatin1String(key)).toBool();
        }
    };
    flag("finishingEnabled", o.finishingEnabled);
    flag("trimBeforeColorChange", o.trimBeforeColorChange);
    flag("filterShortStitches", o.filterShortStitches);
    flag("splitLongStitches", o.splitLongStitches);
    flag("autoJoin", o.autoJoin);
    flag("hiddenTravel", o.hiddenTravel);
    o.trimThresholdMm = numberOr(v, "trimThresholdMm", o.trimThresholdMm);
    o.lockLengthMm = numberOr(v, "lockLengthMm", o.lockLengthMm);
    o.lockPasses = static_cast<int>(numberOr(v, "lockPasses", o.lockPasses));
    o.minStitchMm = numberOr(v, "minStitchMm", o.minStitchMm);
    o.maxStitchMm = numberOr(v, "maxStitchMm", o.maxStitchMm);
    if (v.contains(QStringLiteral("lockKind"))) {
        const auto kind = parseLock(v.value(QStringLiteral("lockKind")).toString());
        if (!kind) {
            return QStringLiteral("Type de point d'arrêt inconnu.");
        }
        o.lockKind = *kind;
    }
    const auto result = desktop_v2::setExportOptions(studio_.session(), o);
    return result.ok ? QString() : fromUtf8(result.message);
}

void FileController::requestExportCheck(const QString& formatExtension) {
    const auto generation = ++exportCheckGeneration_;
    const auto snapshot = studio_.session().snapshot();
    const auto extension = toUtf8(formatExtension.toLower());
    exportCheckText_ = QStringLiteral("Vérification…");
    emit exportCheckChanged();
    // Tâche indépendante de `runJob` : pas de voile « occupé », et une demande plus récente
    // (autre format, autre document) rend la réponse précédente caduque.
    tasks_.submit<ExportCheck>(
        "studio.export-check",
        [snapshot, extension](const TaskContext&) -> Result<ExportCheck> {
            return checkExport(*snapshot, extension);
        },
        [this, generation](Result<ExportCheck>&& result) {
            if (generation != exportCheckGeneration_) {
                return;
            }
            exportCheckText_ = result ? fromUtf8(result->summary()) : errorText(result.error());
            emit exportCheckChanged();
        });
}

void FileController::exportMachine(const QUrl& url, const QVariantMap& options) {
    auto path = pathOf(url);
    if (path.empty()) {
        setMessage(QStringLiteral("Choisissez un fichier local."), true);
        return;
    }
    if (!options.isEmpty()) {
        QVariantMap settings = options;
        settings.remove(QStringLiteral("format"));
        if (!settings.isEmpty()) {
            const auto refusal = setExportOptions(settings);
            if (!refusal.isEmpty() && !refusal.startsWith(QLatin1String("Ces options sont déjà"))) {
                setMessage(QStringLiteral("Réglages d'export refusés : %1").arg(refusal), true);
                return;
            }
        }
    }
    QString extension = QString::fromStdWString(path.extension().wstring()).mid(1).toLower();
    if (extension.isEmpty()) {
        extension = options.value(QStringLiteral("format"), QStringLiteral("dst")).toString();
        path += "." + extension.toStdString();
    }
    const auto known = exportFormats();
    if (std::ranges::none_of(
            known, [&](const ExportFormat& f) { return f.extension == toUtf8(extension); })) {
        QStringList names;
        for (const auto& f : known) {
            names << fromUtf8(f.extension);
        }
        setMessage(QStringLiteral("Format d'export inconnu : .%1 (disponibles : %2)")
                       .arg(extension, names.join(QStringLiteral(", "))),
                   true);
        return;
    }
    runMachineExport(path);
}

void FileController::confirmMachineExport(bool proceed) {
    if (!pendingExport_) {
        return;
    }
    const auto path = *pendingExport_;
    const auto revision = pendingExportRevision_;
    pendingExport_.reset();
    if (!proceed) {
        setMessage(QStringLiteral("Export annulé."));
        return;
    }
    // Do not let approval for an old revision bypass checks on a modified design.
    if (studio_.session().revision() != revision) {
        setMessage(QStringLiteral("Le motif a changé : relancez l'export."), true);
        return;
    }
    runMachineExport(path, true);
}

void FileController::runMachineExport(const std::filesystem::path& path, bool confirmed) {
    const auto snapshot = studio_.session().snapshot();
    const std::string extension = [&] {
        auto e = path.extension().string();
        if (!e.empty() && e.front() == '.') {
            e.erase(0, 1);
        }
        std::ranges::transform(e, e.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return e;
    }();
    if (!confirmed) {
        const auto revision = studio_.session().revision();
        // checkExport generates the effective stitch sequence: keep it off the UI thread.
        runJob<ExportCheck>(
            QStringLiteral("Vérification des limites d'export"),
            [snapshot, extension](const TaskContext&) -> Result<ExportCheck> {
                return checkExport(*snapshot, extension);
            },
            [this, path, revision](ExportCheck&& check) {
                if (revision != studio_.session().revision()) {
                    setMessage(QStringLiteral("Le motif a changé pendant la vérification : "
                                              "relancez l'export."),
                               true);
                    return;
                }
                if (!check.ok) {
                    const QString reason = fromUtf8(check.message);
                    setMessage(QStringLiteral("Export impossible : %1").arg(reason), true);
                    return;
                }
                if (!check.fitsHoop || !check.fitsMachineField || !check.formatAccepted) {
                    pendingExport_ = path;
                    pendingExportRevision_ = revision;
                    setMessage(QStringLiteral("Export à confirmer : limites dépassées."));
                    emit exportConfirmationRequested(fromUtf8(check.summary()));
                    return;
                }
                runMachineExport(path, true);
            },
            QStringLiteral("Vérification d'export impossible : "));
        return;
    }
    pendingExport_.reset();
    const QString name = fromPath(path.filename());
    setMessage(QStringLiteral("Export de %1 en cours…").arg(name));
    runJob<MachineOutcome>(
        QStringLiteral("Export %1").arg(name),
        [snapshot, path, extension](const TaskContext& task) -> Result<MachineOutcome> {
            auto stats = export_project_file(snapshot, path, task);
            if (!stats) {
                return std::unexpected(stats.error());
            }
            MachineOutcome out{*stats, {}};
            const auto check = checkExport(*snapshot, extension);
            if (check.ok && (!check.fitsHoop || !check.fitsMachineField || !check.formatAccepted)) {
                out.warning = check.summary();
            }
            return out;
        },
        [this, path, name](MachineOutcome&& out) {
            lastExport_ = path;
            emit exportChanged();
            QString text =
                QStringLiteral("%1 écrit (%2 points).").arg(name).arg(out.stats.stitches);
            if (!out.warning.empty()) {
                text += QStringLiteral(" Attention : ") + fromUtf8(out.warning);
            }
            setMessage(text);
        },
        QStringLiteral("Export impossible : "));
}

void FileController::exportAgain() {
    if (lastExport_.empty()) {
        setMessage(QStringLiteral("Aucun export précédent : utilisez « Exporter pour la "
                                  "machine »."),
                   true);
        return;
    }
    runMachineExport(lastExport_);
}

void FileController::exportThreadList(const QUrl& url) {
    const auto path = pathOf(url, "csv");
    if (path.empty()) {
        setMessage(QStringLiteral("Choisissez un fichier local."), true);
        return;
    }
    // Génère les points effectifs : hors du fil d'interface, sur un instantané.
    const auto snapshot = studio_.session().snapshot();
    runJob<std::size_t>(
        QStringLiteral("Export de la liste des fils"),
        [snapshot, path](const TaskContext& task) -> Result<std::size_t> {
            auto sequence = stitch_generation::effective_sequence(*snapshot, task);
            if (!sequence) {
                return fail(ErrorCategory::OperationImpossible,
                            "Aucun point généré : " + sequence.error().message);
            }
            std::size_t rows = 0;
            const auto result = exportThreadListCsv(*snapshot, *sequence, path, &rows);
            if (!result.ok) {
                return fail(ErrorCategory::OperationImpossible, result.message);
            }
            return rows;
        },
        [this](std::size_t&& rows) {
            setMessage(QStringLiteral("Liste des fils exportée (%1 fils).").arg(rows));
        },
        QString());
}

void FileController::exportDxf(const QUrl& url) {
    const auto path = pathOf(url, "dxf");
    if (path.empty()) {
        setMessage(QStringLiteral("Choisissez un fichier local."), true);
        return;
    }
    std::size_t count = 0;
    const auto result = exportVectorsToDxf(studio_.session().project(), path, &count);
    if (!result.ok) {
        setMessage(QStringLiteral("Export DXF impossible : %1").arg(fromUtf8(result.message)),
                   true);
        return;
    }
    setMessage(QStringLiteral("%1 tracé(s) exporté(s) en DXF.").arg(count));
}

void FileController::exportSvg(const QUrl& url) {
    const auto path = pathOf(url, "svg");
    if (path.empty()) {
        setMessage(QStringLiteral("Choisissez un fichier local."), true);
        return;
    }
    const auto snapshot = studio_.session().snapshot();
    runJob<int>(
        QStringLiteral("Export SVG"),
        [snapshot, path](const TaskContext& task) -> Result<int> {
            auto sequence = stitch_generation::effective_sequence(*snapshot, task);
            if (!sequence) {
                return std::unexpected(sequence.error());
            }
            if (sequence->commands.empty()) {
                return fail(ErrorCategory::OperationImpossible, "Aucun point à exporter.");
            }
            if (auto written = formats::write_svg_file(path, *sequence); !written) {
                return std::unexpected(written.error());
            }
            return 0;
        },
        [this, path](int&&) {
            setMessage(QStringLiteral("SVG écrit : %1").arg(fromPath(path.filename())));
        },
        QStringLiteral("Export SVG impossible : "));
}

void FileController::exportImage(const QUrl& url, double pxPerMm, int jpegQuality) {
    const auto path = pathOf(url, "png");
    if (path.empty()) {
        setMessage(QStringLiteral("Choisissez un fichier local."), true);
        return;
    }
    if (pxPerMm < kMinPxPerMm || pxPerMm > kMaxPxPerMm) {
        setMessage(QStringLiteral("Résolution : entre 1 et 12 pixels par mm."), true);
        return;
    }
    const QString suffix = QString::fromStdWString(path.extension().wstring()).mid(1).toLower();
    const bool jpeg = suffix == QLatin1String("jpg") || suffix == QLatin1String("jpeg");
    if (!jpeg && suffix != QLatin1String("png")) {
        setMessage(QStringLiteral("Format d'image : .png ou .jpg."), true);
        return;
    }
    const auto snapshot = studio_.session().snapshot();
    // Le rendu s'écrit toujours en PNG ; le JPEG est converti à l'arrivée.
    auto png = path;
    if (jpeg) {
        png = std::filesystem::temp_directory_path() /
              ("openstitch_studio_export_" + std::to_string(snapshot->embroidery_objects.size()) +
               "_" + std::to_string(studio_.session().revision()) + ".png");
    }
    runJob<int>(
        QStringLiteral("Export de l'image"),
        [snapshot, png, pxPerMm](const TaskContext& task) -> Result<int> {
            if (auto r = export_preview_png(snapshot, png, pxPerMm, task); !r) {
                return std::unexpected(r.error());
            }
            return 0;
        },
        [this, path, png, jpeg, jpegQuality](int&&) {
            if (jpeg) {
                QImage image(fromPath(png));
                std::error_code ec;
                std::filesystem::remove(png, ec);
                // Un JPEG n'a pas de transparence : fond blanc.
                QImage flat(image.size(), QImage::Format_RGB32);
                flat.fill(Qt::white);
                QPainter painter(&flat);
                painter.drawImage(0, 0, image);
                painter.end();
                if (image.isNull() ||
                    !flat.save(fromPath(path), "JPEG", std::clamp(jpegQuality, 1, 100))) {
                    setMessage(QStringLiteral("Écriture du JPEG impossible."), true);
                    return;
                }
            }
            setMessage(QStringLiteral("Image écrite : %1").arg(fromPath(path.filename())));
        },
        QStringLiteral("Export impossible : "));
}

namespace {
#ifndef OPENSTITCH_RAYTRACE_SOURCE_SCRIPT
#define OPENSTITCH_RAYTRACE_SOURCE_SCRIPT ""
#endif

// Script de rendu photo : variable OPENSTITCH_RAYTRACE_SCRIPT, sinon à côté de l'exécutable
// (déploiement), sinon dans les sources (Studio lancé depuis le build).
QString raytraceScript() {
    const QString forced = qEnvironmentVariable("OPENSTITCH_RAYTRACE_SCRIPT");
    if (!forced.isEmpty()) {
        return forced;
    }
    const QString deployed = QCoreApplication::applicationDirPath() +
                             QStringLiteral("/tools/raytrace/render_mitsuba.py");
    if (QFileInfo::exists(deployed)) {
        return deployed;
    }
    return QString::fromUtf8(OPENSTITCH_RAYTRACE_SOURCE_SCRIPT);
}

struct PhotoRenderJob {
    std::size_t segments{0};
    QString engineLine;
    double seconds{0.0};
};

// Pas d'application externe en mode sans écran (tests QTest headless).
bool canLaunchExternalApps() {
    return QGuiApplication::platformName() != QLatin1String("offscreen");
}
} // namespace

void FileController::exportPhotoRender(const QUrl& url, const QVariantMap& options) {
    const auto path = pathOf(url, "png");
    if (path.empty()) {
        setMessage(QStringLiteral("Choisissez un fichier local."), true);
        return;
    }
    const QString script = raytraceScript();
    if (script.isEmpty() || !QFileInfo::exists(script)) {
        setMessage(QStringLiteral("Script de rendu photo introuvable (tools/raytrace)."), true);
        return;
    }
    const QString python = qEnvironmentVariable("OPENSTITCH_PYTHON", QStringLiteral("python"));
    if (!ensureCanStartTask()) {
        return;
    }
    // Un nouveau rendu remplace la carte du précédent.
    dismissPhotoResult();
    const auto snapshot = studio_.session().snapshot();
    const auto scene =
        std::filesystem::temp_directory_path() /
        ("openstitch_photo_" + std::to_string(studio_.session().revision()) + ".json");
    const auto number = [&options](const char* key, double fallback) {
        bool ok = false;
        const double v = options.value(QString::fromLatin1(key)).toDouble(&ok);
        return ok ? v : fallback;
    };
    const double tilt = std::clamp(number("tiltDeg", 35.0), 0.0, 70.0);
    const int spp = static_cast<int>(std::clamp(number("samples", 64.0), 1.0, 4096.0));
    const double pxPerMm = std::clamp(number("pxPerMm", 10.0), 2.0, 40.0);
    const double threadWidthMm = std::clamp(number("threadWidthMm", 0.35), 0.15, 1.0);
    // Couleurs « r,g,b » : trois entiers 0..255, sinon la valeur par défaut.
    const auto rgbOption = [&options](const char* key, const char* fallback) {
        const QString text = options.value(QString::fromLatin1(key)).toString();
        const auto parts = text.split(QLatin1Char(','));
        bool valid = parts.size() == 3;
        for (const auto& part : parts) {
            bool ok = false;
            const int v = part.trimmed().toInt(&ok);
            valid = valid && ok && v >= 0 && v <= 255;
        }
        return valid ? text : QString::fromLatin1(fallback);
    };
    const QString fabric = rgbOption("fabric", "245,243,238");
    const QString background = rgbOption("background", "200,200,204");
    // Armure du tissu : liste fermée du script (tools/raytrace/render_mitsuba.py).
    static const QStringList kFabricTypes{QStringLiteral("uni"),    QStringLiteral("toile"),
                                          QStringLiteral("serge"),  QStringLiteral("jersey"),
                                          QStringLiteral("feutre"), QStringLiteral("eponge")};
    QString fabricType = options.value(QStringLiteral("fabricType")).toString();
    if (!kFabricTypes.contains(fabricType)) {
        fabricType = QStringLiteral("toile");
    }
    // Matière du fil : liste fermée du script (THREAD_TYPES).
    static const QStringList kThreadTypes{QStringLiteral("rayonne"), QStringLiteral("polyester"),
                                          QStringLiteral("coton")};
    QString threadType = options.value(QStringLiteral("threadType")).toString();
    if (!kThreadTypes.contains(threadType)) {
        threadType = QStringLiteral("rayonne");
    }
    // Réglages fins du fil, bornés ici et repassés au script (qui borne aussi).
    const QStringList threadTuning{
        QStringLiteral("--thread-gloss"),
        QString::number(std::clamp(number("threadGloss", 0.12), 0.02, 1.0)),
        QStringLiteral("--thread-spread"),
        QString::number(std::clamp(number("threadSpread", 0.30), 0.05, 1.0)),
        QStringLiteral("--thread-matte"),
        QString::number(std::clamp(number("threadMatte", 0.20), 0.0, 1.0)),
        QStringLiteral("--thread-saturation"),
        QString::number(std::clamp(number("threadSaturation", 0.35), 0.0, 2.0)),
        QStringLiteral("--thread-plies"),
        QString::number(std::clamp(static_cast<int>(number("threadPlies", 2.0)), 1, 4)),
        QStringLiteral("--twist-pitch-mm"),
        QString::number(std::clamp(number("twistPitchMm", 0.0), 0.0, 5.0)),
        QStringLiteral("--relief"),
        QString::number(std::clamp(number("relief", 0.40), 0.0, 2.0)),
        QStringLiteral("--light"),
        QString::number(std::clamp(number("light", 2.4), 0.1, 10.0))};
    runJob<PhotoRenderJob>(
        QStringLiteral("Rendu photo"),
        [snapshot, scene, path, script, python, tilt, spp, pxPerMm, threadWidthMm, fabric,
         background, fabricType, threadType,
         threadTuning](const TaskContext& task) -> Result<PhotoRenderJob> {
            PhotoRenderJob job;
            QElapsedTimer clock;
            clock.start();
            auto count = export_thread_scene(snapshot, scene, threadWidthMm, task);
            if (!count) {
                return std::unexpected(count.error());
            }
            job.segments = *count;
            QProcess process;
            process.setProcessChannelMode(QProcess::MergedChannels);
            QStringList arguments{script,
                                  fromPath(scene),
                                  fromPath(path),
                                  QStringLiteral("--spp"),
                                  QString::number(spp),
                                  QStringLiteral("--tilt"),
                                  QString::number(tilt),
                                  QStringLiteral("--px-per-mm"),
                                  QString::number(pxPerMm),
                                  QStringLiteral("--fabric"),
                                  fabric,
                                  QStringLiteral("--fabric-type"),
                                  fabricType,
                                  QStringLiteral("--thread-type"),
                                  threadType,
                                  QStringLiteral("--background"),
                                  background};
            arguments += threadTuning;
            process.start(python, arguments);
            if (!process.waitForStarted(15'000)) {
                std::error_code ec;
                std::filesystem::remove(scene, ec);
                return fail(ErrorCategory::OperationImpossible,
                            "Python introuvable pour le rendu photo",
                            "Installez Python puis « python -m pip install --user mitsuba », ou "
                            "indiquez l'interpréteur dans OPENSTITCH_PYTHON.");
            }
            // Attente par tranches : l'annulation tue le moteur.
            while (!process.waitForFinished(200)) {
                if (task.cancelled()) {
                    process.kill();
                    process.waitForFinished(5'000);
                    std::error_code ec;
                    std::filesystem::remove(scene, ec);
                    return cancelled_error();
                }
                if (process.state() == QProcess::NotRunning) {
                    break;
                }
            }
            const QString output = QString::fromUtf8(process.readAll()).trimmed();
            std::error_code ec;
            std::filesystem::remove(scene, ec);
            if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
                const QString last = output.section(QLatin1Char('\n'), -1).left(300);
                const bool noMitsuba = output.contains(QStringLiteral("No module named 'mitsuba'"));
                return fail(ErrorCategory::OperationImpossible,
                            noMitsuba ? "Mitsuba n'est pas installé"
                                      : "Le moteur de rendu photo a échoué",
                            noMitsuba ? std::string("python -m pip install --user mitsuba")
                                      : last.toStdString());
            }
            job.engineLine = output.section(QLatin1Char('\n'), -1);
            job.seconds = static_cast<double>(clock.elapsed()) / 1000.0;
            return job;
        },
        [this, path](PhotoRenderJob&& job) {
            const QString file = fromPath(path);
            // La carte persistante remplace l'ouverture automatique de la visionneuse : un
            // rendu de plusieurs minutes ne vole plus le premier plan, et son résultat reste
            // visible tant que l'utilisateur ne l'a pas fermé.
            const QSize size = QImageReader(file).size();
            photoResult_ =
                QVariantMap{{QStringLiteral("name"), fromPath(path.filename())},
                            {QStringLiteral("path"), file},
                            {QStringLiteral("seconds"), job.seconds},
                            {QStringLiteral("width"), size.width()},
                            {QStringLiteral("height"), size.height()},
                            {QStringLiteral("segments"), static_cast<qulonglong>(job.segments)}};
            emit photoResultChanged();
            setMessage(QStringLiteral("Rendu photo écrit : %1 (%2 brins)")
                           .arg(fromPath(path.filename()))
                           .arg(static_cast<qulonglong>(job.segments)));
        },
        QStringLiteral("Rendu photo impossible : "));
}

void FileController::openPhotoResult() {
    const QString file = photoResult_.value(QStringLiteral("path")).toString();
    if (file.isEmpty()) {
        return;
    }
    if (!QFileInfo::exists(file)) {
        setMessage(QStringLiteral("Image introuvable : %1").arg(QFileInfo(file).fileName()), true);
        return;
    }
    if (canLaunchExternalApps() && !QDesktopServices::openUrl(QUrl::fromLocalFile(file))) {
        setMessage(QStringLiteral("Aucune application n'ouvre les images PNG sur ce poste."), true);
    }
}

void FileController::revealPhotoResult() {
    const QString file = photoResult_.value(QStringLiteral("path")).toString();
    if (file.isEmpty() || !canLaunchExternalApps()) {
        return;
    }
#ifdef Q_OS_WIN
    if (QFileInfo::exists(file) &&
        QProcess::startDetached(QStringLiteral("explorer.exe"),
                                {QStringLiteral("/select,") + QDir::toNativeSeparators(file)})) {
        return;
    }
#endif
    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(file).absolutePath()));
}

void FileController::dismissPhotoResult() {
    if (photoResult_.isEmpty()) {
        return;
    }
    photoResult_.clear();
    emit photoResultChanged();
}

void FileController::exportProductionSheet(const QUrl& url) {
    const auto pdf = pathOf(url, "pdf");
    if (pdf.empty()) {
        setMessage(QStringLiteral("Choisissez un fichier local."), true);
        return;
    }
    const auto snapshot = studio_.session().snapshot();
    const auto png =
        std::filesystem::temp_directory_path() /
        ("openstitch_studio_sheet_" + std::to_string(studio_.session().revision()) + ".png");
    runJob<SheetJob>(
        QStringLiteral("Fiche de production"),
        [snapshot, png](const TaskContext& task) -> Result<SheetJob> {
            auto sheet = buildProductionSheet(*snapshot, task);
            if (!sheet) {
                return std::unexpected(sheet.error());
            }
            SheetJob job{std::move(*sheet), {}};
            if (job.sheet.stitches > 0 && export_preview_png(snapshot, png, 8.0, task)) {
                job.png = png;
            }
            return job;
        },
        [this, pdf](SheetJob&& job) {
            QImage preview;
            if (!job.png.empty()) {
                preview.load(fromPath(job.png));
                std::error_code ec;
                std::filesystem::remove(job.png, ec);
            }
            layoutProductionPdf(fromPath(pdf), job.sheet, preview,
                                QStringLiteral("Fiche de production — OpenStitch"));
            setMessage(QStringLiteral("Fiche écrite : %1").arg(fromPath(pdf.filename())));
        },
        QStringLiteral("Fiche impossible : "));
}

void FileController::exportPlacementTemplate(const QUrl& url, const QVariantMap& options) {
    const auto pdf = pathOf(url, "pdf");
    if (pdf.empty()) {
        setMessage(QStringLiteral("Choisissez un fichier local."), true);
        return;
    }
    const QString paper = options.value(QStringLiteral("paper"), QStringLiteral("A4")).toString();
    const auto chosen = placement_template_options(
        toUtf8(paper), options.value(QStringLiteral("landscape")).toBool(),
        toUtf8(studio_.title()));
    if (!chosen) {
        setMessage(QStringLiteral("Papier inconnu : %1 (A4, A3 ou Letter).").arg(paper), true);
        return;
    }
    const auto tpl = *chosen;
    const auto snapshot = studio_.session().snapshot();
    runJob<int>(
        QStringLiteral("Gabarit de placement"),
        [snapshot, pdf, tpl](const TaskContext& task) -> Result<int> {
            auto sequence = stitch_generation::effective_sequence(*snapshot, task);
            if (!sequence) {
                return std::unexpected(sequence.error());
            }
            if (sequence->commands.empty()) {
                return fail(ErrorCategory::OperationImpossible,
                            "Générez d'abord des points de broderie.");
            }
            const auto layout = stitch_analysis::make_placement_template(*sequence, tpl);
            if (!writeFileAtomic(pdf, stitch_analysis::placement_template_to_pdf(layout))) {
                return fail(ErrorCategory::Internal, "Le fichier PDF n'a pas pu être écrit.");
            }
            return static_cast<int>(layout.pages.size());
        },
        [this, pdf](int&& pages) {
            setMessage(QStringLiteral("Gabarit écrit : %1 (%2 page(s) à l'échelle 1:1).")
                           .arg(fromPath(pdf.filename()))
                           .arg(pages));
        },
        QStringLiteral("Gabarit impossible : "));
}

namespace {
// Résultat d'un plan d'export : toujours livré, refus compris (le dialogue l'affiche).
struct ExportPlanJob {
    QString error;
    ImageExportPlan image;
    TemplateExportPlan tpl;
};
} // namespace

void FileController::requestExportPlan(const QString& kind, const QVariantMap& options) {
    const auto snapshot = studio_.session().snapshot();
    const bool image = kind == QLatin1String("image");
    std::optional<stitch_analysis::PlacementTemplateOptions> tpl;
    const double pxPerMm = options.value(QStringLiteral("pxPerMm"), 6.0).toDouble();
    if (!image) {
        tpl = placement_template_options(
            toUtf8(options.value(QStringLiteral("paper"), QStringLiteral("A4")).toString()),
            options.value(QStringLiteral("landscape")).toBool(), toUtf8(studio_.title()));
        if (!tpl) {
            emit exportPlanReady(kind, {{QStringLiteral("ok"), false},
                                        {QStringLiteral("message"),
                                         QStringLiteral("Papier inconnu (A4, A3 ou Letter).")}});
            return;
        }
    }
    runJob<ExportPlanJob>(
        QStringLiteral("Aperçu de l'export"),
        [snapshot, image, tpl, pxPerMm](const TaskContext& task) -> Result<ExportPlanJob> {
            ExportPlanJob job;
            if (image) {
                auto plan = plan_image_export(snapshot, pxPerMm, task);
                plan ? void(job.image = *plan) : void(job.error = errorText(plan.error()));
            } else {
                auto plan = plan_placement_template(*snapshot, *tpl, task);
                plan ? void(job.tpl = *plan) : void(job.error = errorText(plan.error()));
            }
            return job;
        },
        [this, kind, image](ExportPlanJob&& job) {
            QVariantMap plan{{QStringLiteral("ok"), job.error.isEmpty()},
                             {QStringLiteral("message"), job.error}};
            if (job.error.isEmpty() && image) {
                plan.insert({{QStringLiteral("width"), job.image.width},
                             {QStringLiteral("height"), job.image.height},
                             {QStringLiteral("pxPerMm"), job.image.pxPerMm},
                             {QStringLiteral("reduced"), job.image.reduced},
                             {QStringLiteral("widthMm"), job.image.widthMm},
                             {QStringLiteral("heightMm"), job.image.heightMm}});
            } else if (job.error.isEmpty()) {
                plan.insert({{QStringLiteral("pages"), static_cast<qulonglong>(job.tpl.pages)},
                             {QStringLiteral("columns"), static_cast<qulonglong>(job.tpl.columns)},
                             {QStringLiteral("rows"), static_cast<qulonglong>(job.tpl.rows)},
                             {QStringLiteral("designWidthMm"), job.tpl.designWidthMm},
                             {QStringLiteral("designHeightMm"), job.tpl.designHeightMm},
                             {QStringLiteral("pageWidthMm"), job.tpl.pageWidthMm},
                             {QStringLiteral("pageHeightMm"), job.tpl.pageHeightMm}});
            }
            emit exportPlanReady(kind, plan);
        },
        QStringLiteral("Aperçu impossible : "));
}

// --- Cadre et machine --------------------------------------------------------------------------

QVariantList FileController::hoops() const {
    QVariantList list;
    for (const auto& h : hoopChoices()) {
        list.push_back(QVariantMap{{QStringLiteral("id"), fromUtf8(h.id)},
                                   {QStringLiteral("family"), fromUtf8(h.family)},
                                   {QStringLiteral("name"), fromUtf8(h.name)},
                                   {QStringLiteral("widthMm"), h.widthMm},
                                   {QStringLiteral("heightMm"), h.heightMm},
                                   {QStringLiteral("shape"), hoopShapeName(h.shape)},
                                   {QStringLiteral("cornerRadiusMm"), h.cornerRadiusMm}});
    }
    return list;
}

QVariantList FileController::machines() const {
    QVariantList list;
    for (const auto& m : machineChoices()) {
        list.push_back(QVariantMap{{QStringLiteral("id"), fromUtf8(m.id)},
                                   {QStringLiteral("name"), fromUtf8(m.name)},
                                   {QStringLiteral("preferredFormat"), fromUtf8(m.preferredFormat)},
                                   {QStringLiteral("fieldWidthMm"), m.fieldWidthMm},
                                   {QStringLiteral("fieldHeightMm"), m.fieldHeightMm}});
    }
    return list;
}

QVariantList FileController::userHoops() const {
    QVariantList list;
    for (const auto& h : userHoops_) {
        list.push_back(QVariantMap{{QStringLiteral("name"), fromUtf8(h.name)},
                                   {QStringLiteral("widthMm"), h.widthMm},
                                   {QStringLiteral("heightMm"), h.heightMm},
                                   {QStringLiteral("marginMm"), h.marginMm},
                                   {QStringLiteral("shape"), userHoopShapeName(h.shape)},
                                   {QStringLiteral("cornerRadiusMm"), h.cornerRadiusMm}});
    }
    return list;
}

QVariantMap FileController::currentHoop() const {
    const auto& project = studio_.session().project();
    const auto& canvas = project.canvas;
    const auto mm = [](Micrometers v) { return static_cast<double>(v.value) / 1000.0; };
    // Libellé : cadre de la bibliothèque, sinon cadre de « Mes cadres » identique, sinon vide.
    const auto id = currentHoopId(project);
    QString label;
    if (const auto* spec = document::find_hoop(id)) {
        label = QString::fromUtf8(spec->name.data(), static_cast<qsizetype>(spec->name.size()));
    } else {
        for (const auto& h : userHoops_) {
            const auto here = userHoopFromProject(project, h.name);
            if (here.shape == h.shape && here.widthMm == h.widthMm && here.heightMm == h.heightMm &&
                here.cornerRadiusMm == h.cornerRadiusMm && here.marginMm == h.marginMm) {
                label = fromUtf8(h.name);
                break;
            }
        }
    }
    return {{QStringLiteral("id"), fromUtf8(id)},
            {QStringLiteral("label"), label},
            {QStringLiteral("shape"), hoopShapeName(canvas.shape)},
            {QStringLiteral("widthMm"), mm(canvas.width)},
            {QStringLiteral("heightMm"), mm(canvas.height)},
            {QStringLiteral("cornerRadiusMm"), mm(canvas.corner_radius)},
            {QStringLiteral("marginMm"), currentMarginMm(project)}};
}

QString FileController::designHoopWarning() const {
    const auto& project = studio_.session().project();
    bool any = false;
    std::int64_t minX = 0;
    std::int64_t maxX = 0;
    std::int64_t minY = 0;
    std::int64_t maxY = 0;
    const auto consider = [&](const geometry::Path& path) {
        for (const auto& node : path.nodes) {
            const std::int64_t x = node.pos.x.value;
            const std::int64_t y = node.pos.y.value;
            if (!any) {
                minX = maxX = x;
                minY = maxY = y;
                any = true;
            } else {
                minX = std::min(minX, x);
                maxX = std::max(maxX, x);
                minY = std::min(minY, y);
                maxY = std::max(maxY, y);
            }
        }
    };
    if (project.imported_design) {
        // Broderie machine : aucun tracé, et elle seule est cousue. L'emprise est celle des points.
        geometry::Path stitched;
        for (const auto& command : project.imported_design->sequence.commands) {
            if (command.type == stitch::CommandType::Stitch) {
                stitched.nodes.push_back({.pos = command.pos});
            }
        }
        consider(stitched);
    }
    for (const auto& shape : project.vector_objects) {
        for (const auto& set : shape.paths) {
            consider(set.outer);
            for (const auto& hole : set.holes) {
                consider(hole);
            }
        }
    }
    if (!any) {
        return {};
    }
    const double widthMm = static_cast<double>(maxX - minX) / 1000.0;
    const double heightMm = static_cast<double>(maxY - minY) / 1000.0;
    const double hoopW = static_cast<double>(project.canvas.width.value) / 1000.0;
    const double hoopH = static_cast<double>(project.canvas.height.value) / 1000.0;
    if (widthMm <= hoopW + 0.5 && heightMm <= hoopH + 0.5) {
        return {};
    }
    // Les points d'un fichier machine ne se redimensionnent pas : seul le cadre peut changer.
    return (project.imported_design
                ? QStringLiteral("Le motif (%1 × %2 mm) dépasse le cadre (%3 × %4 mm) : choisissez "
                                 "un cadre plus grand.")
                : QStringLiteral(
                      "Le motif (%1 × %2 mm) dépasse le cadre (%3 × %4 mm) : agrandissez "
                      "le cadre ou réduisez le motif."))
        .arg(widthMm, 0, 'f', 0)
        .arg(heightMm, 0, 'f', 0)
        .arg(hoopW, 0, 'f', 0)
        .arg(hoopH, 0, 'f', 0);
}

namespace {
QString refusalOf(const ServiceResult& result) {
    return result.ok ? QString() : fromUtf8(result.message);
}
} // namespace

void FileController::rememberHoop() {
    if (!stateDir_.empty()) {
        (void)saveLastHoop(stateDir_ / "last-hoop.txt", studio_.session().project());
    }
}

void FileController::seedHoop(document::Project& project) const {
    if (stateDir_.empty()) {
        return;
    }
    if (const auto hoop = loadLastHoop(stateDir_ / "last-hoop.txt")) {
        (void)seedUserHoop(project, *hoop);
    }
}

QString FileController::applyHoop(const QString& hoopId, double marginMm) {
    const auto refusal =
        refusalOf(desktop_v2::applyHoop(studio_.session(), toUtf8(hoopId), marginMm));
    if (refusal.isEmpty()) {
        rememberHoop();
    }
    setMessage(refusal.isEmpty() ? QStringLiteral("Cadre appliqué.") : refusal, !refusal.isEmpty());
    return refusal;
}

QString FileController::applyCustomHoop(double widthMm, double heightMm, double marginMm) {
    const auto refusal =
        refusalOf(desktop_v2::applyCustomHoop(studio_.session(), widthMm, heightMm, marginMm));
    if (refusal.isEmpty()) {
        rememberHoop();
    }
    setMessage(refusal.isEmpty() ? QStringLiteral("Cadre personnalisé appliqué.") : refusal,
               !refusal.isEmpty());
    return refusal;
}

QString FileController::applyHoopSpec(const QString& shape, double widthMm, double heightMm,
                                      double cornerRadiusMm, double marginMm) {
    UserHoop hoop;
    hoop.name = "cadre";
    hoop.shape = shape == QLatin1String("ellipse")   ? UserHoopShape::Ellipse
                 : shape == QLatin1String("rounded") ? UserHoopShape::RoundedRectangle
                                                     : UserHoopShape::Rectangle;
    hoop.widthMm = widthMm;
    hoop.heightMm = heightMm;
    hoop.cornerRadiusMm = cornerRadiusMm;
    hoop.marginMm = marginMm;
    const auto refusal = refusalOf(desktop_v2::applyUserHoop(studio_.session(), hoop));
    // « Déjà celui-là » n'est pas une erreur pour un réglage en direct.
    if (refusal.isEmpty()) {
        rememberHoop();
        setMessage(QStringLiteral("Cadre %1 × %2 mm appliqué.")
                       .arg(QString::number(widthMm, 'f', 0), QString::number(heightMm, 'f', 0)));
    } else if (!refusal.startsWith(QStringLiteral("Le cadre est déjà"))) {
        setMessage(refusal, true);
    }
    return refusal;
}

QString FileController::applyMachine(const QString& machineId) {
    const auto refusal = refusalOf(desktop_v2::applyMachine(studio_.session(), toUtf8(machineId)));
    setMessage(refusal.isEmpty() ? QStringLiteral("Machine appliquée.") : refusal,
               !refusal.isEmpty());
    return refusal;
}

QString FileController::saveCurrentHoopAs(const QString& name) {
    auto list = userHoops_;
    const auto hoop = userHoopFromProject(studio_.session().project(), toUtf8(name.trimmed()));
    const auto result = addUserHoop(list, hoop);
    if (!result.ok) {
        setMessage(fromUtf8(result.message), true);
        return fromUtf8(result.message);
    }
    userHoops_ = std::move(list);
    if (!stateDir_.empty() && !saveUserHoops(stateDir_ / "hoops.txt", userHoops_)) {
        setMessage(QStringLiteral("Cadre appliqué mais « Mes cadres » n'a pas pu être écrit."),
                   true);
    } else {
        setMessage(QStringLiteral("Cadre « %1 » ajouté à Mes cadres.").arg(name.trimmed()));
    }
    emit userHoopsChanged();
    return {};
}

QString FileController::applyUserHoop(const QString& name) {
    const auto* hoop = findUserHoop(userHoops_, toUtf8(name));
    if (hoop == nullptr) {
        setMessage(QStringLiteral("Cadre inconnu : %1").arg(name), true);
        return QStringLiteral("Cadre inconnu");
    }
    const auto refusal = refusalOf(desktop_v2::applyUserHoop(studio_.session(), *hoop));
    if (refusal.isEmpty()) {
        rememberHoop();
    }
    setMessage(refusal.isEmpty() ? QStringLiteral("Cadre « %1 » appliqué.").arg(name) : refusal,
               !refusal.isEmpty());
    return refusal;
}

QString FileController::removeUserHoop(const QString& name) {
    if (!desktop_v2::removeUserHoop(userHoops_, toUtf8(name))) {
        return QStringLiteral("Cadre inconnu");
    }
    if (!stateDir_.empty()) {
        (void)saveUserHoops(stateDir_ / "hoops.txt", userHoops_);
    }
    emit userHoopsChanged();
    return {};
}

// --- Sauvegarde automatique --------------------------------------------------------------------

bool FileController::autosaveNow() {
    if (!autosave_ || !studio_.dirty()) {
        return false;
    }
    if (recoveryPending_) {
        return false; // ne jamais écraser une sauvegarde que l'utilisateur n'a pas tranchée
    }
    autosaveTasks_.waitIdle(); // un seul écrivain du fichier temporaire à la fois
    return autosave_->write(studio_.session().project()).has_value();
}

void FileController::autosaveInBackground() {
    if (!autosave_ || !studio_.dirty() || recoveryPending_ || !autosaveTasks_.idle()) {
        return;
    }
    // `save_project` coûte ~130 ms sur un projet de 1 500 objets (docs/performance-audit.md §22) :
    // il gelait l'interface à chaque minute. La copie immuable de la révision (quelques ms,
    // partagée avec les autres tâches) part sur un fil de travail ; le document vivant n'est
    // jamais lu hors du fil d'interface.
    const auto snapshot = studio_.session().snapshot();
    const AutosaveStore* store = autosave_.get();
    autosaveTasks_.submit<bool>(
        "Sauvegarde automatique",
        [snapshot, store](const TaskContext&) -> Result<bool> {
            if (auto written = store->write(*snapshot); !written) {
                return std::unexpected(written.error());
            }
            return true;
        },
        {}); // échec silencieux, comme l'écriture synchrone appelée par le minuteur
}

void FileController::clearAutosaveFile() {
    if (autosave_ && !recoveryPending_) {
        // Une écriture encore en cours recréerait le fichier après coup (document enregistré
        // ou abandonné proposé à la récupération au lancement suivant) : l'attendre d'abord.
        autosaveTasks_.waitIdle();
        autosave_->clear();
    }
}

void FileController::recoverAutosave() {
    if (!recoveryPending_ || !autosave_) {
        return;
    }
    guarded(QStringLiteral("récupérer"), [this] {
        auto loaded = autosave_->load();
        if (!loaded) {
            setMessage(
                QStringLiteral("Récupération impossible : %1").arg(errorText(loaded.error())),
                true);
            return;
        }
        recoveryPending_ = false;
        studio_.session().selection().clear();
        // Non enregistré : le document reste « modifié » jusqu'au premier Enregistrer.
        studio_.adoptProject(std::move(*loaded), {}, QStringLiteral("Document récupéré"), false);
        emit recoveryChanged();
        setMessage(QStringLiteral("Document récupéré : pensez à l'enregistrer."));
    });
}

void FileController::discardRecovery() {
    if (!autosave_) {
        return;
    }
    autosave_->clear();
    recoveryPending_ = false;
    emit recoveryChanged();
}

} // namespace openstitch::desktop_v2::studio
