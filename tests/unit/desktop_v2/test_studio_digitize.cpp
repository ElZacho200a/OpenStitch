// SPDX-License-Identifier: Apache-2.0
// Famille G de Studio : retouche des points, fondus, colonnes satin, guides, texte. Vrai moteur,
// vraies broderies (rectangle tatami du moteur), QTest headless. Chaque parcours vérifie : une
// étape d'annulation par action, refus lisibles sans mutation, retour octet pour octet à la
// séquence d'origine après annulation, persistance OSP.
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlError>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <cmath>
#include <filesystem>
#include <numbers>

#include "action_controller.hpp"
#include "analysis_controller.hpp"
#include "digitize_gestures.hpp"
#include "edit_controller.hpp"
#include "fade_controller.hpp"
#include "file_controller.hpp"
#include "gpu_canvas.hpp"
#include "inspector_controller.hpp"
#include "openstitch/document/multi_blend.hpp"
#include "openstitch/project_ops/factory.hpp"
#include "openstitch/stitch_generation/overrides.hpp"
#include "point_edit_controller.hpp"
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
    PointEditController points{studio};
    FadeController fade{studio};
    SatinController satin{studio};
    ActionController actions{studio};
    std::uint64_t id{0};

    Rig() {
        auto created = project_ops::create_empty_project({});
        if (created) {
            session.replaceProject(std::move(*created), true);
        }
    }
    void addRect() {
        const auto r = session.applyBatch(batchAddRect({0, 0}, 40, 20), "Rectangle");
        QVERIFY(r.committed);
        id = session.project().embroidery_objects.front().id.value;
    }
    void select(std::uint64_t value) { studio.selectObject(QString::number(value)); }
    [[nodiscard]] std::size_t steps() const { return session.undoNames().size(); }
};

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
QQuickItem* named(QQuickWindow* window, const char* name) {
    return findVisual(window->contentItem(), QString::fromLatin1(name));
}
bool press(QQuickWindow* window, const char* name) {
    auto* item = named(window, name);
    return item && item->isEnabled() && QMetaObject::invokeMethod(item, "click");
}

// Pastille de 1,2 mm : trop compacte pour un squelette, cousue en micro-satin.
std::string smallDotBatch() {
    QString points;
    for (int i = 0; i < 24; ++i) {
        const double a = 2.0 * std::numbers::pi * i / 24;
        points += QStringLiteral("%1[%2,%3]")
                      .arg(i ? QStringLiteral(",") : QString())
                      .arg(0.6 * std::cos(a), 0, 'f', 3)
                      .arg(0.6 * std::sin(a), 0, 'f', 3);
    }
    return QStringLiteral(R"({"schema":"openstitch.batch/1","operations":[)"
                          R"({"op":"add_shape","points_mm":[%1]}]})")
        .arg(points)
        .toStdString();
}

QString fontFile() {
    return QString::fromStdString(
        (std::filesystem::path(OPENSTITCH_FONTS_DIR) / "VeraBd.ttf").string());
}
} // namespace

class StudioDigitizeTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void statusSignalsDoNotRecalculateDigitizeGeometry();
    void pointEditJourney();
    void pointEditPersistsInOsp();
    void fadeJourney();
    void fadeMatchesTheService();
    void multicolorFadeJourney();
    void satinColumnJourney();
    void directionGuidesJourney();
    void autoSatinThroughTheActionPalette();
    void microSatinIsAnnounced();
    void microSatinNoticeInTheWindow();
    void autoGuidesThroughTheActionPalette();
    void guidedAutoSatinGuideStaysAutoSatin();
    void textLetteringJourney();
    void embroideryFontJourney();
    void mainQmlHostsDigitizePanels();
};

void StudioDigitizeTest::initTestCase() {
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QQuickWindow::setSceneGraphBackend(QStringLiteral("software"));
    qmlRegisterType<GpuCanvas>("OpenStitch.Studio", 1, 0, "GpuCanvas");
    qmlRegisterUncreatableType<StudioController>("OpenStitch.Studio", 1, 0, "StudioController",
                                                 QStringLiteral("Provided by the application"));
}

void StudioDigitizeTest::statusSignalsDoNotRecalculateDigitizeGeometry() {
    Rig rig;
    rig.addRect();
    rig.select(rig.id);
    rig.points.setActive(true);
    DigitizeGestures gestures(rig.studio, rig.points, rig.fade, rig.satin);
    gestures.setMode(QStringLiteral("points"));

    QSignalSpy pointsChanged(&rig.points, &PointEditController::changed);
    QSignalSpy fadeChanged(&rig.fade, &FadeController::changed);
    QSignalSpy satinChanged(&rig.satin, &SatinController::changed);
    QSignalSpy overlaysChanged(&gestures, &DigitizeGestures::overlayChanged);

    // Chargement, progression et état métier sans mutation : strictement zéro recalcul.
    QVERIFY(QMetaObject::invokeMethod(&rig.studio, "changed", Qt::DirectConnection));
    QCOMPARE(pointsChanged.count(), 0);
    QCOMPARE(fadeChanged.count(), 0);
    QCOMPARE(satinChanged.count(), 0);
    QCOMPARE(overlaysChanged.count(), 0);

    // Changer réellement la sélection doit toujours actualiser chaque adaptateur,
    // mais uniquement la surcouche du mode de numérisation actif.
    rig.studio.clearSelection();
    QCOMPARE(pointsChanged.count(), 1);
    QCOMPARE(fadeChanged.count(), 1);
    QCOMPARE(satinChanged.count(), 1);
    QCOMPARE(overlaysChanged.count(), 1);
}

void StudioDigitizeTest::pointEditJourney() {
    Rig rig;
    rig.addRect();
    const auto base = sequenceOf(rig.session);
    QVERIFY(!base.commands.empty());
    QCOMPARE(rig.points.state(), QStringLiteral("none")); // not active, nothing selected
    rig.select(rig.id);
    rig.points.setActive(true);
    QTRY_COMPARE(rig.points.objectId(), QString::number(rig.id));
    QCOMPARE(rig.points.state(), QStringLiteral("clean"));
    QVERIFY(rig.points.pointCount() > 8);

    // Refusals leave the document untouched.
    const auto depth = rig.steps();
    QVERIFY(!rig.points.deleteSelected());
    QVERIFY(!rig.points.lastOk());
    QVERIFY(!rig.points.message().isEmpty());
    QVERIFY(!rig.points.movePoint(99'999'999, 1, 1));
    QCOMPARE(rig.steps(), depth);

    const auto all = rig.points.pointsIn(-1000, -1000, 1000, 1000, 0);
    QVERIFY(all.size() > 8);
    int first = -1;
    for (const auto& v : all) {
        if (v.toMap().value(QStringLiteral("movable")).toBool()) {
            first = v.toMap().value(QStringLiteral("index")).toInt();
            break;
        }
    }
    QVERIFY(first >= 0);
    const auto info = rig.points.pointInfo(first);
    QCOMPARE(rig.points.pointAt(info.value("x").toDouble(), info.value("y").toDouble(), 0.01),
             first);

    // Simple selection, move, one undo step, exact return to the generated sequence.
    QVERIFY(rig.points.selectPoint(first, false));
    QCOMPARE(rig.points.selectedCount(), 1);
    QVERIFY(rig.points.moveSelected(0.3, 0.2));
    QCOMPARE(rig.steps(), depth + 1);
    QTRY_COMPARE(rig.points.state(), QStringLiteral("edited"));
    QCOMPARE(rig.points.editedCount(), 1);
    QVERIFY(sequenceOf(rig.session).commands != base.commands);
    QVERIFY(rig.session.undo());
    QTRY_COMPARE(rig.points.state(), QStringLiteral("clean"));
    QVERIFY(sequenceOf(rig.session).commands == base.commands);

    // Range selection: delete, restore, jump <-> stitch, trim; each one undo step.
    QVERIFY(rig.points.selectRange(first, first + 3));
    QVERIFY(rig.points.selectedCount() >= 2);
    QVERIFY(rig.points.deleteSelected());
    QCOMPARE(rig.steps(), depth + 1);
    QVERIFY(sequenceOf(rig.session).commands != base.commands);
    QVERIFY(rig.points.restoreSelected());
    QCOMPARE(rig.steps(), depth + 2);
    QVERIFY(rig.points.setJump(true));
    QCOMPARE(rig.steps(), depth + 3);
    QVERIFY(rig.points.setJump(false));
    QVERIFY(rig.points.setTrim(true));
    QVERIFY(rig.points.setTrim(false));
    QVERIFY(rig.points.insertAfter(first, info.value("x").toDouble() + 0.2,
                                   info.value("y").toDouble()));
    QVERIFY(rig.points.selectAllPoints() > 8);

    // Abandon: back to the generation, byte for byte.
    QVERIFY(rig.points.discardEdits());
    QTRY_COMPARE(rig.points.state(), QStringLiteral("clean"));
    QVERIFY(sequenceOf(rig.session).commands == base.commands);
    rig.points.setActive(false);
    QCOMPARE(rig.points.pointCount(), 0);
}

