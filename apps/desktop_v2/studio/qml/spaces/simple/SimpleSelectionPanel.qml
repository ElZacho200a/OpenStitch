// SPDX-License-Identifier: Apache-2.0
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import "../.."

// Mode Simple, zones sélectionnées : couleur, points, découpe, fusion, taille, rotation, copie,
// suppression ; texte si c'en est un. Chaque geste passe par EditController / InspectorController (une étape d'annulation).
ColumnLayout {
    id: panel
    objectName: "simpleSelectionPanel"
    required property var space
    readonly property var box: space.box
    readonly property bool sized: box.width > 0 && box.height > 0
    readonly property bool isText: space.selectedText.length > 0
    spacing: 10

    function shown(value) { return Number(value).toLocaleString(Qt.locale(), "f", 1) }
    function sync() {
        widthField.text = sized ? shown(box.width) : ""
        heightField.text = sized ? shown(box.height) : ""
    }
    function apply(axis, field) {
        if (field.text === shown(axis === "width" ? box.width : box.height))
            return
        if (space.resizeSelection(axis, field.text))
            sync()
    }
    onBoxChanged: sync()
    Component.onCompleted: sync()

    StudioLabel {
        Layout.fillWidth: true
        role: "heading"
        text: panel.isText ? qsTr("Texte sélectionné")
              : editor.selectedEmbroideryCount <= 1 ? qsTr("Zone sélectionnée")
              : qsTr("%1 zones sélectionnées").arg(editor.selectedEmbroideryCount)
    }
    StudioButton {
        objectName: "simpleEditTextButton"
        Layout.fillWidth: true
        visible: panel.isText
        text: qsTr("Modifier le texte…")
        iconName: "text"
        enabled: panel.space.canEdit
        onClicked: panel.space.host.editCanvasText(panel.space.selectedText)
    }

    StudioLabel { role: "body"; text: qsTr("Couleur"); font.weight: Theme.strongWeight; visible: panel.space.hasColour }
    StudioButton {
        id: colourButton
        objectName: "simpleColourButton"
        Layout.fillWidth: true
        visible: panel.space.hasColour
        enabled: panel.space.canColour
        readonly property string current: panel.space.hasColour ? panel.space.colourController.colour : ""
        Accessible.name: qsTr("Changer la couleur")
        onClicked: panel.space.pickSelectionColour()
        contentItem: RowLayout {
            spacing: 10
            Rectangle {
                Layout.leftMargin: 8
                implicitWidth: 22
                implicitHeight: 22
                radius: Theme.radius - 2
                border.width: 1
                border.color: Theme.outline
                color: colourButton.current !== "" ? colourButton.current : Theme.raised
            }
            StudioLabel {
                Layout.fillWidth: true
                role: "body"
                text: colourButton.current !== "" ? qsTr("Changer la couleur…") : qsTr("Plusieurs couleurs : tout unifier…")
            }
        }
    }

    StudioLabel { role: "body"; text: qsTr("Points"); font.weight: Theme.strongWeight; visible: typeGrid.visible }
    GridLayout {
        id: typeGrid
        objectName: "simpleTypeGrid"
        Layout.fillWidth: true
        visible: panel.space.stitchChoices.length > 0
        columns: 2
        columnSpacing: 6
        rowSpacing: 6
        Repeater {
            model: panel.space.stitchChoices
            StudioButton {
                required property var modelData
                objectName: "simpleType_" + modelData.id
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                text: modelData.label
                tooltip: modelData.hint
                active: modelData.current
                enabled: panel.space.canEdit
                onClicked: panel.space.changeStitches(modelData)
            }
        }
    }
    StudioLabel {
        objectName: "simpleTypeCurrent"
        Layout.fillWidth: true
        // Type choisi en Expert, ou plusieurs types à la fois : aucun bouton n'est allumé.
        visible: typeGrid.visible && !panel.space.stitchChoices.some(choice => choice.current)
        text: panel.space.colourController === null ? ""
              : panel.space.colourController.typeMixed ? qsTr("Ces zones ont des points différents.")
              : qsTr("Actuellement : %1").arg(panel.space.colourController.typeLabel)
    }

    StudioLabel { role: "body"; text: qsTr("Forme"); font.weight: Theme.strongWeight; visible: shapeRow.visible }
    RowLayout {
        id: shapeRow
        Layout.fillWidth: true
        visible: panel.space.canReshape
        spacing: 6
        StudioButton {
            objectName: "simpleCutButton"
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            text: qsTr("Découper")
            iconName: "knife"
            tooltip: qsTr("Séparer la zone en deux d'un trait")
            enabled: panel.space.canEdit
            onClicked: panel.space.startCut()
        }
        StudioButton {
            objectName: "simpleMergeButton"
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            text: qsTr("Fusionner")
            tooltip: qsTr("Réunir en une seule zone, avec la couleur et les points de la dernière choisie")
            enabled: panel.space.canEdit && editor.selectedEmbroideryCount >= 2
            disabledReason: qsTr("Choisissez au moins deux zones avec Ctrl+clic")
            onClicked: panel.space.mergeSelection()
        }
    }
    StudioLabel {
        Layout.fillWidth: true
        visible: shapeRow.visible && editor.selectedEmbroideryCount === 1
        text: qsTr("Pour fusionner, ajoutez une autre zone avec Ctrl+clic.")
    }

    StudioLabel { role: "body"; text: qsTr("Taille"); font.weight: Theme.strongWeight; visible: panel.sized }
    GridLayout {
        Layout.fillWidth: true
        visible: panel.sized
        columns: 4
        columnSpacing: 6
        rowSpacing: 6
        StudioLabel { text: qsTr("Largeur") }
        StudioTextField {
            id: widthField
            objectName: "simpleWidthField"
            Layout.fillWidth: true
            Layout.minimumWidth: 60
            Accessible.name: qsTr("Largeur en millimètres")
            enabled: panel.space.canEdit
            onAccepted: panel.apply("width", widthField)
        }
        StudioLabel { text: qsTr("mm") }
        StudioButton {
            objectName: "simpleApplyWidthButton"
            text: qsTr("OK")
            enabled: panel.space.canEdit && widthField.text !== panel.shown(panel.box.width || 0)
            disabledReason: qsTr("Saisissez une autre largeur")
            tooltip: qsTr("Appliquer la largeur")
            onClicked: panel.apply("width", widthField)
        }
        StudioLabel { text: qsTr("Hauteur") }
        StudioTextField {
            id: heightField
            objectName: "simpleHeightField"
            Layout.fillWidth: true
            Layout.minimumWidth: 60
            Accessible.name: qsTr("Hauteur en millimètres")
            enabled: panel.space.canEdit
            onAccepted: panel.apply("height", heightField)
        }
        StudioLabel { text: qsTr("mm") }
        StudioButton {
            objectName: "simpleApplyHeightButton"
            text: qsTr("OK")
            enabled: panel.space.canEdit && heightField.text !== panel.shown(panel.box.height || 0)
            disabledReason: qsTr("Saisissez une autre hauteur")
            tooltip: qsTr("Appliquer la hauteur")
            onClicked: panel.apply("height", heightField)
        }
    }
    StudioLabel {
        Layout.fillWidth: true
        visible: panel.sized
        text: qsTr("Les proportions sont conservées. Vous pouvez aussi tirer les poignées ou faire glisser la zone.")
    }

    StudioLabel { role: "body"; text: qsTr("Actions"); font.weight: Theme.strongWeight }
    RowLayout {
        Layout.fillWidth: true
        spacing: 6
        StudioButton {
            objectName: "simpleRotateButton"
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            text: qsTr("Tourner")
            tooltip: qsTr("Tourner de 90°")
            enabled: panel.space.canEdit
            onClicked: panel.space.runEdit("rotate")
        }
        StudioButton {
            objectName: "simpleDuplicateButton"
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            text: qsTr("Dupliquer")
            enabled: panel.space.canEdit
            onClicked: panel.space.runEdit("duplicate")
        }
    }
    StudioButton {
        objectName: "simpleDeleteButton"
        Layout.fillWidth: true
        text: qsTr("Supprimer")
        tooltip: qsTr("Annulable avec Ctrl+Z")
        enabled: panel.space.canEdit
        onClicked: panel.space.runEdit("delete")
    }
    StudioLabel {
        objectName: "simpleEditError"
        Layout.fillWidth: true
        visible: text.length > 0
        tone: "error"
        text: panel.space.editError
    }
    StudioButton {
        objectName: "simpleClearSelectionButton"
        Layout.fillWidth: true
        Layout.topMargin: 4
        quiet: true
        text: qsTr("Terminer")
        iconName: "check"
        tooltip: qsTr("Ne plus rien sélectionner (Échap)")
        onClicked: studio.clearSelection()
    }
}
