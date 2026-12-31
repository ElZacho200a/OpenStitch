// SPDX-License-Identifier: Apache-2.0
#include <QCommandLineParser>
#include <QFileOpenEvent>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QTimer>

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <algorithm>
#include <filesystem>
#include <memory>

#include "openstitch/core/app_info.hpp"

#include "action_controller.hpp"
#include "analysis_controller.hpp"
#include "applique_controller.hpp"
#include "boundary_blend_controller.hpp"
#include "colour_plan_controller.hpp"
#include "companion_controller.hpp"
#include "detail_zone_controller.hpp"
#include "digitize_gestures.hpp"
#include "edit_controller.hpp"
#include "fade_controller.hpp"
#include "file_controller.hpp"
#include "fix_controller.hpp"
#include "object_pick_controller.hpp"
#ifdef OPENSTITCH_HAS_SCRIPTING
#include "script_controller.hpp"
#endif
#include "frame_probe.hpp"
#include "gpu_canvas.hpp"
#include "help_controller.hpp"
#include "history_controller.hpp"
#include "image_controller.hpp"
#include "image_space_controller.hpp"
#include "inspector_controller.hpp"
#include "point_edit_controller.hpp"
#include "points_space_controller.hpp"
#include "preferences_controller.hpp"
#include "production_sheet_controller.hpp"
#include "pull_controller.hpp"
#include "qml_dev_loader.hpp"
#include "region_controller.hpp"
#include "satin_controller.hpp"
#include "segmentation_space_controller.hpp"
#include "studio_controller.hpp"
#include "studio_fonts.hpp"
#include "theme_controller.hpp"
#include "thread_controller.hpp"
#include "tool_controller.hpp"
#include "usage_controller.hpp"
#include "vector_controller.hpp"
#include "vector_space_controller.hpp"
#include "view_controller.hpp"
#include "workspace_controller.hpp"

using namespace openstitch::desktop_v2;
using namespace openstitch::desktop_v2::studio;

namespace {

// macOS : un double-clic dans le Finder n'arrive pas en argument mais par cet événement. Le
// fichier suit le même chemin qu'un fichier déposé dans la fenêtre.
class FileOpenFilter final : public QObject {
public:
    explicit FileOpenFilter(FileController& files) : files_(files) {}

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::FileOpen) {
            files_.openDropped({static_cast<QFileOpenEvent*>(event)->url()});
            return true;
        }
        return QObject::eventFilter(watched, event);
    }

private:
    FileController& files_;
};

} // namespace

