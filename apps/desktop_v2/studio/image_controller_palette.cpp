// SPDX-License-Identifier: Apache-2.0
// SEG-PALETTE-01 : brouillon de la palette épinglée (couleurs choisies avant « Appliquer ») et
// pipette sur l'image de travail. Les règles (doublon, nuance proche, prélèvement) sont celles du
// moteur (`segmentation/palette.hpp`) : ici, seulement l'état et les messages.
#include "image_controller.hpp"
#include "segmentation_settings.hpp"

#include <QColor>
#include <algorithm>
#include <cmath>

namespace openstitch::desktop_v2::studio {

namespace {

constexpr int kMaxPaletteHistory = 50;
constexpr int kPickRadius = 1; // voisinage 3 x 3

QString hexOf(segmentation::PaletteRgb rgb) {
    return QColor(rgb[0], rgb[1], rgb[2]).name();
}

QVariantList toVariant(const std::vector<segmentation::ColorReference>& references) {
    QVariantList out;
    for (const auto& r : references) {
        QStringList samples;
        for (const auto& s : r.samples) {
            samples << hexOf(s);
        }
        out.push_back(QVariantMap{{QStringLiteral("id"), r.id},
                                  {QStringLiteral("rgb"), hexOf(r.rgb)},
                                  {QStringLiteral("samples"), samples}});
    }
    return out;
}

} // namespace

QVariantList ImageController::paletteReferences() const {
    return toVariant(palette_);
}

void ImageController::setPalettePicking(bool picking) {
    picking = picking && hasImage();
    if (picking == palettePicking_) {
        return;
    }
    palettePicking_ = picking;
    if (!picking) {
        clearPendingPick();
    }
    emit paletteChanged();
}

void ImageController::setPaletteMaxColors(int value) {
    // Le plafond ne descend jamais sous le nombre d'épingles : il faut d'abord en libérer.
    const int floor = std::max(2, static_cast<int>(palette_.size()));
    const int next = std::clamp(value, floor, 64);
    if (value < floor && !palette_.empty()) {
        paletteMessage_ = tr("%n couleur(s) épinglée(s) : libérez-en avant de réduire le maximum.",
                             nullptr, static_cast<int>(palette_.size()));
    }
    if (next == paletteMaxColors_ && value == next) {
        return;
    }
    paletteMaxColors_ = next;
    emit paletteChanged();
}

std::optional<segmentation::PaletteRgb> ImageController::sourceColorAt(double xMm,
                                                                       double yMm) const {
    const QImage image = images_->get(QStringLiteral("after"));
    const double mm = studio_.session().project().imageSource().mm_per_px.value;
    if (image.isNull() || mm <= 0.0) {
        return std::nullopt;
    }
    // L'image de travail est centrée sur l'origine de la scène (comme le canevas).
    const int x = static_cast<int>(std::floor(xMm / mm + image.width() / 2.0));
    const int y = static_cast<int>(std::floor(yMm / mm + image.height() / 2.0));
    if (x < 0 || y < 0 || x >= image.width() || y >= image.height()) {
        return std::nullopt;
    }
    const QRect window =
        QRect(x - kPickRadius, y - kPickRadius, 2 * kPickRadius + 1, 2 * kPickRadius + 1)
            .intersected(image.rect());
    const QImage crop = image.copy(window).convertToFormat(QImage::Format_RGBA8888);
    image::Image sample;
    sample.width = crop.width();
    sample.height = crop.height();
    for (int row = 0; row < crop.height(); ++row) {
        const uchar* line = crop.constScanLine(row);
        sample.rgba.insert(sample.rgba.end(), line, line + crop.width() * 4);
    }
    return segmentation::sample_color(sample, x - window.x(), y - window.y(), kPickRadius);
}

QString ImageController::sourceHexAt(double xMm, double yMm) const {
    const auto rgb = sourceColorAt(xMm, yMm);
    return rgb ? hexOf(*rgb) : QString();
}

QString ImageController::pickHint(const QString& hex) const {
    const auto rgb = segmentation::parse_hex_color(hex.toStdString());
    if (!rgb) {
        return tr("Hors de l'image ou zone transparente");
    }
    switch (segmentation::classify_pick(*rgb, palette_).kind) {
    case segmentation::PickKind::Duplicate:
        return palette_.empty() ? tr("Nouvelle couleur") : tr("Déjà représentée");
    case segmentation::PickKind::Near:
        return tr("Nuance proche");
    case segmentation::PickKind::New:
        break;
    }
    return tr("Nouvelle couleur");
}

void ImageController::pickReferenceAt(double xMm, double yMm) {
    const auto rgb = sourceColorAt(xMm, yMm);
    if (!rgb) {
        clearPendingPick();
        paletteMessage_ = tr("Aucune couleur ici : hors de l'image ou zone transparente.");
        emit paletteChanged();
        return;
    }
    applyPick(*rgb, segmentation::PickDecision::Auto);
}

void ImageController::pinColor(const QString& hex) {
    if (const auto rgb = segmentation::parse_hex_color(hex.toStdString())) {
        // Une couleur proposée est épinglée telle quelle, même proche d'une autre.
        applyPick(*rgb, segmentation::PickDecision::KeepSeparate);
    }
}

void ImageController::applyPick(segmentation::PaletteRgb rgb, segmentation::PickDecision decision) {
    clearPendingPick();
    auto next = palette_;
    const auto result = segmentation::add_pick(next, rgb, paletteMaxColors_, decision);
    const QString other = result.index < next.size() ? hexOf(next[result.index].rgb) : QString();
    switch (result.outcome) {
    case segmentation::PickOutcome::Added:
        paletteMessage_ = tr("Couleur %1 épinglée.").arg(hexOf(rgb));
        break;
    case segmentation::PickOutcome::Duplicate:
        paletteMessage_ = tr("Déjà représentée par %1.").arg(other);
        break;
    case segmentation::PickOutcome::Attached:
        paletteMessage_ = tr("Nuance rattachée à %1.").arg(other);
        break;
    case segmentation::PickOutcome::Near:
        pendingPick_ = rgb;
        pendingKind_ = QStringLiteral("near");
        paletteMessage_ = tr("%1 est proche de %2.").arg(hexOf(rgb), other);
        break;
    case segmentation::PickOutcome::Full:
        pendingPick_ = rgb;
        pendingKind_ = QStringLiteral("full");
        paletteMessage_ = tr("Les %1 places sont épinglées.").arg(paletteMaxColors_);
        break;
    }
    commitPalette(std::move(next));
}

void ImageController::resolvePick(const QString& choice) {
    if (!pendingPick_) {
        return;
    }
    const auto rgb = *pendingPick_;
    if (choice == QLatin1String("separate")) {
        applyPick(rgb, segmentation::PickDecision::KeepSeparate);
    } else if (choice == QLatin1String("attach")) {
        applyPick(rgb, segmentation::PickDecision::AttachNearest);
    } else if (choice == QLatin1String("grow") && paletteMaxColors_ < 64) {
        ++paletteMaxColors_;
        applyPick(rgb, segmentation::PickDecision::KeepSeparate);
    } else if (choice == QLatin1String("replace") && !palette_.empty()) {
        auto next = palette_;
        const auto nearest = segmentation::classify_pick(rgb, next).index;
        next[nearest] = {next[nearest].id, rgb, {}};
        clearPendingPick();
        paletteMessage_ = tr("Référence remplacée par %1.").arg(hexOf(rgb));
        commitPalette(std::move(next));
    } else {
        clearPendingPick();
        paletteMessage_.clear();
        emit paletteChanged();
    }
}

void ImageController::removeReference(int id) {
    auto next = palette_;
    std::erase_if(next, [id](const auto& r) { return r.id == static_cast<std::uint32_t>(id); });
    clearPendingPick();
    paletteMessage_.clear();
    commitPalette(std::move(next));
}

void ImageController::clearReferences() {
    clearPendingPick();
    paletteMessage_.clear();
    commitPalette({});
}

void ImageController::undoPaletteChange() {
    if (paletteHistory_.empty()) {
        return;
    }
    palette_ = std::move(paletteHistory_.back());
    paletteHistory_.pop_back();
    paletteMaxColors_ = std::max(paletteMaxColors_, static_cast<int>(palette_.size()));
    clearPendingPick();
    paletteMessage_.clear();
    emit paletteChanged();
}

void ImageController::commitPalette(std::vector<segmentation::ColorReference> next) {
    if (next != palette_) {
        paletteHistory_.push_back(std::move(palette_));
        if (paletteHistory_.size() > kMaxPaletteHistory) {
            paletteHistory_.erase(paletteHistory_.begin());
        }
        palette_ = std::move(next);
    }
    emit paletteChanged();
}

void ImageController::clearPendingPick() {
    pendingPick_.reset();
    pendingKind_.clear();
}

// Reprend la palette APPLIQUÉE quand elle change (application, annulation, ouverture, calque qui
// en a une). Un changement sans rapport laisse le brouillon en l'état.
void ImageController::syncPaletteFromDocument(bool replaced) {
    const auto& source = studio_.session().project().imageSource();
    const auto id = studio_.session().project().imageSourceId();
    const bool sameSource = id == paletteSource_;
    const bool changed = source.palette != appliedPalette_;
    if (!replaced && sameSource && !changed) {
        return;
    }
    paletteSource_ = id;
    appliedPalette_ = source.palette;
    // Calque sans palette : le brouillon reste réutilisable pour lui.
    if (!replaced && !sameSource && !source.palette) {
        return;
    }
    palette_ =
        source.palette ? source.palette->references : std::vector<segmentation::ColorReference>{};
    if (source.palette) {
        paletteMaxColors_ = source.palette->max_colors;
    }
    if (replaced) {
        palettePicking_ = false;
    }
    paletteHistory_.clear();
    clearPendingPick();
    paletteMessage_.clear();
    emit paletteChanged();
}

} // namespace openstitch::desktop_v2::studio
