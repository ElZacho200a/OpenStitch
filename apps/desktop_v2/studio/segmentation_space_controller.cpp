// SPDX-License-Identifier: Apache-2.0
#include "segmentation_space_controller.hpp"

#include "perf_log.hpp"

#include <algorithm>
#include <map>

#include "gpu_canvas.hpp"
#include "layers/region_layer.hpp"

namespace openstitch::desktop_v2::studio {

SegmentationSpaceController::SegmentationSpaceController(StudioController& studio,
                                                         ImageController& images,
                                                         RegionController& regions, QObject* parent)
    : QObject(parent), studio_(studio), images_(images), regions_(regions) {
    refreshTimer_.setSingleShot(true);
    refreshTimer_.setInterval(0);
    connect(&refreshTimer_, &QTimer::timeout, this, &SegmentationSpaceController::refresh);
    connect(&studio_, &StudioController::changed, this,
            &SegmentationSpaceController::scheduleRefresh);
    connect(&images_, &ImageController::changed, this,
            &SegmentationSpaceController::scheduleRefresh);
    connect(&images_, &ImageController::busyChanged, this,
            &SegmentationSpaceController::scheduleRefresh);
    connect(&regions_, &RegionController::regionsChanged, this,
            &SegmentationSpaceController::scheduleRefresh);
    connect(&regions_, &RegionController::selectionChanged, this,
            &SegmentationSpaceController::scheduleRefresh);
    connect(&regions_, &RegionController::selectionChanged, this,
            &SegmentationSpaceController::dropHiddenSelection);
    connect(&regions_, &RegionController::staleChanged, this,
            &SegmentationSpaceController::scheduleRefresh);
    connect(&regions_, &RegionController::busyChanged, this,
            &SegmentationSpaceController::scheduleRefresh);
    // Une seule demande de confirmation, portée par RegionController : la carte du canevas et
    // l'onglet « Régions » montrent la même question et confirment la même action.
    connect(&regions_, &RegionController::confirmChanged, this,
            &SegmentationSpaceController::confirmChanged);
    connect(&images_, &ImageController::imagesChanged, this,
            &SegmentationSpaceController::publishSource);
    refresh();
}

SegmentationSpaceController::~SegmentationSpaceController() = default;

void SegmentationSpaceController::setOpacity(double value) {
    value = std::clamp(value, 0.0, 1.0);
    if (value == opacity_) {
        return;
    }
    opacity_ = value;
    emit displayChanged();
    scheduleRefresh();
}

void SegmentationSpaceController::setContours(bool value) {
    if (value == contours_) {
        return;
    }
    contours_ = value;
    emit displayChanged();
    scheduleRefresh();
}

QVariantList SegmentationSpaceController::colors() const {
    const auto& seg = studio_.session().project().imageSource().segmentation;
    if (!seg) {
        return {};
    }
    std::map<std::uint32_t, int> counts; // ordonné : liste déterministe
    for (const auto& slot : seg->region_slots) {
        if (slot) {
            ++counts[(static_cast<std::uint32_t>(slot->rgb[0]) << 16) |
                     (static_cast<std::uint32_t>(slot->rgb[1]) << 8) | slot->rgb[2]];
        }
    }
    QVariantList out;
    for (const auto& [rgb, count] : counts) {
        const bool shown = std::find(filter_.hiddenColors.begin(), filter_.hiddenColors.end(),
                                     rgb) == filter_.hiddenColors.end();
        out.push_back(QVariantMap{
            {QStringLiteral("rgb"), static_cast<int>(rgb)},
            {QStringLiteral("color"), QStringLiteral("#%1").arg(rgb, 6, 16, QLatin1Char('0'))},
            {QStringLiteral("count"), count},
            {QStringLiteral("shown"), shown}});
    }
    return out;
}

int SegmentationSpaceController::hiddenCount() const {
    const auto visible = regionVisibility(studio_.session().project(), filter_);
    const auto shown = std::count(visible.begin(), visible.end(), char{1});
    return std::max(0, regionCount() - static_cast<int>(shown));
}

QVariantList SegmentationSpaceController::hiddenIds() const {
    const auto& seg = studio_.session().project().imageSource().segmentation;
    if (!seg) {
        return {};
    }
    const auto visible = regionVisibility(studio_.session().project(), filter_);
    QVariantList out;
    for (std::size_t i = 0; i < seg->region_slots.size(); ++i) {
        if (seg->region_slots[i] && !visible[i + 1]) {
            out.push_back(static_cast<double>(i + 1));
        }
    }
    return out;
}

void SegmentationSpaceController::setMinArea(double value) {
    value = std::max(0.0, value);
    if (value != filter_.minAreaMm2) {
        filter_.minAreaMm2 = value;
        applyFilter();
    }
}

void SegmentationSpaceController::setMaxArea(double value) {
    value = std::max(0.0, value);
    if (value != filter_.maxAreaMm2) {
        filter_.maxAreaMm2 = value;
        applyFilter();
    }
}

void SegmentationSpaceController::toggleColor(int rgb) {
    auto& hidden = filter_.hiddenColors;
    const auto value = static_cast<std::uint32_t>(rgb);
    const auto found = std::find(hidden.begin(), hidden.end(), value);
    if (found == hidden.end()) {
        hidden.push_back(value);
    } else {
        hidden.erase(found);
    }
    applyFilter();
}

void SegmentationSpaceController::resetFilter() {
    filter_ = {};
    applyFilter();
}

void SegmentationSpaceController::applyFilter() {
    filterDirty_ = true;
    dropHiddenSelection();
    emit filterChanged();
    scheduleRefresh();
}

void SegmentationSpaceController::dropHiddenSelection() {
    const bool filtering =
        !filter_.hiddenColors.empty() || filter_.minAreaMm2 > 0.0 || filter_.maxAreaMm2 > 0.0;
    if (dropping_ || !filtering) {
        return; // `selectRegion` réémet selectionChanged
    }
    dropping_ = true;
    const auto visible = regionVisibility(studio_.session().project(), filter_);
    const auto selected = regions_.selected(); // copie : la sélection change pendant la boucle
    for (const auto& value : selected) {
        const auto id = static_cast<std::size_t>(value.toDouble());
        if (id < visible.size() && !visible[id]) {
            regions_.selectRegion(value.toDouble(), QStringLiteral("toggle"));
        }
    }
    dropping_ = false;
}

bool SegmentationSpaceController::hasSegmentation() const {
    return studio_.session().project().imageSource().segmentation.has_value();
}

int SegmentationSpaceController::regionCount() const {
    const auto& seg = studio_.session().project().imageSource().segmentation;
    return seg ? static_cast<int>(seg->region_count()) : 0;
}

bool SegmentationSpaceController::canSegment() const {
    return images_.hasImage() && !images_.busy() && !regions_.busy();
}

bool SegmentationSpaceController::canUpdateShapes() const {
    return hasSegmentation() && !images_.busy() && !regions_.busy();
}

void SegmentationSpaceController::attach(QObject* canvas) {
    canvas_ = canvas;
    // Arrivée depuis « Aller à la région » (espace Vecteurs) : la région désignée dans la
    // sélection partagée devient la sélection de l'espace.
    (void)regions_.adoptSessionSelection();
    publish();
    publishSource();
}

void SegmentationSpaceController::detach() {
    // Un choix de cible de fusion laissé ouvert fusionnerait au retour la prochaine région cliquée.
    regions_.setMergeTargetMode(false);
    if (auto* gpu = qobject_cast<GpuCanvas*>(canvas_.data())) {
        gpu->setRegionLayer(nullptr);
        gpu->setSourceImage({});
    }
    canvas_.clear();
}

bool SegmentationSpaceController::pickAt(double xMm, double yMm, bool additive) {
    int px = 0;
    int py = 0;
    const bool inside = scenePointToPixel(studio_.session().project(), xMm, yMm, px, py);
    const auto& seg = studio_.session().project().imageSource().segmentation;
    bool hidden = false;
    if (inside && seg) {
        const auto label = seg->labels[static_cast<std::size_t>(py) * seg->width + px];
        const auto visible = regionVisibility(studio_.session().project(), filter_);
        hidden = label != 0 && label < visible.size() && !visible[label];
    }
    if (inside && !hidden) {
        regions_.selectAtPixel(px, py, additive);
    } else if (!additive) {
        regions_.clearSelection();
    }
    return inside;
}

bool SegmentationSpaceController::focusRegion(double id) {
    const auto& project = studio_.session().project();
    const auto& source = project.imageSource();
    if (id < 1.0 || !source.segmentation || source.mm_per_px.value <= 0.0) {
        return false;
    }
    const auto index = static_cast<std::size_t>(id);
    if (source.segmentation->find(RegionId{static_cast<std::uint64_t>(index)}) == nullptr) {
        return false;
    }
    regions_.selectRegion(id, QStringLiteral("replace"));
    auto* gpu = qobject_cast<GpuCanvas*>(canvas_.data());
    if (gpu == nullptr) {
        return false;
    }
    // Index des boîtes de la carte affichée ; reconstruit s'il ne couvre pas cette région.
    if (index >= bounds_.size() || !bounds_[index].valid()) {
        bounds_ = buildRegionBounds(project);
    }
    if (index >= bounds_.size() || !bounds_[index].valid()) {
        return false;
    }
    const auto& box = bounds_[index];
    // Pixels -> scène (mm, Y vers le bas, image centrée), comme `selectInZone`. Une région de
    // quelques pixels reste lisible : cadre d'au moins 40 px, plus une marge de moitié.
    const double mm = source.mm_per_px.value;
    const double cx = (box.left + box.right + 1) / 2.0 - source.segmentation->width / 2.0;
    const double cy = (box.top + box.bottom + 1) / 2.0 - source.segmentation->height / 2.0;
    const double half =
        std::max(20.0, 0.75 * std::max(box.right - box.left + 1, box.bottom - box.top + 1));
    gpu->zoomToSceneRect((cx - half) * mm, (cy - half) * mm, (cx + half) * mm, (cy + half) * mm);
    return true;
}

int SegmentationSpaceController::selectInZone(const QVariantList& scenePointsMm, bool additive,
                                              bool touching) {
    const auto& source = studio_.session().project().imageSource();
    if (!source.segmentation || source.mm_per_px.value <= 0.0) {
        return 0;
    }
    // Même conversion que `scenePointToPixel`, sans troncature ni rejet hors image : un cadre peut
    // commencer à côté du dessin.
    const double mm = source.mm_per_px.value;
    const double halfW = source.segmentation->width / 2.0;
    const double halfH = source.segmentation->height / 2.0;
    QVariantList pixels;
    pixels.reserve(scenePointsMm.size());
    for (const auto& value : scenePointsMm) {
        const auto point = value.toMap();
        pixels.push_back(QVariantMap{
            {QStringLiteral("x"), point.value(QStringLiteral("x")).toDouble() / mm + halfW},
            {QStringLiteral("y"), point.value(QStringLiteral("y")).toDouble() / mm + halfH}});
    }
    const int found = regions_.selectInZone(pixels, additive, touching);
    dropHiddenSelection();
    return std::min(found, regions_.selectedCount());
}

QVariantMap SegmentationSpaceController::pixelAt(double xMm, double yMm) const {
    int px = 0;
    int py = 0;
    const bool inside = scenePointToPixel(studio_.session().project(), xMm, yMm, px, py);
    return {
        {QStringLiteral("valid"), inside}, {QStringLiteral("x"), px}, {QStringLiteral("y"), py}};
}

void SegmentationSpaceController::segmentImage(const QVariantMap& options) {
    if (!canSegment()) {
        return;
    }
    images_.applySegmentation(options.isEmpty() ? images_.segmentationDefaults() : options);
}

void SegmentationSpaceController::updateShapes(bool confirmed) {
    if (!canUpdateShapes()) {
        return;
    }
    if (confirmed && !regions_.confirmText().isEmpty()) {
        regions_.confirmRegeneration(); // la demande affichée, pas une autre
        return;
    }
    regions_.regenerate(false, confirmed, images_.lastSegmentationOptions());
}

void SegmentationSpaceController::cancelConfirm() {
    regions_.cancelConfirmation();
}

void SegmentationSpaceController::scheduleRefresh() {
    if (!refreshTimer_.isActive()) {
        refreshTimer_.start();
    }
}

void SegmentationSpaceController::computeStage() {
    QString state;
    QString detail;
    const bool seg = hasSegmentation();
    if (seg) {
        hadSegmentation_ = true;
    }
    if (!images_.hasImage()) {
        state.clear(); // pas d'image : le calcul de base de l'hôte (bloquée) reprend
    } else if (images_.busy() || regions_.busy()) {
        state = QStringLiteral("blocked");
        detail = tr("Calcul en cours");
    } else if (!seg) {
        if (hadSegmentation_) {
            state = QStringLiteral("stale");
            detail = tr("L'image a changé : la segmentation est à refaire");
        } else {
            state = QStringLiteral("empty");
            detail = tr("Pas encore de segmentation");
        }
    } else if (regions_.segmentationStale()) {
        state = QStringLiteral("stale");
        detail = tr("Corrections de régions non répercutées sur les formes : %1")
                     .arg(regions_.staleReason());
    } else if (regions_.objectsOnlyStale()) {
        // Les régions sont à jour : seuls les objets attendent la nouvelle génération (satin).
        state = QStringLiteral("upToDate");
        detail = tr("%n région(s) ; objets à régénérer (%1)", nullptr, regionCount())
                     .arg(regions_.staleReason());
    } else {
        state = QStringLiteral("upToDate");
        detail = tr("%n région(s)", nullptr, regionCount());
    }
    if (state != stageState_ || detail != stageDetail_) {
        stageState_ = state;
        stageDetail_ = detail;
    }
    emit stageChanged();
}

void SegmentationSpaceController::refresh() {
    const PerfScope perf("segmentation.refresh");
    const auto& session = studio_.session();
    const auto& project = session.project();
    bool fillChanged = false;
    // La revision globale change aussi pour les objets et leurs paramètres.
    // La miniature versionnée suit uniquement les mutations de segmentation.
    const auto revision = static_cast<std::uint64_t>(regions_.mapRevision());
    if (revision != seenRevision_ || contours_ != fillContours_ || filterDirty_) {
        const auto fp = segmentationFingerprint(project);
        if (fp != fingerprint_ || contours_ != fillContours_ || filterDirty_) {
            const bool mapChanged = fp != fingerprint_;
            if (fp != fingerprint_) {
                bounds_ = buildRegionBounds(project);
            }
            fingerprint_ = fp;
            fillContours_ = contours_;
            filterDirty_ = false;
            const auto visible = regionVisibility(project, filter_);
            fill_ = fp != 0 ? buildRegionFill(project, contours_, &visible) : QImage{};
            if (mapChanged) {
                emit filterChanged();
            }
            ++fillRevision_;
            ++fillRebuilds_;
            fillChanged = true;
        }
        seenRevision_ = revision;
    }
    std::vector<std::uint64_t> selection;
    for (const auto& id : regions_.selected()) {
        selection.push_back(static_cast<std::uint64_t>(id.toDouble()));
    }
    std::sort(selection.begin(), selection.end());
    bool highlightChanged = false;
    if (fillChanged || selection != shownSelection_) {
        shownSelection_ = selection;
        auto highlight = buildRegionHighlight(project, selection, bounds_);
        highlight_ = std::move(highlight.image);
        highlightBoundsPx_ = highlight.boundsPx;
        ++highlightRevision_;
        ++highlightRebuilds_;
        highlightChanged = true;
    }
    const QRectF fillRectMm = regionLayerRect(project);
    QRectF highlightRectMm;
    if (project.imageSource().segmentation && highlightBoundsPx_.isValid()) {
        const auto& seg = *project.imageSource().segmentation;
        const double mm = project.imageSource().mm_per_px.value;
        const double x = (highlightBoundsPx_.x() - seg.width / 2.0) * mm;
        const double y = (highlightBoundsPx_.y() - seg.height / 2.0) * mm;
        const double w = highlightBoundsPx_.width() * mm;
        const double h = highlightBoundsPx_.height() * mm;
        highlightRectMm = QRectF(x, y, w, h);
    }
    if (fillChanged || highlightChanged || !layer_ || layer_->opacity != opacity_ ||
        layer_->rectMm != fillRectMm || layer_->highlightRectMm != highlightRectMm) {
        auto data = std::make_shared<RegionLayerData>();
        data->fill = fill_;
        data->highlight = highlight_;
        data->rectMm = fillRectMm;
        data->highlightRectMm = highlightRectMm;
        data->opacity = opacity_;
        data->fillRevision = fillRevision_;
        data->highlightRevision = highlightRevision_;
        layer_ = std::move(data);
        publish();
        emit layerChanged();
    }
    computeStage();
}

void SegmentationSpaceController::publish() {
    if (auto* gpu = qobject_cast<GpuCanvas*>(canvas_.data())) {
        gpu->setRegionLayer(layer_);
    }
}

void SegmentationSpaceController::publishSource() {
    const QImage image = images_.images()->get(QStringLiteral("after"));
    const double mm = studio_.session().project().imageSource().mm_per_px.value;
    const bool usable = !image.isNull() && mm > 0.0;
    const qint64 key = usable ? image.cacheKey() : 0;
    // Mêmes pixels à la même échelle : pas de texture à reconstruire.
    if (key != sourceKey_ || (usable && (!source_.data || source_.data->mmPerPx != mm))) {
        sourceKey_ = key;
        source_.data =
            usable ? std::make_shared<const SourceImageData>(SourceImageData{image, image, mm})
                   : nullptr;
        ++source_.dataRevision;
        ++source_.viewRevision;
    }
    if (auto* gpu = qobject_cast<GpuCanvas*>(canvas_.data())) {
        gpu->setSourceImage(source_);
    }
}

} // namespace openstitch::desktop_v2::studio
