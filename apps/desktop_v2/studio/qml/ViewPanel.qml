// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import "."

// Hub of the view / simulation / thread / analysis surfaces, laid over the canvas viewport.
// It is inert (loads nothing) when the host does not provide the adapters, like the other
// optional panels. All state lives in ViewController / ThreadController / AnalysisController.
Item {
    id: hub
    objectName: "viewHub"
    property var canvasItem
    // Les espaces restent en mémoire : leurs Shortcut doivent être désactivés hors écran.
    property bool active: true
    // Single-letter canvas shortcuts must never hijack typing in inspector/search fields.
    // Multi-key commands (simulation, realistic view) remain window-wide.
    readonly property bool canvasShortcutsEnabled: active && canvasItem !== undefined
                                                   && canvasItem !== null && canvasItem.activeFocus
    // "", "view", "threads", "analysis", "score"
    property string openPanel: ""
    // Encombrement de la barre Réaliste/Vue/Fils (coin haut droit) : les barres flottantes
    // de l'espace s'en écartent au lieu de la recouvrir.
    // (Renseignées depuis le composant chargé, où vit la barre.)
    property real toolbarWidth: 0
    property real toolbarHeight: 0
    readonly property bool scoreOpen: active && openPanel === "score"
    readonly property bool scoreAvailable: scoreOpen || (ready && view.scoreTracks.length > 0)
    onScoreOpenChanged: {
        if (!scoreOpen && ready && view.simActive) view.stopSimulation()
    }
    // Strict millimetre parser: rejects partial input such as "2mm" and supports
    // a comma decimal separator for French keyboard layouts.
    function parseMm(text) {
        const value = String(text).trim().replace(",", ".")
        if (!/^[+-]?(?:\d+(?:\.\d*)?|\.\d+)$/.test(value))
            return NaN
        const number = Number(value)
        return isFinite(number) ? number : NaN
    }
    function validGridStep(text) {
        const mm = parseMm(text)
        return mm >= 0.5 && mm <= 500
    }
    function validGuidePosition(text) {
        const mm = parseMm(text)
        return mm >= -5000 && mm <= 5000
    }
    // Faux : l'espace hôte (« Points ») porte lui-même les boutons de cette barre et n'ouvre
    // qu'UN panneau latéral à la fois. Vrai : usage historique des autres espaces.
    property bool toolbarVisible: true
    readonly property bool ready: loader.status === Loader.Ready

    onActiveChanged: { if (active && ready && canvasItem && typeof view !== "undefined") view.attachCanvas(canvasItem) }

    function toggle(name) { openPanel = openPanel === name ? "" : name }

    Loader {
        id: loader
        anchors.fill: parent
        active: typeof view !== "undefined" && typeof threads !== "undefined"
                && typeof analysis !== "undefined"
        sourceComponent: Item {
            id: inner
            property var ticksH: []
            property var ticksV: []
            function refreshTicks() {
                if (!view.rulersVisible || !hub.canvasItem) { ticksH = []; ticksV = []; return }
                ticksH = hub.canvasItem.rulerTicks(true)
                ticksV = hub.canvasItem.rulerTicks(false)
            }
            Component.onCompleted: {
                if (hub.active) view.attachCanvas(hub.canvasItem)
                refreshTicks()
            }
            Connections { target: hub.canvasItem; function onViewChanged() { inner.refreshTicks() } }
            Connections { target: view; function onDisplayChanged() { inner.refreshTicks() } }

            Shortcut { sequence: "G"; enabled: hub.canvasShortcutsEnabled; onActivated: view.gridVisible = !view.gridVisible }
            Shortcut { sequence: "Z"; enabled: hub.canvasShortcutsEnabled; onActivated: view.zoomRectangle() }
            Shortcut { sequence: "1"; enabled: hub.canvasShortcutsEnabled; onActivated: view.zoomActualSize() }
            Shortcut { sequence: "Shift+F"; enabled: hub.canvasShortcutsEnabled; onActivated: view.zoomSelection() }
            Shortcut { sequence: "Alt+Left"; enabled: hub.active; onActivated: view.zoomPreviousView() }
            Shortcut { sequence: "Ctrl+L"; enabled: hub.active && hub.scoreAvailable; onActivated: hub.toggle("score") }
            Shortcut { sequence: "Ctrl+Shift+T"; enabled: hub.active; onActivated: view.toggleRealistic() }

            // Rulers (model mm, Y up). At most ~60 labels, rebuilt on view change only.
            Rectangle { visible: view.rulersVisible; anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; height: 18; color: Theme.panel; opacity: 0.9
                Repeater { model: inner.ticksH
                    delegate: Text { required property var modelData; x: modelData.pos + 2; y: 2; text: modelData.label; color: Theme.faint; font.pixelSize: Theme.captionSize; font.family: Theme.fontFamily } } }
            Rectangle { visible: view.rulersVisible; anchors.left: parent.left; anchors.top: parent.top; anchors.bottom: parent.bottom; width: 34; color: Theme.panel; opacity: 0.9
                Repeater { model: inner.ticksV
                    delegate: Text { required property var modelData; y: modelData.pos + 2; x: 2; text: modelData.label; color: Theme.faint; font.pixelSize: Theme.captionSize; font.family: Theme.fontFamily } } }

            // Zoom rectangle rubber band (state owned by the canvas gesture).
            Rectangle {
                objectName: "rubberBand"
                visible: hub.canvasItem && hub.canvasItem.rubberBand.width > 0
                x: hub.canvasItem ? hub.canvasItem.rubberBand.x : 0
                y: hub.canvasItem ? hub.canvasItem.rubberBand.y : 0
                width: hub.canvasItem ? hub.canvasItem.rubberBand.width : 0
                height: hub.canvasItem ? hub.canvasItem.rubberBand.height : 0
                color: Qt.alpha(Theme.accent, 0.13)
                border.color: Theme.accent
            }

            Binding { target: hub; property: "toolbarWidth"; value: viewToolbarLoader.item ? viewToolbarLoader.item.width : 0 }
            Binding { target: hub; property: "toolbarHeight"; value: viewToolbarLoader.item ? viewToolbarLoader.item.height : 0 }

            // Compact toolbar: the canvas keeps the space, panels open on demand.
            Loader {
              id: viewToolbarLoader
              active: hub.toolbarVisible
              anchors.top: parent.top
              anchors.right: parent.right
              // Fond de carte : la barre reste lisible au-dessus d'une image claire.
              sourceComponent: Rectangle {
                implicitWidth: viewToolbarRow.implicitWidth + 12
                implicitHeight: viewToolbarRow.implicitHeight + 12
                radius: Theme.cardRadius
                color: Theme.panel
                border.color: Theme.divider
               Row {
                id: viewToolbarRow
                objectName: "viewToolbar"
                x: 6
                y: 6
                spacing: 4
                StudioButton { objectName: "realisticButton2"; text: qsTr("Réaliste"); shortcutLabel: "Ctrl+Shift+T"; showShortcutLabel: false; tooltip: qsTr("Rendu réaliste (fils en relief, ombre, tissu)"); checkable: true; checked: view.realistic; onClicked: view.toggleRealistic() }
                StudioButton { objectName: "viewPanelButton"; text: qsTr("Vue"); tooltip: qsTr("Vue : filtres, calques, grille, zoom"); checkable: true; checked: hub.openPanel === "view"; onClicked: hub.toggle("view") }
                StudioButton { objectName: "threadsPanelButton"; text: qsTr("Fils"); tooltip: qsTr("Fils et ordre des couleurs"); checkable: true; checked: hub.openPanel === "threads"; onClicked: hub.toggle("threads") }
                StudioButton { objectName: "analysisPanelButton"; text: qsTr("Analyse"); tooltip: qsTr("Analyse de la broderie"); checkable: true; checked: hub.openPanel === "analysis"; onClicked: hub.toggle("analysis") }
                StudioButton { objectName: "scoreButton"; text: qsTr("Partition"); shortcutLabel: "Ctrl+L"; showShortcutLabel: false; tooltip: qsTr("Partition de couture : isoler un passage ou lire le motif"); checkable: true; checked: hub.scoreOpen; enabled: hub.scoreAvailable; onClicked: hub.toggle("score") }
               }
              }
            }

            Rectangle {
                id: drawer
                objectName: "viewDrawer"
                readonly property bool opened: hub.openPanel !== "" && hub.openPanel !== "score"
                visible: opened || opacity > 0
                enabled: opened
                opacity: opened ? 1 : 0
                scale: opened ? 1 : 0.98
                transformOrigin: Item.Right
                Behavior on opacity { NumberAnimation { duration: Theme.feedbackSlowMs; easing.type: Easing.OutCubic } }
                Behavior on scale { NumberAnimation { duration: Theme.feedbackSlowMs; easing.type: Easing.OutCubic } }
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.topMargin: hub.toolbarVisible ? Theme.controlHeight + 12 + Theme.gap : 0
                anchors.rightMargin: 0
                anchors.bottomMargin: hub.toolbarVisible ? 70 : 0
                anchors.bottom: parent.bottom
                width: Math.min(340, parent.width - 40)
                radius: Theme.cardRadius
                color: Theme.panel
                border.color: Theme.divider

                ThreadPanel { anchors.fill: parent; visible: hub.openPanel === "threads"; controller: threads }
                AnalysisPanel { anchors.fill: parent; visible: hub.openPanel === "analysis"; controller: analysis }

                Flickable {
                    objectName: "viewSettings"
                    anchors.fill: parent
                    anchors.margins: 10
                    visible: hub.openPanel === "view"
                    contentHeight: viewColumn.implicitHeight
                    clip: true
                    ColumnLayout {
                        id: viewColumn
                        width: parent.width - 12
                        spacing: 8
                        SectionLabel { text: qsTr("FILTRES D'AFFICHAGE") }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 4
                            StudioButton {
                                objectName: "showAllButton"
                                text: qsTr("Tout afficher") + (view.hiddenCount > 0 ? " (" + view.hiddenCount + ")" : "")
                                enabled: view.hiddenCount > 0
                                onClicked: view.showAll()
                            }
                            StudioButton {
                                objectName: "onlySelectedColourButton"
                                text: qsTr("Uniquement cette couleur")
                                enabled: studio.hasSelection
                                tooltip: qsTr("N'afficher que les objets de la couleur du premier objet sélectionné")
                                onClicked: {
                                    var o = studio.objects, set = studio.selectedIdSet
                                    for (var i = 0; i < o.length; ++i)
                                        if (set[o[i].id] === true) { view.showOnlyColour(o[i].color.toString()); return }
                                }
                            }
                            StudioButton {
                                objectName: "onlySelectedTypeButton"
                                text: qsTr("Uniquement ce type de points")
                                enabled: studio.hasSelection
                                onClicked: {
                                    var o = studio.objects, set = studio.selectedIdSet
                                    for (var i = 0; i < o.length; ++i)
                                        if (set[o[i].id] === true) { view.showOnlyType(o[i].type); return }
                                }
                            }
                        }
                        // Filtres de la V1 : types de points, couleurs de fil (Toutes / Aucune / Inverser) et
                        // taille minimale des zones. Chaque action = UNE étape d'annulation ; l'état affiché
                        // vient des objets eux-mêmes (aucun état parallèle).
                        Text {
                            objectName: "filterIndicator"
                            Layout.fillWidth: true
                            visible: view.hiddenCount > 0
                            text: (view.hiddenCount === 1 ? qsTr("%1 objet masqué par un filtre")
                                                          : qsTr("%1 objets masqués par un filtre")).arg(view.hiddenCount)
                            color: Theme.warning
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.smallSize
                            wrapMode: Text.WordWrap
                        }
                        Text {
                            objectName: "filterLayersLabel"
                            visible: editor.layers.length > 1
                            text: qsTr("Calques")
                            color: Theme.muted
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.smallSize
                        }
                        // Visibilité des calques du document pendant la simulation : une case par
                        // calque, qui réutilise la mutation de calque existante (editor.setLayerVisible,
                        // un pas d'annulation) au lieu d'un filtre d'affichage parallèle.
                        Flow {
                            objectName: "filterLayersFlow"
                            visible: editor.layers.length > 1
                            Layout.fillWidth: true
                            spacing: 2
                            Repeater {
                                // Modèle = un COMPTE stable, pas le tableau `editor.layers` lui-même :
                                // celui-ci est reconstruit à chaque `treeChanged` (y compris sur un
                                // simple `sceneChanged`, bien plus fréquent qu'un vrai changement de
                                // calque), ce qui détruirait et recréerait tous les délégués à chaque
                                // émission — y compris entre l'appui et le relâchement d'un clic sur
                                // une case, perdant le geste. Le compte, lui, ne change presque jamais.
                                model: editor.layers.length
                                delegate: StudioCheckBox {
                                    required property int index
                                    readonly property var layerData: editor.layers[index] || {}
                                    objectName: "filterLayer_" + (layerData.id || "")
                                    text: layerData.name || ""
                                    checked: layerData.visible === true
                                    tristate: false
                                    onToggled: editor.setLayerVisible(layerData.id, checked)
                                    palette.windowText: Theme.foreground
                                    Accessible.name: qsTr("Calque %1").arg(layerData.name || "")
                                }
                            }
                        }
                        Text { text: qsTr("Types de points"); color: Theme.muted; font.family: Theme.fontFamily; font.pixelSize: Theme.smallSize }
                        Flow {
                            objectName: "filterTypesFlow"
                            Layout.fillWidth: true
                            spacing: 2
                            Repeater {
                                model: view.filterTypes
                                delegate: StudioCheckBox {
                                    required property var modelData
                                    objectName: "filterType_" + modelData.id
                                    text: modelData.label + " (" + modelData.visible + "/" + modelData.total + ")"
                                    checked: modelData.checked
                                    tristate: false
                                    opacity: modelData.partial ? 0.7 : 1
                                    onToggled: view.setTypeVisible(modelData.id, checked)
                                    palette.windowText: Theme.foreground
                                }
                            }
                        }
                        Text { text: qsTr("Couleurs de fil"); color: Theme.muted; font.family: Theme.fontFamily; font.pixelSize: Theme.smallSize }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 4
                            StudioButton { objectName: "coloursAllButton"; text: qsTr("Toutes"); quiet: true; onClicked: view.setAllColours("all") }
                            StudioButton { objectName: "coloursNoneButton"; text: qsTr("Aucune"); quiet: true; onClicked: view.setAllColours("none") }
                            StudioButton { objectName: "coloursInvertButton"; text: qsTr("Inverser"); quiet: true; onClicked: view.setAllColours("invert") }
                        }
                        Flow {
                            objectName: "filterColoursFlow"
                            Layout.fillWidth: true
                            spacing: 2
                            Repeater {
                                model: view.filterColours
                                delegate: Row {
                                    id: colourRow
                                    required property var modelData
                                    spacing: 2
                                    Rectangle {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 16
                                        height: 16
                                        radius: Theme.radius
                                        color: colourRow.modelData.id
                                        border.width: 1
                                        border.color: Theme.outline
                                    }
                                    StudioCheckBox {
                                        objectName: "filterColour_" + colourRow.modelData.id
                                        text: colourRow.modelData.visible + "/" + colourRow.modelData.total
                                        checked: colourRow.modelData.checked
                                        opacity: colourRow.modelData.partial ? 0.7 : 1
                                        onToggled: view.setColourVisible(colourRow.modelData.id, checked)
                                        palette.windowText: Theme.foreground
                                        Accessible.name: qsTr("Couleur %1").arg(colourRow.modelData.id)
                                    }
                                }
                            }
                        }
                        Text { text: qsTr("Taille min. des zones (mm²)"); color: Theme.muted; font.family: Theme.fontFamily; font.pixelSize: Theme.smallSize; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 6
                            StudioTextField {
                                id: minAreaField
                                objectName: "minAreaField"
                                implicitWidth: 60
                                text: "4.0"
                                wheelStep: 0.5
                                wheelMin: 0.1
                                wheelMax: 10000
                                invalid: isNaN(parseFloat(text.replace(",", "."))) || parseFloat(text.replace(",", ".")) <= 0
                                Accessible.name: qsTr("Taille minimale des zones en mm²")
                            }
                            StudioButton {
                                objectName: "hideSmallButton"
                                text: qsTr("Masquer les petites")
                                enabled: !minAreaField.invalid
                                tooltip: qsTr("Masque les zones plus petites que cette taille")
                                onClicked: view.hideSmallerThan(parseFloat(minAreaField.text.replace(",", ".")))
                            }
                        }
                        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.divider }
                        SectionLabel { text: qsTr("RENDU RÉALISTE") }
                        RealisticToggle { objectName: "realisticPanelToggle"; Layout.fillWidth: true }
                        SectionLabel { text: qsTr("COUCHES DE RENDU") }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 2
                            StudioCheckBox { objectName: "layerStitchesBox"; text: qsTr("Points"); checked: view.layerStitches; onToggled: view.layerStitches = checked; palette.windowText: Theme.foreground }
                            StudioCheckBox { objectName: "layerJumpsBox"; text: qsTr("Sauts"); checked: view.layerJumps; onToggled: view.layerJumps = checked; palette.windowText: Theme.foreground }
                            StudioCheckBox { objectName: "layerTrimsBox"; text: qsTr("Coupes"); checked: view.layerTrims; onToggled: view.layerTrims = checked; palette.windowText: Theme.foreground }
                            StudioCheckBox { objectName: "layerHoopBox"; text: qsTr("Cadre"); checked: view.layerHoop; onToggled: view.layerHoop = checked; palette.windowText: Theme.foreground }
                            StudioCheckBox { objectName: "layerDensityBox"; text: qsTr("Densité"); checked: view.layerDensity; onToggled: view.layerDensity = checked; palette.windowText: Theme.foreground }
                            StudioCheckBox { objectName: "layerRiskBox"; text: qsTr("Risque tissu"); checked: view.layerRisk; onToggled: view.layerRisk = checked; palette.windowText: Theme.foreground }
                        }
                        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.divider }
                        SectionLabel { text: qsTr("GRILLE, GUIDES, RÈGLES") }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 2
                            StudioCheckBox { objectName: "gridBox"; text: qsTr("Grille"); checked: view.gridVisible; onToggled: view.gridVisible = checked; palette.windowText: Theme.foreground }
                            StudioCheckBox { objectName: "guidesBox"; text: qsTr("Guides"); checked: view.guidesVisible; onToggled: view.guidesVisible = checked; palette.windowText: Theme.foreground }
                            StudioCheckBox { objectName: "rulersBox"; text: qsTr("Règles"); checked: view.rulersVisible; onToggled: view.rulersVisible = checked; palette.windowText: Theme.foreground }
                        }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 6
                          Row {
                            spacing: 6
                            Text { text: qsTr("Pas (mm)"); anchors.verticalCenter: parent.verticalCenter; color: Theme.muted; font.family: Theme.fontFamily; font.pixelSize: Theme.smallSize }
                            StudioTextField {
                                id: stepField
                                objectName: "gridStepField"
                                wheelStep: 0.5
                                wheelMin: 0.5
                                wheelMax: 100
                                implicitWidth: 70
                                text: view.gridStepMm
                                invalid: !hub.validGridStep(text)
                                Accessible.name: qsTr("Pas de grille en millimètres")
                                onEditingFinished: {
                                    if (hub.validGridStep(text))
                                        view.gridStepMm = hub.parseMm(text)
                                    else
                                        text = String(view.gridStepMm)
                                }
                            }
                          }
                          Row {
                            spacing: 6
                            Text { text: qsTr("Guide (mm)"); anchors.verticalCenter: parent.verticalCenter; color: Theme.muted; font.family: Theme.fontFamily; font.pixelSize: Theme.smallSize }
                            StudioTextField {
                                id: guideField
                                objectName: "guideField"
                                wheelStep: 1
                                implicitWidth: 70
                                text: "0"
                                invalid: !hub.validGuidePosition(text)
                                Accessible.name: qsTr("Position du guide en millimètres")
                            }
                          }
                        }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 4
                            StudioButton { objectName: "addVGuideButton"; text: qsTr("Guide vertical"); enabled: hub.validGuidePosition(guideField.text); onClicked: view.addGuide(true, hub.parseMm(guideField.text)) }
                            StudioButton { objectName: "addHGuideButton"; text: qsTr("Guide horizontal"); enabled: hub.validGuidePosition(guideField.text); onClicked: view.addGuide(false, hub.parseMm(guideField.text)) }
                            StudioButton { objectName: "clearGuidesButton"; text: qsTr("Effacer les guides"); enabled: view.guides.length > 0; onClicked: view.clearGuides() }
                        }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 4
                            visible: view.guides.length > 0
                            Repeater {
                                model: view.guides
                                delegate: StudioButton {
                                    required property var modelData
                                    required property int index
                                    objectName: "removeGuide_" + index
                                    quiet: true
                                    text: (modelData.vertical ? qsTr("V ") : qsTr("H ")) + modelData.positionMm.toFixed(1) + qsTr(" mm  ✕")
                                    tooltip: qsTr("Supprimer ce guide")
                                    onClicked: view.removeGuide(index)
                                }
                            }
                        }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 4
                            Text { text: qsTr("Couleur des guides"); color: Theme.muted; font.family: Theme.fontFamily; font.pixelSize: Theme.smallSize }
                            Repeater {
                                model: [ { name: qsTr("Cyan"), color: Theme.guideCyan }, { name: qsTr("Rouge"), color: Theme.guideRed },
                                         { name: qsTr("Vert"), color: Theme.guideGreen }, { name: qsTr("Magenta"), color: Theme.guideMagenta } ]
                                delegate: StudioButton {
                                    required property var modelData
                                    required property int index
                                    objectName: "guideColor_" + index
                                    quiet: true
                                    text: modelData.name
                                    tooltip: qsTr("Colorer les guides en %1").arg(modelData.name.toLowerCase())
                                    onClicked: view.setGuideColor(modelData.color)
                                }
                            }
                        }
                        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.divider }
                        SectionLabel { text: qsTr("ZOOM") }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 4
                            StudioButton { objectName: "zoomRectButton"; text: qsTr("Rectangle"); shortcutLabel: "Z"; onClicked: view.zoomRectangle() }
                            StudioButton { objectName: "zoomSelectionButton"; text: qsTr("Sélection"); shortcutLabel: "⇧F"; enabled: studio.hasSelection; onClicked: view.zoomSelection() }
                            StudioButton { objectName: "zoom100Button"; text: qsTr("100 %"); shortcutLabel: "1"; onClicked: view.zoomActualSize() }
                            StudioButton { objectName: "zoomPreviousButton"; text: qsTr("Précédent"); enabled: hub.canvasItem && hub.canvasItem.canZoomPrevious; onClicked: view.zoomPreviousView() }
                        }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 6
                            StudioTextField {
                                id: calibField
                                objectName: "calibrateField"
                                implicitWidth: 100
                                placeholderText: qsTr("mm réels")
                                invalid: text.trim().length > 0 && !(hub.parseMm(text) >= 1)
                                Accessible.name: qsTr("Longueur mesurée à l'écran en millimètres")
                            }
                            StudioButton {
                                objectName: "calibrateButton"
                                text: qsTr("Étalonner le 100 % sur 100 mm")
                                enabled: hub.parseMm(calibField.text) >= 1
                                onClicked: view.calibrateZoom100(hub.parseMm(calibField.text), 100)
                            }
                        }
                        Text {
                            objectName: "viewMessage"
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: view.message
                            color: Theme.muted
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.smallSize
                        }
                    }
                }
            }

            // Points hosts the same score in its thread strip. The other spaces
            // have only the canvas toolbar, so keep the score at its lower edge.
            Loader {
                active: hub.toolbarVisible && hub.scoreOpen
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 8
                width: Math.max(0, parent.width - 16)
                sourceComponent: StudioCard {
                    implicitHeight: embeddedScore.preferredHeight
                    MouseArea { anchors.fill: parent }
                    StitchScore {
                        id: embeddedScore
                        anchors.fill: parent
                        controller: view
                        maxHeight: Math.max(150, inner.height * 0.55)
                        onDismissed: hub.openPanel = ""
                    }
                }
            }
        }
    }
}