int main(int argc, char** argv) {
    // Qt garde le QML compilé dans un cache commun à toutes les versions de Studio. Quand une autre
    // version le réécrit, celle qui est ouverte finit par lire le code de l'autre et plante. On ne
    // garde que le code compilé d'avance dans les binaires ; à fixer avant le premier moteur QML.
    if (!qEnvironmentVariableIsSet("QML_DISK_CACHE"))
        qputenv("QML_DISK_CACHE", "aot");
    auto format = QSurfaceFormat::defaultFormat();
    format.setSamples(4);
    QSurfaceFormat::setDefaultFormat(format);
    QGuiApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("OpenStitch Studio"));
    QCoreApplication::setApplicationVersion(QString::fromUtf8(openstitch::kAppVersion));
    QIcon appIcon;
    for (const int size : {16, 24, 32, 48, 64, 128, 256}) {
        appIcon.addFile(QStringLiteral(":/studio/brand/icone-neo-%1.png").arg(size),
                        QSize(size, size));
    }
    QGuiApplication::setWindowIcon(appIcon);
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Numérisation libre pour broderie machine"));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("project"), QStringLiteral("Projet .osp à ouvrir"));
    parser.addOption({QStringLiteral("software"), QStringLiteral("Rendu CPU Qt Quick explicite")});
    parser.addOption({QStringLiteral("screenshot"),
                      QStringLiteral("Capture réelle Qt, puis quitte"), QStringLiteral("png")});
    parser.addOption(
        {QStringLiteral("open-space"),
         QStringLiteral("Recette : ouvre cet espace (image, segmentation, vector, points)"),
         QStringLiteral("espace")});
    parser.addOption({QStringLiteral("select-object"),
                      QStringLiteral("Sélection initiale par identifiant (recette reproductible)"),
                      QStringLiteral("id")});
    parser.addOption({QStringLiteral("digitize-mode"),
                      QStringLiteral("Recette : active ce geste du canevas après l'ouverture "
                                     "(points, satin, guide, break, rungs, fade)"),
                      QStringLiteral("geste")});
    parser.addOption({QStringLiteral("hover-at"),
                      QStringLiteral("Recette : survol simulé avant --screenshot, en mm modèle "
                                     "(montre les nœuds du guide survolé)"),
                      QStringLiteral("x,y")});
    parser.addOption(
        {QStringLiteral("open-panels"),
         QStringLiteral(
             "Recette : ouvre ces panneaux avant --screenshot (liste séparée par des "
             "virgules : vue, fils, analyse, satin, fondu, points, tirage, applique, corriger, "
             "script, script-apercu (tout sélectionner puis aperçu du script), "
             "inspecteur, preferences, fiche (fiche de production), avances, recherche:<texte>, "
             "simple (mode Simple), simple-couleurs (étape des couleurs), "
             "simple-creer (puis création depuis l'image), simple-image, simple-confirmer, "
             "simple-lecture, simple-texte, simple-prenom, simple-forme, simple-reduire, "
             "simple-tout, simple-couper ; un seul panneau à la fois "
             "par groupe, le dernier gagne)"),
         QStringLiteral("liste")});
    parser.addOption({QStringLiteral("theme"),
                      QStringLiteral("Recette : active ce thème (identifiant, ex. bubblegum)"),
                      QStringLiteral("id")});
    parser.addOption({QStringLiteral("theme-gallery"),
                      QStringLiteral("Recette : ouvre la galerie des composants du thème")});
    parser.addOption({QStringLiteral("realistic"),
                      QStringLiteral("Force le rendu réaliste (déjà le défaut hors --software)")});
    parser.addOption({QStringLiteral("flat"),
                      QStringLiteral("Démarre en rendu filaire au lieu du rendu réaliste")});
    parser.addOption(
        {QStringLiteral("window-size"),
         QStringLiteral("Recette : taille logique de la fenêtre, LARGEURxHAUTEUR (ex. 1280x720)"),
         QStringLiteral("taille")});
    parser.addOption(
        {QStringLiteral("frame-stats"),
         QStringLiteral("Mesure les frames de la vraie fenêtre, écrit ce JSON, quitte"),
         QStringLiteral("json")});
    parser.addOption(
        {QStringLiteral("frame-scenario"),
         QStringLiteral(
             "Scénario de mesure : idle (défaut), pan, select, click, click-jitter ou delete"),
         QStringLiteral("scenario"), QStringLiteral("idle")});
    parser.addOption({QStringLiteral("frame-seconds"), QStringLiteral("Durée de la mesure (s)"),
                      QStringLiteral("s"), QStringLiteral("8")});
    parser.process(app);
    if (parser.isSet(QStringLiteral("screenshot"))) {
        // Une capture de recette ne lit ni n'écrit l'état de l'utilisateur.
        QStandardPaths::setTestModeEnabled(true);
    }
    {
        // Default font of every Qt control (Theme.fontFamily / Theme.bodySize): a control that is
        // not a Studio* component must still use the Studio type face, never the Qt default.
        registerStudioFonts();
        const auto family = QStringLiteral("Segoe UI Variable");
        const auto substitute = substituteFamily(family);
        QFont base(substitute.isEmpty() ? family : substitute);
        base.setPixelSize(12);
        QGuiApplication::setFont(base);
    }
    if (parser.isSet(QStringLiteral("software"))) {
        QQuickWindow::setSceneGraphBackend(QStringLiteral("software"));
    }
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    qmlRegisterType<GpuCanvas>("OpenStitch.Studio", 1, 0, "GpuCanvas");
    qmlRegisterUncreatableType<StudioController>("OpenStitch.Studio", 1, 0, "StudioController",
                                                 QStringLiteral("Provided by the application"));
    DocumentSession session;
    StudioController controller(session);
    HistoryController history(controller);
    ActionController actions(controller);
    EditController editor(controller);
    // Recette (--screenshot) : état de fichiers vierge (pas de reprise d'autosave, pas de fichiers
    // récents) pour qu'une capture ne dépende jamais du travail en cours de l'utilisateur ni
    // n'écrive dans son autosave.
    QTemporaryDir recipeState;
    FileController files(controller, &actions,
                         parser.isSet(QStringLiteral("screenshot")) && recipeState.isValid()
                             ? recipeState.path()
                             : QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
    InspectorController inspector(controller);
    ToolController tools(controller);
    // Journal d'usage local (docs/source/usage-log.md) : jamais envoyé, désactivable.
    UsageLog usageLog(UsageController::defaultOptions(QCoreApplication::applicationVersion()));
    UsageController usage(usageLog);
    usage.record(QStringLiteral("session"), QStringLiteral("start"));
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &usage,
                     [&usage] { usage.record(QStringLiteral("session"), QStringLiteral("end")); });
    usage.observe(actions, tools);
    VectorController vectors(controller);
    const std::filesystem::path configDir(
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation).toStdWString());
    ViewController view(controller, configDir);
    ThreadController threads(controller, configDir);
    AnalysisController analysis(controller, view, configDir);
    ImageController imageTools(controller);
    RegionController regionTools(controller, imageTools);
    DetailZoneController detailZones(controller, imageTools);
    ObjectPickController objectPicker(controller, imageTools);
    DetailZoneController lineworkZones(controller, imageTools,
                                       openstitch::document::MaskKind::Linework);
    ImageSpaceController imageSpace(controller, imageTools);
    ColourPlanController colourPlan(controller, imageTools, imageSpace);
    SegmentationSpaceController segmentationSpace(controller, imageTools, regionTools);
    SatinController satin(controller);
    FadeController fade(controller);
    BoundaryBlendController boundaryBlend(controller);
    PointEditController pointEdit(controller);
    PreferencesController prefs(configDir);
    // Moteur de thèmes : thèmes livrés (<exe>/themes) et thèmes importés (AppData/themes).
    ThemeController themeEngine(ThemeController::defaultBuiltinDir(), configDir / "themes", &prefs);
    if (parser.isSet(QStringLiteral("theme"))) {
        (void)themeEngine.activate(parser.value(QStringLiteral("theme")), /*persist=*/false);
    }
    HelpController help;
    CompanionController companion(controller);
    DigitizeGestures digitizer(controller, pointEdit, fade, satin);
    PullController pull(controller, &inspector);
    AppliqueController applique(controller, inspector);
    FixController fix(controller);
