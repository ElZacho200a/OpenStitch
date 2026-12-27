// SPDX-License-Identifier: Apache-2.0
#include "colour_plan_controller.hpp"

#include <QImage>
#include <algorithm>
#include <cmath>
#include <utility>

#include "segmentation_settings.hpp"
#include "source_image_tools.hpp"
#include "task_pump.hpp"

namespace openstitch::desktop_v2::studio {

namespace {

using autodigitize::ColourRole;
using autodigitize::ColourScope;

// En millimètres : le résultat ne dépend pas de la résolution de l'image. Mesurés sur des dessins,
// des logos et des fleurs de 10 cm.
struct Level {
    const char* id;
    int colours;
    double smoothingMm;
    double minRegionMm2;
};
constexpr Level kLevels[] = {
    {"simple", 6, 0.25, 0.50}, {"standard", 10, 0.12, 0.10}, {"fine", 16, 0.07, 0.05}};

const Level& levelOf(const QString& id) {
    const auto* found =
        std::ranges::find_if(kLevels, [&](const Level& l) { return id == QLatin1String(l.id); });
    return found != std::end(kLevels) ? *found : kLevels[1];
}

QString hexOf(const std::array<std::uint8_t, 3>& rgb) {
    return QStringLiteral("#%1%2%3")
        .arg(rgb[0], 2, 16, QLatin1Char('0'))
        .arg(rgb[1], 2, 16, QLatin1Char('0'))
        .arg(rgb[2], 2, 16, QLatin1Char('0'));
}

} // namespace

ColourPlanController::ColourPlanController(StudioController& studio, ImageController& images,
                                           ImageSpaceController& imageSpace, QObject* parent)
    : QObject(parent), studio_(studio), images_(images), imageSpace_(imageSpace) {
    attachTaskPump(tasks_, this);
    token_ = studio_.session().subscribe([this](ChangeKind) {
        if ((draft_ || task_ != 0) && !(basis_ == ImageKey::of(studio_.session().project()))) {
            clear();
        }
    });
}

ColourPlanController::~ColourPlanController() {
    studio_.session().unsubscribe(token_);
}

ColourPlanController::ImageKey
ColourPlanController::ImageKey::of(const document::Project& project) {
    ImageKey key;
    if (!project.hasActiveImage()) {
        return key;
    }
    const auto& source = project.imageSource();
    key.source = project.active_image_source;
    key.mmPerPx = source.mm_per_px.value;
    key.width = source.original.width;
    key.height = source.original.height;
    key.ops = source.ops;
    for (std::size_t i = 0; i < source.original.rgba.size(); i += 997) {
        key.pixels = key.pixels * 1'099'511'628'211ULL + source.original.rgba[i];
    }
    return key;
}

QVariantList ColourPlanController::levels() const {
    QVariantList out;
    for (const Level& l : kLevels) {
        out << QVariantMap{{QStringLiteral("id"), QString::fromLatin1(l.id)},
                           {QStringLiteral("colours"), l.colours}};
    }
    return out;
}

QVariantMap ColourPlanController::baseSettings(const QString& level, int colours) const {
    const Level& l = levelOf(level);
    const double mm = std::max(1e-6, studio_.session().project().imageSource().mm_per_px.value);
    return {{QStringLiteral("max_colors"), colours > 0 ? colours : l.colours},
            {QStringLiteral("min_region_px"),
             std::max(1, static_cast<int>(std::lround(l.minRegionMm2 / (mm * mm))))},
            {QStringLiteral("smoothing_radius_px"),
             std::clamp(static_cast<int>(std::lround(l.smoothingMm / mm)), 0, 10)},
            // Couleurs épinglées en Expert : respectées ici aussi.
            {QStringLiteral("references"), images_.paletteReferences()},
            {QStringLiteral("colour_plan"), true}};
}

QVariantMap ColourPlanController::automaticSettings(const QString& level) const {
    return baseSettings(level, 0);
}

bool ColourPlanController::prepare(const QString& level, int colours) {
    const int wanted = std::clamp(colours > 0 ? colours : levelOf(level).colours, 2, 24);
    if (draft_ && level == level_ && (wanted == colours_ || colours <= 0)) {
        return true;
    }
    if (!studio_.session().project().hasActiveImage()) {
        error_ = tr("Importez d'abord une image.");
        emit changed();
        emit failed();
        return false;
    }
    level_ = level;
    colours_ = wanted;
    if (!rows_.empty()) {
        previousRows_ = rows_;
    }
    start(true);
    return false;
}

void ColourPlanController::start(bool mayTrim) {
    if (task_ != 0) {
        (void)tasks_.cancel(task_);
    }
    error_.clear();
    basis_ = ImageKey::of(studio_.session().project());
    const auto snapshot = studio_.session().snapshot();
    const auto chosen = segmentationSettingsFrom(baseSettings(level_, colours_), {});
    task_ = tasks_.submit<ColourPlanDraft>(
        "Couleurs de l'image",
        [snapshot, chosen](const TaskContext& task) -> Result<ColourPlanDraft> {
            auto working = processedImage(*snapshot);
            if (!working) {
                return std::unexpected(working.error());
            }
            segmentation::SegmentationOptions options;
            options.max_colors = chosen.max_colors;
            options.min_region_px = chosen.min_region_px;
            options.smoothing_radius_px = chosen.smoothing_radius_px;
            options.references = chosen.references;
            options.detail_mask =
                usableDetailMask(snapshot->imageSource(), working->width, working->height);
            auto draft =
                draftColourPlan(*working, snapshot->imageSource().mm_per_px, options, task);
            if (draft) {
                draft->options.detail_mask = nullptr; // appartient à l'instantané
            }
            return draft;
        },
        [this, mayTrim](Result<ColourPlanDraft>&& r) { finish(std::move(r), mayTrim); });
    emit changed();
}

void ColourPlanController::finish(Result<ColourPlanDraft>&& result, bool mayTrim) {
    task_ = 0;
    if (!result) {
        const auto& message = result.error().message;
        error_ =
            tr("Couleurs de l'image illisibles : %1")
                .arg(QString::fromUtf8(message.data(), static_cast<qsizetype>(message.size())));
        emit changed();
        emit failed();
        return;
    }
    // « 100 mm » doit être la taille du motif, pas celle de la feuille blanche autour.
    if (mayTrim && imageSpace_.canResize() && images_.imageLayers().size() <= 1) {
        if (const auto box = motifWithoutMargins(*result);
            box && imageSpace_.cropToMotif(box->x, box->y, box->w, box->h)) {
            start(false); // une image plus serrée : plus de pixels utiles par couleur
            return;
        }
    }
    draft_ = std::move(*result);
    rows_.clear();
    highlighted_ = -1;
    const auto same = [](const autodigitize::ColourChoice& a, const autodigitize::ColourChoice& b) {
        return a.rgb == b.rgb && a.scope == b.scope;
    };
    for (const auto& entry : draft_->entries) {
        Row row{entry};
        for (const Row& old : previousRows_) {
            if (old.touched && same(old.entry.choice, entry.choice)) {
                row.entry.choice = old.entry.choice;
                row.touched = true;
            }
        }
        rows_.push_back(std::move(row));
    }
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        for (const Row& old : previousRows_) {
            if (old.into < 0 || !same(old.entry.choice, rows_[i].entry.choice)) {
                continue;
            }
            const auto& target = previousRows_[static_cast<std::size_t>(old.into)].entry.choice;
            for (std::size_t j = 0; j < rows_.size(); ++j) {
                if (j != i && same(rows_[j].entry.choice, target)) {
                    rows_[i].into = static_cast<int>(j);
                }
            }
        }
    }
    previousRows_.clear();
    repaint();
    emit prepared();
}

