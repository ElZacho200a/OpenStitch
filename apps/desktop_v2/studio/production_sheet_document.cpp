// SPDX-License-Identifier: Apache-2.0
#include "production_sheet_document.hpp"

#include <QCoreApplication>
#include <QFont>
#include <QFontMetricsF>
#include <QLocale>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <algorithm>
#include <cmath>
#include <utility>

#include "openstitch/stitch_analysis/production_sheet.hpp"
#include "openstitch/stitch_generation/overrides.hpp"
#include "preview_service.hpp"

namespace openstitch::desktop_v2::studio {

namespace {

constexpr double kMargin = 60.0;
constexpr double kContentWidth = kSheetPageWidth - 2 * kMargin;
constexpr double kBottom = kSheetPageHeight - kMargin - 24.0; // pied de page réservé
constexpr double kPreviewMaxHeight = 520.0;
constexpr double kRowHeight = 27.0;
constexpr int kDotsPerInch = 1200; // le repère de page (120) est agrandi dix fois dans le PDF

// Encres du papier : la fiche reste noire sur blanc, quel que soit le thème de l'application.
const QColor kInk(0x1a, 0x1a, 0x1a);
const QColor kMutedInk(0x5a, 0x5a, 0x5a);
const QColor kAlertInk(0xa3, 0x1d, 0x1d);
const QColor kRule(0xb8, 0xb8, 0xb8);

QString tr(const char* text) {
    return QCoreApplication::translate("ProductionSheet", text);
}

QString fromUtf8(const std::string& text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

QString number(double value, int decimals) {
    QString text = QLocale(QLocale::French).toString(value, 'f', decimals);
    // Espace fine insécable : absente de certaines polices, remplacée par l'insécable ordinaire.
    return text.replace(QChar(0x202F), QChar(0x00A0));
}

QString count(std::size_t value) {
    return number(static_cast<double>(value), 0);
}

QFont sheetFont(int pixelSize, bool bold) {
    QFont font;
    font.setFamilies({QStringLiteral("Segoe UI"), QStringLiteral("Arial"),
                      QStringLiteral("Helvetica"), QStringLiteral("sans-serif")});
    font.setPixelSize(pixelSize);
    font.setBold(bold);
    // Mêmes avances de caractères à toutes les échelles : la vue agrandie garde les coupures.
    font.setHintingPreference(QFont::PreferNoHinting);
    return font;
}

class PageBuilder {
public:
    PageBuilder() { newPage(); }

    double y{kMargin};

    void newPage() {
        pages_.emplace_back();
        y = kMargin;
    }
    void text(const QRectF& rect, const QString& value, int size, bool bold = false,
              const QColor& color = kInk, bool alignRight = false) {
        const QFontMetricsF metrics(sheetFont(size, bold));
        pages_.back().push_back({SheetItem::Kind::Text, rect,
                                 metrics.elidedText(value, Qt::ElideRight, rect.width()), size,
                                 bold, alignRight, color});
    }
    void shape(SheetItem::Kind kind, const QRectF& rect, const QColor& color) {
        SheetItem item;
        item.kind = kind;
        item.rect = rect;
        item.color = color;
        pages_.back().push_back(std::move(item));
    }
    std::vector<SheetPage> finish() {
        const auto total = pages_.size();
        for (std::size_t i = 0; i < total && total > 1; ++i) {
            pages_[i].push_back(
                {SheetItem::Kind::Text,
                 QRectF(kMargin, kSheetPageHeight - kMargin - 16.0, kContentWidth, 20.0),
                 tr("Page %1 sur %2").arg(i + 1).arg(total), 14, false, true, kMutedInk});
        }
        return std::move(pages_);
    }

private:
    std::vector<SheetPage> pages_;
};

// Colonnes du plan de fils : début et largeur, en unités de page.
struct Column {
    double x;
    double width;
};
constexpr Column kRank{kMargin, 30.0};
constexpr Column kSwatch{kMargin + 34.0, 30.0};
constexpr Column kThread{kMargin + 76.0, 330.0};
constexpr Column kStitches{kMargin + 410.0, 80.0};
constexpr Column kLength{kMargin + 498.0, 90.0};
constexpr Column kObjects{kMargin + 610.0, kContentWidth - 610.0};

QRectF cell(const Column& column, double y) {
    return {column.x, y, column.width, kRowHeight};
}

void threadHeader(PageBuilder& out) {
    out.text(cell(kRank, out.y), tr("N°"), 14, false, kMutedInk);
    out.text(cell(kThread, out.y), tr("Fil"), 14, false, kMutedInk);
    out.text(cell(kStitches, out.y), tr("Points"), 14, false, kMutedInk, true);
    out.text(cell(kLength, out.y), tr("Longueur"), 14, false, kMutedInk, true);
    out.text(cell(kObjects, out.y), tr("Objets"), 14, false, kMutedInk);
    out.y += kRowHeight;
    out.shape(SheetItem::Kind::Line, {kMargin, out.y - 2.0, kContentWidth, 0.0}, kRule);
    out.y += 2.0;
}

// Fichier machine (DST, PES…) : aucun objet, donc rien pour le rendu réaliste. On trace ses points.
QImage importedPreview(const document::Project& project, const ProductionSheet& sheet,
                       double pxPerMm, const TaskContext& task) {
    const auto sequence = stitch_generation::effective_sequence(project, task);
    if (!sequence) {
        return {};
    }
    double halfW = sheet.hoopWidthMm / 2.0;
    double halfH = sheet.hoopHeightMm / 2.0;
    for (const auto& c : sequence->commands) {
        if (c.type == stitch::CommandType::Stitch) {
            halfW = std::max(halfW, std::abs(c.pos.x.value / 1000.0) + 1.0);
            halfH = std::max(halfH, std::abs(c.pos.y.value / 1000.0) + 1.0);
        }
    }
    const double scale = std::min(pxPerMm, 4000.0 / (2.0 * std::max(halfW, halfH)));
    QImage image(std::max(1, static_cast<int>(std::lround(2.0 * halfW * scale))),
                 std::max(1, static_cast<int>(std::lround(2.0 * halfH * scale))),
                 QImage::Format_RGB32);
    image.fill(QColor(0xf4, 0xf0, 0xe8));
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(scale, scale);
    painter.translate(halfW, halfH);
    std::size_t block = 0;
    std::size_t sewn = 0;
    QPolygonF run;
    const auto flush = [&] {
        if (run.size() > 1 && block < sheet.blocks.size()) {
            const auto& rgb = sheet.blocks[block].rgb;
            painter.setPen(QPen(QColor(rgb[0], rgb[1], rgb[2]), 0.3, Qt::SolidLine, Qt::RoundCap,
                                Qt::RoundJoin));
            painter.drawPolyline(run);
        }
        run.clear();
    };
    for (const auto& c : sequence->commands) {
        if (c.type == stitch::CommandType::Stitch) {
            run << QPointF(c.pos.x.value / 1000.0, -c.pos.y.value / 1000.0);
            ++sewn;
            continue;
        }
        flush();
        if (c.type == stitch::CommandType::ColorChange && sewn > 0) {
            ++block; // la fiche ignore de même les blocs sans point
            sewn = 0;
        }
    }
    flush();
    return image;
}

} // namespace

QStringList ProductionDocument::pageTexts(std::size_t page) const {
    QStringList out;
    if (page < pages.size()) {
        for (const auto& item : pages[page]) {
            if (item.kind == SheetItem::Kind::Text) {
                out << item.text;
            }
        }
    }
    return out;
}

std::vector<SheetPage> layoutProductionSheet(const ProductionSheet& s, const QSizeF& previewSize) {
    PageBuilder out;
    out.text({kMargin, out.y, kContentWidth, 36.0}, tr("Fiche de production"), 27, true);
    out.y += 38.0;
    if (!s.title.empty()) {
        out.text({kMargin, out.y, kContentWidth, 28.0}, fromUtf8(s.title), 20, false, kMutedInk);
        out.y += 30.0;
    }
    out.shape(SheetItem::Kind::Line, {kMargin, out.y + 6.0, kContentWidth, 0.0}, kRule);
    out.y += 18.0;

    const std::pair<QString, QString> facts[] = {
        {tr("Motif"),
         tr("%1 × %2 mm").arg(number(s.designWidthMm, 1)).arg(number(s.designHeightMm, 1))},
        {tr("Cadre"),
         tr("%1 × %2 mm").arg(number(s.hoopWidthMm, 0)).arg(number(s.hoopHeightMm, 0))},
        {tr("Points"), count(s.stitches)},
        {tr("Durée estimée"),
         tr("%1 (800 points/min)")
             .arg(fromUtf8(stitch_analysis::format_duration_fr(s.minutesAt800spm)))},
        {tr("Changements de fil"), count(s.colorChanges)},
        {tr("Longueur de fil"), tr("%1 m").arg(number(s.threadMetres, 1))},
        {tr("Coupes"), count(s.trims)},
        {tr("Sauts"), count(s.jumps)},
        {tr("Objets"), count(s.objects)},
    };
    const double half = kContentWidth / 2.0;
    int column = 0;
    for (const auto& [label, value] : facts) {
        const double x = kMargin + column * half;
        out.text({x, out.y, 186.0, kRowHeight}, label, 17, false, kMutedInk);
        out.text({x + 188.0, out.y, half - 188.0, kRowHeight}, value, 17, true);
        column = 1 - column;
        if (column == 0) {
            out.y += kRowHeight;
        }
    }
    if (column == 1) {
        out.y += kRowHeight;
    }
    if (!s.fitsHoop) {
        out.text({kMargin, out.y, kContentWidth, kRowHeight},
                 tr("Attention : le motif dépasse la zone brodable du cadre."), 17, true,
                 kAlertInk);
        out.y += kRowHeight;
    }
    out.y += 12.0;

    if (!previewSize.isEmpty()) {
        const QSizeF fitted =
            previewSize.scaled(kContentWidth, kPreviewMaxHeight, Qt::KeepAspectRatio);
        out.shape(SheetItem::Kind::Preview,
                  {QPointF(kMargin + (kContentWidth - fitted.width()) / 2.0, out.y), fitted},
                  kRule);
        out.y += fitted.height() + 22.0;
    }

    if (s.blocks.empty()) {
        return out.finish();
    }
    out.text({kMargin, out.y, kContentWidth, 30.0}, tr("Fils dans l'ordre de couture"), 20, true);
    out.y += 32.0;
    threadHeader(out);
    std::size_t rank = 0;
    for (const auto& b : s.blocks) {
        if (out.y + kRowHeight > kBottom) {
            out.newPage();
            threadHeader(out);
        }
        const QColor rgb(b.rgb[0], b.rgb[1], b.rgb[2]);
        const QString hex = rgb.name().toUpper();
        out.text(cell(kRank, out.y), QString::number(++rank), 16);
        out.shape(SheetItem::Kind::Box, {kSwatch.x, out.y + 5.0, kSwatch.width, kRowHeight - 10.0},
                  rgb);
        out.text(cell(kThread, out.y), b.thread.empty() ? hex : fromUtf8(b.thread) + "  " + hex,
                 16);
        out.text(cell(kStitches, out.y), count(b.stitches), 16, false, kInk, true);
        out.text(cell(kLength, out.y), tr("%1 m").arg(number(b.lengthMm / 1000.0, 2)), 16, false,
                 kInk, true);
        out.text(cell(kObjects, out.y), fromUtf8(b.objects), 16, false, kMutedInk);
        out.y += kRowHeight;
    }
    return out.finish();
}

Result<ProductionDocumentPtr>
buildProductionDocument(const std::shared_ptr<const document::Project>& project,
                        const QString& title, const TaskContext& task) {
    auto sheet = buildProductionSheet(*project, task);
    if (!sheet) {
        return std::unexpected(sheet.error());
    }
    auto out = std::make_shared<ProductionDocument>();
    out->sheet = std::move(*sheet);
    out->sheet.title = title.toStdString();
    if (!out->empty()) {
        // Assez de pixels pour rester net agrandi, sans dépasser 12 px/mm (borne du rendu).
        const double longest = std::max({out->sheet.hoopWidthMm, out->sheet.hoopHeightMm, 1.0});
        const double pxPerMm = std::clamp(2400.0 / longest, 4.0, 12.0);
        if (project->imported_design) {
            out->preview = importedPreview(*project, out->sheet, pxPerMm, task);
        } else {
            const auto rendered = render_preview(project, 0, pxPerMm, task);
            if (!rendered) {
                return std::unexpected(rendered.error());
            }
            out->preview.loadFromData(rendered->png.data(), static_cast<int>(rendered->png.size()));
        }
    }
    if (task.cancelled()) {
        return cancelled_error();
    }
    out->pages = layoutProductionSheet(out->sheet, out->preview.size());
    return ProductionDocumentPtr(std::move(out));
}

void paintProductionPage(QPainter& painter, const ProductionDocument& document, std::size_t page) {
    if (page >= document.pages.size()) {
        return;
    }
    painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing |
                           QPainter::SmoothPixmapTransform);
    painter.fillRect(QRectF(0.0, 0.0, kSheetPageWidth, kSheetPageHeight), Qt::white);
    for (const auto& item : document.pages[page]) {
        switch (item.kind) {
        case SheetItem::Kind::Text:
            painter.setFont(sheetFont(item.pixelSize, item.bold));
            painter.setPen(item.color);
            painter.drawText(item.rect,
                             Qt::TextSingleLine | Qt::TextDontClip | Qt::AlignVCenter |
                                 (item.alignRight ? Qt::AlignRight : Qt::AlignLeft),
                             item.text);
            break;
        case SheetItem::Kind::Box:
            painter.setPen(QPen(kMutedInk, 1.0));
            painter.setBrush(item.color);
            painter.drawRect(item.rect);
            painter.setBrush(Qt::NoBrush);
            break;
        case SheetItem::Kind::Line:
            painter.setPen(QPen(item.color, 1.0));
            painter.drawLine(item.rect.topLeft(), item.rect.topRight());
            break;
        case SheetItem::Kind::Preview:
            painter.drawImage(item.rect, document.preview);
            painter.setPen(QPen(item.color, 1.0));
            painter.drawRect(item.rect);
            break;
        }
    }
}

bool writeProductionPdf(const QString& path, const ProductionDocument& document) {
    QPdfWriter writer(path);
    writer.setPageSize(QPageSize(QPageSize::A4));
    writer.setPageMargins(QMarginsF());
    writer.setResolution(kDotsPerInch);
    writer.setTitle(tr("Fiche de production — OpenStitch"));
    QPainter painter;
    if (!painter.begin(&writer)) {
        return false;
    }
    painter.scale(kDotsPerInch / 120.0, kDotsPerInch / 120.0);
    for (std::size_t i = 0; i < document.pages.size(); ++i) {
        if (i > 0 && !writer.newPage()) {
            return false;
        }
        paintProductionPage(painter, document, i);
    }
    return painter.end();
}

} // namespace openstitch::desktop_v2::studio
