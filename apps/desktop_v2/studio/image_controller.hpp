// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QObject>
#include <QQuickImageProvider>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <memory>
#include <mutex>
#include <vector>

#include "ai_segmentation_service.hpp"
#include "image_prep.hpp"
#include "openstitch/image/ops.hpp"
#include "studio_controller.hpp"
#include "task_manager.hpp"

namespace openstitch::desktop_v2::studio {

// Images d'aperçu partagées entre les contrôleurs de « Préparer » et le fournisseur d'images QML
// (`image://prepare/<clé>`). Clés : « before » (image d'origine), « after » (image de travail),
// « preview » (aperçu non appliqué), « segmentation » (aperçu de segmentation), « regions »
// (carte des régions du projet). Accès protégé : le fournisseur lit depuis le fil de rendu.
class PrepareImages {
public:
    void set(const QString& key, const QImage& image);
    [[nodiscard]] QImage get(const QString& key) const;

private:
    mutable std::mutex mutex_;
    std::vector<std::pair<QString, QImage>> images_;
};

class PrepareImageProvider : public QQuickImageProvider {
public:
    explicit PrepareImageProvider(std::shared_ptr<PrepareImages> images)
        : QQuickImageProvider(QQuickImageProvider::Image), images_(std::move(images)) {}
    QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;

private:
    std::shared_ptr<PrepareImages> images_;
};

// Famille E « Images, prétraitement, segmentation » : adaptateur Qt au-dessus de `image_prep`,
// `segmentation_preview`, `source_image_tools` et des opérations `project_ops`. Aucune logique
// métier : toute mutation passe par DocumentSession (une étape d'annulation), les calculs longs
// par son TaskManager (annulables, hors fil d'interface).
class ImageController : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool hasImage READ hasImage NOTIFY changed)
    Q_PROPERTY(QStringList imageLayers READ imageLayers NOTIFY changed)
    // Identifiants parallèles à `imageLayers` (qulonglong ; 0 = image source sans calque), pour la
    // sélection explicite de calques à segmenter et les badges d'état du sélecteur.
    Q_PROPERTY(QVariantList imageLayerIds READ imageLayerIds NOTIFY changed)
    Q_PROPERTY(int imageLayerIndex READ imageLayerIndex NOTIFY changed)
    Q_PROPERTY(int imageWidth READ imageWidth NOTIFY changed)
    // Taille physique d'un pixel de travail (mm) : place l'aperçu de segmentation sur le canevas.
    Q_PROPERTY(double mmPerPx READ mmPerPx NOTIFY changed)
    Q_PROPERTY(int imageHeight READ imageHeight NOTIFY changed)
    Q_PROPERTY(QStringList ops READ ops NOTIFY changed)
    Q_PROPERTY(int imageRevision READ imageRevision NOTIFY imagesChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString busyLabel READ busyLabel NOTIFY busyChanged)
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)
    Q_PROPERTY(bool messageIsError READ messageIsError NOTIFY messageChanged)
    Q_PROPERTY(bool prepPreviewActive READ prepPreviewActive NOTIFY previewChanged)
    Q_PROPERTY(bool segPreviewActive READ segPreviewActive NOTIFY previewChanged)
    Q_PROPERTY(QString segPreviewInfo READ segPreviewInfo NOTIFY previewChanged)
    Q_PROPERTY(bool hasSegmentation READ hasSegmentation NOTIFY changed)
    // « Préserver les traits fins » de l'image active (AUTO-LINEWORK-01), enregistré dans le
    // projet.
    Q_PROPERTY(bool preserveLinework READ preserveLinework WRITE setPreserveLinework NOTIFY changed)
    Q_PROPERTY(int regionCount READ regionCount NOTIFY changed)
    // Nombre de couleurs DISTINCTES de la segmentation du projet (<= « couleurs maximum »).
    Q_PROPERTY(int colorCount READ colorCount NOTIFY changed)
    Q_PROPERTY(QVariantList prepCatalog READ prepCatalog CONSTANT)
    Q_PROPERTY(QVariantMap segmentationDefaults READ segmentationDefaults CONSTANT)
    // SEG-PALETTE-01 : brouillon de la palette épinglée et pipette.
    Q_PROPERTY(QVariantList paletteReferences READ paletteReferences NOTIFY paletteChanged)
    Q_PROPERTY(
        bool palettePicking READ palettePicking WRITE setPalettePicking NOTIFY paletteChanged)
    Q_PROPERTY(
        int paletteMaxColors READ paletteMaxColors WRITE setPaletteMaxColors NOTIFY paletteChanged)
    Q_PROPERTY(QString paletteMessage READ paletteMessage NOTIFY paletteChanged)
    Q_PROPERTY(QString palettePending READ palettePending NOTIFY paletteChanged)
    Q_PROPERTY(bool paletteCanUndo READ paletteCanUndo NOTIFY paletteChanged)
    // Couleurs de l'aperçu courant (« #rrggbb »), les plus étendues d'abord.
    Q_PROPERTY(QStringList previewColors READ previewColors NOTIFY previewChanged)
    Q_PROPERTY(QVariantList aiBackends READ aiBackends NOTIFY aiChanged)
    Q_PROPERTY(QString aiSummary READ aiSummary NOTIFY aiChanged)
    Q_PROPERTY(bool aiBusy READ aiBusy NOTIFY aiChanged)
    // Aperçu progressif du dessin en cours (fichier PNG temporaire), vide hors analyse.
    // Ce qu'il faut savoir pendant une attente longue (démarrage du moteur), vide sinon.
    Q_PROPERTY(QString aiHint READ aiHint NOTIFY aiPreviewChanged)
    Q_PROPERTY(QUrl aiPreview READ aiPreview NOTIFY aiPreviewChanged)
    // Fichier `openstitch.ai.backends/1` (vide = variable OPENSTITCH_AI_BACKENDS), mémorisé.
    Q_PROPERTY(QString aiSettingsFile READ aiSettingsFile WRITE setAiSettingsFile NOTIFY aiChanged)
