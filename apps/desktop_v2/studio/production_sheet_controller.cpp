// SPDX-License-Identifier: Apache-2.0
#include "production_sheet_controller.hpp"

#include <QPainter>
#include <QtQml>
#include <utility>

#include "task_pump.hpp"

namespace openstitch::desktop_v2::studio {

ProductionSheetController::ProductionSheetController(StudioController& studio, QObject* parent)
    : QObject(parent), studio_(studio) {
    // Avec le contrôleur : la vue QML n'est chargée que s'il existe.
    qmlRegisterType<ProductionSheetPage>("OpenStitch.Studio", 1, 0, "ProductionSheetPage");
    attachTaskPump(tasks_, this);
    delay_.setSingleShot(true);
    delay_.setInterval(150);
    connect(&delay_, &QTimer::timeout, this, &ProductionSheetController::refresh);
    connect(&studio_, &StudioController::changed, this, &ProductionSheetController::followDocument);
}

ProductionSheetController::~ProductionSheetController() {
    tasks_.cancelAll();
}

int ProductionSheetController::pageCount() const {
    return document_ && !document_->empty() ? static_cast<int>(document_->pages.size()) : 0;
}

QString ProductionSheetController::pageText(int page) const {
    return document_ && page >= 0
               ? document_->pageTexts(static_cast<std::size_t>(page)).join(QStringLiteral(", "))
               : QString();
}

void ProductionSheetController::setActive(bool active) {
    if (active == active_) {
        return;
    }
    active_ = active;
    if (active) {
        refresh();
        return;
    }
    delay_.stop();
    tasks_.cancelAll();
    ++request_;
    busy_ = false;
    error_.clear();
    document_.reset();
    emit changed();
}

void ProductionSheetController::followDocument() {
    // `changed` est émis aussi pour un clic de sélection : seul un document modifié compte.
    if (!active_ || (revision_ == studio_.session().revision() && title_ == studio_.title())) {
        return;
    }
    busy_ = true;
    delay_.start();
    emit changed();
}

void ProductionSheetController::refresh() {
    delay_.stop();
    tasks_.cancelAll();
    const auto request = ++request_;
    const auto project = studio_.session().snapshot();
    revision_ = studio_.session().revision();
    title_ = studio_.title();
    busy_ = true;
    emit changed();
    tasks_.submit<ProductionDocumentPtr>(
        "Fiche de production",
        [project, title = title_](const TaskContext& task) {
            return buildProductionDocument(project, title, task);
        },
        [this, request](Result<ProductionDocumentPtr>&& result) {
            if (request != request_) {
                return; // le document a changé, ou la vue a été fermée
            }
            busy_ = delay_.isActive();
            if (result) {
                document_ = std::move(*result);
                error_.clear();
            } else {
                document_.reset(); // jamais une fiche périmée présentée comme juste
                error_ = QString::fromStdString(result.error().message);
            }
            emit changed();
        });
}

ProductionSheetPage::ProductionSheetPage(QQuickItem* parent) : QQuickPaintedItem(parent) {
    setOpaquePainting(true);
    connect(this, &ProductionSheetPage::sourceChanged, this, [this] { update(); });
}

void ProductionSheetPage::setSource(ProductionSheetController* source) {
    if (source == source_) {
        return;
    }
    if (source_) {
        disconnect(source_, nullptr, this, nullptr);
    }
    source_ = source;
    if (source_) {
        connect(source_, &ProductionSheetController::changed, this, [this] { update(); });
    }
    emit sourceChanged();
}

void ProductionSheetPage::paint(QPainter* painter) {
    painter->fillRect(QRectF(0.0, 0.0, width(), height()), Qt::white);
    const auto document = source_ ? source_->document() : nullptr;
    if (!document || page_ < 0) {
        return;
    }
    painter->scale(width() / kSheetPageWidth, width() / kSheetPageWidth);
    paintProductionPage(*painter, *document, static_cast<std::size_t>(page_));
}

} // namespace openstitch::desktop_v2::studio
