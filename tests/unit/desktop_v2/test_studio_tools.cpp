// SPDX-License-Identifier: Apache-2.0
// Studio -- famille F « outils de dessin et d'édition vectorielle » : parcours réels (shell QML,
// vrai canevas, souris QTest, vrai moteur) avec annulation en une étape, Échap et persistance OSP.
// Aucun mock du moteur.
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QGuiApplication>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QShortcutEvent>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <numbers>

#include "action_controller.hpp"
#include "edit_controller.hpp"
#include "gpu_canvas.hpp"
#include "node_edit.hpp"
#include "openstitch/project_io/project_io.hpp"
#include "studio_controller.hpp"
#include "tool_controller.hpp"
#include "tool_registry.hpp"
#include "usage_controller.hpp"
#include "vector_controller.hpp"
#include "vector_space_controller.hpp"
#include "workspace_controller.hpp"

using namespace openstitch;
using namespace openstitch::desktop_v2;
using namespace openstitch::desktop_v2::studio;

namespace {

// Deux lignes de repère : elles bornent une zone de 60 x 60 mm que le canevas cadre à l'ouverture.
document::Project anchorProject() {
    document::Project project;
    project.finishing = document::SequenceFinishing::legacy();
    const double ys[] = {-30.0, 30.0};
    for (int i = 0; i < 2; ++i) {
        document::VectorObject vector;
        vector.id = ObjectId{11u + static_cast<unsigned>(i)};
        geometry::Path path;
        path.closed = false;
        const auto y = Micrometers{static_cast<std::int32_t>(ys[i] * 1000)};
        path.nodes = {{{Micrometers{-30'000}, y}}, {{Micrometers{30'000}, y}}};
        vector.paths.push_back({path, {}});
        project.vector_objects.push_back(vector);
        document::EmbroideryObject object;
        object.id = ObjectId{101u + static_cast<unsigned>(i)};
        object.source_vector = vector.id;
        object.name = "Repere";
        object.rgb = {20, 40, 200};
        object.params = document::RunningStitchParams{Micrometers{2'000}};
        project.embroidery_objects.push_back(object);
    }
    project.object_ids.reset(300);
    return project;
}

document::Project denseNodeProject(std::size_t count) {
    auto project = anchorProject();
    document::VectorObject vector;
    vector.id = ObjectId{50};
    geometry::Path path;
    path.closed = true;
    path.nodes.reserve(count);
    constexpr double radiusUm = 25'000.0;
    for (std::size_t i = 0; i < count; ++i) {
        const double angle =
            2.0 * std::numbers::pi * static_cast<double>(i) / static_cast<double>(count);
        path.nodes.push_back(
            {{Micrometers{static_cast<std::int32_t>(std::lround(radiusUm * std::cos(angle)))},
              Micrometers{static_cast<std::int32_t>(std::lround(radiusUm * std::sin(angle)))}}});
    }
    vector.paths.push_back({std::move(path), {}});
    project.vector_objects.push_back(std::move(vector));
    document::EmbroideryObject object;
    object.id = ObjectId{51};
    object.source_vector = ObjectId{50};
    object.name = "Dense vector";
    object.rgb = {20, 40, 200};
    object.params = document::RunningStitchParams{Micrometers{2'000}};
    project.embroidery_objects.push_back(std::move(object));
    project.object_ids.reset(100);
    return project;
}

struct Box {
    double x0{1e9}, y0{1e9}, x1{-1e9}, y1{-1e9};
    [[nodiscard]] double width() const { return x1 - x0; }
    [[nodiscard]] double height() const { return y1 - y0; }
};

const document::VectorObject* shapeFor(const document::Project& p, std::uint64_t embroideryId) {
    const auto* emb = p.findEmbroidery(ObjectId{embroideryId});
    return emb ? p.findObject(emb->source_vector) : nullptr;
}

Box boundsOf(const document::Project& p, std::uint64_t embroideryId) {
    Box box;
    if (const auto* shape = shapeFor(p, embroideryId)) {
        for (const auto& set : shape->paths) {
            for (const auto& n : set.outer.nodes) {
                const double x = n.pos.x.value / 1000.0;
                const double y = n.pos.y.value / 1000.0;
                box.x0 = std::min(box.x0, x);
                box.x1 = std::max(box.x1, x);
                box.y0 = std::min(box.y0, y);
                box.y1 = std::max(box.y1, y);
            }
        }
    }
    return box;
}

std::size_t nodeCount(const document::Project& p, std::uint64_t embroideryId) {
    const auto* shape = shapeFor(p, embroideryId);
    return shape && !shape->paths.empty() ? shape->paths.front().outer.nodes.size() : 0;
}

QQuickItem* deepItem(QQuickItem* root, const QString& name) {
    if (root->objectName() == name) {
        return root;
    }
    for (auto* child : root->childItems()) {
        if (auto* found = deepItem(child, name)) {
            return found;
        }
    }
    return nullptr;
}

struct Rig {
    DocumentSession session;
    StudioController controller{session};
    ActionController actions{controller};
    EditController editor{controller};
    ToolController tools{controller};
    VectorController vectors{controller};
    VectorSpaceController stage{controller};
    QQmlApplicationEngine engine;
    QStringList warnings;
    QQuickWindow* window{nullptr};
    GpuCanvas* canvas{nullptr};
};

} // namespace

class StudioToolsTest : public QObject {
    Q_OBJECT
private:
    void open(Rig& rig);
    void settle(Rig& rig);
    [[nodiscard]] std::size_t steps(Rig& rig) { return rig.session.undoNames().size(); }
    [[nodiscard]] std::size_t objects(Rig& rig) {
        return rig.session.project().embroidery_objects.size();
    }
    [[nodiscard]] QPoint at(Rig& rig, double xMm, double yModelMm) {
        const auto s = rig.canvas->camera().worldToScreen({xMm, -yModelMm});
        return rig.canvas->mapToScene(QPointF(s.x, s.y)).toPoint();
    }
    void drag(Rig& rig, QPoint from, QPoint to, Qt::KeyboardModifiers mods = {}) {
        QTest::mousePress(rig.window, Qt::LeftButton, mods, from);
        for (int step = 1; step <= 6; ++step) {
            QTest::mouseMove(rig.window, from + (to - from) * step / 6);
        }
        QTest::mouseRelease(rig.window, Qt::LeftButton, mods, to);
    }
    // Trace avec un outil de forme, renvoie l'identifiant de l'objet créé (sélectionné).
    std::uint64_t draw(Rig& rig, const char* tool, QPointF a, QPointF b,
                       Qt::KeyboardModifiers mods = {}) {
        rig.tools.setActiveTool(QString::fromLatin1(tool));
        const auto before = steps(rig);
        drag(rig, at(rig, a.x(), a.y()), at(rig, b.x(), b.y()), mods);
        if (steps(rig) != before + 1 || rig.session.selection().targets().size() != 1) {
            return 0;
        }
        return rig.session.selection().targets().front().id;
    }
    [[nodiscard]] static QString osp(const QTemporaryDir& d) { return d.filePath("tools.osp"); }

private slots:
    void initTestCase();
    void toolRailMatchesRegistry();
    void textToolPlacesTextWhereClicked();
    void basicShapesByMouse();
    void usageLogRecordsToolsAndActions();
    void polygonAndRegularShapes();
    void penBezierAndFreehand();
    void escapeCancelsGestures();
    void needleOriginIsPlacedByClickAndResetToCentre();
    void needleOriginIsTypedInMmAndFollowsUndoRedo();
    void nodeEditByMouse();
    void nodeDragFromSelectTool();
    void offscreenNodeHandlesDoNotFillQmlCanvas();
    void openStrokeIsNotClosedInTheSelection();
    void denseNodeHandlesUseDisplayLodButRemainEditable();
    void perfDenseNodeSelectionOverlay();
    void perfDenseNodeSelectionNative();
    void knifeAndBooleans();
    void knifeCutsOnlySelectedShapesTheLineCrosses();
    void knifeCutsAShapeNotYetEmbroidered();
    void lassoSelectsByFreehandContour();
    void freehandKnifeCutsAlongTheDrawnPath();
    void offsetShapesCreatesAGrownOrShrunkCopyInOneStep();
    void outlineAroundTheSelectionIsARingInOneStep();
    void snappingIsConfigurable();
};

void StudioToolsTest::initTestCase() {
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    if (qEnvironmentVariableIntValue("OPENSTITCH_NATIVE_PERF") != 1) {
        QQuickWindow::setSceneGraphBackend(QStringLiteral("software"));
    }
    qmlRegisterType<GpuCanvas>("OpenStitch.Studio", 1, 0, "GpuCanvas");
    qmlRegisterUncreatableType<StudioController>("OpenStitch.Studio", 1, 0, "StudioController",
                                                 QStringLiteral("Provided by the application"));
    qmlRegisterUncreatableType<EditController>("OpenStitch.Studio", 1, 0, "EditController",
                                               QStringLiteral("Provided by the application"));
    qmlRegisterUncreatableType<ToolController>("OpenStitch.Studio", 1, 0, "ToolController",
                                               QStringLiteral("Provided by the application"));
}

void StudioToolsTest::open(Rig& rig) {
    connect(&rig.engine, &QQmlApplicationEngine::warnings, this,
            [&rig](const QList<QQmlError>& errors) {
                for (const auto& error : errors) {
                    rig.warnings.push_back(error.toString());
                }
            });
    auto* ctx = rig.engine.rootContext();
    ctx->setContextProperty(QStringLiteral("studio"), &rig.controller);
    ctx->setContextProperty(QStringLiteral("actions"), &rig.actions);
    ctx->setContextProperty(QStringLiteral("editor"), &rig.editor);
    ctx->setContextProperty(QStringLiteral("tools"), &rig.tools);
    ctx->setContextProperty(QStringLiteral("vectors"), &rig.vectors);
    ctx->setContextProperty(QStringLiteral("vectorStage"), &rig.stage);
    rig.engine.load(QUrl(QStringLiteral("qrc:/studio/qml/Main.qml")));
    QVERIFY2(!rig.engine.rootObjects().isEmpty(), qPrintable(rig.warnings.join('\n')));
    rig.window = qobject_cast<QQuickWindow*>(rig.engine.rootObjects().front());
    QVERIFY(rig.window);
    // Les outils de dessin vivent dans l'espace Vecteurs (docs/desktop-v2/23-espaces-studio.md).
    auto* workspace = rig.window->findChild<WorkspaceController*>();
    QVERIFY(workspace);
    workspace->setCurrent(QStringLiteral("vector"));
    QTRY_VERIFY_WITH_TIMEOUT(
        rig.window->findChild<GpuCanvas*>(QStringLiteral("vectorCanvas")) != nullptr, 5'000);
    rig.canvas = rig.window->findChild<GpuCanvas*>(QStringLiteral("vectorCanvas"));
    QVERIFY(rig.canvas);
    rig.session.replaceProject(anchorProject(), true);
    settle(rig);
    // Le canevas de l'espace Vecteurs ne construit pas de points : prêt = formes publiées.
    QTRY_VERIFY_WITH_TIMEOUT(rig.canvas->vectorLayer() != nullptr && rig.canvas->width() > 0,
                             10'000);
    rig.tools.setSnapVertices(false);
}

void StudioToolsTest::settle(Rig& rig) {
    QTRY_VERIFY_WITH_TIMEOUT(!rig.controller.busy() && rig.controller.scene() &&
                                 rig.controller.scene()->revision == rig.session.revision(),
                             15'000);
}

void StudioToolsTest::toolRailMatchesRegistry() {
    Rig rig;
    open(rig);
    const auto registry = ToolRegistry::builtin();
    const auto list = rig.tools.tools();
    QVERIFY(list.size() >= 8);
    for (const auto& entry : list) {
        const auto map = entry.toMap();
        const auto id = map.value(QStringLiteral("id")).toString();
        const auto* descriptor = registry.find(id.toStdString());
        QVERIFY2(descriptor, qPrintable(id));
        QCOMPARE(map.value(QStringLiteral("shortcut")).toString().toStdString(),
                 descriptor->shortcut);
        QVERIFY2(deepItem(rig.window->contentItem(), QStringLiteral("tool_") + id), qPrintable(id));
    }
    // Un clic sur le rail active l'outil ; un second clic revient à la sélection.
    auto* rectButton = deepItem(rig.window->contentItem(), QStringLiteral("tool_draw.rectangle"));
    QVERIFY(rectButton);
    const auto centre =
        rectButton->mapToScene(QPointF(rectButton->width() / 2, rectButton->height() / 2))
            .toPoint();
    QTest::mouseClick(rig.window, Qt::LeftButton, {}, centre);
    QCOMPARE(rig.tools.activeTool(), QStringLiteral("draw.rectangle"));
    QVERIFY(rig.tools.capturesMouse());
    QTest::mouseClick(rig.window, Qt::LeftButton, {}, centre);
    QCOMPARE(rig.tools.activeTool(), QStringLiteral("select"));
    // Raccourcis lus dans le registre.
    QTest::keyClick(rig.window, Qt::Key_E);
    QCOMPARE(rig.tools.activeTool(), QStringLiteral("draw.ellipse"));
    QTest::keyClick(rig.window, Qt::Key_Y, Qt::ShiftModifier);
    QCOMPARE(rig.tools.activeTool(), QStringLiteral("draw.polygon-regular"));
    QTest::keyClick(rig.window, Qt::Key_P);
    QCOMPARE(rig.tools.activeTool(), QStringLiteral("draw.bezier"));
    QTest::keyClick(rig.window, Qt::Key_B);
    QCOMPARE(rig.tools.activeTool(), QStringLiteral("node.edit"));
    QTest::keyClick(rig.window, Qt::Key_K);
    QCOMPARE(rig.tools.activeTool(), QStringLiteral("knife"));
    rig.tools.setActiveTool(QStringLiteral("bucket"));
    QCOMPARE(rig.tools.activeTool(), QStringLiteral("bucket"));
    QVERIFY(!rig.tools.hint().isEmpty());
    QVERIFY2(rig.warnings.isEmpty(), qPrintable(rig.warnings.join('\n')));
}

// T, clic, saisie multiligne et validation sur le canevas avec une transaction unique.
void StudioToolsTest::textToolPlacesTextWhereClicked() {
    Rig rig;
    open(rig);
    const auto captureDir = qEnvironmentVariable("OPENSTITCH_TEXT_UX_ARTIFACTS");
    if (qEnvironmentVariableIntValue("OPENSTITCH_TEXT_UX_COMPACT") == 1) {
        rig.window->resize(1000, 640);
        QTRY_COMPARE(rig.window->size(), QSize(1000, 640));
    }
    const auto capture = [&](const QString& name) {
        if (!captureDir.isEmpty()) {
            QVERIFY(QDir().mkpath(captureDir));
            QVERIFY(rig.window->grabWindow().save(QDir(captureDir).filePath(name)));
        }
    };
    capture(QStringLiteral("1-vecteurs.png"));
    QElapsedTimer novice;
    novice.start();
    QVERIFY(deepItem(rig.window->contentItem(), QStringLiteral("tool_text")));
    QTest::keyClick(rig.window, Qt::Key_T);
    QCOMPARE(rig.tools.activeTool(), QStringLiteral("text"));
    QVERIFY(!rig.tools.hint().isEmpty());

    QSignalSpy spy(&rig.tools, &ToolController::textPlacementRequested);
    const auto before = steps(rig);
    QTest::mouseClick(rig.window, Qt::LeftButton, {}, at(rig, -14.0, 7.0));
    QCOMPARE(spy.count(), 1);
    const double x = spy.at(0).at(0).toDouble();
    const double y = spy.at(0).at(1).toDouble();
    QVERIFY2(std::abs(x + 14.0) < 1.0 && std::abs(y - 7.0) < 1.0,
             qPrintable(QStringLiteral("%1, %2").arg(x).arg(y)));
    QCOMPARE(steps(rig), before); // rien n'est créé avant la validation

    auto* overlay = deepItem(rig.window->contentItem(), QStringLiteral("textCanvasEditor"));
    auto* input = deepItem(rig.window->contentItem(), QStringLiteral("textCanvasInput"));
    QVERIFY(overlay && input);
    QTRY_VERIFY(overlay->isVisible());
    QTRY_VERIFY(input->hasActiveFocus());
    for (const char c : {'C', 'i', 'a', 'o'}) {
        QTest::keyClick(rig.window, c);
    }
    QTest::keyClick(rig.window, Qt::Key_Return);
    QTest::keyClick(rig.window, Qt::Key_T);
    QTRY_VERIFY(
        !overlay->property("preview").toMap().value(QStringLiteral("shapes")).toList().isEmpty());
    QCOMPARE(steps(rig), before);
    capture(QStringLiteral("2-brouillon.png"));
    QTest::keyClick(rig.window, Qt::Key_Return, Qt::ControlModifier);
    QTRY_VERIFY2(!overlay->isVisible(), qPrintable(overlay->property("error").toString()));
    QCOMPARE(steps(rig), before + 1);
    if (!captureDir.isEmpty()) {
        qInfo("Saisie et validation par QTest : 1 clic, 8 frappes, %lld ms", novice.elapsed());
    }
    // Le texte créé est sélectionné et l'outil Texte est quitté (pas de formulaire au clic
    // suivant).
    QCOMPARE(rig.tools.activeTool(), QStringLiteral("select"));
    QVERIFY(!rig.session.selection().targets().empty());
    const auto& texts = rig.session.project().text_objects;
    QCOMPARE(texts.size(), std::size_t{1});
    QCOMPARE(QString::fromStdString(texts.front().text), QStringLiteral("Ciao\nt"));
    QVERIFY(std::abs(texts.front().origin.x.value - x * 1000.0) < 2.0);
    QVERIFY(std::abs(texts.front().origin.y.value - y * 1000.0) < 2.0);
    const auto anchor = texts.front().origin;
    const auto id = texts.front().id;
    settle(rig);
    QTRY_VERIFY(rig.canvas->vectorLayer() != nullptr);
    capture(QStringLiteral("3-texte-valide.png"));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto savedFile = captureDir.isEmpty()
                               ? directory.filePath(QStringLiteral("lettrage.osp"))
                               : QDir(captureDir).filePath(QStringLiteral("lettrage.osp"));
    const auto path = std::filesystem::path(savedFile.toStdWString());
    QVERIFY(project_io::save_project(path, rig.session.project()).has_value());
    const auto reopened = project_io::load_project(path);
    QVERIFY(reopened.has_value());
    QCOMPARE(reopened->text_objects.front(), texts.front());
    const auto& shape = rig.session.project().vector_objects.back();
    const auto node = shape.paths.front().outer.nodes.front().pos;
    QTest::mouseDClick(rig.window, Qt::LeftButton, {},
                       at(rig, to_millimeters(node.x).value, to_millimeters(node.y).value));
    QTRY_VERIFY(overlay->isVisible());
    QTest::keyClick(rig.window, Qt::Key_A, Qt::ControlModifier);
    QTest::keyClick(rig.window, Qt::Key_H);
    QTest::keyClick(rig.window, Qt::Key_Escape);
    QTRY_VERIFY(!overlay->isVisible());
    QCOMPARE(steps(rig), before + 1);
    QCOMPARE(texts.front().origin, anchor);
    QTest::mouseDClick(rig.window, Qt::LeftButton, {},
                       at(rig, to_millimeters(node.x).value, to_millimeters(node.y).value));
    QTRY_VERIFY(overlay->isVisible());
    QTest::keyClick(rig.window, Qt::Key_A, Qt::ControlModifier);
    QTest::keyClick(rig.window, Qt::Key_H);
    const auto previousPreview =
        overlay->property("preview").toMap().value(QStringLiteral("shapes"));
    QTRY_VERIFY(overlay->property("preview").toMap().value(QStringLiteral("shapes")) !=
                previousPreview);
    capture(QStringLiteral("4-reedition.png"));
    QTest::keyClick(rig.window, Qt::Key_Return, Qt::ControlModifier);
    QTRY_VERIFY2(!overlay->isVisible(), qPrintable(overlay->property("error").toString()));
    QCOMPARE(steps(rig), before + 2);
    QCOMPARE(texts.front().id, id);
    QCOMPARE(texts.front().origin, anchor);
    QCOMPARE(QString::fromStdString(texts.front().text), QStringLiteral("h"));
    QTest::keyClick(rig.window, Qt::Key_Z, Qt::ControlModifier);
    QCOMPARE(QString::fromStdString(texts.front().text), QStringLiteral("Ciao\nt"));
    QVERIFY(rig.controller.selectTextBlock(QString::number(id.value)));
    QVERIFY(rig.editor.rotate(30.0));
    QVERIFY(std::abs(texts.front().rotation.radians - std::numbers::pi / 6.0) < 1e-5);
    QVERIFY(rig.editor.scale(1.25, 0, 0));
    QCOMPARE(texts.front().cap_height.value, 15000);
    QCOMPARE(steps(rig), before + 3);
    QTest::keyClick(rig.window, Qt::Key_Z, Qt::ControlModifier);
    QTest::keyClick(rig.window, Qt::Key_Z, Qt::ControlModifier);
    QCOMPARE(texts.front().origin, anchor);
    QCOMPARE(texts.front().cap_height.value, 12000);
    QVERIFY(rig.controller.selectTextBlock(QString::number(id.value)));
    QVERIFY(rig.editor.duplicate(5.0));
    QCOMPARE(texts.size(), std::size_t{2});
    const auto copiedId = texts.back().id;
    QVERIFY(copiedId != id);
    QCOMPARE(texts.back().text, texts.front().text);
    QVERIFY(rig.editor.deleteShapes());
    QCOMPARE(texts.size(), std::size_t{1});
    QCOMPARE(texts.front().id, id);
    QTest::keyClick(rig.window, Qt::Key_Z, Qt::ControlModifier);
    QCOMPARE(texts.back().id, copiedId);
    QTest::keyClick(rig.window, Qt::Key_T);
    QTest::mouseClick(rig.window, Qt::LeftButton, {}, at(rig, -23.0, 3.0));
    QTRY_VERIFY(overlay->isVisible());
    auto* fontButton = deepItem(rig.window->contentItem(), QStringLiteral("textCanvasFontButton"));
    auto* fontMenu = rig.window->findChild<QObject*>(QStringLiteral("textFontMenu"));
    QVERIFY(fontButton && fontMenu);
    QTest::mouseClick(
        rig.window, Qt::LeftButton, {},
        fontButton->mapToScene({fontButton->width() * 0.5, fontButton->height() * 0.5}).toPoint());
    QTRY_VERIFY(fontMenu->property("visible").toBool());
    QVERIFY(fontMenu->property("allFonts").toList().size() >= 2);
    capture(QStringLiteral("5-polices.png"));
    QTest::keyClick(rig.window, Qt::Key_Escape);
    QTRY_VERIFY(!fontMenu->property("visible").toBool());
    QTest::keyClick(rig.window, Qt::Key_Escape);
    QTRY_VERIFY(!overlay->isVisible());

    // Police de broderie (HP-TXT-002) choisie au clavier : aperçu puis lettres déjà numérisées.
    QTest::keyClick(rig.window, Qt::Key_T);
    QTest::mouseClick(rig.window, Qt::LeftButton, {}, at(rig, -23.0, -15.0));
    QTRY_VERIFY(overlay->isVisible());
    QTest::mouseClick(
        rig.window, Qt::LeftButton, {},
        fontButton->mapToScene({fontButton->width() * 0.5, fontButton->height() * 0.5}).toPoint());
    QTRY_VERIFY(fontMenu->property("visible").toBool());
    auto* search = fontMenu->findChild<QQuickItem*>(QStringLiteral("textFontSearch"));
    QVERIFY(search);
    QTRY_VERIFY(search->hasActiveFocus());
    for (const char c : {'s', 't', 'i', 't', 'c', 'h', ' ', 's'}) {
        QTest::keyClick(rig.window, c);
    }
    capture(QStringLiteral("6-polices-de-broderie.png"));
    QTest::keyClick(rig.window, Qt::Key_Down);
    QTest::keyClick(rig.window, Qt::Key_Return);
    QTRY_VERIFY(!fontMenu->property("visible").toBool());
    QTRY_VERIFY(overlay->property("fontPath")
                    .toString()
                    .endsWith(QStringLiteral("OpenStitchSatin.osfont")));
    QTRY_VERIFY(input->hasActiveFocus());
    for (const char c : {'B', 'r', 'o'}) {
        QTest::keyClick(rig.window, c);
    }
    QTRY_VERIFY(
        !overlay->property("preview").toMap().value(QStringLiteral("shapes")).toList().isEmpty());
    capture(QStringLiteral("7-apercu-broderie.png"));
    QTest::keyClick(rig.window, Qt::Key_Return, Qt::ControlModifier);
    QTRY_VERIFY2(!overlay->isVisible(), qPrintable(overlay->property("error").toString()));
    QCOMPARE(texts.back().font.family, std::string("OpenStitch Satin"));
    QVERIFY(std::holds_alternative<document::SatinParams>(
        rig.session.project().embroidery_objects.back().params));
    settle(rig);
    capture(QStringLiteral("8-broderie-validee.png"));
    QVERIFY2(rig.warnings.isEmpty(), qPrintable(rig.warnings.join('\n')));
}

void StudioToolsTest::basicShapesByMouse() {
    Rig rig;
    open(rig);
    const auto base = objects(rig);
    const auto baseSteps = steps(rig);

    const auto rect = draw(rig, "draw.rectangle", {-10, -6}, {10, 6});
    QVERIFY(rect != 0);
    QCOMPARE(objects(rig), base + 1);
    const auto rb = boundsOf(rig.session.project(), rect);
    QVERIFY(std::abs(rb.width() - 20.0) < 0.4);
    QVERIFY(std::abs(rb.height() - 12.0) < 0.4);
    QCOMPARE(nodeCount(rig.session.project(), rect), std::size_t{4});

    const auto ellipse = draw(rig, "draw.ellipse", {-12, 14}, {12, 24});
    QVERIFY(ellipse != 0);
    const auto eb = boundsOf(rig.session.project(), ellipse);
    QVERIFY(std::abs(eb.width() - 24.0) < 0.6);
    QVERIFY(std::abs(eb.height() - 10.0) < 0.6);
    QCOMPARE(steps(rig), baseSteps + 2);

    // Maj : carré ; une seule étape d'annulation par geste.
    const auto square = draw(rig, "draw.rectangle", {-25, -25}, {-15, -20}, Qt::ShiftModifier);
    QVERIFY(square != 0);
    const auto sb = boundsOf(rig.session.project(), square);
    QVERIFY(std::abs(sb.width() - sb.height()) < 0.4);

    // Un glisser minuscule ne crée rien.
    const auto before = steps(rig);
    rig.tools.setActiveTool(QStringLiteral("draw.rectangle"));
    drag(rig, at(rig, 20, 20), at(rig, 20, 20) + QPoint(1, 1));
    QCOMPARE(steps(rig), before);

    // Annulation : un Ctrl+Z par forme.
    QTest::keyClick(rig.window, Qt::Key_Z, Qt::ControlModifier);
    QCOMPARE(objects(rig), base + 2);
    QTest::keyClick(rig.window, Qt::Key_Z, Qt::ControlModifier);
    QTest::keyClick(rig.window, Qt::Key_Z, Qt::ControlModifier);
    QCOMPARE(objects(rig), base);
    QCOMPARE(steps(rig), baseSteps);
    QTest::keyClick(rig.window, Qt::Key_Y, Qt::ControlModifier);
    QTest::keyClick(rig.window, Qt::Key_Y, Qt::ControlModifier);
    QTest::keyClick(rig.window, Qt::Key_Y, Qt::ControlModifier);
    QCOMPARE(objects(rig), base + 3);

    // Persistance OSP.
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = std::filesystem::path(directory.path().toStdWString()) / "tools.osp";
    QVERIFY(project_io::save_project(path, rig.session.project()).has_value());
    const auto reopened = project_io::load_project(path);
    QVERIFY(reopened.has_value());
    QCOMPARE(reopened->embroidery_objects.size(), base + 3);
    QCOMPARE(nodeCount(*reopened, ellipse), nodeCount(rig.session.project(), ellipse));
    QVERIFY2(rig.warnings.isEmpty(), qPrintable(rig.warnings.join('\n')));
}

void StudioToolsTest::polygonAndRegularShapes() {
    Rig rig;
    open(rig);
    const auto baseSteps = steps(rig);

    // Polygone : clics successifs terminés par Entrée.
    rig.tools.setActiveTool(QStringLiteral("draw.polygon"));
    const QPointF pts[] = {{-20, -10}, {-5, -12}, {-2, 5}, {-18, 8}};
    for (const auto& p : pts) {
        QTest::mouseClick(rig.window, Qt::LeftButton, {}, at(rig, p.x(), p.y()));
    }
    QVERIFY(rig.tools.busy());
    QCOMPARE(steps(rig), baseSteps); // rien n'est créé avant la validation
    QVERIFY(!rig.canvas->toolOverlay().isEmpty());
    QTest::keyClick(rig.window, Qt::Key_Return);
    QCOMPARE(steps(rig), baseSteps + 1);
    QVERIFY(!rig.tools.busy());
    auto id = rig.session.selection().targets().front().id;
    QCOMPARE(nodeCount(rig.session.project(), id), std::size_t{4});

    // Double-clic : ferme le polygone sur le dernier sommet.
    const QPointF tri[] = {{5, -10}, {20, -10}};
    for (const auto& p : tri) {
        QTest::mouseClick(rig.window, Qt::LeftButton, {}, at(rig, p.x(), p.y()));
    }
    QTest::mouseDClick(rig.window, Qt::LeftButton, {}, at(rig, 12, 6));
    QCOMPARE(steps(rig), baseSteps + 2);
    id = rig.session.selection().targets().front().id;
    QCOMPARE(nodeCount(rig.session.project(), id), std::size_t{3});

    // Polygone régulier : 6 côtés, puis étoile à 5 branches.
    rig.tools.setSides(6);
    id = draw(rig, "draw.polygon-regular", {12, 18}, {20, 18});
    QVERIFY(id != 0);
    QCOMPARE(nodeCount(rig.session.project(), id), std::size_t{6});
    const auto hex = boundsOf(rig.session.project(), id);
    QVERIFY(hex.width() > 14.0 && hex.width() < 16.5);
    rig.tools.setSides(5);
    rig.tools.setStar(true);
    id = draw(rig, "draw.polygon-regular", {-12, 22}, {-12, 28});
    QVERIFY(id != 0);
    QCOMPARE(nodeCount(rig.session.project(), id), std::size_t{10});
    QCOMPARE(steps(rig), baseSteps + 4);
    rig.tools.setStar(false);

    // Un polygone à deux sommets est refusé sans rien muter.
    rig.tools.setActiveTool(QStringLiteral("draw.polygon"));
    QTest::mouseClick(rig.window, Qt::LeftButton, {}, at(rig, 0, 0));
    QTest::mouseClick(rig.window, Qt::LeftButton, {}, at(rig, 10, 0));
    QTest::keyClick(rig.window, Qt::Key_Return);
    QCOMPARE(steps(rig), baseSteps + 4);
    QVERIFY(rig.tools.message().contains(QStringLiteral("3 sommets")));
    QVERIFY(rig.tools.cancel());

    QTemporaryDir directory;
    const auto path = std::filesystem::path(directory.path().toStdWString()) / "poly.osp";
    QVERIFY(project_io::save_project(path, rig.session.project()).has_value());
    const auto reopened = project_io::load_project(path);
    QVERIFY(reopened.has_value());
    QCOMPARE(nodeCount(*reopened, id), std::size_t{10});
    QVERIFY2(rig.warnings.isEmpty(), qPrintable(rig.warnings.join('\n')));
}

void StudioToolsTest::penBezierAndFreehand() {
    Rig rig;
    open(rig);
    const auto baseSteps = steps(rig);

    rig.tools.setActiveTool(QStringLiteral("draw.bezier"));
    QTest::mouseClick(rig.window, Qt::LeftButton, {}, at(rig, -12, -8));
    drag(rig, at(rig, 12, -8), at(rig, 20, -8)); // clic-glisser : nœud lisse
    QTest::mouseClick(rig.window, Qt::LeftButton, {}, at(rig, 12, 8));
    QTest::mouseClick(rig.window, Qt::LeftButton, {}, at(rig, -12, 8));
    QVERIFY(rig.tools.busy());
    QCOMPARE(steps(rig), baseSteps);
    QTest::keyClick(rig.window, Qt::Key_Return);
    QCOMPARE(steps(rig), baseSteps + 1);
    auto id = rig.session.selection().targets().front().id;
    const auto* shape = shapeFor(rig.session.project(), id);
    QVERIFY(shape);
    const auto& nodes = shape->paths.front().outer.nodes;
    QCOMPARE(nodes.size(), std::size_t{4});
    QVERIFY(nodes[1].tan_out.has_value());  // le glisser a posé une tangente
    QVERIFY(!nodes[0].tan_out.has_value()); // les clics simples restent des coins

    // Fermeture par clic sur le premier nœud (3 nœuds).
    QTest::mouseClick(rig.window, Qt::LeftButton, {}, at(rig, -10, 16));
    QTest::mouseClick(rig.window, Qt::LeftButton, {}, at(rig, 10, 16));
    QTest::mouseClick(rig.window, Qt::LeftButton, {}, at(rig, 0, 28));
    QTest::mouseClick(rig.window, Qt::LeftButton, {}, at(rig, -10, 16));
    QCOMPARE(steps(rig), baseSteps + 2);
    QCOMPARE(nodeCount(rig.session.project(), rig.session.selection().targets().front().id),
             std::size_t{3});

    // Main levée : cercle de 10 mm de rayon.
    rig.tools.setActiveTool(QStringLiteral("draw.freeform"));
    const auto start = at(rig, 40, 0);
    QTest::mousePress(rig.window, Qt::LeftButton, {}, start);
    constexpr int kSteps = 36;
    QPoint last = start;
    for (int i = 1; i <= kSteps; ++i) {
        const double a = 6.283185307179586 * i / kSteps;
        last = at(rig, 30 + 10 * std::cos(a), 10 * std::sin(a));
        QTest::mouseMove(rig.window, last);
    }
    QTest::mouseRelease(rig.window, Qt::LeftButton, {}, last);
    QCOMPARE(steps(rig), baseSteps + 3);
    id = rig.session.selection().targets().front().id;
    const auto fb = boundsOf(rig.session.project(), id);
    QVERIFY(std::abs(fb.width() - 20.0) < 2.0);

    // Annulation en une étape chacune, puis persistance.
    QTemporaryDir directory;
    const auto path = std::filesystem::path(directory.path().toStdWString()) / "pen.osp";
    QVERIFY(project_io::save_project(path, rig.session.project()).has_value());
    const auto reopened = project_io::load_project(path);
    QVERIFY(reopened.has_value());
    QCOMPARE(nodeCount(*reopened, id), nodeCount(rig.session.project(), id));
    for (int i = 0; i < 3; ++i) {
        QTest::keyClick(rig.window, Qt::Key_Z, Qt::ControlModifier);
    }
    QCOMPARE(steps(rig), baseSteps);
    QVERIFY2(rig.warnings.isEmpty(), qPrintable(rig.warnings.join('\n')));
}

void StudioToolsTest::escapeCancelsGestures() {
    Rig rig;
    open(rig);
    const auto baseSteps = steps(rig);
    rig.tools.setActiveTool(QStringLiteral("draw.rectangle"));
    QTest::mousePress(rig.window, Qt::LeftButton, {}, at(rig, -10, -10));
    QTest::mouseMove(rig.window, at(rig, 0, 0));
    QTest::mouseMove(rig.window, at(rig, 10, 10));
    QVERIFY(rig.tools.busy());
    QVERIFY(!rig.canvas->toolOverlay().isEmpty()); // aperçu pendant le geste, sans mutation
    QVERIFY(!rig.canvas->gestureInfo().isEmpty());
    QCOMPARE(steps(rig), baseSteps);
    QTest::keyClick(rig.window, Qt::Key_Escape);
    QVERIFY(!rig.tools.busy());
    QTest::mouseRelease(rig.window, Qt::LeftButton, {}, at(rig, 10, 10));
    QCOMPARE(steps(rig), baseSteps);
    QVERIFY(rig.canvas->toolOverlay().isEmpty());

    // Plume en cours : Échap abandonne la construction.
    rig.tools.setActiveTool(QStringLiteral("draw.bezier"));
    QTest::mouseClick(rig.window, Qt::LeftButton, {}, at(rig, -5, -5));
    QTest::mouseClick(rig.window, Qt::LeftButton, {}, at(rig, 5, -5));
    QVERIFY(rig.tools.busy());
    QTest::keyClick(rig.window, Qt::Key_Escape);
    QVERIFY(!rig.tools.busy());
    QCOMPARE(steps(rig), baseSteps);

    // Retour arrière : retire le dernier sommet du polygone.
    rig.tools.setActiveTool(QStringLiteral("draw.polygon"));
    for (const QPointF p : {QPointF{-5, -5}, QPointF{5, -5}, QPointF{5, 5}, QPointF{-5, 5}}) {
        QTest::mouseClick(rig.window, Qt::LeftButton, {}, at(rig, p.x(), p.y()));
    }
    QTest::keyClick(rig.window, Qt::Key_Backspace);
    QTest::keyClick(rig.window, Qt::Key_Return);
    QCOMPARE(steps(rig), baseSteps + 1);
    QCOMPARE(nodeCount(rig.session.project(), rig.session.selection().targets().front().id),
             std::size_t{3});
    QVERIFY2(rig.warnings.isEmpty(), qPrintable(rig.warnings.join('\n')));
}

// Point zéro de l'aiguille : par défaut au centre de la broderie ; l'outil dédié le pose d'un clic
// (UNE étape d'annulation), Suppr le ramène au centre, l'annulation le restaure.
void StudioToolsTest::needleOriginIsPlacedByClickAndResetToCentre() {
    Rig rig;
    open(rig);
    const auto baseSteps = steps(rig);
    QVERIFY(!rig.tools.needleOriginCustom());
    // Par défaut le repère est affiché au centre, en discret.
    const auto before = rig.canvas->needleOrigin();
    QVERIFY(before.value(QStringLiteral("visible")).toBool());
    QVERIFY(!before.value(QStringLiteral("custom")).toBool());

    rig.tools.setActiveTool(QStringLiteral("needle.origin"));
    QVERIFY(rig.tools.capturesMouse());
    QVERIFY(!rig.tools.hint().isEmpty());
    QTest::mouseClick(rig.window, Qt::LeftButton, {}, at(rig, 12, -8));
    QVERIFY(rig.tools.needleOriginCustom());
    QCOMPARE(steps(rig), baseSteps + 1);
    const auto origin = rig.session.project().finishing.needle_origin;
    QVERIFY(origin.has_value());
    QVERIFY(std::abs(origin->x.value - 12'000) < 600);
    QVERIFY(std::abs(origin->y.value + 8'000) < 600); // `at` prend un Y modèle (vers le haut)
    QVERIFY(rig.canvas->needleOrigin().value(QStringLiteral("custom")).toBool());
    // Le point zéro n'est pas le premier point cousu.
    QVERIFY(!rig.session.project().finishing.design_start.has_value());

    QTest::keyClick(rig.window, Qt::Key_Delete);
    QVERIFY(!rig.tools.needleOriginCustom());
    QCOMPARE(steps(rig), baseSteps + 2);
    QVERIFY(rig.session.undo());
    QVERIFY(rig.tools.needleOriginCustom());
    QVERIFY2(rig.warnings.isEmpty(), qPrintable(rig.warnings.join('\n')));
}

// Saisie numérique X / Y (mm) : UNE commande annulable, valeurs lues par les champs QML ; annuler
// et rétablir mettent à jour les champs (signal) et le repère du canevas.
void StudioToolsTest::needleOriginIsTypedInMmAndFollowsUndoRedo() {
    Rig rig;
    open(rig);
    const auto baseSteps = steps(rig);
    // Sans point choisi, les champs montrent le centre de la broderie (celui de l'export).
    QVERIFY(!rig.tools.needleOriginCustom());
    const double centreX = rig.tools.needleOriginXMm();
    const double centreY = rig.tools.needleOriginYMm();
    QVERIFY(std::isfinite(centreX) && std::isfinite(centreY));

    QSignalSpy changed(&rig.tools, &ToolController::needleOriginChanged);
    QVERIFY(rig.tools.setNeedleOriginMm(-12.34, 7.5));
    QCOMPARE(steps(rig), baseSteps + 1);
    QVERIFY(rig.tools.needleOriginCustom());
    QCOMPARE(rig.tools.needleOriginXMm(), -12.3); // arrondi au dixième de mm
    QCOMPARE(rig.tools.needleOriginYMm(), 7.5);
    const auto origin = rig.session.project().finishing.needle_origin;
    QVERIFY(origin.has_value());
    QCOMPARE(origin->x.value, -12'300);
    QCOMPARE(origin->y.value, 7'500);
    QVERIFY(changed.count() >= 1);
    QVERIFY(rig.canvas->needleOrigin().value(QStringLiteral("custom")).toBool());

    // Valeur inchangée, hors limites ou non numérique : refus, aucune étape ajoutée.
    QVERIFY(!rig.tools.setNeedleOriginMm(-12.3, 7.5));
    QVERIFY(!rig.tools.setNeedleOriginMm(5000.0, 0.0));
    QVERIFY(!rig.tools.setNeedleOriginMm(std::nan(""), 0.0));
    QCOMPARE(steps(rig), baseSteps + 1);

    // Annuler : retour au centre, champs et repère suivent ; rétablir : le point revient.
    changed.clear();
    QVERIFY(rig.session.undo());
    QVERIFY(!rig.tools.needleOriginCustom());
    QCOMPARE(rig.tools.needleOriginXMm(), centreX);
    QCOMPARE(rig.tools.needleOriginYMm(), centreY);
    QVERIFY(changed.count() >= 1);
    QVERIFY(!rig.canvas->needleOrigin().value(QStringLiteral("custom")).toBool());
    changed.clear();
    QVERIFY(rig.session.redo());
    QVERIFY(rig.tools.needleOriginCustom());
    QCOMPARE(rig.tools.needleOriginXMm(), -12.3);
    QVERIFY(changed.count() >= 1);
    QVERIFY(rig.canvas->needleOrigin().value(QStringLiteral("custom")).toBool());

    // Bouton « Centre » : retour au centre en une étape.
    QVERIFY(rig.tools.resetNeedleOrigin());
    QVERIFY(!rig.tools.needleOriginCustom());
    QCOMPARE(rig.tools.needleOriginXMm(), centreX);
    QVERIFY2(rig.warnings.isEmpty(), qPrintable(rig.warnings.join('\n')));
}

// Régression : en outil Sélection, glisser un nœud de la forme sélectionnée déplace ce nœud
// (et non une forme voisine, ni ne désélectionne).
void StudioToolsTest::nodeDragFromSelectTool() {
    Rig rig;
    open(rig);
    const auto id = draw(rig, "draw.rectangle", {-12, -8}, {12, 8});
    QVERIFY(id != 0);
    rig.tools.setActiveTool(QStringLiteral("select"));
    // The interactive top layer must remain, even after removal of the old
    // white/pink vector-selection texture below it.
    const auto upperOverlay = rig.canvas->toolOverlay();
    const bool hasNodes = std::ranges::any_of(upperOverlay, [](const QVariant& value) {
        const auto kind = value.toMap().value(QStringLiteral("kind")).toString();
        return kind == QStringLiteral("point") || kind == QStringLiteral("selected");
    });
    QVERIFY(hasNodes);
    const auto before = nodeView(rig.session.project(), id);
    QVERIFY(before.has_value());
    const auto p0 = before->nodes[0].pos;
    const auto baseSteps = steps(rig);
    drag(rig, at(rig, p0.x, p0.y), at(rig, p0.x, p0.y) + QPoint(40, -30));
    QCOMPARE(steps(rig), baseSteps + 1);
    const auto after = nodeView(rig.session.project(), id);
    QVERIFY(after.has_value());
    QVERIFY(std::abs(after->nodes[0].pos.x - p0.x) > 1.0);
    QCOMPARE(static_cast<int>(rig.session.selection().targets().size()), 1);
}

void StudioToolsTest::offscreenNodeHandlesDoNotFillQmlCanvas() {
    Rig rig;
    open(rig);
    const auto id = draw(rig, "draw.rectangle", {-12, -8}, {12, 8});
    QVERIFY(id != 0);
    rig.tools.setActiveTool(QStringLiteral("select"));
    const auto countMarkers = [](const QVariantList& items) {
        int markers = 0;
        for (const auto& item : items) {
            const auto map = item.toMap();
            const auto kind = map.value(QStringLiteral("kind")).toString();
            if (kind == QStringLiteral("point") || kind == QStringLiteral("selected")) {
                markers += map.value(QStringLiteral("pts")).toList().size() / 2;
            }
        }
        return markers;
    };
    const auto visible = rig.canvas->toolOverlay();
    QVERIFY(countMarkers(visible) >= 4);
    rig.canvas->panBy(20'000.0, 20'000.0);
    const auto outside = rig.canvas->toolOverlay();
    QCOMPARE(countMarkers(outside), 0);
    // Keep the outline even when both endpoints are outside the screen: it
    // may cross the viewport in other pan/zoom configurations.
    QVERIFY(!outside.isEmpty());
    QVERIFY2(rig.warnings.isEmpty(), qPrintable(rig.warnings.join('\n')));
}

// La sélection d'un trait le refermait par une ligne entre ses deux bouts.
void StudioToolsTest::openStrokeIsNotClosedInTheSelection() {
    Rig rig;
    open(rig);
    auto project = anchorProject();
    auto& nodes = project.vector_objects.front().paths.front().outer.nodes;
    nodes.push_back({{Micrometers{30'000}, Micrometers{-10'000}}});
    rig.session.replaceProject(project, true);
    const auto kinds = [&](std::uint64_t id) {
        rig.session.selection().replace({Target{TargetKind::EmbroideryObject, id}});
        rig.tools.setActiveTool(QStringLiteral("select"));
        std::vector<ToolOverlayItem> out;
        for (const auto& item : rig.tools.overlay()) {
            if (item.kind == ToolOverlayItem::Kind::Line ||
                item.kind == ToolOverlayItem::Kind::Closed) {
                out.push_back(item);
            }
        }
        return out;
    };
    const auto stroke = kinds(101);
    QCOMPARE(stroke.size(), std::size_t{1});
    QVERIFY(stroke.front().kind == ToolOverlayItem::Kind::Line);
    QCOMPARE(stroke.front().points.size(), std::size_t{3});

    rig.session.replaceProject(denseNodeProject(12), true);
    const auto ring = kinds(51);
    QCOMPARE(ring.size(), std::size_t{1});
    QVERIFY(ring.front().kind == ToolOverlayItem::Kind::Closed);
}

void StudioToolsTest::denseNodeHandlesUseDisplayLodButRemainEditable() {
    Rig rig;
    open(rig);
    constexpr std::size_t nodeTotal = 10'000;
    rig.session.replaceProject(denseNodeProject(nodeTotal), true);
    rig.session.selection().replace({Target{TargetKind::EmbroideryObject, 51}});
    rig.tools.setActiveTool(QStringLiteral("select"));

    std::size_t sourceMarkers = 0;
    std::size_t sourceOutlinePoints = 0;
    for (const auto& item : rig.tools.overlay()) {
        if (item.kind == ToolOverlayItem::Kind::Point) {
            sourceMarkers += item.points.size();
        } else if (item.kind == ToolOverlayItem::Kind::Closed) {
            sourceOutlinePoints += item.points.size();
        }
    }
    QCOMPARE(sourceMarkers, nodeTotal);
    QCOMPARE(sourceOutlinePoints, nodeTotal + 1); // le contour fermé répète son premier point

    std::size_t displayedMarkers = 0;
    std::size_t displayedOutlinePoints = 0;
    for (const auto& value : rig.canvas->toolOverlay()) {
        const auto item = value.toMap();
        const auto kind = item.value(QStringLiteral("kind")).toString();
        if (kind == QStringLiteral("point")) {
            displayedMarkers +=
                static_cast<std::size_t>(item.value(QStringLiteral("pts")).toList().size() / 2);
        } else if (kind == QStringLiteral("closed")) {
            displayedOutlinePoints +=
                static_cast<std::size_t>(item.value(QStringLiteral("pts")).toList().size() / 2);
        }
    }
    QVERIFY(displayedMarkers > 0);
    QVERIFY(displayedMarkers <= 3'100); // budget + cellules partielles aux bords
    QVERIFY(displayedMarkers < nodeTotal / 2);
    QVERIFY(displayedOutlinePoints > 2);
    QVERIFY(displayedOutlinePoints <= 1'000);
    QVERIFY(displayedOutlinePoints < nodeTotal / 2);

    // Le LOD ne touche pas le modèle d'édition : un nœud masqué visuellement reste cliquable.
    const auto view = nodeView(rig.session.project(), 51);
    QVERIFY(view.has_value());
    QCOMPARE(view->nodes.size(), nodeTotal);
    const auto target = view->nodes[nodeTotal / 3].pos;
    QTest::mouseClick(rig.window, Qt::LeftButton, {}, at(rig, target.x, target.y));
    QCOMPARE(rig.tools.selectedNodeCount(), 1);
    const auto selectedVisible = std::ranges::any_of(rig.canvas->toolOverlay(), [](const auto& v) {
        const auto item = v.toMap();
        return item.value(QStringLiteral("kind")).toString() == QStringLiteral("selected") &&
               !item.value(QStringLiteral("pts")).toList().isEmpty();
    });
    QVERIFY(selectedVisible);
}

void StudioToolsTest::perfDenseNodeSelectionOverlay() {
    if (qEnvironmentVariableIntValue("OPENSTITCH_PERF") != 1) {
        QSKIP("mesure désactivée : définir OPENSTITCH_PERF=1");
    }
    using Clock = std::chrono::steady_clock;
    const auto percentile = [](std::vector<double> values, double p) {
        std::sort(values.begin(), values.end());
        const auto index =
            static_cast<std::size_t>(std::ceil(p * static_cast<double>(values.size())) - 1.0);
        return values[std::min(index, values.size() - 1)];
    };

    Rig rig;
    open(rig);
    constexpr std::size_t nodeTotal = 10'000;
    constexpr int warmupRuns = 10;
    constexpr int measuredRuns = 100;
    rig.session.replaceProject(denseNodeProject(nodeTotal), true);
    rig.tools.setActiveTool(QStringLiteral("select"));

    std::vector<double> samplesMs;
    samplesMs.reserve(measuredRuns);
    std::size_t displayedMarkers = 0;
    for (int run = 0; run < warmupRuns + measuredRuns; ++run) {
        rig.session.selection().clear();
        const auto start = Clock::now();
        rig.session.selection().replace({Target{TargetKind::EmbroideryObject, 51}});
        const auto overlay = rig.canvas->toolOverlay();
        const auto elapsedMs =
            std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        if (run >= warmupRuns) {
            samplesMs.push_back(elapsedMs);
        }
        if (run == warmupRuns + measuredRuns - 1) {
            for (const auto& value : overlay) {
                const auto item = value.toMap();
                if (item.value(QStringLiteral("kind")).toString() == QStringLiteral("point")) {
                    displayedMarkers += static_cast<std::size_t>(
                        item.value(QStringLiteral("pts")).toList().size() / 2);
                }
            }
        }
    }

    QVERIFY(displayedMarkers > 0);
    QVERIFY(displayedMarkers <= 3'100);
    qInfo("[perf-vector-overlay] nodes=%zu displayed=%zu runs=%d p50=%.3fms p95=%.3fms "
          "p99=%.3fms max=%.3fms",
          nodeTotal, displayedMarkers, measuredRuns, percentile(samplesMs, 0.50),
          percentile(samplesMs, 0.95), percentile(samplesMs, 0.99), percentile(samplesMs, 1.0));
}

void StudioToolsTest::perfDenseNodeSelectionNative() {
    if (qEnvironmentVariableIntValue("OPENSTITCH_NATIVE_PERF") != 1) {
        QSKIP("mesure native désactivée : définir OPENSTITCH_NATIVE_PERF=1");
    }
    using Clock = std::chrono::steady_clock;
    const auto percentile = [](std::vector<double> values, double p) {
        std::sort(values.begin(), values.end());
        const auto index =
            static_cast<std::size_t>(std::ceil(p * static_cast<double>(values.size())) - 1.0);
        return values[std::min(index, values.size() - 1)];
    };

    Rig rig;
    open(rig);
    rig.window->setFlag(Qt::WindowStaysOnTopHint, true);
    rig.window->show();
    rig.window->raise();
    rig.window->requestActivate();
    QVERIFY(QTest::qWaitForWindowExposed(rig.window, 5'000));
    constexpr std::size_t nodeTotal = 10'000;
    constexpr int warmupFrames = 20;
    constexpr int baselineFrames = 30;
    constexpr int measuredFrames = 120;
    rig.session.replaceProject(denseNodeProject(nodeTotal), true);
    settle(rig);
    rig.tools.setActiveTool(QStringLiteral("select"));
    rig.session.selection().replace({Target{TargetKind::EmbroideryObject, 51}});

    std::size_t displayedMarkers = 0;
    std::size_t displayedOutlinePoints = 0;
    for (const auto& value : rig.canvas->toolOverlay()) {
        const auto item = value.toMap();
        const auto kind = item.value(QStringLiteral("kind")).toString();
        if (kind == QStringLiteral("point")) {
            displayedMarkers +=
                static_cast<std::size_t>(item.value(QStringLiteral("pts")).toList().size() / 2);
        } else if (kind == QStringLiteral("closed")) {
            displayedOutlinePoints +=
                static_cast<std::size_t>(item.value(QStringLiteral("pts")).toList().size() / 2);
        }
    }
    rig.session.selection().replace({Target{TargetKind::EmbroideryObject, 101}});

    std::vector<double> latenciesMs;
    std::vector<double> baselineLatenciesMs;
    std::vector<double> denseLatenciesMs;
    std::vector<double> lightLatenciesMs;
    std::vector<double> intervalsMs;
    latenciesMs.reserve(measuredFrames);
    intervalsMs.reserve(measuredFrames);
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    timeout.start(60'000);
    connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    std::atomic_bool pending{false};
    Clock::time_point requestedAt{};
    Clock::time_point previous{};
    bool requestedDense = false;
    int completed = 0;

    std::function<void()> requestFrame;
    const auto swapConnection = connect(
        rig.window, &QQuickWindow::frameSwapped, &loop,
        [&] {
            if (!pending.exchange(false)) {
                return;
            }
            const auto finished = Clock::now();
            QMetaObject::invokeMethod(
                &loop,
                [&, finished] {
                    ++completed;
                    if (completed > warmupFrames && completed <= warmupFrames + baselineFrames) {
                        baselineLatenciesMs.push_back(
                            std::chrono::duration<double, std::milli>(finished - requestedAt)
                                .count());
                    } else if (completed > warmupFrames + baselineFrames) {
                        const double latency =
                            std::chrono::duration<double, std::milli>(finished - requestedAt)
                                .count();
                        latenciesMs.push_back(latency);
                        (requestedDense ? denseLatenciesMs : lightLatenciesMs).push_back(latency);
                        if (previous != Clock::time_point{}) {
                            intervalsMs.push_back(
                                std::chrono::duration<double, std::milli>(finished - previous)
                                    .count());
                        }
                    }
                    previous = finished;
                    if (completed >= warmupFrames + baselineFrames + measuredFrames) {
                        loop.quit();
                    } else {
                        QTimer::singleShot(0, &loop, requestFrame);
                    }
                },
                Qt::QueuedConnection);
        },
        Qt::DirectConnection);
    requestFrame = [&] {
        requestedAt = Clock::now();
        pending.store(true);
        if (completed >= warmupFrames + baselineFrames) {
            requestedDense = completed % 2 == 0;
            const std::uint64_t id = requestedDense ? 51 : 101;
            rig.session.selection().replace({Target{TargetKind::EmbroideryObject, id}});
        }
        rig.window->update();
    };

    QTimer::singleShot(0, &loop, requestFrame);
    loop.exec();
    disconnect(swapConnection);
    QVERIFY(!latenciesMs.empty());
    QVERIFY(!intervalsMs.empty());
    qInfo("[perf-vector-overlay-native-baseline] frames=%zu p50=%.3fms p95=%.3fms",
          baselineLatenciesMs.size(), percentile(baselineLatenciesMs, 0.50),
          percentile(baselineLatenciesMs, 0.95));
    qInfo("[perf-vector-overlay-native] backend=%s nodes=%zu displayed=%zu frames=%zu/%d "
          "outline=%zu latency-p50=%.3fms latency-p95=%.3fms interval-p50=%.3fms "
          "interval-p95=%.3fms",
          qPrintable(rig.canvas->backendName()), nodeTotal, displayedMarkers, latenciesMs.size(),
          measuredFrames, displayedOutlinePoints, percentile(latenciesMs, 0.50),
          percentile(latenciesMs, 0.95), percentile(intervalsMs, 0.50),
          percentile(intervalsMs, 0.95));
    qInfo("[perf-vector-overlay-native-split] dense-p50=%.3fms dense-p95=%.3fms "
          "light-p50=%.3fms light-p95=%.3fms",
          percentile(denseLatenciesMs, 0.50), percentile(denseLatenciesMs, 0.95),
          percentile(lightLatenciesMs, 0.50), percentile(lightLatenciesMs, 0.95));
    QCOMPARE(static_cast<int>(latenciesMs.size()), measuredFrames);
    QVERIFY(rig.window->rendererInterface()->graphicsApi() != QSGRendererInterface::Null);
    QVERIFY(rig.window->rendererInterface()->graphicsApi() != QSGRendererInterface::Software);
}

void StudioToolsTest::nodeEditByMouse() {
    Rig rig;
    open(rig);
    const auto id = draw(rig, "draw.rectangle", {-12, -8}, {12, 8});
    QVERIFY(id != 0);
    const auto baseSteps = steps(rig);
    rig.tools.setActiveTool(QStringLiteral("node.edit"));
    auto view = nodeView(rig.session.project(), id);
    QVERIFY(view.has_value());
    QCOMPARE(view->nodes.size(), std::size_t{4});
    const auto before = view->nodes[0].pos;

    // Sélection puis déplacement d'un nœud : UNE étape.
    const auto from = at(rig, before.x, before.y);
    drag(rig, from, from + QPoint(40, -30));
    QCOMPARE(steps(rig), baseSteps + 1);
    auto after = nodeView(rig.session.project(), id);
    QVERIFY(after.has_value());
    QVERIFY(std::abs(after->nodes[0].pos.x - before.x) > 1.0);
    QCOMPARE(rig.tools.selectedNodeCount(), 1);

    // Échap pendant un glissement : aucune mutation.
    const auto moved = at(rig, after->nodes[0].pos.x, after->nodes[0].pos.y);
    QTest::mousePress(rig.window, Qt::LeftButton, {}, moved);
    QTest::mouseMove(rig.window, moved + QPoint(30, 30));
    QVERIFY(rig.tools.busy());
    QTest::keyClick(rig.window, Qt::Key_Escape);
    QTest::mouseRelease(rig.window, Qt::LeftButton, {}, moved + QPoint(30, 30));
    QCOMPARE(steps(rig), baseSteps + 1);
    after = nodeView(rig.session.project(), id);
    QVERIFY(std::abs(after->nodes[0].pos.x - before.x) > 1.0);

    // Annuler ramène le nœud d'origine.
    QTest::keyClick(rig.window, Qt::Key_Z, Qt::ControlModifier);
    after = nodeView(rig.session.project(), id);
    QVERIFY(std::abs(after->nodes[0].pos.x - before.x) < 0.05);
    QCOMPARE(steps(rig), baseSteps);
    QTest::keyClick(rig.window, Qt::Key_Y, Qt::ControlModifier);

    // Insertion d'un nœud par double-clic sur un segment, puis suppression au clavier.
    const auto v2 = nodeView(rig.session.project(), id);
    const auto a = v2->nodes[1].pos;
    const auto b = v2->nodes[2].pos;
    const auto mid = at(rig, (a.x + b.x) / 2, (a.y + b.y) / 2);
    QTest::mouseDClick(rig.window, Qt::LeftButton, {}, mid);
    QCOMPARE(nodeCount(rig.session.project(), id), std::size_t{5});
    QCOMPARE(steps(rig), baseSteps + 2);
    const auto v3 = nodeView(rig.session.project(), id);
    QTest::mouseClick(rig.window, Qt::LeftButton, {},
                      at(rig, v3->nodes[2].pos.x, v3->nodes[2].pos.y));
    QCOMPARE(rig.tools.selectedNodeCount(), 1);
    QTest::keyClick(rig.window, Qt::Key_Delete);
    QCOMPARE(nodeCount(rig.session.project(), id), std::size_t{4});
    QCOMPARE(rig.session.project().embroidery_objects.size(),
             objects(rig)); // l'objet n'est pas supprimé
    QCOMPARE(steps(rig), baseSteps + 3);

    // Lisser / anguleux sur un nœud choisi.
    const auto v4 = nodeView(rig.session.project(), id);
    QTest::mouseClick(rig.window, Qt::LeftButton, {},
                      at(rig, v4->nodes[1].pos.x, v4->nodes[1].pos.y));
    QVERIFY(rig.tools.setSelectedNodeKind(true));
    const auto v5 = nodeView(rig.session.project(), id);
    QVERIFY(v5->nodes[1].smooth);
    QCOMPARE(steps(rig), baseSteps + 4);

    // Courber un segment : glisser son milieu.
    const auto s0 = v5->nodes[2].pos;
    const auto s1 = v5->nodes[3].pos;
    const auto segMid = at(rig, (s0.x + s1.x) / 2, (s0.y + s1.y) / 2);
    drag(rig, segMid, segMid + QPoint(0, 25));
    QCOMPARE(steps(rig), baseSteps + 5);
    QVERIFY(nodeView(rig.session.project(), id)->tangents.size() > v5->tangents.size());

    // Persistance OSP du contour modifié.
    QTemporaryDir directory;
    const auto path = std::filesystem::path(directory.path().toStdWString()) / "nodes.osp";
    QVERIFY(project_io::save_project(path, rig.session.project()).has_value());
    const auto reopened = project_io::load_project(path);
    QVERIFY(reopened.has_value());
    const auto* live = shapeFor(rig.session.project(), id);
    const auto* disk = shapeFor(*reopened, id);
    QVERIFY(live && disk);
    QVERIFY(live->paths.front().outer == disk->paths.front().outer);
    QVERIFY2(rig.warnings.isEmpty(), qPrintable(rig.warnings.join('\n')));
}

// « Décaler la forme » : une copie agrandie ou rétrécie, une seule étape d'annulation ; refus
// d'un décalage nul, hors bornes, d'une sélection vide ou qui ferait disparaître la forme.
void StudioToolsTest::lassoSelectsByFreehandContour() {
    Rig rig;
    open(rig);
    const auto a = draw(rig, "draw.rectangle", {-30, -10}, {-10, 10});
    const auto b = draw(rig, "draw.rectangle", {10, -10}, {30, 10});
    QVERIFY(a != 0 && b != 0);
    const auto baseSteps = steps(rig);
    QVERIFY(rig.tools.tools().toList().size() > 0);
    rig.tools.setActiveTool(QStringLiteral("select.lasso"));
    QVERIFY(rig.tools.capturesMouse());

    // Contour a main levee, en plusieurs points, autour de A seulement.
    auto lasso = [&](const std::vector<QPointF>& model, Qt::KeyboardModifiers mods = {}) {
        QTest::mousePress(rig.window, Qt::LeftButton, mods, at(rig, model[0].x(), model[0].y()));
        for (std::size_t i = 1; i < model.size(); ++i) {
            const auto from = at(rig, model[i - 1].x(), model[i - 1].y());
            const auto to = at(rig, model[i].x(), model[i].y());
            for (int step = 1; step <= 4; ++step) {
                QTest::mouseMove(rig.window, from + (to - from) * step / 4);
            }
        }
        const auto& last = model.back();
        QTest::mouseRelease(rig.window, Qt::LeftButton, mods, at(rig, last.x(), last.y()));
    };
    const std::vector<QPointF> aroundA{{-36, 16}, {0, 16}, {0, -16}, {-36, -16}, {-36, 14}};
    lasso(aroundA);
    QCOMPARE(rig.session.selection().targets().size(), std::size_t{1});
    QCOMPARE(rig.session.selection().targets().front().id, a);
    QCOMPARE(steps(rig), baseSteps); // une selection n'est pas une etape d'annulation

    // Ctrl ajoute : un second lasso autour de B complete la selection.
    const std::vector<QPointF> aroundB{{4, 16}, {36, 16}, {36, -16}, {4, -16}, {4, 14}};
    lasso(aroundB, Qt::ControlModifier);
    QCOMPARE(rig.session.selection().targets().size(), std::size_t{2});

    // Sans Ctrl, un lasso qui ne contient QUE la moitie de B ne prend rien ; avec Alt il touche B.
    const std::vector<QPointF> halfB{{18, 16}, {36, 16}, {36, -16}, {18, -16}, {18, 14}};
    lasso(halfB);
    QVERIFY(rig.session.selection().targets().empty());
    lasso(halfB, Qt::AltModifier);
    QCOMPARE(rig.session.selection().targets().size(), std::size_t{1});
    QCOMPARE(rig.session.selection().targets().front().id, b);

    // Un simple clic dans le vide vide la selection.
    rig.session.selection().replace({Target{TargetKind::EmbroideryObject, a}});
    QTest::mouseClick(rig.window, Qt::LeftButton, {}, at(rig, 0, 14));
    QVERIFY(rig.session.selection().targets().empty());
    QCOMPARE(steps(rig), baseSteps);
    QVERIFY2(rig.warnings.isEmpty(), qPrintable(rig.warnings.join('\n')));
}

void StudioToolsTest::freehandKnifeCutsAlongTheDrawnPath() {
    Rig rig;
    open(rig);
    const auto a = draw(rig, "draw.rectangle", {-15, -10}, {5, 10});
    QVERIFY(a != 0);
    const auto baseSteps = steps(rig);
    const auto baseObjects = objects(rig);
    rig.tools.setActiveTool(QStringLiteral("knife"));
    QVERIFY(!rig.tools.knifeFree()); // ligne droite par defaut
    rig.tools.setKnifeFree(true);
    QVERIFY(rig.tools.hint().contains(QStringLiteral("main levée")));

    auto stroke = [&](const std::vector<QPointF>& model) {
        QTest::mousePress(rig.window, Qt::LeftButton, {}, at(rig, model[0].x(), model[0].y()));
        for (std::size_t i = 1; i < model.size(); ++i) {
            const auto from = at(rig, model[i - 1].x(), model[i - 1].y());
            const auto to = at(rig, model[i].x(), model[i].y());
            for (int step = 1; step <= 4; ++step) {
                QTest::mouseMove(rig.window, from + (to - from) * step / 4);
            }
        }
        const auto& last = model.back();
        QTest::mouseRelease(rig.window, Qt::LeftButton, {}, at(rig, last.x(), last.y()));
    };
    const std::vector<QPointF> bent{{-8, -18}, {-4, 0}, {-8, 18}}; // trace coude, de part en part

    // Sans selection : refus, rien de mute.
    rig.session.selection().clear();
    stroke(bent);
    QCOMPARE(steps(rig), baseSteps);
    QVERIFY(rig.tools.message().contains(QStringLiteral("sélectionnez")));

    // Un trace qui s'arrete dans la forme n'est qu'une entaille : refuse.
    rig.session.selection().replace({Target{TargetKind::EmbroideryObject, a}});
    stroke({{-8, -18}, {-4, -2}});
    QCOMPARE(steps(rig), baseSteps);
    QCOMPARE(objects(rig), baseObjects);

    // Un trace qui traverse : une seule etape, plusieurs morceaux, annulable.
    rig.session.selection().replace({Target{TargetKind::EmbroideryObject, a}});
    stroke(bent);
    QCOMPARE(steps(rig), baseSteps + 1);
    QVERIFY(objects(rig) > baseObjects);
    QTest::keyClick(rig.window, Qt::Key_Z, Qt::ControlModifier);
    QCOMPARE(steps(rig), baseSteps);
    QCOMPARE(objects(rig), baseObjects);

    // Mode droit : le comportement historique est intact.
    rig.tools.setKnifeFree(false);
    rig.session.selection().replace({Target{TargetKind::EmbroideryObject, a}});
    drag(rig, at(rig, -5, -18), at(rig, -5, 18));
    QCOMPARE(steps(rig), baseSteps + 1);
    QVERIFY2(rig.warnings.isEmpty(), qPrintable(rig.warnings.join('\n')));
}

void StudioToolsTest::offsetShapesCreatesAGrownOrShrunkCopyInOneStep() {
    Rig rig;
    open(rig);
    const auto a = draw(rig, "draw.rectangle", {-10, -5}, {10, 5});
    QVERIFY(a != 0);
    QVERIFY(rig.window->findChild<QQuickItem*>(QStringLiteral("offsetOutButton")));
    QVERIFY(rig.window->findChild<QQuickItem*>(QStringLiteral("offsetInButton")));
    const auto baseSteps = steps(rig);
    const auto baseObjects = objects(rig);
    rig.session.selection().replace({Target{TargetKind::EmbroideryObject, a}});

    QVERIFY(rig.vectors.offsetShapes(2.0));
    QCOMPARE(steps(rig), baseSteps + 1);
    QCOMPARE(objects(rig), baseObjects + 1);
    const auto grown =
        boundsOf(rig.session.project(), rig.session.project().embroidery_objects.back().id.value);
    QVERIFY(std::abs((grown.x1 - grown.x0) - 24.0) < 0.3);
    QVERIFY(std::abs((grown.y1 - grown.y0) - 14.0) < 0.3);
    QVERIFY(rig.session.undo());
    QCOMPARE(steps(rig), baseSteps);
    QCOMPARE(objects(rig), baseObjects);

    rig.session.selection().replace({Target{TargetKind::EmbroideryObject, a}});
    QVERIFY(rig.vectors.offsetShapes(-2.0));
    const auto shrunk =
        boundsOf(rig.session.project(), rig.session.project().embroidery_objects.back().id.value);
    QVERIFY(std::abs((shrunk.x1 - shrunk.x0) - 16.0) < 0.3);
    QVERIFY(rig.session.undo());

    rig.session.selection().replace({Target{TargetKind::EmbroideryObject, a}});
    QVERIFY(!rig.vectors.offsetShapes(0.0));
    QVERIFY(!rig.vectors.offsetShapes(100.0));
    QVERIFY(!rig.vectors.offsetShapes(-20.0)); // la forme (10 mm de haut) disparaîtrait
    rig.session.selection().clear();
    QVERIFY(!rig.vectors.offsetShapes(1.0));
    QCOMPARE(steps(rig), baseSteps);
    QCOMPARE(objects(rig), baseObjects);
}

// « Contour autour de la sélection » : un anneau (la forme d'origine en trou) plus large de la
// largeur demandée, une seule étape d'annulation ; largeur nulle / négative / hors bornes refusée.
void StudioToolsTest::outlineAroundTheSelectionIsARingInOneStep() {
    Rig rig;
    open(rig);
    const auto a = draw(rig, "draw.rectangle", {-10, -5}, {10, 5});
    QVERIFY(a != 0);
    QVERIFY(rig.window->findChild<QQuickItem*>(QStringLiteral("outlineButton")));
    const auto baseSteps = steps(rig);
    const auto baseObjects = objects(rig);
    rig.session.selection().replace({Target{TargetKind::EmbroideryObject, a}});
    QVERIFY(rig.vectors.outlineShapes(2.0));
    QCOMPARE(steps(rig), baseSteps + 1);
    QCOMPARE(objects(rig), baseObjects + 1);
    const auto ring =
        boundsOf(rig.session.project(), rig.session.project().embroidery_objects.back().id.value);
    QVERIFY(std::abs((ring.x1 - ring.x0) - 24.0) < 0.3);
    const auto& shape = rig.session.project().vector_objects.back();
    QVERIFY(!shape.paths.empty());
    QCOMPARE(shape.paths.front().holes.size(), std::size_t{1});
    QVERIFY(rig.session.undo());
    QCOMPARE(steps(rig), baseSteps);
    QCOMPARE(objects(rig), baseObjects);

    rig.session.selection().replace({Target{TargetKind::EmbroideryObject, a}});
    QVERIFY(!rig.vectors.outlineShapes(0.0));
    QVERIFY(!rig.vectors.outlineShapes(-2.0));
    QVERIFY(!rig.vectors.outlineShapes(100.0));
    rig.session.selection().clear();
    QVERIFY(!rig.vectors.outlineShapes(2.0));
    QCOMPARE(steps(rig), baseSteps);
}

// Espace Vecteurs : une forme pas encore convertie en broderie se découpe aussi (la découpe
// exigeait un objet de broderie et refusait la forme brute).
void StudioToolsTest::knifeCutsAShapeNotYetEmbroidered() {
    Rig rig;
    open(rig);
    const auto a = draw(rig, "draw.rectangle", {-15, -10}, {5, 10});
    QVERIFY(a != 0);
    auto raw = rig.session.project();
    const auto vector = raw.findEmbroidery(ObjectId{a})->source_vector;
    raw.embroidery_objects.clear();
    rig.session.replaceProject(std::move(raw), true);
    QTRY_VERIFY(!rig.controller.busy() && rig.controller.scene());
    const auto shapes = rig.session.project().vector_objects.size();
    const auto baseSteps = steps(rig);

    rig.session.selection().replace({Target{TargetKind::VectorObject, vector.value}});
    rig.tools.setActiveTool(QStringLiteral("knife"));
    drag(rig, at(rig, -5, -18), at(rig, -5, 18));
    QCOMPARE(steps(rig), baseSteps + 1);
    QCOMPARE(rig.session.project().vector_objects.size(), shapes + 1);
    QVERIFY(rig.session.project().embroidery_objects.empty()); // aucun point créé en douce
    QVERIFY(rig.tools.message().contains(QStringLiteral("découpée")));
}

void StudioToolsTest::knifeAndBooleans() {
    Rig rig;
    open(rig);
    const auto a = draw(rig, "draw.rectangle", {-15, -10}, {5, 10});
    const auto b = draw(rig, "draw.rectangle", {-5, -10}, {15, 10});
    QVERIFY(a != 0 && b != 0);
    const auto baseSteps = steps(rig);
    const auto baseObjects = objects(rig);
    auto selectBoth = [&] {
        rig.session.selection().replace(
            {Target{TargetKind::EmbroideryObject, a}, Target{TargetKind::EmbroideryObject, b}});
    };

    struct Case {
        const char* mode;
        double width;
    };
    for (const auto& c : {Case{"union", 30.0}, Case{"intersect", 10.0}}) {
        selectBoth();
        QVERIFY2(rig.vectors.booleanOp(QString::fromLatin1(c.mode)), c.mode);
        QCOMPARE(steps(rig), baseSteps + 1);
        const auto selection = rig.session.selection().targets();
        QVERIFY(!selection.empty());
        double minX = 1e9, maxX = -1e9;
        for (const auto& t : selection) {
            const auto box = boundsOf(rig.session.project(), t.id);
            minX = std::min(minX, box.x0);
            maxX = std::max(maxX, box.x1);
        }
        QVERIFY2(std::abs((maxX - minX) - c.width) < 0.3, c.mode);
        QTest::keyClick(rig.window, Qt::Key_Z, Qt::ControlModifier); // une seule étape à défaire
        QCOMPARE(steps(rig), baseSteps);
        QCOMPARE(objects(rig), baseObjects);
    }
    for (const char* mode : {"subtract", "exclude"}) {
        selectBoth();
        QVERIFY2(rig.vectors.booleanOp(QString::fromLatin1(mode)), mode);
        QCOMPARE(steps(rig), baseSteps + 1);
        QTest::keyClick(rig.window, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(steps(rig), baseSteps);
    }
    // Refus : une seule forme sélectionnée, ou mode inconnu ; rien n'est muté.
    rig.session.selection().replace({Target{TargetKind::EmbroideryObject, a}});
    QVERIFY(!rig.vectors.booleanOp(QStringLiteral("union")));
    QVERIFY(!rig.vectors.booleanOp(QStringLiteral("inconnu")));
    QCOMPARE(steps(rig), baseSteps);

    // Fusion, simplification, lissage, séparation : une étape chacune.
    selectBoth();
    QVERIFY(rig.vectors.mergeObjects());
    QCOMPARE(steps(rig), baseSteps + 1);
    QVERIFY(rig.vectors.simplify(0.1));
    QCOMPARE(steps(rig), baseSteps + 2);
    QTest::keyClick(rig.window, Qt::Key_Z, Qt::ControlModifier);
    QTest::keyClick(rig.window, Qt::Key_Z, Qt::ControlModifier);
    QCOMPARE(steps(rig), baseSteps);
    QCOMPARE(objects(rig), baseObjects);

    // Couteau : sans sélection, refus ; avec, découpe en plusieurs objets en une étape.
    rig.session.selection().clear();
    rig.tools.setActiveTool(QStringLiteral("knife"));
    drag(rig, at(rig, 0, -18), at(rig, 0, 18));
    QCOMPARE(steps(rig), baseSteps);
    QVERIFY(rig.tools.message().contains(QStringLiteral("sélectionnez")));
    rig.session.selection().replace({Target{TargetKind::EmbroideryObject, a}});
    drag(rig, at(rig, -5, -18), at(rig, -5, 18));
    QCOMPARE(steps(rig), baseSteps + 1);
    QVERIFY(objects(rig) > baseObjects);
    QVERIFY(!rig.session.selection().targets().empty());
    QTemporaryDir directory;
    const auto path = std::filesystem::path(directory.path().toStdWString()) / "knife.osp";
    QVERIFY(project_io::save_project(path, rig.session.project()).has_value());
    const auto reopened = project_io::load_project(path);
    QVERIFY(reopened.has_value());
    QCOMPARE(reopened->embroidery_objects.size(), objects(rig));
    QTest::keyClick(rig.window, Qt::Key_Z, Qt::ControlModifier);
    QCOMPARE(steps(rig), baseSteps);
    QCOMPARE(objects(rig), baseObjects);
    QVERIFY2(rig.warnings.isEmpty(), qPrintable(rig.warnings.join('\n')));
}

// Deux formes sélectionnées, une seule traversée par le trait : elle seule est découpée (l'autre
// ne doit pas faire échouer tout le geste), en une seule étape d'annulation ; la sélection après
// la coupe redevient les morceaux produits, sans la forme intacte.
void StudioToolsTest::knifeCutsOnlySelectedShapesTheLineCrosses() {
    Rig rig;
    open(rig);
    const auto a = draw(rig, "draw.rectangle", {-15, -10}, {5, 10});
    const auto b = draw(rig, "draw.rectangle", {10, -10}, {25, 10});
    QVERIFY(a != 0 && b != 0);
    const auto baseSteps = steps(rig);
    const auto baseObjects = objects(rig);
    const auto bBefore = boundsOf(rig.session.project(), b);

    rig.session.selection().replace(
        {Target{TargetKind::EmbroideryObject, a}, Target{TargetKind::EmbroideryObject, b}});
    rig.tools.setActiveTool(QStringLiteral("knife"));
    drag(rig, at(rig, -5, -18), at(rig, -5, 18)); // ne traverse que `a`
    QCOMPARE(steps(rig), baseSteps + 1);
    QVERIFY(objects(rig) > baseObjects);

    const auto bAfter = boundsOf(rig.session.project(), b);
    QCOMPARE(bAfter.x0, bBefore.x0);
    QCOMPARE(bAfter.x1, bBefore.x1);

    // La sélection après la coupe redevient TOUS les morceaux produits (sélection multiple), pas
    // une seule pièce représentative, et jamais `b` qui n'a pas été touchée. Un seul morceau
    // garde l'identité de `a` (le premier conservé par `add_piece_commands`) ; les autres sont de
    // nouveaux objets : la sélection compte donc un de plus que les objets vraiment nouveaux.
    const auto selection = rig.session.selection().targets();
    QCOMPARE(selection.size(), (objects(rig) - baseObjects) + 1);
    QVERIFY(selection.size() >= 2); // une ligne qui traverse un rectangle le coupe en au moins 2
    bool keepsOriginal = false;
    for (const auto& t : selection) {
        QVERIFY(t.id != b);
        keepsOriginal = keepsOriginal || t.id == a;
    }
    QVERIFY(keepsOriginal);

    QTest::keyClick(rig.window, Qt::Key_Z, Qt::ControlModifier); // une seule étape à défaire
    QCOMPARE(steps(rig), baseSteps);
    QCOMPARE(objects(rig), baseObjects);
    QVERIFY2(rig.warnings.isEmpty(), qPrintable(rig.warnings.join('\n')));
}

void StudioToolsTest::snappingIsConfigurable() {
    Rig rig;
    open(rig);
    // Grille : les coins tombent sur des multiples du pas.
    rig.tools.setSnapGrid(true);
    rig.tools.setGridMm(5.0);
    const auto id = draw(rig, "draw.rectangle", {-12.4, -7.3}, {11.6, 8.8});
    QVERIFY(id != 0);
    const auto box = boundsOf(rig.session.project(), id);
    for (const double v : {box.x0, box.x1, box.y0, box.y1}) {
        QVERIFY2(std::abs(v / 5.0 - std::round(v / 5.0)) < 0.01, qPrintable(QString::number(v)));
    }
    rig.tools.setSnapGrid(false);

    // Sommets : un coin tracé près d'un sommet existant s'y accroche exactement ; rayon
    // configurable.
    rig.tools.setSnapVertices(true);
    rig.tools.setSnapRadiusPx(12);
    const auto target = boundsOf(rig.session.project(), id);
    const auto near = at(rig, target.x1, target.y1) + QPoint(4, 3);
    rig.tools.setActiveTool(QStringLiteral("draw.rectangle"));
    drag(rig, at(rig, 20, 15), near);
    const auto created = rig.session.selection().targets().front().id;
    const auto cb = boundsOf(rig.session.project(), created);
    QVERIFY(std::abs(cb.x0 - target.x1) < 0.01 || std::abs(cb.x1 - target.x1) < 0.01);
    QVERIFY(std::abs(cb.y0 - target.y1) < 0.01 || std::abs(cb.y1 - target.y1) < 0.01);
    // Désactivé : le même geste ne s'accroche plus.
    rig.tools.setSnapVertices(false);
    drag(rig, at(rig, 21, 16), near);
    const auto free = boundsOf(rig.session.project(), rig.session.selection().targets().front().id);
    QVERIFY(std::abs(free.x0 - target.x1) > 0.01 && std::abs(free.x1 - target.x1) > 0.01);
    QVERIFY2(rig.warnings.isEmpty(), qPrintable(rig.warnings.join('\n')));
}

void StudioToolsTest::usageLogRecordsToolsAndActions() {
    Rig rig;
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    UsageLogOptions options;
    options.dir = std::filesystem::path(dir.path().toStdString());
    options.version = "test";
    UsageLog log(options);
    UsageController usage(log);
    usage.observe(rig.actions, rig.tools);
    rig.tools.setActiveTool(QStringLiteral("draw.ellipse"));
    QVERIFY(!rig.actions.run(QStringLiteral("no.such.action"), {}).isEmpty());
    usage.click(QStringLiteral("gesture_satin"));
    QFile file(QString::fromStdString(log.currentFile().string()));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto text = QString::fromUtf8(file.readAll());
    QVERIFY(text.contains(QStringLiteral("\"k\":\"tool\",\"id\":\"draw.ellipse\"")));
    QVERIFY(text.contains(
        QStringLiteral("\"k\":\"action\",\"id\":\"no.such.action\",\"d\":\"refused\"")));
    QVERIFY(text.contains(QStringLiteral("\"k\":\"click\",\"id\":\"gesture_satin\"")));

    // A keyboard shortcut (application-wide filter) and a control hooked from QML.
    QShortcutEvent shortcut(QKeySequence(QStringLiteral("Ctrl+K")), 1);
    QCoreApplication::sendEvent(&usage, &shortcut);
    QQmlEngine qml;
    qml.rootContext()->setContextProperty(QStringLiteral("usage"), &usage);
    QQmlComponent probe(&qml);
    probe.setData(QByteArrayLiteral("import QtQuick\n"
                                    "Item { Component.onCompleted: { "
                                    "usage.track('control', 'probe_switch', 'on'); "
                                    "usage.track('control', 'probe_two') } }"),
                  QUrl());
    std::unique_ptr<QObject> probeItem(probe.create());
    QVERIFY2(probeItem != nullptr, qPrintable(probe.errorString()));
    QFile mid(QString::fromStdString(log.currentFile().string()));
    QVERIFY(mid.open(QIODevice::ReadOnly));
    const auto midText = QString::fromUtf8(mid.readAll());
    QVERIFY(midText.contains(QStringLiteral("\"k\":\"key\",\"id\":\"Ctrl+K\"")));
    QVERIFY(
        midText.contains(QStringLiteral("\"k\":\"control\",\"id\":\"probe_switch\",\"d\":\"on\"")));
    QVERIFY(midText.contains(QStringLiteral("\"k\":\"control\",\"id\":\"probe_two\"}")));

    // The Preferences switch: off writes the DISABLED marker and stops recording; on removes it.
    usage.setEnabled(false);
    QVERIFY(!usage.enabled());
    QVERIFY(QFile::exists(dir.filePath(QStringLiteral("DISABLED"))));
    usage.click(QStringLiteral("after_off"));
    usage.setEnabled(true);
    QVERIFY(usage.enabled());
    QVERIFY(!QFile::exists(dir.filePath(QStringLiteral("DISABLED"))));
    usage.click(QStringLiteral("after_on"));
    QFile again(QString::fromStdString(log.currentFile().string()));
    QVERIFY(again.open(QIODevice::ReadOnly));
    const auto later = QString::fromUtf8(again.readAll());
    QVERIFY(!later.contains(QStringLiteral("after_off")));
    QVERIFY(later.contains(QStringLiteral("after_on")));
}

QTEST_MAIN(StudioToolsTest)
#include "test_studio_tools.moc"
