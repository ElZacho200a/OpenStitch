// SPDX-License-Identifier: Apache-2.0
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import OpenStitch.Studio 1.0
import "../.."

// Mode Simple (UX-NOVICE-01) : un parcours guidé image -> broderie -> export sur le MÊME document
// que le mode Expert. Un canevas, un panneau qui change selon l'étape :
//   rien d'ouvert            SimpleStartCard       choisir une image, un texte ou un fichier
//   vue Image                SimpleCreatePanel     taille, détail
//   étape des couleurs       SimpleColourPanel     rôle de chaque couleur, « Créer la broderie »
//   vue Broderie             SimpleDesignPanel     résumé, cadre, couleurs, texte
//   zones sélectionnées      SimpleSelectionPanel  couleur, points, forme, taille, copie
//   découpe en cours         SimpleCutPanel        une consigne et « Annuler »
// Aucune logique de broderie ici : tout passe par les contrôleurs de l'Expert.
Item {
    id: root
    objectName: "simpleSpace"
    required property var host
    required property var fileDialogs

    readonly property var canvas: simpleCanvas
    readonly property var sourceController: typeof imageSpace !== "undefined" ? imageSpace : null
    readonly property var images: typeof imageTools !== "undefined" ? imageTools : null
    readonly property var maker: typeof regionTools !== "undefined" ? regionTools : null
    readonly property var plan: typeof colourPlan !== "undefined" ? colourPlan : null
    readonly property var viewer: typeof view !== "undefined" ? view : null
    readonly property var threadController: typeof threads !== "undefined" ? threads : null
    readonly property var colourController: typeof inspector !== "undefined" ? inspector : null
    readonly property var shapeController: typeof vectors !== "undefined" ? vectors : null
    readonly property var fileController: typeof files !== "undefined" ? files : null
    readonly property bool canWrite: typeof actions !== "undefined" && actions !== null
    readonly property bool canDraw: typeof tools !== "undefined" && tools !== null

    readonly property bool hasImage: sourceController !== null && sourceController.hasImage
    // Fichier machine (DST, PES…) : des points sans objets. On le regarde, le lit et l'exporte ; le
    // moteur ne coudrait rien de ce qu'on y ajouterait, donc aucune retouche n'est proposée.
    readonly property bool machineFile: studio.machineDesign === true
    readonly property bool hasEmbroidery: studio.objects.length > 0 || machineFile
    readonly property bool savedProject: studio.title.length > 0 && studio.hasPath()
    property string requestedView: ""
    readonly property bool showSource: hasImage && (!hasEmbroidery || requestedView === "source")
    readonly property bool empty: !hasImage && !hasEmbroidery
    readonly property bool simulating: viewer !== null && viewer.simActive

    // --- Cadre ---------------------------------------------------------------------------------
    readonly property var hoop: {
        studio.commandCount // relu à chaque modification du document
        studio.title
        return fileController ? fileController.currentHoop() : ({})
    }
    readonly property string hoopWarning: {
        studio.commandCount
        studio.title
        return fileController ? fileController.designHoopWarning() : ""
    }
    function openHoop(item) { hoopPopover.openAt(item, 0, item.height + 6) }

    // --- Sélection -----------------------------------------------------------------------------
    readonly property var box: editor.selectionBox
    readonly property string selectedText: {
        studio.primarySelectionId // relu à chaque changement de sélection
        editor.selectedEmbroideryCount
        return canWrite && editor.selectedEmbroideryCount > 0 ? actions.selectedTextVector() : ""
    }
    // Les sélections de formes venues du mode Expert sont conservées, mais non modifiables ici.
    readonly property bool selectionActive: hasEmbroidery && !showSource && !simulating
                                            && editor.selectedEmbroideryCount > 0
                                            && (editor.selectedEmbroideryCount === editor.selectedCount
                                                || selectedText.length > 0)
    // Séparé de `selectionActive` : le panneau reste en place pendant le recalcul des points.
    readonly property bool canEdit: selectionActive && !studio.busy && !working
    readonly property bool canSelect: hasEmbroidery && !machineFile && !showSource && !simulating && !working
    readonly property bool hasColour: selectionActive && colourController !== null && colourController.count > 0
    readonly property bool canColour: canEdit && hasColour
    property string editError: ""

    function resizeSelection(axis, text) {
        if (!canEdit)
            return false
        const value = Number(String(text).trim().replace(",", "."))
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
        if (Math.abs(factor - 1) >= 0.0001) {
            if (!editor.scale(factor, box.cx, box.cy)) {
                editError = editor.message
                return false
            }
            host.showFeedback(qsTr("Taille modifiée"), "success")
        }
        editError = ""
        return true
    }
    function applyColour(hex) {
        if (!canColour)
            return false
        const error = colourController.setColour(hex)
        editError = error
        if (error === "")
            host.showFeedback(qsTr("Couleur modifiée"), "success")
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
            host.showFeedback(kind === "rotate" ? qsTr("Sélection tournée")
                              : kind === "duplicate" ? qsTr("Sélection dupliquée")
                              : qsTr("Sélection supprimée. Ctrl+Z pour la retrouver."), "success")
    }

    // --- Points et forme -----------------------------------------------------------------------
    // Une lettre appartient à son texte, qui la reconstruit à chaque modification : ses points et
    // sa forme se changent en modifiant le texte.
    readonly property bool hasLetters: {
        studio.primarySelectionId
        editor.selectedEmbroideryCount
        return canWrite && editor.selectedEmbroideryCount > 0 && actions.selectionHasLetters()
    }
    readonly property bool canReshape: selectionActive && !hasLetters && canDraw && shapeController !== null
    // Les types courants, avec des mots simples. Le moteur dit lesquels conviennent (une ligne
    // ouverte n'a pas d'intérieur à remplir). Les types à centre réglable restent en Expert.
    readonly property var stitchChoices: {
        if (!hasColour || hasLetters)
            return []
        const known = [
            { id: "tatami", label: qsTr("Remplissage"), hint: qsTr("Couvre toute la zone, mat et solide") },
            { id: "auto_satin", label: qsTr("Satin"), hint: qsTr("Brillant et en relief, pour les formes étroites") },
            { id: "running", label: qsTr("Contour"), hint: qsTr("Un simple trait autour de la zone") },
            { id: "crosshatch_fill", label: qsTr("Croisé"), hint: qsTr("Des lignes croisées, léger et souple") },
            { id: "cross_stitch", label: qsTr("Point de croix"), hint: qsTr("De petites croix, comme à la main") },
            { id: "motif_fill", label: qsTr("Motif"), hint: qsTr("Un petit dessin répété dans la zone") }
        ]
        const types = colourController.types, typeId = colourController.typeId
        return known.filter(choice => types.some(type => type.id === choice.id)).map(choice =>
            ({ id: choice.id, label: choice.label, hint: choice.hint,
               current: types.some(type => type.id === choice.id && type.current)
                        || (choice.id === "auto_satin" && typeId === "satin") }))
    }
    function changeStitches(choice) {
        if (!canEdit || choice.current)
            return
        const satin = choice.id === "auto_satin", several = editor.selectedEmbroideryCount > 1
        const error = colourController.setStitchType(choice.id)
        editError = error === "" ? ""
                  : satin ? qsTr("Le satin ne convient pas à cette forme. Essayez Remplissage ou Croisé.")
                  : error
        if (error === "") // plusieurs zones en satin : le contrôleur dit lesquelles sont restées
            host.showFeedback(satin && several ? colourController.message
                                               : qsTr("Points changés : %1").arg(choice.label), "success")
    }
    function mergeSelection() {
        if (!canEdit || !canReshape || editor.selectedEmbroideryCount < 2)
            return
        const ok = shapeController.mergeObjects()
        editError = ok ? "" : shapeController.message
        if (ok)
            host.showFeedback(qsTr("Zones fusionnées. Ctrl+Z pour les séparer."), "success")
    }
    // Couteau de l'Expert, en ligne droite, rendu dès qu'une coupe a réussi.
    property bool cutting: false
    property int cutFrom: 0
    property bool expertKnifeFree: false
    function startCut() {
        if (!canEdit || !canReshape || cutting)
            return
        editError = ""
        simpleCanvas.panMode = false
        expertKnifeFree = tools.knifeFree
        tools.knifeFree = false
        cutFrom = studio.commandCount
        cutting = true
        tools.activeTool = "knife"
        simpleCanvas.forceActiveFocus()
    }
    function stopCut() {
        if (!cutting)
            return
        cutting = false
        editError = ""
        tools.cancel()
        tools.activeTool = "select"
        tools.knifeFree = expertKnifeFree
    }
    function finishCut() {
        // Le document a changé pendant la découpe : coupe réussie, ou annulation au clavier.
        if (!cutting || studio.commandCount === cutFrom)
            return
        const done = studio.commandCount > cutFrom
        stopCut()
        if (done)
            host.showFeedback(qsTr("Zone découpée. Cliquez sur un morceau pour le modifier."), "success")
    }
    // Différé : la coupe est enregistrée au milieu du geste du canevas.
    readonly property int commands: studio.commandCount
    onCommandsChanged: if (cutting) Qt.callLater(root.finishCut)
    onSelectionActiveChanged: if (!selectionActive) stopCut()
    Connections {
        target: root.cutting ? tools : null
        function onMessageChanged() {
            if (studio.commandCount === root.cutFrom)
                root.editError = qsTr("Cette ligne ne sépare pas la zone. Partez de l'extérieur et ressortez de l'autre côté.")
        }
    }

    // Motif trop grand : tout réduire et centrer dans la zone utile du cadre, en UNE étape. Une
    // homothétie de centre P envoie le centre c du motif sur P + f(c - P) ; on choisit P pour
    // arriver au centre du cadre (0, 0).
    function shrinkToHoop() {
        if (!canSelect || studio.busy)
            return
        editor.selectAll()
        const usableWidth = hoop.widthMm - 2 * (hoop.marginMm || 0), usableHeight = hoop.heightMm - 2 * (hoop.marginMm || 0)
        const factor = Math.min(usableWidth / box.width, usableHeight / box.height) * 0.98
        const ok = Number.isFinite(factor) && factor > 0 && factor < 1
                   && editor.scale(factor, -factor * box.cx / (1 - factor), -factor * box.cy / (1 - factor))
        studio.clearSelection()
        if (ok) {
            host.showFeedback(qsTr("Motif réduit à la taille du cadre"), "success")
            fitAfterRebuild = true
        } else {
            host.showFeedback(editor.message || qsTr("Ce motif ne peut pas être réduit automatiquement"), "error")
        }
    }
    // Les points sont recalculés en tâche de fond : cadrer une fois la nouvelle scène publiée.
    property bool fitAfterRebuild: false
    function selectAll() {
        editor.selectAll()
        simpleCanvas.panMode = false
    }

    // --- Couleurs ------------------------------------------------------------------------------
    // `thread` : rang du fil à remplacer partout ; -1 : couleur de la sélection.
    function pickPlanColour(rank, colour) {
        colourDialog.planRank = rank
        colourDialog.selectedColor = colour
        colourDialog.open()
    }
    function pickThread(thread, colour) {
        colourDialog.planRank = -1
        colourDialog.thread = thread
        colourDialog.openedRevision = colourController ? colourController.revision : -1
        colourDialog.selectedColor = colour
        colourDialog.open()
    }
    function pickSelectionColour() {
        pickThread(-1, colourController.colour !== "" ? colourController.colour : Theme.accent)
    }
    ThreadColorDialog {
        id: colourDialog
        objectName: "simpleColourDialog"
        property int thread: -1
        property int openedRevision: -1
        property int planRank: -1 // couleur du plan à changer (étape des couleurs)
        title: planRank >= 0 ? qsTr("Fil de cette couleur")
               : thread >= 0 ? qsTr("Remplacer ce fil partout") : qsTr("Couleur de la sélection")
        onAccepted: {
            if (planRank >= 0) {
                root.plan.setColour(planRank, selectedColor.toString())
                return
            }
            if (thread < 0) {
                // La sélection a changé derrière la boîte : ne rien recolorer par erreur.
                if (root.canColour && openedRevision === root.colourController.revision)
                    root.applyColour(selectedColor.toString())
            } else if (root.threadController.recolorThread(thread, selectedColor.toString())) {
                root.host.showFeedback(qsTr("Fil remplacé partout"), "success")
            } else {
                root.host.showFeedback(root.threadController.message, "error")
            }
        }
    }

    // --- Texte ---------------------------------------------------------------------------------
    readonly property bool writing: host.textEditing
    function addText() {
        if (viewer && viewer.simActive)
            viewer.stopSimulation()
        requestedView = "embroidery"
        studio.clearSelection()
        // Texte en bas du cadre, sous un motif centré ; au milieu si rien n'est encore brodé.
        fit()
        host.addCenteredText(0, hasEmbroidery ? -(hoop.heightMm || 100) * 0.38 : 0)
    }

    // --- Formes --------------------------------------------------------------------------------
    // Au centre du cadre, sélectionnée : il reste à la déplacer, la colorer ou la redimensionner.
    function addShape(kind) {
        if (!canDraw || studio.busy || working)
            return
        if (viewer && viewer.simActive)
            viewer.stopSimulation()
        const first = !hasEmbroidery
        requestedView = "embroidery"
        const size = Math.min(hoop.widthMm || 100, hoop.heightMm || 100) * (first ? 0.5 : 0.25)
        if (!tools.addPresetShape(kind, 0, 0, size)) {
            host.showFeedback(tools.message, "error")
            return
        }
        simpleCanvas.panMode = false
        fitAfterRebuild = first
        host.showFeedback(first ? qsTr("Forme ajoutée") : qsTr("Forme ajoutée au centre : glissez-la à sa place"), "success")
    }

    // --- Création depuis l'image ---------------------------------------------------------------
    readonly property var detailLevels: {
        const names = { simple: [qsTr("Simple"), qsTr("grandes zones")],
                        standard: [qsTr("Équilibré"), qsTr("le plus courant")],
                        fine: [qsTr("Détaillé"), qsTr("plus long à coudre")] }
        return (plan ? plan.levels : []).map(level =>
            ({ id: level.id, label: names[level.id][0],
               hint: qsTr("Jusqu'à %1 couleurs, %2").arg(level.colours).arg(names[level.id][1]) }))
    }
    property string detailLevel: "standard"
    readonly property bool working: (maker !== null && maker.busy) || (plan !== null && plan.busy)
    readonly property bool canCreate: maker !== null && plan !== null && images !== null && hasImage && !working
                                      && !images.busy && !studio.busy
    property bool confirmCreate: false
    property bool createdHere: false
    property string createError: ""
    // Une image en calques est cousue calque par calque, sans étape des couleurs.
    readonly property bool layered: images !== null && images.imageLayers.length > 1
    property bool colourStep: false
    readonly property bool showColours: showSource && colourStep && plan !== null && (plan.ready || plan.busy)
    property bool createWhenReady: false

    function chooseColours(count) {
        if (!canCreate || layered)
            return
        createError = ""
        confirmCreate = false
        colourStep = true
        plan.prepare(detailLevel, count || 0)
    }
    // Deux de plus ou de moins que ce qu'on voit : un pas d'une couleur se remarque à peine.
    function nextColourCount(direction) {
        return Math.max(2, Math.min(24, plan.sewnCount + 2 * direction))
    }

    function requestCreate() {
        createError = ""
        if (machineFile) // le moteur ne coudrait que le fichier machine, pas l'image
            createError = qsTr("Ce document contient déjà une broderie machine. Ouvrez l'image dans un nouveau projet pour la broder.")
        else if (hasEmbroidery)
            confirmCreate = true
        else
            create()
    }
    function keepEmbroidery() {
        confirmCreate = false
        requestedView = "embroidery"
    }
    function create() {
        const level = detailLevels.find(entry => entry.id === detailLevel)
        if (!canCreate || !level)
            return
        confirmCreate = false
        createError = ""
        createdHere = true
        // Déjà confirmé ci-dessus.
        if (layered) {
            maker.regenerateAllLayers(true, plan.automaticSettings(level.id))
        } else if (colourStep ? plan.ready : plan.prepare(level.id)) {
            maker.regenerate(true, true, plan.settings())
        } else {
            createWhenReady = true // les couleurs d'abord, avec les rôles proposés
            return
        }
        if (!maker.busy) // refus immédiat : l'image de travail est introuvable
            finishCreate(-1)
    }
    function cancelCreate() {
        const creating = createdHere
        createdHere = false
        createWhenReady = false
        if (plan.busy) {
            plan.cancel()
            colourStep = false
        }
        maker.cancelTask()
        if (creating)
            host.showFeedback(qsTr("Création annulée"), "info")
    }
    function finishCreate(count) {
        if (!createdHere)
            return
        createdHere = false
        if (count < 0) {
            createError = maker.message
        } else if (count === 0) {
            createError = qsTr("Aucune zone à broder n'a été trouvée dans cette image. Essayez un autre niveau de détail ou une image plus contrastée.")
        } else {
            requestedView = "embroidery"
            fitAfterRebuild = true
            host.showFeedback(count === 1 ? qsTr("Broderie créée : 1 zone")
                                          : qsTr("Broderie créée : %1 zones").arg(count), "success")
            Qt.callLater(root.fit)
        }
    }
    Connections {
        target: root.maker
        function onRegenerated(before, after) { root.finishCreate(after) }
        function onMessageChanged() { if (root.maker.messageIsError && !root.maker.busy) root.finishCreate(-1) }
    }

    Connections {
        target: root.plan
        function onPrepared() {
            Qt.callLater(root.fit) // les marges vides ont pu être retirées
            if (root.createWhenReady) {
                root.createWhenReady = false
                root.create()
            }
        }
        function onFailed() {
            root.colourStep = false
            root.createWhenReady = false
            root.createdHere = false
            root.createError = root.plan.error
        }
        function onChanged() {
            if (root.colourStep && !root.plan.ready && !root.plan.busy)
                root.colourStep = false // autre image, autre taille : le plan ne vaut plus
        }
    }

    // --- Vue -----------------------------------------------------------------------------------
    function attachSource() {
        if (sourceController)
            sourceController.attachCanvas(simpleCanvas)
        simpleCanvas.panMode = showSource || machineFile
    }
    onMachineFileChanged: simpleCanvas.panMode = showSource || machineFile
    // La vue (aspect réel, lecture) n'est branchée que sur la broderie : l'image reste nue.
    function attachView() {
        if (viewer === null)
            return
        viewer.plainDisplay = true
        viewer.attachCanvas(showSource ? null : simpleCanvas)
    }
    function startPlayback() {
        if (viewer === null || !hasEmbroidery)
            return
        requestedView = "embroidery"
        studio.clearSelection()
        viewer.startSimulation()
        // Toute la couture en une trentaine de secondes, quelle que soit la taille du motif.
        // `playSpeed` reste au mode Simple : la vitesse choisie en Expert est rendue à la fin.
        if (expertSpeed <= 0)
            expertSpeed = viewer.simSpeed
        viewer.simSpeed = playSpeeds.find(speed => viewer.simTotal / (speed * viewer.machineSpm / 60) <= 40)
                          || playSpeeds[playSpeeds.length - 1]
        viewer.play()
    }
    readonly property var playSpeeds: [4, 16, 64, 256]
    property real expertSpeed: 0
    function restoreExpertSpeed() {
        if (expertSpeed <= 0 || viewer === null)
            return
        const speed = expertSpeed
        expertSpeed = 0
        viewer.simSpeed = speed
    }
    onSimulatingChanged: {
        // Différé : changer la vitesse ici relancerait la liaison `simulating` en cours.
        if (!simulating)
            Qt.callLater(root.restoreExpertSpeed)
        Qt.callLater(root.fit) // le lecteur prend une bande sous le canevas
    }
    Component.onDestruction: {
        restoreExpertSpeed()
        stopCut()
    }
    // Échap : ferme d'abord la confirmation ou la lecture en cours.
    function cancelTool() {
        if (confirmCreate) {
            confirmCreate = false
            return true
        }
        if (showColours && !working) {
            colourStep = false
            return true
        }
        if (cutting) {
            stopCut()
            return true
        }
        if (simulating) {
            viewer.stopSimulation()
            return true
        }
        return false
    }
    function fit() {
        if (showSource && sourceController) {
            // Image et cadre entiers : on voit d'un coup d'œil si l'image tient dedans.
            const halfWidth = Math.max((hoop.widthMm || 0) / 2 + 9, sourceController.imageWidthMm / 2)
            const halfHeight = Math.max((hoop.heightMm || 0) / 2 + 9, sourceController.imageHeightMm / 2)
            simpleCanvas.zoomToSceneRect(-halfWidth, -halfHeight, halfWidth, halfHeight)
        } else if (hasEmbroidery) {
            simpleCanvas.fitDesign()
            // Un peu de recul : le contour du cadre dépasse de sa zone utile.
            simpleCanvas.zoomAt(0.93, simpleCanvas.width / 2, simpleCanvas.height / 2)
        } else {
            // Document vide : aucune scène à cadrer, on montre le cadre à broder.
            const halfWidth = (hoop.widthMm || 100) / 2 + 10, halfHeight = (hoop.heightMm || 100) / 2 + 10
            simpleCanvas.zoomToSceneRect(-halfWidth, -halfHeight, halfWidth, halfHeight)
        }
    }
    onShowSourceChanged: {
        simpleCanvas.cancelGesture()
        // GpuCanvas sélectionne aussi via la scène en l'absence de couche de points : la vue Image
        // reste une navigation, sans toucher à la sélection.
        simpleCanvas.panMode = showSource || machineFile
        if (showSource && viewer && viewer.simActive)
            viewer.stopSimulation()
        attachView()
        confirmCreate = false
        if (colourDialog.visible)
            colourDialog.close()
    }
    onHasEmbroideryChanged: confirmCreate = false
    Connections {
        target: studio
        function onSceneChanged() {
            if (root.fitAfterRebuild) {
                root.fitAfterRebuild = false
                Qt.callLater(root.fit)
            }
        }
        function onSelectionChanged() {
            root.editError = ""
            if (colourDialog.visible)
                colourDialog.close()
        }
        function onDocumentReplaced() {
            root.stopCut()
            root.requestedView = ""
            root.editError = ""
            root.createError = ""
            root.confirmCreate = false
            root.createdHere = false
            root.createWhenReady = false
            root.colourStep = false
            if (colourDialog.visible)
                colourDialog.close()
            Qt.callLater(root.fit)
        }
    }
    HoopPopover {
        id: hoopPopover
        parent: root
        ctl: root.fileController
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.gap
        spacing: Theme.gap
        RowLayout {
            Layout.fillWidth: true
            visible: !root.empty
            spacing: 6
            StudioButton {
                objectName: "simpleSourceButton"
                text: qsTr("Image")
                iconName: "image"
                visible: root.hasImage
                active: root.showSource
                tooltip: qsTr("Voir l'image de départ et créer la broderie")
                onClicked: root.requestedView = "source"
            }
            StudioButton {
                objectName: "simpleEmbroideryButton"
                text: qsTr("Broderie")
                iconName: "stitches"
                visible: root.hasImage || root.hasEmbroidery
                enabled: root.hasEmbroidery
                disabledReason: qsTr("Créez d'abord la broderie depuis l'image")
                active: root.hasEmbroidery && !root.showSource
                onClicked: root.requestedView = "embroidery"
            }
            Rectangle {
                visible: realisticButton.visible
                implicitWidth: 1
                implicitHeight: 20
                color: Theme.border
                Layout.leftMargin: 4
                Layout.rightMargin: 4
            }
            StudioButton {
                id: realisticButton
                objectName: "simpleRealisticButton"
                text: qsTr("Aspect réel")
                iconName: "realistic"
                visible: root.viewer !== null && root.hasEmbroidery && !root.showSource
                active: root.viewer !== null && root.viewer.realistic
                tooltip: qsTr("Afficher les fils avec leur relief, comme sur le tissu")
                onClicked: root.viewer.realistic = !root.viewer.realistic
            }
            StudioButton {
                objectName: "simplePlayButton"
                text: qsTr("Voir la couture")
                iconName: "play"
                visible: root.viewer !== null && root.hasEmbroidery && !root.showSource
                enabled: root.viewer !== null && root.viewer.simReady && !studio.busy
                active: root.simulating
                tooltip: qsTr("Regarder la machine coudre, point par point")
                disabledReason: qsTr("Les points sont en cours de calcul")
                onClicked: {
                    if (root.simulating)
                        root.viewer.stopSimulation()
                    else
                        root.startPlayback()
                }
            }
            Item { Layout.fillWidth: true }
            StudioButton {
                objectName: "simpleSelectButton"
                iconName: "select"
                quiet: true
                visible: !root.showSource && !root.machineFile
                active: !simpleCanvas.panMode
                enabled: root.hasEmbroidery && !root.simulating
                tooltip: qsTr("Sélectionner une zone")
                onClicked: {
                    simpleCanvas.panMode = false
                    simpleCanvas.forceActiveFocus()
                }
            }
            StudioButton {
                objectName: "simplePanButton"
                iconName: "pan"
                quiet: true
                visible: !root.showSource && !root.machineFile
                active: simpleCanvas.panMode
                tooltip: qsTr("Déplacer la vue (molette : zoom)")
                onClicked: {
                    simpleCanvas.panMode = true
                    simpleCanvas.forceActiveFocus()
                }
            }
            StudioButton {
                objectName: "simpleFitButton"
                iconName: "fit"
                quiet: true
                tooltip: qsTr("Tout voir")
                shortcutLabel: "F"
                onClicked: root.fit()
            }
            StudioButton {
                objectName: "simpleExportButton"
                Layout.leftMargin: 4
                text: qsTr("Exporter pour la machine…")
                // Une seule action pleine à l'écran : dans la vue Image, c'est « Créer ».
                emphasized: root.hasEmbroidery && !root.showSource
                enabled: root.hasEmbroidery && !studio.busy && !root.working && root.fileController !== null
                tooltip: qsTr("Enregistrer le fichier à donner à la brodeuse")
                disabledReason: qsTr("Rien à exporter : créez d'abord la broderie")
                onClicked: root.fileDialogs.openExportDialog()
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: Theme.gap
            ColumnLayout {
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
                    // Même éditeur que le mode Expert, sans outils de nœuds ni numérisation à la main.
                    editor: root.showSource || root.simulating || studio.busy || root.working ? null : root.host.editController
                    // Le couteau seulement : jamais les nœuds de contour de l'Expert.
                    tools: root.cutting ? root.host.toolController : null
                    layers: ({ sourceImage: root.showSource && !planPreview.visible,
                               regions: false, vectors: false,
                               stitches: !root.showSource,
                               // Le cadre à poignées montre déjà une zone seule ; un rectangle par
                               // lettre, ou des dizaines superposés, cacheraient la broderie.
                               selectionOverlays: !root.showSource && root.selectedText.length === 0
                                                  && root.host.editController.selectedEmbroideryCount > 1
                                                  && root.host.editController.selectedEmbroideryCount <= 40 })
                    visible: !root.empty || root.writing
                    focus: true
                }
                // L'image réduite aux fils choisis, à l'échelle de la caméra ; le tissu reste nu.
                Image {
                    id: planPreview
                    objectName: "simplePlanPreview"
                    property int cameraTick: 0
                    readonly property var cam: { cameraTick; return simpleCanvas.viewState() }
                    readonly property real wMm: root.sourceController ? root.sourceController.imageWidthMm : 0
                    readonly property real hMm: root.sourceController ? root.sourceController.imageHeightMm : 0
                    visible: root.showColours && root.plan.ready
                    enabled: false
                    cache: false
                    smooth: true
                    mipmap: true
                    fillMode: Image.Stretch
                    source: visible ? "image://prepare/colourplan?rev=" + root.plan.revision : ""
                    width: wMm * cam.zoom
                    height: hMm * cam.zoom
                    x: parent.width / 2 + (-wMm / 2 - cam.centerX) * cam.zoom
                    y: parent.height / 2 + (-hMm / 2 - cam.centerY) * cam.zoom
                    Connections {
                        target: simpleCanvas
                        function onViewChanged() { planPreview.cameraTick++ }
                    }
                }
                TransformHandles {
                    anchors.fill: parent
                    canvas: simpleCanvas
                    visible: root.selectionActive && !simpleCanvas.panMode && !root.cutting
                }
                ToolOverlay {
                    anchors.fill: parent
                    gpu: simpleCanvas
                    visible: root.cutting
                }
                Controls.ScrollView {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 32, 380)
                    height: Math.min(parent.height - 32, startCard.implicitHeight)
                    visible: root.empty && !root.writing
                    contentWidth: availableWidth
                    clip: true
                    Controls.ScrollBar.horizontal.policy: Controls.ScrollBar.AlwaysOff
                    SimpleStartCard {
                        id: startCard
                        width: parent.width
                        space: root
                    }
                }
            }
            Loader {
                Layout.fillWidth: true
                active: root.simulating
                visible: active
                sourceComponent: SimplePlayer { viewer: root.viewer; speeds: root.playSpeeds }
            }
            }
            StudioCard {
                objectName: "simpleInspector"
                visible: !root.empty
                Layout.preferredWidth: Theme.inspectorWidth
                Layout.minimumWidth: Theme.inspectorWidth
                Layout.maximumWidth: Theme.inspectorWidth
                Layout.fillHeight: true
                Controls.ScrollView {
                    id: scroll
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.bottom: createAction.visible ? createAction.top : parent.bottom
                    anchors.margins: Theme.panelPadding
                    anchors.rightMargin: 6
                    clip: true
                    contentWidth: availableWidth
                    Controls.ScrollBar.horizontal.policy: Controls.ScrollBar.AlwaysOff
                    Controls.ScrollBar.vertical: StudioScrollBar {
                        parent: scroll
                        x: scroll.width - width
                        height: scroll.height
                    }
                    Loader {
                        width: scroll.availableWidth - (Theme.panelPadding - 6)
                        sourceComponent: root.showColours ? colourPanel : root.showSource ? createPanel : root.cutting ? cutPanel : root.selectionActive ? selectionPanel : designPanel
                    }
                }
                SimpleCreateAction {
                    id: createAction
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: Theme.panelPadding
                    visible: root.showSource
                    space: root
                }
            }
        }
    }
    Component { id: createPanel; SimpleCreatePanel { space: root } }
    Component { id: colourPanel; SimpleColourPanel { space: root } }
    Component { id: designPanel; SimpleDesignPanel { space: root } }
    Component { id: cutPanel; SimpleCutPanel { space: root } }
    Component { id: selectionPanel; SimpleSelectionPanel { space: root } }
}
