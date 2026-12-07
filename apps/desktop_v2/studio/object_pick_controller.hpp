// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QObject>
#include <QString>
#include <cstdint>
#include <memory>
#include <vector>

#include "ai_segmentation_service.hpp"
#include "image_controller.hpp"
#include "studio_controller.hpp"
#include "task_manager.hpp"

namespace openstitch::desktop_v2::studio {

// SEG-ENTITY-01 L7 — « Cliquer sur un objet » : l'outil de l'espace Segmentation qui sépare un
// objet de l'image en calque. Chaque clic (Alt = exclure) relance le modèle IA sur TOUS les clics
// de l'objet en cours ; ses propositions (SAM 2 : trois, de la plus fine à la plus large) se font
// défiler, la mieux notée d'abord ; « Créer le calque » détache l'objet (une commande annulable).
// L'aperçu est une incrustation `image://prepare/object` à la taille de l'image de travail. Aucun
// calcul ici : `pickObjectWithAi` et `detachObjectToLayer` (desktop_v2/core).
class ObjectPickController : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(int pointCount READ pointCount NOTIFY changed)
    Q_PROPERTY(int candidateCount READ candidateCount NOTIFY changed)
    Q_PROPERTY(int candidateIndex READ candidateIndex NOTIFY changed)
    Q_PROPERTY(int overlayRevision READ overlayRevision NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(bool messageIsError READ messageIsError NOTIFY changed)
    // Un modèle IA actif est déclaré dans les réglages (sinon l'outil ne s'active pas).
    Q_PROPERTY(bool modelAvailable READ modelAvailable NOTIFY changed)

public:
    ObjectPickController(StudioController& studio, ImageController& images,
                         QObject* parent = nullptr);
    ~ObjectPickController() override;

    [[nodiscard]] bool active() const { return active_; }
    void setActive(bool active);
    [[nodiscard]] bool busy() const { return task_ != 0; }
    [[nodiscard]] int pointCount() const { return static_cast<int>(points_.size()); }
    [[nodiscard]] int candidateCount() const { return static_cast<int>(candidates_.size()); }
    [[nodiscard]] int candidateIndex() const { return index_; }
    [[nodiscard]] int overlayRevision() const { return overlayRevision_; }
    [[nodiscard]] QString message() const { return message_; }
    [[nodiscard]] bool messageIsError() const { return messageIsError_; }
    [[nodiscard]] bool modelAvailable() const;

    // Clic sur le pixel (x, y) de l'image de travail active ; `exclude` = zone à retirer.
    Q_INVOKABLE void addPoint(int x, int y, bool exclude = false);
    Q_INVOKABLE void nextCandidate();
    // Détache la proposition affichée en calque (`name` vide = « Objet N ») ; faux si refusé.
    Q_INVOKABLE bool createLayer(const QString& name = {});
    // Oublie les clics et les propositions de l'objet en cours (l'outil reste actif).
    Q_INVOKABLE void reset();

    // Tests : faux backend sans processus.
    void setTransportFactory(ai_segmentation::TransportFactory factory) {
        session_ = std::make_shared<ObjectPickSession>(std::move(factory));
    }
    // Worker IA gardé ouvert tant que l'outil est actif (fermé en le quittant).
    [[nodiscard]] bool sessionOpen() const { return session_->isOpen(); }
    [[nodiscard]] int sessionStarts() const { return session_->starts(); }

signals:
    void changed();
    void layerCreated(const QString& name);

private:
    void run();
    void publishOverlay();
    void setMessage(const QString& text, bool error = false);

    StudioController& studio_;
    ImageController& images_;
    DocumentSession::Token token_{};
    std::shared_ptr<ObjectPickSession> session_;
    bool active_{false};
    ObjectId source_;
    std::vector<std::array<int, 2>> points_;
    std::vector<int> labels_;
    std::vector<ObjectCandidate> candidates_;
    int width_{0};
    int height_{0};
    int index_{0};
    int overlayRevision_{0};
    QString message_;
    bool messageIsError_{false};
    TaskId task_{0};
    std::uint64_t request_{0};
    // Détruit avant les membres ci-dessus : ses rappels les utilisent.
    TaskManager tasks_;
};

} // namespace openstitch::desktop_v2::studio
