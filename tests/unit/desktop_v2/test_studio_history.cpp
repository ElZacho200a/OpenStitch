// SPDX-License-Identifier: Apache-2.0
// CX11: real commands, generated stitches/DST, persisted OSP and the actual history QML.
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <algorithm>
#include <filesystem>
#include <utility>
#include <vector>

#include "action_controller.hpp"
#include "analysis_controller.hpp"
#include "edit_controller.hpp"
#include "file_controller.hpp"
#include "gpu_canvas.hpp"
#include "history_controller.hpp"
#include "openstitch/commands/project_commands.hpp"
#include "openstitch/formats/dst.hpp"
#include "openstitch/project_io/project_io.hpp"
#include "openstitch/project_ops/factory.hpp"
#include "openstitch/stitch_generation/overrides.hpp"
#include "shape_batch.hpp"
#include "thread_controller.hpp"
#include "view_controller.hpp"

using namespace openstitch;
using namespace openstitch::desktop_v2;
using namespace openstitch::desktop_v2::studio;

namespace {
std::vector<std::uint8_t> dst(const DocumentSession& session) {
    const auto sequence = stitch_generation::effective_sequence(session.project());
    if (!sequence) {
        return {};
    }
    const auto encoded = formats::encode_dst(*sequence);
    return encoded ? *encoded : std::vector<std::uint8_t>{};
}

QQuickItem* visual(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) {
        return item;
    }
    for (auto* child : item->childItems()) {
        if (auto* result = visual(child, name)) {
            return result;
        }
    }
    return nullptr;
}

struct Rig {
    DocumentSession session;
    StudioController studio{session};
    HistoryController history{studio};
    ActionController actions{studio};
    EditController editor{studio};
    FileController files{studio, &actions};
    ViewController view{studio, {}};
    ThreadController threads{studio, {}};
    AnalysisController analysis{studio, view, {}};

    void fixture() {
        auto project = project_ops::create_empty_project({});
        QVERIFY(project.has_value());
        session.replaceProject(std::move(*project), true);
        QVERIFY(session.applyBatch(batchAddRect({-15, 0}, 12, 8), "Left rectangle").committed);
        QVERIFY(session.applyBatch(batchAddRect({15, 0}, 12, 8), "Right rectangle").committed);
        auto base = session.project();
        session.replaceProject(std::move(base), true);
        QVERIFY(!dst(session).empty());
        studio.selectObject(QString::number(session.project().embroidery_objects.front().id.value));
    }
};
} // namespace

class StudioHistoryTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        QQuickStyle::setStyle(QStringLiteral("Basic"));
        qmlRegisterType<GpuCanvas>("OpenStitch.Studio", 1, 0, "GpuCanvas");
    }

    void jumpRestoresMachineBytesAndSavedStateThroughQml() {
        Rig rig;
        rig.fixture();
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto original = dst(rig.session);
        QVERIFY(rig.studio.moveSelection(2, 0));
        const auto saved = dst(rig.session);
        QVERIFY(saved != original);
        const auto path = directory.filePath(QStringLiteral("history.osp"));
        QVERIFY(rig.studio.saveProjectAs(QUrl::fromLocalFile(path)));
        QCOMPARE(rig.history.savedIndex(), 1);
        QVERIFY(!rig.history.dirty());
        QVERIFY(rig.studio.moveSelection(0, 3));
        const auto second = dst(rig.session);
        QVERIFY(second != saved);
        QVERIFY(rig.editor.deleteSelection());
        const auto deleted = dst(rig.session);
        QCOMPARE(rig.history.currentIndex(), 3);

        QStringList warnings;
        QQmlApplicationEngine engine;
        connect(&engine, &QQmlApplicationEngine::warnings, this,
                [&warnings](const QList<QQmlError>& errors) {
                    for (const auto& error : errors) {
                        warnings.push_back(error.toString());
                    }
                });
        engine.rootContext()->setContextProperty(QStringLiteral("studio"), &rig.studio);
        engine.rootContext()->setContextProperty(QStringLiteral("history"), &rig.history);
        engine.rootContext()->setContextProperty(QStringLiteral("actions"), &rig.actions);
        engine.rootContext()->setContextProperty(QStringLiteral("editor"), &rig.editor);
        engine.rootContext()->setContextProperty(QStringLiteral("files"), &rig.files);
        engine.rootContext()->setContextProperty(QStringLiteral("view"), &rig.view);
        engine.rootContext()->setContextProperty(QStringLiteral("threads"), &rig.threads);
        engine.rootContext()->setContextProperty(QStringLiteral("analysis"), &rig.analysis);
        engine.load(QUrl(QStringLiteral("qrc:/studio/qml/Main.qml")));
        QVERIFY2(!engine.rootObjects().isEmpty(), qPrintable(warnings.join('\n')));
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto* toggle = visual(window->contentItem(), QStringLiteral("historyToggle"));
        QVERIFY(toggle);
        // Le nouvel hôte utilise des onglets (SpaceHost) au lieu de l’ancienne barre.
        auto* spaceTabs = visual(window->contentItem(), QStringLiteral("spaceTabs"));
        QVERIFY(spaceTabs);
        QTRY_VERIFY(spaceTabs->width() > 0);
        QVERIFY(!toggle->mapRectToScene(toggle->boundingRect())
                     .intersects(spaceTabs->mapRectToScene(spaceTabs->boundingRect())));
        // QA-STUDIO-001 SPACE-020: the toggle used to float over the canvas with hard-coded
        // margins and covered the tool rails; it must stay in the header, above the space tabs,
        // and never over the space content (SpaceHost).
        // Depuis le parcours en étapes, les onglets vivent dans l'en-tête à côté du bouton : la
        // garde porte donc sur l'en-tête lui-même.
        auto* header = visual(window->contentItem(), QStringLiteral("studioHeader"));
        QVERIFY(header);
        const auto headerRect = header->mapRectToScene(header->boundingRect());
        QVERIFY(headerRect.contains(toggle->mapRectToScene(toggle->boundingRect())));
        QVERIFY(headerRect.contains(spaceTabs->mapRectToScene(spaceTabs->boundingRect())));
        QTest::mouseClick(
            window, Qt::LeftButton, {},
            toggle->mapToScene(QPointF(toggle->width() / 2, toggle->height() / 2)).toPoint());
        QTRY_VERIFY(visual(window->contentItem(), QStringLiteral("historyStep_0")) &&
                    visual(window->contentItem(), QStringLiteral("historyStep_0"))->isVisible());
        const auto clickStep = [window](int index) {
            auto* step = visual(window->contentItem(), QStringLiteral("historyStep_%1").arg(index));
            if (!step || !step->isVisible())
                return false;
            QTest::mouseClick(
                window, Qt::LeftButton, {},
                step->mapToScene(QPointF(step->width() / 2, step->height() / 2)).toPoint());
            return true;
        };
        const auto beforeJump = rig.session.revision();
        QVERIFY(clickStep(0));
        QCOMPARE(dst(rig.session), original);
        QVERIFY(rig.history.dirty());
        QVERIFY(rig.session.revision() > beforeJump);
        QVERIFY(clickStep(1));
        QCOMPARE(dst(rig.session), saved);
        QVERIFY(!rig.history.dirty());
        QVERIFY(rig.history.entries()[1].toMap()[QStringLiteral("saved")].toBool());
        QVERIFY(clickStep(2));
        QCOMPARE(dst(rig.session), second);
        QVERIFY(clickStep(3));
        QCOMPARE(dst(rig.session), deleted);
        QVERIFY(rig.session.selection().targets().empty());
        auto loaded = project_io::load_project(std::filesystem::path(path.toStdWString()));
        QVERIFY(loaded.has_value());
        rig.session.replaceProject(std::move(*loaded), true);
        QCOMPARE(dst(rig.session), saved);
        QCOMPARE(rig.history.currentIndex(), 0);
        QCOMPARE(rig.history.entries().size(), 1);
        QVERIFY(!rig.history.dirty());
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

    // PERF-005 / PERF-021 : une édition de broderie lance UNE reconstruction de scène ;
    // l'annulation, le rétablissement et le saut dans l'historique aussi ; une sélection ou un
    // simple enregistrement (même révision) n'en lancent aucune.
    // Check-up V1 : « Enregistrer » sortait de l'en-tête (coupé au bord droit) dès que le
    // document était modifié et la fenêtre plus étroite que 1440 px. À chaque largeur, chaque
    // bouton visible de l'en-tête doit tenir dedans, sans chevaucher ses voisins.
    void headerButtonsStayInsideTheHeaderAtEveryWidth() {
        Rig rig;
        rig.fixture();
        QVERIFY(rig.studio.moveSelection(2, 0)); // document modifié : pastille « non enregistré »
        QVERIFY(rig.history.dirty());

        QStringList warnings;
        QQmlApplicationEngine engine;
        connect(&engine, &QQmlApplicationEngine::warnings, this,
                [&warnings](const QList<QQmlError>& errors) {
                    for (const auto& error : errors) {
                        warnings.push_back(error.toString());
                    }
                });
        engine.rootContext()->setContextProperty(QStringLiteral("studio"), &rig.studio);
        engine.rootContext()->setContextProperty(QStringLiteral("history"), &rig.history);
        engine.rootContext()->setContextProperty(QStringLiteral("actions"), &rig.actions);
        engine.rootContext()->setContextProperty(QStringLiteral("editor"), &rig.editor);
        engine.rootContext()->setContextProperty(QStringLiteral("files"), &rig.files);
        engine.rootContext()->setContextProperty(QStringLiteral("view"), &rig.view);
        engine.rootContext()->setContextProperty(QStringLiteral("threads"), &rig.threads);
        engine.rootContext()->setContextProperty(QStringLiteral("analysis"), &rig.analysis);
        engine.load(QUrl(QStringLiteral("qrc:/studio/qml/Main.qml")));
        QVERIFY2(!engine.rootObjects().isEmpty(), qPrintable(warnings.join('\n')));
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
        QVERIFY(window);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));

        const QStringList names{
            QStringLiteral("hoopButton"),        QStringLiteral("undoButton"),
            QStringLiteral("redoButton"),        QStringLiteral("historyToggle"),
            QStringLiteral("fileMenuButton"),    QStringLiteral("panelsMenuButton"),
            QStringLiteral("openProjectButton"), QStringLiteral("paletteButton"),
            QStringLiteral("companionButton"),   QStringLiteral("prefsButton"),
            QStringLiteral("helpButton"),        QStringLiteral("saveProjectButton")};
        for (const int width :
             {1000, 1100, 1180, 1280, 1366, 1399, 1400, 1440, 1559, 1560, 1600, 1920}) {
            window->resize(width, 820);
            QTRY_COMPARE(window->width(), width);
            // Dispositions recalculées (les paliers compact/large changent les libellés au vol).
            QTest::qWait(100);
            QCoreApplication::processEvents();
            auto* header = visual(window->contentItem(), QStringLiteral("studioHeader"));
            QVERIFY(header);
            const auto headerRect =
                header->mapRectToScene(header->boundingRect()).adjusted(-0.5, -0.5, 0.5, 0.5);
            QVERIFY2(headerRect.right() <= width + 0.5,
                     qPrintable(QStringLiteral("largeur %1").arg(width)));
            std::vector<std::pair<QString, QRectF>> shown;
            for (const auto& name : names) {
                auto* item = visual(window->contentItem(), name);
                if (!item || !item->isVisible() || item->width() <= 0) {
                    continue;
                }
                const auto rect = item->mapRectToScene(item->boundingRect());
                QVERIFY2(headerRect.contains(rect),
                         qPrintable(QStringLiteral(
                                        "%1 hors de l'en-tête à %2 px : [%3, %4] hors de [%5, %6]")
                                        .arg(name)
                                        .arg(width)
                                        .arg(rect.left())
                                        .arg(rect.right())
                                        .arg(headerRect.left())
                                        .arg(headerRect.right())));
                for (const auto& [other, otherRect] : shown) {
                    QVERIFY2(
                        !rect.adjusted(0.5, 0.5, -0.5, -0.5).intersects(otherRect),
                        qPrintable(
                            QStringLiteral("%1 chevauche %2 à %3 px").arg(name, other).arg(width)));
                }
                shown.emplace_back(name, rect);
            }
            const auto save = std::find_if(shown.begin(), shown.end(), [](const auto& entry) {
                return entry.first == QStringLiteral("saveProjectButton");
            });
            QVERIFY2(save != shown.end(),
                     qPrintable(QStringLiteral("Enregistrer absent à %1 px").arg(width)));
        }
    }

    void sceneRebuildsExactlyOncePerGeometryChange() {
        Rig rig;
        rig.fixture();
        QTRY_VERIFY_WITH_TIMEOUT(!rig.studio.busy(), 15'000);
        int builds = rig.studio.sceneBuildCount();
        const auto settle = [&rig] { QTRY_VERIFY_WITH_TIMEOUT(!rig.studio.busy(), 15'000); };

        // Sans effet sur la géométrie : aucune reconstruction.
        rig.studio.selectObject(
            QString::number(rig.session.project().embroidery_objects.back().id.value));
        rig.session.markSaved();
        rig.studio.selectObject(
            QString::number(rig.session.project().embroidery_objects.front().id.value));
        QCOMPARE(rig.studio.sceneBuildCount(), builds);

        QVERIFY(rig.studio.moveSelection(2, 0)); // édition de broderie
        settle();
        QCOMPARE(rig.studio.sceneBuildCount(), ++builds);
        QVERIFY(rig.session.undo()); // annulation d'une édition de broderie
        settle();
        QCOMPARE(rig.studio.sceneBuildCount(), ++builds);
        QVERIFY(rig.session.redo());
        settle();
        QCOMPARE(rig.studio.sceneBuildCount(), ++builds);
        QVERIFY(rig.studio.moveSelection(0, 3));
        settle();
        ++builds;
        QVERIFY(rig.history.jumpTo(0)); // plusieurs étapes d'un coup : une seule reconstruction
        settle();
        QCOMPARE(rig.studio.sceneBuildCount(), ++builds);
    }

    void invalidAndUnchangedJumpsPreserveRevisionAndHistory() {
        Rig rig;
        rig.fixture();
        QVERIFY(rig.studio.moveSelection(2, 0));
        QVERIFY(rig.studio.moveSelection(0, 3));
        const auto sequence = dst(rig.session);
        const auto revision = rig.session.revision();
        QSignalSpy changes(&rig.history, &HistoryController::changed);
        QVERIFY(!rig.history.jumpTo(-1));
        QVERIFY(!rig.history.jumpTo(3));
        QVERIFY(rig.history.jumpTo(2));
        QCOMPARE(rig.session.revision(), revision);
        QCOMPARE(dst(rig.session), sequence);
        QCOMPARE(changes.size(), 0);
        QVERIFY(rig.history.jumpTo(0));
        QCOMPARE(changes.size(), 1); // one final-state notification, no intermediate rebuilds
        QCOMPARE(rig.session.revision(), revision + 1);
        QCOMPARE(rig.history.entries().size(), 3);
        QCOMPARE(rig.history.entries()[1].toMap()[QStringLiteral("future")].toBool(), true);
    }

    void divergentEditsInvalidateSavedMarkerAndSelectionIsPruned() {
        Rig rig;
        rig.fixture();
        QVERIFY(rig.studio.moveSelection(1, 0));
        rig.session.markSaved();
        QCOMPARE(rig.history.savedIndex(), 1);
        QVERIFY(rig.history.jumpTo(0));
        QVERIFY(rig.studio.moveSelection(0, 1));
        QCOMPARE(rig.history.savedIndex(), -1);
        QVERIFY(rig.history.dirty());
        QVERIFY(!rig.session.canRedo());
        QVERIFY(rig.session.applyBatch(batchAddRect({0, 20}, 5, 5), "New rectangle").committed);
        rig.studio.selectObject(
            QString::number(rig.session.project().embroidery_objects.back().id.value));
        QVERIFY(!rig.session.selection().targets().empty());
        QVERIFY(rig.history.jumpTo(0));
        QVERIFY(rig.session.selection().targets().empty());
        QVERIFY(rig.history.jumpTo(2));
        QVERIFY(rig.session.selection().targets().empty());
        rig.session.markSaved();
        QVERIFY(!rig.history.dirty());
        QCOMPARE(rig.history.savedIndex(), 2);
    }

    void coalescedParameterEditsStayOneLogicalHistoryStep() {
        Rig rig;
        rig.fixture();
        const auto original = dst(rig.session);
        const auto object = rig.session.project().embroidery_objects.front();
        auto params = object.params;
        auto* fill = std::get_if<document::TatamiParams>(&params);
        QVERIFY(fill);
        fill->row_spacing = Micrometers{500};
        rig.session.execute(
            std::make_unique<commands::SetStitchParamsCommand>(object.id, params, "row spacing"));
        fill->row_spacing = Micrometers{650};
        rig.session.execute(
            std::make_unique<commands::SetStitchParamsCommand>(object.id, params, "row spacing"));
        QCOMPARE(rig.history.currentIndex(), 1);
        QCOMPARE(rig.history.entries().size(), 2);
        const auto modified = dst(rig.session);
        QVERIFY(modified != original);
        QVERIFY(rig.history.jumpTo(0));
        QCOMPARE(dst(rig.session), original);
        QVERIFY(rig.history.jumpTo(1));
        QCOMPARE(dst(rig.session), modified);
        rig.session.markSaved();
        fill->row_spacing = Micrometers{800};
        rig.session.execute(
            std::make_unique<commands::SetStitchParamsCommand>(object.id, params, "row spacing"));
        QCOMPARE(rig.history.currentIndex(), 2);
        QCOMPARE(rig.history.savedIndex(), 1);
    }
};

QTEST_MAIN(StudioHistoryTest)
#include "test_studio_history.moc"