public:
    explicit ImageController(StudioController& studio, QObject* parent = nullptr);
    ~ImageController() override;

    [[nodiscard]] std::shared_ptr<PrepareImages> images() const { return images_; }
    // À enregistrer par l'hôte : `engine.addImageProvider("prepare", controller.createProvider())`.
    [[nodiscard]] PrepareImageProvider* createProvider() const {
        return new PrepareImageProvider(images_);
    }

    [[nodiscard]] bool hasImage() const;
    [[nodiscard]] bool preserveLinework() const;
    // Une commande annulable ; ne recalcule rien (« Mettre à jour les formes » applique).
    void setPreserveLinework(bool enabled);
    [[nodiscard]] QStringList imageLayers() const;
    [[nodiscard]] QVariantList imageLayerIds() const;
    [[nodiscard]] int imageLayerIndex() const;
    Q_INVOKABLE void selectImageLayer(int index);
    // État d'une entrée du sélecteur « Calque à segmenter » pour son badge : segmentation propre à
    // CE calque (pas forcément le calque actif), indépendamment de la sélection courante.
    Q_INVOKABLE [[nodiscard]] bool isLayerSegmented(qulonglong sourceId) const;
    Q_INVOKABLE [[nodiscard]] bool isLayerLocked(qulonglong sourceId) const;
    [[nodiscard]] int imageWidth() const { return width_; }
    [[nodiscard]] double mmPerPx() const;
    [[nodiscard]] int imageHeight() const { return height_; }
    [[nodiscard]] QStringList ops() const { return ops_; }
    [[nodiscard]] int imageRevision() const { return imageRevision_; }
    [[nodiscard]] bool busy() const { return busy_; }
    [[nodiscard]] QString busyLabel() const { return busyLabel_; }
    [[nodiscard]] QString message() const { return message_; }
    [[nodiscard]] bool messageIsError() const { return messageIsError_; }
    [[nodiscard]] bool prepPreviewActive() const { return prepPreview_; }
    [[nodiscard]] bool segPreviewActive() const { return segPreview_; }
    [[nodiscard]] QString segPreviewInfo() const { return segInfo_; }
    [[nodiscard]] bool hasSegmentation() const;
    [[nodiscard]] int regionCount() const;
    [[nodiscard]] int colorCount() const;
    [[nodiscard]] QVariantList prepCatalog() const;
    [[nodiscard]] QVariantMap segmentationDefaults() const;
    // Réglages de la dernière segmentation appliquée (défauts sinon) : « Mettre à jour les formes »
    // numérise avec eux (zones de fondu expérimentales comprises).
    [[nodiscard]] QVariantMap lastSegmentationOptions() const;
    [[nodiscard]] QStringList previewColors() const { return previewColors_; }
    [[nodiscard]] QVariantList paletteReferences() const;
    [[nodiscard]] bool palettePicking() const { return palettePicking_; }
    void setPalettePicking(bool picking);
    [[nodiscard]] int paletteMaxColors() const { return paletteMaxColors_; }
    void setPaletteMaxColors(int value);
    [[nodiscard]] QString paletteMessage() const { return paletteMessage_; }
    [[nodiscard]] QString palettePending() const { return pendingKind_; }
    [[nodiscard]] bool paletteCanUndo() const { return !paletteHistory_.empty(); }
    // Point de la scène en mm. Couleur de l'image de travail (« » hors image), libellé d'avant
    // clic, prélèvement.
    Q_INVOKABLE [[nodiscard]] QString sourceHexAt(double xMm, double yMm) const;
    Q_INVOKABLE [[nodiscard]] QString pickHint(const QString& hex) const;
    Q_INVOKABLE void pickReferenceAt(double xMm, double yMm);
    Q_INVOKABLE void pinColor(const QString& hex);
    // choice : separate, attach (nuance proche) ; grow, replace (palette pleine) ; cancel.
    Q_INVOKABLE void resolvePick(const QString& choice);
    Q_INVOKABLE void removeReference(int id);
    Q_INVOKABLE void clearReferences();
    Q_INVOKABLE void undoPaletteChange();
    [[nodiscard]] QVariantList aiBackends() const { return ai_; }
    [[nodiscard]] QString aiSummary() const { return aiSummary_; }
    [[nodiscard]] bool aiBusy() const { return aiBusy_; }
    [[nodiscard]] QString aiHint() const;
    // Libellé d'une analyse en cours : pourcentage quand le moteur en donne un, sinon l'étape et le
    // temps écoulé (jamais de pourcentage inventé).
    [[nodiscard]] static QString aiProgressLabel(const QString& stage, qint64 seconds,
                                                 std::size_t done, std::size_t total);
    // Importe le dessin vectoriel du backend en objets colorés et découpés, superposés à l'image,
    // À LA PLACE des objets déjà tirés de cette image (sinon elle serait cousue deux fois). Les
    // objets dessinés à la main ou verrouillés restent. "" si c'est fait, sinon la raison du refus
    // (le résultat retombe alors en régions).
    QString importAiDrawing(const AiSegmentationOutcome& outcome, double mmPerPx, int maxThreads);
    [[nodiscard]] QUrl aiPreview() const { return aiPreview_; }
    [[nodiscard]] QString aiSettingsFile() const { return aiSettingsFile_; }
    void setAiSettingsFile(const QString& path);

    // --- Prétraitement (non destructif : pile d'opérations rejouée depuis l'original) --------
    // kind : brightness_contrast, grayscale, sharpen, clahe, median, bilateral, flatten, quantize,
    // flip_h, flip_v, rotate_right, rotate_left, rotate_180, crop. "" = appliqué, sinon le refus.
    Q_INVOKABLE QString applyPrep(const QString& kind, const QVariantMap& params);
    // Aperçu AVANT/APRÈS sans toucher au document (calcul annulable) : image « preview ».
    Q_INVOKABLE void previewPrep(const QString& kind, const QVariantMap& params);
    Q_INVOKABLE void clearPrepPreview();

    // --- Segmentation couleur ----------------------------------------------------------------
    // options : max_colors, min_region_px, smoothing_radius_px. Aperçu annulable, document intact.
    Q_INVOKABLE void previewSegmentation(const QVariantMap& options);
    Q_INVOKABLE void cancelSegmentationPreview();
    // Segmente l'image de travail et installe la segmentation (UNE étape d'annulation). Les objets
    // existants ne sont pas régénérés : `segmentationApplied()` le signale à « Régions ».
    Q_INVOKABLE void applySegmentation(const QVariantMap& options);
    Q_INVOKABLE void applySegmentationToAllLayers(const QVariantMap& options);
    // Sous-ensemble explicite de calques (ids de `imageLayerIds`) : même mécanisme qu'« tous les
    // calques » (une seule étape d'annulation), sans forcer la totalité de la liste.
    Q_INVOKABLE void applySegmentationToLayers(const QVariantMap& options, const QVariantList& ids);
    Q_INVOKABLE void cancelTask();

    // --- Segmentation IA (backends déclarés dans les réglages IA) ---------------------------
    Q_INVOKABLE void refreshAiBackends();
    // options : engine ("" = backend préféré, "classical" = CIELAB sans IA, ou l'id d'un backend),
    // refine (découpe chaque forme par couleur CIELAB), max_colors, min_region_px. Un backend
    // absent ou en échec retombe, avec la raison affichée, sur la segmentation couleur. Une seule
    // étape d'annulation ; les objets sont à régénérer.
    Q_INVOKABLE void applyAiSegmentation(const QVariantMap& options);

