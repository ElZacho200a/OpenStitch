// SPDX-License-Identifier: Apache-2.0
#include "action_controller.hpp"

#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>

#include "command_catalog.hpp"
#include "edit_batch.hpp"
#include "micro_satin_notice.hpp"
#include "openstitch/lettering/embroidery_font.hpp"
#include "openstitch/project_ops/embroidery_fonts.hpp"
#include "openstitch/project_ops/font_import.hpp"
#include "openstitch/project_ops/text_preview.hpp"
#include "tool_registry.hpp"

namespace openstitch::desktop_v2::studio {

namespace {
QString qs(const std::string& text) {
    return QString::fromStdString(text);
}

QString kindName(FieldKind kind) {
    switch (kind) {
    case FieldKind::Number:
        return QStringLiteral("number");
    case FieldKind::Integer:
        return QStringLiteral("integer");
    case FieldKind::Bool:
        return QStringLiteral("bool");
    case FieldKind::Text:
        return QStringLiteral("text");
    case FieldKind::Choice:
        return QStringLiteral("choice");
    case FieldKind::File:
        return QStringLiteral("file");
    }
    return QStringLiteral("text");
}

// Tracé ouvert épaissi à la largeur d'un fil : aller d'un côté, retour de l'autre.
geometry::PathSet threadRibbon(const geometry::Path& line, Micrometers width) {
    geometry::PathSet out;
    out.outer.closed = true;
    const auto& nodes = line.nodes;
    const auto side = [&](double sign) {
        std::vector<geometry::PathNode> points;
        for (std::size_t i = 0; i < nodes.size(); ++i) {
            const auto a = nodes[i > 0 ? i - 1 : 0].pos;
            const auto b = nodes[std::min(i + 1, nodes.size() - 1)].pos;
            const double dx = static_cast<double>(b.x.value) - a.x.value;
            const double dy = static_cast<double>(b.y.value) - a.y.value;
            const double k = sign * width.value / 2.0 / std::max(1.0, std::hypot(dx, dy));
            geometry::PathNode node;
            node.pos =
                nodes[i].pos + Vec2um{Micrometers{static_cast<std::int32_t>(std::lround(-dy * k))},
                                      Micrometers{static_cast<std::int32_t>(std::lround(dx * k))}};
            points.push_back(node);
        }
        return points;
    };
    out.outer.nodes = side(1.0);
    const auto back = side(-1.0);
    out.outer.nodes.insert(out.outer.nodes.end(), back.rbegin(), back.rend());
    return out;
}
} // namespace

const std::vector<StudioCommand>& studioCommands() {
    static const std::vector<StudioCommand> table = [] {
        std::vector<StudioCommand> out = {
            {"cmd.file.new", "Nouveau projet", "Fichier", "Ctrl+N", "idle"},
            {"cmd.file.open", "Ouvrir un projet…", "Fichier", "Ctrl+O", "idle"},
            {"cmd.file.save", "Enregistrer", "Fichier", "Ctrl+S", "idle"},
            {"cmd.file.save-as", "Enregistrer sous…", "Fichier", "Ctrl+Shift+S", "idle"},
            {"cmd.file.import-image", "Importer une image ou un SVG…", "Fichier", "", "idle"},
            {"cmd.file.import-machine", "Importer une broderie machine…", "Fichier", "", "idle"},
            {"cmd.file.insert-design", "Insérer un design dans ce projet…", "Fichier", "", "idle"},
            {"cmd.edit.undo", "Annuler", "Édition", "Ctrl+Z", "undo"},
            {"cmd.edit.redo", "Rétablir", "Édition", "Ctrl+Y", "redo"},
            {"cmd.edit.duplicate", "Dupliquer la sélection", "Édition", "Ctrl+D", "selection"},
            {"cmd.edit.delete", "Supprimer la sélection", "Édition", "Suppr", "selection"},
            {"cmd.edit.remove-stitches", "Retirer les points (garder la forme)", "Édition",
             "Shift+Suppr", "selection"},
            {"cmd.edit.group", "Grouper la sélection", "Édition", "Ctrl+G", "multi"},
            {"cmd.edit.ungroup", "Dissocier le groupe", "Édition", "Ctrl+Shift+G", "selection"},
            {"cmd.edit.rotate-cw", "Pivoter de 90° (horaire)", "Édition", "Ctrl+R", "selection"},
            {"cmd.edit.rotate-ccw", "Pivoter de 90° (anti-horaire)", "Édition", "Ctrl+Shift+R",
             "selection"},
            {"cmd.edit.mirror-h", "Miroir horizontal", "Édition", "Ctrl+Shift+H", "selection"},
            {"cmd.edit.mirror-v", "Miroir vertical", "Édition", "Ctrl+M", "selection"},
            {"cmd.edit.copy", "Copier", "Édition", "Ctrl+C", "selection"},
            {"cmd.edit.paste", "Coller", "Édition", "Ctrl+V", "selection"},
            {"cmd.edit.cut", "Couper", "Édition", "Ctrl+X", "selection"},
            {"cmd.edit.eyedropper", "Pipette de couleur", "Édition", "I", "selection"},
            {"cmd.select.all", "Tout sélectionner", "Sélection", "Ctrl+A", ""},
            {"cmd.select.invert", "Inverser la sélection", "Sélection", "Ctrl+I", ""},
            {"cmd.select.clear", "Effacer la sélection", "Sélection", "Échap", "selection"},
            {"cmd.arrange.forward", "Avancer d'un plan", "Ordre", "PgUp", "selection"},
            {"cmd.arrange.backward", "Reculer d'un plan", "Ordre", "PgDown", "selection"},
            {"cmd.arrange.front", "Premier plan", "Ordre", "Fin", "selection"},
            {"cmd.arrange.back", "Arrière-plan", "Ordre", "Début", "selection"},
            {"cmd.workspace.0", "Espace : Image", "Espace", "Ctrl+1", ""},
            {"cmd.workspace.1", "Espace : Segmentation", "Espace", "Ctrl+2", ""},
            {"cmd.workspace.2", "Espace : Vecteurs", "Espace", "Ctrl+3", ""},
            {"cmd.workspace.3", "Espace : Points", "Espace", "Ctrl+4", ""},
            {"cmd.view.fit", "Ajuster le motif à la fenêtre", "Vue", "F", ""},
            {"cmd.view.zoom-in", "Zoom avant", "Vue", "", ""},
            {"cmd.view.zoom-out", "Zoom arrière", "Vue", "", ""},
            {"cmd.view.zoom-selection", "Zoom sur la sélection", "Vue", "", "selection"},
            {"cmd.view.zoom-reset", "Zoom 100%", "Vue", "Ctrl+0", ""},
            {"cmd.prefs.open", "Préférences…", "Application", "Ctrl+,", ""},
            // Menu des panneaux de l'espace (DockPanel) : seul accès quand l'en-tête est compact.
            {"cmd.panels.open", "Panneaux de l'espace…", "Application", "", ""},
            {"cmd.companion.open", "Compagnon IA", "Application", "Ctrl+J", ""},
            {"cmd.companion.toggle", "Compagnon IA : activer ou couper le pont", "Application",
             "Ctrl+Shift+J", ""},
            {"cmd.help.shortcuts", "Raccourcis clavier et gestes", "Aide", "F1", ""},
            {"cmd.help.guide", "Guide de prise en main", "Aide", "", ""},
            {"cmd.help.tool", "Aide sur l'outil actif", "Aide", "Shift+F1", ""},
            {"cmd.help.about", "À propos d'OpenStitch Studio", "Aide", "", ""},
        };
        const auto registry = ToolRegistry::builtin();
        for (const auto& tool : registry.tools()) {
            out.push_back(
                {"cmd.tool." + tool.id, "Outil : " + tool.label, "Outil", tool.shortcut, ""});
        }
        return out;
    }();
    return table;
}

ActionController::ActionController(StudioController& studio, QObject* parent)
    : QObject(parent), studio_(studio) {
    token_ = studio_.session().subscribe([this](ChangeKind) { emit actionsChanged(); });
}

ActionController::~ActionController() {
    studio_.session().unsubscribe(token_);
}

const ActionDef* ActionController::find(const QString& id) const {
    const auto key = id.toStdString();
    if (const auto* special = contextAction(key)) {
        return special;
    }
    return findAction(key);
}

ActionContext ActionController::context() const {
    ActionContext ctx;
    const auto& session = studio_.session();
    double x0 = 0;
    double y0 = 0;
    double x1 = 0;
    double y1 = 0;
    bool any = false;
    const auto& scene = studio_.scene();
    for (const auto& target : session.selection().targets()) {
        if (target.kind != TargetKind::EmbroideryObject) {
            continue;
        }
        ctx.ids.push_back(target.id);
        if (!scene) {
            continue;
        }
        const auto found = scene->objectBounds.find(target.id);
        if (found == scene->objectBounds.end()) {
            continue;
        }
        const auto& b = found->second;
        x0 = any ? std::min(x0, b.x0) : b.x0;
        y0 = any ? std::min(y0, b.y0) : b.y0;
        x1 = any ? std::max(x1, b.x1) : b.x1;
        y1 = any ? std::max(y1, b.y1) : b.y1;
        any = true;
    }
    // Scene space is Y down; the catalog works in model space (Y up).
    ctx.centre = any ? PointMm{(x0 + x1) / 2.0, -(y0 + y1) / 2.0} : PointMm{0, 0};
    ctx.project = &session.project();
    return ctx;
}

QVariantList ActionController::search(const QString& query) const {
    const bool hasSelection = studio_.hasSelection();
    QVariantList list;
    const auto needle = normalizeForSearch(query.toStdString());
    for (const auto& def : actionCatalog()) {
        if (!needle.empty() &&
            normalizeForSearch(def.label + " " + def.group + " " + def.id).find(needle) ==
                std::string::npos) {
            continue;
        }
        list.push_back(
            QVariantMap{{QStringLiteral("id"), qs(def.id)},
                        {QStringLiteral("label"), qs(def.label)},
                        {QStringLiteral("group"), qs(def.group)},
                        {QStringLiteral("needsSelection"), def.needsSelection},
                        {QStringLiteral("hasFields"), !def.fields.empty()},
                        {QStringLiteral("enabled"), !def.needsSelection || hasSelection}});
    }
    return list;
}

QString ActionController::commandReason(const StudioCommand& command) const {
    if (command.needs == "idle" && studio_.busy()) {
        return QStringLiteral("opération en cours");
    }
    if (command.needs == "undo" && !studio_.canUndo()) {
        return QStringLiteral("rien à annuler");
    }
    if (command.needs == "redo" && !studio_.canRedo()) {
        return QStringLiteral("rien à rétablir");
    }
    if (command.needs == "selection" && !studio_.hasSelection()) {
        return QStringLiteral("sélection requise");
    }
    if (command.needs == "multi") {
        if (studio_.selectedObjectCount() < 2) {
            return QStringLiteral("deux objets au moins");
        }
    }
    return {};
}

QVariantList ActionController::commands() const {
    QVariantList list;
    for (const auto& command : studioCommands()) {
        const auto reason = commandReason(command);
        list.push_back(QVariantMap{{QStringLiteral("id"), qs(command.id)},
                                   {QStringLiteral("label"), qs(command.label)},
                                   {QStringLiteral("group"), qs(command.group)},
                                   {QStringLiteral("shortcut"), qs(command.shortcut)},
                                   {QStringLiteral("kind"), QStringLiteral("command")},
                                   {QStringLiteral("enabled"), reason.isEmpty()},
                                   {QStringLiteral("reason"), reason},
                                   {QStringLiteral("needsSelection"), command.needs == "selection"},
                                   {QStringLiteral("hasFields"), false}});
    }
    return list;
}

QVariantList ActionController::searchAll(const QString& query) const {
    // Un seul filtre pour tout : celui du catalogue de commandes (mots multiples, sans accents).
    std::vector<CommandEntry> entries;
    QHash<QString, QVariantMap> byId;
    const auto add = [&](QVariantMap map) {
        const auto key = map.value(QStringLiteral("id")).toString();
        entries.push_back({key.toStdString(),
                           map.value(QStringLiteral("label")).toString().toStdString(),
                           map.value(QStringLiteral("group")).toString().toStdString(),
                           map.value(QStringLiteral("shortcut")).toString().toStdString(),
                           map.value(QStringLiteral("enabled")).toBool()});
        byId.insert(key, std::move(map));
    };
    for (const auto& item : search({})) {
        auto map = item.toMap();
        map[QStringLiteral("kind")] = QStringLiteral("action");
        map[QStringLiteral("shortcut")] = QString();
        map[QStringLiteral("reason")] = map.value(QStringLiteral("enabled")).toBool()
                                            ? QString()
                                            : QStringLiteral("sélection requise");
        add(std::move(map));
    }
    for (const auto& item : commands()) {
        add(item.toMap());
    }
    QVariantList list;
    for (const auto* entry : filterCommands(entries, query.toStdString())) {
        list.push_back(byId.value(qs(entry->id)));
    }
    return list;
}

QString ActionController::runCommand(const QString& id) {
    const auto refusal = runCommandImpl(id);
    emit ran(id, refusal.isEmpty());
    return refusal;
}

QString ActionController::run(const QString& id, const QVariantMap& values) {
    const auto refusal = runImpl(id, values);
    if (id == QStringLiteral("text.save_glyph")) {
        textFonts_.reset(); // la police créée ou complétée doit paraître au prochain menu
    }
    emit ran(id, refusal.isEmpty());
    return refusal;
}

QString ActionController::runCommandImpl(const QString& id) {
    const auto& table = studioCommands();
    const auto found = std::ranges::find(table, id.toStdString(), &StudioCommand::id);
    if (found == table.end()) {
        return QStringLiteral("Commande inconnue");
    }
    if (const auto reason = commandReason(*found); !reason.isEmpty()) {
        return qs(found->label) + QStringLiteral(" : ") + reason;
    }
    emit commandRequested(id);
    return {};
}

QVariantList ActionController::fields(const QString& id) const {
    QVariantList list;
    const auto* def = find(id);
    if (!def) {
        return list;
    }
    auto values = defaultValues(*def);
    if (def->id == "text.save_glyph") {
        const auto ctx = context();
        values = saveGlyphValues(*ctx.project, ctx.ids);
    }
    if (def->id == "text.edit" || def->id == "text.glyph") { // current settings of the selection
        const auto ctx = context();
        if (def->id == "text.edit") {
            if (const auto owner = selectedTextOwner(*ctx.project, ctx.ids)) {
                values = textEditValues(*ctx.project, *owner);
            }
        } else {
            const auto target = glyphTargetOf(*ctx.project, ctx.ids);
            if (target.ok) {
                values = glyphEditValues(*ctx.project, target);
            }
        }
    }
    for (const auto& field : def->fields) {
        if (field.internal) {
            continue;
        }
        QVariantList choices;
        for (const auto& choice : field.choices) {
            choices.push_back(QVariantMap{{QStringLiteral("value"), qs(choice.value)},
                                          {QStringLiteral("label"), qs(choice.label)}});
        }
        const auto found = values.find(field.key);
        list.push_back(QVariantMap{
            {QStringLiteral("key"), qs(field.key)},
            {QStringLiteral("label"), qs(field.label)},
            {QStringLiteral("kind"), kindName(field.kind)},
            {QStringLiteral("min"), field.min},
            {QStringLiteral("max"), field.max},
            {QStringLiteral("value"), qs(found != values.end() ? found->second : field.def)},
            {QStringLiteral("unit"), qs(field.unit)},
            {QStringLiteral("choices"), choices},
            {QStringLiteral("required"), field.required}});
    }
    return list;
}

QVariantMap ActionController::importTextFont(const QUrl& url) {
    const auto file = url.toLocalFile();
    if (!file.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive)) {
        return {{QStringLiteral("path"), file}};
    }
    const auto report = project_ops::import_inkstitch_font(
        {.source = std::filesystem::path(file.toStdWString()), .output = {}, .replace = false});
    if (!report) {
        return {{QStringLiteral("error"), qs(report.error().message)}};
    }
    textFonts_.reset(); // la police convertie doit paraître au prochain menu
    QStringList notes;
    notes.append(tr("Police « %1 » : %2 lettres prêtes, de %3 à %4 mm.")
                     .arg(qs(report->name))
                     .arg(report->glyphs)
                     .arg(std::lround(to_millimeters(report->min_cap_height).value))
                     .arg(std::lround(to_millimeters(report->max_cap_height).value)));
    for (const auto& note : report->notes) {
        notes.append(qs(note));
    }
    return {{QStringLiteral("path"), QString::fromStdWString(report->font.wstring())},
            {QStringLiteral("notes"), notes.join(QLatin1Char(' '))}};
}

