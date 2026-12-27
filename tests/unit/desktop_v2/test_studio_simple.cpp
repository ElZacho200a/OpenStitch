// SPDX-License-Identifier: Apache-2.0
// Mode Simple (UX-NOVICE-01) : le parcours complet d'un débutant dans la vraie fenêtre, avec les
// vrais contrôleurs. Image -> création en un clic -> retouche -> texte -> lecture, et les garanties
// qui vont avec : une étape d'annulation, rien d'écrasé sans accord, réglages Expert intacts.
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlError>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <cmath>
#include <filesystem>
#include <memory>

#include "action_controller.hpp"
#include "colour_plan_controller.hpp"
#include "edit_controller.hpp"
#include "file_controller.hpp"
#include "gpu_canvas.hpp"
#include "image_controller.hpp"
#include "image_space_controller.hpp"
#include "inspector_controller.hpp"
#include "preferences_controller.hpp"
#include "region_controller.hpp"
#include "studio_controller.hpp"
#include "thread_controller.hpp"
#include "tool_controller.hpp"
#include "vector_controller.hpp"
#include "view_controller.hpp"

using namespace openstitch;
using namespace openstitch::desktop_v2;
using namespace openstitch::desktop_v2::studio;

namespace {

QString writeBlocks(const QString& dir, const QString& name = QStringLiteral("blocs.png")) {
    QImage img(160, 120, QImage::Format_RGB32);
    QPainter painter(&img);
    painter.fillRect(0, 0, 80, 60, QColor(200, 30, 40));
    painter.fillRect(80, 0, 80, 60, QColor(30, 160, 60));
    painter.fillRect(0, 60, 80, 60, QColor(40, 60, 200));
    painter.fillRect(80, 60, 80, 60, QColor(240, 220, 40));
    painter.end();
    const QString path = dir + QLatin1Char('/') + name;
    img.save(path);
    return path;
}

// Un carré bicolore au milieu d'une grande feuille blanche.
QString writeSheet(const QString& dir) {
    QImage img(300, 400, QImage::Format_RGB32);
    img.fill(Qt::white);
    QPainter painter(&img);
    painter.fillRect(100, 150, 50, 100, QColor(200, 30, 40));
    painter.fillRect(150, 150, 50, 100, QColor(30, 60, 200));
    painter.end();
    const QString path = dir + QStringLiteral("/feuille.png");
    img.save(path);
    return path;
}

// L'élément visible d'abord : l'accueil et le panneau proposent tous deux les formes.
QQuickItem* findVisual(QQuickItem* item, const QString& name) {
    if (item->objectName() == name) {
        return item;
    }
    QQuickItem* hidden = nullptr;
    for (auto* child : item->childItems()) {
        if (auto* found = findVisual(child, name)) {
            if (found->isVisible()) {
                return found;
            }
            hidden = hidden ? hidden : found;
        }
    }
    return hidden;
}

struct Rig {
    DocumentSession session;
    StudioController studio{session};
    ActionController actions{studio};
    EditController editor{studio};
    QTemporaryDir dir;
    std::filesystem::path cfg{dir.path().toStdWString()};
    PreferencesController prefs{cfg};
    FileController files{studio, &actions, dir.path()};
    InspectorController inspector{studio};
    ToolController tools{studio};
    VectorController vectors{studio};
    ViewController view{studio, cfg};
    ThreadController threads{studio, cfg};
    ImageController images{studio};
    ImageSpaceController imageSpace{studio, images};
    RegionController regions{studio, images};
    ColourPlanController plan{studio, images, imageSpace};
    QQmlApplicationEngine engine;
    QStringList warnings;
    QQuickWindow* window{nullptr};

