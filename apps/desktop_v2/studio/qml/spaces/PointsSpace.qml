// SPDX-License-Identifier: Apache-2.0
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import OpenStitch.Studio 1.0
import ".."
import "points"

// Espace « Points » : tout ce qui concerne les types de points et leur réglage.
//
//   rail d'outils de points | barre de panneaux
//   (gauche)                | barre d'options contextuelle
//                           | CANEVAS (points, rendu réaliste) + UN seul panneau latéral
//                           |                                    | objets de broderie
//                           |                                    | inspecteur (type, réglages)
//
// Les outils de dessin vectoriel n'y sont plus : ils appartiennent à l'espace Vecteurs. Contrat des
// espaces : docs/desktop-v2/23-espaces-studio.md.
Item {
    id: root
    // Clic droit → « Cadre… » : SpaceHost ouvre le réglage rapide du cadre à ce point du canevas.
    signal hoopRequested(real x, real y)
    objectName: "pointsSpace"
    required property var workspace
    readonly property string spaceId: "points"
    property bool active: false
    readonly property var canvas: spaceCanvas
    readonly property var editorController: editor
    readonly property var digitizeController: typeof digitizer !== "undefined" ? digitizer : null
    readonly property var toolController: typeof tools !== "undefined" ? tools : null
    readonly property var spaceController: typeof pointsSpace !== "undefined" ? pointsSpace : null
    readonly property int selectedCount: studio.selectedObjectCount
    readonly property var threadController: typeof threads !== "undefined" ? threads : null

    ThreadColorDialog {
        id: threadColorDialog
        objectName: "pointsThreadColorDialog"
        property string entryId
        title: qsTr("Couleur du fil")
        function edit(entry) {
            entryId = entry.id
            selectedColor = entry.color
            open()
        }
        onAccepted: {
            const index = swatches.model.findIndex(entry => entry.id === entryId)
            if (index >= 0 && selectedColor.toString() !== swatches.model[index].color.toString())
                root.threadController.recolorThread(index, selectedColor.toString())
        }
    }

    // Panneau latéral ouvert ("" = aucun) : un seul à la fois, tous hubs confondus.
    readonly property string openPanel: digitizeHub.openPanel !== "" ? digitizeHub.openPanel : viewHub.openPanel

    // Deux hubs, jamais deux tiroirs : dès qu'un hub ouvre un panneau, l'autre se ferme (que
    // l'ouverture vienne d'un bouton, d'un raccourci ou de `--open-panels`).
    Connections {
        target: digitizeHub
        function onOpenPanelChanged() { if (digitizeHub.openPanel !== "") viewHub.openPanel = "" }
    }
    Connections {
        target: viewHub
        function onOpenPanelChanged() { if (viewHub.openPanel !== "") digitizeHub.openPanel = "" }
    }

    // Publication de l'état de l'étape « points ». La publication ne remplace le calcul de base
    // que lorsque l'amont (les formes) est sain : sinon le bandeau de l'amont garde la main.
    // Hauteurs des deux panneaux de droite (Objets, Type de points), partagées entre leurs
    // déclarations et leur remise en place (`applyHomeAnchors`). Un panneau replié ne réclame
    // plus de hauteur : l'autre prend la place.
    function objectsCardFills() {
        return !inspectorArea.active && !pointsObjectsCard.collapsed
    }
    // Habillage du panneau Objets (en-tête, séparateur) ajouté aux hauteurs historiques : la liste
    // et l'EditBar gardent exactement la place qu'elles avaient dans l'ancienne carte.
    function objectsCardChrome() {
        return pointsObjectsCard.chromeHeight
    }
    function objectsCardMinimum() {
        if (pointsObjectsCard.collapsed || !inspectorArea.active) return 0
        return (root.workspace.editOpen ? 275 : 200) + root.objectsCardChrome()
    }
    function objectsCardPreferred() {
        if (pointsObjectsCard.collapsed || !inspectorArea.active) return -1
        return Math.min(580, root.height * (root.workspace.editOpen ? 0.62 : root.height < 700 ? 0.34 : 0.38))
               + root.objectsCardChrome()
    }
    function inspectorCardFills() {
        return inspectorArea.active && !pointsInspectorCard.collapsed
    }
    function inspectorCardMinimum() {
        return inspectorArea.active && !pointsInspectorCard.collapsed ? 150 : 0
    }
    function inspectorCardPreferred() {
        if (pointsInspectorCard.collapsed || inspectorArea.active) return -1
        return inspectorHint.implicitHeight + 2 * Theme.panelPadding + pointsInspectorCard.chromeHeight
    }

    property string publishedKey: ""
    function publishStage() {
        if (!root.active) return
        if (!root.spaceController) {
            root.workspace.clearStageStatus("points")
            return
        }
        const upstream = root.workspace.space("vector").state
        const state = root.spaceController.state
        const key = upstream + "|" + state + "|" + root.spaceController.summary
        if (key === publishedKey)
            return
        publishedKey = key
        if (upstream === "stale" || upstream === "blocked")
            root.workspace.clearStageStatus("points")
        else
            root.workspace.setStageStatus("points", state, root.spaceController.summary)
    }
    Connections {
        target: root.spaceController
        function onChanged() { root.publishStage() }
    }
    Connections {
        target: root.workspace
        function onSpacesChanged() { root.publishStage() }
    }
    function activate() {
        root.publishedKey = ""
        root.publishStage()
        // La caméra propre à cet espace prime sur la vue partagée lors d'un retour.
        if (root.spaceController && Object.keys(root.spaceController.camera).length > 0)
            Qt.callLater(function() {
                if (root.active && root.spaceController && root.canvas)
                    root.canvas.restoreViewState(root.spaceController.camera)
            })
    }
    function deactivate() {
        if (root.spaceController && root.canvas)
            root.spaceController.rememberCamera(root.canvas.viewState())
        root.workspace.clearStageStatus("points")
    }
    onActiveChanged: { if (active) activate(); else deactivate() }
    Component.onCompleted: { if (active) activate() }
    Component.onDestruction: deactivate()

    // Tout l'habillage est fait de cartes flottantes (StudioCard) posées sur le plan de travail :
    // rail, barre de panneaux, bobines, objets, réglages. Le canevas, transparent, occupe le reste.
    RowLayout {
        anchors.fill: parent
        anchors.margins: Theme.gap
        spacing: Theme.gap

        ToolRailCard {
            objectName: "pointsRailCard"
            scrollObjectName: "pointsRailScroll"
            Layout.alignment: Qt.AlignTop
            Layout.preferredWidth: implicitWidth
            Layout.preferredHeight: implicitHeight
            availableHeight: root.height - 2 * Theme.gap
            PointsToolRail {
                id: pointsRail
                workspaceActive: root.active
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: root.height < 620 ? 2 : 6
                canvas: spaceCanvas
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: Theme.gap

            StudioCard {
                objectName: "pointsBarsCard"
                z: 2
                Layout.fillWidth: true
                Layout.preferredHeight: pointsBars.implicitHeight
                ColumnLayout {
                    id: pointsBars
                    anchors.fill: parent
                    spacing: 0
                    PointsPanelBar {
                        Layout.fillWidth: true
                        digitizeHub: digitizeHub
                        viewHub: viewHub
                    }
                    PointsOptionsBar { Layout.fillWidth: true; canvas: spaceCanvas }
                }
            }

            Item {
                id: viewport
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true

                GpuCanvas {
                    id: spaceCanvas
                    objectName: "studioCanvas"
                    anchors.fill: parent
                    controller: studio
                    editor: root.editorController
                    tools: root.toolController
                    digitize: root.digitizeController
                    focus: true
                    onContextMenuRequested: function(x, y, objectId) { contextMenu.openAt(x, y) }
                    // Viseur du centre (radial, spirale, concentrique) : une commande annulable
                    // par l'inspecteur, sur l'objet sélectionné.
                    onFillCenterDropped: function(x, y) {
                        if (typeof inspector !== "undefined" && inspector)
                            inspector.setPoint("center_mm", x, y)
                    }
                    onFillCenterResetRequested: {
                        if (typeof inspector !== "undefined" && inspector)
                            inspector.clearParam("center_mm")
                    }
                }

                HandlesOverlay {
                    objectName: "handlesOverlay"
                    anchors.fill: parent
                    gpu: spaceCanvas
                }

                // Tracé du lasso (outil de sélection partagé avec Vecteurs). Masqué en Sélection :
                // les nœuds de contour restent une affaire de l'espace Vecteurs.
                ToolOverlay {
                    objectName: "pointsToolOverlay"
                    anchors.fill: parent
                    gpu: spaceCanvas
                    visible: root.toolController !== null && root.toolController.activeTool !== "select"
                }

                // Frontières des fondus de la zone principale (le fondu édité mis en évidence).
                BoundaryBlendFrontiers {
                    objectName: "boundaryBlendFrontiers"
                    anchors.fill: parent
                    gpu: spaceCanvas
                    controller: typeof boundaryBlend !== "undefined" ? boundaryBlend : null
                }

                NeedleOriginMarker {
                    objectName: "needleOriginMarker"
                    anchors.fill: parent
                    gpu: spaceCanvas
                }

                FillCenterMarker {
                    objectName: "fillCenterMarker"
                    anchors.fill: parent
                    gpu: spaceCanvas
                }

                TransformHandles {
                    objectName: "transformHandles"
                    anchors.fill: parent
                    canvas: spaceCanvas
                    showInfo: !gestureReadout.visible
                    // Outils de guides et de satin : la souris va aux nœuds et aux barreaux, le
                    // cadre de sélection serait inerte et masquerait leurs poignées.
                    visible: !root.digitizeController
                             || ["guide", "break", "guided", "satin", "rungs", "bars"].indexOf(root.digitizeController.mode) < 0
                }

                // Mesure du geste (angle et longueur d'un barreau…), près du pointeur et jamais dessous.
                Rectangle {
                    id: gestureReadout
                    objectName: "gestureReadout"
                    // [x, y] en pixels du canevas.
                    readonly property var spot: root.digitizeController && root.digitizeController.info !== ""
                        ? spaceCanvas.modelToScreen([root.digitizeController.infoPoint]) : [0, 0]
                    visible: root.digitizeController !== null && root.digitizeController.info !== ""
                    x: Math.max(4, Math.min(parent.width - width - 4, spot[0] + 16))
                    y: Math.max(4, spot[1] - height - 12)
                    width: readoutText.implicitWidth + 16
                    height: readoutText.implicitHeight + 8
                    radius: Theme.radius
                    color: Theme.surface
                    border.color: Theme.border
                    Text {
                        id: readoutText
                        anchors.centerIn: parent
                        text: root.digitizeController ? root.digitizeController.info : ""
                        color: Theme.foreground
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.smallSize
                    }
                }

                Loader {
                    id: selectionTools
                    active: root.active && root.selectedCount === 1 && inspectorArea.active
                            && (!root.toolController || root.toolController.activeTool === "select")
                            && (!root.digitizeController || root.digitizeController.mode === "")
                            && (root.openPanel === "" || root.openPanel === "score")
                            && (typeof view === "undefined" || !view.simActive)
                    sourceComponent: SelectionBar {
                        canvas: spaceCanvas
                        controller: inspectorPanel.ctl
                        selectionId: studio.primarySelectionId
                    }
                }

                CanvasContextMenu {
                    id: contextMenu
                    scriptAvailable: typeof selectionScript !== "undefined"
                    onHoopRequested: function(x, y) { root.hoopRequested(x, y) }
                    onScriptRequested: digitizeHub.openPanel = "script"
                }

                // Les deux hubs ne dessinent plus de boutons : la barre de panneaux les pilote.
                DigitizeHub {
                    id: digitizeHub
                    anchors.fill: parent
                    toolbarVisible: false
                    onFillGuideTraceRequested: {
                        spaceCanvas.panMode = false
                        pointsRail.activateTool("guide")
                        digitizeHub.openPanel = ""
                        spaceCanvas.forceActiveFocus()
                    }
                    onGuidedTraceRequested: {
                        spaceCanvas.panMode = false
                        pointsRail.activateTool("guide")
                        digitizeHub.openPanel = ""
                        spaceCanvas.forceActiveFocus()
                    }
                }

                ViewPanel {


                    active: root.active
                    id: viewHub
                    objectName: "viewHub"
                    anchors.fill: parent
                    canvasItem: spaceCanvas
                    toolbarVisible: false
                }

                ColumnLayout {
                    anchors.centerIn: parent
                    width: Math.min(400, parent.width - 64)
                    spacing: 16
                    // Un outil de tracé en main : l'accueil recouvrait le canevas et ses boutons
                    // prenaient les clics destinés au tracé.
                    objectName: "pointsWelcome"
                    visible: studio.commandCount === 0 && !studio.busy
                             && (!root.digitizeController || root.digitizeController.mode === "")

                    StudioBrand {
                        Layout.preferredWidth: 46
                        Layout.preferredHeight: 46
                        Layout.alignment: Qt.AlignHCenter
                    }
                    Text {
                        Layout.fillWidth: true
                        text: qsTr("Votre prochain fil commence ici.")
                        color: Theme.foreground
                        horizontalAlignment: Text.AlignHCenter
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.heroSize
                        wrapMode: Text.WordWrap
                    }
                    Text {
                        Layout.fillWidth: true
                        text: qsTr("Ouvrez une broderie OpenStitch pour explorer\nsa structure sur le canevas du Studio.")
                        color: Theme.muted
                        horizontalAlignment: Text.AlignHCenter
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.bodySize
                        lineHeight: 1.4
                        wrapMode: Text.WordWrap
                    }
                    StudioButton {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.topMargin: 7
                        emphasized: true
                        iconName: "open"
                        text: qsTr("Ouvrir un fichier…")
                        tooltip: qsTr("Ouvrir un projet, une broderie machine ou une image")
                        onClicked: actions.runCommand("cmd.file.open")
                    }
                    RowLayout {
                        Layout.alignment: Qt.AlignHCenter
                        spacing: 8
                        StudioButton {
                            objectName: "welcomeImportImage"
                            text: qsTr("Commencer à partir d’une image")
                            onClicked: actions.runCommand("cmd.file.import-image")
                        }
                        StudioButton {
                            objectName: "welcomeImportMachine"
                            text: qsTr("Importer une broderie machine")
                            onClicked: actions.runCommand("cmd.file.import-machine")
                        }
                    }
                }

                Rectangle {
                    anchors.centerIn: parent
                    width: loadingRow.implicitWidth + 36
                    height: 54
                    radius: Theme.radius
                    color: Theme.surface
                    border.color: Theme.border
                    visible: studio.busy
                    RowLayout {
                        id: loadingRow
                        anchors.centerIn: parent
                        spacing: 14
                        Controls.BusyIndicator {
                            implicitWidth: 26
                            implicitHeight: 26
                            running: studio.busy
                            palette.dark: Theme.accent
                        }
                        Text {
                            text: qsTr("Chargement du projet…")
                            color: Theme.foreground
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.bodySize
                        }
                        StudioButton {
                            text: qsTr("Annuler")
                            tooltip: qsTr("Annuler le chargement")
                            quiet: true
                            onClicked: studio.cancel()
                        }
                    }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.bottom: parent.bottom
                    anchors.margins: 18
                    width: viewControls.implicitWidth + 8
                    height: 40
                    radius: Theme.radius
                    color: Theme.panel
                    border.color: Theme.divider
                    RowLayout {
                        id: viewControls
                        anchors.centerIn: parent
                        spacing: 0
                        StudioButton {
                            iconName: "minus"
                            quiet: true
                            implicitHeight: 32
                            tooltip: qsTr("Réduire la vue")
                            onClicked: spaceCanvas.zoomAt(0.8, spaceCanvas.width / 2, spaceCanvas.height / 2)
                        }
                        Text {
                            Layout.minimumWidth: 72
                            horizontalAlignment: Text.AlignHCenter
                            text: spaceCanvas.zoom.toFixed(2) + " px/mm"
                            color: Theme.muted
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.smallSize
                        }
                        StudioButton {
                            iconName: "plus"
                            quiet: true
                            implicitHeight: 32
                            tooltip: qsTr("Agrandir la vue")
                            onClicked: spaceCanvas.zoomAt(1.25, spaceCanvas.width / 2, spaceCanvas.height / 2)
                        }
                        Rectangle { implicitWidth: 1; implicitHeight: 16; color: Theme.divider; Layout.leftMargin: 4; Layout.rightMargin: 4 }
                        StudioButton {
                            text: qsTr("Ajuster")
                            quiet: true
                            implicitHeight: 32
                            tooltip: qsTr("Ajuster le motif à la fenêtre")
                            shortcutLabel: "F"
                            onClicked: spaceCanvas.fitDesign()
                        }
                    }
                }
            }

            StudioCard {
                id: threadStrip
                objectName: "pointsThreadStrip"
                readonly property bool expanded: viewHub.scoreOpen
                visible: swatches.count > 0 || expanded
                Layout.fillWidth: true
                implicitHeight: scoreLoader.item ? scoreLoader.item.preferredHeight : 52
                Layout.minimumHeight: implicitHeight

                Loader {
                    id: scoreLoader
                    anchors.fill: parent
                    active: threadStrip.expanded
                    sourceComponent: StitchScore {
                        controller: view
                        maxHeight: Math.max(150, Math.floor((root.height - pointsBars.height) * 0.55))
                        onDismissed: viewHub.openPanel = ""
                    }
                }

                // Chiffres utiles du motif, à droite des bobines.
                Text {
                    id: stripStats
                    objectName: "pointsStripStats"
                    anchors.right: parent.right
                    anchors.rightMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !threadStrip.expanded && threadStrip.width >= 520
                    text: qsTr("%1 objets · %2 fils").arg(studio.objects.length).arg(swatches.count)
                    color: Theme.muted
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.smallSize
                }

                ListView {
                    id: swatches
                    anchors.fill: parent
                    anchors.margins: 12
                    anchors.leftMargin: scoreLoader.item ? scoreLoader.item.rackLeft : 12
                    anchors.topMargin: threadStrip.expanded ? 13 : 12
                    anchors.bottomMargin: threadStrip.expanded ? parent.height - 43 : 12
                    anchors.rightMargin: threadStrip.expanded ? 2 * Theme.controlHeight + 24
                                         : stripStats.visible ? stripStats.width + 32 : 12
                    orientation: ListView.Horizontal
                    boundsBehavior: Flickable.StopAtBounds
                    clip: true
                    spacing: 8
                    model: root.threadController ? root.threadController.entries : []
                    property int dragFrom: -1
                    property int dropIndex: -1
                    property real pointerX: 0
                    readonly property int tileWidth: 28
                    onModelChanged: {
                        if (stripMouse)
                            stripMouse.pressedIndex = -1
                        dragFrom = -1
                        dropIndex = -1
                    }

                    function indexAtX(x, clamp) {
                        if (x < 0 || x >= width)
                            return -1
                        const offset = contentX + x - originX
                        const stride = tileWidth + spacing
                        const index = Math.floor(offset / stride)
                        if (clamp)
                            return Math.min(count - 1, index)
                        return index < count && offset % stride < tileWidth ? index : -1
                    }

                    Timer {
                        interval: 25
                        repeat: true
                        running: swatches.dragFrom >= 0 && swatches.dropIndex >= 0
                                 && swatches.contentWidth > swatches.width
                                 && (swatches.pointerX < 18 || swatches.pointerX > swatches.width - 18)
                        onTriggered: {
                            const delta = swatches.pointerX < 18 ? -8 : 8
                            swatches.contentX = Math.max(swatches.originX,
                                Math.min(swatches.originX + swatches.contentWidth - swatches.width,
                                         swatches.contentX + delta))
                            swatches.dropIndex = swatches.indexAtX(swatches.pointerX, true)
                        }
                    }

                    // Sous les bobines, dans la marge basse : attachée à la liste, elle les barrait.
                    Controls.ScrollBar.horizontal: StudioScrollBar {
                        thickness: 4
                        parent: swatches.parent
                        x: swatches.x
                        y: swatches.y + swatches.height + 3
                        width: swatches.width
                    }
                    delegate: Rectangle {
                        id: swatch
                        required property var modelData
                        objectName: "pointsThreadSwatch" + modelData.index
                        readonly property bool selected: root.threadController
                                                         && root.threadController.selectedEntrySet[String(modelData.index)] === true
                        width: swatches.tileWidth
                        height: 28
                        radius: height / 2 // bobine ronde
                        color: modelData.color
                        opacity: modelData.visible && swatches.dragFrom !== modelData.index ? 1 : 0.5
                        border.width: swatch.selected || activeFocus || swatches.dropIndex === modelData.index ? 2 : 1
                        border.color: swatches.dropIndex === modelData.index ? Theme.accent
                                    : swatch.selected || activeFocus ? Theme.foreground : Theme.border
                        activeFocusOnTab: true
                        Accessible.role: Accessible.Button
                        Accessible.name: (modelData.objectCount <= 1 ? qsTr("Fil %1 · %2 objet") : qsTr("Fil %1 · %2 objets"))
                                             .arg(modelData.label).arg(modelData.objectCount)
                        Accessible.onPressAction: root.threadController.selectThreadObjects(modelData.index)
                        Keys.onSpacePressed: root.threadController.selectThreadObjects(modelData.index)

                        Keys.onPressed: event => {
                            if (event.key === Qt.Key_F2) {
                                threadColorDialog.edit(modelData)
                                event.accepted = true
                            }
                        }
                    }
                }

                MouseArea {
                    id: stripMouse
                    anchors.fill: swatches
                    anchors.bottomMargin: 8
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    hoverEnabled: true
                    property real pressX
                    property int pressedIndex: -1
                    readonly property int hoveredIndex: containsMouse ? swatches.indexAtX(mouseX, false) : -1
                    readonly property bool hovered: hoveredIndex >= 0 && swatches.dragFrom < 0 && !pressed
                    cursorShape: swatches.dragFrom >= 0 ? Qt.ClosedHandCursor
                                 : hoveredIndex >= 0 ? Qt.PointingHandCursor : Qt.ArrowCursor

                    onPressed: function(event) {
                        pressX = event.x
                        pressedIndex = swatches.indexAtX(event.x, false)
                        event.accepted = pressedIndex >= 0
                    }
                    onPositionChanged: function(event) {
                        if (pressedIndex < 0 || !(pressedButtons & Qt.LeftButton))
                            return
                        if (swatches.dragFrom < 0 && Math.abs(event.x - pressX) < Qt.styleHints.startDragDistance)
                            return
                        swatches.dragFrom = pressedIndex
                        swatches.pointerX = event.x
                        swatches.dropIndex = swatches.indexAtX(event.x, true)
                    }
                    onReleased: function(event) {
                        const from = swatches.dragFrom
                        const to = event.y >= 0 && event.y < height ? swatches.indexAtX(event.x, true) : -1
                        swatches.dragFrom = -1
                        swatches.dropIndex = -1
                        if (from >= 0) {
                            if (to >= 0 && from !== to && !root.threadController.moveThread(from, to))
                                errorTip.show(root.threadController.message, 3000)
                        } else if (pressedIndex >= 0 && pressedIndex === swatches.indexAtX(event.x, false)) {
                            if (event.button === Qt.RightButton)
                                threadColorDialog.edit(swatches.model[pressedIndex])
                            else
                                root.threadController.selectThreadObjects(pressedIndex)
                        }
                        pressedIndex = -1
                    }
                    onCanceled: {
                        pressedIndex = -1
                        swatches.dragFrom = -1
                        swatches.dropIndex = -1
                    }

                    StudioToolTip {
                        text: {
                            const entry = stripMouse.hoveredIndex >= 0
                                        ? swatches.model[stripMouse.hoveredIndex] : null
                            return entry ? (entry && entry.objectCount <= 1 ? qsTr("%1 · %2 objet\nCliquer pour sélectionner · Glisser pour réordonner · Clic droit pour recolorer")
                                                                           : qsTr("%1 · %2 objets\nCliquer pour sélectionner · Glisser pour réordonner · Clic droit pour recolorer"))
                                           .arg(entry.label).arg(entry.objectCount) : ""
                        }
                    }
                }

                Controls.ToolTip { id: errorTip }
            }
        }

        // Deux cartes : objets de broderie en haut, type et réglages du point en bas.
        ColumnLayout {
            // Un Layout remplit par défaut : largeur fixée explicitement, le canevas prend le reste.
            Layout.fillWidth: false
            Layout.preferredWidth: root.width < 1180 ? 270 : Theme.inspectorWidth + 16
            Layout.maximumWidth: Layout.preferredWidth
            Layout.fillHeight: true
            spacing: Theme.gap

            DockPanel {
                id: pointsObjectsCard
                objectName: "pointsObjectsCard"
                title: qsTr("Objets")
                spaceId: root.spaceId
                floatLayer: root
                // PointsObjectsPanel a sa propre ListView (Layout.fillHeight) : il lui faut la
                // vraie hauteur du panneau, pas un second défilement.
                scrollBody: false
                Layout.fillWidth: true
                Layout.fillHeight: root.objectsCardFills()
                // When EditBar is open, allocate enough room for its own scroll area
                // and the object tree. The point inspector remains independently scrollable.
                Layout.minimumHeight: root.objectsCardMinimum()
                Layout.preferredHeight: root.objectsCardPreferred()
                // Mêmes liaisons qu'à la déclaration (Qt.binding, pas des valeurs figées) : le
                // panneau remis à sa place suit toujours la sélection et l'ouverture de l'EditBar.
                applyHomeAnchors: function () {
                    pointsObjectsCard.Layout.fillWidth = true
                    pointsObjectsCard.Layout.fillHeight = Qt.binding(() => root.objectsCardFills())
                    pointsObjectsCard.Layout.minimumHeight = Qt.binding(() => root.objectsCardMinimum())
                    pointsObjectsCard.Layout.preferredHeight = Qt.binding(() => root.objectsCardPreferred())
                }

                PointsObjectsPanel {
                    workspace: root.workspace
                    canvas: spaceCanvas
                    compactRows: root.height < 700
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    // Il prend la hauteur du panneau et se compresse lui-même (liste, EditBar
                    // défilants), comme avec l'ancien anchors.fill : son minimum implicite ne doit
                    // pas le faire déborder sous le panneau Type de points.
                    Layout.minimumHeight: 0
                }
            }

            DockPanel {
                id: pointsInspectorCard
                objectName: "pointsInspectorCard"
                title: qsTr("Type de points")
                spaceId: root.spaceId
                floatLayer: root
                // Inspector a son propre Flickable interne : il lui faut la vraie hauteur du
                // panneau, pas un second défilement.
                scrollBody: false
                Layout.fillWidth: true
                Layout.fillHeight: root.inspectorCardFills()
                Layout.minimumHeight: root.inspectorCardMinimum()
                Layout.preferredHeight: root.inspectorCardPreferred()
                applyHomeAnchors: function () {
                    pointsInspectorCard.Layout.fillWidth = true
                    pointsInspectorCard.Layout.fillHeight = Qt.binding(() => root.inspectorCardFills())
                    pointsInspectorCard.Layout.minimumHeight = Qt.binding(() => root.inspectorCardMinimum())
                    pointsInspectorCard.Layout.preferredHeight = Qt.binding(() => root.inspectorCardPreferred())
                }

                Item {
                    id: inspectorArea
                    objectName: "inspectorArea"
                    readonly property bool active: inspectorPanel.active
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    visible: active
                    clip: true
                    Inspector {
                        id: inspectorPanel
                        anchors.fill: parent
                    }
                }

                ColumnLayout {
                    id: inspectorHint
                    visible: !inspectorArea.active
                    Layout.fillWidth: true
                    // Le titre est porté par l'en-tête du panneau : ici, seulement la consigne.
                    Layout.margins: Theme.panelPadding
                    spacing: 6
                    Text {
                        Layout.fillWidth: true
                        text: root.height < 700
                              ? qsTr("Sélectionnez un objet : son type de points et ses réglages apparaissent ici.")
                              : qsTr("Sélectionnez un objet dans la vue ou dans la liste : son type de points (satin, tatami, fondu, contour…) et tous ses réglages apparaissent ici.")
                        color: Theme.faint
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.smallSize
                        wrapMode: Text.WordWrap
                        lineHeight: 1.35
                    }
                    Text {
                        visible: root.height >= 700
                        Layout.fillWidth: true
                        text: qsTr("Ctrl + clic pour une sélection multiple")
                        color: Theme.faint
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.captionSize
                        wrapMode: Text.WordWrap
                    }
                }
            }
        }
    }
}