QVariantList ActionController::textFonts() const {
    if (textFonts_) {
        return *textFonts_;
    }
    QVariantList fonts;
    QSet<QString> seen;
    const auto filename = textDraft().value(QStringLiteral("font_file")).toString();
    const auto append = [&](const QString& path, bool bundled) {
        const auto faces = lettering::inspect_font_file(std::filesystem::path(path.toStdWString()));
        for (const auto& face : faces) {
            const auto family = qs(face.family);
            const auto style = qs(face.style);
            const bool stitched = path.endsWith(QStringLiteral(".osfont"), Qt::CaseInsensitive);
            const auto name = stitched ? family : family + QLatin1Char(' ') + style;
            if (seen.contains(name.toCaseFolded())) {
                continue;
            }
            seen.insert(name.toCaseFolded());
            QString detail;
            if (const auto info = stitched ? lettering::read_embroidery_font_header(
                                                 std::filesystem::path(path.toStdWString()))
                                           : Result<lettering::EmbroideryFont>{}) {
                detail = tr("Lettres déjà numérisées");
                if (info->min_cap_height.value > 0 && info->max_cap_height.value > 0) {
                    detail = tr("Lettres déjà numérisées, de %1 à %2 mm")
                                 .arg(to_millimeters(info->min_cap_height).value)
                                 .arg(to_millimeters(info->max_cap_height).value);
                }
            }
            fonts.append(QVariantMap{
                {QStringLiteral("stitched"), stitched},
                {QStringLiteral("detail"), detail},
                {QStringLiteral("key"), path + QLatin1Char(':') + QString::number(face.face_index)},
                {QStringLiteral("path"), path},
                {QStringLiteral("face"), face.face_index},
                {QStringLiteral("family"), family},
                {QStringLiteral("style"), style},
                {QStringLiteral("name"), name.trimmed()},
                {QStringLiteral("bundled"), bundled}});
        }
    };
    if (!filename.isEmpty()) {
        append(filename, true);
        const auto dir = QFileInfo(filename).dir();
        append(dir.filePath(QStringLiteral("Vera.ttf")), true);
        for (const auto& name : dir.entryList({QStringLiteral("*.osfont")}, QDir::Files)) {
            append(dir.filePath(name), true);
        }
    }
    if (const auto user = project_ops::user_fonts_dir(); !user.empty()) {
        const QDir dir(QString::fromStdWString(user.wstring()));
        for (const auto& name : dir.entryList({QStringLiteral("*.osfont")}, QDir::Files)) {
            append(dir.filePath(name), false);
        }
    }
    int files = 0;
    for (const auto& dir : QStandardPaths::standardLocations(QStandardPaths::FontsLocation)) {
        QDirIterator entries(dir,
                             {QStringLiteral("*.ttf"), QStringLiteral("*.otf"),
                              QStringLiteral("*.ttc"), QStringLiteral("*.otc")},
                             QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
        while (files < 4000 && entries.hasNext()) {
            append(entries.next(), false);
            ++files;
        }
    }
    textFonts_ = std::move(fonts);
    return *textFonts_;
}

QString ActionController::selectedTextVector() const {
    const auto& project = studio_.session().project();
    const auto owner = selectedTextOwner(project, context().ids);
    if (!owner) {
        return {};
    }
    for (const auto& shape : project.vector_objects) {
        if (shape.text_owner && shape.text_owner->value == *owner) {
            return QString::number(shape.id.value);
        }
    }
    return {};
}

bool ActionController::selectionHasLetters() const {
    const auto& project = studio_.session().project();
    const auto ids = context().ids;
    return std::any_of(ids.begin(), ids.end(), [&](std::uint64_t id) {
        const auto* object = project.findEmbroidery(ObjectId{id});
        const auto* shape =
            object ? project.findObject(object->source_vector) : project.findObject(ObjectId{id});
        return shape != nullptr && shape->text_owner.has_value();
    });
}

QVariantMap ActionController::textDraft(const QString& vectorId) const {
    const auto& session = studio_.session();
    const auto& project = session.project();
    const auto* shape = project.findObject(ObjectId{vectorId.toULongLong()});
    const auto* text = shape && shape->text_owner ? project.findText(*shape->text_owner) : nullptr;
    if (!vectorId.isEmpty() && (!text || project.shapeEditLocked(shape->id))) {
        return {};
    }
    QVariantMap draft{{QStringLiteral("revision"), QString::number(session.revision())}};
    if (text) {
        for (const auto& [key, value] : textEditValues(project, text->id.value)) {
            draft.insert(qs(key), qs(value));
        }
        // Un texte suivant un chemin libre ou justifié peut être réédité sans perdre son tracé.
        if (text->base.kind == document::TextBaseKind::Path) {
            draft.insert(QStringLiteral("base"), QStringLiteral("path"));
        }
        if (text->align == document::TextAlign::Justify) {
            draft.insert(QStringLiteral("align"), QStringLiteral("justify"));
        }
        draft.insert(QStringLiteral("id"), QString::number(text->id.value));
        draft.insert(QStringLiteral("font_file"), qs(text->font.file));
        draft.insert(QStringLiteral("font_family"), qs(text->font.family));
        draft.insert(QStringLiteral("rgb"),
                     QColor(text->rgb[0], text->rgb[1], text->rgb[2]).name());
        return draft;
    }
    const auto values = defaultValues(*find(QStringLiteral("text.add")));
    // Le binaire installé dispose de sa police, même hors du dépôt.
    const auto bundled =
        QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("fonts/VeraBd.ttf"));
    draft.insert(QStringLiteral("font_file"),
                 QFileInfo(bundled).isFile() ? bundled : qs(values.at("font_file")));
    draft.insert(QStringLiteral("font_family"), tr("Vera Sans Gras"));
    draft.insert(QStringLiteral("cap_height_mm"), QStringLiteral("12"));
    draft.insert(QStringLiteral("rgb"), QStringLiteral("#b85d81"));
    return draft;
}