void ColourPlanController::cancel() {
    if (task_ == 0) {
        return;
    }
    (void)tasks_.cancel(task_);
    task_ = 0;
    clear();
}

void ColourPlanController::clear() {
    if (task_ != 0) {
        (void)tasks_.cancel(task_);
        task_ = 0;
        emit failed();
    }
    draft_.reset();
    rows_.clear();
    previousRows_.clear();
    highlighted_ = -1;
    images_.images()->set(QStringLiteral("colourplan"), {});
    ++revision_;
    emit changed();
}

std::vector<autodigitize::ColourChoice> ColourPlanController::choices() const {
    std::vector<autodigitize::ColourChoice> out;
    for (const Row& row : rows_) {
        auto choice = row.entry.choice;
        if (row.into >= 0) {
            const auto& target = rows_[static_cast<std::size_t>(row.into)].entry.choice;
            choice.role = target.role;
            choice.becomes = target.becomes.value_or(target.rgb);
        }
        out.push_back(choice);
    }
    return out;
}

void ColourPlanController::repaint() {
    if (!draft_) {
        return;
    }
    const auto& seg = draft_->segmentation;
    const auto rgba = renderColourPlan(seg, choices(), highlighted_);
    images_.images()->set(
        QStringLiteral("colourplan"),
        QImage(rgba.data(), seg.width, seg.height, seg.width * 4, QImage::Format_RGBA8888).copy());
    ++revision_;
    emit changed();
}

