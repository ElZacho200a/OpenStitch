// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <cstdint>
#include <optional>
#include <vector>

#include "colour_plan_draft.hpp"
#include "image_controller.hpp"
#include "image_space_controller.hpp"
#include "studio_controller.hpp"
#include "task_manager.hpp"

namespace openstitch::desktop_v2::studio {

// Étape « Couleurs » du mode Simple (UX-NOVICE-02) : adaptateur Qt au-dessus de `draftColourPlan`.
// L'utilisateur voit l'image réduite à ses fils, dit ce que chaque couleur devient, puis crée. Rien
// n'entre dans le document avant la création, sauf le recadrage des marges vides (annulable).
class ColourPlanController : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    // Vrai quand le plan affiché correspond à l'image de travail actuelle.
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    // Une ligne par couleur : {rank, hex, role: fill|detail|omit, percent, fabric: ""|outer|inner,
    // merged: [{rank, hex}]}. Les couleurs réunies à une autre sont dans son `merged`.
    Q_PROPERTY(QVariantList rows READ rows NOTIFY changed)
    Q_PROPERTY(int sewnCount READ sewnCount NOTIFY changed)
    Q_PROPERTY(int colourCount READ colourCount NOTIFY changed)
    // Change quand l'aperçu `image://prepare/colourplan` doit être relu.
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(int highlighted READ highlighted WRITE setHighlighted NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // Niveaux de détail : {id, colours}.
    Q_PROPERTY(QVariantList levels READ levels CONSTANT)
public:
    ColourPlanController(StudioController& studio, ImageController& images,
                         ImageSpaceController& imageSpace, QObject* parent = nullptr);
    ~ColourPlanController() override;

    [[nodiscard]] bool busy() const { return task_ != 0; }
    [[nodiscard]] bool ready() const { return draft_.has_value(); }
    [[nodiscard]] QVariantList rows() const;
    [[nodiscard]] int sewnCount() const;
    [[nodiscard]] int colourCount() const { return colours_; }
    [[nodiscard]] int revision() const { return revision_; }
    [[nodiscard]] int highlighted() const { return highlighted_; }
    void setHighlighted(int rank);
    [[nodiscard]] QString error() const { return error_; }
    [[nodiscard]] QVariantList levels() const;

    // Prépare le plan au niveau de détail donné (`colours` 0 : nombre du niveau). Vrai si le plan
    // affiché convient déjà : les choix faits sont gardés. Sinon calcul en tâche de fond, puis
    // `prepared` ; les choix sont repris pour les couleurs retrouvées.
    Q_INVOKABLE bool prepare(const QString& level, int colours = 0);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void setRole(int rank, const QString& role);
    // Fil cousu à la place de cette couleur ; "" : la couleur de l'image.
    Q_INVOKABLE void setColour(int rank, const QString& hex);
    Q_INVOKABLE void mergeInto(int rank, int target);
    Q_INVOKABLE void separate(int rank);
    // Réglages pour `RegionController::regenerate`.
    Q_INVOKABLE [[nodiscard]] QVariantMap settings() const;
    // Mêmes réglages sans plan affiché (image en calques) : rôles proposés automatiquement.
    Q_INVOKABLE [[nodiscard]] QVariantMap automaticSettings(const QString& level) const;

signals:
    void changed();
    void prepared();
    void failed();

private:
    // Image pour laquelle le plan vaut : autre image, autre recadrage ou autre taille le périment.
    struct ImageKey {
        ObjectId source;
        double mmPerPx{0.0};
        int width{0};
        int height{0};
        std::vector<image::ImageOp> ops;
        std::uint64_t pixels{0};
        bool operator==(const ImageKey&) const = default;
        [[nodiscard]] static ImageKey of(const document::Project& project);
    };
    struct Row {
        autodigitize::ColourPlanEntry entry;
        int into{-1}; // rang de la couleur qui l'absorbe
        bool touched{false};
    };
    void start(bool mayTrim);
    void finish(Result<ColourPlanDraft>&& result, bool mayTrim);
    void clear();
    void repaint();
    [[nodiscard]] std::vector<autodigitize::ColourChoice> choices() const;
    [[nodiscard]] QVariantMap baseSettings(const QString& level, int colours) const;

    StudioController& studio_;
    ImageController& images_;
    ImageSpaceController& imageSpace_;
    DocumentSession::Token token_{};
    std::optional<ColourPlanDraft> draft_;
    std::vector<Row> rows_;
    std::vector<Row> previousRows_; // choix à reprendre après un nouveau calcul
    ImageKey basis_;
    QString level_;
    int colours_{0};
    int revision_{0};
    int highlighted_{-1};
    QString error_;
    TaskId task_{0};
    TaskManager tasks_; // détruit avant les membres ci-dessus
};

} // namespace openstitch::desktop_v2::studio
