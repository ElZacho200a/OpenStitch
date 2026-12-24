// SPDX-License-Identifier: Apache-2.0
// Studio -- famille I : gestes de numerisation au canevas (points, fondu, satin, guides),
// compensation de tirage et applique. Vrai shell QML, VRAI canevas (QTest::mouse*), vrai moteur.
// Chaque geste : une etape d'annulation, Echap sans mutation, retour octet pour octet (DST) apres
// annulation.
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlError>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest/QtTest>
#include <filesystem>

#include "action_controller.hpp"
#include "analysis_controller.hpp"
#include "applique_controller.hpp"
#include "digitize_gestures.hpp"
#include "edit_controller.hpp"
#include "fade_controller.hpp"
#include "file_controller.hpp"
#include "gpu_canvas.hpp"
#include "inspector_controller.hpp"
#include "inspector_model.hpp"
#include "openstitch/formats/dst.hpp"
#include "openstitch/project_ops/factory.hpp"
#include "openstitch/stitch_generation/overrides.hpp"
#include "point_edit_controller.hpp"
#include "pull_controller.hpp"
#include "satin_column.hpp"
#include "satin_controller.hpp"
#include "shape_batch.hpp"
#include "studio_controller.hpp"
#include "thread_controller.hpp"
#include "view_controller.hpp"

using namespace openstitch;
using namespace openstitch::desktop_v2;
using namespace openstitch::desktop_v2::studio;

namespace {

struct Rig {
    DocumentSession session;
    StudioController studio{session};
    ActionController actions{studio};
    EditController editor{studio};
    QTemporaryDir dir;
    std::filesystem::path cfg{dir.path().toStdWString()};
    FileController files{studio, &actions, dir.path()};
    InspectorController inspector{studio};
    ViewController view{studio, cfg};
    ThreadController threads{studio, cfg};
    AnalysisController analysis{studio, view, cfg};
    SatinController satin{studio};
    FadeController fade{studio};
    PointEditController points{studio};
    DigitizeGestures digitizer{studio, points, fade, satin};
    PullController pull{studio, &inspector};
    AppliqueController applique{studio, inspector};
    QQmlApplicationEngine engine;
    QStringList warnings;
    QQuickWindow* window{nullptr};
    GpuCanvas* canvas{nullptr};
    std::uint64_t id{0};
    [[nodiscard]] std::size_t steps() const { return session.undoNames().size(); }
};

std::vector<std::uint8_t> dstBytes(const DocumentSession& session) {
    auto sequence = stitch_generation::effective_sequence(session.project());
    if (!sequence) {
        return {};
    }
    auto bytes = formats::encode_dst(*sequence);
    return bytes ? *bytes : std::vector<std::uint8_t>{};
}

stitch::StitchSequence sequenceOf(const DocumentSession& session) {
    auto sequence = stitch_generation::effective_sequence(session.project());
    return sequence ? *sequence : stitch::StitchSequence{};
}

QQuickItem* findVisual(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) {
        return item;
    }
    for (auto* child : item->childItems()) {
        if (auto* found = findVisual(child, name)) {
            return found;
        }
    }
    return nullptr;
}
} // namespace

class StudioDigitize2Test : public QObject {
    Q_OBJECT
private:
    void open(Rig& rig, bool rect = true);
    [[nodiscard]] QPoint at(Rig& rig, double xMm, double yModelMm) {
        const auto s = rig.canvas->camera().worldToScreen({xMm, -yModelMm});
        return rig.canvas->mapToScene(QPointF(s.x, s.y)).toPoint();
    }
    void drag(Rig& rig, QPoint from, QPoint to, Qt::KeyboardModifiers mods = {},
              bool release = true) {
        QTest::mousePress(rig.window, Qt::LeftButton, mods, from);
        for (int step = 1; step <= 6; ++step) {
            QTest::mouseMove(rig.window, from + (to - from) * step / 6);
        }
        if (release) {
            QTest::mouseRelease(rig.window, Qt::LeftButton, mods, to);
        }
    }
    [[nodiscard]] int movablePoint(Rig& rig) {
        const auto all = rig.points.pointsIn(-1000, -1000, 1000, 1000, 0);
        // un point cousu isole : les voisins ne doivent pas etre a moins de 12 px
        for (const auto& v : all) {
            const auto m = v.toMap();
            if (!m.value("movable").toBool()) {
                continue;
            }
            const double x = m.value("x").toDouble();
            const double y = m.value("y").toDouble();
            const double tol = 9.0 / rig.canvas->camera().scale();
            if (rig.points.pointAt(x, y, tol) == m.value("index").toInt() && std::abs(x) < 12 &&
                std::abs(y) < 6) {
                return m.value("index").toInt();
            }
        }
        return -1;
    }

