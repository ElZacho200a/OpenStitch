// SPDX-License-Identifier: Apache-2.0
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Window
import QtQuick.Controls as Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import OpenStitch.Studio 1.0
import "."
import "spaces"

Window {
    id: window
    objectName: "studioWindow"
    width: 1440
    height: 900
    minimumWidth: 1000
    minimumHeight: 640
    visible: true
    color: Theme.background
    // Safety net: a Qt control that is not a Studio* component still inherits a dark, readable
    // palette (never the white Basic defaults). The font counterpart is applied in main.cpp.
    palette.window: Theme.background
    palette.windowText: Theme.foreground
    palette.base: Theme.raised
    palette.alternateBase: Theme.surface
    palette.text: Theme.foreground
    palette.placeholderText: Theme.faint
    palette.button: Theme.raised
    palette.buttonText: Theme.foreground
    palette.light: Theme.hover
    palette.midlight: Theme.hover
    palette.mid: Theme.border
    palette.dark: Theme.divider
    palette.shadow: Theme.background
    palette.highlight: Theme.accent
    palette.highlightedText: Theme.accentInk
    palette.link: Theme.info
    palette.toolTipBase: Theme.raised
    palette.toolTipText: Theme.foreground
    title: (studio.dirty ? "• " : "") + studio.title + " — OpenStitch Studio"

    readonly property var editController: editor
    readonly property var toolController: typeof tools !== "undefined" ? tools : null
    // Le mode Simple n'est pas une cinquième étape. Un seul hôte de travail est chargé.
    readonly property var workspaceController: workspaceCtl
    property bool simpleMode: false
    property var modeCamera: ({})
    readonly property var spaceHost: !simpleMode && workspaceLoader.item
                                    && workspaceLoader.item.objectName === "spaceHost"
                                    ? workspaceLoader.item : null
    readonly property var canvas: workspaceLoader.item ? workspaceLoader.item.canvas : null
    readonly property var historyHub: spaceHost && spaceHost.historyPanel
                                       ? spaceHost.historyPanel : null
    WorkspaceController { id: workspaceCtl; controller: studio }

    function applyExperienceMode(simple) {
        if (simple === simpleMode)
            return
        if (canvas) {
            canvas.cancelGesture()
            modeCamera = canvas.viewState()
        }
        if (spaceHost)
            spaceHost.resetControllerTools()
        editor.eyedropper = false
        if (typeof view !== "undefined" && view !== null) {
            if (view.simActive || view.playing)
                view.stopSimulation()
            view.attachCanvas(null)
        }
        panelsMenu.close()
        palette.close()
        companionPanel.close()
        workspaceNotice = ""
        simpleMode = simple
    }

    function chooseExperienceMode(simple) {
        if (studio.busy || textCanvasEditor.visible)
            return
        if (hasPrefs)
            prefs.experienceMode = simple ? "simple" : "expert"
        else
            applyExperienceMode(simple)
    }

    // Après le démontage de l'ancien hôte, réattacher la vue et restaurer la caméra.
    function finishExperienceSwitch() {
        const item = workspaceLoader.item
        if (!item || !item.canvas)
            return
        if (simpleMode && item.objectName === "simpleSpace") {
            // Les filtres, guides et cartes techniques du ViewController expert ne doivent
            // pas masquer la broderie dans le mode Simple. Un rendu réaliste isolé suivra.
            item.attachSource()
            if (typeof view !== "undefined" && view !== null)
                view.attachCanvas(null)
        } else if (typeof view !== "undefined" && view !== null) {
            view.attachCanvas(item.canvas)
        }
        if (modeCamera.zoom !== undefined)
            item.canvas.restoreViewState(modeCamera)
        modeCamera = ({})
        item.canvas.forceActiveFocus()
    }

    Connections {
        target: window.hasPrefs ? prefs : null
        function onExperienceModeChanged() {
            window.applyExperienceMode(prefs.experienceMode === "simple")
        }
    }
    // Suivi en direct : quand l'agent du compagnon applique un lot, la fenêtre passe dans
    // l'espace où son effet se voit (Image, Segmentation, Vecteurs ou Points).
    Connections {
        target: typeof companion !== "undefined" ? companion : null
        function onStageRequested(space) {
            if (window.simpleMode || workspaceCtl.current === space)
                return
            workspaceCtl.setCurrent(space)
            agentFitTimer.restart()
        }
    }
    // Le canevas du nouvel espace se monte après le changement : le motif est cadré ensuite,
    // sinon l'utilisateur le voit en vignette au milieu d'un espace vide.
    Timer {
        id: agentFitTimer
        interval: 150
        onTriggered: if (window.canvas) window.canvas.fitDesign()
    }
    Connections {
        target: workspaceCtl
        function onCurrentChanged() {
            if (typeof usage !== "undefined" && usage)
                usage.track("space", workspaceCtl.current)
        }
    }
    Binding {
        target: workspaceCtl
        property: "segmentationDirty"
        // Un changement de satin ne rend pas la segmentation obsolète : seulement les objets.
        value: typeof regionTools !== "undefined" && regionTools.segmentationStale
        when: typeof regionTools !== "undefined"
    }
    Binding {
        target: workspaceCtl
        property: "dirtyReason"
        value: typeof regionTools !== "undefined" ? regionTools.staleReason : ""
        when: typeof regionTools !== "undefined"
    }
    Binding {
        target: workspaceCtl
        property: "objectsDirty"
        value: typeof regionTools !== "undefined" && regionTools.objectsOnlyStale
        when: typeof regionTools !== "undefined"
    }
    Binding {
        target: workspaceCtl
        property: "objectsReason"
        value: typeof regionTools !== "undefined" ? regionTools.staleReason : ""
        when: typeof regionTools !== "undefined"
    }
    readonly property var spaceIds: ["image", "segmentation", "vector", "points"]
    property string workspaceNotice: ""
    property bool startupOpening: false
    readonly property bool startupBusy: studio.busy
        || (typeof files !== "undefined" && files !== null && files.busy)
    onStartupBusyChanged: if (!startupBusy) startupOpening = false
    property string feedbackText: ""
    property string feedbackTone: "info"
    property bool saveConfirmed: false
    property int lastPreviewBuildCount: 0
    onCanvasChanged: lastPreviewBuildCount = canvas ? canvas.geometryBuildCount : 0
    // The renderer reports actual creation of new geometry; no synthetic progress.
    Connections {
        target: window.canvas
        ignoreUnknownSignals: true
        function onDiagnosticsChanged() {
            if (!window.canvas) return
            const count = window.canvas.geometryBuildCount
            if (count > window.lastPreviewBuildCount && count > 0) {
                window.lastPreviewBuildCount = count
                window.showFeedback(qsTr("Aperçu actualisé"), "info")
            }
        }
    }
    Timer { id: feedbackTimer; interval: 2600; onTriggered: window.feedbackText = "" }
    Timer { id: saveConfirmTimer; interval: 1800; onTriggered: window.saveConfirmed = false }

    // One transient notification, coalesced instead of stacking repeated messages.
    function showFeedback(message, tone) {
        if (!message || message.length === 0) return
        // Low-priority rendering notices never suppress a save success or an error.
        if (tone === "info" && feedbackText.length > 0 &&
            (feedbackTone === "success" || feedbackTone === "error" || feedbackTone === "notice")) return
        feedbackText = message
        feedbackTone = tone || "info"
        // Une consigne à lire et à suivre reste plus longtemps qu'une simple confirmation.
        feedbackTimer.interval = tone === "notice" ? 8000 : 2600
        feedbackTimer.restart()
    }
    // Only the controller's actual successful return may trigger "saved".
    function confirmSave(ok) {
        saveConfirmed = ok === true
        if (saveConfirmed) saveConfirmTimer.restart()
        else saveConfirmTimer.stop()
        showFeedback(saveConfirmed ? qsTr("Projet enregistré") : studio.status,
                     saveConfirmed ? "success" : "error")
    }
    function undoWithFeedback() {
        if (!studio.canUndo) return
        const label = studio.undoLabel
        studio.undo()
        if (feedbackTone === "notice") feedbackText = "" // la consigne vise l'action annulée
        showFeedback(qsTr("Annulé : %1").arg(label), "info")
    }
    function redoWithFeedback() {
        if (!studio.canRedo) return
        const label = studio.redoLabel
        studio.redo()
        showFeedback(qsTr("Rétabli : %1").arg(label), "info")
    }
    function duplicateWithFeedback() {
        if (editor.duplicate(5))
            showFeedback(qsTr("Sélection dupliquée"), "success")
    }
    Timer { id: workspaceNoticeTimer; interval: 1400; onTriggered: window.workspaceNotice = "" }


    function openProject() {
        if (!studio.busy)
            filePanel.requestOpen()
    }

    function saveProject() {
        if (studio.hasPath())
            confirmSave(studio.saveProject())
        else
            saveDialog.open()
    }

    FileDialog {
        id: saveDialog
        title: qsTr("Enregistrer le projet")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "osp"
        nameFilters: [qsTr("Projet OpenStitch (*.osp)")]
        onAccepted: window.confirmSave(studio.saveProjectAs(selectedFile))
    }

    property bool closeApproved: false
    FilePanel {
        id: filePanel
        // A raster import is an image-only operation: enter the first workspace
        // after the project has been successfully adopted.
        onImageImported: {
            if (!window.simpleMode) {
                workspaceCtl.setCurrent("image")
            } else {
                Qt.callLater(function() {
                    const item = workspaceLoader.item
                    if (window.simpleMode && item && item.objectName === "simpleSpace") {
                        item.requestedView = "source"
                        item.fit()
                    }
                })
            }
            window.showFeedback(qsTr("Image importée"), "success")
        }
        onQuitApproved: {
            window.closeApproved = true
            window.close()
        }
    }
    onClosing: function (close) {
        if (!window.closeApproved && !filePanel.requestQuit()) {
            close.accepted = false
            return
        }
        window.closeApproved = false
        window.persistSession()
    }
    ActionPalette { id: palette }
    function editCanvasText(vectorId) {
        textCanvasEditor.begin(vectorId, 0, 0)
    }
    TextCanvasEditor {
        id: textCanvasEditor
        anchors.fill: parent
        z: 40
        canvas: window.canvas
        actionController: typeof actions !== "undefined" ? actions : null
        threadController: typeof threads !== "undefined" ? threads : null
        onFinished: {
            if (window.toolController && window.toolController.activeTool === "text")
                window.toolController.activeTool = "select"
            if (window.canvas)
                window.canvas.forceActiveFocus()
        }
    }
    Connections {
        target: window.canvas
        function onTextEditRequested(vectorId) {
            if (!window.simpleMode)
                window.editCanvasText(vectorId)
        }
    }
    Connections {
        target: typeof tools !== "undefined" ? tools : null
        function onTextPlacementRequested(xMm, yMm) {
            if (!window.simpleMode)
                textCanvasEditor.begin("", xMm, yMm)
        }
    }
    // Le texte créé est sélectionné : on quitte l'outil Texte pour que « Modifier le texte » et la
    // poignée de déplacement s'appliquent au clic suivant, au lieu de rouvrir un formulaire.
    Connections {
        target: typeof actions !== "undefined" ? actions : null
        function onRan(id, ok) {
            if (ok && id === "text.add" && typeof tools !== "undefined" && tools.activeTool === "text")
                tools.activeTool = "select"
        }
    }
    CompanionPanel { id: companionPanel }

    // Registre des DockPanel : rouvrir un panneau masqué, le remettre à sa position par défaut, ou
    // ramener un panneau détaché — sans avoir à le retrouver soi-même dans l'espace.
    Controls.Popup {
        id: panelsMenu
        objectName: "panelsMenu"
        parent: Controls.Overlay.overlay
        modal: false
        focus: true
        width: 340
        padding: 10
        property var entries: []
        function refresh() { panelsMenu.entries = DockPanelRegistry.panelsForSpace(workspaceCtl.current) }
        // Sous le bouton « Panneaux », recalé dans la fenêtre à chaque ouverture.
        function place() {
            const overlay = Controls.Overlay.overlay
            if (!overlay) return
            // Bouton masqué (en-tête compact, ouverture depuis la palette) : en haut à droite.
            const anchor = panelsMenuButton
            const p = anchor && anchor.visible ? anchor.mapToItem(overlay, 0, anchor.height + 4)
                                               : Qt.point(overlay.width - panelsMenu.width - Theme.gap, 64)
            panelsMenu.x = Math.round(Math.max(Theme.gap, Math.min(p.x, overlay.width - panelsMenu.width - Theme.gap)))
            panelsMenu.y = Math.round(Math.max(Theme.gap, p.y))
        }
        onAboutToShow: { panelsMenu.refresh(); panelsMenu.place() }
        Connections {
            target: DockPanelRegistry
            function onChanged() { if (panelsMenu.visible) panelsMenu.refresh() }
        }
        Connections {
            target: workspaceCtl
            function onCurrentChanged() { if (panelsMenu.visible) panelsMenu.refresh() }
        }
        contentItem: ColumnLayout {
            spacing: 6
            StudioLabel { text: qsTr("Panneaux de cet espace"); role: "heading" }
            StudioLabel {
                visible: panelsMenu.entries.length === 0
                text: qsTr("Aucun panneau dans cet espace.")
                color: Theme.faint
            }
            Repeater {
                model: panelsMenu.entries
                delegate: RowLayout {
                    id: entryRow
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 6
                    StudioLabel { text: entryRow.modelData.title; Layout.fillWidth: true; elide: Text.ElideRight }
                    StudioButton {
                        objectName: "panelsMenu_" + entryRow.modelData.id + "_toggleHidden"
                        text: entryRow.modelData.panel.hidden ? qsTr("Afficher") : qsTr("Masquer")
                        quiet: true
                        onClicked: entryRow.modelData.panel.hidden = !entryRow.modelData.panel.hidden
                    }
                    StudioButton {
                        objectName: "panelsMenu_" + entryRow.modelData.id + "_reset"
                        visible: entryRow.modelData.panel.freePositioned
                        text: qsTr("Position par défaut")
                        quiet: true
                        onClicked: entryRow.modelData.panel.resetPosition()
                    }
                    StudioButton {
                        objectName: "panelsMenu_" + entryRow.modelData.id + "_detach"
                        visible: entryRow.modelData.panel.detachable
                        text: entryRow.modelData.panel.detached ? qsTr("Ramener") : qsTr("Détacher")
                        quiet: true
                        onClicked: entryRow.modelData.panel.detached ? entryRow.modelData.panel.reattach()
                                                                      : entryRow.modelData.panel.detach()
                    }
                }
            }
            Rectangle {
                visible: panelsMenu.entries.length > 0
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: Theme.divider
            }
            StudioButton {
                objectName: "panelsMenu_resetAll"
                visible: panelsMenu.entries.length > 0
                Layout.fillWidth: true
                text: qsTr("Tout remettre en place")
                iconName: "undo"
                tooltip: qsTr("Réaffiche, déplie et replace tous les panneaux de cet espace")
                onClicked: {
                    for (const entry of panelsMenu.entries) entry.panel.resetLayout()
                }
            }
        }
    }
    PreferencesDialog { id: prefsDialog; onGalleryRequested: themeGallery.openGallery() }
    ThemeGallery { id: themeGallery }
    // Recettes (--open-panels preferences, --theme-gallery) et palette de commandes.
    function openPreferences() { prefsDialog.openDialog() }
    function openThemeGallery() { themeGallery.openGallery() }
    ShortcutsSheet { id: shortcutsSheet }
    HelpDialog { id: helpDialog }

    // Interface preferences (theme, density, reduced motion) drive the Theme singleton.
    readonly property bool hasPrefs: typeof prefs !== "undefined" && prefs !== null
    Binding { target: Theme; property: "mode"; value: window.hasPrefs ? prefs.effectiveTheme : "dark" }
    Binding { target: Theme; property: "densityScale"; value: window.hasPrefs ? prefs.densityScale : 1.0 }
    // Mouvement réduit : préférence du Studio OU réglage système (« Afficher les animations »).
    Binding { target: Theme; property: "reducedMotion"; value: (window.hasPrefs && prefs.reducedMotion) || (window.hasThemeEngine && themeEngine.systemReducedMotion) }
    // Moteur de thèmes : thème résolu en C++ (ThemeController). Sans moteur, Theme garde Neo Studio.
    readonly property bool hasThemeEngine: typeof themeEngine !== "undefined" && themeEngine !== null
    Binding { target: Theme; property: "tokens"; value: window.hasThemeEngine ? themeEngine.tokens : ({}) }
    Binding { target: Theme; property: "styles"; value: window.hasThemeEngine ? themeEngine.styles : ({}) }
    Binding { target: Theme; property: "icons"; value: window.hasThemeEngine ? themeEngine.icons : ({}) }
    Binding { target: Theme; property: "meta"; value: window.hasThemeEngine ? themeEngine.meta : ({}) }

    // Invalidate the transient saved check as soon as the actual document becomes dirty.
    Connections {
        target: studio
        function onChanged() {
            if (studio.dirty && window.saveConfirmed) {
                window.saveConfirmed = false
                saveConfirmTimer.stop()
            }
        }
    }

    // Session restore: workspace and panels now, zoom once a document has been framed; the file
    // itself is reopened by the application at launch (main.cpp).
    function persistSession() {
        if (!hasPrefs)
            return
        const file = studio.hasPath() && typeof files !== "undefined" && files.recent.length > 0 ? files.recent[0].path : ""
        prefs.rememberSession({ file: file, workspace: workspaceCtl.currentIndex, space: workspaceCtl.current,
                                editOpen: workspaceCtl.editOpen, treeMode: workspaceCtl.treeMode,
                                zoom: canvas ? canvas.zoom : 1 })
    }
    Connections {
        target: workspaceCtl
        function onCurrentChanged() {
            if (window.simpleMode)
                return
            window.persistSession()
            const labels = { image: qsTr("Image"), segmentation: qsTr("Segmentation"),
                             vector: qsTr("Vecteurs"), points: qsTr("Points") }
            window.workspaceNotice = qsTr("Espace actif : ") + (labels[workspaceCtl.current] || workspaceCtl.current)
            workspaceNoticeTimer.restart()
        }
        function onPanelsChanged() { window.persistSession() }
    }
    Component.onCompleted: {
        if (!hasPrefs)
            return
        const s = prefs.session
        if (s.space !== undefined && spaceIds.indexOf(String(s.space)) >= 0)
            workspaceCtl.setCurrent(String(s.space))
        else if (s.workspace !== undefined && Number(s.workspace) >= 0
                 && Number(s.workspace) < spaceIds.length)
            workspaceCtl.setCurrent(spaceIds[Number(s.workspace)])
        workspaceCtl.editOpen = s.editOpen === "1"
        workspaceCtl.treeMode = s.treeMode === "1"
        window.applyExperienceMode(prefs.experienceMode === "simple")
    }

    // Espace Segmentation : la sélection est faite de RÉGIONS (RegionController), pas d'objets du
    // document ; Suppr supprime alors les régions sélectionnées (une étape d'annulation).
    readonly property bool regionsSelected: typeof regionTools !== "undefined" && regionTools !== null &&
                                           !window.simpleMode && workspaceCtl.current === "segmentation" && regionTools.selectedCount > 0
    // Espace Vecteur : « tout sélectionner » et « inverser » visent les FORMES, brodées ou non, par
    // tous les chemins (raccourci, bouton, menu, palette) ; ailleurs, les objets de broderie.
    Binding { target: editor; property: "shapeScope"; value: !window.simpleMode && workspaceCtl.current === "vector" }
    function deleteSelection() {
        if (window.regionsSelected)
            regionTools.deleteSelected()
        else if (toolController !== null && toolController.selectedNodeCount > 0)
            toolController.deleteSelectedNodes()
        else if (workspaceCtl.current === "vector")
            editor.deleteShapes() // espace Vecteur : la forme et ses broderies, une étape d'annulation
        else
            editor.deleteSelection()
    }

    // The ONE dispatcher behind the palette (and any menu): shortcuts and buttons call the same
    // functions, so every path has the same effect, enabled state and undo step.
    function dispatch(id) {
        // Les actions techniques ne sont pas accessibles via la palette ou le routage
        // global lorsque l'espace expert n'existe pas.
        if (simpleMode && ["cmd.file.new", "cmd.file.open", "cmd.file.save",
                           "cmd.file.save-as", "cmd.file.import-image",
                           "cmd.file.import-machine", "cmd.edit.undo", "cmd.edit.redo",
                           "cmd.view.fit", "cmd.view.zoom-in", "cmd.view.zoom-out",
                           "cmd.prefs.open", "cmd.help.about"].indexOf(id) < 0)
            return
        if (id.indexOf("cmd.tool.") === 0) {
            if (toolController)
                toolController.activeTool = id.substring(9)
            return
        }
        if (id.indexOf("cmd.workspace.") === 0) {
            const index = parseInt(id.substring(14))
            if (index >= 0 && index < spaceIds.length)
                workspaceCtl.setCurrent(spaceIds[index])
            return
        }
        switch (id) {
        case "cmd.file.new": filePanel.requestNew(); break
        case "cmd.file.open": openProject(); break
        case "cmd.file.save": saveProject(); break
        case "cmd.file.save-as": saveDialog.open(); break
        case "cmd.file.import-image": filePanel.importImageDialog(); break
        case "cmd.file.import-machine": filePanel.importMachineDialog(); break
        case "cmd.file.insert-design": filePanel.insertDesignDialog(); break
        case "cmd.edit.undo": undoWithFeedback(); break
        case "cmd.edit.redo": redoWithFeedback(); break
        case "cmd.edit.duplicate": duplicateWithFeedback(); break
        case "cmd.edit.delete": deleteSelection(); break
        case "cmd.edit.remove-stitches": editor.removeStitchesOnly(); break
        case "cmd.edit.group": editor.group(""); break
        case "cmd.edit.ungroup": editor.ungroup(); break
        case "cmd.edit.rotate-cw": editor.rotate90(true); break
        case "cmd.edit.rotate-ccw": editor.rotate90(false); break
        case "cmd.edit.mirror-h": editor.mirror(true); break
        case "cmd.edit.mirror-v": editor.mirror(false); break
        case "cmd.edit.copy": editor.copySelection(); break
        case "cmd.edit.paste": editor.pasteSelection(); break
        case "cmd.edit.cut": editor.cutSelection(); break
        case "cmd.edit.eyedropper": editor.eyedropper = !editor.eyedropper; break
        case "cmd.select.all": editor.selectAll(); break
        case "cmd.select.invert": editor.invertSelection(); break
        case "cmd.select.clear": studio.clearSelection(); break
        case "cmd.arrange.forward": editor.stack("forward"); break
        case "cmd.arrange.backward": editor.stack("backward"); break
        case "cmd.arrange.front": editor.stack("front"); break
        case "cmd.arrange.back": editor.stack("back"); break
        case "cmd.view.fit":
            if (simpleMode && workspaceLoader.item) workspaceLoader.item.fit()
            else if (canvas) canvas.fitDesign()
            break
        case "cmd.view.zoom-in": if (canvas) canvas.zoomAt(1.25, canvas.width / 2, canvas.height / 2); break
        case "cmd.view.zoom-out": if (canvas) canvas.zoomAt(0.8, canvas.width / 2, canvas.height / 2); break
        case "cmd.view.zoom-selection": if (canvas) canvas.zoomToSelection(); break
        case "cmd.view.zoom-reset": if (canvas) canvas.resetZoom(); break
        case "cmd.prefs.open": prefsDialog.openDialog(); break
        case "cmd.panels.open": panelsMenu.open(); break
        case "cmd.companion.open": companionPanel.openPanel(); break
        case "cmd.companion.toggle":
            if (typeof companion !== "undefined")
                (companion.bridgeActive ? companion.setBridgeEnabled(false) : companion.prepareClaudeCode())
            break
        case "cmd.help.shortcuts": shortcutsSheet.openSheet(); break
        case "cmd.help.guide": helpDialog.show("guide"); break
        case "cmd.help.tool": helpDialog.show("tool", typeof help !== "undefined" && toolController
                                              ? help.toolHelp(toolController.activeTool, toolController.hint) : ""); break
        case "cmd.help.about": helpDialog.show("about"); break
        }
        // Keyboard control returns to the canvas, except when a dialog just took it.
        if (id.indexOf("cmd.prefs") !== 0 && id.indexOf("cmd.companion") !== 0 && id.indexOf("cmd.help") !== 0
                && id.indexOf("cmd.panels") !== 0)
            if (canvas)
                canvas.forceActiveFocus()
    }
    // Keyboard invariant: the focus never rests on an item the user cannot see (a button of a
    // collapsed panel or of a closed popup). When it does, the canvas takes it back.
    onActiveFocusItemChanged: {
        const item = window.activeFocusItem
        if (item !== null && item !== canvas && !item.visible)
            Qt.callLater(function () {
                if (window.activeFocusItem && !window.activeFocusItem.visible && canvas)
                    canvas.forceActiveFocus()
            })
    }
    Connections {
        target: actions
        function onCommandRequested(id) { window.dispatch(id) }
        function onNotice(message) { window.showFeedback(message, "notice") }
    }
    Connections {
        target: typeof inspector !== "undefined" ? inspector : null
        function onNotice(message) { window.showFeedback(message, "notice") }
    }

    // QA-STUDIO-001 KEY-010/CTL-018/019: an editable field, spin box, slider or combo that has
    // the focus owns the arrow / Delete / Home / End / Escape keys; the global canvas shortcuts
    // (nudge, delete, restack) must not fire behind it.
    readonly property bool keyboardOwnedByControl: {
        const item = window.activeFocusItem
        // `ownsKeyboard` : un contrôle composé (barre de fils d'un fondu…) qui gère lui-même
        // flèches, Début/Fin et Suppr ; sans lui, ces touches déplaceraient ou supprimeraient
        // l'objet sélectionné.
        return textCanvasEditor.visible || !!item && (item.cursorPosition !== undefined || item.stepSize !== undefined ||
                          item.popup !== undefined || item.ownsKeyboard === true)
    }

    Shortcut { sequence: "Ctrl+K"; enabled: !window.simpleMode && !textCanvasEditor.visible; onActivated: palette.openList() }
    Shortcut { sequence: "Ctrl+J"; enabled: !window.simpleMode && !textCanvasEditor.visible; onActivated: companionPanel.openPanel() }
    Shortcut { sequence: "Ctrl+,"; enabled: !textCanvasEditor.visible; onActivated: prefsDialog.openDialog() }
    Shortcut { sequence: "F1"; enabled: !window.simpleMode && !textCanvasEditor.visible; onActivated: shortcutsSheet.openSheet() }
    Shortcut { sequence: "Shift+F1"; enabled: !window.simpleMode && !textCanvasEditor.visible; onActivated: window.dispatch("cmd.help.tool") }
    Shortcut { sequence: "Ctrl+N"; enabled: !textCanvasEditor.visible && !studio.busy; onActivated: filePanel.requestNew() }
    Shortcut { sequence: "Ctrl+S"; enabled: !textCanvasEditor.visible && !studio.busy; onActivated: window.saveProject() }
    Shortcut { sequence: "Ctrl+Shift+S"; enabled: !textCanvasEditor.visible && !studio.busy; onActivated: saveDialog.open() }
    Shortcut { sequence: "Ctrl+Z"; enabled: !textCanvasEditor.visible && studio.canUndo; onActivated: window.undoWithFeedback() }
    Shortcut { sequence: "Ctrl+Y"; enabled: !textCanvasEditor.visible && studio.canRedo; onActivated: window.redoWithFeedback() }
    Shortcut { sequence: "Ctrl+Shift+Z"; enabled: !textCanvasEditor.visible && studio.canRedo; onActivated: window.redoWithFeedback() }
    // Arrow keys nudge the selection by 1 mm (Shift: 5 mm); Y is up in model space.
    Shortcut { sequence: "Left"; enabled: !window.simpleMode && studio.hasSelection && !window.keyboardOwnedByControl; onActivated: studio.moveSelection(-1, 0) }
    Shortcut { sequence: "Right"; enabled: !window.simpleMode && studio.hasSelection && !window.keyboardOwnedByControl; onActivated: studio.moveSelection(1, 0) }
    Shortcut { sequence: "Up"; enabled: !window.simpleMode && studio.hasSelection && !window.keyboardOwnedByControl; onActivated: studio.moveSelection(0, 1) }
    Shortcut { sequence: "Down"; enabled: !window.simpleMode && studio.hasSelection && !window.keyboardOwnedByControl; onActivated: studio.moveSelection(0, -1) }
    Shortcut { sequence: "Shift+Left"; enabled: !window.simpleMode && studio.hasSelection && !window.keyboardOwnedByControl; onActivated: studio.moveSelection(-5, 0) }
    Shortcut { sequence: "Shift+Right"; enabled: !window.simpleMode && studio.hasSelection && !window.keyboardOwnedByControl; onActivated: studio.moveSelection(5, 0) }
    Shortcut { sequence: "Shift+Up"; enabled: !window.simpleMode && studio.hasSelection && !window.keyboardOwnedByControl; onActivated: studio.moveSelection(0, 5) }
    Shortcut { sequence: "Shift+Down"; enabled: !window.simpleMode && studio.hasSelection && !window.keyboardOwnedByControl; onActivated: studio.moveSelection(0, -5) }
    Shortcut { sequence: "Ctrl+O"; enabled: !textCanvasEditor.visible && !studio.busy; onActivated: window.openProject() }
    Shortcut {
        sequence: "F"
        enabled: !textCanvasEditor.visible
        onActivated: {
            if (window.simpleMode && workspaceLoader.item)
                workspaceLoader.item.fit()
            else if (canvas)
                canvas.fitDesign()
        }
    }
    Shortcut {
        sequence: studio.selectionTool.shortcut
        enabled: !textCanvasEditor.visible && (!window.simpleMode || (workspaceLoader.item && !workspaceLoader.item.showSource))
        onActivated: { if (canvas) canvas.panMode = false }
    }
    Shortcut { sequence: studio.panTool.shortcut; enabled: !textCanvasEditor.visible; onActivated: { if (canvas) canvas.panMode = true } }
    // Escape inside a field only leaves the field; it must not silently drop the selection.
    Shortcut {
        sequence: "Escape"
        enabled: !textCanvasEditor.visible
        onActivated: {
            if (window.keyboardOwnedByControl) { window.activeFocusItem.focus = false; return }
            // L'espace courant quitte d'abord son outil modal (recadrage, pipette, règle…) : un
            // second Shortcut « Escape » rendrait la touche ambiguë et aucun ne s'exécuterait.
            const space = spaceHost ? spaceHost.space : null
            if (space && typeof space.cancelTool === "function" && space.cancelTool()) return
            // Puis la carte « Rendu photo terminé », avant de toucher à la sélection.
            if (filePanel.dismissNotification()) return
            editor.eyedropper = false
            if (!canvas || !canvas.cancelGesture()) studio.clearSelection()
        }
    }
    Shortcut { sequence: "Ctrl+A"; enabled: !window.simpleMode && !textCanvasEditor.visible; onActivated: editor.selectAll() }
    Shortcut { sequence: "Ctrl+I"; enabled: !window.simpleMode && !textCanvasEditor.visible; onActivated: editor.invertSelection() }
    // One focus-independent handler: selected path nodes first, otherwise the selected objects.
    Shortcut {
        sequence: "Delete"
        enabled: !window.simpleMode && !window.keyboardOwnedByControl &&
                 (studio.hasSelection || window.regionsSelected ||
                  (toolController !== null && toolController.selectedNodeCount > 0))
        onActivated: window.deleteSelection()
    }
    // Maj+Suppr : retirer seulement les points, la forme reste (reconvertible).
    Shortcut {
        sequence: "Shift+Delete"
        enabled: !window.simpleMode && !window.keyboardOwnedByControl && editor.selectedEmbroideryCount > 0
        onActivated: editor.removeStitchesOnly()
    }
    Shortcut { sequence: "Ctrl+D"; enabled: !window.simpleMode && !textCanvasEditor.visible && studio.hasSelection; onActivated: window.duplicateWithFeedback() }
    Shortcut { sequence: "Ctrl+G"; enabled: !window.simpleMode && !textCanvasEditor.visible && editor.selectedEmbroideryCount > 1; onActivated: editor.group("") }
    Shortcut { sequence: "Ctrl+Shift+G"; enabled: !window.simpleMode && !textCanvasEditor.visible && studio.hasSelection; onActivated: editor.ungroup() }
    Shortcut { sequence: "Ctrl+R"; enabled: !window.simpleMode && !textCanvasEditor.visible && studio.hasSelection; onActivated: editor.rotate90(true) }
    Shortcut { sequence: "Ctrl+Shift+R"; enabled: !window.simpleMode && !textCanvasEditor.visible && studio.hasSelection; onActivated: editor.rotate90(false) }
    Shortcut { sequence: "Ctrl+Shift+H"; enabled: !window.simpleMode && !textCanvasEditor.visible && studio.hasSelection; onActivated: editor.mirror(true) }
    Shortcut { sequence: "Ctrl+M"; enabled: !window.simpleMode && !textCanvasEditor.visible && studio.hasSelection; onActivated: editor.mirror(false) }
    Shortcut { sequence: "Ctrl+C"; enabled: !window.simpleMode && !textCanvasEditor.visible && studio.hasSelection; onActivated: window.dispatch("cmd.edit.copy") }
    Shortcut { sequence: "Ctrl+V"; enabled: !window.simpleMode && !textCanvasEditor.visible && !studio.busy; onActivated: window.dispatch("cmd.edit.paste") }
    Shortcut { sequence: "Ctrl+X"; enabled: !window.simpleMode && !textCanvasEditor.visible && studio.hasSelection; onActivated: window.dispatch("cmd.edit.cut") }
    Shortcut { sequence: "Ctrl+0"; enabled: !window.simpleMode && !textCanvasEditor.visible; onActivated: window.dispatch("cmd.view.zoom-reset") }
    Shortcut { sequence: "PgUp"; enabled: !window.simpleMode && studio.hasSelection && !window.keyboardOwnedByControl; onActivated: editor.stack("forward") }
    Shortcut { sequence: "PgDown"; enabled: !window.simpleMode && studio.hasSelection && !window.keyboardOwnedByControl; onActivated: editor.stack("backward") }
    Shortcut { sequence: "End"; enabled: !window.simpleMode && studio.hasSelection && !window.keyboardOwnedByControl; onActivated: editor.stack("front") }
    Shortcut { sequence: "Home"; enabled: !window.simpleMode && studio.hasSelection && !window.keyboardOwnedByControl; onActivated: editor.stack("back") }
    Shortcut { sequence: "I"; enabled: !window.simpleMode && !textCanvasEditor.visible && studio.hasSelection; onActivated: editor.eyedropper = !editor.eyedropper }
    // Ctrl+1..4 (changement d'espace) : Shortcut de SpaceHost.

    // Plan de travail : semis de points fixe derrière les cartes et le canevas (transparent).
    // Dessiné une fois par taille de fenêtre ; aucun shader, donc identique en rendu logiciel.
    // Fond du plan de travail : style « desk » du thème (dégradé, texture en mosaïque).
    ThemedSurface {
        objectName: "studioDeskSurface"
        anchors.fill: parent
        themeStyle: Theme.style("desk", "default", "normal")
        fill: Theme.background
        texture: Theme.deskTexture
        textureOpacity: Theme.deskTextureOpacity
        animated: false
    }
    Canvas {
        id: desk
        objectName: "studioDesk"
        anchors.fill: parent
        property color dot: Theme.deskDot
        property int step: Theme.deskStep
        onDotChanged: requestPaint()
        onStepChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.fillStyle = desk.dot
            const step = Theme.deskStep
            for (let y = step / 2; y < height; y += step)
                for (let x = step / 2; x < width; x += step)
                    ctx.fillRect(x, y, 1.5, 1.5)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // En-tête flottant : marque et document à gauche, parcours des quatre espaces au centre,
        // actions à droite. Une seule action pleine (Enregistrer, quand il y a quelque chose à
        // enregistrer) ; le reste est discret pour laisser le canevas dominer.
        StudioCard {
            id: headerCard
            objectName: "studioHeader"
            themeComponent: "header"
            z: 3
            Layout.fillWidth: true
            Layout.preferredHeight: 52
            Layout.leftMargin: Theme.gap
            Layout.rightMargin: Theme.gap
            Layout.topMargin: Theme.gap

            // Paliers de largeur : les libellés secondaires cèdent la place avant le parcours.
            readonly property bool wide: window.width >= 1560
            // 1400 : en dessous, marque, libellé du cadre et Panneaux ne tiennent plus à côté des
            // quatre étapes, et « Enregistrer » sortait de l'en-tête (vérifié par
            // test_studio_history::headerButtonsStayInsideTheHeaderAtEveryWidth).
            readonly property bool compact: window.width < 1400

            RowLayout {
                id: headerRow
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 6
                spacing: 4

                StudioBrand {
                    objectName: "headerBrand"
                    Layout.preferredWidth: 22
                    Layout.preferredHeight: 22
                }
                Text {
                    // Hors grand écran : la marque (déjà dans le titre de la fenêtre et le logo) cède sa
                    // place au nom du projet et à « Enregistrer ».
                    visible: headerCard.wide
                    text: "OpenStitch"
                    color: Theme.foreground
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.headingSize
                    font.weight: Font.DemiBold
                    Layout.leftMargin: 4
                }
                Text {
                    objectName: "documentTitle"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 40
                    Layout.leftMargin: 8
                    text: studio.title
                    elide: Text.ElideMiddle
                    color: Theme.muted
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.bodySize
                }
                Text {
                    objectName: "dirtyIndicator"
                    visible: studio.dirty
                    // La pastille seule, à toutes les largeurs : Enregistrer passe déjà en bouton plein
                    // quand il y a des modifications ; la phrase entière (≈ 200 px) poussait les
                    // boutons hors de l'en-tête. Elle reste dans l'infobulle et pour les lecteurs d'écran.
                    text: qsTr("●")
                    color: Theme.warning
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.smallSize
                    Layout.rightMargin: 8
                    Accessible.role: Accessible.StaticText
                    Accessible.name: qsTr("Modifications non enregistrées")
                    HoverHandler { id: dirtyHover }
                    StudioToolTip {
                        text: qsTr("Modifications non enregistrées")
                        visible: dirtyHover.hovered
                    }
                }

                // Emplacement du parcours : SpaceHost y installe ses quatre étapes.
                Item {
                    id: stepperSlot
                    objectName: "stepperSlot"
                    visible: !window.simpleMode
                    implicitWidth: window.spaceHost ? window.spaceHost.tabsWidth : 0
                    implicitHeight: 40
                }

                Item { Layout.fillWidth: true; Layout.minimumWidth: 4 }

                // Cadre du document, toujours visible : un clic ouvre le réglage rapide.
                StudioButton {
                    objectName: "hoopButton"
                    visible: !window.simpleMode
                    // Avertissement quand les formes dépassent le cadre (relu à chaque modification).
                    readonly property string overflow: {
                        studio.commandCount
                        return typeof files !== "undefined" && files !== null ? files.designHoopWarning() : ""
                    }
                    // Libellé court quand le motif dépasse : le détail est dans l'infobulle, et un
                    // libellé long tronquait le nom du projet et poussait « Enregistrer » au bord.
                    // Étroit : l'avertissement garde au moins un « ⚠ » (l'infobulle dit lequel).
                    text: !window.spaceHost ? "" : headerCard.compact ? (overflow.length > 0 ? qsTr("⚠") : "")
                          : overflow.length > 0 ? qsTr("⚠ Cadre %1 trop petit").arg(window.spaceHost.hoopSummary())
                          : qsTr("Cadre %1").arg(window.spaceHost.hoopSummary())
                    iconName: headerCard.compact ? "fit" : ""
                    quiet: true
                    tooltip: overflow.length > 0 ? overflow + "\n" + qsTr("Cliquez pour choisir un autre cadre.")
                             : qsTr("Cadre : forme, dimensions, marge, Mes cadres (aussi au clic droit sur le canevas)")
                    onClicked: if (window.spaceHost) window.spaceHost.openHoop(null, 0, 0)
                }

                StudioButton {
                    objectName: "undoButton"
                    iconName: "undo"
                    quiet: true
                    tooltip: studio.canUndo ? qsTr("Annuler : %1").arg(studio.undoLabel) : qsTr("Rien à annuler")
                    disabledReason: qsTr("Rien à annuler")
                    shortcutLabel: "Ctrl+Z"
                    enabled: studio.canUndo
                    onClicked: window.undoWithFeedback()
                }

                StudioButton {
                    objectName: "redoButton"
                    iconName: "redo"
                    quiet: true
                    tooltip: studio.canRedo ? qsTr("Rétablir : %1").arg(studio.redoLabel) : qsTr("Rien à rétablir")
                    disabledReason: qsTr("Rien à rétablir")
                    shortcutLabel: "Ctrl+Y"
                    enabled: studio.canRedo
                    onClicked: window.redoWithFeedback()
                }

                StudioButton {
                    objectName: "historyToggle"
                    text: ""
                    iconName: "chevron"
                    iconRotation: window.historyHub && window.historyHub.opened ? 90 : 0
                    quiet: true
                    visible: window.historyHub !== null && window.historyHub.available
                    active: window.historyHub !== null && window.historyHub.opened
                    tooltip: qsTr("Historique : afficher les étapes du document")
                    onClicked: if (window.historyHub) window.historyHub.opened = !window.historyHub.opened
                }

                Rectangle { implicitWidth: 1; implicitHeight: 18; color: Theme.border; Layout.leftMargin: 4; Layout.rightMargin: 4 }

                StudioButton {
                    objectName: "fileMenuButton"
                    visible: !window.simpleMode
                    text: qsTr("Fichier")
                    quiet: true
                    tooltip: qsTr("Récents, imports et exports")
                    enabled: !studio.busy
                    onClicked: filePanel.openMenu()
                }

                StudioButton {
                    id: panelsMenuButton
                    objectName: "panelsMenuButton"
                    // En-tête compact : la place manque (Enregistrer serait coupé) ; le menu reste
                    // ouvert à la palette (Ctrl+K ▸ « Panneaux de l'espace… »).
                    visible: !window.simpleMode && !headerCard.compact
                    text: ""
                    iconName: "panels"
                    quiet: true
                    tooltip: qsTr("Afficher, replacer ou détacher les panneaux de cet espace")
                    onClicked: panelsMenu.visible ? panelsMenu.close() : panelsMenu.open()
                }

                StudioButton {
                    objectName: "openProjectButton"
                    // Ouvrir est l'action la plus fréquente du journal d'usage (Fichier ▸ Ouvrir,
                    // docs/desktop-v2/40-check-up-v1.md) : toujours visible, en icône hors grand écran.
                    text: window.simpleMode || headerCard.wide ? qsTr("Ouvrir") : ""
                    iconName: window.simpleMode || headerCard.wide ? "" : "open"
                    quiet: true
                    tooltip: qsTr("Ouvrir un projet, une broderie machine ou une image")
                    shortcutLabel: "Ctrl+O"
                    showShortcutLabel: false
                    enabled: !studio.busy
                    onClicked: window.openProject()
                }

                StudioButton {
                    objectName: "paletteButton"
                    visible: !window.simpleMode
                    // Commandes, Préférences et Aide : quelques clics par mois dans le journal d'usage
                    // (docs/desktop-v2/40-check-up-v1.md) ; icônes à toutes les largeurs, libellé en
                    // infobulle. La place va au nom du projet, à Ouvrir et à Enregistrer.
                    text: ""
                    iconName: "command"
                    quiet: true
                    tooltip: qsTr("Palette de commandes (Ctrl+K)")
                    shortcutLabel: "Ctrl+K"
                    showShortcutLabel: false
                    onClicked: palette.openList()
                }
                StudioButton {
                    objectName: "companionButton"
                    visible: !window.simpleMode && headerCard.wide
                    text: qsTr("IA")
                    quiet: true
                    tooltip: qsTr("Compagnon IA : discussion, pont MCP, propositions")
                    shortcutLabel: "Ctrl+J"
                    showShortcutLabel: false
                    onClicked: companionPanel.openPanel()
                }
                StudioButton {
                    objectName: "prefsButton"
                    visible: window.simpleMode || !headerCard.compact
                    text: window.simpleMode ? qsTr("Préférences") : ""
                    iconName: window.simpleMode ? "" : "settings"
                    quiet: true
                    tooltip: qsTr("Préférences : thème, densité, animations, compagnon IA")
                    shortcutLabel: "Ctrl+,"
                    showShortcutLabel: false
                    onClicked: prefsDialog.openDialog()
                }
                StudioButton {
                    objectName: "helpButton"
                    visible: !window.simpleMode
                    text: ""
                    iconName: "help"
                    quiet: true
                    tooltip: qsTr("Raccourcis, guide de prise en main, À propos")
                    shortcutLabel: "F1"
                    showShortcutLabel: false
                    onClicked: shortcutsSheet.openSheet()
                }

                StudioButton {
                    objectName: "saveProjectButton"
                    text: headerCard.compact && !window.simpleMode ? "" : (window.saveConfirmed ? qsTr("Enregistré") : qsTr("Enregistrer"))
                    iconName: window.saveConfirmed ? "check" : "save"
                    // L'action pleine n'apparaît que lorsqu'il y a réellement quelque chose à enregistrer.
                    emphasized: studio.dirty
                    tooltip: qsTr("Enregistrer le projet (Ctrl+Maj+S : sous…)")
                    shortcutLabel: "Ctrl+S"
                    showShortcutLabel: false
                    enabled: !studio.busy
                    onClicked: window.saveProject()
                    Layout.leftMargin: 4
                }
            }
        }

        Loader {
            id: workspaceLoader
            objectName: "experienceHost"
            Layout.fillWidth: true
            Layout.fillHeight: true
            sourceComponent: window.simpleMode ? simpleWorkspace : expertWorkspace
            onLoaded: Qt.callLater(window.finishExperienceSwitch)
        }

        Component {
            id: expertWorkspace
            SpaceHost {
                workspace: workspaceCtl
                tabsHost: stepperSlot
                property alias historyPanel: historyHub
                onStageFeedback: function(message, tone) { window.showFeedback(message, tone) }

                HistoryPanel { id: historyHub; anchors.fill: parent; z: 10 }
            }
        }

        // Socle Simple : canevas dédié au même document, sans PointsSpace ni panneaux experts.
        // La numérisation et les réglages de tissu seront ajoutés par L2/L3.
        Component {
            id: simpleWorkspace
            Item {
                id: simpleRoot
                objectName: "simpleSpace"
                readonly property var canvas: simpleCanvas
                readonly property var sourceController: typeof imageSpace !== "undefined" ? imageSpace : null
                readonly property bool hasImage: sourceController !== null && sourceController.hasImage
                readonly property bool hasEmbroidery: studio.objects.length > 0
                property string requestedView: ""
                readonly property bool showSource: hasImage && (!hasEmbroidery || requestedView === "source")
                readonly property var colourController: typeof inspector !== "undefined" ? inspector : null
                readonly property var box: editor.selectionBox
                // Les sélections de formes provenant du mode expert sont conservées, mais
                // non éditables ici tant que l'utilisateur n'a pas choisi des objets brodés.
                readonly property bool canEdit: hasEmbroidery && !showSource && !studio.busy
                                                && editor.selectedEmbroideryCount > 0
                                                && editor.selectedEmbroideryCount === editor.selectedCount
                readonly property bool canColour: canEdit && colourController !== null
                                                  && colourController.count > 0
                property string editError: ""

                function resetFields() {
                    if (widthField)
                        widthField.text = ""
                    if (heightField)
                        heightField.text = ""
                    editError = ""
                }
                function resizeSelection(axis, text) {
                    if (!canEdit)
                        return false
                    const value = Number(text.trim().replace(",", "."))
                    const oldSize = axis === "width" ? box.width : box.height
                    if (!Number.isFinite(value) || value <= 0 || !Number.isFinite(oldSize)
                            || oldSize <= 0 || !Number.isFinite(box.cx) || !Number.isFinite(box.cy)) {
                        editError = qsTr("Indiquez une dimension positive en millimètres.")
                        return false
                    }
                    const factor = value / oldSize
                    if (!Number.isFinite(factor) || factor <= 0) {
                        editError = qsTr("Cette dimension est hors limites.")
                        return false
                    }
                    if (Math.abs(factor - 1) < 0.0001) {
                        resetFields()
                        return true
                    }
                    if (!editor.scale(factor, box.cx, box.cy)) {
                        editError = editor.message
                        return false
                    }
                    resetFields()
                    window.showFeedback(qsTr("Dimensions modifiées"), "success")
                    return true
                }
                function applyColour(hex) {
                    if (!canColour)
                        return false
                    const error = colourController.setColour(hex)
                    editError = error
                    if (error === "")
                        window.showFeedback(qsTr("Couleur modifiée"), "success")
                    return error === ""
                }
                function runEdit(kind) {
                    if (!canEdit)
                        return
                    let ok = false
                    if (kind === "rotate")
                        ok = editor.rotate90(true)
                    else if (kind === "duplicate")
                        ok = editor.duplicate(5)
                    else if (kind === "delete")
                        ok = editor.deleteSelection()
                    editError = ok ? "" : editor.message
                    if (ok)
                        window.showFeedback(editor.message || qsTr("Modification effectuée"), "success")
                }
                onShowSourceChanged: {
                    if (simpleCanvas) {
                        simpleCanvas.cancelGesture()
                        // GpuCanvas sélectionne aussi via la scène en l'absence de couche de points :
                        // le mode image doit rester une navigation, sans toucher à la sélection.
                        simpleCanvas.panMode = showSource
                    }
                    if (colourDialog && colourDialog.visible)
                        colourDialog.close()
                }
                Connections {
                    target: studio
                    function onSelectionChanged() {
                        simpleRoot.resetFields()
                        if (colourDialog.visible)
                            colourDialog.close()
                    }
                }
                ColorDialog {
                    id: colourDialog
                    objectName: "simpleColourDialog"
                    title: qsTr("Couleur de la sélection")
                    property int openedRevision: -1
                    onAccepted: {
                        if (simpleRoot.canColour && openedRevision === simpleRoot.colourController.revision)
                            simpleRoot.applyColour(selectedColor.toString())
                    }
                }

                function attachSource() {
                    if (sourceController)
                        sourceController.attachCanvas(simpleCanvas)
                    simpleCanvas.panMode = showSource
                }
                function fit() {
                    if (showSource && sourceController)
                        sourceController.fit()
                    else
                        simpleCanvas.fitDesign()
                }
                Connections {
                    target: studio
                    function onDocumentReplaced() {
                        simpleRoot.requestedView = ""
                        simpleRoot.resetFields()
                        if (colourDialog.visible)
                            colourDialog.close()
                        Qt.callLater(simpleRoot.fit)
                    }
                }

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: Theme.gap
                    spacing: Theme.gap
                    RowLayout {
                        Layout.fillWidth: true
                        StudioButton {
                            objectName: "simpleSourceButton"
                            text: qsTr("Image")
                            enabled: simpleRoot.hasImage
                            active: simpleRoot.showSource
                            onClicked: simpleRoot.requestedView = "source"
                        }
                        StudioButton {
                            objectName: "simpleEmbroideryButton"
                            text: qsTr("Broderie")
                            enabled: simpleRoot.hasEmbroidery
                            active: simpleRoot.hasEmbroidery && !simpleRoot.showSource
                            onClicked: simpleRoot.requestedView = "embroidery"
                        }
                        StudioButton {
                            objectName: "simpleFitButton"
                            text: qsTr("Cadrer")
                            iconName: "fit"
                            onClicked: simpleRoot.fit()
                        }
                        StudioButton {
                            objectName: "simpleSelectButton"
                            text: qsTr("Sélectionner")
                            active: !simpleRoot.showSource && !simpleCanvas.panMode
                            enabled: simpleRoot.hasEmbroidery && !simpleRoot.showSource && !studio.busy
                            onClicked: {
                                simpleCanvas.panMode = false
                                simpleCanvas.forceActiveFocus()
                            }
                        }
                        StudioButton {
                            objectName: "simplePanButton"
                            text: qsTr("Déplacer la vue")
                            active: simpleCanvas.panMode
                            onClicked: {
                                simpleCanvas.panMode = true
                                simpleCanvas.forceActiveFocus()
                            }
                        }
                        Item { Layout.fillWidth: true }
                        StudioButton {
                            objectName: "simpleExportButton"
                            text: qsTr("Exporter")
                            emphasized: simpleRoot.hasEmbroidery
                            enabled: simpleRoot.hasEmbroidery && !studio.busy
                                     && typeof files !== "undefined" && files !== null
                            onClicked: filePanel.openExportDialog()
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: Theme.gap
                        StudioCard {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            GpuCanvas {
                                id: simpleCanvas
                                objectName: "simpleCanvas"
                                anchors.fill: parent
                                controller: studio
                                // Même éditeur que le mode Expert, sans outils de nœuds ni digitizer.
                                editor: simpleRoot.showSource || studio.busy ? null : window.editController
                                layers: ({ sourceImage: simpleRoot.showSource,
                                           regions: false, vectors: false,
                                           stitches: !simpleRoot.showSource,
                                           selectionOverlays: !simpleRoot.showSource })
                                focus: true
                            }
                            TransformHandles {
                                anchors.fill: parent
                                canvas: simpleCanvas
                                visible: simpleRoot.canEdit && !simpleCanvas.panMode
                            }
                            ColumnLayout {
                                anchors.centerIn: parent
                                width: Math.min(parent.width - 32, 400)
                                visible: !simpleRoot.hasImage && !simpleRoot.hasEmbroidery
                                StudioLabel {
                                    Layout.fillWidth: true
                                    text: qsTr("Aucune image ou broderie à afficher. Ouvrez un fichier ou retrouvez les formes de votre projet en mode Expert.")
                                    wrapMode: Text.WordWrap
                                }
                                StudioButton {
                                    objectName: "simpleEmptyOpenButton"
                                    text: qsTr("Ouvrir")
                                    emphasized: true
                                    enabled: !studio.busy
                                    Layout.alignment: Qt.AlignHCenter
                                    onClicked: window.openProject()
                                }
                            }
                        }
                        StudioCard {
                            objectName: "simpleInspector"
                            visible: simpleRoot.hasEmbroidery && !simpleRoot.showSource
                            Layout.preferredWidth: 268
                            Layout.minimumWidth: 240
                            Layout.fillHeight: true
                            Controls.ScrollView {
                                anchors.fill: parent
                                anchors.margins: Theme.panelPadding
                                clip: true
                                contentWidth: availableWidth
                                Controls.ScrollBar.horizontal.policy: Controls.ScrollBar.AlwaysOff
                                ColumnLayout {
                                    width: parent.width
                                    spacing: 10
                                    StudioLabel {
                                        Layout.fillWidth: true
                                        role: "heading"
                                        text: simpleRoot.canEdit ? qsTr("Modifier la sélection") : qsTr("Votre broderie")
                                    }
                                    StudioLabel {
                                        Layout.fillWidth: true
                                        text: simpleRoot.canEdit
                                              ? (editor.selectedEmbroideryCount <= 1 ? qsTr("%1 objet sélectionné")
                                                                                     : qsTr("%1 objets sélectionnés"))
                                                .arg(editor.selectedEmbroideryCount)
                                              : qsTr("Cliquez sur une zone de la broderie pour la modifier.")
                                    }
                                    RowLayout {
                                        Layout.fillWidth: true
                                        StudioButton {
                                            objectName: "simpleSelectAllButton"
                                            text: qsTr("Tout sélectionner")
                                            enabled: !studio.busy
                                            onClicked: {
                                                editor.selectAll()
                                                simpleCanvas.panMode = false
                                            }
                                        }
                                        StudioButton {
                                            objectName: "simpleClearSelectionButton"
                                            iconName: "close"
                                            tooltip: qsTr("Annuler la sélection")
                                            enabled: studio.hasSelection
                                            onClicked: studio.clearSelection()
                                        }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        visible: simpleRoot.canEdit
                                        spacing: 6
                                        StudioLabel { role: "body"; text: qsTr("Dimensions") }
                                        StudioLabel {
                                            Layout.fillWidth: true
                                            text: qsTr("Les proportions sont conservées.")
                                        }
                                        StudioLabel {
                                            Layout.fillWidth: true
                                            text: simpleRoot.box.width === undefined ? ""
                                                : qsTr("Actuellement : %1 × %2 mm")
                                                    .arg(Number(simpleRoot.box.width).toFixed(1))
                                                    .arg(Number(simpleRoot.box.height).toFixed(1))
                                        }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            StudioTextField {
                                                id: widthField
                                                objectName: "simpleWidthField"
                                                Layout.fillWidth: true
                                                Layout.minimumWidth: 70
                                                placeholderText: qsTr("Largeur (mm)")
                                                Accessible.name: placeholderText
                                                enabled: simpleRoot.box.width > 0
                                                onAccepted: simpleRoot.resizeSelection("width", text)
                                            }
                                            StudioButton {
                                                objectName: "simpleApplyWidthButton"
                                                text: qsTr("OK")
                                                enabled: widthField.enabled && widthField.text.trim().length > 0
                                                tooltip: qsTr("Appliquer la largeur")
                                                onClicked: simpleRoot.resizeSelection("width", widthField.text)
                                            }
                                        }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            StudioTextField {
                                                id: heightField
                                                objectName: "simpleHeightField"
                                                Layout.fillWidth: true
                                                Layout.minimumWidth: 70
                                                placeholderText: qsTr("Hauteur (mm)")
                                                Accessible.name: placeholderText
                                                enabled: simpleRoot.box.height > 0
                                                onAccepted: simpleRoot.resizeSelection("height", text)
                                            }
                                            StudioButton {
                                                objectName: "simpleApplyHeightButton"
                                                text: qsTr("OK")
                                                enabled: heightField.enabled && heightField.text.trim().length > 0
                                                tooltip: qsTr("Appliquer la hauteur")
                                                onClicked: simpleRoot.resizeSelection("height", heightField.text)
                                            }
                                        }
                                        StudioLabel { role: "body"; text: qsTr("Couleur"); visible: simpleRoot.canColour }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            visible: simpleRoot.canColour
                                            Rectangle {
                                                implicitWidth: 24
                                                implicitHeight: 24
                                                radius: Theme.radius
                                                border.color: Theme.border
                                                color: simpleRoot.canColour && simpleRoot.colourController.colour !== ""
                                                       ? simpleRoot.colourController.colour : Theme.raised
                                            }
                                            StudioButton {
                                                objectName: "simpleColourButton"
                                                Layout.fillWidth: true
                                                text: qsTr("Changer la couleur…")
                                                onClicked: {
                                                    if (simpleRoot.colourController.colour !== "")
                                                        colourDialog.selectedColor = simpleRoot.colourController.colour
                                                    colourDialog.openedRevision = simpleRoot.colourController.revision
                                                    colourDialog.open()
                                                }
                                            }
                                        }
                                        StudioLabel { role: "body"; text: qsTr("Transformer") }
                                        StudioButton {
                                            objectName: "simpleRotateButton"
                                            Layout.fillWidth: true
                                            text: qsTr("Tourner de 90°")
                                            onClicked: simpleRoot.runEdit("rotate")
                                        }
                                        StudioButton {
                                            objectName: "simpleDuplicateButton"
                                            Layout.fillWidth: true
                                            text: qsTr("Dupliquer")
                                            onClicked: simpleRoot.runEdit("duplicate")
                                        }
                                        StudioButton {
                                            objectName: "simpleDeleteButton"
                                            Layout.fillWidth: true
                                            text: qsTr("Supprimer la sélection")
                                            tooltip: qsTr("Annulable avec Ctrl+Z")
                                            onClicked: simpleRoot.runEdit("delete")
                                        }
                                    }
                                    StudioLabel {
                                        Layout.fillWidth: true
                                        visible: simpleRoot.editError.length > 0
                                        tone: "error"
                                        text: simpleRoot.editError
                                    }
                                }
                            }
                        }
                    }
                    StudioLabel {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: simpleRoot.hasImage && !simpleRoot.hasEmbroidery
                              ? qsTr("Image chargée. La numérisation automatique sera ajoutée dans un prochain lot. Le mode Expert reste disponible.")
                              : ""
                        visible: text.length > 0
                    }
                }
            }
        }

        // Barre d'état : simple ligne de texte posée sur le plan de travail, sans bandeau.
        Item {
            objectName: "studioStatusBar"
            Layout.fillWidth: true
            Layout.preferredHeight: 26
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                spacing: 12
                // Bascule Simple / Expert dans la barre d'état : une rangée à part mangeait la
                // hauteur des panneaux (fenêtre 1000×640), l'en-tête comprimait les quatre onglets.
                Row {
                    spacing: 2
                    StudioButton {
                        objectName: "modeSimpleButton"
                        implicitHeight: 22
                        textSize: Theme.smallSize
                        quiet: true
                        text: qsTr("Simple")
                        active: window.simpleMode
                        enabled: !studio.busy && !textCanvasEditor.visible
                        tooltip: window.simpleMode ? qsTr("Aperçu simplifié, en développement")
                                                   : qsTr("Espace de travail simplifié, en développement")
                        onClicked: window.chooseExperienceMode(true)
                    }
                    StudioButton {
                        objectName: "modeExpertButton"
                        implicitHeight: 22
                        textSize: Theme.smallSize
                        quiet: true
                        text: qsTr("Expert")
                        active: !window.simpleMode
                        enabled: !studio.busy && !textCanvasEditor.visible
                        tooltip: qsTr("Retrouver les outils avancés")
                        onClicked: window.chooseExperienceMode(false)
                    }
                }
                Text {
                    Layout.fillWidth: true
                    text: studio.busy ? qsTr("Opération en cours…  ·  ") + studio.status
                                      : window.workspaceNotice.length > 0 ? window.workspaceNotice : studio.status
                    elide: Text.ElideRight
                    color: Theme.muted
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.smallSize
                    Accessible.role: Accessible.StaticText
                    Accessible.name: text
                }
                Rectangle {
                    objectName: "studioReducedMotionBusy"
                    visible: studio.busy && Theme.reducedMotion
                    implicitWidth: 10
                    implicitHeight: 10
                    radius: Theme.radius
                    color: Theme.info
                    Accessible.role: Accessible.StaticText
                    Accessible.name: qsTr("Opération en cours")
                }
                Controls.BusyIndicator {
                    objectName: "studioBusyIndicator"
                    visible: studio.busy
                    running: visible && !Theme.reducedMotion
                    implicitWidth: 18
                    implicitHeight: 18
                    Accessible.name: qsTr("Opération en cours")
                }
                // Parcours en quatre étapes : un bouton libellé vers l'espace suivant (le chevron de
                // l'en-tête ouvre l'historique, pas l'étape suivante).
                StudioButton {
                    objectName: "nextStepButton"
                    readonly property int nextIndex: workspaceCtl.currentIndex + 1
                    visible: !window.simpleMode && nextIndex < workspaceCtl.spaces.length
                    quiet: true
                    implicitHeight: 22
                    text: visible ? qsTr("Étape suivante : %1  ›").arg(workspaceCtl.spaces[nextIndex].label) : ""
                    tooltip: qsTr("Passer à l'espace suivant du parcours (Ctrl+1 à Ctrl+4 pour choisir)")
                    onClicked: workspaceCtl.setCurrent(workspaceCtl.spaces[nextIndex].id)
                }
                // Dernière étape : la suite du parcours, c'est l'export. « Exporter pour la machine »
                // aboutit chaque broderie mais n'était qu'au fond du menu Fichier (note d'usage 4/5,
                // qa/tool-usage-inventory.csv, docs/desktop-v2/40-check-up-v1.md).
                StudioButton {
                    objectName: "exportStepButton"
                    // Rien à exporter sans objet brodé (écran vide, projet sans points).
                    visible: !window.simpleMode && workspaceCtl.spaces.length > 0
                             && workspaceCtl.currentIndex === workspaceCtl.spaces.length - 1
                             && studio.objects.length > 0
                    quiet: true
                    implicitHeight: 22
                    text: qsTr("Exporter pour la machine…  ›")
                    tooltip: qsTr("Choisir le format de la brodeuse et enregistrer le fichier de points (Ctrl+E)")
                    enabled: !studio.busy && typeof files !== "undefined" && files !== null
                    onClicked: filePanel.openExportDialog()
                }
                Text {
                    objectName: "realisticModeStatus"
                    visible: !window.simpleMode && typeof view !== "undefined" && view.realistic
                    text: typeof view !== "undefined" ? view.realisticMode : ""
                    color: Theme.accent
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.smallSize
                    // Le moteur de rendu (diagnostic) reste lisible au survol, hors de la barre.
                    HoverHandler { id: renderModeHover }
                    StudioToolTip {
                        objectName: "renderBackendLabel"
                        text: canvas ? qsTr("Moteur de rendu : %1").arg(canvas.backendName) : ""
                        visible: renderModeHover.hovered && text.length > 0
                    }
                }
            }
        }
    }
    StudioStartupBrand {
        anchors.fill: parent
        z: 90
        opening: window.startupOpening
    }

    // Non-modal feedback: does not capture mouse events or keyboard input.
    Rectangle {
        id: feedbackToast
        objectName: "studioFeedbackToast"
        z: 100
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        // Every space's right-side inspector can reach up to Theme.inspectorWidth (VectorSpace
        // goes further, 320px) ; anchoring at the window's edge put this toast on top of its
        // placeholder text whenever nothing is selected (QA-STUDIO-001 POP-015, reproduction on
        // PointsSpace with an up-to-date stage: "<espace> : résultat à jour"). Clear the widest
        // known panel instead of the window edge.
        anchors.rightMargin: Theme.inspectorWidth + 46
        // The FilePanel already owns a centred task toast; never overlap it.
        anchors.bottomMargin: filePanel.notificationVisible ? filePanel.notificationClearance : 48
        visible: window.feedbackText.length > 0 && !textCanvasEditor.visible
        enabled: false
        implicitWidth: Math.min(440, Math.max(160, feedbackLabel.implicitWidth + 28))
        implicitHeight: feedbackLabel.implicitHeight + 20
        radius: Theme.radius
        color: Theme.panel
        border.width: 1
        border.color: window.feedbackTone === "error" ? Theme.error
                      : window.feedbackTone === "success" ? Theme.success : Theme.info
        Accessible.role: Accessible.AlertMessage
        Accessible.name: window.feedbackText
        Text {
            id: feedbackLabel
            anchors.centerIn: parent
            width: Math.min(408, implicitWidth)
            text: window.feedbackText
            color: Theme.foreground
            font.family: Theme.fontFamily
            font.pixelSize: Theme.smallSize
            wrapMode: Text.WordWrap
        }
    }

}
