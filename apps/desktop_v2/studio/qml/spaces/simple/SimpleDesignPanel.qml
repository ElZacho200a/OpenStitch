// SPDX-License-Identifier: Apache-2.0
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import "../.."

// Mode Simple, broderie affichée et rien de sélectionné : résumé, cadre, couleurs des fils, texte.
ColumnLayout {
    id: panel
    objectName: "simpleDesignPanel"
    required property var space
    readonly property var viewer: space.viewer
    readonly property var palette: space.threadController ? space.threadController.entries : []
    readonly property bool editable: !space.simulating && !space.machineFile
    spacing: 10

    function whole(value) { return Number(value).toLocaleString(Qt.locale(), "f", 0) }
    function duration(seconds) {
        const minutes = Math.max(1, Math.round(seconds / 60))
        return minutes < 60 ? qsTr("environ %1 min").arg(minutes)
                            : qsTr("environ %1 h %2").arg(Math.floor(minutes / 60))
                                                     .arg(String(minutes % 60).padStart(2, "0"))
    }

    StudioLabel { Layout.fillWidth: true; role: "heading"; text: qsTr("Votre broderie") }
    GridLayout {
        objectName: "simpleSummary"
        Layout.fillWidth: true
        visible: panel.viewer !== null && panel.viewer.stitchCount > 0
        columns: 2
        columnSpacing: 12
        rowSpacing: 4
        StudioLabel { text: qsTr("Taille"); visible: sizeValue.visible }
        StudioLabel {
            id: sizeValue
            objectName: "simpleDesignSize"
            readonly property var size: panel.viewer ? panel.viewer.designSize : ({})
            Layout.fillWidth: true
            visible: size.widthMm !== undefined
            tone: "foreground"
            horizontalAlignment: Text.AlignRight
            text: visible ? qsTr("%1 × %2 mm").arg(panel.whole(size.widthMm)).arg(panel.whole(size.heightMm)) : ""
        }
        StudioLabel { text: qsTr("Points") }
        StudioLabel {
            objectName: "simpleStitchCount"
            Layout.fillWidth: true
            tone: "foreground"
            horizontalAlignment: Text.AlignRight
            text: panel.viewer ? panel.whole(panel.viewer.stitchCount) : ""
        }
        StudioLabel { text: qsTr("Durée de couture") }
        StudioLabel {
            objectName: "simpleDuration"
            Layout.fillWidth: true
            tone: "foreground"
            horizontalAlignment: Text.AlignRight
            text: panel.viewer ? panel.duration(panel.viewer.sewingSeconds) : ""
        }
    }
    StudioButton {
        objectName: "simpleSheetButton"
        Layout.fillWidth: true
        text: qsTr("Fiche de production…")
        iconName: "list"
        tooltip: qsTr("Dimensions, durée et fils dans l'ordre de couture, à lire ou à exporter en PDF")
        onClicked: panel.space.fileDialogs.openProductionSheet()
    }
    SimpleHoopRow { Layout.fillWidth: true; space: panel.space }
    StudioLabel {
        objectName: "simpleHoopWarning"
        Layout.fillWidth: true
        visible: text.length > 0
        tone: "warning"
        text: panel.space.hoopWarning
    }
    StudioButton {
        objectName: "simpleShrinkButton"
        Layout.fillWidth: true
        visible: panel.space.hoopWarning.length > 0 && panel.editable
        text: qsTr("Réduire au cadre")
        iconName: "fit"
        enabled: !studio.busy && !panel.space.working
        tooltip: qsTr("Réduit tout le motif et le centre dans le cadre")
        onClicked: panel.space.shrinkToHoop()
    }

    StudioLabel {
        objectName: "simpleMachineFileHint"
        Layout.fillWidth: true
        Layout.topMargin: 4
        visible: panel.space.machineFile
        text: qsTr("Ce fichier vient d'une machine : il contient des points, sans formes ni couleurs modifiables. Vous pouvez le regarder se coudre et l'exporter dans un autre format.")
    }
    StudioLabel {
        Layout.fillWidth: true
        Layout.topMargin: 4
        visible: panel.palette.length > 0
        role: "body"
        font.weight: Theme.strongWeight
        text: panel.palette.length === 1 ? qsTr("1 couleur de fil") : qsTr("%1 couleurs de fil").arg(panel.palette.length)
    }
    Flow {
        objectName: "simplePalette"
        Layout.fillWidth: true
        visible: panel.palette.length > 0
        spacing: 6
        Repeater {
            model: panel.palette
            StudioButton {
                id: swatch
                required property var modelData
                required property int index
                objectName: "simpleThread" + index
                implicitWidth: 34
                implicitHeight: 34
                padding: 4
                enabled: !studio.busy && !panel.space.simulating
                tooltip: qsTr("Changer ce fil partout : %1").arg(modelData.label)
                contentItem: Rectangle {
                    radius: Theme.radius - 2
                    color: swatch.modelData.color
                    border.width: 1
                    border.color: Theme.outline
                }
                onClicked: panel.space.pickThread(index, modelData.color)
            }
        }
    }
    StudioLabel {
        Layout.fillWidth: true
        visible: panel.palette.length > 0 && panel.editable
        text: qsTr("Cliquez sur une couleur pour la remplacer partout.")
    }

    StudioLabel {
        role: "body"
        font.weight: Theme.strongWeight
        Layout.fillWidth: true
        Layout.topMargin: 4
        visible: panel.editable
        text: qsTr("Modifier")
    }
    StudioLabel {
        Layout.fillWidth: true
        visible: panel.editable
        text: qsTr("Cliquez sur une zone de la broderie pour changer sa couleur, ses points, sa forme ou sa taille.")
    }
    StudioButton {
        objectName: "simpleSelectAllButton"
        visible: panel.editable
        Layout.fillWidth: true
        text: qsTr("Tout sélectionner")
        iconName: "select"
        enabled: !studio.busy
        onClicked: panel.space.selectAll()
    }
    StudioButton {
        objectName: "simpleAddTextButton"
        visible: panel.editable
        Layout.fillWidth: true
        text: qsTr("Ajouter un texte…")
        iconName: "text"
        enabled: !studio.busy && panel.space.canWrite
        onClicked: panel.space.addText()
    }
    StudioLabel {
        Layout.fillWidth: true
        visible: addShapes.visible
        text: qsTr("Ajouter une forme")
    }
    SimpleShapeRow {
        id: addShapes
        Layout.fillWidth: true
        visible: panel.space.canDraw && panel.editable
        space: panel.space
    }
}