    [[nodiscard]] QQuickItem* named(const char* name) const {
        return findVisual(window->contentItem(), QString::fromLatin1(name));
    }
    [[nodiscard]] bool shown(const char* name) const {
        const auto* item = named(name);
        return item != nullptr && item->isVisible();
    }
    [[nodiscard]] bool ready(const char* name) const {
        const auto* item = named(name);
        return item != nullptr && item->isVisible() && item->isEnabled();
    }
    // Clic dès que l'utilisateur le pourrait : bouton visible et actif. (QTRY_VERIFY réévalue son
    // expression : il cliquerait deux fois.)
    [[nodiscard]] bool press(const char* name) const {
        return QTest::qWaitFor([&] { return ready(name); }, 5'000) &&
               QMetaObject::invokeMethod(named(name), "click");
    }
    [[nodiscard]] QQuickItem* space() const { return named("simpleSpace"); }
    [[nodiscard]] GpuCanvas* canvas() const {
        return window->findChild<GpuCanvas*>(QStringLiteral("simpleCanvas"));
    }
    [[nodiscard]] std::size_t steps() const { return session.undoNames().size(); }
    [[nodiscard]] std::size_t objects() const {
        return session.project().embroidery_objects.size();
    }
    [[nodiscard]] bool settled() const {
        return !studio.busy() && !files.busy() && !images.busy() && !regions.busy() &&
               !plan.busy() &&
               (objects() == 0 ||
                (studio.scene() && studio.scene()->revision == session.revision()));
    }
};

} // namespace

class StudioSimpleTest : public QObject {
    Q_OBJECT
private:
    void open(Rig& rig) {
        connect(&rig.engine, &QQmlApplicationEngine::warnings, this,
                [&rig](const QList<QQmlError>& errors) {
                    for (const auto& e : errors) {
                        rig.warnings.push_back(e.toString());
                    }
                });
        rig.prefs.setExperienceMode(QStringLiteral("simple"));
        rig.engine.addImageProvider(QStringLiteral("prepare"), rig.images.createProvider());
        auto* ctx = rig.engine.rootContext();
        ctx->setContextProperty(QStringLiteral("studio"), &rig.studio);
        ctx->setContextProperty(QStringLiteral("actions"), &rig.actions);
        ctx->setContextProperty(QStringLiteral("editor"), &rig.editor);
        ctx->setContextProperty(QStringLiteral("prefs"), &rig.prefs);
        ctx->setContextProperty(QStringLiteral("files"), &rig.files);
        ctx->setContextProperty(QStringLiteral("inspector"), &rig.inspector);
        ctx->setContextProperty(QStringLiteral("tools"), &rig.tools);
        ctx->setContextProperty(QStringLiteral("vectors"), &rig.vectors);
        ctx->setContextProperty(QStringLiteral("view"), &rig.view);
        ctx->setContextProperty(QStringLiteral("threads"), &rig.threads);
        ctx->setContextProperty(QStringLiteral("imageTools"), &rig.images);
        ctx->setContextProperty(QStringLiteral("imageSpace"), &rig.imageSpace);
        ctx->setContextProperty(QStringLiteral("regionTools"), &rig.regions);
        ctx->setContextProperty(QStringLiteral("colourPlan"), &rig.plan);
        rig.engine.load(QUrl(QStringLiteral("qrc:/studio/qml/Main.qml")));
        QVERIFY2(!rig.engine.rootObjects().isEmpty(), qPrintable(rig.warnings.join('\n')));
        rig.window = qobject_cast<QQuickWindow*>(rig.engine.rootObjects().front());
        QVERIFY(rig.window);
        QTRY_VERIFY_WITH_TIMEOUT(rig.window->isExposed(), 5'000);
        QTRY_VERIFY_WITH_TIMEOUT(rig.space() != nullptr && rig.canvas() != nullptr, 5'000);
    }
    void openImage(Rig& rig) {
        rig.files.openPath(writeBlocks(rig.dir.path()));
        QTRY_VERIFY_WITH_TIMEOUT(rig.imageSpace.hasImage() && rig.settled(), 20'000);
        QTRY_VERIFY(rig.shown("simpleCreateButton"));
    }
    void create(Rig& rig) {
        QVERIFY(rig.press("simpleCreateButton"));
        QTRY_VERIFY_WITH_TIMEOUT(rig.objects() > 0 && rig.settled(), 60'000);
        QTRY_VERIFY(rig.shown("simpleDesignPanel"));
    }
    void addText(Rig& rig, const QString& text) {
        QVERIFY(QMetaObject::invokeMethod(rig.space(), "addText"));
        auto* editor = rig.window->findChild<QQuickItem*>(QStringLiteral("textCanvasEditor"));
        auto* input = rig.window->findChild<QQuickItem*>(QStringLiteral("textCanvasInput"));
        QVERIFY(editor && input && editor->isVisible());
        input->setProperty("text", text);
        QVERIFY(QMetaObject::invokeMethod(editor, "apply"));
        QVERIFY2(!editor->isVisible(), qPrintable(editor->property("error").toString()));
        QTRY_VERIFY_WITH_TIMEOUT(rig.settled(), 20'000);
    }
    static void noWarnings(const Rig& rig) {
        QVERIFY2(rig.warnings.isEmpty(), qPrintable(rig.warnings.join('\n')));
    }

private slots:
    void initTestCase() {
        QStandardPaths::setTestModeEnabled(true);
        QQuickStyle::setStyle(QStringLiteral("Basic"));
        QQuickWindow::setSceneGraphBackend(QStringLiteral("software"));
        qmlRegisterType<GpuCanvas>("OpenStitch.Studio", 1, 0, "GpuCanvas");
        qmlRegisterUncreatableType<StudioController>("OpenStitch.Studio", 1, 0, "StudioController",
                                                     QStringLiteral("Provided by the application"));
    }

    void emptyDocumentOffersThreeStarts() {
        Rig rig;
        open(rig);
        for (const auto* name :
             {"simpleImportImageButton", "simpleStartTextButton", "simpleEmptyOpenButton"}) {
            QVERIFY2(rig.shown(name) && rig.named(name)->isEnabled(), name);
        }
        QVERIFY(!rig.shown("simpleInspector"));
        QVERIFY(!rig.shown("simpleExportButton"));
        noWarnings(rig);
    }

    void imageBecomesEmbroideryInOneUndoStep() {
        Rig rig;
        open(rig);
        openImage(rig);
        QVERIFY(rig.space()->property("showSource").toBool());
        QVERIFY(!rig.named("simpleExportButton")->isEnabled());
        const auto before = rig.steps();
        create(rig);
        QCOMPARE(rig.steps(), before + 1);
        QVERIFY(!rig.space()->property("showSource").toBool()); // le résultat est montré
        QVERIFY(rig.named("simpleExportButton")->isEnabled());
        // Résumé lisible et palette fidèle au document.
        QTRY_VERIFY(rig.view.stitchCount() > 0);
        QVERIFY(rig.view.sewingSeconds() > 0.0);
        QVERIFY(rig.view.designSize().value(QStringLiteral("widthMm")).toDouble() > 0.0);
        QVERIFY(rig.threads.entries().size() >= 3);
        QVERIFY(rig.shown("simpleThread0"));
        rig.studio.undo();
        QTRY_VERIFY(rig.settled());
        QCOMPARE(rig.objects(), std::size_t{0});
        QTRY_VERIFY(rig.shown("simpleCreateButton")); // retour à l'image, prêt à recommencer
        noWarnings(rig);
    }

    // Par la boîte de fichiers et par la liste typée d'un dépôt, comme dans l'application : Qt
    // vidait les adresses en route (« Image locale non prise en charge : »).
    void imagePickedInTheDialogBecomesEmbroidery() {
        Rig rig;
        open(rig);
        const auto picked =
            QUrl::fromLocalFile(writeBlocks(rig.dir.path(), QStringLiteral("mon été.png")));
        auto* dialog = rig.window->findChild<QObject*>(QStringLiteral("importImagesDialog"));
        QVERIFY(dialog != nullptr);
        QVERIFY(dialog->setProperty("selectedFile", picked));
        QCOMPARE(dialog->property("selectedFiles").value<QList<QUrl>>(), QList<QUrl>{picked});
        QVERIFY(QMetaObject::invokeMethod(dialog, "accepted"));
        QTRY_VERIFY_WITH_TIMEOUT(rig.imageSpace.hasImage() && rig.settled(), 20'000);
        QVERIFY2(!rig.files.messageIsError(), qPrintable(rig.files.message()));
        QTRY_VERIFY(rig.shown("simpleCreateButton"));
        create(rig);
        QCOMPARE(rig.objects(), std::size_t{4});
        noWarnings(rig);
    }

    void droppedImageOpens() {
        Rig rig;
        open(rig);
        QQmlComponent component(&rig.engine);
        component.setData("import QtQuick\nQtObject { property list<url> urls\n"
                          "function drop(u) { urls = [u]; files.openDropped(urls) } }",
                          QUrl());
        const std::unique_ptr<QObject> source(component.create(rig.engine.rootContext()));
        QVERIFY2(source != nullptr, qPrintable(component.errorString()));
        const QVariant picked = QUrl::fromLocalFile(writeBlocks(rig.dir.path()));
        QVERIFY(QMetaObject::invokeMethod(source.get(), "drop", Q_ARG(QVariant, picked)));
        QTRY_VERIFY_WITH_TIMEOUT(rig.imageSpace.hasImage() && rig.settled(), 20'000);
        QTRY_VERIFY(rig.shown("simpleCreateButton"));
        noWarnings(rig);
    }

    void detailLevelsComeFromTheEngine() {
        Rig rig;
        open(rig);
        openImage(rig);
        QCOMPARE(rig.space()->property("detailLevels").toList().size(), 3);
        QVERIFY(rig.press("simpleDetail_simple"));
        QCOMPARE(rig.space()->property("detailLevel").toString(), QStringLiteral("simple"));
        create(rig);
        QVERIFY(rig.threads.entries().size() <= 5);
        noWarnings(rig);
    }

    // Le déroulé complet : couleurs proposées, rôle changé, retour, réunion, création.
    void coloursAreChosenBeforeCreating() {
        Rig rig;
        open(rig);
        rig.files.openPath(writeSheet(rig.dir.path()));
        QTRY_VERIFY_WITH_TIMEOUT(rig.imageSpace.hasImage() && rig.settled(), 20'000);
        const double height = rig.imageSpace.property("imageHeightMm").toDouble();
        const auto steps = rig.steps();
        QVERIFY(rig.press("simpleColoursButton"));
        QTRY_VERIFY_WITH_TIMEOUT(rig.plan.ready() && rig.settled(), 30'000);
        QTRY_VERIFY(rig.shown("simpleColourPanel"));
        QVERIFY(rig.shown("simplePlanPreview"));
        QCOMPARE(rig.objects(), std::size_t{0});
        // La feuille blanche ne compte plus dans la taille demandée ; une seule étape, annulable.
        QCOMPARE(rig.steps(), steps + 1);
        QVERIFY(rig.imageSpace.property("imageHeightMm").toDouble() <= height + 0.5);
        QVERIFY(rig.imageSpace.imageWidthPx() < 130);
        QCOMPARE(rig.plan.sewnCount(), 2);

        const auto rankOf = [&](const QString& role) {
            for (const auto& row : rig.plan.rows()) {
                if (row.toMap().value(QStringLiteral("role")).toString() == role) {
                    return row.toMap().value(QStringLiteral("rank")).toInt();
                }
            }
            return -1;
        };
        const int first = rankOf(QStringLiteral("fill"));
        QVERIFY(first >= 0);
        rig.plan.setRole(first, QStringLiteral("omit"));
        QCOMPARE(rig.plan.sewnCount(), 1);
        QVERIFY(rig.press("simpleColoursBack"));
        QTRY_VERIFY(rig.shown("simpleCreatePanel"));
        QVERIFY(rig.press("simpleColoursButton")); // le choix est toujours là
        QTRY_VERIFY(rig.shown("simpleColourPanel"));
        QCOMPARE(rig.plan.sewnCount(), 1);

        create(rig);
        QCOMPARE(rig.steps(), steps + 2);
        QCOMPARE(rig.threads.entries().size(), 1);
        // La taille vient de la simulation, prête un peu après la scène.
        QTRY_VERIFY(rig.view.designSize().value(QStringLiteral("heightMm")).toDouble() > 0.0);
        noWarnings(rig);
    }

    void coloursMergeSeparateAndHighlight() {
        Rig rig;
        open(rig);
        openImage(rig);
        QVERIFY(!rig.plan.prepare(QStringLiteral("standard")));
        QTRY_VERIFY_WITH_TIMEOUT(rig.plan.ready(), 30'000);
        const int sewn = rig.plan.sewnCount();
        QVERIFY(sewn >= 3);
        const auto rank = [&](int i) {
            return rig.plan.rows().at(i).toMap().value(QStringLiteral("rank")).toInt();
        };
        const int a = rank(0);
        const int b = rank(1);
        rig.plan.mergeInto(a, b);
        QCOMPARE(rig.plan.sewnCount(), sewn - 1);
        QCOMPARE(rig.plan.rows().size(), qsizetype{sewn} - 1);
        rig.plan.mergeInto(b, a); // cible déjà réunie : refusé
        QCOMPARE(rig.plan.sewnCount(), sewn - 1);
        rig.plan.separate(a);
        QCOMPARE(rig.plan.sewnCount(), sewn);
        const int revision = rig.plan.revision();
        rig.plan.setHighlighted(a);
        QVERIFY(rig.plan.revision() > revision);
        rig.plan.setHighlighted(99);
        QCOMPARE(rig.plan.highlighted(), -1);
        rig.plan.setColour(a, QStringLiteral("pas une couleur"));
        QVERIFY(rig.plan.rows().at(0).toMap().value(QStringLiteral("hex")).toString() !=
                QStringLiteral("#000000"));
        // Déjà prêt : rien à recalculer. Une autre taille périme le plan.
        QVERIFY(rig.plan.prepare(QStringLiteral("standard")));
        QVERIFY(rig.imageSpace.setImageWidthMm(50.0).isEmpty());
        QVERIFY(!rig.plan.ready());
    }

    void recreatingAsksFirstAndKeepsTexts() {
        Rig rig;
        open(rig);
        openImage(rig);
        create(rig);
        addText(rig, QStringLiteral("Lou"));
        QCOMPARE(rig.session.project().text_objects.size(), std::size_t{1});
        rig.studio.clearSelection();
        QVERIFY(rig.threads.recolorThread(0, QStringLiteral("#123456")));
        QTRY_VERIFY(rig.settled());

        QVERIFY(rig.press("simpleSourceButton"));
        QTRY_VERIFY(rig.shown("simpleCreateButton"));
        const auto revision = rig.session.revision();
        const auto steps = rig.steps();
        QVERIFY(rig.press("simpleCreateButton"));
        QTRY_VERIFY(rig.shown("simpleCreateConfirm"));
        QVERIFY(!rig.regions.busy());
        QCOMPARE(rig.session.revision(), revision); // rien n'a bougé avant l'accord
        QVERIFY(rig.press("simpleConfirmNo"));
        QTRY_VERIFY(!rig.space()->property("showSource").toBool());
        QCOMPARE(rig.session.revision(), revision);

        QVERIFY(rig.press("simpleSourceButton"));
        QTRY_VERIFY(rig.shown("simpleCreateButton"));
        QVERIFY(rig.press("simpleCreateButton"));
        QVERIFY(rig.press("simpleConfirmYes"));
        QTRY_VERIFY_WITH_TIMEOUT(rig.steps() == steps + 1 && rig.settled(), 60'000);
        QCOMPARE(rig.session.project().text_objects.size(), std::size_t{1});
        const auto owner = rig.session.project().text_objects.front().id;
        std::size_t letters = 0;
        for (const auto& object : rig.session.project().embroidery_objects) {
            const auto* shape = rig.session.project().findObject(object.source_vector);
            letters += shape && shape->text_owner == owner ? 1 : 0;
        }
        QVERIFY(letters >= 3); // le prénom est toujours brodé
        noWarnings(rig);
    }

    void cancellingLeavesTheDocumentUntouched() {
        Rig rig;
        open(rig);
        openImage(rig);
        const auto revision = rig.session.revision();
        const auto steps = rig.steps();
        QVERIFY(rig.press("simpleCreateButton"));
        QVERIFY(rig.plan.busy() || rig.regions.busy());
        QVERIFY(rig.shown("simpleCreateProgress"));
        QVERIFY(rig.press("simpleCancelCreate"));
        QTRY_VERIFY_WITH_TIMEOUT(!rig.plan.busy() && !rig.regions.busy(), 30'000);
        QTest::qWait(100);
        QCOMPARE(rig.session.revision(), revision);
        QCOMPARE(rig.steps(), steps);
        QCOMPARE(rig.objects(), std::size_t{0});
        QCOMPARE(rig.space()->property("createError").toString(), QString());
        create(rig); // et l'on peut relancer
        noWarnings(rig);
    }

    void imageSizeIsCheckedAgainstTheHoop() {
        Rig rig;
        open(rig);
        openImage(rig);
        auto* panel = rig.named("simpleCreatePanel");
        QVERIFY(panel);
        QVariant ok;
        const auto resize = [&](const QString& value) {
            QMetaObject::invokeMethod(panel, "resize", Q_RETURN_ARG(QVariant, ok),
                                      Q_ARG(QVariant, QStringLiteral("width")),
                                      Q_ARG(QVariant, value));
        };
        resize(QStringLiteral("abc"));
        QVERIFY(!ok.toBool());
        QVERIFY(!panel->property("sizeError").toString().isEmpty());
        resize(QStringLiteral("300"));
        QVERIFY(ok.toBool());
        QVERIFY(std::abs(rig.imageSpace.property("imageWidthMm").toDouble() - 300.0) < 0.5);
        QTRY_VERIFY(rig.shown("simpleImageTooLarge"));
        QVERIFY(rig.press("simpleFitToHoopButton"));
        QTRY_VERIFY(!rig.shown("simpleImageTooLarge"));
        const auto hoop = rig.files.currentHoop();
        QVERIFY(rig.imageSpace.property("imageWidthMm").toDouble() <=
                hoop.value(QStringLiteral("widthMm")).toDouble() + 0.5);
        noWarnings(rig);
    }

    void oversizedDesignShrinksInOneStep() {
        Rig rig;
        open(rig);
        openImage(rig);
        QVERIFY(rig.imageSpace.setImageWidthMm(240.0).isEmpty());
        create(rig);
        QTRY_VERIFY(rig.shown("simpleHoopWarning"));
        const auto steps = rig.steps();
        QVERIFY(rig.press("simpleShrinkButton"));
        QTRY_VERIFY_WITH_TIMEOUT(rig.steps() == steps + 1 && rig.settled(), 20'000);
        QTRY_VERIFY(rig.files.designHoopWarning().isEmpty());
        QVERIFY(!rig.shown("simpleHoopWarning"));
        QVERIFY(!rig.studio.hasSelection());
        noWarnings(rig);
    }

    void textStartsADesignAndStaysEditable() {
        Rig rig;
        open(rig);
        addText(rig, QStringLiteral("Zoé"));
        QCOMPARE(rig.steps(), std::size_t{1});
        QCOMPARE(rig.session.project().text_objects.size(), std::size_t{1});
        QVERIFY(rig.objects() >= 3);
        QTRY_VERIFY(rig.shown("simpleEditTextButton")); // sélectionné dès sa création
        // Centré dans le cadre, sans rien régler.
        QVERIFY(std::abs(rig.editor.selectionBox().value(QStringLiteral("cx")).toDouble()) < 2.0);
        QVERIFY(rig.press("simpleEditTextButton"));
        auto* input = rig.window->findChild<QQuickItem*>(QStringLiteral("textCanvasInput"));
        QVERIFY(input && input->isVisible());
        QCOMPARE(input->property("text").toString(), QStringLiteral("Zoé"));
        noWarnings(rig);
    }

    void presetShapesAreCentredSelectedAndUndoable() {
        Rig rig;
        open(rig);
        const auto hoop = rig.files.currentHoop();
        const double half = 0.5 * std::min(hoop.value(QStringLiteral("widthMm")).toDouble(),
                                           hoop.value(QStringLiteral("heightMm")).toDouble());
        std::size_t made = 0;
        for (const auto* name : {"simpleShape_square", "simpleShape_circle", "simpleShape_heart",
                                 "simpleShape_star"}) {
            QVERIFY2(rig.press(name), name);
            ++made;
            QTRY_VERIFY(rig.settled());
            QCOMPARE(rig.objects(), made);
            QCOMPARE(rig.steps(), made);
            QTRY_VERIFY(rig.shown("simpleSelectionPanel"));
            // La boîte est celle des points cousus : à une fraction de mm du tracé.
            const auto box = rig.editor.selectionBox();
            QVERIFY2(std::abs(box.value(QStringLiteral("cx")).toDouble()) < 1.0,
                     qPrintable(QStringLiteral("%1 %2").arg(name).arg(
                         box.value(QStringLiteral("cx")).toDouble())));
            QVERIFY2(std::abs(box.value(QStringLiteral("cy")).toDouble()) < 1.0,
                     qPrintable(QStringLiteral("%1 %2").arg(name).arg(
                         box.value(QStringLiteral("cy")).toDouble())));
            const double side = std::max(box.value(QStringLiteral("width")).toDouble(),
                                         box.value(QStringLiteral("height")).toDouble());
            // Les pointes très fines de l'étoile ne reçoivent pas de points.
            QVERIFY2(std::abs(side - (made == 1 ? half : half / 2)) < 2.0,
                     qPrintable(QStringLiteral("%1 %2").arg(name).arg(side)));
            rig.studio.clearSelection();
        }
        QVERIFY(!rig.tools.addPresetShape(QStringLiteral("cube"), 0, 0, 20));
        QVERIFY(!rig.tools.addPresetShape(QStringLiteral("heart"), 0, 0, 0));
        QCOMPARE(rig.steps(), made);
        noWarnings(rig);
    }

    void recreatingKeepsHandMadeShapes() {
        Rig rig;
        open(rig);
        openImage(rig);
        create(rig);
        const auto created = rig.objects();
        QVERIFY(rig.press("simpleShape_heart"));
        QTRY_VERIFY(rig.objects() == created + 1 && rig.settled());
        const auto steps = rig.steps();
        QVERIFY(rig.press("simpleSourceButton"));
        QVERIFY(rig.press("simpleCreateButton"));
        QVERIFY(rig.press("simpleConfirmYes"));
        QTRY_VERIFY_WITH_TIMEOUT(rig.steps() == steps + 1 && rig.settled(), 60'000);
        int hearts = 0;
        for (const auto& object : rig.session.project().embroidery_objects) {
            hearts += object.name == "Cœur" ? 1 : 0;
        }
        QCOMPARE(hearts, 1);
        noWarnings(rig);
    }

    void paletteReplacesAThreadEverywhere() {
        Rig rig;
        open(rig);
        openImage(rig);
        create(rig);
        const auto first = rig.threads.entries().front().toMap();
        const auto count = first.value(QStringLiteral("objectCount")).toInt();
        const auto steps = rig.steps();
        QVERIFY(rig.press("simpleThread0"));
        auto* dialog = rig.window->findChild<QObject*>(QStringLiteral("simpleColourDialog"));
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool());
        QCOMPARE(dialog->property("selectedColor").value<QColor>(),
                 first.value(QStringLiteral("color")).value<QColor>());
        dialog->setProperty("selectedColor", QColor(17, 34, 51));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QTRY_VERIFY(rig.settled());
        QCOMPARE(rig.steps(), steps + 1);
        const std::array<std::uint8_t, 3> expected{17, 34, 51};
        int recoloured = 0;
        for (const auto& object : rig.session.project().embroidery_objects) {
            recoloured += object.rgb == expected ? 1 : 0;
        }
        QCOMPARE(recoloured, count);
        noWarnings(rig);
    }

    void stitchTypeChangesInOneStep() {
        Rig rig;
        open(rig);
        QVERIFY(rig.press("simpleShape_square"));
        QTRY_VERIFY(rig.settled() && rig.shown("simpleSelectionPanel"));
        QVERIFY(rig.named("simpleType_tatami")->property("active").toBool());
        auto steps = rig.steps();
        for (const auto* type :
             {"running", "crosshatch_fill", "cross_stitch", "motif_fill", "tatami"}) {
            const auto button = QByteArray("simpleType_") + type;
            QVERIFY2(rig.press(button.constData()), type);
            QCOMPARE(rig.steps(), ++steps);
            QTRY_VERIFY(rig.settled());
            QTRY_VERIFY2(rig.named(button.constData())->property("active").toBool(), type);
        }
        QVERIFY(rig.press("simpleType_tatami")); // déjà ce type : rien à annuler
        QCOMPARE(rig.steps(), steps);
        // Satin : converti, ou refusé avec une explication ; jamais un clic sans effet.
        QVERIFY(rig.press("simpleType_auto_satin"));
        QTRY_VERIFY(rig.settled());
        QVERIFY(rig.named("simpleType_auto_satin")->property("active").toBool() ||
                rig.shown("simpleEditError"));
        noWarnings(rig);
    }

    void zoneIsCutWithTheMouseThenMergedBack() {
        Rig rig;
        open(rig);
        QVERIFY(rig.press("simpleShape_square"));
        QTRY_VERIFY(rig.settled() && rig.shown("simpleSelectionPanel"));
        QVERIFY(!rig.named("simpleMergeButton")->isEnabled()); // une seule zone
        rig.tools.setKnifeFree(true);                          // réglage de l'Expert
        const auto steps = rig.steps();
        QVERIFY(QMetaObject::invokeMethod(rig.space(), "fit"));
        auto* canvas = rig.canvas();
        const auto drag = [&](QPointF from, QPointF to) {
            const auto a = canvas->mapToScene(from).toPoint();
            const auto b = canvas->mapToScene(to).toPoint();
            QTest::mousePress(rig.window, Qt::LeftButton, {}, a);
            QTest::mouseMove(rig.window, (a + b) / 2);
            QTest::mouseMove(rig.window, b);
            QTest::mouseRelease(rig.window, Qt::LeftButton, {}, b);
        };
        const double w = canvas->width();
        const double h = canvas->height();

        // Échap rend la main sans rien changer.
        QVERIFY(rig.press("simpleCutButton"));
        QTRY_VERIFY(rig.shown("simpleCutPanel"));
        QCOMPARE(rig.tools.activeTool(), QStringLiteral("knife"));
        QTest::keyClick(rig.window, Qt::Key_Escape);
        QTRY_VERIFY(rig.shown("simpleSelectionPanel"));
        QCOMPARE(rig.tools.activeTool(), QStringLiteral("select"));
        QVERIFY(rig.tools.knifeFree());
        QCOMPARE(rig.steps(), steps);

        // Un trait à côté de la zone est refusé, avec une consigne ; l'outil reste en main.
        QVERIFY(rig.press("simpleCutButton"));
        QTRY_VERIFY(rig.shown("simpleCutPanel"));
        drag({w * 0.02, h * 0.02}, {w * 0.02, h * 0.3});
        QTRY_VERIFY(rig.shown("simpleCutError"));
        QCOMPARE(rig.steps(), steps);
        drag({w / 2, h * 0.01}, {w / 2, h * 0.99});
        QTRY_COMPARE(rig.objects(), std::size_t{2});
        QTRY_VERIFY(rig.settled() && rig.shown("simpleSelectionPanel"));
        QCOMPARE(rig.steps(), steps + 1);
        QCOMPARE(rig.tools.activeTool(), QStringLiteral("select"));
        QVERIFY(rig.tools.knifeFree()); // réglage de l'Expert rendu

        // Un clic sur un morceau le choisit seul, Ctrl+clic ajoute l'autre.
        const auto at = [&](double x, double y) {
            return canvas->mapToScene(QPointF(w * x, h * y)).toPoint();
        };
        rig.studio.clearSelection();
        QTest::mouseClick(rig.window, Qt::LeftButton, {}, at(0.42, 0.5));
        QTRY_COMPARE(rig.editor.selectedEmbroideryCount(), 1);
        QTest::mouseClick(rig.window, Qt::LeftButton, Qt::ControlModifier, at(0.58, 0.5));
        QTRY_COMPARE(rig.editor.selectedEmbroideryCount(), 2);
        QVERIFY(rig.press("simpleMergeButton"));
        QTRY_COMPARE(rig.objects(), std::size_t{1});
        QTRY_VERIFY(rig.settled());
        QCOMPARE(rig.steps(), steps + 2);
        QCOMPARE(rig.session.project().vector_objects.size(), std::size_t{1});
        QCOMPARE(rig.session.project().vector_objects.front().paths.size(), std::size_t{1});
        QTRY_COMPARE(rig.editor.selectedEmbroideryCount(), 1);
        noWarnings(rig);
    }

    void neighbouringImageZonesMergeIntoOne() {
        Rig rig;
        open(rig);
        openImage(rig);
        create(rig);
        const auto count = rig.objects();
        const auto shapes = rig.session.project().vector_objects.size();
        QCOMPARE(count, std::size_t{4});
        const auto idAt = [&](double x, double y) {
            const auto* view = rig.canvas();
            const auto p = view->mapToScene({view->width() * x, view->height() * y}).toPoint();
            QTest::mouseClick(rig.window, Qt::LeftButton,
                              x < 0.5 ? Qt::NoModifier : Qt::ControlModifier, p);
        };
        QTest::qWait(100); // cadrage différé après la création
        idAt(0.45, 0.45);
        QTRY_COMPARE(rig.editor.selectedEmbroideryCount(), 1);
        idAt(0.55, 0.45);
        QTRY_COMPARE(rig.editor.selectedEmbroideryCount(), 2);
        const auto last = rig.session.selection().targets().back().id;
        const auto colour = rig.session.project().findEmbroidery(ObjectId{last})->rgb;
        const auto steps = rig.steps();
        QVERIFY(rig.press("simpleMergeButton"));
        QTRY_COMPARE(rig.objects(), count - 1);
        QTRY_VERIFY(rig.settled());
        QCOMPARE(rig.steps(), steps + 1);
        QCOMPARE(rig.session.project().vector_objects.size(), shapes - 1);
        const auto* merged = rig.session.project().findEmbroidery(ObjectId{last});
        QVERIFY(merged != nullptr); // la dernière choisie reste, avec sa couleur
        QVERIFY(merged->rgb == colour);
        // Côte à côte dans l'image : une seule surface, sans fente.
        QCOMPARE(rig.session.project().findObject(merged->source_vector)->paths.size(),
                 std::size_t{1});
        rig.studio.undo();
        QTRY_COMPARE(rig.objects(), count);
        noWarnings(rig);
    }

    void lettersAreNeitherCutNorMerged() {
        Rig rig;
        open(rig);
        QVERIFY(rig.press("simpleShape_square"));
        QTRY_VERIFY(rig.settled());
        addText(rig, QStringLiteral("Lou"));
        QMetaObject::invokeMethod(rig.space(), "selectAll"); // la forme et les lettres
        QTRY_VERIFY(rig.shown("simpleSelectionPanel"));
        for (const auto* name : {"simpleCutButton", "simpleMergeButton", "simpleTypeGrid"}) {
            QVERIFY2(!rig.shown(name), name);
        }
        noWarnings(rig);
    }

    void keyboardEditsOnlyWhenThePanelOffersThem() {
        Rig rig;
        open(rig);
        openImage(rig);
        create(rig);
        const auto count = rig.objects();
        rig.canvas()->forceActiveFocus();
        QTest::keyClick(rig.window, Qt::Key_A, Qt::ControlModifier);
        QTRY_COMPARE(static_cast<std::size_t>(rig.editor.selectedEmbroideryCount()), count);
        rig.studio.clearSelection();
        rig.studio.selectObject(
            QString::number(rig.session.project().embroidery_objects.front().id.value));
        QTRY_VERIFY(rig.shown("simpleDeleteButton"));
        const auto revision = rig.session.revision();
        QTest::keyClick(rig.window, Qt::Key_Delete, Qt::ShiftModifier); // technique : Expert
        QCOMPARE(rig.session.revision(), revision);
        // Dans la vue Image, la sélection n'est pas visible : Suppr ne doit rien détruire.
        QVERIFY(rig.press("simpleSourceButton"));
        QTest::keyClick(rig.window, Qt::Key_Delete);
        QCOMPARE(rig.session.revision(), revision);
        QVERIFY(rig.press("simpleEmbroideryButton"));
        rig.canvas()->forceActiveFocus();
        QTRY_VERIFY(rig.space()->property("canEdit").toBool());
        QTest::keyClick(rig.window, Qt::Key_Delete);
        QTRY_COMPARE(rig.objects(), count - 1);
        QTRY_VERIFY(rig.settled());
        QTest::keyClick(rig.window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(rig.objects(), count);
        noWarnings(rig);
    }

    void playbackIsShortAndGivesTheExpertSpeedBack() {
        Rig rig;
        open(rig);
        openImage(rig);
        create(rig);
        rig.view.setSimSpeed(2.0);
        QTRY_VERIFY(rig.view.simReady());
        QVERIFY(rig.press("simplePlayButton"));
        QTRY_VERIFY(rig.view.simActive() && rig.view.playing());
        QTRY_VERIFY(rig.shown("simplePlayer"));
        QVERIFY(rig.view.simSpeed() >= 4.0);
        rig.canvas()->forceActiveFocus();
        QTest::keyClick(rig.window, Qt::Key_Escape);
        QTRY_VERIFY(!rig.view.simActive());
        QCOMPARE(rig.view.simSpeed(), 2.0);
        noWarnings(rig);
    }

    void expertDisplaySettingsNeverLeak() {
        Rig rig;
        open(rig);
        openImage(rig);
        create(rig);
        rig.view.setGridVisible(true);
        rig.view.setLayerStitches(false); // en Expert, la broderie serait masquée
        rig.view.setLayerJumps(true);
        rig.view.setLayerHoop(false);
        QTRY_VERIFY(rig.canvas()->overlays() != nullptr);
        auto shownState = rig.canvas()->overlays();
        QVERIFY(shownState->showHoop && !shownState->grid && shownState->jumps.empty());
        QVERIFY(shownState->showStitches || !shownState->images.empty());
        // Vue Image : plus aucun calque de la broderie par-dessus.
        QVERIFY(rig.press("simpleSourceButton"));
        QTRY_VERIFY(rig.canvas()->overlays() == nullptr);

        const auto revision = rig.session.revision();
        const auto steps = rig.steps();
        for (int i = 0; i < 20; ++i) {
            QVERIFY(rig.press("modeExpertButton"));
            QTRY_VERIFY(!rig.window->property("simpleMode").toBool() && !rig.space());
            QTRY_VERIFY(!rig.view.plainDisplay());
            QVERIFY(rig.press("modeSimpleButton"));
            QTRY_VERIFY(rig.space() != nullptr);
            QTRY_VERIFY(rig.view.plainDisplay());
        }
        QVERIFY(rig.view.gridVisible() && !rig.view.layerStitches() && rig.view.layerJumps() &&
                !rig.view.layerHoop());
        QCOMPARE(rig.session.revision(), revision);
        QCOMPARE(rig.steps(), steps);
        noWarnings(rig);
    }

    void machineFileIsShownPlayedAndExportable() {
        const auto path = QFINDTESTDATA("../../../sample/Turner.dst");
        QVERIFY(!path.isEmpty());
        Rig rig;
        open(rig);
        rig.files.openPath(path);
        QTRY_VERIFY_WITH_TIMEOUT(rig.studio.machineDesign() && rig.settled(), 20'000);
        QTRY_VERIFY(rig.shown("simpleMachineFileHint"));
        QVERIFY(!rig.shown("simpleStartCard"));
        QTRY_VERIFY(rig.view.stitchCount() > 10'000);
        QVERIFY(std::abs(rig.view.designSize().value(QStringLiteral("widthMm")).toDouble() - 250) <
                2);
        // Plus grand que le cadre : on le dit, sans proposer une réduction impossible.
        QVERIFY(rig.shown("simpleHoopWarning"));
        for (const auto* name :
             {"simpleShrinkButton", "simpleSelectAllButton", "simpleAddTextButton",
              "simpleShape_heart", "simpleSelectButton"}) {
            QVERIFY2(!rig.shown(name), name);
        }
        QTRY_VERIFY(rig.ready("simpleExportButton"));
        const auto revision = rig.session.revision();
        QTRY_VERIFY(rig.view.simReady());
        QVERIFY(rig.press("simplePlayButton"));
        QTRY_VERIFY(rig.view.simActive() && rig.shown("simplePlayer"));
        QCOMPARE(rig.session.revision(), revision);
        noWarnings(rig);
    }

    void layeredImageIsSewnLayerByLayer() {
        const auto path = QFINDTESTDATA("../../fixtures/motif-calques.ora");
        QVERIFY(!path.isEmpty());
        Rig rig;
        open(rig);
        rig.files.openPath(path);
        QTRY_VERIFY_WITH_TIMEOUT(rig.imageSpace.hasImage() && rig.settled(), 20'000);
        QVERIFY(rig.images.imageLayers().size() > 1);
        const auto steps = rig.steps();
        create(rig);
        QCOMPARE(rig.steps(), steps + 1);
        noWarnings(rig);
    }
};

QTEST_MAIN(StudioSimpleTest)
#include "test_studio_simple.moc"
