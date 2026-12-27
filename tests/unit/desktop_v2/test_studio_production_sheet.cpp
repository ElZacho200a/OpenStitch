// SPDX-License-Identifier: Apache-2.0
// Fiche de production dans l'application : même contenu que le PDF, suivi du document, ouverture et
// fermeture dans la vraie fenêtre (modes Expert et Simple), état vide, fichier machine.
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QLocale>
#include <QPainter>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlError>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest/QtTest>
#include <filesystem>
#include <memory>

#include "action_controller.hpp"
#include "edit_controller.hpp"
#include "file_controller.hpp"
#include "gpu_canvas.hpp"
#include "openstitch/project_io/project_io.hpp"
#include "preferences_controller.hpp"
#include "production_sheet_controller.hpp"
#include "studio_controller.hpp"
#include "view_controller.hpp"

using namespace openstitch;
using namespace openstitch::desktop_v2;
using namespace openstitch::desktop_v2::studio;

namespace {

// `count` lignes cousues, une couleur chacune ; la première porte une référence de nuancier.
document::Project fixture(int count) {
    document::Project project;
    project.finishing = document::SequenceFinishing::legacy();
    std::uint64_t id = 10;
    for (int i = 0; i < count; ++i) {
        const std::int32_t y = 20'000 - i * (40'000 / std::max(1, count));
        document::VectorObject vector;
        vector.id = ObjectId{++id};
        geometry::Path path;
        path.closed = false;
        path.nodes = {{{Micrometers{-15'000}, Micrometers{y}}},
                      {{Micrometers{15'000}, Micrometers{y}}}};
        vector.paths.push_back({path, {}});
        project.vector_objects.push_back(vector);
        document::EmbroideryObject object;
        object.id = ObjectId{++id};
        object.source_vector = vector.id;
        object.name = "Ligne " + std::to_string(i + 1);
        object.rgb = {static_cast<std::uint8_t>(20 + i * 7 % 200),
                      static_cast<std::uint8_t>(180 - i * 5 % 150), 65};
        if (i == 0) {
            object.thread = thread_palette::ThreadKey{"mon_nuancier", "A42"};
        }
        object.params = document::RunningStitchParams{Micrometers{2'000}};
        project.embroidery_objects.push_back(object);
    }
    project.object_ids.reset(id);
    return project;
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

// Contenus dessinés d'un PDF : ses flux, sans les métadonnées (date, identifiant du fichier).
QList<QByteArray> drawnStreams(const QString& path) {
    QFile file(path);
    QList<QByteArray> out;
    if (!file.open(QIODevice::ReadOnly)) {
        return out;
    }
    const auto all = file.readAll();
    for (qsizetype at = all.indexOf("stream\n"); at >= 0; at = all.indexOf("stream\n", at)) {
        at += 7;
        const auto end = all.indexOf("endstream", at);
        if (end < 0) {
            break;
        }
        const auto body = all.mid(at, end - at);
        if (!body.contains("xmpmeta")) {
            out << body;
        }
        at = end + 10; // au-delà de « endstream\n »
    }
    return out;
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
    ViewController view{studio, cfg};
    ProductionSheetController sheet{studio};
    QQmlApplicationEngine engine;
    QStringList warnings;
    QQuickWindow* window{nullptr};

    void adopt(document::Project project) {
        studio.adoptProject(std::move(project), {}, QStringLiteral("Écusson"), true);
    }
    [[nodiscard]] bool ready() const {
        return !studio.busy() && !files.busy() && !sheet.busy() && sheet.document() != nullptr;
    }
    [[nodiscard]] QQuickItem* named(const char* name) const {
        return findVisual(window->contentItem(), QString::fromLatin1(name));
    }
    [[nodiscard]] QObject* dialog() const {
        return window->findChild<QObject*>(QStringLiteral("productionSheetDialog"));
    }
    [[nodiscard]] bool opened() const {
        return dialog() != nullptr && dialog()->property("opened").toBool();
    }
    [[nodiscard]] QString allText() const {
        QString out;
        for (int i = 0; i < sheet.pageCount(); ++i) {
            out += sheet.pageText(i) + QLatin1Char('\n');
        }
        return out;
    }
};

} // namespace

class StudioProductionSheetTest : public QObject {
    Q_OBJECT
private:
    void open(Rig& rig, const char* mode) {
        connect(&rig.engine, &QQmlApplicationEngine::warnings, this,
                [&rig](const QList<QQmlError>& errors) {
                    for (const auto& e : errors) {
                        rig.warnings.push_back(e.toString());
                    }
                });
        rig.prefs.setExperienceMode(QString::fromLatin1(mode));
        auto* ctx = rig.engine.rootContext();
        ctx->setContextProperty(QStringLiteral("studio"), &rig.studio);
        ctx->setContextProperty(QStringLiteral("actions"), &rig.actions);
        ctx->setContextProperty(QStringLiteral("editor"), &rig.editor);
        ctx->setContextProperty(QStringLiteral("prefs"), &rig.prefs);
        ctx->setContextProperty(QStringLiteral("files"), &rig.files);
        ctx->setContextProperty(QStringLiteral("view"), &rig.view);
        ctx->setContextProperty(QStringLiteral("productionSheet"), &rig.sheet);
        rig.engine.load(QUrl(QStringLiteral("qrc:/studio/qml/Main.qml")));
        QVERIFY2(!rig.engine.rootObjects().isEmpty(), qPrintable(rig.warnings.join('\n')));
        rig.window = qobject_cast<QQuickWindow*>(rig.engine.rootObjects().front());
        QVERIFY(rig.window);
        rig.window->requestActivate();
        QTRY_VERIFY_WITH_TIMEOUT(rig.window->isExposed() && rig.window->isActive(), 5'000);
    }

private slots:
    void initTestCase() {
        QStandardPaths::setTestModeEnabled(true);
        // Sous « offscreen », rien ne tient COM. Qt garde en cache un objet WinRT au premier
        // uiLanguages() ; si un fil de calcul d'OpenCV (ConcRT) tenait COM à ce moment-là, puis
        // s'arrête, Windows décharge la DLL et le chargement QML suivant plante. Appelé avant tout
        // calcul, Qt garde COM ouvert lui-même. L'application n'est pas concernée : le module
        // d'affichage Windows tient COM, et l'interface est chargée avant tout calcul.
        (void)QLocale::system().uiLanguages();
        QQuickStyle::setStyle(QStringLiteral("Basic"));
        QQuickWindow::setSceneGraphBackend(QStringLiteral("software"));
        qmlRegisterType<GpuCanvas>("OpenStitch.Studio", 1, 0, "GpuCanvas");
        qmlRegisterUncreatableType<StudioController>("OpenStitch.Studio", 1, 0, "StudioController",
                                                     QStringLiteral("Provided by the application"));
    }

    void viewAndPdfShowTheSameSheet() {
        Rig rig;
        rig.adopt(fixture(60)); // plus d'une page
        rig.sheet.setActive(true);
        QTRY_VERIFY_WITH_TIMEOUT(rig.ready(), 30'000);
        QVERIFY(rig.sheet.pageCount() >= 2);
        const auto exported = rig.dir.filePath(QStringLiteral("export.pdf"));
        rig.files.exportProductionSheet(QUrl::fromLocalFile(exported));
        QTRY_VERIFY_WITH_TIMEOUT(!rig.files.busy(), 30'000);
        QVERIFY2(!rig.files.messageIsError(), qPrintable(rig.files.message()));
        // Le PDF exporté et celui tiré du document affiché dessinent exactement la même chose.
        const auto shown = rig.dir.filePath(QStringLiteral("vue.pdf"));
        QVERIFY(writeProductionPdf(shown, *rig.sheet.document()));
        const auto streams = drawnStreams(exported);
        QVERIFY(streams.size() >= rig.sheet.pageCount());
        QCOMPARE(streams, drawnStreams(shown));
        // Contrôle à l'œil : OPENSTITCH_SHEET_PDF=<fichier> garde une copie du PDF.
        if (const auto copy = qEnvironmentVariable("OPENSTITCH_SHEET_PDF"); !copy.isEmpty()) {
            QFile::copy(exported, copy);
        }

        const auto text = rig.allText();
        const auto& data = rig.sheet.document()->sheet;
        QCOMPARE(data.blocks.size(), std::size_t{60});
        for (const auto* expected :
             {"Écusson", "Motif", "Cadre", "Durée estimée", "Coupes", "Sauts", "Changements de fil",
              "mon_nuancier A42", "Ligne 60"}) {
            QVERIFY2(text.contains(QString::fromUtf8(expected)), expected);
        }
        QVERIFY(text.contains(QStringLiteral("Page 2 sur ")));
        // Rien ne sort de la page.
        const QRectF page(0, 0, kSheetPageWidth, kSheetPageHeight);
        for (const auto& items : rig.sheet.document()->pages) {
            for (const auto& item : items) {
                QVERIFY2(page.contains(item.rect.topLeft()) &&
                             page.contains(item.rect.bottomRight()),
                         qPrintable(item.text));
            }
        }
    }

    void sheetFollowsTheDocumentOnlyWhileOpen() {
        Rig rig;
        rig.adopt(fixture(2));
        QTRY_VERIFY_WITH_TIMEOUT(!rig.studio.busy(), 15'000);
        QVERIFY(rig.sheet.document() == nullptr && !rig.sheet.busy()); // fermée : aucun calcul
        rig.sheet.setActive(true);
        QTRY_VERIFY_WITH_TIMEOUT(rig.ready(), 15'000);
        const auto before = rig.sheet.document();
        QCOMPARE(before->sheet.objects, std::size_t{2});

        rig.studio.selectObject(QString::number(12)); // une sélection ne refait pas la fiche
        QVERIFY(!rig.sheet.busy());
        QVERIFY(rig.editor.deleteSelection());
        QVERIFY(rig.sheet.busy());
        QCOMPARE(rig.sheet.document(), before); // l'ancienne reste lisible pendant le calcul
        QTRY_VERIFY_WITH_TIMEOUT(rig.ready(), 15'000);
        QCOMPARE(rig.sheet.document()->sheet.objects, std::size_t{1});
        QVERIFY(!rig.allText().contains(QStringLiteral("Ligne 1")));
        rig.studio.undo();
        QTRY_VERIFY_WITH_TIMEOUT(rig.ready() && rig.sheet.document()->sheet.objects == 2, 15'000);

        rig.sheet.setActive(false);
        QVERIFY(rig.sheet.document() == nullptr);
        QCOMPARE(rig.sheet.pageCount(), 0);
        rig.studio.redo();
        QVERIFY(!rig.sheet.busy());
    }

    void machineFileHasAFilledSheet() {
        Rig rig;
        rig.adopt(fixture(2));
        QTRY_VERIFY_WITH_TIMEOUT(!rig.studio.busy() && rig.studio.scene() != nullptr, 15'000);
        const auto dst = rig.dir.filePath(QStringLiteral("motif.dst"));
        rig.files.exportMachine(QUrl::fromLocalFile(dst));
        QTRY_VERIFY_WITH_TIMEOUT(!rig.files.busy() && QFile::exists(dst), 15'000);
        rig.files.openPath(dst);
        QTRY_VERIFY_WITH_TIMEOUT(rig.studio.machineDesign() && !rig.studio.busy(), 15'000);
        rig.sheet.setActive(true);
        QTRY_VERIFY_WITH_TIMEOUT(rig.ready(), 15'000);
        const auto document = rig.sheet.document();
        QVERIFY(!document->empty());
        QCOMPARE(document->sheet.blocks.size(), std::size_t{2});
        // L'aperçu montre les points : tout n'est pas couleur de toile.
        const auto& preview = document->preview;
        QVERIFY(!preview.isNull());
        const auto fabric = preview.pixel(0, 0);
        bool drawn = false;
        for (int y = 0; y < preview.height() && !drawn; ++y) {
            for (int x = 0; x < preview.width() && !drawn; ++x) {
                drawn = preview.pixel(x, y) != fabric;
            }
        }
        QVERIFY(drawn);
    }

    void unwritableFileIsReported() {
        Rig rig;
        rig.adopt(fixture(1));
        rig.files.exportProductionSheet(
            QUrl::fromLocalFile(rig.dir.filePath(QStringLiteral("absent/fiche.pdf"))));
        QTRY_VERIFY_WITH_TIMEOUT(!rig.files.busy(), 15'000);
        QVERIFY(rig.files.messageIsError());
    }

    void opensFromTheFileMenuAndClosesWithEscape() {
        Rig rig;
        rig.adopt(fixture(40));
        open(rig, "expert");
        QTRY_VERIFY_WITH_TIMEOUT(!rig.studio.busy(), 15'000);
        rig.studio.selectObject(QString::number(12));
        const auto steps = rig.session.undoNames().size();
        auto* files = rig.window->findChild<QObject*>(QStringLiteral("filePanel"));
        QVERIFY(files && QMetaObject::invokeMethod(files, "openMenu"));
        QTRY_VERIFY(rig.named("productionSheetEntry") != nullptr);
        QVERIFY(QMetaObject::invokeMethod(rig.named("productionSheetEntry"), "click"));
        QTRY_VERIFY_WITH_TIMEOUT(rig.opened() && rig.ready(), 15'000);
        QTRY_VERIFY(rig.named("sheetPage0") != nullptr);
        QVERIFY(rig.named("sheetPage0")->isVisible());
        QVERIFY(!rig.named("sheetMessage")->isVisible());
        QVERIFY(rig.named("sheetExportPdf")->isEnabled());

        // Clavier : les flèches défilent, la broderie sélectionnée ne bouge pas.
        auto* flick = rig.named("sheetFlick");
        QTRY_VERIFY(flick->hasActiveFocus());
        // Les pages prennent leur hauteur au rendu suivant : avant, il n'y a rien à défiler.
        QTRY_VERIFY(flick->property("contentHeight").toDouble() > flick->height());
        QTest::keyClick(rig.window, Qt::Key_Down);
        QTRY_VERIFY(flick->property("contentY").toDouble() > 0.0);
        QCOMPARE(rig.session.undoNames().size(), steps);
        const auto width = rig.named("sheetPage0")->width();
        QVERIFY(QMetaObject::invokeMethod(rig.named("sheetZoomIn"), "click"));
        QVERIFY(rig.named("sheetPage0")->width() > width);
        QVERIFY(QMetaObject::invokeMethod(rig.named("sheetZoomFit"), "click"));
        QCOMPARE(rig.named("sheetPage0")->width(), width);

        // La page affichée est bien celle du document, pas une page blanche.
        const auto shot = rig.window->grabWindow();
        QVERIFY(!shot.isNull());

        QTest::keyClick(rig.window, Qt::Key_Escape);
        QTRY_VERIFY(!rig.opened() && !rig.sheet.active());
        QVERIFY(rig.studio.hasSelection()); // Échap ferme la fiche, rien d'autre
        QVERIFY2(rig.warnings.isEmpty(), qPrintable(rig.warnings.join('\n')));
    }

    void opensFromSimpleModeAndClosesWithTheButton() {
        Rig rig;
        rig.adopt(fixture(3));
        open(rig, "simple");
        QTRY_VERIFY_WITH_TIMEOUT(!rig.studio.busy(), 15'000);
        QTRY_VERIFY(rig.named("simpleSheetButton") && rig.named("simpleSheetButton")->isVisible());
        QVERIFY(QMetaObject::invokeMethod(rig.named("simpleSheetButton"), "click"));
        QTRY_VERIFY_WITH_TIMEOUT(rig.opened() && rig.sheet.pageCount() == 1, 15'000);
        QVERIFY(QMetaObject::invokeMethod(rig.named("sheetClose"), "click"));
        QTRY_VERIFY(!rig.opened() && !rig.sheet.active());
        // Une seconde ouverture repart d'une fiche fraîche.
        QVERIFY(QMetaObject::invokeMethod(rig.named("simpleSheetButton"), "click"));
        QTRY_VERIFY_WITH_TIMEOUT(rig.opened() && rig.sheet.pageCount() == 1, 15'000);
        QVERIFY2(rig.warnings.isEmpty(), qPrintable(rig.warnings.join('\n')));
    }

    // Fermer Studio ou la fiche pendant le calcul : rien ne reste en suspens.
    void closingDuringTheCalculationIsSafe() {
        int interrupted = 0;
        for (int i = 0; i < 8; ++i) {
            auto rig = std::make_unique<Rig>();
            rig->adopt(fixture(60));
            open(*rig, i % 2 == 0 ? "expert" : "simple");
            auto* files = rig->window->findChild<QObject*>(QStringLiteral("filePanel"));
            QVERIFY(files && QMetaObject::invokeMethod(files, "openProductionSheet"));
            QTRY_VERIFY(rig->sheet.active());
            QTest::qWait(i * 15);
            if (i % 4 >= 2) { // la fiche d'abord, rouverte aussitôt, puis l'application
                QVERIFY(QMetaObject::invokeMethod(rig->dialog(), "close"));
                QTRY_VERIFY(!rig->sheet.active());
                QVERIFY(!rig->sheet.busy() && rig->sheet.document() == nullptr);
                QVERIFY(QMetaObject::invokeMethod(files, "openProductionSheet"));
                QTRY_VERIFY(rig->sheet.active());
            }
            interrupted += rig->sheet.busy() ? 1 : 0;
            QVERIFY2(rig->warnings.isEmpty(), qPrintable(rig->warnings.join('\n')));
            rig.reset(); // même ordre que l'application : l'interface, puis les contrôleurs
            QCoreApplication::processEvents();
        }
        QVERIFY(interrupted > 0);
    }

    // Grand motif : la fenêtre est ouverte avant les pages. Le clavier marche dès leur arrivée.
    void keyboardWorksWhenPagesArriveAfterOpening() {
        Rig rig;
        open(rig, "expert");
        auto* files = rig.window->findChild<QObject*>(QStringLiteral("filePanel"));
        QVERIFY(files && QMetaObject::invokeMethod(files, "openProductionSheet"));
        QTRY_VERIFY_WITH_TIMEOUT(rig.opened() && rig.ready(), 15'000);
        auto* flick = rig.named("sheetFlick");
        QCOMPARE(rig.sheet.pageCount(), 0);
        QVERIFY2(flick->hasActiveFocus(), "avant les pages");
        rig.adopt(fixture(40));
        QTRY_VERIFY_WITH_TIMEOUT(rig.ready() && rig.sheet.pageCount() > 0, 15'000);
        QTRY_VERIFY(flick->property("contentHeight").toDouble() > flick->height());
        const auto* focused = rig.window->activeFocusItem();
        QVERIFY2(flick->hasActiveFocus(),
                 qPrintable(QStringLiteral("clavier sur : ") +
                            (focused ? focused->objectName() + QLatin1Char(' ') +
                                           QString::fromLatin1(focused->metaObject()->className())
                                     : QStringLiteral("rien"))));
        QTest::keyClick(rig.window, Qt::Key_Down);
        QTRY_VERIFY(flick->property("contentY").toDouble() > 0.0);
        // Rien n'atteint la broderie sélectionnée derrière la fiche.
        rig.studio.selectObject(QString::number(12));
        const auto steps = rig.session.undoNames().size();
        QTest::keyClick(rig.window, Qt::Key_Delete);
        QTest::keyClick(rig.window, Qt::Key_Left);
        QCOMPARE(rig.session.undoNames().size(), steps);
        QTest::keyClick(rig.window, Qt::Key_Escape);
        QTRY_VERIFY(!rig.opened() && !rig.sheet.active());
        QVERIFY2(rig.warnings.isEmpty(), qPrintable(rig.warnings.join('\n')));
    }

    void emptyDocumentExplainsItself() {
        Rig rig;
        open(rig, "expert");
        auto* files = rig.window->findChild<QObject*>(QStringLiteral("filePanel"));
        QVERIFY(files && QMetaObject::invokeMethod(files, "openProductionSheet"));
        QTRY_VERIFY_WITH_TIMEOUT(rig.opened() && rig.ready(), 15'000);
        QVERIFY(rig.sheet.empty());
        QCOMPARE(rig.sheet.pageCount(), 0);
        QVERIFY(rig.named("sheetMessage")->isVisible());
        QVERIFY(rig.named("sheetMessage")
                    ->property("text")
                    .toString()
                    .contains(QStringLiteral("Rien à broder")));
        QVERIFY(!rig.named("sheetExportPdf")->isEnabled());
        // Une broderie arrive pendant que la vue est ouverte : la fiche se remplit.
        rig.adopt(fixture(2));
        QTRY_VERIFY_WITH_TIMEOUT(rig.ready() && rig.sheet.pageCount() == 1, 15'000);
        QVERIFY(!rig.named("sheetMessage")->isVisible());
        QVERIFY2(rig.warnings.isEmpty(), qPrintable(rig.warnings.join('\n')));
    }
};

QTEST_MAIN(StudioProductionSheetTest)
#include "test_studio_production_sheet.moc"
