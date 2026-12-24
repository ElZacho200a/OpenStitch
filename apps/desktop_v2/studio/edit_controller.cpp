// SPDX-License-Identifier: Apache-2.0
#include "edit_controller.hpp"
#include "change_gate.hpp"
#include "perf_log.hpp"

#include <QApplication>
#include <QClipboard>
#include <QColor>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <map>
#include <set>
#include <string>

#include "arrange_batch.hpp"
#include "display_filters.hpp"
#include "document_services.hpp"
#include "edit_batch.hpp"
#include "inspector_model.hpp"
#include "object_labels.hpp"
#include "openstitch/commands/insert_design_command.hpp"
#include "openstitch/commands/project_commands.hpp"
#include "openstitch/commands/text_commands.hpp"
#include "openstitch/stitch_analysis/project_metrics.hpp"
#include "shape_resolver.hpp"
#include "transform_batch.hpp"

namespace openstitch::desktop_v2::studio {
namespace {

using stitch_render::RectMm;

// Accord en nombre d'un message (« 1 objet », « 3 objets ») ; 0 et 1 au singulier.
QString agree(std::size_t n, const QString& one, const QString& many) {
    return (n <= 1 ? one : many).arg(n);
}

std::optional<std::uint64_t> parseId(const QString& text) {
    bool ok = false;
    const auto value = text.toULongLong(&ok);
    if (!ok) {
        return std::nullopt;
    }
    return value;
}

SnapBox toModelBox(const RectMm& scene) {
    return {scene.x0, -scene.y1, scene.x1, -scene.y0};
}

bool touches(const RectMm& a, const RectMm& b, double tolerance) {
    return a.x0 <= b.x1 + tolerance && b.x0 <= a.x1 + tolerance && a.y0 <= b.y1 + tolerance &&
           b.y0 <= a.y1 + tolerance;
}

// Bornes (repère écran, Y vers le bas) d'une forme vectorielle pas encore convertie en broderie :
// `scene->objectBounds` ne couvre que les objets de broderie (il vient des brins cousus), donc le
// cadre de sélection d'une forme toujours vectorielle doit se calculer depuis son tracé.
std::optional<RectMm> vectorShapeSceneBounds(const document::VectorObject& shape) {
    bool any = false;
    RectMm box{};
    const auto consider = [&](const geometry::Path& path) {
        for (const auto& node : path.nodes) {
            const double x = node.pos.x.value / 1000.0;
            const double y = -(node.pos.y.value / 1000.0);
            if (!any) {
                box = {x, y, x, y};
                any = true;
            } else {
                box.x0 = std::min(box.x0, x);
                box.y0 = std::min(box.y0, y);
                box.x1 = std::max(box.x1, x);
                box.y1 = std::max(box.y1, y);
            }
        }
    };
    for (const auto& set : shape.paths) {
        consider(set.outer);
        for (const auto& hole : set.holes) {
            consider(hole);
        }
    }
    return any ? std::optional(box) : std::nullopt;
}

} // namespace

EditController::EditController(StudioController& studio, QObject* parent)
    : QObject(parent), studio_(studio) {
    gateStamp_ = documentStamp(studio_);
    treeGateStamp_ = treeStamp();
    // Connecté en premier : le cache est invalidé avant que QML ne relise `tree`.
    connect(this, &EditController::treeChanged, this, [this] { treeCache_.reset(); });
    connect(&studio_, &StudioController::changed, this, [this] {
        // L'arbre (lignes, calques, types) ne dépend PAS de la sélection : un clic ne doit pas
        // le reconstruire ni faire recalculer ses milliers de lignes côté QML. La sélection a
        // son propre signal (selectionStateChanged).
        const auto stamp = documentStamp(studio_);
        const auto tree = treeStamp();
        if (tree != treeGateStamp_) { // l'arbre d'objets n'est reconstruit que s'il a changé
            treeGateStamp_ = tree;
            gateStamp_ = stamp;
            emit treeChanged();
        } else if (stamp != gateStamp_) {
            gateStamp_ = stamp;
            emit selectionStateChanged();
        }
    });
    // Tout ce qui recompose l'arbre peut aussi déplacer la boîte et les compteurs de sélection.
    connect(this, &EditController::treeChanged, this, &EditController::selectionStateChanged);
    connect(&studio_, &StudioController::sceneChanged, this, &EditController::treeChanged);
    connect(&studio_, &StudioController::documentReplaced, this, [this] {
        saved_.clear(); // les identifiants d'un autre document n'ont aucun sens ici
        move_.reset();
        emit savedSelectionsChanged();
    });
}

EditController::~EditController() = default;

void EditController::setSnapEnabled(bool value) {
    if (snap_ != value) {
        snap_ = value;
        emit snapChanged();
    }
}

void EditController::setEyedropper(bool value) {
    if (eyedropper_ != value) {
        eyedropper_ = value;
        say(value ? QStringLiteral("Pipette : cliquez sur un objet pour copier sa couleur")
                  : QString{});
        emit eyedropperChanged();
    }
}

void EditController::say(const QString& text) {
    message_ = text;
    emit messageChanged();
}

bool EditController::refuse(const QString& why) {
    say(why);
    return false;
}

std::vector<std::uint64_t> EditController::selectedIds() const {
    std::vector<std::uint64_t> ids;
    const auto& project = studio_.session().project();
    for (const auto& target : studio_.session().selection().targets()) {
        if (target.kind != TargetKind::EmbroideryObject) {
            continue;
        }
        // Un objet dont le calque est verrouillé reste intouchable au canevas.
        const auto* object = project.findEmbroidery(ObjectId{target.id});
        if (object && !project.shapeLockedByCalque(object->source_vector)) {
            ids.push_back(target.id);
        }
    }
    return ids;
}

std::vector<std::uint64_t> EditController::selectedGeometryIds() const {
    std::vector<std::uint64_t> ids = selectedIds();
    const auto& project = studio_.session().project();
    for (const auto& target : studio_.session().selection().targets()) {
        if (target.kind != TargetKind::VectorObject) {
            continue;
        }
        const auto* shape = project.findObject(ObjectId{target.id});
        if (shape == nullptr || project.shapeEditLocked(shape->id)) {
            continue;
        }
        // Une couche de cette forme est déjà visée : transformer aussi la forme la déplacerait
        // deux fois (une transformation de broderie s'applique à sa forme source).
        const bool viaEmbroidery = std::ranges::any_of(ids, [&](std::uint64_t id) {
            const auto* emb = project.findEmbroidery(ObjectId{id});
            return emb != nullptr && emb->source_vector == shape->id;
        });
        if (!viaEmbroidery) {
            ids.push_back(target.id);
        }
    }
    return ids;
}

void EditController::selectMixedIds(const std::vector<std::uint64_t>& ids, bool additive) {
    const auto& project = studio_.session().project();
    std::vector<Target> targets;
    if (additive) {
        targets = studio_.session().selection().targets();
    }
    for (const auto id : ids) {
        Target target{TargetKind::EmbroideryObject, id};
        if (project.findEmbroidery(ObjectId{id}) == nullptr) {
            if (project.findObject(ObjectId{id}) == nullptr) {
                continue;
            }
            target.kind = TargetKind::VectorObject;
        }
        if (std::ranges::find(targets, target) == targets.end()) {
            targets.push_back(target);
        }
    }
    studio_.session().selection().replace(std::move(targets));
}

int EditController::selectedEmbroideryCount() const {
    return static_cast<int>(
        std::ranges::count_if(studio_.session().selection().targets(), [](const Target& target) {
            return target.kind == TargetKind::EmbroideryObject;
        }));
}

void EditController::setShapeScope(bool value) {
    if (value != shapeScope_) {
        shapeScope_ = value;
        emit shapeScopeChanged();
    }
}

int EditController::selectedShapeCount() const {
    const auto& session = studio_.session();
    return static_cast<int>(
        resolveEditableShapes(session.project(), session.selection().targets()).size());
}

int EditController::selectedCount() const {
    int count = 0;
    for (const auto& target : studio_.session().selection().targets()) {
        // Une forme non brodée (espace Vecteur) compte : elle se déplace, se duplique, se supprime.
        count +=
            target.kind == TargetKind::EmbroideryObject || target.kind == TargetKind::VectorObject
                ? 1
                : 0;
    }
    return count;
}

bool EditController::visibleObject(std::uint64_t id) const {
    const auto& project = studio_.session().project();
    const auto* object = project.findEmbroidery(ObjectId{id});
    return object && object->visible && project.calqueVisible(*object);
}

// Sélectionnable en masse (tout, inverser, par couleur/type/calque, rectangle) : visible ET hors
// d'un calque verrouillé. Un verrou de calque protège ses objets de toute édition accidentelle ;
// ils restent des cibles d'aimantation (`visibleObject`).
bool EditController::selectableObject(std::uint64_t id) const {
    const auto& project = studio_.session().project();
    const auto* object = project.findEmbroidery(ObjectId{id});
    return object && object->visible && project.calqueVisible(*object) &&
           !project.shapeLockedByCalque(object->source_vector);
}

bool EditController::selectIds(const std::vector<std::uint64_t>& ids, bool additive) {
    std::vector<Target> targets;
    if (additive) {
        targets = studio_.session().selection().targets();
    }
    for (const auto id : ids) {
        const Target target{TargetKind::EmbroideryObject, id};
        if (std::ranges::find(targets, target) == targets.end()) {
            targets.push_back(target);
        }
    }
    studio_.session().selection().replace(std::move(targets));
    return !ids.empty();
}

std::optional<RectMm> EditController::selectionBounds() const {
    const auto& scene = studio_.scene();
    const auto& project = studio_.session().project();
    std::optional<RectMm> box;
    const auto include = [&box](const RectMm& r) {
        if (!box) {
            box = r;
        } else {
            box->x0 = std::min(box->x0, r.x0);
            box->y0 = std::min(box->y0, r.y0);
            box->x1 = std::max(box->x1, r.x1);
            box->y1 = std::max(box->y1, r.y1);
        }
    };
    for (const auto& target : studio_.session().selection().targets()) {
        if (target.kind == TargetKind::EmbroideryObject && scene) {
            if (const auto found = scene->objectBounds.find(target.id);
                found != scene->objectBounds.end()) {
                include(found->second);
            }
        } else if (target.kind == TargetKind::VectorObject) {
            // Forme toujours vectorielle (pas encore convertie) : aucune brin cousu, donc aucune
            // entrée dans `scene->objectBounds` ; le cadre vient de son tracé.
            const auto* shape = project.findObject(ObjectId{target.id});
            if (shape != nullptr && !project.shapeEditLocked(shape->id)) {
                if (const auto shapeBox = vectorShapeSceneBounds(*shape)) {
                    include(*shapeBox);
                }
            }
        }
    }
    return box;
}

QVariantMap EditController::selectionBox() const {
    const PerfScope perf("get.selectionBox");
    const auto box = selectionBounds();
    if (!box) {
        return {};
    }
    return {{QStringLiteral("x"), box->x0},
            {QStringLiteral("y"), box->y0},
            {QStringLiteral("width"), box->width()},
            {QStringLiteral("height"), box->height()},
            {QStringLiteral("cx"), (box->x0 + box->x1) / 2.0},
            {QStringLiteral("cy"), (box->y0 + box->y1) / 2.0}};
}

PointMm EditController::selectionCentreModel() const {
    const auto box = selectionBounds();
    if (!box) {
        return {};
    }
    return {(box->x0 + box->x1) / 2.0, -(box->y0 + box->y1) / 2.0};
}

// --- Sélection ----------------------------------------------------------------------------------

int EditController::selectAll() {
    if (shapeScope_) {
        return selectAllShapes(); // espace Vecteur : les formes, brodées ou non
    }
    std::vector<std::uint64_t> ids;
    for (const auto& object : studio_.session().project().embroidery_objects) {
        if (selectableObject(object.id.value)) {
            ids.push_back(object.id.value);
        }
    }
    if (ids.empty()) {
        return refuse(QStringLiteral("Aucun objet à sélectionner")), 0;
    }
    (void)selectIds(ids);
    say(agree(ids.size(), QStringLiteral("%1 objet sélectionné"),
              QStringLiteral("%1 objets sélectionnés")));
    return static_cast<int>(ids.size());
}

void EditController::selectNone() {
    studio_.clearSelection();
}

int EditController::invertSelection() {
    if (shapeScope_) {
        return invertShapes();
    }
    std::vector<std::uint64_t> ids;
    for (const auto& object : studio_.session().project().embroidery_objects) {
        const Target target{TargetKind::EmbroideryObject, object.id.value};
        if (selectableObject(object.id.value) && !studio_.session().selection().contains(target)) {
            ids.push_back(object.id.value);
        }
    }
    (void)selectIds(ids);
    say(agree(ids.size(), QStringLiteral("Sélection inversée : %1 objet"),
              QStringLiteral("Sélection inversée : %1 objets")));
    return static_cast<int>(ids.size());
}

int EditController::selectSameColor() {
    const auto& project = studio_.session().project();
    std::set<std::array<std::uint8_t, 3>> colours;
    for (const auto& target : studio_.session().selection().targets()) {
        if (const auto* object = project.findEmbroidery(ObjectId{target.id})) {
            colours.insert(object->rgb);
        }
    }
    if (colours.empty()) {
        return refuse(QStringLiteral("Sélectionnez d'abord un objet")), 0;
    }
    std::vector<std::uint64_t> ids;
    for (const auto& object : project.embroidery_objects) {
        if (colours.contains(object.rgb) && selectableObject(object.id.value)) {
            ids.push_back(object.id.value);
        }
    }
    (void)selectIds(ids);
    say(agree(ids.size(), QStringLiteral("%1 objet de même couleur"),
              QStringLiteral("%1 objets de même couleur")));
    return static_cast<int>(ids.size());
}

int EditController::selectNeighbors() {
    const auto& scene = studio_.scene();
    if (!scene || studio_.session().selection().empty()) {
        return refuse(QStringLiteral("Sélectionnez d'abord un objet")), 0;
    }
    std::vector<std::uint64_t> ids;
    for (const auto& [id, box] : scene->objectBounds) {
        if (!selectableObject(id)) {
            continue;
        }
        const Target self{TargetKind::EmbroideryObject, id};
        bool next = studio_.session().selection().contains(self);
        for (const auto& target : studio_.session().selection().targets()) {
            const auto found = scene->objectBounds.find(target.id);
            if (!next && found != scene->objectBounds.end() && touches(box, found->second, 0.5)) {
                next = true;
            }
        }
        if (next) {
            ids.push_back(id);
        }
    }
    (void)selectIds(ids);
    say(agree(ids.size(), QStringLiteral("%1 objet avec les voisines"),
              QStringLiteral("%1 objets avec les voisines")));
    return static_cast<int>(ids.size());
}

int EditController::selectByType(const QString& typeId) {
    std::vector<std::uint64_t> ids;
    for (const auto& object : studio_.session().project().embroidery_objects) {
        const auto type = stitchTypeId(object);
        if (QString::fromUtf8(type.data(), static_cast<qsizetype>(type.size())) == typeId &&
            selectableObject(object.id.value)) {
            ids.push_back(object.id.value);
        }
    }
    if (ids.empty()) {
        return refuse(QStringLiteral("Aucun objet de ce type")), 0;
    }
    (void)selectIds(ids);
    say(agree(ids.size(), QStringLiteral("%1 objet de type %2"),
              QStringLiteral("%1 objets de type %2"))
            .arg(typeId));
    return static_cast<int>(ids.size());
}

std::vector<std::uint64_t> EditController::smallObjects(double maxAreaMm2) const {
    std::vector<std::uint64_t> ids;
    if (!(maxAreaMm2 > 0.0)) {
        return ids;
    }
    for (const auto id :
         stitch_analysis::small_object_ids(studio_.session().project(), maxAreaMm2)) {
        if (selectableObject(id.value)) {
            ids.push_back(id.value);
        }
    }
    return ids;
}

int EditController::smallObjectCount(double maxAreaMm2) const {
    return static_cast<int>(smallObjects(maxAreaMm2).size());
}

int EditController::selectSmallObjects(double maxAreaMm2) {
    const auto ids = smallObjects(maxAreaMm2);
    if (ids.empty()) {
        return refuse(QStringLiteral("Aucune miette sous %1 mm²").arg(maxAreaMm2)), 0;
    }
    (void)selectIds(ids);
    say(QStringLiteral("%1 miette(s) sous %2 mm²").arg(ids.size()).arg(maxAreaMm2));
    return static_cast<int>(ids.size());
}

bool EditController::selectNextSmallObject(double maxAreaMm2, bool forward) {
    const auto ids = smallObjects(maxAreaMm2);
    if (ids.empty()) {
        return refuse(QStringLiteral("Aucune miette sous %1 mm²").arg(maxAreaMm2)), false;
    }
    // Repère : la miette sélectionnée la plus avancée dans le sens du parcours.
    const auto& selection = studio_.session().selection();
    const auto n = static_cast<std::ptrdiff_t>(ids.size());
    std::ptrdiff_t current = -1;
    for (std::ptrdiff_t i = 0; i < n; ++i) {
        const auto k = forward ? i : n - 1 - i;
        if (selection.contains(Target{TargetKind::EmbroideryObject, ids[k]})) {
            current = k;
        }
    }
    const auto next =
        current < 0 ? (forward ? 0 : n - 1) : ((current + (forward ? 1 : -1)) + n) % n;
    (void)selectIds({ids[next]});
    say(QStringLiteral("Miette %1 / %2").arg(next + 1).arg(n));
    return true;
}

int EditController::selectByLayer(const QString& calqueId) {
    const auto wanted = parseId(calqueId);
    const auto& project = studio_.session().project();
    if (!wanted) {
        return 0;
    }
    const auto* layer = project.findCalque(ObjectId{*wanted});
    if (layer == nullptr) {
        return refuse(QStringLiteral("Calque inconnu")), 0;
    }
    (void)studio_.session().selectCalque(layer->id); // un clic sur le calque le rend actif
    if (layer->locked) {
        studio_.session().selection().clear();
        return refuse(QStringLiteral("Calque verrouillé : ses objets ne se sélectionnent pas")), 0;
    }
    std::vector<std::uint64_t> ids;
    for (const auto& object : project.embroidery_objects) {
        const auto* calque = project.calqueOfShape(object.source_vector);
        if (calque && calque->id.value == *wanted && object.visible) {
            ids.push_back(object.id.value);
        }
    }
    (void)selectIds(ids);
    say(agree(ids.size(), QStringLiteral("%1 objet dans le calque"),
              QStringLiteral("%1 objets dans le calque")));
    return static_cast<int>(ids.size());
}

int EditController::selectGroup(const QString& groupId) {
    const auto wanted = parseId(groupId);
    const auto& project = studio_.session().project();
    if (!wanted) {
        return 0;
    }
    std::vector<std::uint64_t> ids;
    for (const auto& object : project.embroidery_objects) {
        const auto* shape = project.findObject(object.source_vector);
        if (shape && project.groupIsWithin(shape->group, ObjectId{*wanted})) {
            ids.push_back(object.id.value);
        }
    }
    (void)selectIds(ids);
    return static_cast<int>(ids.size());
}

int EditController::selectRect(double x0, double y0, double x1, double y1, bool crossing,
                               bool additive) {
    const auto& scene = studio_.scene();
    if (!scene) {
        return 0;
    }
    const RectMm rect{std::min(x0, x1), std::min(y0, y1), std::max(x0, x1), std::max(y0, y1)};
    std::vector<std::uint64_t> ids;
    for (const auto& [id, box] : scene->objectBounds) { // std::map : ordre croissant, déterministe
        if (!selectableObject(id)) {
            continue;
        }
        const bool inside =
            box.x0 >= rect.x0 && box.x1 <= rect.x1 && box.y0 >= rect.y0 && box.y1 <= rect.y1;
        if (crossing ? touches(box, rect, 0.0) : inside) {
            ids.push_back(id);
        }
    }
    if (ids.empty() && !additive) {
        studio_.clearSelection();
        return 0;
    }
    (void)selectIds(ids, additive);
    return static_cast<int>(ids.size());
}

namespace {
// Formes saisissables au canevas Vecteur, dans l'ordre du document : montrées (ni cachées, ni
// masquées par un filtre ou un calque) et non verrouillées.
std::vector<const document::VectorObject*> selectableShapes(const document::Project& project) {
    const auto hidden = shapesHiddenByDisplay(project);
    std::vector<const document::VectorObject*> out;
    for (std::size_t i = 0; i < project.vector_objects.size(); ++i) {
        const auto& shape = project.vector_objects[i];
        if (shape.visible && !hidden[i] && !project.shapeEditLocked(shape.id)) {
            out.push_back(&shape);
        }
    }
    return out;
}

// Identifiant qui désigne une forme dans la sélection, comme un clic de l'espace Vecteur : sa
// broderie si elle est brodée, sinon la forme elle-même.
std::uint64_t shapeSelectionId(const document::Project& project, ObjectId shape) {
    const auto* object = embroideryOfShape(project, shape);
    return object != nullptr ? object->id.value : shape.value;
}
} // namespace

int EditController::selectShapesRect(double x0, double y0, double x1, double y1, bool crossing,
                                     bool additive) {
    const auto& project = studio_.session().project();
    const RectMm rect{std::min(x0, x1), std::min(y0, y1), std::max(x0, x1), std::max(y0, y1)};
    std::vector<std::uint64_t> ids;
    for (const auto* shape : selectableShapes(project)) { // ordre du document : déterministe
        const auto box = vectorShapeSceneBounds(*shape);
        if (!box) {
            continue;
        }
        const bool inside =
            box->x0 >= rect.x0 && box->x1 <= rect.x1 && box->y0 >= rect.y0 && box->y1 <= rect.y1;
        if (crossing ? touches(*box, rect, 0.0) : inside) {
            ids.push_back(shapeSelectionId(project, shape->id));
        }
    }
    if (ids.empty() && !additive) {
        studio_.clearSelection();
        return 0;
    }
    selectMixedIds(ids, additive);
    return static_cast<int>(ids.size());
}

int EditController::selectAllShapes() {
    const auto& project = studio_.session().project();
    std::vector<std::uint64_t> ids;
    for (const auto* shape : selectableShapes(project)) {
        ids.push_back(shapeSelectionId(project, shape->id));
    }
    if (ids.empty()) {
        return refuse(QStringLiteral("Aucune forme à sélectionner")), 0;
    }
    selectMixedIds(ids);
    say(ids.size() > 1 ? QStringLiteral("%1 formes sélectionnées").arg(ids.size())
                       : QStringLiteral("%1 forme sélectionnée").arg(ids.size()));
    return static_cast<int>(ids.size());
}

int EditController::invertShapes() {
    const auto& session = studio_.session();
    const auto& project = session.project();
    std::vector<ObjectId> designated;
    for (const auto& target : session.selection().targets()) {
        if (const auto shape = shapeOfTarget(project, target)) {
            designated.push_back(*shape);
        }
    }
    std::vector<std::uint64_t> ids;
    for (const auto* shape : selectableShapes(project)) {
        if (std::ranges::find(designated, shape->id) == designated.end()) {
            ids.push_back(shapeSelectionId(project, shape->id));
        }
    }
    selectMixedIds(ids);
    say(QStringLiteral("Sélection inversée : %1 forme(s)").arg(ids.size()));
    return static_cast<int>(ids.size());
}

bool EditController::saveSelection(const QString& name) {
    const auto ids = selectedIds();
    const QString trimmed = name.trimmed();
    if (ids.empty() || trimmed.isEmpty()) {
        return refuse(QStringLiteral("Sélectionnez des objets et donnez un nom"));
    }
    for (auto& entry : saved_) {
        if (entry.first == trimmed) {
            entry.second = ids;
            say(QStringLiteral("Sélection « %1 » mise à jour").arg(trimmed));
            emit savedSelectionsChanged();
            return true;
        }
    }
    saved_.emplace_back(trimmed, ids);
    say(QStringLiteral("Sélection « %1 » mémorisée").arg(trimmed));
    emit savedSelectionsChanged();
    return true;
}

bool EditController::recallSelection(const QString& name) {
    for (const auto& entry : saved_) {
        if (entry.first != name) {
            continue;
        }
        std::vector<std::uint64_t> alive;
        for (const auto id : entry.second) {
            if (studio_.session().exists({TargetKind::EmbroideryObject, id})) {
                alive.push_back(id);
            }
        }
        if (alive.empty()) {
            return refuse(QStringLiteral("Les objets de cette sélection n'existent plus"));
        }
        (void)selectIds(alive);
        say(QStringLiteral("Sélection « %1 » rappelée").arg(name));
        return true;
    }
    return refuse(QStringLiteral("Sélection inconnue"));
}

bool EditController::deleteSavedSelection(const QString& name) {
    const auto removed = std::erase_if(saved_, [&](const auto& e) { return e.first == name; });
    if (removed != 0) {
        emit savedSelectionsChanged();
    }
    return removed != 0;
}

QStringList EditController::savedSelections() const {
    QStringList names;
    for (const auto& entry : saved_) {
        names.push_back(entry.first);
    }
    return names;
}

QString EditController::stitchTypeName(const QString& type) const {
    const std::string id = type.toStdString();
    const auto label = stitchTypeLabel(id);
    return QString::fromUtf8(label.data(), static_cast<qsizetype>(label.size()));
}

QStringList EditController::stitchTypes() const {
    std::set<std::string> types;
    for (const auto& object : studio_.session().project().embroidery_objects) {
        types.emplace(stitchTypeId(object));
    }
    QStringList list;
    for (const auto& type : types) {
        list.push_back(QString::fromStdString(type));
    }
    return list;
}

// --- Transformations ----------------------------------------------------------------------------

bool EditController::applyBatch(const std::string& batch, const QString& label,
                                const QString& done) {
    if (batch.empty()) {
        return refuse(
            QStringLiteral("%1 : rien à faire (sélection ou valeur insuffisante)").arg(label));
    }
    const auto result = studio_.session().applyBatch(batch, label.toStdString());
    if (!result.committed) {
        return refuse(QStringLiteral("%1 refusé").arg(label));
    }
    say(done.isEmpty() ? label : done);
    return true;
}

std::string EditController::mergeBatches(const std::vector<std::string>& batches) {
    std::string ops;
    for (const auto& batch : batches) {
        const auto open = batch.find("\"operations\":[");
        const auto close = batch.rfind(']');
        if (open == std::string::npos || close == std::string::npos) {
            continue;
        }
        const auto begin = open + std::string("\"operations\":[").size();
        if (close > begin) {
            ops += (ops.empty() ? "" : ",") + batch.substr(begin, close - begin);
        }
    }
    return ops.empty() ? std::string{}
                       : R"({"schema":"openstitch.batch/1","operations":[)" + ops + "]}";
}

std::optional<ObjectId> EditController::selectedTextBlock() const {
    const auto& project = studio_.session().project();
    std::optional<ObjectId> owner;
    std::set<ObjectId> shapes;
    const auto ids = selectedGeometryIds();
    for (const auto value : ids) {
        const auto* embroidery = project.findEmbroidery(ObjectId{value});
        const auto* shape =
            project.findObject(embroidery ? embroidery->source_vector : ObjectId{value});
        if (!shape || !shape->text_owner || (owner && owner != shape->text_owner)) {
            return std::nullopt;
        }
        owner = shape->text_owner;
        shapes.insert(shape->id);
    }
    if (owner && std::ranges::any_of(project.vector_objects, [&](const auto& shape) {
            return shape.text_owner == owner && !shapes.contains(shape.id);
        })) {
        return std::nullopt;
    }
    return owner;
}

bool EditController::transformTextBlock(ObjectId owner, PointMm pivot, double degrees,
                                        double factor) {
    QJsonObject op{{QStringLiteral("op"), QStringLiteral("transform_text_block")},
                   {QStringLiteral("text_object"), QJsonValue(static_cast<qint64>(owner.value))},
                   {QStringLiteral("center_mm"), QJsonArray{pivot.x, pivot.y}},
                   {QStringLiteral("angle_deg"), degrees},
                   {QStringLiteral("factor"), factor}};
    const auto json =
        QJsonDocument(QJsonObject{{QStringLiteral("schema"), QStringLiteral("openstitch.batch/1")},
                                  {QStringLiteral("operations"), QJsonArray{op}}})
            .toJson(QJsonDocument::Compact);
    return applyBatch(json.toStdString(),
                      degrees != 0.0 ? QStringLiteral("Pivoter le texte")
                                     : QStringLiteral("Redimensionner le texte"),
                      {});
}

bool EditController::rotate(double degrees) {
    const auto pivot = selectionCentreModel();
    if (const auto text = selectedTextBlock()) {
        if (!std::isfinite(degrees) || std::abs(degrees) < 1e-6) {
            return false;
        }
        return transformTextBlock(*text, pivot, degrees, 1.0);
    }
    return applyBatch(batchRotate(selectedGeometryIds(), degrees, pivot), QStringLiteral("Pivoter"),
                      {});
}

bool EditController::rotateAround(double degrees, double pivotXmm, double pivotYmm) {
    if (!std::isfinite(degrees) || !std::isfinite(pivotXmm) || !std::isfinite(pivotYmm)) {
        return refuse(QStringLiteral("Pivoter : angle ou centre invalide"));
    }
    if (std::abs(degrees) > 360.0) {
        return refuse(QStringLiteral("Pivoter : angle entre -360 et 360 degrés"));
    }
    if (selectedGeometryIds().empty()) {
        return refuse(QStringLiteral("Pivoter : sélection vide"));
    }
    if (const auto text = selectedTextBlock()) {
        return transformTextBlock(*text, {pivotXmm, pivotYmm}, degrees, 1.0);
    }
    return applyBatch(batchRotate(selectedGeometryIds(), degrees, {pivotXmm, pivotYmm}),
                      QStringLiteral("Pivoter autour d'un centre"), {});
}

QVariantMap EditController::selectionCentreMm() const {
    const auto centre = selectionCentreModel();
    return {{QStringLiteral("x"), centre.x}, {QStringLiteral("y"), centre.y}};
}

bool EditController::rotate90(bool clockwise) {
    const double degrees = clockwise ? -90.0 : 90.0;
    if (const auto text = selectedTextBlock()) {
        return transformTextBlock(*text, selectionCentreModel(), degrees, 1.0);
    }
    return applyBatch(batchRotate(selectedGeometryIds(), degrees, selectionCentreModel()),
                      QStringLiteral("Pivoter de 90°"), {});
}

bool EditController::mirror(bool horizontal) {
    return applyBatch(
        batchMirror(selectedGeometryIds(),
                    horizontal ? MirrorAxis::Horizontal : MirrorAxis::Vertical,
                    selectionCentreModel()),
        horizontal ? QStringLiteral("Miroir horizontal") : QStringLiteral("Miroir vertical"), {});
}

bool EditController::scale(double factor, double anchorXmm, double anchorYmm) {
    if (const auto text = selectedTextBlock()) {
        if (!std::isfinite(factor) || std::abs(factor - 1.0) < 1e-4 || !std::isfinite(anchorXmm) ||
            !std::isfinite(anchorYmm)) {
            return false;
        }
        return transformTextBlock(*text, {anchorXmm, -anchorYmm}, 0.0, factor);
    }
    return applyBatch(batchScale(selectedGeometryIds(), factor, {anchorXmm, -anchorYmm}),
                      QStringLiteral("Redimensionner"), {});
}

bool EditController::duplicate(double offsetMm) {
    if (const auto owner = selectedTextBlock()) {
        auto& session = studio_.session();
        const auto& project = session.project();
        if (!std::isfinite(offsetMm) || std::abs(offsetMm) > 1000.0) {
            return refuse(tr("Décalage de duplication invalide."));
        }
        document::Project copy;
        copy.text_objects.push_back(*project.findText(*owner));
        std::set<ObjectId> copiedShapes;
        for (const auto& shape : project.vector_objects) {
            if (shape.text_owner == owner) {
                copy.vector_objects.push_back(shape);
                copiedShapes.insert(shape.id);
            }
        }
        for (const auto& object : project.embroidery_objects) {
            if (copiedShapes.contains(object.source_vector)) {
                copy.embroidery_objects.push_back(object);
            }
        }
        const auto offset = to_micrometers(Millimeters{offsetMm});
        std::string reason;
        auto command = commands::make_insert_design_command(
            project, std::move(copy), {offset, Micrometers{-offset.value}}, &reason);
        if (!command) {
            return refuse(QString::fromStdString(reason));
        }
        session.execute(std::move(command));
        studio_.selectTextBlock(QString::number(session.project().text_objects.back().id.value));
        say(tr("Texte dupliqué"));
        return true;
    }
    const auto ids = selectedGeometryIds();
    const auto batch = batchDuplicate(ids, {offsetMm, -offsetMm});
    if (batch.empty()) {
        return refuse(QStringLiteral("Dupliquer : sélection vide"));
    }
    const auto result = studio_.session().applyBatch(batch, "Dupliquer");
    if (!result.committed) {
        return refuse(QStringLiteral("Duplication refusée"));
    }
    // Les copies deviennent la sélection (broderies, ou formes si l'original n'était pas brodé).
    selectMixedIds(createdObjectIds(result.report));
    say(agree(ids.size(), QStringLiteral("%1 objet dupliqué"),
              QStringLiteral("%1 objets dupliqués")));
    return true;
}

bool EditController::copySelection() {
    const auto ids = selectedGeometryIds();
    if (ids.empty()) {
        return refuse(QStringLiteral("Copier : sélection vide"));
    }
    // Store as simple JSON array of object IDs (as strings)
    QJsonArray idsArray;
    for (const auto id : ids) {
        idsArray.append(QString::number(id));
    }
    QJsonObject clipboardData;
    clipboardData["version"] = 1;
    clipboardData["type"] = "openstitch.selection";
    clipboardData["ids"] = idsArray;
    QJsonDocument doc(clipboardData);
    QApplication::clipboard()->setText(doc.toJson(QJsonDocument::Compact));
    say(agree(ids.size(), QStringLiteral("Copié : %1 objet"), QStringLiteral("Copié : %1 objets")));
    return true;
}

bool EditController::cutSelection() {
    if (!copySelection()) {
        return false;
    }
    return deleteSelection();
}

bool EditController::pasteSelection() {
    const QString text = QApplication::clipboard()->text();
    if (text.isEmpty()) {
        return refuse(QStringLiteral("Coller : presse-papiers vide"));
    }
    QJsonParseError error;
    QJsonDocument doc = QJsonDocument::fromJson(text.toUtf8(), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject()) {
        return refuse(QStringLiteral("Coller : données invalides dans le presse-papiers"));
    }
    const auto obj = doc.object();
    if (obj.value("type").toString() != "openstitch.selection" ||
        obj.value("version").toInt() != 1) {
        return refuse(QStringLiteral("Coller : format non reconnu"));
    }
    const auto idsArray = obj.value("ids").toArray();
    if (idsArray.isEmpty()) {
        return refuse(QStringLiteral("Coller : aucune donnée à coller"));
    }
    std::vector<std::uint64_t> ids;
    ids.reserve(idsArray.size());
    for (const auto val : idsArray) {
        bool ok = false;
        const auto id = val.toString().toULongLong(&ok);
        if (ok)
            ids.push_back(id);
    }
    if (ids.empty()) {
        return refuse(QStringLiteral("Coller : aucun ID valide"));
    }
    // Use batchDuplicate to create copies at an offset
    const auto batch = batchDuplicate(ids, {5.0, -5.0});
    if (batch.empty()) {
        return refuse(QStringLiteral("Coller : impossible de dupliquer"));
    }
    const auto result = studio_.session().applyBatch(batch, "Coller");
    if (!result.committed) {
        return refuse(QStringLiteral("Coller refusé"));
    }
    // Select the newly created objects
    selectMixedIds(createdObjectIds(result.report));
    say(agree(ids.size(), QStringLiteral("Collé : %1 objet"), QStringLiteral("Collé : %1 objets")));
    return true;
}

bool EditController::deleteSelection() {
    if (const auto text = selectedTextBlock()) {
        return removeTextBlock(*text);
    }
    const auto ids = selectedIds();
    if (ids.empty()) {
        // Aucune broderie visée, mais des formes non brodées (arbre, espace Vecteur) : Suppr les
        // supprime au lieu de rester sans effet.
        return selectedShapeCount() > 0 ? deleteShapes()
                                        : refuse(QStringLiteral("Supprimer : sélection vide"));
    }
    // Même règle que l'espace Vecteur : l'objet part avec sa forme, sauf si une autre couche de
    // points de cette forme reste (`with_source`, une seule étape d'annulation).
    std::vector<ObjectId> shapes; // formes distinctes des objets visés
    for (const auto id : ids) {
        if (const auto* emb = studio_.session().project().findEmbroidery(ObjectId{id});
            emb != nullptr && std::ranges::find(shapes, emb->source_vector) == shapes.end()) {
            shapes.push_back(emb->source_vector);
        }
    }
    if (!applyBatch(batchRemove(ids, true), QStringLiteral("Supprimer"), {})) {
        return false;
    }
    // Dire ce qu'est devenue la forme : partie avec l'objet, ou gardée pour une autre couche.
    const auto kept = std::ranges::count_if(shapes, [this](ObjectId shape) {
        return studio_.session().project().findObject(shape) != nullptr;
    });
    const QString removed = agree(ids.size(), QStringLiteral("%1 objet supprimé"),
                                  QStringLiteral("%1 objets supprimés"));
    say(kept == 0
            ? removed + (ids.size() <= 1 ? QStringLiteral(" avec sa forme")
                                         : QStringLiteral(" avec leur forme"))
            : removed +
                  agree(static_cast<std::size_t>(kept),
                        QStringLiteral(" ; %1 forme gardée pour une autre couche de points"),
                        QStringLiteral(" ; %1 formes gardées pour une autre couche de points")));
    return true;
}

bool EditController::removeStitchesOnly() {
    const auto ids = selectedIds();
    return applyBatch(batchRemove(ids, false), QStringLiteral("Retirer les points"),
                      agree(ids.size(),
                            QStringLiteral("Points retirés de %1 objet : forme conservée"),
                            QStringLiteral("Points retirés de %1 objets : formes conservées")));
}

bool EditController::removeTextBlock(ObjectId owner) {
    studio_.session().execute(std::make_unique<commands::RemoveTextObjectCommand>(owner));
    say(tr("Texte supprimé"));
    return true;
}

bool EditController::deleteShapes() {
    if (const auto text = selectedTextBlock()) {
        return removeTextBlock(*text);
    }
    auto& session = studio_.session();
    auto removal = prepareShapeRemoval(session.project(), session.selection().targets());
    if (!removal.command) {
        return refuse(QStringLiteral("Supprimer la forme : rien à supprimer (sélection vide, "
                                     "verrouillée ou lettre de texte)"));
    }
    session.execute(std::move(removal.command)); // la sélection est élaguée par la session
    say(QStringLiteral("%1 forme(s) supprimée(s) avec %2 broderie(s)")
            .arg(removal.shapes)
            .arg(removal.embroideries));
    return true;
}

bool EditController::align(const QString& mode) {
    static const std::pair<const char*, AlignMode> modes[] = {
        {"left", AlignMode::Left}, {"centerH", AlignMode::CenterH}, {"right", AlignMode::Right},
        {"top", AlignMode::Top},   {"centerV", AlignMode::CenterV}, {"bottom", AlignMode::Bottom}};
    for (const auto& [name, value] : modes) {
        if (mode == QLatin1String(name)) {
            return applyBatch(batchAlign(studio_.session().project(), selectedIds(), value),
                              QStringLiteral("Aligner"), {});
        }
    }
    return refuse(QStringLiteral("Alignement inconnu"));
}

bool EditController::distribute(bool horizontal) {
    return applyBatch(
        batchDistribute(studio_.session().project(), selectedIds(),
                        horizontal ? DistributeAxis::Horizontal : DistributeAxis::Vertical),
        QStringLiteral("Répartir"), {});
}

bool EditController::placeSelection(double xMm, double yMm, double widthMm, double heightMm,
                                    double rotateDeg) {
    const auto ids = selectedGeometryIds();
    if (ids.empty()) {
        return refuse(QStringLiteral("Placer : sélection vide"));
    }
    const auto opt = [](double v) {
        return std::isfinite(v) ? std::optional<double>(v) : std::nullopt;
    };
    // `place` n'accepte qu'un objet de broderie : une forme non brodée passe par le chemin
    // translation / échelle / rotation ci-dessous, qui accepte les formes.
    if (ids.size() == 1 && studio_.session().project().findEmbroidery(ObjectId{ids.front()})) {
        PlaceRequest request{opt(xMm), opt(yMm), opt(widthMm), opt(heightMm),
                             std::isfinite(rotateDeg) ? rotateDeg : 0.0};
        return applyBatch(batchPlace(ids, request), QStringLiteral("Placer"), {});
    }
    const auto box = selectionBounds();
    if (!box) {
        return refuse(QStringLiteral("Placer : emprise inconnue"));
    }
    const PointMm centre{(box->x0 + box->x1) / 2.0, -(box->y0 + box->y1) / 2.0};
    std::vector<std::string> parts;
    if (std::isfinite(rotateDeg) && std::abs(rotateDeg) > 1e-6) {
        parts.push_back(batchRotate(ids, rotateDeg, centre));
    }
    double factor = 1.0;
    if (std::isfinite(widthMm) && box->width() > 0) {
        factor = widthMm / box->width();
    } else if (std::isfinite(heightMm) && box->height() > 0) {
        factor = heightMm / box->height();
    }
    if (std::abs(factor - 1.0) > 1e-4) {
        parts.push_back(batchScale(ids, factor, centre));
    }
    const double dx = std::isfinite(xMm) ? xMm - centre.x : 0.0;
    const double dy = std::isfinite(yMm) ? yMm - centre.y : 0.0;
    if (std::abs(dx) > 1e-4 || std::abs(dy) > 1e-4) {
        parts.push_back(batchTranslate(ids, dx, dy));
    }
    return applyBatch(mergeBatches(parts), QStringLiteral("Placer"), {});
}

bool EditController::stack(const QString& move) {
    return applyBatch(batchStack(selectedIds(), move.toStdString()),
                      QStringLiteral("Ordre de couture"), {});
}

bool EditController::group(const QString& name) {
    return applyBatch(
        batchGroup(selectedIds(), name.isEmpty() ? std::string("Groupe") : name.toStdString()),
        QStringLiteral("Grouper"), {});
}

bool EditController::ungroup() {
    return applyBatch(batchUngroup(studio_.session().project(), selectedIds()),
                      QStringLiteral("Dégrouper"), {});
}

bool EditController::renameObject(const QString& id, const QString& name) {
    const auto value = parseId(id);
    if (!value || name.trimmed().isEmpty() ||
        !studio_.session().exists({TargetKind::EmbroideryObject, *value})) {
        return refuse(QStringLiteral("Renommer : nom ou objet invalide"));
    }
    studio_.session().execute(std::make_unique<commands::RenameEmbroideryCommand>(
        ObjectId{*value}, name.trimmed().toStdString()));
    say(QStringLiteral("Objet renommé"));
    return true;
}

bool EditController::setObjectVisible(const QString& id, bool visible) {
    const auto value = parseId(id);
    return value &&
           applyBatch(batchSetVisible({*value}, visible),
                      visible ? QStringLiteral("Afficher") : QStringLiteral("Masquer"), {});
}

bool EditController::setObjectLocked(const QString& id, bool locked) {
    const auto value = parseId(id);
    return value &&
           applyBatch(batchSetLocked({*value}, locked),
                      locked ? QStringLiteral("Verrouiller") : QStringLiteral("Déverrouiller"), {});
}

bool EditController::applyColorFrom(const QString& sourceId) {
    const auto value = parseId(sourceId);
    const auto* source =
        value ? studio_.session().project().findEmbroidery(ObjectId{*value}) : nullptr;
    if (!source) {
        return refuse(QStringLiteral("Pipette : objet inconnu"));
    }
    return applyBatch(
        batchSetColor(selectedIds(), source->rgb), QStringLiteral("Pipette"),
        QStringLiteral("Couleur copiée depuis %1").arg(QString::fromStdString(source->name)));
}

// --- Déplacement souris -------------------------------------------------------------------------

bool EditController::beginMove() {
    const auto ids = selectedGeometryIds();
    const auto box = selectionBounds();
    const auto& scene = studio_.scene();
    // Sans scène (aucun point cousu, document tout vectoriel), le déplacement reste possible :
    // seules les cibles d'aimantation manquent.
    if (ids.empty() || !box) {
        move_.reset();
        return false;
    }
    MoveState state;
    state.ids = ids;
    state.moving = toModelBox(*box);
    if (scene) {
        for (const auto& [id, other] : scene->objectBounds) {
            if (std::ranges::find(ids, id) == ids.end() && visibleObject(id)) {
                state.targets.push_back(toModelBox(other));
            }
        }
    }
    move_ = std::move(state);
    return true;
}

QVariantMap EditController::previewMove(double dxMm, double dyMm, double thresholdMm, bool snap) {
    if (!move_) {
        return {};
    }
    // Repère modèle : Y inversé par rapport à la scène.
    const auto result = snapMove(move_->moving, {dxMm, -dyMm}, move_->targets,
                                 snap && snap_ ? thresholdMm : 0.0, true);
    QVariantList guides;
    for (const auto& g : result.guides) {
        // Un repère vertical s'étend sur y modèle [from, to] = y scène [-to, -from].
        guides.push_back(
            QVariantMap{{QStringLiteral("vertical"), g.vertical},
                        {QStringLiteral("position"), g.vertical ? g.positionMm : -g.positionMm},
                        {QStringLiteral("from"), g.vertical ? -g.toMm : g.fromMm},
                        {QStringLiteral("to"), g.vertical ? -g.fromMm : g.toMm}});
    }
    return {{QStringLiteral("dx"), result.delta.x},
            {QStringLiteral("dy"), -result.delta.y},
            {QStringLiteral("snappedX"), result.snappedX},
            {QStringLiteral("snappedY"), result.snappedY},
            {QStringLiteral("guides"), guides}};
}

bool EditController::commitMove(double dxMm, double dyMm) {
    if (!move_) {
        return false;
    }
    const auto ids = move_->ids;
    move_.reset();
    return applyBatch(batchTranslate(ids, dxMm, -dyMm), QStringLiteral("Déplacer"), {});
}

void EditController::cancelMove() {
    move_.reset();
}

// --- Calques et arbre ---------------------------------------------------------------------------

namespace {
QString idText(std::uint64_t id) {
    return QString::number(id);
}
} // namespace

bool EditController::addLayer(const QString& name) {
    const auto r = openstitch::desktop_v2::addCalque(studio_.session(), name.toStdString());
    say(r.ok ? QStringLiteral("Calque créé") : QString::fromStdString(r.message));
    return r.ok;
}

bool EditController::duplicateLayer(const QString& id) {
    const auto value = parseId(id);
    const auto r = value ? openstitch::desktop_v2::duplicateCalque(studio_.session(), *value)
                         : ServiceResult{false, "Calque inconnu"};
    say(r.ok ? QStringLiteral("Calque dupliqué") : QString::fromStdString(r.message));
    return r.ok;
}

bool EditController::renameLayer(const QString& id, const QString& name) {
    const auto value = parseId(id);
    const auto r =
        value ? openstitch::desktop_v2::renameCalque(studio_.session(), *value, name.toStdString())
              : ServiceResult{false, "Calque inconnu"};
    say(r.ok ? QStringLiteral("Calque renommé") : QString::fromStdString(r.message));
    return r.ok;
}

bool EditController::removeLayer(const QString& id) {
    const auto value = parseId(id);
    const auto r = value ? openstitch::desktop_v2::removeCalque(studio_.session(), *value)
                         : ServiceResult{false, "Calque inconnu"};
    say(r.ok ? QStringLiteral("Calque supprimé") : QString::fromStdString(r.message));
    return r.ok;
}

bool EditController::setLayerVisible(const QString& id, bool visible) {
    const auto value = parseId(id);
    const auto r =
        value ? openstitch::desktop_v2::setCalqueVisible(studio_.session(), *value, visible)
              : ServiceResult{false, "Calque inconnu"};
    say(r.ok ? QString{} : QString::fromStdString(r.message));
    return r.ok;
}

bool EditController::setLayerLocked(const QString& id, bool locked) {
    const auto value = parseId(id);
    const auto r = value
                       ? openstitch::desktop_v2::setCalqueLocked(studio_.session(), *value, locked)
                       : ServiceResult{false, "Calque inconnu"};
    say(r.ok ? QString{} : QString::fromStdString(r.message));
    return r.ok;
}

bool EditController::moveLayer(const QString& id, int direction) {
    const auto value = parseId(id);
    const auto r = value ? openstitch::desktop_v2::moveCalque(studio_.session(), *value, direction)
                         : ServiceResult{false, "Calque inconnu"};
    say(r.ok ? QStringLiteral("Calque déplacé") : QString::fromStdString(r.message));
    return r.ok;
}

bool EditController::moveSelectionToLayer(const QString& id) {
    const auto value = parseId(id);
    std::vector<std::uint64_t> ids;
    for (const auto& target : studio_.session().selection().targets()) {
        if (target.kind == TargetKind::EmbroideryObject) {
            ids.push_back(target.id);
        }
    }
    const auto r = value
                       ? openstitch::desktop_v2::moveObjectsToCalque(studio_.session(), ids, *value)
                       : ServiceResult{false, "Calque inconnu"};
    say(r.ok ? agree(ids.size(), QStringLiteral("%1 objet déplacé vers le calque"),
                     QStringLiteral("%1 objets déplacés vers le calque"))
             : QString::fromStdString(r.message));
    return r.ok;
}

bool EditController::moveObjectToLayer(const QString& objectId, const QString& layerId) {
    const auto object = parseId(objectId);
    if (!object || !studio_.session().exists({TargetKind::EmbroideryObject, *object})) {
        return refuse(QStringLiteral("Objet inconnu"));
    }
    if (studio_.session().selection().contains({TargetKind::EmbroideryObject, *object})) {
        return moveSelectionToLayer(layerId);
    }
    const auto value = parseId(layerId);
    const auto r =
        value ? openstitch::desktop_v2::moveObjectsToCalque(studio_.session(), {*object}, *value)
              : ServiceResult{false, "Calque inconnu"};
    say(r.ok ? QStringLiteral("Objet déplacé vers le calque") : QString::fromStdString(r.message));
    return r.ok;
}

bool EditController::setActiveLayer(const QString& id) {
    const auto value = parseId(id);
    if (!value || !studio_.session().selectCalque(ObjectId{*value})) {
        return refuse(QStringLiteral("Calque inconnu"));
    }
    return true;
}

bool EditController::isolateLayer(const QString& id) {
    const auto value = parseId(id);
    const auto r = value ? openstitch::desktop_v2::isolateCalque(studio_.session(), *value)
                         : ServiceResult{false, "Calque inconnu"};
    say(r.ok ? QString::fromStdString(studio_.session().undoName())
             : QString::fromStdString(r.message));
    return r.ok;
}

bool EditController::showAllLayers() {
    const auto r = openstitch::desktop_v2::showAllCalques(studio_.session());
    say(r.ok ? QStringLiteral("Tous les calques sont visibles")
             : QString::fromStdString(r.message));
    return r.ok;
}

bool EditController::reorderLayer(const QString& id, int displayIndex) {
    const auto value = parseId(id);
    const auto count = static_cast<int>(studio_.session().project().calques.size());
    if (!value || count == 0) {
        return refuse(QStringLiteral("Calque inconnu"));
    }
    const int clamped = std::clamp(displayIndex, 0, count - 1);
    const auto toIndex = static_cast<std::size_t>(count - 1 - clamped); // affiché : dessus d'abord
    const auto r = openstitch::desktop_v2::reorderCalque(studio_.session(), *value, toIndex);
    say(r.ok ? QStringLiteral("Calque déplacé : l'ordre de couture suit")
             : QString::fromStdString(r.message));
    return r.ok;
}

int EditController::selectTreeRange(const QString& anchorId, const QString& id, bool additive) {
    std::vector<std::uint64_t> shown; // objets dans l'ordre affiché par l'arbre
    for (const auto& row : tree()) {
        const auto map = row.toMap();
        if (map.value(QStringLiteral("kind")).toString() == QStringLiteral("object")) {
            shown.push_back(map.value(QStringLiteral("id")).toString().toULongLong());
        }
    }
    auto from = std::ranges::find(shown, anchorId.toULongLong());
    auto to = std::ranges::find(shown, id.toULongLong());
    if (from == shown.end() || to == shown.end()) {
        return 0;
    }
    if (to < from) {
        std::swap(from, to);
    }
    std::vector<std::uint64_t> ids;
    for (auto it = from; it <= to; ++it) {
        if (selectableObject(*it)) {
            ids.push_back(*it);
        }
    }
    (void)selectIds(ids, additive);
    say(agree(ids.size(), QStringLiteral("%1 objet sélectionné"),
              QStringLiteral("%1 objets sélectionnés")));
    return static_cast<int>(ids.size());
}

QString EditController::activeLayer() const {
    const auto& project = studio_.session().project();
    if (project.calques.empty()) {
        return {};
    }
    const auto* active = project.findCalque(project.active_calque);
    return idText((active != nullptr ? active : &project.calques.front())->id.value);
}

QVariantList EditController::layers() const {
    const PerfScope perf("get.layers");
    QVariantList list;
    const auto& project = studio_.session().project();
    // Une passe : nombre d'objets par calque (aucune recherche par calque).
    std::map<std::uint64_t, int> objects;
    for (const auto& object : project.embroidery_objects) {
        if (const auto* calque = project.calqueOfShape(object.source_vector)) {
            ++objects[calque->id.value];
        }
    }
    const auto active = activeLayer();
    const auto all = openstitch::desktop_v2::calques(project); // du fond au dessus
    for (auto it = all.rbegin(); it != all.rend(); ++it) {     // le dessus en premier, comme V1
        const auto id = idText(it->id);
        list.push_back(QVariantMap{
            {QStringLiteral("id"), id},
            {QStringLiteral("name"), QString::fromStdString(it->name)},
            {QStringLiteral("visible"), it->visible},
            {QStringLiteral("locked"), it->locked},
            {QStringLiteral("active"), id == active},
            {QStringLiteral("objects"), objects[it->id]},
            {QStringLiteral("hasImage"), project.findImageSource(ObjectId{it->id}) != nullptr}});
    }
    return list;
}

std::uint64_t EditController::treeStamp() const {
    constexpr std::uint64_t kPrime = 1099511628211ULL;
    const auto& scene = studio_.scene();
    return (studio_.session().revision() * kPrime) ^ (scene ? scene->revision + 1U : 0U);
}

QVariantMap EditController::selectedIdSet() const {
    QVariantMap ids;
    for (const auto& target : studio_.session().selection().targets()) {
        if (target.kind == TargetKind::EmbroideryObject) {
            ids.insert(idText(target.id), true);
        }
    }
    return ids;
}

QVariantList EditController::tree() const {
    // QML relit `tree` une fois par binding (des dizaines de milliers de fois sur 570 objets) :
    // la liste n'est reconstruite qu'après un `treeChanged` (QVariantList est à copie partagée).
    if (!treeCache_) {
        const PerfScope perf("get.tree");
        treeCache_ = buildTree();
    }
    return *treeCache_;
}

QVariantList EditController::buildTree() const {
    QVariantList rows;
    const auto& project = studio_.session().project();
    const auto order = project.sewingOrder();
    const auto all = openstitch::desktop_v2::calques(project);
    const auto active = activeLayer();
    // Index calculé une fois : calque et groupe de chaque objet, membres de chaque groupe dans
    // l'ordre de couture. Évite de rebalayer tout l'ordre pour chaque groupe (O(n x groupes)).
    std::vector<std::uint64_t> calqueOf(project.embroidery_objects.size(), 0);
    std::vector<std::uint64_t> groupOf(project.embroidery_objects.size(), 0);
    std::map<std::uint64_t, std::vector<std::size_t>> members;
    std::map<std::uint64_t, std::vector<std::size_t>> textMembers;
    std::vector<std::uint64_t> textOf(project.embroidery_objects.size(), 0);
    for (const auto index : order) {
        const auto& object = project.embroidery_objects[index];
        const auto* calque = project.calqueOfShape(object.source_vector);
        calqueOf[index] = calque ? calque->id.value : 0;
        const auto* shape = project.findObject(object.source_vector);
        groupOf[index] = shape && project.findGroup(shape->group) ? shape->group.value : 0;
        if (groupOf[index] != 0) {
            members[groupOf[index]].push_back(index);
        }
        if (shape && shape->text_owner && project.findText(*shape->text_owner)) {
            textOf[index] = shape->text_owner->value;
            textMembers[textOf[index]].push_back(index);
        }
    }
    const auto objectRow = [&](const document::EmbroideryObject& object, int depth) {
        // Pas de champ `selected` : voir selectedIdSet() (un clic ne reconstruit pas l'arbre).
        const auto type = stitchTypeId(object);
        return QVariantMap{
            {QStringLiteral("kind"), QStringLiteral("object")},
            {QStringLiteral("id"), idText(object.id.value)},
            {QStringLiteral("label"),
             QString::fromStdString(object.name.empty() ? "Objet " + std::to_string(object.id.value)
                                                        : object.name)},
            {QStringLiteral("depth"), depth},
            {QStringLiteral("color"), QColor(object.rgb[0], object.rgb[1], object.rgb[2])},
            {QStringLiteral("visible"), object.visible},
            {QStringLiteral("locked"), object.locked},
            {QStringLiteral("type"),
             QString::fromUtf8(type.data(), static_cast<qsizetype>(type.size()))}};
    };
    // Groupes : un en-tête par groupe direct, ses objets dessous (ordre de couture conservé).
    const auto emitScope = [&](std::uint64_t calqueId, bool implicit, int depth) {
        std::set<std::uint64_t> groupsDone;
        std::set<std::pair<std::uint64_t, std::uint64_t>> textsDone;
        const auto emitObject = [&](std::size_t index, int rowDepth) {
            const auto owner = textOf[index];
            if (owner == 0) {
                rows.push_back(objectRow(project.embroidery_objects[index], rowDepth));
                return;
            }
            if (!textsDone.emplace(groupOf[index], owner).second) {
                return;
            }
            const auto* text = project.findText(ObjectId{owner});
            const auto label = QString::fromStdString(text->text).simplified();
            rows.push_back(QVariantMap{
                {QStringLiteral("kind"), QStringLiteral("text")},
                {QStringLiteral("id"), idText(owner)},
                {QStringLiteral("label"), label},
                {QStringLiteral("depth"), rowDepth},
                {QStringLiteral("foldKey"),
                 QStringLiteral("text:%1:%2:%3").arg(owner).arg(calqueId).arg(groupOf[index])},
                {QStringLiteral("vectorId"),
                 idText(project.embroidery_objects[index].source_vector.value)}});
            for (const auto inner : textMembers[owner]) {
                if (groupOf[inner] == groupOf[index] && (implicit || calqueOf[inner] == calqueId)) {
                    rows.push_back(objectRow(project.embroidery_objects[inner], rowDepth + 1));
                }
            }
        };
        for (const auto index : order) {
            if (!implicit && calqueOf[index] != calqueId) {
                continue;
            }
            const auto groupId = groupOf[index];
            const auto* group = groupId ? project.findGroup(ObjectId{groupId}) : nullptr;
            if (!group) {
                emitObject(index, depth);
                continue;
            }
            if (!groupsDone.insert(groupId).second) {
                continue;
            }
            rows.push_back(
                QVariantMap{{QStringLiteral("kind"), QStringLiteral("group")},
                            {QStringLiteral("id"), idText(groupId)},
                            {QStringLiteral("label"), QString::fromStdString(group->name)},
                            {QStringLiteral("depth"), depth}});
            for (const auto inner : members[groupId]) {
                if (implicit || calqueOf[inner] == calqueId) {
                    emitObject(inner, depth + 1);
                }
            }
        }
    };
    if (all.empty()) {
        emitScope(0, true, 0);
        return rows;
    }
    for (auto it = all.rbegin(); it != all.rend(); ++it) {
        rows.push_back(QVariantMap{{QStringLiteral("kind"), QStringLiteral("layer")},
                                   {QStringLiteral("id"), idText(it->id)},
                                   {QStringLiteral("label"), QString::fromStdString(it->name)},
                                   {QStringLiteral("depth"), 0},
                                   {QStringLiteral("visible"), it->visible},
                                   {QStringLiteral("locked"), it->locked},
                                   {QStringLiteral("active"), idText(it->id) == active}});
        emitScope(it->id, false, 1);
    }
    return rows;
}

} // namespace openstitch::desktop_v2::studio
