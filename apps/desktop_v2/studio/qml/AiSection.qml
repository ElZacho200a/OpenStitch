// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtQuick.Layouts
import "."

// Segmentation IA : un backend déclaré propose des formes, chacune est ensuite découpée par couleur
// (CIELAB). Backend absent ou en échec : repli explicite sur la segmentation couleur classique.
ColumnLayout {
    id: section
    objectName: "aiSection"
    spacing: 8

    property string engineId: ""
    property string destination: "vectors"
    property int maxThreads: 12
    property bool refine: true
    property int maxColors: 8
    property int minRegionPx: 16
    // Le dessin vient d'entrer en objets : l'espace Segmentation ne montre que l'image, un bouton
    // mène au résultat.
    property bool drawingReady: false
    signal showDrawing()

    Connections {
        target: imageTools
        function onMessageChanged() { section.drawingReady = false }
        function onAiDrawingImported(objects) { section.drawingReady = true }
    }

    readonly property var engines: {
        const list = [
            { id: "", label: qsTr("Backend IA préféré (repli CIELAB)") },
            { id: "classical", label: qsTr("Segmentation couleur (CIELAB, sans IA)") }
        ]
        const found = imageTools.aiBackends
        for (let i = 0; i < found.length; ++i)
            list.push({ id: found[i].id, label: found[i].name + (found[i].available ? "" : " — " + found[i].state) })
        return list
    }

    SectionLabel { text: qsTr("SEGMENTATION IA") }

    Text { text: qsTr("Moteur"); color: Theme.foreground; font.pixelSize: Theme.bodySize; font.family: Theme.fontFamily }
    StudioComboBox {
        id: engineBox
        objectName: "aiEngineBox"
        Layout.fillWidth: true
        model: section.engines
        textRole: "label"
        function syncIndex() {
            for (let i = 0; i < section.engines.length; ++i)
                if (section.engines[i].id === section.engineId) { currentIndex = i; return }
            currentIndex = 0
        }
        onModelChanged: syncIndex()
        onActivated: (index) => section.engineId = section.engines[index].id
    }

    Text { text: qsTr("Résultat"); color: Theme.foreground; font.pixelSize: Theme.bodySize; font.family: Theme.fontFamily }
    StudioComboBox {
        id: destinationBox
        objectName: "aiDestinationBox"
        Layout.fillWidth: true
        textRole: "label"
        model: [
            { id: "vectors", label: qsTr("Vecteurs colorés") },
            { id: "regions", label: qsTr("Régions") }
        ]
        currentIndex: section.destination === "regions" ? 1 : 0
        onActivated: (index) => section.destination = model[index].id
    }
    Text {
        Layout.fillWidth: true
        visible: section.destination === "vectors"
        Layout.preferredWidth: 0
        text: qsTr("Dessin du modèle importé en objets (Unlimited-SVG). Les autres moteurs rendent des régions.")
        wrapMode: Text.WordWrap
        color: Theme.muted; font.pixelSize: Theme.smallSize; font.family: Theme.fontFamily
    }

    GridLayout {
        visible: section.destination === "vectors"
        columns: 2
        Layout.fillWidth: true
        columnSpacing: 8
        Text { text: qsTr("Fils au plus (0 : sans limite)"); color: Theme.foreground; font.pixelSize: Theme.bodySize; font.family: Theme.fontFamily; Layout.fillWidth: true; Layout.preferredWidth: 0; wrapMode: Text.WordWrap }
        StudioSpinBox { objectName: "aiMaxThreads"; from: 0; to: 64; value: section.maxThreads; editable: true
            onValueModified: section.maxThreads = value }
    }

    StudioCheckBox {
        objectName: "aiRefineCheck"
        enabled: section.destination === "regions"
        text: qsTr("Diviser chaque forme par couleur (CIELAB)")
        checked: section.refine
        onToggled: section.refine = checked
        palette.windowText: Theme.foreground
    }
    GridLayout {
        columns: 2
        Layout.fillWidth: true
        columnSpacing: 8
        Text { text: qsTr("Couleurs maximum par forme"); color: Theme.foreground; font.pixelSize: Theme.bodySize; font.family: Theme.fontFamily; Layout.fillWidth: true; wrapMode: Text.WordWrap }
        StudioSpinBox { objectName: "aiMaxColors"; from: 2; to: 64; value: section.maxColors; editable: true
            onValueModified: section.maxColors = value }
        Text { text: qsTr("Taille minimale (px)"); color: Theme.foreground; font.pixelSize: Theme.bodySize; font.family: Theme.fontFamily; Layout.fillWidth: true; wrapMode: Text.WordWrap }
        StudioSpinBox { objectName: "aiMinRegion"; from: 1; to: 100000; value: section.minRegionPx; editable: true
            onValueModified: section.minRegionPx = value }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        StudioButton {
            objectName: "aiRunButton"
            Layout.fillWidth: true
            emphasized: true
            text: !imageTools.aiBusy ? qsTr("Segmenter par IA")
                  : imageTools.busyLabel.length > 0 ? qsTr("%1…").arg(imageTools.busyLabel)
                  : qsTr("Analyse en cours…")
            enabled: imageTools.hasImage && !imageTools.busy && !imageTools.aiBusy
            disabledReason: !imageTools.hasImage ? qsTr("Ouvrez d'abord une image")
                                                 : qsTr("Un calcul est déjà en cours")
            onClicked: imageTools.applyAiSegmentation({
                engine: section.engineId,
                destination: section.destination,
                max_threads: section.maxThreads,
                refine: section.refine,
                max_colors: section.maxColors,
                min_region_px: section.minRegionPx
            })
        }
        StudioButton {
            objectName: "aiCancelButton"
            visible: imageTools.aiBusy
            text: qsTr("Annuler")
            onClicked: imageTools.cancelTask()
        }
    }

    Text {
        objectName: "aiHint"
        Layout.fillWidth: true
        Layout.preferredWidth: 0
        visible: imageTools.aiBusy && imageTools.aiHint.length > 0
        text: imageTools.aiHint
        wrapMode: Text.WordWrap
        color: Theme.muted
        font.pixelSize: Theme.smallSize; font.family: Theme.fontFamily
    }

    // Aperçu progressif (backend qui dessine, ex. Unlimited-SVG) : le dessin se construit du fond
    // vers le dessus ; une dérive se voit tôt et s'annule sans attendre la fin.
    Image {
        objectName: "aiPreviewImage"
        Layout.fillWidth: true
        Layout.preferredHeight: visible ? 180 : 0
        visible: imageTools.aiBusy && imageTools.aiPreview.toString().length > 0
        source: imageTools.aiPreview
        fillMode: Image.PreserveAspectFit
        sourceSize.height: 360
        cache: false
        asynchronous: true
        Accessible.role: Accessible.Graphic
        Accessible.name: qsTr("Aperçu du dessin en cours")
    }

    // Résultat de l'analyse, repli explicite compris (raison du repli sur CIELAB) : visible ici,
    // pas seulement dans l'onglet Segmentation.
    Text {
        objectName: "aiMessage"
        Layout.fillWidth: true
        visible: imageTools.message.length > 0
        text: imageTools.message
        wrapMode: Text.WordWrap
        color: imageTools.messageIsError ? Theme.error : Theme.success
        font.pixelSize: Theme.smallSize; font.family: Theme.fontFamily
    }

    StudioButton {
        objectName: "aiShowDrawing"
        Layout.fillWidth: true
        visible: section.drawingReady && !imageTools.aiBusy
        text: qsTr("Voir la broderie")
        onClicked: section.showDrawing()
    }

    SectionLabel { text: qsTr("BACKENDS IA") }
    Text {
        objectName: "aiSummary"
        Layout.fillWidth: true
        text: imageTools.aiSummary.length > 0 ? imageTools.aiSummary
              : qsTr("État inconnu : sondez les backends. La segmentation classique par couleurs reste disponible.")
        wrapMode: Text.WordWrap
        color: Theme.muted; font.pixelSize: Theme.smallSize; font.family: Theme.fontFamily
    }
    Repeater {
        model: imageTools.aiBackends
        delegate: Rectangle {
            required property var modelData
            Layout.fillWidth: true
            implicitHeight: col.implicitHeight + 12
            color: Theme.surface
            border.color: modelData.available ? Theme.success : Theme.border
            Column {
                id: col
                anchors.fill: parent
                anchors.margins: 6
                Text { text: modelData.name + " — " + modelData.state; color: Theme.foreground
                    font.pixelSize: Theme.bodySize; font.family: Theme.fontFamily }
                Text { width: parent.width; text: modelData.diagnostics; wrapMode: Text.WordWrap
                    color: Theme.muted; font.pixelSize: Theme.smallSize; font.family: Theme.fontFamily }
            }
        }
    }
    Text { text: qsTr("Fichier de backends (vide : variable OPENSTITCH_AI_BACKENDS)"); wrapMode: Text.WordWrap
        Layout.fillWidth: true
        color: Theme.muted; font.pixelSize: Theme.smallSize; font.family: Theme.fontFamily }
    StudioTextField {
        objectName: "aiSettingsFile"
        Layout.fillWidth: true
        text: imageTools.aiSettingsFile
        placeholderText: qsTr("C:\\chemin\\openstitch-ai-backends.json")
        onEditingFinished: imageTools.aiSettingsFile = text
    }
    StudioButton {
        objectName: "aiProbeButton"
        text: imageTools.aiBusy ? qsTr("Sondage en cours…") : qsTr("Sonder les backends")
        enabled: !imageTools.aiBusy
        onClicked: imageTools.refreshAiBackends()
    }
}