signals:
    void changed();
    void imagesChanged();
    void busyChanged();
    void messageChanged();
    void previewChanged();
    void paletteChanged();
    void aiChanged();
    void aiPreviewChanged();
    // Une opération d'image ou une segmentation a changé le document : les objets sont obsolètes.
    void prepApplied(const QString& label);
    void segmentationApplied(int regions);
    void segmentationAppliedToLayer(ObjectId source);
    // Le dessin d'un backend IA (unlimited-svg) est entré en objets vectoriels (une étape
    // d'annulation).
    void aiDrawingImported(int objects);

private:
    void setMessage(const QString& text, bool error = false);
    void setBusy(bool busy, const QString& label = {});
    void scheduleRefresh();
    void refreshNow();
    void trackOps();
    // `explicitSources` non vide : segmente exactement ces sources (ignorant `allLayers` pour le
    // choix des sources, gardé pour le libellé/le message et le CompositeCommand).
    void startSegmentation(const QVariantMap& options, bool allLayers,
                           std::vector<ObjectId> explicitSources = {});
    [[nodiscard]] segmentation::SegmentationOptions optionsFrom(const QVariantMap& map) const;
    [[nodiscard]] std::optional<segmentation::PaletteRgb> sourceColorAt(double xMm,
                                                                        double yMm) const;
    void applyPick(segmentation::PaletteRgb rgb, segmentation::PickDecision decision);
    void commitPalette(std::vector<segmentation::ColorReference> next);
    void clearPendingPick();
    void syncPaletteFromDocument(bool replaced);

    std::vector<segmentation::ColorReference> palette_;
    std::vector<std::vector<segmentation::ColorReference>> paletteHistory_;
    std::optional<segmentation::SegmentationPalette> appliedPalette_;
    std::optional<segmentation::PaletteRgb> pendingPick_;
    ObjectId paletteSource_;
    QString pendingKind_;
    QString paletteMessage_;
    QStringList previewColors_;
    int paletteMaxColors_{8};
    bool palettePicking_{false};

    StudioController& studio_;
    QVariantMap lastSegmentationOptions_;
    std::shared_ptr<PrepareImages> images_{std::make_shared<PrepareImages>()};
    DocumentSession::Token token_{};
    QTimer refreshTimer_;
    // Relit la progression de la segmentation IA (TaskManager) pendant qu'elle tourne.
    QTimer aiProgressTimer_;
    int width_{0};
    int height_{0};
    QStringList ops_;
    std::vector<image::ImageOp> lastOps_;
    std::uint64_t lastOriginalKey_{0};
    ObjectId observedImageSource_;
    int imageRevision_{0};
    bool busy_{false};
    QString busyLabel_;
    QString message_;
    bool messageIsError_{false};
    bool prepPreview_{false};
    bool segPreview_{false};
    QString segInfo_;
    QVariantList ai_;
    QString aiSummary_;
    bool aiBusy_{false};
    QUrl aiPreview_;
    int aiPreviewCount_{0};
    QString aiStage_;
    QElapsedTimer aiStageClock_;
    QString aiSettingsFile_;
    TaskId refreshTask_{0};
    TaskId prepTask_{0};
    TaskId segTask_{0};
    TaskId applyTask_{0};
    TaskId aiTask_{0};
    TaskId aiRunTask_{0};
    // Détruit avant les membres ci-dessus : ses rappels les utilisent.
    TaskManager tasks_;
};

} // namespace openstitch::desktop_v2::studio