QVariantMap ActionController::previewTextDraft(const QString& id,
                                               const QVariantMap& changes) const {
    const auto& project = studio_.session().project();
    const auto updates =
        QJsonDocument(QJsonObject::fromVariantMap(changes)).toJson(QJsonDocument::Compact);
    const auto preview = project_ops::preview_text(
        project, id.isEmpty() ? std::nullopt : std::optional{ObjectId{id.toULongLong()}},
        std::string_view(updates.constData(), static_cast<std::size_t>(updates.size())));
    if (!preview) {
        return {{QStringLiteral("error"), qs(preview.error().message)}};
    }
    const auto point = [](Vec2um position) {
        return QVariantMap{{QStringLiteral("x"), to_millimeters(position.x).value},
                           {QStringLiteral("y"), to_millimeters(position.y).value}};
    };
    QVariantList shapes;
    std::optional<Vec2um> minimum;
    Vec2um maximum{};
    bool outside = false;
    for (const auto& glyph : preview->layout.glyphs) {
        // Police de broderie : un tracé ouvert est un passage caché s'il accompagne une surface
        // (rien à montrer), sinon c'est la lettre elle-même, dessinée à l'épaisseur d'un fil.
        const bool filled =
            std::ranges::any_of(glyph.shapes, [](const auto& shape) { return shape.outer.closed; });
        for (const auto& original : glyph.shapes) {
            if (!original.outer.closed && filled) {
                continue;
            }
            const auto shape =
                original.outer.closed ? original : threadRibbon(original.outer, Micrometers{400});
            QVariantList loops;
            const auto append = [&](const geometry::Path& path) {
                QVariantList points;
                for (const auto& node : path.nodes) {
                    outside = outside || !project.canvas.contains_usable(node.pos);
                    if (!minimum) {
                        minimum = maximum = node.pos;
                    } else {
                        minimum->x = std::min(minimum->x, node.pos.x);
                        minimum->y = std::min(minimum->y, node.pos.y);
                        maximum.x = std::max(maximum.x, node.pos.x);
                        maximum.y = std::max(maximum.y, node.pos.y);
                    }
                    points.append(point(node.pos));
                }
                loops.append(QVariant::fromValue(points));
            };
            append(shape.outer);
            for (const auto& hole : shape.holes) {
                append(hole);
            }
            shapes.append(QVariant::fromValue(loops));
        }
    }
    QStringList warnings;
    for (const auto& warning : preview->layout.warnings) {
        warnings.append(qs(warning.message));
    }
    if (outside) {
        warnings.append(tr("Le texte dépasse de la zone brodable du cadre."));
    }
    QVariantList bounds;
    if (minimum) {
        bounds = {point(*minimum), point(maximum)};
    }
    return {{QStringLiteral("anchor"), point(preview->origin)},
            {QStringLiteral("bounds"), bounds},
            {QStringLiteral("fontFamily"), qs(preview->font_family)},
            {QStringLiteral("widthMm"), to_millimeters(preview->layout.width).value},
            {QStringLiteral("heightMm"), to_millimeters(preview->layout.height).value},
            {QStringLiteral("shapes"), shapes},
            {QStringLiteral("warning"), warnings.join(QLatin1Char(' '))}};
}