void StudioDigitizeTest::pointEditPersistsInOsp() {
    QTemporaryDir dir;
    const auto path = QUrl::fromLocalFile(dir.filePath(QStringLiteral("points.osp")));
    stitch::StitchSequence edited;
    {
        Rig rig;
        rig.addRect();
        rig.select(rig.id);
        rig.points.setActive(true);
        QTRY_COMPARE(rig.points.objectId(), QString::number(rig.id));
        const auto all = rig.points.pointsIn(-1000, -1000, 1000, 1000, 0);
        const int index = all.at(2).toMap().value(QStringLiteral("index")).toInt();
        QVERIFY(rig.points.selectPoint(index, false));
        QVERIFY(rig.points.moveSelected(0.4, 0.0));
        edited = sequenceOf(rig.session);
        QVERIFY(rig.studio.saveProjectAs(path));
    }
    Rig reopened;
    QSignalSpy spy(&reopened.studio, &StudioController::loadFinished);
    reopened.studio.openProject(path);
    QTRY_VERIFY_WITH_TIMEOUT(spy.count() == 1, 15'000);
    QVERIFY(spy.takeFirst().at(0).toBool());
    QVERIFY(sequenceOf(reopened.session).commands == edited.commands);
}

void StudioDigitizeTest::fadeJourney() {
    Rig rig;
    rig.addRect();
    rig.select(rig.id);
    QTRY_COMPARE(rig.fade.objectId(), QString::number(rig.id));
    QVERIFY(rig.fade.canCreate());
    QVERIFY(!rig.fade.hasFade());
    const auto base = sequenceOf(rig.session);
    const auto depth = rig.steps();

    QVERIFY(rig.fade.create(QColor(200, 30, 30), true));
    QCOMPARE(rig.steps(), depth + 1);
    rig.select(rig.session.project().embroidery_objects.front().id.value);
    QTRY_VERIFY(rig.fade.hasFade());
    QVERIFY(!rig.fade.axis().isEmpty());
    QVERIFY(!rig.fade.summary().isEmpty());
    QCOMPARE(rig.fade.curves().size(), 9);
    QCOMPARE(rig.fade.curveProfile().size(), 32);
    const auto faded = sequenceOf(rig.session);

    // Handle drag: the preview never touches the document, the commit is ONE command.
    const auto revision = rig.session.revision();
    const auto axis = rig.fade.axis();
    const double endX = axis.value("end").toMap().value("x").toDouble();
    const double endY = axis.value("end").toMap().value("y").toDouble();
    const auto preview = rig.fade.previewHandle(1, endX - 2.0, endY, false);
    QVERIFY(!preview.isEmpty());
    QCOMPARE(rig.session.revision(), revision);
    Rig again;
    again.addRect();
    again.select(again.id);
    QVERIFY(again.fade.create(QColor(200, 30, 30), true));
    again.select(again.session.project().embroidery_objects.front().id.value);
    QTRY_VERIFY(again.fade.hasFade());
    const auto d2 = again.steps();
    QVERIFY(again.fade.commitHandle(1, endX - 2.0, endY, false));
    QCOMPARE(again.steps(), d2 + 1);
    QVERIFY(sequenceOf(again.session).commands != faded.commands);
    QVERIFY(again.fade.setCurve(1));
    QCOMPARE(again.steps(), d2 + 2);
    QCOMPARE(again.fade.curve(), 1);
    QVERIFY(again.fade.setCurve(8));
    QCOMPARE(again.fade.curve(), 8);
    QVERIFY(again.session.undo());
    QTRY_COMPARE(again.fade.curve(), 1);
    // Méthodes de fondu : géométrie pure en prévisualisation ; une
    // commande annulable par changement de texture, sans pseudo-RNG global.
    QCOMPARE(again.fade.texture(), 0);
    const auto beforeTexture = again.steps();
    QVERIFY(again.fade.setTexture(1));
    QTRY_COMPARE(again.fade.texture(), 1);
    QCOMPARE(again.steps(), beforeTexture + 1);
    const auto feathered = sequenceOf(again.session);
    QVERIFY(feathered.commands != faded.commands);
    QVERIFY(again.fade.setTexture(2));
    QTRY_COMPARE(again.fade.texture(), 2);
    QCOMPARE(again.steps(), beforeTexture + 2);
    const auto stippled = sequenceOf(again.session);
    QVERIFY(stippled.commands != feathered.commands);
    const auto same = again.steps();
    QVERIFY(again.fade.setTexture(2));
    QCOMPARE(again.steps(), same);
    QVERIFY(!again.fade.setTexture(4)); // 0..3 sont valides, 4 est inconnu
    QCOMPARE(again.steps(), same);
    QVERIFY(again.session.undo());
    QTRY_COMPARE(again.fade.texture(), 1);
    QVERIFY(sequenceOf(again.session).commands == feathered.commands);
    QVERIFY(again.session.undo());
    QTRY_COMPARE(again.fade.texture(), 0);

    QVERIFY(!again.fade.setCurve(42)); // unknown curve: readable refusal
    QVERIFY(!again.fade.lastOk());
    QVERIFY(again.session.undo());
    QVERIFY(again.session.undo());
    QVERIFY(sequenceOf(again.session).commands == faded.commands);

    // Edit then remove, all undoable.
    QVERIFY(again.fade.edit(QColor(10, 120, 200), false));
    QVERIFY(!again.fade.complementary());
    QVERIFY(again.fade.remove());
    QTRY_VERIFY(!again.fade.hasFade());

    // Undo of the creation restores the plain fill exactly.
    Rig plain;
    plain.addRect();
    plain.select(plain.id);
    QVERIFY(plain.fade.create(QColor(200, 30, 30), true));
    QVERIFY(plain.session.undo());
    QVERIFY(sequenceOf(plain.session).commands == base.commands);

    // Not a fill / nothing selected: refusal with a reason, no mutation.
    Rig none;
    const auto before = none.steps();
    QVERIFY(!none.fade.create(QColor(1, 2, 3), true));
    QVERIFY(!none.fade.message().isEmpty());
    QCOMPARE(none.steps(), before);
}

void StudioDigitizeTest::fadeMatchesTheService() {
    // Same parameters through the controller and through the core service: identical sequences.
    Rig viaController;
    viaController.addRect();
    viaController.select(viaController.id);
    QVERIFY(viaController.fade.create(QColor(200, 30, 30), true));
    Rig viaService;
    viaService.addRect();
    QVERIFY(createFade(viaService.session, viaService.id, FadeSettings{{200, 30, 30}, true}).ok);
    QVERIFY(sequenceOf(viaController.session).commands == sequenceOf(viaService.session).commands);
}

void StudioDigitizeTest::multicolorFadeJourney() {
    Rig rig;
    rig.addRect();
    rig.select(rig.id);
    QVERIFY(rig.fade.canCreate());
    const auto original = sequenceOf(rig.session);
    const auto depth = rig.steps();
    const QVariantList colors{QStringLiteral("#142350"), QStringLiteral("#355c93"),
                              QStringLiteral("#739cca"), QStringLiteral("#b6d5e4")};
    QVERIFY(rig.fade.createMulticolor(colors, true, 1, 0));
    QTRY_VERIFY(rig.fade.multiFade());
    QCOMPARE(rig.fade.colors().size(), 4);
    QCOMPARE(rig.session.project().embroidery_objects.size(), std::size_t{5}); // ancre + 4 couches
    QCOMPARE(rig.steps(), depth + 1);
    QVERIFY(sequenceOf(rig.session).commands != original.commands);

    // Les couches restent physiques pour la couture, mais ne sont jamais des objets éditables
    // indépendants : arbre et clic canevas renvoient à l'ancre logique.
    QCOMPARE(rig.studio.objects().size(), 1);
    const auto group = document::find_gradient_group(rig.session.project(), ObjectId{rig.id});
    QVERIFY(group.has_value());
    QVERIFY(!group->layers.empty());
    rig.studio.selectObject(QString::number(group->layers.front().value));
    QCOMPARE(rig.studio.primarySelectionId(), QString::number(rig.id));

    // Profils individuels comme Hatch Multi Blend : modification isolée,
    // refus sans mutation, et réédition des couleurs sans perdre le choix.
    const auto beforeProfile = rig.steps();
    QCOMPARE(rig.fade.layerCurve(1), 0);
    QVERIFY(rig.fade.setLayerCurve(1, 3));
    QTRY_COMPARE(rig.fade.layerCurve(1), 3);
    QCOMPARE(rig.fade.layerCurve(0), 0);
    QCOMPARE(rig.steps(), beforeProfile + 1);
    QVERIFY(rig.fade.setLayerCurve(1, 3));
    QCOMPARE(rig.steps(), beforeProfile + 1);
    QVERIFY(!rig.fade.setLayerCurve(9, 0));
    QVERIFY(!rig.fade.setLayerCurve(1, 99));
    QCOMPARE(rig.steps(), beforeProfile + 1);
    QVERIFY(rig.session.undo());
    QTRY_COMPARE(rig.fade.layerCurve(1), 0);
    QVERIFY(rig.fade.setLayerCurve(1, 4));
    QTRY_COMPARE(rig.fade.layerCurve(1), 4);
    // Le profil global doit réellement effacer la personnalisation,
    // même si l'ID global reste déjà « Linéaire ».
    QVERIFY(rig.fade.setCurve(0));
    QTRY_COMPARE(rig.fade.layerCurve(1), 0);
    QVERIFY(rig.fade.setLayerCurve(1, 4));
    QTRY_COMPARE(rig.fade.layerCurve(1), 4);

    // Déplacer la géométrie est atomique et réutilise les mêmes 4 couches.
    QVERIFY(rig.fade.setGeometry(1)); // radial
    QTRY_COMPARE(rig.fade.geometry(), 1);
    QVERIFY(rig.fade.setTexture(3)); // passé empiétant
    QTRY_COMPARE(rig.fade.texture(), 3);
    QVERIFY(rig.fade.editMulticolor(colors, true, 3, 1));
    QTRY_COMPARE(rig.fade.layerCurve(1), 4);
    // Inverser ne doit pas laisser les profils attachés aux anciens indices.
    QVERIFY(rig.fade.reverse());
    QTRY_COMPARE(rig.fade.layerCurve(2), 4);
    QVERIFY(rig.fade.reverse());
    QTRY_COMPARE(rig.fade.layerCurve(1), 4);
    // Deux fils voisins identiques : refusé (un seul fil est en revanche un dégradé valide).
    QVERIFY(!rig.fade.editMulticolor({QStringLiteral("#abcdef"), QStringLiteral("#abcdef")}, true,
                                     3, 1));
    const auto beforeNoop = rig.steps();
    QVERIFY(rig.fade.setTexture(3));
    QCOMPARE(rig.steps(), beforeNoop);

    QVariantList smaller = colors;
    smaller.removeLast();
    QVERIFY(rig.fade.editMulticolor(smaller, true, 3, 1));
    QTRY_COMPARE(rig.fade.colors().size(), 3);
    QTRY_COMPARE(rig.fade.layerCurve(1), 4);
    QCOMPARE(rig.session.project().embroidery_objects.size(), std::size_t{4}); // ancre + 3 couches

    QVERIFY(rig.fade.remove());
    QTRY_VERIFY(!rig.fade.hasFade());
    QCOMPARE(rig.session.project().embroidery_objects.size(), std::size_t{1});

    while (rig.steps() > depth) {
        QVERIFY(rig.session.undo());
    }
    QCOMPARE(rig.session.project().embroidery_objects.size(), std::size_t{1});
    QVERIFY(sequenceOf(rig.session).commands == original.commands);
}

void StudioDigitizeTest::satinColumnJourney() {
    Rig rig;
    const auto depth = rig.steps();
    QVERIFY(rig.satin.createFromRungs({}).isEmpty()); // refused: no rung
    QVERIFY(!rig.satin.lastOk());
    QCOMPARE(rig.steps(), depth);
    const auto rung = [](double x, double y0, double y1) {
        return QVariantMap{{"ax", x}, {"ay", y0}, {"bx", x}, {"by", y1}};
    };
    const auto id = rig.satin.createFromRungs({rung(-10, 0, 4), rung(0, 1, 5), rung(10, 0, 4)});
    QVERIFY(!id.isEmpty());
    QCOMPARE(rig.steps(), depth + 1);
    QTRY_VERIFY(rig.satin.isSatin());
    QCOMPARE(rig.satin.railNodesA(), 3);
    QCOMPARE(rig.satin.railNodesB(), 3);
    QCOMPARE(rig.satin.rungCount(), 3);
    QVERIFY(rig.satin.clean());
    QVERIFY(!rig.satin.diagnosis().isEmpty());
    QCOMPARE(rig.satin.rungs().size(), 3);
    const auto created = sequenceOf(rig.session);
    QVERIFY(!created.commands.empty());

    QVERIFY(rig.satin.moveRailNode("A", 1, 0.0, 1.5));
    QCOMPARE(rig.steps(), depth + 2);
    QVERIFY(sequenceOf(rig.session).commands != created.commands);
    QVERIFY(rig.session.undo());
    QVERIFY(sequenceOf(rig.session).commands == created.commands);

    QVERIFY(rig.satin.insertRailNode("B", 0, 0.5));
    QCOMPARE(rig.satin.railNodesB(), 4);
    QVERIFY(rig.satin.addRung(1, -5, 0.5, -5, 4.5));
    QCOMPARE(rig.satin.rungCount(), 4);
    QVERIFY(rig.satin.moveRung(1, -5, 0.5, -5, 4.0));
    QVERIFY(rig.satin.insertRungBetween(0));
    QVERIFY(rig.satin.removeRung(1));
    QVERIFY(rig.satin.widestGap() >= -1);
    QVERIFY(rig.satin.redundantRungIndex() >= -1);

    // Refusals: bad rail / index leave the document untouched.
    const auto before = rig.steps();
    QVERIFY(!rig.satin.moveRailNode("Z", 0, 0, 0));
    QVERIFY(!rig.satin.removeRung(999));
    QVERIFY(!rig.satin.lastOk());
    QVERIFY(!rig.satin.message().isEmpty());
    QCOMPARE(rig.steps(), before);

    // Not a satin: no rails reported.
    Rig fill;
    fill.addRect();
    fill.select(fill.id);
    QTRY_VERIFY(!fill.satin.isSatin());
}

void StudioDigitizeTest::directionGuidesJourney() {
    Rig rig;
    rig.addRect();
    rig.select(rig.id);
    QTRY_COMPARE(rig.satin.objectId(), QString::number(rig.id));
    const auto base = sequenceOf(rig.session);
    const auto depth = rig.steps();
    const auto point = [](double x, double y) { return QVariantMap{{"x", x}, {"y", y}}; };
    QVERIFY(!rig.satin.addGuide({point(0, 0)}, false)); // one point: refused
    QCOMPARE(rig.steps(), depth);
    QVERIFY(rig.satin.addGuide({point(-10, -5), point(0, 0), point(10, 5)}, false));
    QCOMPARE(rig.steps(), depth + 1); // tatami -> directional + guide in ONE step
    QTRY_VERIFY(rig.satin.guideCount() >= 1);
    QVERIFY(rig.satin.addGuide({point(-8, 8), point(8, -8)}, true));
    QTRY_COMPARE(rig.satin.breakLineCount(), 1);
    QVERIFY(rig.satin.clearGuides(true));
    QVERIFY(rig.satin.clearGuides(false));
    QTRY_COMPARE(rig.satin.guideCount(), 0);
    QVERIFY(rig.session.undo());
    QVERIFY(rig.session.undo());
    QVERIFY(rig.session.undo());
    QVERIFY(rig.session.undo());
    QVERIFY(sequenceOf(rig.session).commands == base.commands);
}

void StudioDigitizeTest::microSatinIsAnnounced() {
    Rig rig;
    QVERIFY(rig.session.applyBatch(smallDotBatch(), "Pastille").committed);
    rig.id = rig.session.project().embroidery_objects.front().id.value;
    rig.select(rig.id);

    QSignalSpy fromActions(&rig.actions, &ActionController::notice);
    QCOMPARE(rig.actions.run(QStringLiteral("satin.auto"),
                             {{"spacing_mm", "0.4"}, {"strategy", "skeleton"}}),
             QString());
    QCOMPARE(fromActions.count(), 1);
    QVERIFY(fromActions.takeFirst().at(0).toString().contains(QStringLiteral("micro-satin")));
    QVERIFY(!sequenceOf(rig.session).commands.empty());
    QVERIFY(rig.session.undo());

    rig.select(rig.id);
    InspectorController inspector(rig.studio);
    QSignalSpy fromInspector(&inspector, &InspectorController::notice);
    QCOMPARE(inspector.setStitchType(QStringLiteral("auto_satin")), QString());
    QCOMPARE(fromInspector.count(), 1);

    Rig band; // une bande ordinaire ne déclenche rien
    const auto r = band.session.applyBatch(batchAddRect({0, 0}, 40, 6), "Bande");
    QVERIFY(r.committed);
    band.select(*createdObjectId(r.report));
    QSignalSpy quiet(&band.actions, &ActionController::notice);
    QCOMPARE(band.actions.run(QStringLiteral("satin.auto"), {{"spacing_mm", "0.4"}}), QString());
    QCOMPARE(quiet.count(), 0);
}

void StudioDigitizeTest::autoGuidesThroughTheActionPalette() {
    Rig rig;
    const auto r = rig.session.applyBatch(batchAddRect({0, 0}, 40, 6), "Bande");
    QVERIFY(r.committed);
    rig.id = *createdObjectId(r.report);
    const auto base = sequenceOf(rig.session);
    rig.select(rig.id);
    const auto depth = rig.steps();
    // The catalog action works from the shape's medial axis: one undoable step that converts the
    // tatami to a directional fill and replaces its guides.
    QCOMPARE(rig.actions.run(QStringLiteral("fill.guides"), {}), QString());
    QCOMPARE(rig.steps(), depth + 1);
    rig.select(rig.id);
    QTRY_VERIFY(rig.satin.guideCount() >= 1);
    QVERIFY(sequenceOf(rig.session).commands != base.commands);
    QVERIFY(rig.session.undo());
    QVERIFY(sequenceOf(rig.session).commands == base.commands);
}

void StudioDigitizeTest::autoSatinThroughTheActionPalette() {
    Rig rig;
    const auto r = rig.session.applyBatch(batchAddRect({0, 0}, 40, 6), "Bande");
    QVERIFY(r.committed);
    rig.id = *createdObjectId(r.report);
    const auto base = sequenceOf(rig.session);
    rig.select(rig.id);
    const auto depth = rig.steps();
    QVERIFY(!rig.actions.run(QStringLiteral("satin.auto"), {{"spacing_mm", "9"}}).isEmpty());
    QCOMPARE(rig.steps(), depth); // out of range: refused, nothing changed
    for (const char* strategy : {"skeleton", "parallel_sweep", "medial_axis", "guided_satin"}) {
        QCOMPARE(rig.actions.run(QStringLiteral("satin.auto"),
                                 {{"spacing_mm", "0.35"}, {"strategy", strategy}}),
                 QString());
        QCOMPARE(rig.steps(), depth + 1);
        QVERIFY(sequenceOf(rig.session).commands != base.commands);
        QVERIFY(rig.session.undo());
        QVERIFY(sequenceOf(rig.session).commands == base.commands);
    }
}

void StudioDigitizeTest::guidedAutoSatinGuideStaysAutoSatin() {
    Rig rig;
    rig.addRect();
    rig.select(rig.id);
    QCOMPARE(rig.actions.run(QStringLiteral("satin.auto"),
                             {{"spacing_mm", "0.4"}, {"strategy", "guided_satin"}}),
             QString());
    rig.select(rig.id);
    const auto* before = rig.session.project().findEmbroidery(ObjectId{rig.id});
    QVERIFY(before != nullptr);
    QVERIFY(std::holds_alternative<document::AutoSatinParams>(before->params));
    const auto automatic = sequenceOf(rig.session);
    QVERIFY(!automatic.commands.empty());
    const auto depth = rig.steps();
    const auto point = [](double x, double y) { return QVariantMap{{"x", x}, {"y", y}}; };
    QVERIFY(rig.satin.addGuide({point(-10, 0), point(0, 1), point(10, 0)}, false));
    QCOMPARE(rig.steps(), depth + 1);
    const auto* after = rig.session.project().findEmbroidery(ObjectId{rig.id});
    QVERIFY(after != nullptr);
    const auto* satin = std::get_if<document::AutoSatinParams>(&after->params);
    QVERIFY(satin != nullptr); // no accidental conversion to directional fill
    QVERIFY(satin->strategy == document::AutoSatinStrategy::Guided);
    QCOMPARE(satin->guides.size(), std::size_t{1});
    QCOMPARE(satin->guides.front().path.size(), std::size_t{3});
    const auto guided = sequenceOf(rig.session);
    QVERIFY(!guided.commands.empty());
    QVERIFY(guided.commands != automatic.commands);

    QVERIFY(rig.satin.moveAutoSatinGuidePoint(0, 1, 0, 2));
    const auto moved = sequenceOf(rig.session);
    QVERIFY(!moved.commands.empty());
    QVERIFY(moved.commands != guided.commands);
    QCOMPARE(rig.steps(), depth + 2);
    QVERIFY(rig.session.undo());
    QVERIFY(sequenceOf(rig.session).commands == guided.commands);

    QVERIFY(rig.satin.clearGuides(false));
    const auto* cleared = rig.session.project().findEmbroidery(ObjectId{rig.id});
    QVERIFY(cleared != nullptr);
    const auto* params = std::get_if<document::AutoSatinParams>(&cleared->params);
    QVERIFY(params != nullptr);
    QVERIFY(params->guides.empty());
    QVERIFY(rig.session.undo());
    QVERIFY(rig.session.undo());
    const auto* restored = rig.session.project().findEmbroidery(ObjectId{rig.id});
    QVERIFY(restored != nullptr);
    const auto* restoredParams = std::get_if<document::AutoSatinParams>(&restored->params);
    QVERIFY(restoredParams != nullptr);
    QVERIFY(restoredParams->guides.empty());
}

void StudioDigitizeTest::textLetteringJourney() {
    Rig rig;
    const auto depth = rig.steps();
    QVERIFY(!rig.actions.run(QStringLiteral("text.add"), {{"text", ""}, {"font_file", fontFile()}})
                 .isEmpty()); // empty text: refused
    QCOMPARE(rig.steps(), depth);
    QCOMPARE(rig.actions.run(QStringLiteral("text.add"), {{"text", "Hello"},
                                                          {"cap_height_mm", "15"},
                                                          {"base", "arc"},
                                                          {"base_radius_mm", "40"},
                                                          {"font_file", fontFile()}}),
             QString());
    QCOMPARE(rig.steps(), depth + 1);
    QCOMPARE(rig.session.project().text_objects.size(), std::size_t{1});
    const auto lettered = sequenceOf(rig.session);
    QVERIFY(!lettered.commands.empty());

    // Select the letters, edit the text in one step, remove it in one step.
    rig.studio.clearSelection();
    for (const auto& e : rig.session.project().embroidery_objects) {
        rig.studio.selectObject(QString::number(e.id.value), true);
    }
    QCOMPARE(rig.actions.run(QStringLiteral("text.edit"), {{"text", "Salut"}, {"base", "line"}}),
             QString());
    QCOMPARE(rig.steps(), depth + 2);
    QCOMPARE(QString::fromStdString(rig.session.project().text_objects.front().text),
             QStringLiteral("Salut"));
    QVERIFY(rig.session.undo());
    QVERIFY(sequenceOf(rig.session).commands == lettered.commands);
    QVERIFY(rig.session.redo());
    rig.studio.clearSelection();
    for (const auto& e : rig.session.project().embroidery_objects) {
        rig.studio.selectObject(QString::number(e.id.value), true);
    }
    QCOMPARE(rig.actions.run(QStringLiteral("text.remove"), {}), QString());
    QVERIFY(rig.session.project().text_objects.empty());
    QVERIFY(rig.session.undo());
    QCOMPARE(rig.session.project().text_objects.size(), std::size_t{1});
}

// HP-TXT-002 : choisir une police de broderie, la prévisualiser, écrire, puis enregistrer une
// lettre retouchée dans sa propre police et la retrouver dans la liste.
void StudioDigitizeTest::embroideryFontJourney() {
    QTemporaryDir userFonts;
    qputenv("OPENSTITCH_USER_FONTS_DIR", QFile::encodeName(userFonts.path()));
    Rig rig;
    const auto fontNamed = [&](const QString& name) {
        for (const auto& entry : rig.actions.textFonts()) {
            if (entry.toMap().value(QStringLiteral("name")) == name) {
                return entry.toMap();
            }
        }
        return QVariantMap{};
    };
    const auto satin = fontNamed(QStringLiteral("OpenStitch Satin"));
    const auto thread = fontNamed(QStringLiteral("OpenStitch Fil"));
    QVERIFY(satin.value(QStringLiteral("stitched")).toBool());
    QVERIFY(satin.value(QStringLiteral("bundled")).toBool());
    QVERIFY(satin.value(QStringLiteral("detail")).toString().contains(QStringLiteral("mm")));
    QVERIFY(!thread.isEmpty());

    // Aperçu : les colonnes sans les passages cachés ; un trait de fil pour la police fine.
    const auto preview = [&](const QVariantMap& font, const QString& text) {
        return rig.actions.previewTextDraft(
            {}, {{"text", text}, {"font_file", font.value("path")}, {"cap_height_mm", 10}});
    };
    const auto columns = preview(satin, QStringLiteral("L"));
    QVERIFY2(!columns.contains(QStringLiteral("error")),
             qPrintable(columns.value(QStringLiteral("error")).toString()));
    QCOMPARE(columns.value(QStringLiteral("shapes")).toList().size(), 2);
    QVERIFY(!preview(thread, QStringLiteral("L")).value(QStringLiteral("shapes")).toList().empty());

    const auto fontPath = satin.value(QStringLiteral("path")).toString();
    const auto depth = rig.steps();
    QCOMPARE(rig.actions.run(QStringLiteral("text.add"),
                             {{"text", "gH"}, {"cap_height_mm", "15"}, {"font_file", fontPath}}),
             QString());
    QCOMPARE(rig.steps(), depth + 1);
    QVERIFY(!sequenceOf(rig.session).commands.empty());

    // Sélectionner le « g » : la boîte de dialogue connaît déjà la lettre, sa taille et son
    // jambage.
    rig.studio.clearSelection();
    for (const auto& e : rig.session.project().embroidery_objects) {
        if (e.name.starts_with("Lettre g")) {
            rig.studio.selectObject(QString::number(e.id.value), true);
        }
    }
    QVariantMap values;
    for (const auto& field : rig.actions.fields(QStringLiteral("text.save_glyph"))) {
        const auto map = field.toMap();
        values.insert(map.value(QStringLiteral("key")).toString(),
                      map.value(QStringLiteral("value")));
    }
    QCOMPARE(values.value(QStringLiteral("character")).toString(), QStringLiteral("g"));
    QCOMPARE(values.value(QStringLiteral("cap_height_mm")).toDouble(), 15.0);
    QVERIFY(values.value(QStringLiteral("descent_mm")).toDouble() > 2.0);
    values.insert(QStringLiteral("name"), QStringLiteral("Ma police été"));
    const auto revision = rig.session.revision();
    QCOMPARE(rig.actions.run(QStringLiteral("text.save_glyph"), values), QString());
    QCOMPARE(rig.session.revision(), revision); // le projet n'est pas touché
    const auto mine = fontNamed(QStringLiteral("Ma police été"));
    QVERIFY(mine.value(QStringLiteral("stitched")).toBool());
    QVERIFY(!mine.value(QStringLiteral("bundled")).toBool());
    QCOMPARE(rig.actions.run(QStringLiteral("text.add"),
                             {{"text", "gg"}, {"font_file", mine.value(QStringLiteral("path"))}}),
             QString());
    QCOMPARE(rig.session.project().text_objects.size(), std::size_t{2});

    values.insert(QStringLiteral("character"), QStringLiteral("gh"));
    QVERIFY(!rig.actions.run(QStringLiteral("text.save_glyph"), values).isEmpty());

    // « Importer… » : un fichier de police est pris tel quel, le font.json d'une police Ink/Stitch
    // est converti et rejoint la liste ; un autre JSON donne une raison.
    const auto picked = [&](const QString& file) {
        return rig.actions.importTextFont(QUrl::fromLocalFile(file));
    };
    QCOMPARE(picked(fontPath).value(QStringLiteral("path")).toString(), fontPath);
    QTemporaryDir source;
    const auto writeFile = [&](const QString& name, const QByteArray& bytes) {
        QFile file(source.filePath(name));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(bytes);
    };
    writeFile(QStringLiteral("font.json"),
              R"({"name":"Trait importé","size":15,"min_scale":0.5,"max_scale":2})");
    QVERIFY(picked(source.filePath(QStringLiteral("font.json"))).contains(QStringLiteral("error")));
    writeFile(QStringLiteral("ltr.svg"),
              R"(<svg xmlns:inkscape="http://www.inkscape.org/namespaces/inkscape" height="80">)"
              R"(<g inkscape:label="GlyphLayer-I" style="display:none">)"
              R"(<path d="M 5,20 V 80" style="fill:none;stroke:#000"/></g></svg>)");
    const auto imported = picked(source.filePath(QStringLiteral("font.json")));
    QVERIFY2(!imported.contains(QStringLiteral("error")),
             qPrintable(imported.value(QStringLiteral("error")).toString()));
    QVERIFY(
        imported.value(QStringLiteral("notes")).toString().contains(QStringLiteral("8 à 32 mm")));
    const auto listed = fontNamed(QStringLiteral("Trait importé"));
    QVERIFY(listed.value(QStringLiteral("stitched")).toBool());
    QCOMPARE(QFileInfo(listed.value(QStringLiteral("path")).toString()),
             QFileInfo(imported.value(QStringLiteral("path")).toString()));
    QVERIFY(!preview(listed, QStringLiteral("I")).value(QStringLiteral("shapes")).toList().empty());
    qunsetenv("OPENSTITCH_USER_FONTS_DIR");
}

void StudioDigitizeTest::microSatinNoticeInTheWindow() {
    DocumentSession session;
    StudioController studio(session);
    ActionController actions(studio);
    EditController editor(studio);
    QTemporaryDir dir;
    const auto cfg = std::filesystem::path(dir.path().toStdWString());
    FileController files(studio, &actions, dir.path());
    InspectorController inspector(studio);
    ViewController view(studio, cfg);
    ThreadController threads(studio, cfg);
    AnalysisController analysis(studio, view, cfg);
    SatinController satin(studio);
    FadeController fade(studio);
    PointEditController pointEdit(studio);
    QQmlApplicationEngine engine;
    QStringList warnings;
    connect(&engine, &QQmlApplicationEngine::warnings, this, [&](const QList<QQmlError>& errors) {
        for (const auto& e : errors) {
            warnings.push_back(e.toString());
        }
    });
    auto* ctx = engine.rootContext();
    ctx->setContextProperty(QStringLiteral("studio"), &studio);
    ctx->setContextProperty(QStringLiteral("actions"), &actions);
    ctx->setContextProperty(QStringLiteral("editor"), &editor);
    ctx->setContextProperty(QStringLiteral("files"), &files);
    ctx->setContextProperty(QStringLiteral("inspector"), &inspector);
    ctx->setContextProperty(QStringLiteral("view"), &view);
    ctx->setContextProperty(QStringLiteral("threads"), &threads);
    ctx->setContextProperty(QStringLiteral("analysis"), &analysis);
    ctx->setContextProperty(QStringLiteral("satin"), &satin);
    ctx->setContextProperty(QStringLiteral("fade"), &fade);
    ctx->setContextProperty(QStringLiteral("pointEdit"), &pointEdit);
    engine.load(QUrl(QStringLiteral("qrc:/studio/qml/Main.qml")));
    QVERIFY2(!engine.rootObjects().isEmpty(), qPrintable(warnings.join('\n')));
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    auto project = project_ops::create_empty_project({});
    QVERIFY(project.has_value());
    session.replaceProject(std::move(*project), true);
    QVERIFY(session.applyBatch(smallDotBatch(), "Pastille").committed);
    QTRY_VERIFY_WITH_TIMEOUT(!studio.busy() && studio.scene() != nullptr, 15'000);
    studio.selectObject(QString::number(session.project().embroidery_objects.front().id.value));
    QCOMPARE(actions.run(QStringLiteral("satin.auto"),
                         {{"spacing_mm", "0.4"}, {"strategy", "skeleton"}}),
             QString());
    const auto feedback = [&] { return window->property("feedbackText").toString(); };
    QTRY_VERIFY(feedback().contains(QStringLiteral("micro-satin")));
    // La confirmation d'aperçu ne l'écrase pas.
    QTest::qWait(3000);
    QVERIFY(feedback().contains(QStringLiteral("micro-satin")));
    QVERIFY(QMetaObject::invokeMethod(window, "undoWithFeedback"));
    QVERIFY(!feedback().contains(QStringLiteral("micro-satin")));
}

void StudioDigitizeTest::mainQmlHostsDigitizePanels() {
    DocumentSession session;
    StudioController studio(session);
    ActionController actions(studio);
    EditController editor(studio);
    QTemporaryDir dir;
    const auto cfg = std::filesystem::path(dir.path().toStdWString());
    FileController files(studio, &actions, dir.path());
    InspectorController inspector(studio);
    ViewController view(studio, cfg);
    ThreadController threads(studio, cfg);
    AnalysisController analysis(studio, view, cfg);
    SatinController satin(studio);
    FadeController fade(studio);
    PointEditController pointEdit(studio);
    QQmlApplicationEngine engine;
    QStringList warnings;
    connect(&engine, &QQmlApplicationEngine::warnings, this, [&](const QList<QQmlError>& errors) {
        for (const auto& e : errors) {
            warnings.push_back(e.toString());
        }
    });
    auto* ctx = engine.rootContext();
    ctx->setContextProperty(QStringLiteral("studio"), &studio);
    ctx->setContextProperty(QStringLiteral("actions"), &actions);
    ctx->setContextProperty(QStringLiteral("editor"), &editor);
    ctx->setContextProperty(QStringLiteral("files"), &files);
    ctx->setContextProperty(QStringLiteral("inspector"), &inspector);
    ctx->setContextProperty(QStringLiteral("view"), &view);
    ctx->setContextProperty(QStringLiteral("threads"), &threads);
    ctx->setContextProperty(QStringLiteral("analysis"), &analysis);
    ctx->setContextProperty(QStringLiteral("satin"), &satin);
    ctx->setContextProperty(QStringLiteral("fade"), &fade);
    ctx->setContextProperty(QStringLiteral("pointEdit"), &pointEdit);
    engine.load(QUrl(QStringLiteral("qrc:/studio/qml/Main.qml")));
    QVERIFY2(!engine.rootObjects().isEmpty(), qPrintable(warnings.join('\n')));
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    auto project = project_ops::create_empty_project({});
    QVERIFY(project.has_value());
    session.replaceProject(std::move(*project), true);
    QVERIFY(session.applyBatch(batchAddRect({0, 0}, 40, 20), "Rectangle").committed);
    QTRY_VERIFY_WITH_TIMEOUT(!studio.busy() && studio.scene() != nullptr, 15'000);
    auto* hub = named(window, "digitizeHub");
    QVERIFY(hub);
    QTRY_VERIFY(hub->property("ready").toBool());
    const auto id = session.project().embroidery_objects.front().id.value;
    studio.selectObject(QString::number(id));

    // Point edit panel drives the real controller.
    QVERIFY(press(window, "pointEditPanelButton"));
    QCOMPARE(hub->property("openPanel").toString(), QStringLiteral("points"));
    QVERIFY(press(window, "pointEditToggle"));
    QTRY_VERIFY(pointEdit.active());
    QTRY_VERIFY(pointEdit.pointCount() > 8);
    QVERIFY(press(window, "pointSelectAll"));
    QVERIFY(pointEdit.selectedCount() > 8);
    const auto depth = session.undoNames().size();
    QVERIFY(press(window, "pointToJump"));
    QCOMPARE(session.undoNames().size(), depth + 1);
    QVERIFY(press(window, "pointDiscard"));
    QTRY_COMPARE(pointEdit.state(), QStringLiteral("clean"));

    // F26-02: the real QML form must reject malformed distances, accept French
    // decimal commas as 0.5 mm (not parseFloat's erroneous 0 mm), and preserve undo.
    auto* dxField = named(window, "pointMoveDx");
    auto* dyField = named(window, "pointMoveDy");
    auto* moveButton = named(window, "pointMove");
    QVERIFY(dxField && dyField && moveButton);
    const auto pointList = pointEdit.pointsIn(-1000, -1000, 1000, 1000, 0);
    int firstMovable = -1;
    for (const auto& item : pointList) {
        const auto point = item.toMap();
        if (point.value(QStringLiteral("movable")).toBool()) {
            firstMovable = point.value(QStringLiteral("index")).toInt();
            break;
        }
    }
    QVERIFY(firstMovable >= 0);
    QVERIFY(pointEdit.selectPoint(firstMovable, false));
    const auto beforeMove = sequenceOf(session);
    const auto beforeMoveDepth = session.undoNames().size();

    QVERIFY(dxField->setProperty("text", QStringLiteral("0,5mm")));
    QTRY_VERIFY(!moveButton->isEnabled());
    QVERIFY(dxField->property("invalid").toBool());
    QCOMPARE(session.undoNames().size(), beforeMoveDepth);
    QVERIFY(dxField->setProperty("text", QStringLiteral("")));
    QTRY_VERIFY(!moveButton->isEnabled());
    QVERIFY(dxField->setProperty("text", QStringLiteral("0,5")));
    QVERIFY(dyField->setProperty("text", QStringLiteral("0")));
    QTRY_VERIFY(moveButton->isEnabled());
    QVERIFY(press(window, "pointMove"));
    QCOMPARE(session.undoNames().size(), beforeMoveDepth + 1);
    QVERIFY(sequenceOf(session).commands != beforeMove.commands);
    QVERIFY(session.undo());
    QVERIFY(sequenceOf(session).commands == beforeMove.commands);

    // Un SEUL éditeur de fondu : la section de l'inspecteur (plus de tiroir ni d'outil dédié).
    // Chaque réglage d'un fondu existant s'applique immédiatement, en un pas d'annulation.
    QVERIFY(!named(window, "fadePanelButton"));
    auto* inlineFade = named(window, "inspectorFadeSection");
    QVERIFY(inlineFade);
    // Le fondu est un type de points à part : un tatami ne propose pas d'y passer.
    QTRY_VERIFY(fade.canCreate());
    QVERIFY(!inlineFade->isVisible());
    // Création par le sélecteur de type, puis réglages appliqués immédiatement.
    QVERIFY(inspector.setStitchType(QStringLiteral("multicolor_gradient")).isEmpty());
    QTRY_VERIFY(fade.multiFade());
    QTRY_VERIFY(inlineFade->isVisible());
    QCOMPARE(fade.colors().size(), 2);
    // Barre de fils : le fil désigné se règle dans la carte.
    QTRY_VERIFY(named(window, "inspectorFadeThread1") != nullptr);
    QVERIFY(press(window, "inspectorFadeThread1"));
    auto* arrival = named(window, "inspectorFadeSelectedColor");
    QVERIFY(arrival);
    QVERIFY(arrival->setProperty("text", QStringLiteral("#ZZZZZZ")));
    QVERIFY(arrival->property("invalid").toBool());
    QVERIFY(arrival->setProperty("text", QStringLiteral("#3388aa")));
    QVERIFY(QMetaObject::invokeMethod(arrival, "editingFinished"));
    QTRY_COMPARE(fade.colors().at(1).toString(), QStringLiteral("#3388aa"));
    QVERIFY(press(window, "inspectorFadeAddColor")); // après le fil 2 : devient le fil 3
    QTRY_VERIFY(named(window, "inspectorFadeThread2") != nullptr);
    QTRY_VERIFY(fade.multiFade());
    QCOMPARE(fade.colors().size(), 3);
    QCOMPARE(fade.colors().at(1).toString(), QStringLiteral("#3388aa"));
    QCOMPARE(session.project().embroidery_objects.size(), std::size_t{4}); // ancre + 3 couches
    QCOMPARE(fade.threadLabels().size(), 3); // couleurs libres : libellés vides, jamais absents
    // L'axe est éditable au canevas pour un fondu multicolore.
    QVERIFY(!fade.axis().isEmpty());
    QVERIFY(named(window, "inspectorFadeEditAxis"));

    const auto stepDepth = [&] { return session.undoNames().size(); };
    auto fadeDepth = stepDepth();
    QVERIFY(press(window, "inspectorFadeModeOverlay"));
    QTRY_VERIFY(!fade.complementary());
    QCOMPARE(stepDepth(), fadeDepth + 1);
    // Style en tuiles : « Peint » = passé empiétant, réellement appliqué depuis le QML.
    fadeDepth = stepDepth();
    QVERIFY(press(window, "inspectorFadeStyle2"));
    QTRY_COMPARE(fade.method(), 2);
    QCOMPARE(fade.style(), 2);
    QCOMPARE(stepDepth(), fadeDepth + 1);
    // Transition simplifiée : « Nette » = profil raide, un pas.
    fadeDepth = stepDepth();
    QVERIFY(press(window, "inspectorFadeSoftness2"));
    QTRY_COMPARE(fade.curve(), 2);
    QCOMPARE(fade.softness(), 2);
    QCOMPARE(stepDepth(), fadeDepth + 1);
    // Direction en flèches : vers le haut = 90°, un pas, annulable exactement.
    fadeDepth = stepDepth();
    QVERIFY(press(window, "inspectorFadeDirection90"));
    QTRY_VERIFY(std::abs(fade.angle() - 90.0) < 0.01);
    QCOMPARE(stepDepth(), fadeDepth + 1);
    QTRY_VERIFY(named(window, "inspectorFadeDirection90")->property("checked").toBool());
    QVERIFY(session.undo());
    QTRY_VERIFY(std::abs(fade.angle()) < 0.01);
    QVERIFY(session.redo());
    QTRY_VERIFY(std::abs(fade.angle() - 90.0) < 0.01);

    // Plus de réglages : géométrie courbe, angle exact, profil détaillé.
    QVERIFY(!named(window, "inspectorFadeAdvancedSection")->isVisible());
    QVERIFY(press(window, "inspectorFadeAdvanced"));
    QTRY_VERIFY(named(window, "inspectorFadeAdvancedSection")->isVisible());
    fadeDepth = stepDepth();
    QVERIFY(press(window, "inspectorFadeGeometry2"));
    QTRY_COMPARE(fade.geometry(), 2);
    QCOMPARE(stepDepth(), fadeDepth + 1);
    auto* curveBox = named(window, "inspectorFadeCurve");
    QVERIFY(curveBox);
    QVERIFY(QMetaObject::invokeMethod(curveBox, "activated", Q_ARG(int, 3)));
    QTRY_COMPARE(fade.curve(), 3);
    QCOMPARE(fade.softness(), -1); // profil hors des trois choix simples
    auto* angleField = named(window, "inspectorFadeAngle");
    QVERIFY(angleField);
    QTRY_VERIFY(angleField->isVisible());
    fadeDepth = stepDepth();
    QVERIFY(angleField->setProperty("text", QStringLiteral("30")));
    QVERIFY(QMetaObject::invokeMethod(angleField, "editingFinished"));
    QTRY_VERIFY(std::abs(fade.angle() - 30.0) < 0.01);
    QCOMPARE(stepDepth(), fadeDepth + 1);

    // Carte du fil : ajouter, déplacer, retirer ; chaque geste est un pas et désigne le fil.
    QVERIFY(press(window, "inspectorFadeThread0"));
    QTRY_COMPARE(fade.selectedThread(), 0);
    QVERIFY(!named(window, "inspectorFadeMoveLeft")->isEnabled());
    fadeDepth = stepDepth();
    QVERIFY(press(window, "inspectorFadeAddColor"));
    QTRY_COMPARE(fade.colors().size(), 4);
    QCOMPARE(fade.selectedThread(), 1);
    QCOMPARE(stepDepth(), fadeDepth + 1);
    QCOMPARE(session.project().embroidery_objects.size(), std::size_t{5}); // ancre + 4 couches
    const auto added = fade.colors().at(1).toString();
    QVERIFY(press(window, "inspectorFadeMoveRight"));
    QTRY_COMPARE(fade.colors().at(2).toString(), added);
    QCOMPARE(fade.selectedThread(), 2);
    QVERIFY(press(window, "inspectorFadeRemoveThread"));
    QTRY_COMPARE(fade.colors().size(), 3);
    QVERIFY(!fade.colors().contains(QVariant(added)));
    QVERIFY(press(window, "inspectorFadeThread0"));
    QVERIFY(press(window, "inspectorFadeRemoveThread"));
    QTRY_COMPARE(fade.colors().size(), 2);
    QCOMPARE(fade.colors().at(0).toString(), QStringLiteral("#3388aa"));
    QVERIFY(named(window, "inspectorFadeRemoveThread")->isEnabled()); // 1 fil : dégradé
    // Clavier : la barre se parcourt aux flèches, Ctrl+flèche déplace le fil (un pas).
    auto* bar = named(window, "inspectorFadeThreadBar");
    QVERIFY(bar);
    bar->forceActiveFocus();
    QTRY_VERIFY(bar->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Home);
    QTRY_COMPARE(fade.selectedThread(), 0);
    QTest::keyClick(window, Qt::Key_Right);
    QTRY_COMPARE(fade.selectedThread(), 1);
    fadeDepth = stepDepth();
    QTest::keyClick(window, Qt::Key_Left, Qt::ControlModifier);
    QTRY_COMPARE(fade.colors().at(1).toString(), QStringLiteral("#3388aa"));
    QCOMPARE(fade.selectedThread(), 0);
    QCOMPARE(stepDepth(), fadeDepth + 1);
    // Suppr dans la barre retire le fil désigné, jamais l'objet : il reste un dégradé d'un fil.
    fadeDepth = stepDepth();
    QTest::keyClick(window, Qt::Key_Delete);
    QTRY_COMPARE(fade.colors().size(), 1);
    QCOMPARE(stepDepth(), fadeDepth + 1);
    QVERIFY(fade.hasFade());
    QTRY_VERIFY(named(window, "inspectorFadeEndDensity")->isVisible());
    auto* endDensity = named(window, "inspectorFadeEndDensity");
    fadeDepth = stepDepth();
    QVERIFY(endDensity->setProperty("text", QStringLiteral("101")));
    QTRY_VERIFY(endDensity->property("invalid").toBool());
    QVERIFY(QMetaObject::invokeMethod(endDensity, "editingFinished"));
    QCOMPARE(stepDepth(), fadeDepth);
    QVERIFY(endDensity->setProperty("text", QStringLiteral("30")));
    QVERIFY(QMetaObject::invokeMethod(endDensity, "editingFinished"));
    QTRY_VERIFY(std::abs(fade.endDensity() - 0.3) < 1e-6);
    QCOMPARE(stepDepth(), fadeDepth + 1);
    QVERIFY(session.undo()); // restore density before the existing palette undo checks
    QVERIFY(!named(window, "inspectorFadeRemoveThread")->isEnabled());
    QVERIFY(session.undo());
    QTRY_COMPARE(fade.colors().size(), 2);
    QVERIFY(session.undo());
    QTRY_COMPARE(fade.colors().at(0).toString(), QStringLiteral("#3388aa"));
    // Inverser retourne l'axe (géométrie courbe ici) sans changer l'ordre de couture.
    const double beforeReverse = fade.angle();
    QVERIFY(press(window, "inspectorFadeReverse"));
    QTRY_VERIFY(std::abs(std::abs(fade.angle() - beforeReverse) - 180.0) < 0.01);
    QCOMPARE(fade.colors().at(0).toString(), QStringLiteral("#3388aa"));
    // Formes d'un clic (contour, spirale), direction des points et écart des rangées.
    fadeDepth = stepDepth();
    QVERIFY(press(window, "inspectorFadeShape4"));
    QTRY_COMPARE(fade.geometry(), 4);
    QCOMPARE(stepDepth(), fadeDepth + 1);
    QVERIFY(!named(window, "inspectorFadeEditAxis")->isVisible()); // pas d'axe à placer
    QVERIFY(press(window, "inspectorFadeShape3"));
    QTRY_COMPARE(fade.geometry(), 3);
    QVERIFY(press(window, "inspectorFadeStitchCustom"));
    QTRY_VERIFY(fade.customStitchAngle());
    auto* stitchAngle = named(window, "inspectorFadeStitchAngle");
    QVERIFY(stitchAngle && stitchAngle->isEnabled());
    QVERIFY(stitchAngle->setProperty("text", QStringLiteral("45")));
    QVERIFY(QMetaObject::invokeMethod(stitchAngle, "editingFinished"));
    QTRY_VERIFY(std::abs(fade.stitchAngleDeg() - 45.0) < 0.01);
    fadeDepth = stepDepth();
    QVERIFY(stitchAngle->setProperty("text", QStringLiteral("45deg")));
    QTRY_VERIFY(stitchAngle->property("invalid").toBool());
    QTRY_VERIFY(!named(window, "inspectorFadeStitchCustom")->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(stitchAngle, "editingFinished"));
    QCOMPARE(stepDepth(), fadeDepth);
    QVERIFY(stitchAngle->setProperty("text", QStringLiteral("45")));
    auto* spacing = named(window, "inspectorFadeSpacing");
    QVERIFY(spacing && spacing->isVisible());
    fadeDepth = stepDepth();
    QVERIFY(spacing->setProperty("text", QStringLiteral("0,09")));
    QTRY_VERIFY(spacing->property("invalid").toBool());
    QVERIFY(QMetaObject::invokeMethod(spacing, "editingFinished"));
    QCOMPARE(stepDepth(), fadeDepth);
    QVERIFY(spacing->setProperty("text", QStringLiteral("0,6")));
    QVERIFY(QMetaObject::invokeMethod(spacing, "editingFinished"));
    QTRY_VERIFY(std::abs(fade.spacingMm() - 0.6) < 1e-6);
    QCOMPARE(stepDepth(), fadeDepth + 1);
    QVERIFY(press(window, "inspectorFadeStyle5"));
    QTRY_COMPARE(fade.method(), 1); // satin follows its rails, not a free stitch angle
    QTRY_VERIFY(!named(window, "inspectorFadeStitchCustom")->isVisible());
    QTRY_VERIFY(!spacing->isVisible());
    QVERIFY(press(window, "inspectorFadeRemove"));
    QTRY_VERIFY(!fade.hasFade());
    QCOMPARE(session.project().embroidery_objects.size(), std::size_t{1});

    // Satin panel: F19-02, numeric rail moves use full validated values
    // and bound node indices, not partial parseFloat("0,5") == 0.
    QVERIFY(press(window, "satinPanelButton"));
    QVERIFY(named(window, "satinPanel")->isVisible());
    // F23-01/F23-02: actual QML controls create undoable directional guides
    // and break lines using millimetre coordinates (without any stub action).
    auto* startX = named(window, "guideStartX");
    auto* startY = named(window, "guideStartY");
    auto* endX = named(window, "guideEndX");
    auto* endY = named(window, "guideEndY");
    auto* addGuideButton = named(window, "addDirectionGuide");
    auto* addBreakButton = named(window, "addBreakLine");
    QVERIFY(startX && startY && endX && endY && addGuideButton && addBreakButton);
    QVERIFY(!startX->isVisible());
    QVERIFY(press(window, "numericGuidesToggle"));
    QVERIFY(startX->isVisible());
    QVERIFY(startX->setProperty("text", QStringLiteral("-10mm")));
    QVERIFY(startY->setProperty("text", QStringLiteral("-5")));
    QVERIFY(endX->setProperty("text", QStringLiteral("10")));
    QVERIFY(endY->setProperty("text", QStringLiteral("5")));
    QTRY_VERIFY(!addGuideButton->isEnabled());
    QVERIFY(startX->setProperty("text", QStringLiteral("-10,0")));
    QTRY_VERIFY(addGuideButton->isEnabled());
    const auto guideDepth = session.undoNames().size();
    QVERIFY(press(window, "addDirectionGuide"));
    QCOMPARE(session.undoNames().size(), guideDepth + 1);
    QTRY_VERIFY(satin.guideCount() >= 1);
    QVERIFY(press(window, "addBreakLine"));
    QCOMPARE(session.undoNames().size(), guideDepth + 2);
    QTRY_VERIFY(satin.breakLineCount() >= 1);
    QVERIFY(session.undo());
    QVERIFY(session.undo());
    // Guides d'un remplissage sans passer par la saisie numérique : section visible, outil de
    // tracé au canevas proposé, « Guides auto » en UNE étape annulable.
    QVERIFY(press(window, "numericGuidesToggle")); // referme la saisie par coordonnées
    QTRY_VERIFY(!startX->isVisible());
    // Un tatami neuf (l'objet courant est une colonne satin, qui ne se guide pas ainsi).
    QVERIFY(session.applyBatch(batchAddRect({80, 0}, 40, 20), "Rectangle tatami").committed);
    QTRY_VERIFY_WITH_TIMEOUT(!studio.busy(), 15'000);
    studio.selectObject(QString::number(session.project().embroidery_objects.back().id.value));
    QTRY_VERIFY(satin.canGuideFill());
    QTRY_VERIFY(named(window, "fillGuidesTracePanel")->isVisible());
    QTRY_VERIFY(named(window, "fillGuidesAutoPanel")->isVisible());
    const auto autoDepth = session.undoNames().size();
    QVERIFY(press(window, "fillGuidesAutoPanel"));
    QCOMPARE(session.undoNames().size(), autoDepth + 1);
    QTRY_VERIFY(satin.guideCount() >= 1);
    QTRY_COMPARE(named(window, "fillGuidesAutoPanel")->property("text").toString(),
                 QStringLiteral("Remplacer par auto"));
    QVERIFY(session.undo()); // guides auto
    QVERIFY(session.undo()); // rectangle tatami
    const auto rung = [](double x, double y0, double y1) {
        return QVariantMap{{"ax", x}, {"ay", y0}, {"bx", x}, {"by", y1}};
    };
    const auto satinId = satin.createFromRungs({rung(-10, 0, 4), rung(0, 1, 5), rung(10, 0, 4)});
    QVERIFY(!satinId.isEmpty());
    studio.selectObject(satinId);
    QTRY_VERIFY(satin.isSatin());

    // Le satin passe par le meme editeur de l'inspecteur : satin entrelace.
    QTRY_VERIFY(fade.satinTarget());
    QTRY_VERIFY(fade.canCreate());
    QVERIFY(!named(window, "inspectorFadeSection")->isVisible());
    QVERIFY(inspector.setStitchType(QStringLiteral("multicolor_gradient")).isEmpty());
    QTRY_VERIFY(fade.multiFade());
    QCOMPARE(fade.colors().size(), 2);
    QCOMPARE(fade.style(), 5);
    QVERIFY(press(window, "inspectorFadeRemove"));
    QTRY_VERIFY(!fade.hasFade());
    // Le panneau Satin est resté ouvert (le fondu n'a plus de tiroir qui le remplaçait).
    if (hub->property("openPanel").toString() != QStringLiteral("satin")) {
        QVERIFY(press(window, "satinPanelButton"));
    }
    QTRY_COMPARE(hub->property("openPanel").toString(), QStringLiteral("satin"));
    auto* xField = named(window, "satinNodeX");
    auto* yField = named(window, "satinNodeY");
    auto* railNode = named(window, "satinNode");
    auto* moveRail = named(window, "satinMoveNode");
    QVERIFY(xField && yField && railNode && moveRail);
    QTRY_COMPARE(railNode->property("to").toInt(), 2);
    QVERIFY(xField->setProperty("text", QStringLiteral("0,5mm")));
    QVERIFY(yField->setProperty("text", QStringLiteral("1,5")));
    QTRY_VERIFY(!moveRail->isEnabled());
    QVERIFY(xField->property("invalid").toBool());
    QVERIFY(xField->setProperty("text", QStringLiteral("0,5")));
    QTRY_VERIFY(moveRail->isEnabled());
    const auto railDepth = session.undoNames().size();
    QVERIFY(press(window, "satinMoveNode"));
    QCOMPARE(session.undoNames().size(), railDepth + 1);
    QVERIFY(session.undo());
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
}

QTEST_MAIN(StudioDigitizeTest)
#include "test_studio_digitize.moc"
