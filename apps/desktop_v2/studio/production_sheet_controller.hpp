// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QObject>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QString>
#include <QTimer>
#include <cstdint>

#include "production_sheet_document.hpp"
#include "studio_controller.hpp"
#include "task_manager.hpp"

namespace openstitch::desktop_v2::studio {

// Fiche de production visible dans l'application. Tant que la vue est ouverte (`active`), la fiche
// suit le document : elle est recalculée en tâche de fond après chaque modification, l'ancienne
// restant affichée pendant ce temps. Fermée, elle ne calcule rien et ne garde rien en mémoire.
class ProductionSheetController : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    // Calcul terminé, mais aucun point à coudre : la vue l'explique au lieu d'une page blanche.
    Q_PROPERTY(bool empty READ empty NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(int pageCount READ pageCount NOTIFY changed)
public:
    explicit ProductionSheetController(StudioController& studio, QObject* parent = nullptr);
    ~ProductionSheetController() override;

    [[nodiscard]] bool active() const { return active_; }
    void setActive(bool active);
    [[nodiscard]] bool busy() const { return busy_; }
    [[nodiscard]] bool empty() const { return document_ && document_->empty(); }
    [[nodiscard]] QString error() const { return error_; }
    [[nodiscard]] int pageCount() const;
    [[nodiscard]] const ProductionDocumentPtr& document() const { return document_; }
    // Texte de la page pour les lecteurs d'écran : la page est une image pour eux.
    Q_INVOKABLE [[nodiscard]] QString pageText(int page) const;

signals:
    void changed();

private:
    void followDocument();
    void refresh();

    StudioController& studio_;
    ProductionDocumentPtr document_;
    QString error_;
    QTimer delay_; // regroupe les modifications rapprochées
    bool active_{false};
    bool busy_{false};
    std::uint64_t revision_{0}; // document demandé en dernier
    QString title_;
    std::uint64_t request_{0};
    TaskManager tasks_; // détruit en premier : ses rappels utilisent les membres ci-dessus
};

// Une page de la fiche, peinte par le même code que le PDF à la taille exacte de l'élément.
class ProductionSheetPage : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(openstitch::desktop_v2::studio::ProductionSheetController* source READ source WRITE
                   setSource NOTIFY sourceChanged)
    Q_PROPERTY(int page MEMBER page_ NOTIFY sourceChanged)
    Q_PROPERTY(double ratio READ ratio CONSTANT) // hauteur / largeur
public:
    explicit ProductionSheetPage(QQuickItem* parent = nullptr);
    [[nodiscard]] ProductionSheetController* source() const { return source_; }
    void setSource(ProductionSheetController* source);
    [[nodiscard]] double ratio() const { return kSheetPageHeight / kSheetPageWidth; }
    void paint(QPainter* painter) override;

signals:
    void sourceChanged();

private:
    QPointer<ProductionSheetController> source_;
    int page_{0};
};

} // namespace openstitch::desktop_v2::studio