QString ActionController::commitTextDraft(const QString& id, const QString& revision,
                                          const QVariantMap& changes) {
    auto& session = studio_.session();
    if (revision != QString::number(session.revision())) {
        return tr("Le projet a changé. Fermez la saisie et ouvrez de nouveau le texte.");
    }
    if (changes.value(QStringLiteral("text")).toString().trimmed().isEmpty()) {
        return tr("Saisissez au moins un caractère.");
    }
    const bool adding = id.isEmpty();
    const auto& project = session.project();
    const ObjectId textId{id.toULongLong()};
    if (!adding && std::ranges::any_of(project.vector_objects, [&](const auto& shape) {
            return shape.text_owner == textId && project.shapeEditLocked(shape.id);
        })) {
        return tr("Déverrouillez les lettres et leur calque pour modifier ce texte.");
    }
    const auto* activeLayer = project.findCalque(project.active_calque);
    if (adding && activeLayer && activeLayer->locked) {
        return tr("Choisissez un calque déverrouillé pour ajouter du texte.");
    }
    QJsonObject op = QJsonObject::fromVariantMap(changes);
    op.insert(QStringLiteral("op"),
              adding ? QStringLiteral("add_text") : QStringLiteral("set_text"));
    if (!adding) {
        op.insert(QStringLiteral("text_object"), QJsonValue(id.toLongLong()));
    }
    const auto batch =
        QJsonDocument(QJsonObject{{QStringLiteral("schema"), QStringLiteral("openstitch.batch/1")},
                                  {QStringLiteral("operations"), QJsonArray{op}}})
            .toJson(QJsonDocument::Compact);
    const auto result =
        session.applyBatch(batch.toStdString(), adding ? "Créer un texte" : "Modifier le texte");
    if (!result.committed) {
        const auto& outcomes = result.report.outcomes;
        return outcomes.empty() ? tr("Impossible de produire ce texte.")
                                : qs(outcomes.back().message);
    }
    const auto created = createdObjectIds(result.report);
    ObjectId owner{id.toULongLong()};
    if (adding && !created.empty()) {
        const auto* letter = session.project().findObject(ObjectId{created.front()});
        owner = letter && letter->text_owner ? *letter->text_owner : ObjectId{created.front()};
    }
    if (!studio_.selectTextBlock(QString::number(owner.value))) {
        session.selection().clear();
    }
    emit ran(adding ? QStringLiteral("text.add") : QStringLiteral("text.edit"), true);
    return {};
}

