// SPDX-License-Identifier: Apache-2.0
#include "object_pick_controller.hpp"

#include <QImage>
#include <algorithm>

#include "region_edit.hpp"
#include "task_pump.hpp"

namespace openstitch::desktop_v2::studio {

namespace {

QString fromUtf8(const std::string& text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

std::filesystem::path settingsFile(const QString& chosen) {
    const QString trimmed = chosen.trimmed();
    return trimmed.isEmpty() ? std::filesystem::path()
                             : std::filesystem::path(trimmed.toStdWString());
}

std::filesystem::path effectiveSettings(const QString& chosen) {
    const auto chosenPath = settingsFile(chosen);
    return chosenPath.empty() ? std::filesystem::path(ai_segmentation::backend_settings_env_path())
                              : chosenPath;
}

} // namespace

ObjectPickController::ObjectPickController(StudioController& studio, ImageController& images,
                                           QObject* parent)
    : QObject(parent), studio_(studio), images_(images),
      session_(std::make_shared<ObjectPickSession>()) {
    attachTaskPump(tasks_, this);
    // Réglages IA changés : la disponibilité du modèle aussi.
    connect(&images_, &ImageController::aiChanged, this, &ObjectPickController::changed);
    // L'objet en cours appartient à UNE image : changer d'image active (ou l'annuler) l'oublie.
    token_ = studio_.session().subscribe([this](ChangeKind) {
        if (!points_.empty() && source_ != studio_.session().project().imageSourceId()) {
            reset();
        }
    });
}

ObjectPickController::~ObjectPickController() {
    tasks_.cancelAll();
    studio_.session().unsubscribe(token_);
}

bool ObjectPickController::modelAvailable() const {
    const auto path = effectiveSettings(images_.aiSettingsFile());
    if (path.empty()) {
        return false;
    }
    const auto settings = ai_segmentation::load_backend_settings(path);
    if (!settings || settings->preferred_id.empty()) {
        return false;
    }
    return std::any_of(settings->backends.begin(), settings->backends.end(),
                       [&](const auto& b) { return b.id == settings->preferred_id && b.enabled; });
}

void ObjectPickController::setActive(bool active) {
    if (active == active_) {
        return;
    }
    // Sans modèle, l'outil ne s'active pas : le dire tout de suite, pas après un clic (revue UX).
    if (active && !modelAvailable()) {
        setMessage(tr("Séparer un objet demande le modèle IA SAM 2, absent pour l'instant : "
                      "ajoutez-le dans les préférences (onglet IA)."),
                   true);
        return;
    }
    active_ = active;
    if (!active_) {
        reset();
        setMessage({});
        // Quitter l'outil libère le worker (mémoire GPU) ; hors du fil d'interface : la fermeture
        // attend la réponse du worker.
        tasks_.submit<bool>(
            "studio.object-pick-close",
            [session = session_](const TaskContext&) -> Result<bool> {
                session->close();
                return true;
            },
            [this](Result<bool>&&) { emit changed(); });
    } else {
        setMessage(tr("Cliquez au milieu d'un objet de l'image (Alt+clic : exclure une zone)."));
    }
    emit changed();
}

void ObjectPickController::addPoint(int x, int y, bool exclude) {
    if (!active_) {
        return;
    }
    // Un seul calcul à la fois : un clic impatient ne doit pas mêler deux objets (revue UX).
    if (task_ != 0) {
        setMessage(tr("Patientez : la recherche de l'objet est en cours."));
        return;
    }
    const auto& project = studio_.session().project();
    if (!project.hasActiveImage()) {
        setMessage(tr("Importez d'abord une image."), true);
        return;
    }
    if (points_.empty() && exclude) {
        setMessage(tr("Cliquez d'abord SUR l'objet, puis Alt+clic sur ce qu'il faut retirer."),
                   true);
        return;
    }
    if (points_.empty()) {
        source_ = project.imageSourceId();
    }
    points_.push_back({x, y});
    labels_.push_back(exclude ? 0 : 1);
    if (candidates_.empty()) {
        width_ = images_.imageWidth();
        height_ = images_.imageHeight();
    }
    run();
    publishOverlay(); // le clic se voit tout de suite, avant la réponse du modèle
}

void ObjectPickController::run() {
    if (task_ != 0) {
        (void)tasks_.cancel(task_);
        task_ = 0;
    }
    ObjectPickRequest request;
    request.settings_file = settingsFile(images_.aiSettingsFile());
    request.points = points_;
    request.labels = labels_;
    const auto snapshot = studio_.session().snapshot();
    const ObjectId source = source_;
    const auto session = session_;
    const auto ticket = ++request_;
    setMessage(!session->isOpen()
                   ? tr("Recherche de l'objet… Chargement du modèle IA, jusqu'à une minute ; les "
                        "clics suivants seront rapides.")
                   : tr("Recherche de l'objet…"));
    task_ = tasks_.submit<ObjectPickOutcome>(
        "studio.object-pick",
        [snapshot, source, request, session](const TaskContext& task) -> Result<ObjectPickOutcome> {
            const auto* image = snapshot->findImageSource(source);
            if (image == nullptr) {
                return fail(ErrorCategory::OperationImpossible, "Image introuvable");
            }
            return session->pick(*image, request, task);
        },
        [this, ticket](Result<ObjectPickOutcome>&& result) {
            if (ticket != request_) {
                return;
            }
            task_ = 0;
            if (!result) {
                // Le clic refusé ne compte pas : l'utilisateur peut recliquer ailleurs.
                points_.pop_back();
                labels_.pop_back();
                QString text = fromUtf8(result.error().message);
                // `detail` porte ici le conseil (quoi installer, où cliquer).
                if (!result.error().detail.empty()) {
                    text += QStringLiteral(" ") + fromUtf8(result.error().detail);
                }
                setMessage(text, true);
                publishOverlay();
                return;
            }
            candidates_ = std::move(result->candidates);
            width_ = result->width;
            height_ = result->height;
            index_ = static_cast<int>(result->suggested);
            publishOverlay();
            setMessage(
                tr("Proposition %1 sur %2. Pas la bonne ? « Autre proposition », ou Alt+clic "
                   "sur ce qu'il faut retirer. Puis « Créer le calque » (Entrée).")
                    .arg(index_ + 1)
                    .arg(candidates_.size()));
        });
    emit changed();
}

void ObjectPickController::nextCandidate() {
    if (candidates_.size() < 2) {
        return;
    }
    index_ = (index_ + 1) % static_cast<int>(candidates_.size());
    publishOverlay();
    setMessage(tr("Proposition %1 sur %2.").arg(index_ + 1).arg(candidates_.size()));
}

bool ObjectPickController::createLayer(const QString& name) {
    if (candidates_.empty() || task_ != 0) {
        setMessage(tr("Cliquez d'abord sur un objet."), true);
        return false;
    }
    if (source_ != studio_.session().project().imageSourceId()) {
        reset();
        setMessage(tr("L'image active a changé : recliquez sur l'objet."), true);
        return false;
    }
    const auto& mask = candidates_[static_cast<std::size_t>(index_)].mask;
    const auto done =
        detachObjectToLayer(studio_.session(), mask, width_, height_, name.trimmed().toStdString());
    if (!done.ok) {
        setMessage(fromUtf8(done.message), true);
        return false;
    }
    const QString created = fromUtf8(studio_.session().project().calques.back().name);
    reset();
    setMessage(tr("Calque « %1 » créé (Ctrl+Z pour annuler). Cliquez l'objet suivant, ou "
                  "« Numériser chaque calque séparément ».")
                   .arg(created));
    emit layerCreated(created);
    return true;
}

void ObjectPickController::reset() {
    if (task_ != 0) {
        (void)tasks_.cancel(task_);
        task_ = 0;
    }
    ++request_;
    points_.clear();
    labels_.clear();
    candidates_.clear();
    index_ = 0;
    publishOverlay();
    emit changed();
}

void ObjectPickController::publishOverlay() {
    QImage overlay;
    if ((!candidates_.empty() || !points_.empty()) && width_ > 0 && height_ > 0) {
        overlay = QImage(width_, height_, QImage::Format_ARGB32_Premultiplied);
        overlay.fill(Qt::transparent);
    }
    if (!candidates_.empty() && !overlay.isNull()) {
        const auto& mask = candidates_[static_cast<std::size_t>(index_)].mask;
        // Objet teinté, son bord souligné : lisible sur une image claire comme sombre.
        const QRgb fill = qPremultiply(qRgba(240, 120, 190, 120));
        const QRgb edge = qRgba(255, 255, 255, 255);
        for (int y = 0; y < height_; ++y) {
            auto* line = reinterpret_cast<QRgb*>(overlay.scanLine(y));
            for (int x = 0; x < width_; ++x) {
                const auto i = static_cast<std::size_t>(y) * width_ + x;
                if (mask[i] == 0) {
                    continue;
                }
                const bool border = x == 0 || y == 0 || x == width_ - 1 || y == height_ - 1 ||
                                    mask[i - 1] == 0 || mask[i + 1] == 0 || mask[i - width_] == 0 ||
                                    mask[i + width_] == 0;
                line[x] = border ? edge : fill;
            }
        }
    }
    if (!points_.empty() && width_ > 0 && !overlay.isNull()) {
        // Clics : vert = inclure, rouge = exclure, cerclés de blanc.
        const int r = std::max(3, std::min(width_, height_) / 120);
        for (std::size_t k = 0; k < points_.size(); ++k) {
            const QRgb dot = labels_[k] ? qRgba(60, 220, 120, 255) : qRgba(240, 70, 70, 255);
            for (int dy = -r - 1; dy <= r + 1; ++dy) {
                for (int dx = -r - 1; dx <= r + 1; ++dx) {
                    const int x = points_[k][0] + dx;
                    const int y = points_[k][1] + dy;
                    const int d2 = dx * dx + dy * dy;
                    if (x < 0 || y < 0 || x >= width_ || y >= height_ || d2 > (r + 1) * (r + 1)) {
                        continue;
                    }
                    reinterpret_cast<QRgb*>(overlay.scanLine(y))[x] =
                        d2 > r * r ? qRgba(255, 255, 255, 255) : dot;
                }
            }
        }
    }
    images_.images()->set(QStringLiteral("object"), overlay);
    ++overlayRevision_;
    emit changed();
}

void ObjectPickController::setMessage(const QString& text, bool error) {
    message_ = text;
    messageIsError_ = error;
    emit changed();
}

} // namespace openstitch::desktop_v2::studio
