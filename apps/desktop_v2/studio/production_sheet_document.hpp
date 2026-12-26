// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QColor>
#include <QImage>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QStringList>
#include <memory>
#include <vector>

#include "openstitch/core/error.hpp"
#include "openstitch/core/task_control.hpp"
#include "openstitch/document/project.hpp"
#include "production_sheet.hpp"

class QPainter;

namespace openstitch::desktop_v2::studio {

// Fiche de production mise en page, UNE seule fois : le PDF et la vue dans l'application peignent
// les mêmes pages (`paintProductionPage`), donc ils ne peuvent pas montrer un contenu différent.
// Unités de page : A4 portrait à 120 points par pouce.
inline constexpr double kSheetPageWidth = 210.0 * 120.0 / 25.4;
inline constexpr double kSheetPageHeight = 297.0 * 120.0 / 25.4;

struct SheetItem {
    enum class Kind { Text, Box, Line, Preview };
    Kind kind{Kind::Text};
    QRectF rect;
    QString text; // Text : déjà raccourci à la largeur de `rect`
    int pixelSize{17};
    bool bold{false};
    bool alignRight{false};
    QColor color; // Text : encre ; Box : remplissage ; Line : trait
};

using SheetPage = std::vector<SheetItem>;

struct ProductionDocument {
    ProductionSheet sheet;
    QImage preview; // nulle : aucun point à montrer
    std::vector<SheetPage> pages;

    [[nodiscard]] bool empty() const { return sheet.stitches == 0; }
    // Textes d'une page dans l'ordre de lecture (lecteur d'écran, tests).
    [[nodiscard]] QStringList pageTexts(std::size_t page) const;
};

using ProductionDocumentPtr = std::shared_ptr<const ProductionDocument>;

[[nodiscard]] std::vector<SheetPage> layoutProductionSheet(const ProductionSheet& sheet,
                                                           const QSizeF& previewSize);

// Calcul complet (points, aperçu, mise en page). À lancer hors du fil d'interface.
[[nodiscard]] Result<ProductionDocumentPtr>
buildProductionDocument(const std::shared_ptr<const document::Project>& project,
                        const QString& title, const TaskContext& task);

// Peint une page dans le repère du peintre, en unités de page.
void paintProductionPage(QPainter& painter, const ProductionDocument& document, std::size_t page);

// Faux si le fichier ne peut pas être écrit (dossier protégé, PDF ouvert dans un lecteur…).
[[nodiscard]] bool writeProductionPdf(const QString& path, const ProductionDocument& document);

} // namespace openstitch::desktop_v2::studio