QString ActionController::finish(const ActionDef& def, bool ok, const QString& message) {
    ok_ = ok;
    message_ = qs(def.label) + (ok ? QStringLiteral(" : fait.") : QStringLiteral(" : ") + message);
    message_.remove(QStringLiteral("…"));
    emit resultChanged();
    return ok ? QString() : message;
}

QString ActionController::runImpl(const QString& id, const QVariantMap& values) {
    const auto* def = find(id);
    if (!def) {
        return QStringLiteral("Action inconnue");
    }
    Values typed;
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        typed[it.key().toStdString()] = it.value().toString().toStdString();
    }
    auto& session = studio_.session();
    const auto ctx = context();
    std::string error;
    if (def->run) { // ICommand-backed action
        if (!validateAction(*def, typed, ctx, error)) {
            return finish(*def, false, qs(error));
        }
        const auto result = def->run(session, typed, ctx);
        return finish(*def, result.ok, qs(result.message));
    }
    const auto batch = buildAction(*def, typed, ctx, error);
    if (batch.empty()) {
        return finish(*def, false, qs(error));
    }
    const auto result = session.applyBatch(batch, def->label);
    if (!result.committed) {
        const auto& outcomes = result.report.outcomes;
        return finish(*def, false,
                      outcomes.empty() ? QStringLiteral("opération invalide")
                                       : qs(outcomes.back().message));
    }
    if (def->id == "text.remove") {
        session.selection().clear(); // removed letters can no longer be selected
    } else {
        std::vector<Target> created;
        for (const auto newId : createdObjectIds(result.report)) {
            if (session.project().findText(ObjectId{newId}) != nullptr) {
                for (const auto& emb : session.project().embroidery_objects) {
                    const auto* vec = session.project().findObject(emb.source_vector);
                    if (vec && vec->text_owner && vec->text_owner->value == newId) {
                        created.push_back({TargetKind::EmbroideryObject, emb.id.value});
                    }
                }
            } else {
                created.push_back({TargetKind::EmbroideryObject, newId});
            }
        }
        if (!created.empty()) {
            session.selection().replace(std::move(created));
        }
    }
    if (const int micro = microSatinCount(result.report); micro > 0) {
        emit notice(microSatinNotice(micro));
    }
    return finish(*def, true, {});
}

} // namespace openstitch::desktop_v2::studio