#ifdef OPENSTITCH_HAS_SCRIPTING
    ScriptController selectionScript(controller);
#endif
    PointsSpaceController pointsSpace(controller);
    ProductionSheetController productionSheet(controller);
    VectorSpaceController vectorStage(controller);
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("pointsSpace"), &pointsSpace);
    engine.rootContext()->setContextProperty(QStringLiteral("productionSheet"), &productionSheet);
    engine.rootContext()->setContextProperty(QStringLiteral("digitizer"), &digitizer);
    engine.rootContext()->setContextProperty(QStringLiteral("pull"), &pull);
    engine.rootContext()->setContextProperty(QStringLiteral("applique"), &applique);
    engine.rootContext()->setContextProperty(QStringLiteral("fix"), &fix);
#ifdef OPENSTITCH_HAS_SCRIPTING
    engine.rootContext()->setContextProperty(QStringLiteral("selectionScript"), &selectionScript);
#endif
    engine.addImageProvider(QStringLiteral("prepare"), imageTools.createProvider());
    engine.rootContext()->setContextProperty(QStringLiteral("satin"), &satin);
    engine.rootContext()->setContextProperty(QStringLiteral("fade"), &fade);
    engine.rootContext()->setContextProperty(QStringLiteral("boundaryBlend"), &boundaryBlend);
    engine.rootContext()->setContextProperty(QStringLiteral("prefs"), &prefs);
    engine.rootContext()->setContextProperty(QStringLiteral("themeEngine"), &themeEngine);
    engine.rootContext()->setContextProperty(QStringLiteral("usage"), &usage);
    engine.rootContext()->setContextProperty(QStringLiteral("help"), &help);
    engine.rootContext()->setContextProperty(QStringLiteral("companion"), &companion);
    engine.rootContext()->setContextProperty(QStringLiteral("pointEdit"), &pointEdit);
    engine.rootContext()->setContextProperty(QStringLiteral("editor"), &editor);
    engine.rootContext()->setContextProperty(QStringLiteral("studio"), &controller);
    engine.rootContext()->setContextProperty(QStringLiteral("history"), &history);
    engine.rootContext()->setContextProperty(QStringLiteral("actions"), &actions);
    engine.rootContext()->setContextProperty(QStringLiteral("files"), &files);
    engine.rootContext()->setContextProperty(QStringLiteral("inspector"), &inspector);
    engine.rootContext()->setContextProperty(QStringLiteral("tools"), &tools);
    engine.rootContext()->setContextProperty(QStringLiteral("vectors"), &vectors);
    engine.rootContext()->setContextProperty(QStringLiteral("vectorStage"), &vectorStage);
    engine.rootContext()->setContextProperty(QStringLiteral("view"), &view);
    engine.rootContext()->setContextProperty(QStringLiteral("threads"), &threads);
    engine.rootContext()->setContextProperty(QStringLiteral("analysis"), &analysis);
    engine.rootContext()->setContextProperty(QStringLiteral("imageTools"), &imageTools);
    engine.rootContext()->setContextProperty(QStringLiteral("imageSpace"), &imageSpace);
    engine.rootContext()->setContextProperty(QStringLiteral("regionTools"), &regionTools);
    engine.rootContext()->setContextProperty(QStringLiteral("colourPlan"), &colourPlan);
    engine.rootContext()->setContextProperty(QStringLiteral("detailZones"), &detailZones);
    engine.rootContext()->setContextProperty(QStringLiteral("objectPicker"), &objectPicker);
    engine.rootContext()->setContextProperty(QStringLiteral("lineworkZones"), &lineworkZones);
    engine.rootContext()->setContextProperty(QStringLiteral("segmentationSpace"),
                                             &segmentationSpace);
    // Mode QML externe (opt-in, Studio Dev) : repli sur les ressources embarquées sinon.
    const auto qmlSource = decideQmlSource(qmlSourceInputsFromBuild());
    if (qmlSource.external) {
        qInfo("%s", qPrintable(qmlSource.reason));
    }
    engine.load(qmlSource.mainUrl);
    if (engine.rootObjects().isEmpty()) {
        return 2;
    }
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    if (!window) {
        return 2;
    }
    // Recette « ia-segmenter » : la capture attend que l'analyse ait démarré puis fini.
    bool recipeAiPending = false;
    // Recette « satin-comparatif » : la capture attend que le panneau ait défilé jusqu'au satin.
    bool recipeScrollPending = false;
    // Recette « script-apercu » (SCRIPT-01) : tout sélectionner puis lancer l'aperçu du script ;
    // la capture attend son résultat.
    [[maybe_unused]] bool recipeScriptPreview = false;
    bool recipeScriptPending = false;
    // Recettes « simple… » (UX-NOVICE-01) : la capture attend le mode Simple et sa création.
    // Exécutées l'une après l'autre, dans l'ordre de la liste.
    int recipeSimpleQueued = 0;
    int recipeSimpleDone = 0;
    if (parser.isSet(QStringLiteral("open-panels"))) {
        const auto names =
            parser.value(QStringLiteral("open-panels")).split(QLatin1Char(','), Qt::SkipEmptyParts);
        // Chaque espace a son propre « viewHub » : prendre celui de l'espace actif, sinon la
        // capture dépend de l'espace chargé par la séance précédente.
        const auto activeHub = [window](const QString& name) -> QObject* {
            const auto hubs = window->findChildren<QObject*>(name);
            for (auto* hub : hubs) {
                if (hub->property("active").toBool()) {
                    return hub;
                }
            }
            return hubs.isEmpty() ? nullptr : hubs.first();
        };
        auto* viewHub = activeHub(QStringLiteral("viewHub"));
        auto* digitizeHub = window->findChild<QObject*>(QStringLiteral("digitizeHub"));
        for (const auto& raw : names) {
            const auto name = raw.trimmed().toLower();
            if (name == QStringLiteral("premier-lancement")) {
                QMetaObject::invokeMethod(window, "askExperienceMode");
                continue;
            }
            if (name.startsWith(QStringLiteral("simple"))) {
                window->setProperty("simpleMode", true);
                auto* steps = new QTimer(&app);
                steps->setInterval(100);
                QObject::connect(
                    steps, &QTimer::timeout, &app,
                    [window, steps, name, &controller, &files, &imageTools, &regionTools,
                     &colourPlan, &recipeSimpleDone, rank = recipeSimpleQueued++, calm = 0,
                     started = false]() mutable {
                        if (rank != recipeSimpleDone) {
                            return;
                        }
                        auto* space = window->findChild<QObject*>(QStringLiteral("simpleSpace"));
                        if (space == nullptr || controller.busy() || files.busy() ||
                            imageTools.busy() || regionTools.busy() || colourPlan.busy()) {
                            calm = 0;
                            return;
                        }
                        if (++calm < 5) {
                            return;
                        }
                        if (!started) {
                            started = true;
                            calm = 0;
                            QMetaObject::invokeMethod(space, "attachView");
                            if (name == QStringLiteral("simple-creer")) {
                                QMetaObject::invokeMethod(space, "create");
                            } else if (name == QStringLiteral("simple-couleurs")) {
                                space->setProperty("requestedView", QStringLiteral("source"));
                                QMetaObject::invokeMethod(space, "chooseColours",
                                                          Q_ARG(QVariant, 0));
                            } else if (name == QStringLiteral("simple-image")) {
                                space->setProperty("requestedView", QStringLiteral("source"));
                            } else if (name == QStringLiteral("simple-confirmer")) {
                                space->setProperty("requestedView", QStringLiteral("source"));
                                QMetaObject::invokeMethod(space, "requestCreate");
                            } else if (name == QStringLiteral("simple-lecture")) {
                                QMetaObject::invokeMethod(space, "startPlayback");
                            } else if (name == QStringLiteral("simple-texte")) {
                                QMetaObject::invokeMethod(space, "addText");
                            } else if (name == QStringLiteral("simple-prenom")) {
                                // Texte saisi puis appliqué, comme au clavier.
                                QMetaObject::invokeMethod(space, "addText");
                                auto* editorItem =
                                    window->findChild<QObject*>(QStringLiteral("textCanvasEditor"));
                                auto* input =
                                    window->findChild<QObject*>(QStringLiteral("textCanvasInput"));
                                if (editorItem != nullptr && input != nullptr) {
                                    input->setProperty("text", QStringLiteral("Camille"));
                                    QMetaObject::invokeMethod(editorItem, "apply");
                                }
                            } else if (name == QStringLiteral("simple-forme")) {
                                QMetaObject::invokeMethod(space, "addShape",
                                                          Q_ARG(QVariant, QStringLiteral("heart")));
                            } else if (name == QStringLiteral("simple-reduire")) {
                                QMetaObject::invokeMethod(space, "shrinkToHoop");
                            } else if (name == QStringLiteral("simple-tout")) {
                                QMetaObject::invokeMethod(space, "selectAll");
                            } else if (name == QStringLiteral("simple-couper")) {
                                QMetaObject::invokeMethod(space, "startCut");
                            }
                            QMetaObject::invokeMethod(space, "fit");
                            return;
                        }
                        steps->stop();
                        ++recipeSimpleDone;
                    });
                steps->start();
                continue;
            }
            // Ouverture directe d'un espace (recette / capture) : « espace-segmentation », ...
            if (name.startsWith(QStringLiteral("espace-"))) {
                if (auto* workspace = window->findChild<WorkspaceController*>()) {
                    workspace->setCurrent(name.mid(7));
                    viewHub = activeHub(QStringLiteral("viewHub"));
                    digitizeHub = window->findChild<QObject*>(QStringLiteral("digitizeHub"));
                }
            } else if (name == QStringLiteral("vue") && viewHub) {
                viewHub->setProperty("openPanel", QStringLiteral("view"));
            } else if (name == QStringLiteral("fils") && viewHub) {
                viewHub->setProperty("openPanel", QStringLiteral("threads"));
            } else if (name == QStringLiteral("analyse") && viewHub) {
                viewHub->setProperty("openPanel", QStringLiteral("analysis"));
            } else if (digitizeHub &&
                       (name == QStringLiteral("satin") || name == QStringLiteral("points") ||
                        name == QStringLiteral("applique"))) {
                digitizeHub->setProperty("openPanel", name);
            } else if (digitizeHub && (name == QStringLiteral("script") ||
                                       name == QStringLiteral("script-apercu"))) {
                digitizeHub->setProperty("openPanel", QStringLiteral("script"));
                recipeScriptPreview = name == QStringLiteral("script-apercu");
            } else if (digitizeHub && name == QStringLiteral("corriger")) {
                digitizeHub->setProperty("openPanel", QStringLiteral("fix"));
            } else if (digitizeHub && name == QStringLiteral("fondu")) {
                digitizeHub->setProperty("openPanel", QStringLiteral("fade"));
            } else if (digitizeHub && name == QStringLiteral("tirage")) {
                digitizeHub->setProperty("openPanel", QStringLiteral("pull"));
            } else if (name == QStringLiteral("espace-image")) {
                for (auto* child : window->findChildren<QObject*>()) {
                    if (QByteArray(child->metaObject()->className())
                            .contains("WorkspaceController")) {
                        child->setProperty("current", QStringLiteral("image"));
                        break;
                    }
                }
            } else if (name == QStringLiteral("traits-fins")) {
                // Recette (SEG-FINE-01) : espace Segmentation avec la case « traits fins » cochée,
                // pour inspecter le texte d'aide aux deux tailles de la grille de captures.
                if (auto* section =
                        window->findChild<QObject*>(QStringLiteral("segmentationSection"))) {
                    // L'aperçu en direct reste actif : le changement relance l'aperçu, que la
                    // capture montre avec les fils retrouvés.
                    section->setProperty("fineStructures", true);
                }
            } else if (name == QStringLiteral("satin-comparatif") ||
                       name == QStringLiteral("satin-sans") ||
                       name == QStringLiteral("satin-perime")) {
                // Recette (CX05) : onglet Segmentation, panneau défilé jusqu'au bloc BRODERIE sous
                // « Appliquer ». « satin-comparatif » : satin et « meilleur satin » cochés,
                // réglages avancés dépliés ; « satin-sans » : satin décoché, « meilleur satin »
                // grisé ; « satin-perime » : satin coché APRÈS le chargement du projet, ses objets
                // deviennent à régénérer (bouton sous BRODERIE).
                const bool satinOn = name == QStringLiteral("satin-comparatif");
                const bool satinLate = name == QStringLiteral("satin-perime");
                if (satinOn) {
                    controller.setSatinOptions({{QStringLiteral("satin_bands"), true},
                                                {QStringLiteral("satin_compare"), true}});
                }
                recipeScrollPending = true;
                auto* scroll = new QTimer(&app);
                scroll->setInterval(100);
                QObject::connect(
                    scroll, &QTimer::timeout, &app,
                    [window, scroll, &imageTools, &regionTools, &controller, &recipeScrollPending,
                     satinOn, satinLate, ticks = 0]() mutable {
                        auto* panels =
                            window->findChild<QObject*>(QStringLiteral("segmentationPanels"));
                        if (panels == nullptr || !imageTools.hasImage() ||
                            !regionTools.hasSegmentation()) {
                            return;
                        }
                        if (satinLate && ticks == 0) {
                            controller.setSatinOptions({{QStringLiteral("satin_bands"), true}});
                        }
                        panels->setProperty("tab", 0);
                        auto* section =
                            panels->findChild<QObject*>(QStringLiteral("segmentationSection"));
                        auto* target =
                            panels->findChild<QQuickItem*>(QStringLiteral("segApplyButton"));
                        if (section == nullptr || target == nullptr) {
                            return;
                        }
                        section->setProperty("satinAdvancedOpen", satinOn);
                        QQuickItem* flick = target->parentItem();
                        while (flick != nullptr && !flick->inherits("QQuickFlickable")) {
                            flick = flick->parentItem();
                        }
                        // Quelques passes : la mise en page se stabilise après le chargement.
                        if (flick != nullptr) {
                            auto* content = flick->property("contentItem").value<QQuickItem*>();
                            const double y =
                                content ? target->mapToItem(content, QPointF(0, 0)).y() : 0.0;
                            const double maxY =
                                flick->property("contentHeight").toDouble() - flick->height();
                            flick->setProperty("contentY",
                                               std::clamp(y - 40.0, 0.0, std::max(0.0, maxY)));
                        }
                        if (++ticks >= 8) {
                            scroll->stop();
                            recipeScrollPending = false;
                        }
                    });
                scroll->start();
            } else if (name == QStringLiteral("avances")) {
                // Recette : réglages avancés de l'inspecteur Points déjà affichés.
                inspector.setShowAdvanced(true);
            } else if (name.startsWith(QStringLiteral("recherche:"))) {
                // Recette : « recherche:lisse » préremplit la recherche de réglage.
                inspector.setQuery(raw.trimmed().mid(10));
            } else if (name == QStringLiteral("inspecteur")) {
                window->setProperty("editOpen", true);
            } else if (name == QStringLiteral("preferences")) {
                QMetaObject::invokeMethod(window, "openPreferences");
            } else if (name == QStringLiteral("fiche")) {
                if (auto* panel = window->findChild<QObject*>(QStringLiteral("filePanel"))) {
                    QMetaObject::invokeMethod(panel, "openProductionSheet");
                }
            } else if (name == QStringLiteral("ia") || name == QStringLiteral("ia-segmenter")) {
                // Recette : onglet « IA » de l'espace Segmentation ; « ia-segmenter » lance en plus
                // l'analyse (moteur : OPENSTITCH_AI_RECIPE_ENGINE, vide = backend préféré).
                if (auto* panels =
                        window->findChild<QObject*>(QStringLiteral("segmentationPanels"))) {
                    panels->setProperty("tab", 2);
                }
                if (name == QStringLiteral("ia-segmenter")) {
                    // Le document charge en tâche de fond : on attend l'image avant de lancer.
                    recipeAiPending = true;
                    auto* waitImage = new QTimer(&app);
                    waitImage->setInterval(100);
                    QObject::connect(waitImage, &QTimer::timeout, &app,
                                     [&imageTools, &recipeAiPending, waitImage] {
                                         if (!imageTools.hasImage()) {
                                             return;
                                         }
                                         waitImage->stop();
                                         recipeAiPending = false;
                                         imageTools.applyAiSegmentation(
                                             {{QStringLiteral("engine"),
                                               qEnvironmentVariable("OPENSTITCH_AI_RECIPE_ENGINE")},
                                              {QStringLiteral("refine"), true}});
                                     });
                    waitImage->start();
                }
            }
        }
    }
    if (parser.isSet(QStringLiteral("theme-gallery"))) {
        QMetaObject::invokeMethod(window, "openThemeGallery");
    }
    if (parser.isSet(QStringLiteral("window-size"))) {
        // Captures aux largeurs de référence (1280x720, 1920x1200…) : la taille minimale de la
        // fenêtre reste appliquée par Qt.
        const auto parts =
            parser.value(QStringLiteral("window-size")).toLower().split(QLatin1Char('x'));
        const int w = parts.size() == 2 ? parts[0].toInt() : 0;
        const int h = parts.size() == 2 ? parts[1].toInt() : 0;
        if (w > 0 && h > 0) {
            window->resize(w, h);
        }
    }
    // Le rendu réaliste (fil en relief sur tissu clair) est le visage par défaut de Studio. Le
    // repli CPU étant coûteux, --software démarre en filaire ; --flat le force, --realistic aussi.
    if (parser.isSet(QStringLiteral("realistic")) ||
        (!parser.isSet(QStringLiteral("flat")) && !parser.isSet(QStringLiteral("software")))) {
        view.setRealistic(true);
    }
    if (parser.isSet(QStringLiteral("open-space"))) {
        if (auto* workspace = window->findChild<WorkspaceController*>()) {
            workspace->setCurrent(parser.value(QStringLiteral("open-space")));
        }
    }
    if (parser.isSet(QStringLiteral("select-object"))) {
        const auto id = parser.value(QStringLiteral("select-object"));
        QObject::connect(&controller, &StudioController::loadFinished, &app, [&, id](bool success) {
            if (success) {
                controller.selectObject(id);
            }
        });
    }
    if (parser.isSet(QStringLiteral("digitize-mode"))) {
        // Connecté APRÈS --select-object : le geste s'ouvre sur l'objet déjà sélectionné.
        const auto mode = parser.value(QStringLiteral("digitize-mode"));
        QObject::connect(&controller, &StudioController::loadFinished, &app,
                         [&digitizer, mode](bool success) {
                             if (success) {
                                 digitizer.setMode(mode);
                             }
                         });
    }