    // Colonne à trois barreaux (rail A : y = 0, 1, 0 ; rail B : 4 mm plus haut), outil Satin actif.
    void openColumn(Rig& rig, double height = 4.0) {
        open(rig, false);
        const auto rung = [height](double x, double y) {
            return QVariantMap{{"ax", x}, {"ay", y}, {"bx", x}, {"by", y + height}};
        };
        const auto id = rig.satin.createFromRungs({rung(-10, 0), rung(0, 1), rung(10, 0)});
        QVERIFY(!id.isEmpty());
        rig.id = id.toULongLong();
        settle(rig);
        QTRY_VERIFY(rig.satin.isSatin());
        rig.digitizer.setMode(QStringLiteral("satin"));
    }
    // Bande de 40 x 6 mm en satin automatique, avec les barreaux verticaux demandés.
    void openBand(Rig& rig, const std::vector<double>& bars) {
        open(rig, false);
        QVERIFY(rig.session.applyBatch(batchAddRect({0, 0}, 40, 6), "Bande").committed);
        rig.id = rig.session.project().embroidery_objects.front().id.value;
        rig.studio.selectObject(QString::number(rig.id));
        QCOMPARE(rig.actions.run(QStringLiteral("satin.auto"),
                                 {{"spacing_mm", "0.4"}, {"strategy", "parallel_sweep"}}),
                 QString());
        QTRY_VERIFY(rig.satin.isAutoSatin());
        for (const double x : bars) {
            QVERIFY(rig.satin.addDirectionalBar(x, -3, x, 3));
        }
        settle(rig);
        if (!bars.empty()) {
            rig.digitizer.setMode(QStringLiteral("bars"));
        }
    }
    void settle(Rig& rig) {
        QTRY_VERIFY_WITH_TIMEOUT(!rig.studio.busy() && rig.studio.scene() &&
                                     rig.studio.scene()->revision == rig.session.revision(),
                                 15'000);
        rig.canvas->fitDesign();
        rig.canvas->forceActiveFocus();
    }
    [[nodiscard]] QVariantMap bar(Rig& rig, int index) {
        return rig.satin.directionalBars().at(index).toMap();
    }
    [[nodiscard]] static double coord(const QVariantMap& bar, const char* end, const char* axis) {
        return bar.value(QString::fromLatin1(end))
            .toMap()
            .value(QString::fromLatin1(axis))
            .toDouble();
    }

private slots:
    void initTestCase();
    void pointGesturesByMouse();
    void fadeHandlesByMouse();
    void fadeThreadStopsByMouse();
    void satinHandlesAndRungsByMouse();
    void guideStrokeByMouse();
    void fillGuideEditingByMouse();
    void directionalBarsByMouse();
    void guidedSatinStartsFromPanelAndTracesOnCanvas();
    void pullAndCalibration();
    void appliqueConvertAndCut();
    void overlayIsGroupedAndNonMutating();
    // Audit de l'édition des satins (docs/desktop-v2/42-audit-edition-satin.md).
    void satinAuditMessagesAreVisible();
    void satinAuditShiftClickRemovesTheRung();
    void satinAuditRailNodeCarriesItsRungs();
    void satinAuditRungEndStaysOnItsRail();
    void satinAuditInsertedRungLandsOnTheRails();
    void satinAuditRungsInAnyDirection();
    void satinAuditRungsInAnyOrder();
    void satinAuditBackspaceRemovesLastPendingRung();
    void satinAuditLockedColumnRefusesEdits();
    void satinAuditLockedBarsRefuseEdits();
    void satinAuditFirstBarOnFillIsOneStep();
    void satinAuditRefusedBarKeepsTheFill();
    void satinAuditBarBodyDragKeepsItsAngle();
    void satinAuditDeleteRemovesHoveredBar();
    void satinAuditBarDragShowsItsAngle();
    void satinAuditLastBarRemovedLeavesNoEmptyMethod();
    void satinAuditSameRailPositionAddsNoStep();
    void satinAuditAltClickPicksTheNearestRail();
    void satinAuditPanelShowsTheNodePosition();
    void satinAuditBarsHaveTheirOptions();
    void satinAuditPanelRungButtonsWork();
    void satinAuditRailNodeCanBeRemoved();
    void satinAuditDeleteRemovesRungOrNode();
    void satinAuditWelcomeLeavesTheCanvas();
};

void StudioDigitize2Test::initTestCase() {
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QQuickWindow::setSceneGraphBackend(QStringLiteral("software"));
    qmlRegisterType<GpuCanvas>("OpenStitch.Studio", 1, 0, "GpuCanvas");
    qmlRegisterUncreatableType<StudioController>("OpenStitch.Studio", 1, 0, "StudioController",
                                                 QStringLiteral("Provided by the application"));
    qmlRegisterUncreatableType<EditController>("OpenStitch.Studio", 1, 0, "EditController",
                                               QStringLiteral("Provided by the application"));
    qmlRegisterUncreatableType<DigitizeGestures>("OpenStitch.Studio", 1, 0, "DigitizeGestures",
                                                 QStringLiteral("Provided by the application"));
}

void StudioDigitize2Test::open(Rig& rig, bool rect) {
    connect(&rig.engine, &QQmlApplicationEngine::warnings, this,
            [&rig](const QList<QQmlError>& errors) {
                for (const auto& e : errors) {
                    rig.warnings.push_back(e.toString());
                }
            });
    auto* ctx = rig.engine.rootContext();
    ctx->setContextProperty(QStringLiteral("studio"), &rig.studio);
    ctx->setContextProperty(QStringLiteral("actions"), &rig.actions);
    ctx->setContextProperty(QStringLiteral("editor"), &rig.editor);
    ctx->setContextProperty(QStringLiteral("files"), &rig.files);
    ctx->setContextProperty(QStringLiteral("inspector"), &rig.inspector);
    ctx->setContextProperty(QStringLiteral("view"), &rig.view);
    ctx->setContextProperty(QStringLiteral("threads"), &rig.threads);
    ctx->setContextProperty(QStringLiteral("analysis"), &rig.analysis);
    ctx->setContextProperty(QStringLiteral("satin"), &rig.satin);
    ctx->setContextProperty(QStringLiteral("fade"), &rig.fade);
    ctx->setContextProperty(QStringLiteral("pointEdit"), &rig.points);
    ctx->setContextProperty(QStringLiteral("digitizer"), &rig.digitizer);
    ctx->setContextProperty(QStringLiteral("pull"), &rig.pull);
    ctx->setContextProperty(QStringLiteral("applique"), &rig.applique);
    rig.engine.load(QUrl(QStringLiteral("qrc:/studio/qml/Main.qml")));
    QVERIFY2(!rig.engine.rootObjects().isEmpty(), qPrintable(rig.warnings.join('\n')));
    rig.window = qobject_cast<QQuickWindow*>(rig.engine.rootObjects().front());
    QVERIFY(rig.window);
    rig.canvas = rig.window->findChild<GpuCanvas*>(QStringLiteral("studioCanvas"));
    QVERIFY(rig.canvas);
    auto project = project_ops::create_empty_project({});
    QVERIFY(project.has_value());
    rig.session.replaceProject(std::move(*project), true);
    if (rect) {
        QVERIFY(rig.session.applyBatch(batchAddRect({0, 0}, 40, 20), "Rectangle").committed);
        rig.id = rig.session.project().embroidery_objects.front().id.value;
    }
    QTRY_VERIFY_WITH_TIMEOUT(!rig.studio.busy() && rig.studio.scene() &&
                                 rig.studio.scene()->revision == rig.session.revision(),
                             15'000);
    QTRY_VERIFY_WITH_TIMEOUT(rig.canvas->geometryBuildCount() > 0, 10'000);
    rig.canvas->fitDesign();
    rig.canvas->forceActiveFocus();
    if (rect) {
        rig.studio.selectObject(QString::number(rig.id));
    }
}

void StudioDigitize2Test::pointGesturesByMouse() {
    Rig rig;
    open(rig);
    const auto baseDst = dstBytes(rig.session);
    QVERIFY(!baseDst.empty());
    const auto base = sequenceOf(rig.session);
    rig.digitizer.setMode(QStringLiteral("points"));
    QVERIFY(rig.points.active());
    QTRY_VERIFY(rig.points.pointCount() > 8);
    QVERIFY(rig.digitizer.capturesMouse());
    // entering the mode never changes the produced bytes
    QVERIFY(dstBytes(rig.session) == baseDst);

    const int index = movablePoint(rig);
    QVERIFY(index >= 0);
    const auto info = rig.points.pointInfo(index);
    const double px = info.value("x").toDouble(), py = info.value("y").toDouble();
    const auto depth = rig.steps();

    // click selects one point, no mutation
    QTest::mouseClick(rig.window, Qt::LeftButton, {}, at(rig, px, py));
    QCOMPARE(rig.points.selectedCount(), 1);
    QCOMPARE(rig.steps(), depth);

    // Escape during a drag: nothing changes
    drag(rig, at(rig, px, py), at(rig, px + 2, py + 1), {}, false);
    QVERIFY(rig.digitizer.busy());
    QVERIFY(rig.canvas->cancelGesture());
    QTest::mouseRelease(rig.window, Qt::LeftButton, {}, at(rig, px + 2, py + 1));
    QCOMPARE(rig.steps(), depth);
    QVERIFY(dstBytes(rig.session) == baseDst);

    // real drag: ONE undo step, sequence changes, undo restores the DST byte for byte
    drag(rig, at(rig, px, py), at(rig, px + 1.5, py + 1.0));
    QCOMPARE(rig.steps(), depth + 1);
    QTRY_COMPARE(rig.points.state(), QStringLiteral("edited"));
    QVERIFY(sequenceOf(rig.session).commands != base.commands);
    QVERIFY(dstBytes(rig.session) != baseDst);
    QVERIFY(rig.session.undo());
    QTRY_COMPARE(rig.points.state(), QStringLiteral("clean"));
    QVERIFY(sequenceOf(rig.session).commands == base.commands);
    QVERIFY(dstBytes(rig.session) == baseDst);

    // rectangle selection of several points, then Delete key deletes them in one step
    drag(rig, at(rig, -21.5, 11), at(rig, 0, -11));
    QVERIFY(rig.points.selectedCount() > 3);
    const auto depth2 = rig.steps();
    QTest::keyClick(rig.window, Qt::Key_Delete);
    QCOMPARE(rig.steps(), depth2 + 1);
    // Les points choisis, pas l'objet entier (le raccourci Suppr passe avant le canevas).
    QVERIFY(rig.session.project().findEmbroidery(ObjectId{rig.id}) != nullptr);
    QVERIFY(dstBytes(rig.session) != baseDst);
    QVERIFY(rig.session.undo());
    QVERIFY(dstBytes(rig.session) == baseDst);

    // Alt+click inserts a point (one step)
    if (rig.points.objectId().isEmpty()) {
        rig.studio.selectObject(QString::number(rig.id)); // undo may drop the selection
    }
    QTRY_VERIFY(rig.points.pointCount() > 8);
    const auto depth3 = rig.steps();
    QTest::mouseClick(rig.window, Qt::LeftButton, Qt::AltModifier, at(rig, px + 0.1, py + 0.9));
    QVERIFY2(rig.steps() == depth3 + 1, qPrintable(rig.points.message()));
    QVERIFY(rig.session.undo());
    QVERIFY(dstBytes(rig.session) == baseDst);
    rig.digitizer.setMode(QString());
    QVERIFY(!rig.points.active());
}

void StudioDigitize2Test::fadeHandlesByMouse() {
    Rig rig;
    open(rig);
    QVERIFY(rig.fade.create(QColor(200, 30, 30), true));
    QTRY_VERIFY(rig.fade.hasFade());
    const auto base = dstBytes(rig.session);
    const auto depth = rig.steps();
    rig.studio.selectObject(
        QString::number(rig.session.project().embroidery_objects.front().id.value));
    rig.digitizer.setMode(QStringLiteral("fade"));
    const auto axis = rig.fade.axis();
    QVERIFY(!axis.isEmpty());
    QVERIFY(dstBytes(rig.session) == base); // overlay only
    const auto start = axis.value("start").toMap();
    const double sx = start.value("x").toDouble(), sy = start.value("y").toDouble();
    // Escape: no mutation
    drag(rig, at(rig, sx, sy), at(rig, sx + 3, sy), {}, false);
    QVERIFY(rig.canvas->cancelGesture());
    QTest::mouseRelease(rig.window, Qt::LeftButton, {}, at(rig, sx + 3, sy));
    QCOMPARE(rig.steps(), depth);
    // drag the start handle: ONE step
    drag(rig, at(rig, sx, sy), at(rig, sx + 3, sy));
    QCOMPARE(rig.steps(), depth + 1);
    QVERIFY(dstBytes(rig.session) != base);
    QVERIFY(rig.session.undo());
    QVERIFY(dstBytes(rig.session) == base);
    // reverse the direction: one step, undone exactly
    QVERIFY(rig.fade.reverse());
    QCOMPARE(rig.steps(), depth + 1);
    // the axis now runs the other way round
    const auto flipped = rig.fade.axis();
    QCOMPARE(flipped.value("start").toMap().value("x").toDouble(),
             axis.value("end").toMap().value("x").toDouble());
    QCOMPARE(flipped.value("end").toMap().value("y").toDouble(),
             axis.value("start").toMap().value("y").toDouble());
    QVERIFY(rig.session.undo());
    QVERIFY(dstBytes(rig.session) == base);
}

// Poignées numérotées des fils (piste « barre de fils » + canevas) : un clic désigne le fil sans
// muter ; glisser un fil du milieu déplace tout le fondu, sans saut, en UN pas.
void StudioDigitize2Test::fadeThreadStopsByMouse() {
    Rig rig;
    open(rig);
    QVERIFY(rig.fade.createMulticolor(
        {QStringLiteral("#c81e1e"), QStringLiteral("#e8b43a"), QStringLiteral("#2a6fb8")}, true, 0,
        0));
    QTRY_VERIFY(rig.fade.multiFade());
    rig.digitizer.setMode(QStringLiteral("fade"));
    const auto axis = rig.fade.axis();
    QVERIFY(!axis.isEmpty());
    const auto findStops = [&]() -> QVariantMap {
        for (const auto& item : rig.canvas->handlesOverlay()) {
            const auto map = item.toMap();
            if (map.value("kind").toString() == QStringLiteral("stop")) {
                return map;
            }
        }
        return {};
    };
    auto stops = findStops();
    QCOMPARE(stops.value("colors").toStringList().size(), 3);
    QCOMPARE(stops.value("colors").toStringList().at(1), QStringLiteral("#e8b43a"));
    QCOMPARE(stops.value("selected").toInt(), 0);

    const auto start = axis.value("start").toMap();
    const auto end = axis.value("end").toMap();
    const double mx = (start.value("x").toDouble() + end.value("x").toDouble()) / 2.0;
    const double my = (start.value("y").toDouble() + end.value("y").toDouble()) / 2.0;
    const auto base = dstBytes(rig.session);
    const auto depth = rig.steps();
    QTest::mouseClick(rig.window, Qt::LeftButton, {}, at(rig, mx, my));
    QTRY_COMPARE(rig.fade.selectedThread(), 1);
    QCOMPARE(rig.steps(), depth); // désigner n'est pas une modification
    QVERIFY(dstBytes(rig.session) == base);
    QTRY_COMPARE(findStops().value("selected").toInt(), 1);
    // Le dernier fil est l'extrémité de la transition.
    QTest::mouseClick(rig.window, Qt::LeftButton, {},
                      at(rig, end.value("x").toDouble(), end.value("y").toDouble()));
    QTRY_COMPARE(rig.fade.selectedThread(), 2);
    QCOMPARE(rig.steps(), depth);

    // Resserrer la transition (glisser le dernier fil), puis glisser le fil du milieu de 2 mm :
    // l'axe entier suit, sans sauter sous le curseur.
    drag(rig, at(rig, end.value("x").toDouble(), end.value("y").toDouble()),
         at(rig, end.value("x").toDouble() - 6.0, end.value("y").toDouble()));
    QCOMPARE(rig.steps(), depth + 1);
    const auto narrowed = rig.fade.axis();
    const auto ns = narrowed.value("start").toMap();
    const auto ne = narrowed.value("end").toMap();
    const double nx = (ns.value("x").toDouble() + ne.value("x").toDouble()) / 2.0;
    const double ny = (ns.value("y").toDouble() + ne.value("y").toDouble()) / 2.0;
    drag(rig, at(rig, nx + 0.4, ny), at(rig, nx + 2.4, ny)); // saisi à côté du centre exact
    QVERIFY2(rig.steps() == depth + 2, qPrintable(rig.fade.message()));
    const auto moved = rig.fade.axis();
    QVERIFY(std::abs(moved.value("start").toMap().value("x").toDouble() -
                     (ns.value("x").toDouble() + 2.0)) < 0.3);
    QVERIFY(rig.session.undo());
    QVERIFY(rig.session.undo());
    QVERIFY(dstBytes(rig.session) == base);

    // Gestes de la barre de fils : un pas chacun, annulés exactement.
    QVERIFY(rig.fade.insertThread(0));
    QCOMPARE(rig.fade.colors().size(), 4);
    QCOMPARE(rig.fade.selectedThread(), 1);
    QCOMPARE(rig.steps(), depth + 1);
    QVERIFY(rig.fade.moveThread(1, 1));
    QCOMPARE(rig.fade.colors().at(1).toString(), QStringLiteral("#e8b43a"));
    QVERIFY(!rig.fade.moveThread(3, 1)); // déjà au bout : refusé sans mutation
    QCOMPARE(rig.steps(), depth + 2);
    QVERIFY(rig.fade.setThreadColor(0, QStringLiteral("#101010")));
    QVERIFY(rig.fade.removeThread(2));
    QVERIFY(rig.fade.setSoftness(1));
    QCOMPARE(rig.fade.curve(), 1);
    QCOMPARE(rig.steps(), depth + 5);
    for (int i = 0; i < 5; ++i) {
        QVERIFY(rig.session.undo());
    }
    QVERIFY(dstBytes(rig.session) == base);
    QCOMPARE(rig.fade.colors().size(), 3);
}

void StudioDigitize2Test::satinHandlesAndRungsByMouse() {
    Rig rig;
    open(rig, false);
    rig.digitizer.setMode(QStringLiteral("rungs"));
    const auto depth = rig.steps();
    drag(rig, at(rig, -10, 0), at(rig, -10, 4));
    QCOMPARE(rig.digitizer.pendingRungs(), 1);
    QVERIFY(!rig.digitizer.finishRungs()); // refused: two rungs needed, no mutation
    QCOMPARE(rig.steps(), depth);
    drag(rig, at(rig, 0, 1), at(rig, 0, 5));
    drag(rig, at(rig, 10, 0), at(rig, 10, 4));
    QCOMPARE(rig.digitizer.pendingRungs(), 3);
    QTest::keyClick(rig.window, Qt::Key_Return);
    QCOMPARE(rig.steps(), depth + 1);
    QTRY_VERIFY(rig.satin.isSatin());
    QCOMPARE(rig.satin.railNodesA(), 3);

    const auto base = dstBytes(rig.session);
    rig.digitizer.setMode(QStringLiteral("satin"));
    QVERIFY(dstBytes(rig.session) == base);
    const auto depth2 = rig.steps();
    drag(rig, at(rig, 0, 1), at(rig, 0, 2.5)); // rail A node 1
    QCOMPARE(rig.steps(), depth2 + 1);
    QVERIFY(dstBytes(rig.session) != base);
    QVERIFY(rig.session.undo());
    QVERIFY(dstBytes(rig.session) == base);
    // Alt+click on a rail segment inserts a node
    QTest::mouseClick(rig.window, Qt::LeftButton, Qt::AltModifier, at(rig, -5, 0.5));
    QCOMPARE(rig.steps(), depth2 + 1);
    QTRY_COMPARE(rig.satin.railNodesA(), 4);
    QVERIFY(rig.session.undo());
    QTRY_COMPARE(rig.satin.railNodesA(), 3);
    QVERIFY(dstBytes(rig.session) == base);
}

void StudioDigitize2Test::guideStrokeByMouse() {
    Rig rig;
    open(rig);
    const auto base = dstBytes(rig.session);
    rig.digitizer.setMode(QStringLiteral("guide"));
    const auto depth = rig.steps();
    drag(rig, at(rig, -12, -3), at(rig, 12, 3));
    QCOMPARE(rig.steps(), depth + 1); // conversion + guide in ONE step
    QTRY_VERIFY(rig.satin.guideCount() >= 1);
    QVERIFY(rig.session.undo());
    QVERIFY(dstBytes(rig.session) == base);
    rig.digitizer.setMode(QStringLiteral("break"));
    drag(rig, at(rig, 0, -8), at(rig, 0, 8));
    QCOMPARE(rig.steps(), depth + 1);
    QTRY_VERIFY(rig.satin.breakLineCount() >= 1);
}

// SATIN-DIR-01 L3 : barreaux directionnels d'un auto-satin, à la souris dans la vraie fenêtre.
void StudioDigitize2Test::directionalBarsByMouse() {
    Rig rig;
    open(rig, false);
    QVERIFY(rig.session.applyBatch(batchAddRect({0, 0}, 40, 6), "Bande").committed);
    rig.id = rig.session.project().embroidery_objects.front().id.value;
    rig.studio.selectObject(QString::number(rig.id));
    QCOMPARE(rig.actions.run(QStringLiteral("satin.auto"),
                             {{"spacing_mm", "0.4"}, {"strategy", "parallel_sweep"}}),
             QString());
    QTRY_VERIFY(rig.satin.isAutoSatin());
    QTRY_VERIFY_WITH_TIMEOUT(!rig.studio.busy() && rig.studio.scene() &&
                                 rig.studio.scene()->revision == rig.session.revision(),
                             15'000);
    rig.canvas->fitDesign();
    const auto base = dstBytes(rig.session);

    rig.digitizer.setMode(QStringLiteral("bars"));
    QCOMPARE(rig.digitizer.mode(), QStringLiteral("bars"));
    QVERIFY(!rig.digitizer.hint().isEmpty());
    // Satin sans barreau : l'outil propose les barreaux automatiques (une étape). On l'annule
    // pour éprouver le tracé à la main ; la proposition n'est faite qu'une fois par objet.
    QTRY_VERIFY(rig.satin.directionalBarCount() > 1);
    QVERIFY(rig.session.undo());
    QTRY_COMPARE(rig.satin.directionalBarCount(), 0);
    QVERIFY(dstBytes(rig.session) == base);
    const auto depth = rig.steps();
    // Tracé d'un bord à l'autre, un peu en retrait : aimanté sur les bords (y = -3 et 3 mm).
    drag(rig, at(rig, -5, -2.6), at(rig, -5, 2.6));
    QCOMPARE(rig.steps(), depth + 1);
    QTRY_COMPARE(rig.satin.directionalBarCount(), 1);
    auto bars = rig.satin.directionalBars();
    auto bar = bars.front().toMap();
    QVERIFY(std::abs(bar.value("a").toMap().value("y").toDouble() + 3.0) < 0.05);
    QVERIFY(std::abs(bar.value("b").toMap().value("y").toDouble() - 3.0) < 0.05);
    QVERIFY(rig.satin.directionalBarIssues().isEmpty());
    const int barId = bar.value("id").toInt();
    // Les barreaux et leurs extrémités sont dessinés dans la surcouche statique.
    bool drawn = false;
    for (const auto& item : rig.digitizer.staticItems()) {
        // en trait épais (GuideHover) quand le pointeur est encore dessus
        drawn = drawn || item.kind == HandleItem::Kind::Guide ||
                item.kind == HandleItem::Kind::GuideHover;
    }
    QVERIFY(drawn);

    // Glisser l'extrémité B : un pas, aimantée sur le bord.
    drag(rig, at(rig, -5, 3), at(rig, 0, 2.7));
    QCOMPARE(rig.steps(), depth + 2);
    bar = rig.satin.directionalBars().front().toMap();
    QVERIFY(std::abs(bar.value("b").toMap().value("x").toDouble()) < 0.3);
    QVERIFY(std::abs(bar.value("b").toMap().value("y").toDouble() - 3.0) < 0.05);

    // Alt+clic : inverse le sens ; Maj+clic : retire. Une étape chacun.
    QTest::mouseClick(rig.window, Qt::LeftButton, Qt::AltModifier, at(rig, -2.5, 0));
    QCOMPARE(rig.steps(), depth + 3);
    bar = rig.satin.directionalBars().front().toMap();
    QVERIFY(std::abs(bar.value("a").toMap().value("y").toDouble() - 3.0) < 0.05);
    QCOMPARE(bar.value("id").toInt(), barId);
    QTest::mouseClick(rig.window, Qt::LeftButton, Qt::ShiftModifier, at(rig, -2.5, 0));
    QCOMPARE(rig.steps(), depth + 4);
    QTRY_COMPARE(rig.satin.directionalBarCount(), 0);

    // Maj+clic dans le vide : refus lisible, aucune mutation.
    QTest::mouseClick(rig.window, Qt::LeftButton, Qt::ShiftModifier, at(rig, 15, 0));
    QCOMPARE(rig.steps(), depth + 4);
    QVERIFY(!rig.digitizer.message().isEmpty());

    // Tout annuler revient au motif d'origine, octet pour octet.
    for (int i = 0; i < 4; ++i) {
        QVERIFY(rig.session.undo());
    }
    QVERIFY(dstBytes(rig.session) == base);
    QVERIFY2(rig.warnings.isEmpty(), qPrintable(rig.warnings.join('\n')));
}

void StudioDigitize2Test::fillGuideEditingByMouse() {
    Rig rig;
    open(rig);
    const auto base = dstBytes(rig.session);
    rig.digitizer.setMode(QStringLiteral("guide"));
    drag(rig, at(rig, -12, -3), at(rig, 12, 3));
    QTRY_VERIFY(rig.satin.guideCount() >= 1);
    QVERIFY(rig.satin.canGuideFill());
    const int count = rig.satin.guideCount();
    const auto curves = rig.satin.fillGuideCurves(false);
    QCOMPARE(curves.size(), count);
    // Les guides tracés sont dessinés : une ligne par guide et des poignées sur leurs nœuds.
    QVERIFY(static_cast<int>(rig.digitizer.staticItems().size()) >= count + 1);
    const auto handlePoints = [&rig] {
        for (const auto& item : rig.digitizer.staticItems()) {
            if (item.kind == HandleItem::Kind::Handle) {
                return static_cast<int>(item.points.size());
            }
        }
        return -1;
    };
    // Les nœuds ne s'affichent que sur le guide survolé (huit guides auto = un amas sinon).
    {
        const auto last = curves.last().toMap();
        const auto pts = last.value("curve").toList();
        const auto mid = pts[pts.size() / 2].toMap();
        QTest::mouseMove(rig.window, at(rig, mid.value("x").toDouble(), mid.value("y").toDouble()));
        QTRY_COMPARE(handlePoints(), static_cast<int>(last.value("nodes").toList().size()));
        // Le guide survolé est dessiné en trait épais, les autres en trait fin.
        int hoverLines = 0;
        for (const auto& item : rig.digitizer.staticItems()) {
            hoverLines += item.kind == HandleItem::Kind::GuideHover ? 1 : 0;
        }
        QCOMPARE(hoverLines, 1);
    }

    // Glisser le premier nœud du dernier guide : une étape, la courbe suit le pointeur.
    const auto lastGuide = curves.last().toMap();
    const auto node = lastGuide.value("nodes").toList().first().toMap();
    const double nx = node.value("x").toDouble();
    const double ny = node.value("y").toDouble();
    const auto depth = rig.steps();
    drag(rig, at(rig, nx, ny), at(rig, nx, ny + 3));
    QCOMPARE(rig.steps(), depth + 1);
    QCOMPARE(rig.satin.guideCount(), count);
    const auto moved =
        rig.satin.fillGuideCurves(false).last().toMap().value("nodes").toList().first().toMap();
    QVERIFY(std::abs(moved.value("y").toDouble() - (ny + 3)) < 0.5);

    // Maj+clic sur le tracé : retire CE guide seulement.
    const auto curve = rig.satin.fillGuideCurves(false).last().toMap().value("curve").toList();
    const auto mid = curve[curve.size() / 2].toMap();
    QTest::mouseClick(rig.window, Qt::LeftButton, Qt::ShiftModifier,
                      at(rig, mid.value("x").toDouble(), mid.value("y").toDouble()));
    QCOMPARE(rig.steps(), depth + 2);
    QTRY_COMPARE(rig.satin.guideCount(), count - 1);

    // Barre d'options : retirer le dernier, proposer automatiquement, tout retirer.
    QVERIFY(rig.satin.removeLastFillGuide(false) || count - 1 == 0);
    QVERIFY(rig.satin.autoFillGuides());
    QTRY_VERIFY(rig.satin.guideCount() >= 1);
    QVERIFY(rig.satin.clearGuides(false));
    QTRY_COMPARE(rig.satin.guideCount(), 0);
    QVERIFY(!rig.satin.removeLastFillGuide(false)); // refus clair, aucune étape

    while (rig.steps() > depth - 1) {
        QVERIFY(rig.session.undo());
    }
    QVERIFY(dstBytes(rig.session) == base);
}

void StudioDigitize2Test::guidedSatinStartsFromPanelAndTracesOnCanvas() {
    Rig rig;
    open(rig);
    const auto button = [&](const char* name) {
        return findVisual(rig.window->contentItem(), QString::fromLatin1(name));
    };
    const auto click = [&](QQuickItem* item) {
        QTest::mouseClick(
            rig.window, Qt::LeftButton, {},
            item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
    };
    auto* satinPanel = button("satinPanelButton");
    QVERIFY(satinPanel && satinPanel->isVisible());
    // Libellé seulement quand la barre est large (les réglages par type de point, moins utilisés
    // que Vue, Fils et Analyse, passent en icônes les premiers) ; l'infobulle nomme toujours le
    // bouton, pour la souris comme pour les lecteurs d'écran.
    const auto satinText = satinPanel->property("text").toString();
    QVERIFY2(satinText.isEmpty() || satinText == QStringLiteral("Satin"), qPrintable(satinText));
    QCOMPARE(satinPanel->property("iconName").toString(), QStringLiteral("satin"));
    QCOMPARE(satinPanel->property("tooltip").toString(), QStringLiteral("Réglages du satin"));
    rig.canvas->setPanMode(true);
    click(satinPanel);
    auto* startGuide = button("guidedSatinTraceButton");
    QTRY_VERIFY(startGuide && startGuide->isVisible() && startGuide->isEnabled());
    const auto tatami = dstBytes(rig.session);
    const auto depth = rig.steps();
    click(startGuide);
    QTRY_VERIFY(rig.satin.isGuidedSatin());
    QTRY_COMPARE(rig.digitizer.mode(), QStringLiteral("guided"));
    QVERIFY(!rig.canvas->panMode());
    QCOMPARE(rig.steps(), depth + 1);
    QVERIFY(!rig.satin.hasGuidedPath());
    QTRY_VERIFY(!startGuide->isVisible());
    QTRY_VERIFY(!rig.studio.busy());
    const auto preview = dstBytes(rig.session);
    QVERIFY(!preview.empty() && preview != tatami);

    drag(rig, at(rig, -14, -1), at(rig, 14, 1));
    QTRY_VERIFY(rig.satin.hasGuidedPath());
    QCOMPARE(rig.steps(), depth + 2);
    const auto traced = dstBytes(rig.session);
    QVERIFY(!traced.empty() && traced != preview);
    drag(rig, at(rig, -14, 5), at(rig, 14, 5));
    QCOMPARE(rig.steps(), depth + 2); // editing the central line cannot add a second stroke
    QVERIFY(dstBytes(rig.session) == traced);

    const auto node = rig.satin.autoSatinGuidePaths().first().toList().first().toMap();
    const double nodeX = node.value("x").toDouble(), nodeY = node.value("y").toDouble();
    drag(rig, at(rig, nodeX, nodeY), at(rig, nodeX, nodeY - 1.5));
    QCOMPARE(rig.steps(), depth + 3);
    QVERIFY(dstBytes(rig.session) != traced);
    QVERIFY(rig.session.undo());
    QVERIFY(dstBytes(rig.session) == traced);

    auto* selectionTool = button("selectToolButton");
    QVERIFY(selectionTool && selectionTool->isVisible());
    click(selectionTool);
    QTRY_COMPARE(rig.digitizer.mode(), QString());
    click(satinPanel);
    QTRY_VERIFY(startGuide->isVisible() && startGuide->isEnabled());
    click(startGuide);
    QTRY_VERIFY(!startGuide->isVisible());
    QCOMPARE(rig.digitizer.mode(), QStringLiteral("guided"));
    QCOMPARE(rig.steps(), depth + 2);

    click(satinPanel);
    auto* clearGuide = button("guidesClear");
    QTRY_VERIFY(clearGuide && clearGuide->isVisible() && clearGuide->isEnabled());
    click(clearGuide);
    QTRY_VERIFY(!rig.satin.hasGuidedPath());
    QCOMPARE(rig.steps(), depth + 3);
    QVERIFY(dstBytes(rig.session) == preview);
    QVERIFY(rig.session.undo());
    QVERIFY(dstBytes(rig.session) == traced);

    QVERIFY(rig.session.undo());
    QVERIFY(dstBytes(rig.session) == preview);
    QVERIFY(rig.session.undo());
    QTRY_COMPARE(rig.digitizer.mode(), QString());
    QVERIFY(dstBytes(rig.session) == tatami);

    QCOMPARE(rig.actions.run(QStringLiteral("satin.auto"),
                             {{"spacing_mm", "0.6"}, {"strategy", "parallel_sweep"}}),
             QString());
    QTRY_VERIFY(rig.satin.isAutoSatin() && !rig.satin.isGuidedSatin());
    if (!startGuide->isVisible()) {
        click(satinPanel);
    }
    QTRY_VERIFY(startGuide->isVisible() && startGuide->isEnabled());
    click(startGuide);
    QTRY_VERIFY(rig.satin.isGuidedSatin());
    const auto& params = std::get<document::AutoSatinParams>(
        rig.session.project().findEmbroidery(ObjectId{rig.id})->params);
    QCOMPARE(params.spacing.value, 600);
}

void StudioDigitize2Test::pullAndCalibration() {
    Rig rig;
    open(rig);
    QCOMPARE(rig.pull.modes().size(), 4);
    QVERIFY(rig.pull.compare());
    // Comparaison calculée hors du fil d'interface : attendre son résultat.
    QTRY_VERIFY_WITH_TIMEOUT(!rig.pull.comparison().value("summary").toString().isEmpty(), 15'000);
    QVERIFY(!rig.pull.limits().isEmpty());
    // compensation mode through the inspector: one undoable step
    const auto depth = rig.steps();
    QVERIFY(rig.pull.mode() >= 0);
    QVERIFY(rig.pull.setMode(1));
    QCOMPARE(rig.steps(), depth + 1);
    QCOMPARE(rig.pull.mode(), 1);
    QVERIFY(rig.session.undo());
    // calibration data round trip
    const auto rows = rig.pull.rows();
    QVERIFY(rows.size() >= 6);
    for (const auto& r : rows) {
        const auto m = r.toMap();
        QVERIFY(rig.pull.setMeasure(m.value("id").toString(), m.value("predictedMm").toDouble()));
    }
    QCOMPARE(rig.pull.measuredCount(), static_cast<int>(rows.size()));
    QVERIFY(rig.pull.fit().value("enoughData").toBool());
    QVERIFY(!rig.pull.setMeasure(QStringLiteral("inconnu"), 1.0));
    const auto csv = rig.dir.filePath("calib.csv");
    QVERIFY(rig.pull.exportCalibration(csv));
    rig.pull.clearMeasures();
    QCOMPARE(rig.pull.measuredCount(), 0);
    QVERIFY(rig.pull.importCalibration(csv));
    QCOMPARE(rig.pull.measuredCount(), static_cast<int>(rows.size()));
    QVERIFY(rig.pull.writeTestPiece(rig.dir.filePath("piece.dst")));
    QVERIFY(QFileInfo(rig.dir.filePath("piece.dst")).size() > 0);
    // colour registration, off the UI thread
    rig.pull.predictRegistration(0.0);
    QTRY_VERIFY_WITH_TIMEOUT(!rig.pull.busy(), 30'000);
    QVERIFY(!rig.pull.registration().isEmpty());
}

void StudioDigitize2Test::appliqueConvertAndCut() {
    Rig rig;
    open(rig);
    QVERIFY(rig.applique.canConvert());
    QVERIFY(!rig.applique.exportCut(rig.dir.filePath("none.svg"))); // no applique yet: refused
    const auto before = dstBytes(rig.session);
    const auto depth = rig.steps();
    QVERIFY(rig.applique.convert());
    QCOMPARE(rig.steps(), depth + 1);
    QTRY_VERIFY(rig.applique.isApplique());
    QVERIFY(dstBytes(rig.session) != before);
    QVERIFY(rig.applique.setField(QStringLiteral("cut_offset_mm"), 1.0));
    QVERIFY(rig.applique.setField(QStringLiteral("tack"), 2));
    const auto svg = rig.dir.filePath("cut.svg");
    QVERIFY(rig.applique.exportCut(svg));
    QVERIFY(QFileInfo(svg).size() > 0);
    QVERIFY(rig.session.undo());
    QVERIFY(rig.session.undo());
    QVERIFY(rig.session.undo());
    QVERIFY(dstBytes(rig.session) == before);
}

void StudioDigitize2Test::overlayIsGroupedAndNonMutating() {
    Rig rig;
    open(rig);
    rig.digitizer.setMode(QStringLiteral("points"));
    QTRY_VERIFY(rig.points.pointCount() > 100);
    const auto builds = rig.canvas->geometryBuildCount();
    const auto overlay = rig.canvas->handlesOverlay();
    // a handful of grouped items, never one per point
    QVERIFY(!overlay.isEmpty());
    QVERIFY(overlay.size() <= 4);
    rig.canvas->panBy(15, 9);
    rig.canvas->zoomAt(1.2, 100, 100);
    QVERIFY(rig.canvas->handlesOverlay().size() <= 4);
    QCOMPARE(rig.canvas->geometryBuildCount(), builds); // pan/zoom never rebuild stitch geometry
    auto* overlayItem = findVisual(rig.window->contentItem(), QStringLiteral("handlesOverlay"));
    QVERIFY(overlayItem);
    rig.digitizer.setMode(QString());
    QVERIFY(rig.canvas->handlesOverlay().isEmpty());
}

// --- Audit de l'édition des satins -------------------------------------------------------------
// Un test par défaut constaté : docs/desktop-v2/42-audit-edition-satin.md.

void StudioDigitize2Test::satinAuditMessagesAreVisible() {
    Rig rig;
    openBand(rig, {0});
    QTest::mouseClick(rig.window, Qt::LeftButton, Qt::ShiftModifier, at(rig, 12, 0));
    QVERIFY(!rig.digitizer.message().isEmpty());
    auto* hint = findVisual(rig.window->contentItem(), QStringLiteral("pointsHint"));
    QVERIFY(hint && hint->isVisible());
    QTRY_VERIFY2(hint->property("text").toString().contains(rig.digitizer.message()),
                 qPrintable(hint->property("text").toString()));
}

void StudioDigitize2Test::satinAuditShiftClickRemovesTheRung() {
    Rig rig;
    openColumn(rig);
    const auto depth = rig.steps();
    // Au milieu du barreau, puis (après annulation) à son extrémité, couverte par le nœud du rail.
    QTest::mouseClick(rig.window, Qt::LeftButton, Qt::ShiftModifier, at(rig, 0, 3));
    QCOMPARE(rig.satin.rungCount(), 2);
    QCOMPARE(rig.steps(), depth + 1);
    QVERIFY(rig.session.undo());
    QTRY_COMPARE(rig.satin.rungCount(), 3);
    QTest::mouseClick(rig.window, Qt::LeftButton, Qt::ShiftModifier, at(rig, 0, 1));
    QCOMPARE(rig.satin.rungCount(), 2);
    QCOMPARE(rig.satin.railNodesA(), 3);
}

void StudioDigitize2Test::satinAuditRailNodeCarriesItsRungs() {
    Rig rig;
    openColumn(rig);
    const auto depth = rig.steps();
    drag(rig, at(rig, 0, 1), at(rig, 0, -1.5));
    QCOMPARE(rig.steps(), depth + 1);
    const auto nodes = satinRailNodes(rig.session.project(), rig.id, RailSide::A);
    const auto rung = satinRungs(rig.session.project(), rig.id).at(1);
    QVERIFY(std::abs(nodes[1].y + 1.5) < 0.2);
    QVERIFY2(std::abs(rung.first.y - nodes[1].y) < 0.01,
             qPrintable(QStringLiteral("nœud %1, barreau %2").arg(nodes[1].y).arg(rung.first.y)));
    QVERIFY(rig.session.undo());
    QVERIFY(std::abs(satinRungs(rig.session.project(), rig.id).at(1).first.y - 1.0) < 1e-6);
}

void StudioDigitize2Test::satinAuditRungEndStaysOnItsRail() {
    Rig rig;
    openColumn(rig);
    QVERIFY(rig.satin.insertRungBetween(0)); // (-5 ; 0,5) -> (-5 ; 4,5)
    drag(rig, at(rig, -5, 4.5), at(rig, -3, 6.0));
    const auto end = satinRungs(rig.session.project(), rig.id).at(1).second;
    const double railY = 4.0 + (end.x + 10.0) / 10.0; // rail B : (-10 ; 4) -> (0 ; 5)
    QVERIFY2(std::abs(end.x + 3.0) < 0.5 && std::abs(end.y - railY) < 0.02,
             qPrintable(QStringLiteral("extrémité %1 ; %2").arg(end.x).arg(end.y)));
}

void StudioDigitize2Test::satinAuditInsertedRungLandsOnTheRails() {
    Rig rig;
    openColumn(rig);
    QVERIFY(rig.satin.removeRung(1)); // les rails gardent leur sommet à x = 0
    QVERIFY(rig.satin.insertRungBetween(0));
    const auto rung = satinRungs(rig.session.project(), rig.id).at(1);
    QVERIFY2(std::abs(rung.first.y - 1.0) < 0.05 && std::abs(rung.second.y - 5.0) < 0.05,
             qPrintable(QStringLiteral("barreau %1 -> %2").arg(rung.first.y).arg(rung.second.y)));
}

void StudioDigitize2Test::satinAuditRungsInAnyDirection() {
    Rig rig;
    open(rig, false);
    rig.digitizer.setMode(QStringLiteral("rungs"));
    drag(rig, at(rig, -10, 0), at(rig, -10, 4));
    drag(rig, at(rig, 0, 5), at(rig, 0, 1)); // tracé dans l'autre sens
    drag(rig, at(rig, 10, 0), at(rig, 10, 4));
    QTest::keyClick(rig.window, Qt::Key_Return);
    QTRY_VERIFY(rig.satin.isSatin());
    QVERIFY2(rig.satin.clean(), qPrintable(rig.satin.diagnosis()));
}

void StudioDigitize2Test::satinAuditRungsInAnyOrder() {
    Rig rig;
    open(rig, false);
    rig.digitizer.setMode(QStringLiteral("rungs"));
    drag(rig, at(rig, -10, 0), at(rig, -10, 4));
    drag(rig, at(rig, 10, 0), at(rig, 10, 4));
    drag(rig, at(rig, 0, 0.5), at(rig, 0, 4.5)); // barreau oublié, ajouté après coup
    QTest::keyClick(rig.window, Qt::Key_Return);
    QTRY_VERIFY(rig.satin.isSatin());
    const auto nodes =
        satinRailNodes(rig.session.project(), rig.satin.objectId().toULongLong(), RailSide::A);
    QCOMPARE(nodes.size(), std::size_t{3});
    QVERIFY2(
        nodes[0].x < nodes[1].x && nodes[1].x < nodes[2].x,
        qPrintable(QStringLiteral("%1 ; %2 ; %3").arg(nodes[0].x).arg(nodes[1].x).arg(nodes[2].x)));
}

void StudioDigitize2Test::satinAuditBackspaceRemovesLastPendingRung() {
    Rig rig;
    open(rig, false);
    rig.digitizer.setMode(QStringLiteral("rungs"));
    drag(rig, at(rig, -10, 0), at(rig, -10, 4));
    drag(rig, at(rig, 0, 1), at(rig, 0, 5));
    QCOMPARE(rig.digitizer.pendingRungs(), 2);
    QTest::keyClick(rig.window, Qt::Key_Backspace);
    QCOMPARE(rig.digitizer.pendingRungs(), 1);
}

void StudioDigitize2Test::satinAuditLockedColumnRefusesEdits() {
    Rig rig;
    openColumn(rig);
    QVERIFY(rig.session.applyBatch(batchSetLocked({rig.id}, true), "Verrouiller").committed);
    const auto depth = rig.steps();
    drag(rig, at(rig, 0, 1), at(rig, 0, -1));
    QTest::mouseClick(rig.window, Qt::LeftButton, Qt::AltModifier, at(rig, -5, 0.5));
    QVERIFY(!rig.satin.removeRung(1));
    QCOMPARE(rig.steps(), depth);
}

void StudioDigitize2Test::satinAuditLockedBarsRefuseEdits() {
    Rig rig;
    openBand(rig, {-10, 10});
    QVERIFY(rig.session.applyBatch(batchSetLocked({rig.id}, true), "Verrouiller").committed);
    const auto depth = rig.steps();
    drag(rig, at(rig, 0, -3), at(rig, 0, 3));
    QTest::mouseClick(rig.window, Qt::LeftButton, Qt::ShiftModifier, at(rig, 10, 0));
    QCOMPARE(rig.steps(), depth);
    QCOMPARE(rig.satin.directionalBarCount(), 2);
}

void StudioDigitize2Test::satinAuditFirstBarOnFillIsOneStep() {
    Rig rig;
    open(rig, false);
    QVERIFY(rig.session.applyBatch(batchAddRect({0, 0}, 40, 6), "Bande").committed);
    rig.id = rig.session.project().embroidery_objects.front().id.value;
    rig.studio.selectObject(QString::number(rig.id));
    settle(rig);
    const auto tatami = dstBytes(rig.session);
    rig.digitizer.setMode(QStringLiteral("bars"));
    const auto depth = rig.steps();
    drag(rig, at(rig, 5, -2.8), at(rig, 5, 2.8));
    QTRY_COMPARE(rig.satin.directionalBarCount(), 1);
    QCOMPARE(rig.steps(), depth + 1); // un geste = un Ctrl+Z
    QVERIFY(rig.session.undo());
    QVERIFY(dstBytes(rig.session) == tatami);
}

void StudioDigitize2Test::satinAuditRefusedBarKeepsTheFill() {
    Rig rig;
    open(rig, false);
    QVERIFY(rig.session.applyBatch(batchAddRect({0, 0}, 40, 6), "Bande").committed);
    rig.id = rig.session.project().embroidery_objects.front().id.value;
    rig.studio.selectObject(QString::number(rig.id));
    settle(rig);
    const auto depth = rig.steps();
    QVERIFY(!rig.satin.addDirectionalBar(5, -3, 5, -2.95)); // trop court : refusé
    QCOMPARE(rig.steps(), depth);
    QVERIFY(!rig.session.project().findEmbroidery(ObjectId{rig.id})->is_auto_satin());
}

void StudioDigitize2Test::satinAuditBarBodyDragKeepsItsAngle() {
    Rig rig;
    openBand(rig, {-10});
    const auto depth = rig.steps();
    drag(rig, at(rig, -10, 0), at(rig, 4, 0.5));
    QCOMPARE(rig.satin.directionalBarCount(), 1); // pas un second barreau en travers
    QCOMPARE(rig.steps(), depth + 1);
    const auto moved = bar(rig, 0);
    QVERIFY(std::abs(coord(moved, "a", "x") - 4.0) < 0.3);
    QVERIFY(std::abs(coord(moved, "a", "x") - coord(moved, "b", "x")) < 0.01); // toujours vertical
    QVERIFY(std::abs(coord(moved, "a", "y") + 3.0) < 0.01);
    QVERIFY(std::abs(coord(moved, "b", "y") - 3.0) < 0.01);
}

void StudioDigitize2Test::satinAuditDeleteRemovesHoveredBar() {
    Rig rig;
    openBand(rig, {-10, 10});
    const auto depth = rig.steps();
    QTest::mouseMove(rig.window, at(rig, 9, 1));
    QTest::mouseMove(rig.window, at(rig, 10, 0));
    QCoreApplication::processEvents();
    QTest::keyClick(rig.window, Qt::Key_Delete);
    QCOMPARE(rig.satin.directionalBarCount(), 1);
    QVERIFY(std::abs(coord(bar(rig, 0), "a", "x") + 10.0) < 0.01);
    QCOMPARE(rig.steps(), depth + 1);
    QVERIFY(rig.session.project().findEmbroidery(ObjectId{rig.id}) != nullptr);
}

void StudioDigitize2Test::satinAuditBarDragShowsItsAngle() {
    Rig rig;
    openBand(rig, {-10});
    drag(rig, at(rig, -10, 3), at(rig, -4, 3), {}, false);
    const auto info = rig.canvas->gestureInfo();
    const auto degrees = info.section(QChar(0x00B0), 0, 0).toDouble(); // au pixel près
    QVERIFY2(info.contains(QChar(0x00B0)) && std::abs(degrees - 45.0) < 1.0, qPrintable(info));
    // La mesure se LIT : étiquette visible, près du pointeur.
    auto* readout = findVisual(rig.window->contentItem(), QStringLiteral("gestureReadout"));
    QVERIFY(readout && readout->isVisible());
    const auto gap = readout->mapToScene(QPointF(0, readout->height())) - QPointF(at(rig, -4, 3));
    QVERIFY2(std::hypot(gap.x(), gap.y()) < 40.0,
             qPrintable(QStringLiteral("%1 ; %2").arg(gap.x()).arg(gap.y())));
    QTest::mouseRelease(rig.window, Qt::LeftButton, {}, at(rig, -4, 3));
}

void StudioDigitize2Test::satinAuditLastBarRemovedLeavesNoEmptyMethod() {
    Rig rig;
    openBand(rig, {0});
    QTest::mouseClick(rig.window, Qt::LeftButton, Qt::ShiftModifier, at(rig, 0, 0));
    QCOMPARE(rig.satin.directionalBarCount(), 0);
    const auto& params = std::get<document::AutoSatinParams>(
        rig.session.project().findEmbroidery(ObjectId{rig.id})->params);
    QVERIFY(params.strategy != document::AutoSatinStrategy::Directional);
}

void StudioDigitize2Test::satinAuditSameRailPositionAddsNoStep() {
    Rig rig;
    openColumn(rig);
    const auto depth = rig.steps();
    rig.satin.moveRailNode(QStringLiteral("A"), 1, 0.0, 1.0);
    QCOMPARE(rig.steps(), depth);
}

void StudioDigitize2Test::satinAuditAltClickPicksTheNearestRail() {
    Rig rig;
    openColumn(rig, 0.5); // colonne étroite : les deux rails sont sous le pointeur
    const double scale = rig.canvas->camera().scale();
    QVERIFY2(0.5 * scale < 14.0, qPrintable(QString::number(scale)));
    QTest::mouseClick(rig.window, Qt::LeftButton, Qt::AltModifier, at(rig, -5, 1.05));
    QCOMPARE(rig.satin.railNodesA(), 3);
    QCOMPARE(rig.satin.railNodesB(), 4);
}

void StudioDigitize2Test::satinAuditPanelShowsTheNodePosition() {
    Rig rig;
    openColumn(rig);
    auto* button = findVisual(rig.window->contentItem(), QStringLiteral("satinPanelButton"));
    QVERIFY(button && button->isVisible());
    QTest::mouseClick(
        rig.window, Qt::LeftButton, {},
        button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint());
    auto* node = findVisual(rig.window->contentItem(), QStringLiteral("satinNode"));
    auto* x = findVisual(rig.window->contentItem(), QStringLiteral("satinNodeX"));
    auto* y = findVisual(rig.window->contentItem(), QStringLiteral("satinNodeY"));
    QVERIFY(node && x && y);
    QTRY_COMPARE(x->property("text").toString(), QStringLiteral("-10.00"));
    node->setProperty("value", 1); // « 2 sur 3 » : le sommet du rail A
    QTRY_COMPARE(y->property("text").toString(), QStringLiteral("1.00"));
}

void StudioDigitize2Test::satinAuditBarsHaveTheirOptions() {
    Rig rig;
    openBand(rig, {-10, 10});
    const auto button = [&](const char* name) {
        return findVisual(rig.window->contentItem(), QString::fromLatin1(name));
    };
    const auto click = [&](QQuickItem* item) {
        QTest::mouseClick(
            rig.window, Qt::LeftButton, {},
            item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
    };
    auto* count = button("dirBarCount");
    QVERIFY(count && count->isVisible());
    QCOMPARE(count->property("text").toString(), QStringLiteral("2 barreaux"));
    const auto depth = rig.steps();
    click(button("dirBarsClear"));
    QTRY_COMPARE(rig.satin.directionalBarCount(), 0);
    QCOMPARE(rig.steps(), depth + 1);
    QTRY_VERIFY(button("dirBarsAuto")->isEnabled()); // grisé pendant le recalcul
    click(button("dirBarsAuto"));
    QTRY_VERIFY(rig.satin.directionalBarCount() >= 2);
    QCOMPARE(rig.steps(), depth + 2);
    QVERIFY2(rig.warnings.isEmpty(), qPrintable(rig.warnings.join('\n')));
}

void StudioDigitize2Test::satinAuditPanelRungButtonsWork() {
    Rig rig;
    openColumn(rig);
    const auto button = [&](const char* name) {
        return findVisual(rig.window->contentItem(), QString::fromLatin1(name));
    };
    const auto click = [&](QQuickItem* item) {
        QTest::mouseClick(
            rig.window, Qt::LeftButton, {},
            item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
    };
    click(button("satinPanelButton"));
    auto* redundant = button("satinRemoveRedundant");
    auto* insert = button("satinInsertRung");
    QVERIFY(redundant && insert);
    QTRY_VERIFY(redundant->isVisible());
    QVERIFY(redundant->isEnabled()); // trois barreaux : celui du milieu est retirable
    // Un barreau de plus à gauche : le plus grand vide est alors à droite (entre 0 et 10).
    QVERIFY(rig.satin.insertRungBetween(0));
    click(insert);
    QTRY_COMPARE(rig.satin.rungCount(), 5);
    QVERIFY(std::abs(satinRungs(rig.session.project(), rig.id).at(3).first.x - 5.0) < 0.05);
    click(redundant);
    QTRY_COMPARE(rig.satin.rungCount(), 4);
    QVERIFY2(rig.warnings.isEmpty(), qPrintable(rig.warnings.join('\n')));
}

void StudioDigitize2Test::satinAuditRailNodeCanBeRemoved() {
    Rig rig;
    openColumn(rig);
    QVERIFY(rig.satin.insertRailNode(QStringLiteral("A"), 0, 0.5)); // (-5 ; 0,5), sans barreau
    const auto depth = rig.steps();
    QTest::mouseClick(rig.window, Qt::LeftButton, Qt::ShiftModifier, at(rig, -5, 0.5));
    QCOMPARE(rig.satin.railNodesA(), 3);
    QCOMPARE(rig.satin.rungCount(), 3);
    QCOMPARE(rig.steps(), depth + 1);
    QVERIFY(rig.session.undo());
    QTRY_COMPARE(rig.satin.railNodesA(), 4);
}

void StudioDigitize2Test::satinAuditDeleteRemovesRungOrNode() {
    Rig rig;
    openColumn(rig);
    QVERIFY(rig.satin.insertRailNode(QStringLiteral("A"), 0, 0.5)); // (-5 ; 0,5), sans barreau
    settle(rig);
    const auto hover = [&](double x, double y) {
        QTest::mouseMove(rig.window, at(rig, x + 1, y));
        QTest::mouseMove(rig.window, at(rig, x, y));
        QCoreApplication::processEvents();
    };
    hover(-5, 0.5);
    QTest::keyClick(rig.window, Qt::Key_Delete);
    QCOMPARE(rig.satin.railNodesA(), 3);
    QCOMPARE(rig.satin.rungCount(), 3);
    settle(rig);
    hover(0, 3); // milieu du barreau central
    QTest::keyClick(rig.window, Qt::Key_Delete);
    QCOMPARE(rig.satin.rungCount(), 2);
    settle(rig);
    const auto depth = rig.steps();
    hover(15, -10); // rien dessous : l'objet reste
    QTest::keyClick(rig.window, Qt::Key_Delete);
    QCOMPARE(rig.steps(), depth);
    QVERIFY(rig.session.project().findEmbroidery(ObjectId{rig.id}) != nullptr);
    QVERIFY(!rig.digitizer.messageOk());
}

void StudioDigitize2Test::satinAuditWelcomeLeavesTheCanvas() {
    Rig rig;
    open(rig, false);
    auto* welcome = findVisual(rig.window->contentItem(), QStringLiteral("pointsWelcome"));
    QVERIFY(welcome && welcome->isVisible());
    rig.digitizer.setMode(QStringLiteral("rungs"));
    QVERIFY(!welcome->isVisible());
    rig.digitizer.setMode(QString());
    QVERIFY(welcome->isVisible());
}

QTEST_MAIN(StudioDigitize2Test)
#include "test_studio_digitize2.moc"