QVariantList ColourPlanController::rows() const {
    QVariantList out;
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const Row& row = rows_[i];
        if (row.into >= 0) {
            continue;
        }
        const auto& choice = row.entry.choice;
        double share = row.entry.share;
        QVariantList merged;
        for (std::size_t j = 0; j < rows_.size(); ++j) {
            if (rows_[j].into == static_cast<int>(i)) {
                share += rows_[j].entry.share;
                merged << QVariantMap{{QStringLiteral("rank"), static_cast<int>(j)},
                                      {QStringLiteral("hex"), hexOf(rows_[j].entry.choice.rgb)}};
            }
        }
        out << QVariantMap{
            {QStringLiteral("rank"), static_cast<int>(i)},
            {QStringLiteral("hex"), hexOf(choice.becomes.value_or(choice.rgb))},
            {QStringLiteral("role"), choice.role == ColourRole::Fill     ? QStringLiteral("fill")
                                     : choice.role == ColourRole::Detail ? QStringLiteral("detail")
                                                                         : QStringLiteral("omit")},
            {QStringLiteral("percent"), share * 100.0},
            {QStringLiteral("fabric"), choice.scope == ColourScope::Outer ? QStringLiteral("outer")
                                       : choice.scope == ColourScope::Inner
                                           ? QStringLiteral("inner")
                                           : QString()},
            {QStringLiteral("merged"), merged}};
    }
    return out;
}

int ColourPlanController::sewnCount() const {
    return static_cast<int>(std::ranges::count_if(
        rows_, [](const Row& r) { return r.into < 0 && r.entry.choice.role != ColourRole::Omit; }));
}

void ColourPlanController::setHighlighted(int rank) {
    const int next = rank >= 0 && rank < static_cast<int>(rows_.size()) ? rank : -1;
    if (next == highlighted_) {
        return;
    }
    highlighted_ = next;
    repaint();
}

void ColourPlanController::setRole(int rank, const QString& role) {
    if (rank < 0 || rank >= static_cast<int>(rows_.size())) {
        return;
    }
    Row& row = rows_[static_cast<std::size_t>(rank)];
    const auto next = role == QLatin1String("detail") ? ColourRole::Detail
                      : role == QLatin1String("omit") ? ColourRole::Omit
                                                      : ColourRole::Fill;
    if (row.entry.choice.role == next) {
        return;
    }
    row.entry.choice.role = next;
    row.touched = true;
    repaint();
}

void ColourPlanController::setColour(int rank, const QString& hex) {
    if (rank < 0 || rank >= static_cast<int>(rows_.size())) {
        return;
    }
    Row& row = rows_[static_cast<std::size_t>(rank)];
    const auto rgb = segmentation::parse_hex_color(hex.toStdString());
    if (!hex.isEmpty() && !rgb) {
        return;
    }
    row.entry.choice.becomes = rgb;
    row.touched = true;
    repaint();
}

void ColourPlanController::mergeInto(int rank, int target) {
    const int count = static_cast<int>(rows_.size());
    if (rank < 0 || target < 0 || rank >= count || target >= count || rank == target ||
        rows_[static_cast<std::size_t>(target)].into >= 0) {
        return;
    }
    for (Row& row : rows_) { // ce que cette couleur avait déjà réuni suit
        if (row.into == rank) {
            row.into = target;
        }
    }
    rows_[static_cast<std::size_t>(rank)].into = target;
    highlighted_ = -1;
    repaint();
}

void ColourPlanController::separate(int rank) {
    if (rank < 0 || rank >= static_cast<int>(rows_.size()) ||
        rows_[static_cast<std::size_t>(rank)].into < 0) {
        return;
    }
    rows_[static_cast<std::size_t>(rank)].into = -1;
    highlighted_ = -1;
    repaint();
}

QVariantMap ColourPlanController::settings() const {
    if (!draft_) {
        return automaticSettings(level_);
    }
    auto out = baseSettings(level_, draft_->options.max_colors);
    QVariantList list;
    for (const auto& choice : choices()) {
        list << QVariantMap{
            {QStringLiteral("rgb"), hexOf(choice.rgb)},
            {QStringLiteral("scope"), static_cast<int>(choice.scope)},
            {QStringLiteral("role"), static_cast<int>(choice.role)},
            {QStringLiteral("becomes"), choice.becomes ? hexOf(*choice.becomes) : QString()}};
    }
    out.insert(QStringLiteral("colour_choices"), list);
    return out;
}

} // namespace openstitch::desktop_v2::studio