#ifdef OPENSTITCH_HAS_SCRIPTING
    if (recipeScriptPreview) {
        recipeScriptPending = true;
        QObject::connect(&controller, &StudioController::loadFinished, &app, [&](bool success) {
            if (!success) {
                return;
            }
            (void)editor.selectAll();
            QObject::connect(&selectionScript, &ScriptController::busyChanged, &app, [&] {
                if (!selectionScript.busy()) {
                    recipeScriptPending = false;
                }
            });
            selectionScript.preview();
            if (!selectionScript.busy()) {
                recipeScriptPending = false;
            }
        });
    }
#endif
    FileOpenFilter fileOpenFilter(files);
    app.installEventFilter(&fileOpenFilter);
    QString startupPath;
    if (!parser.positionalArguments().isEmpty()) {
        startupPath = QDir::current().absoluteFilePath(parser.positionalArguments().first());
    } else if (!parser.isSet(QStringLiteral("screenshot"))) {
        // Session restore: reopen the file left open at the last quit, if it still exists.
        const auto last = prefs.session().value(QStringLiteral("file")).toString();
        if (!last.isEmpty() && QFileInfo::exists(last)) {
            startupPath = last;
        }
    }
    if (!startupPath.isEmpty()) {
        files.openPath(startupPath);
        window->setProperty("startupOpening", controller.busy() || files.busy());
    }
    if (!prefs.experienceModeChosen() && !parser.isSet(QStringLiteral("screenshot")) &&
        !parser.isSet(QStringLiteral("frame-stats"))) {
        QMetaObject::invokeMethod(window, "askExperienceMode");
    }
    std::unique_ptr<FrameProbe> probe;
    if (parser.isSet(QStringLiteral("frame-stats"))) {
        probe = std::make_unique<FrameProbe>(*window, parser.value(QStringLiteral("frame-stats")),
                                             parser.value(QStringLiteral("frame-scenario")),
                                             parser.value(QStringLiteral("frame-seconds")).toInt());
        // Départ après la scène de points ET quelques frames d'installation (QML + GPU).
        QObject::connect(&controller, &StudioController::loadFinished, &app, [&](bool success) {
            if (!success) {
                app.exit(3);
                return;
            }
            QTimer::singleShot(1500, &app, [&] {
                auto* canvas = window->findChild<GpuCanvas*>(QStringLiteral("studioCanvas"));
                probe->start(canvas ? canvas : window->findChild<GpuCanvas*>());
            });
        });
        // Projet sans objet de broderie (image/segmentation seulement) : aucune scène de points
        // n'est construite et loadFinished n'arrive jamais. On mesure alors après 8 s.
        QTimer::singleShot(8000, &app, [&] {
            auto* canvas = window->findChild<GpuCanvas*>(QStringLiteral("studioCanvas"));
            probe->start(canvas ? canvas : window->findChild<GpuCanvas*>());
        });
        QTimer::singleShot(120'000, &app, [&app] { app.exit(5); });
    }
    QTimer capture;
    bool capturePrimed = false;
    int captureSettleTicks = 0;
    if (parser.isSet(QStringLiteral("screenshot"))) {
        const auto output = parser.value(QStringLiteral("screenshot"));
        QObject::connect(&controller, &StudioController::loadFinished, &app, [&app](bool success) {
            if (!success) {
                app.exit(3);
            }
        });
        capture.setInterval(50);
        QObject::connect(&capture, &QTimer::timeout, &app, [&, output] {
            auto* canvas = window->findChild<GpuCanvas*>(QStringLiteral("studioCanvas"));
            if (!canvas) {
                canvas = window->findChild<GpuCanvas*>(); // canevas de l'espace courant
            }
            if (controller.busy() || productionSheet.busy() || imageTools.busy() ||
                recipeAiPending || recipeScrollPending || recipeScriptPending ||
                recipeSimpleDone < recipeSimpleQueued) {
                return;
            }
            // Recette --digitize-mode : la surcouche des gestes est un Canvas QML repeint au
            // cadre suivant ; laisser une demi-seconde de calme avant la capture.
            static int idleTicks = 0;
            static bool hovered = false;
            if (!hovered && canvas && parser.isSet(QStringLiteral("hover-at"))) {
                hovered = true;
                const auto xy = parser.value(QStringLiteral("hover-at")).split(QLatin1Char(','));
                if (xy.size() == 2) {
                    // Scène : Y vers le bas (modèle : Y vers le haut).
                    digitizer.hover(xy[0].toDouble(), -xy[1].toDouble(), canvas->camera().scale());
                }
            }
            if (parser.isSet(QStringLiteral("digitize-mode")) && ++idleTicks < 10) {
                window->update();
                return;
            }
            const auto screenshot = window->grabWindow();
            if (screenshot.isNull()) {
                window->update();
                return;
            }
            // grabWindow also renders a hidden native window. Prime once so resource
            // diagnostics and the native DPR/viewport have synchronized before saving.
            // The stitch-geometry wait only applies when this canvas draws stitches: the Image,
            // Segmentation and Vector spaces never build it, which used to hang the capture.
            const bool waitsForStitches =
                canvas && canvas->layerFlags().stitches && canvas->geometryBuildCount() == 0;
            if (!capturePrimed || (controller.scene() && waitsForStitches)) {
                capturePrimed = true;
                window->update();
                return;
            }
            // Laisse finir les transitions d'interface (pastille d'étape, messages) : la capture
            // montre l'état posé, pas une image intermédiaire.
            if (++captureSettleTicks < 14) {
                window->update();
                return;
            }
            qInfo("Studio capture: logical=%dx%d image=%dx%d DPR=%.2f backend=%s", window->width(),
                  window->height(), screenshot.width(), screenshot.height(),
                  window->effectiveDevicePixelRatio(),
                  canvas ? qPrintable(canvas->backendName()) : "none");
            app.exit(screenshot.save(output) ? 0 : 4);
        });
        capture.start();
        // Une analyse IA (chargement du modèle compris) dépasse largement la minute.
        QTimer::singleShot(recipeAiPending ? 300'000 : 60'000, &app, [&app] { app.exit(5); });
    }
    std::unique_ptr<QmlDevReloader> qmlReloader;
    if (qmlSource.external && !parser.isSet(QStringLiteral("screenshot")) &&
        !parser.isSet(QStringLiteral("frame-stats"))) {
        qmlReloader = std::make_unique<QmlDevReloader>(engine, qmlSource.mainUrl, qmlSource.dir);
    }
    return app.exec();
}
