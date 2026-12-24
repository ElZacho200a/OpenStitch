// SPDX-License-Identifier: Apache-2.0
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import "../.."

// Mode Simple, image affichée : taille et niveau de détail. Le bouton de création est dans
// SimpleCreateAction, toujours visible sous ces réglages.
ColumnLayout {
    id: panel
    objectName: "simpleCreatePanel"
    required property var space
    readonly property var source: space.sourceController
    readonly property bool redo: space.hasEmbroidery
    readonly property bool resizable: source !== null && source.canResize
    property string sizeError: ""
    spacing: 10

    readonly property real imageWidth: source ? source.imageWidthMm : 0
    readonly property real imageHeight: source ? source.imageHeightMm : 0
    readonly property var hoop: space.hoop
    readonly property real usableWidth: Math.max(1, (hoop.widthMm || 0) - 2 * (hoop.marginMm || 0))
    readonly property real usableHeight: Math.max(1, (hoop.heightMm || 0) - 2 * (hoop.marginMm || 0))
    readonly property bool tooLarge: resizable && hoop.widthMm > 0
                                     && (imageWidth > usableWidth + 0.5 || imageHeight > usableHeight + 0.5)

    function resize(axis, text) {
        const value = Number(String(text).trim().replace(",", "."))
        if (!Number.isFinite(value) || value < 5 || value > 1000) {
            sizeError = qsTr("Indiquez une taille entre 5 et 1000 mm.")
            return false
        }
        sizeError = axis === "width" ? source.setImageWidthMm(value) : source.setImageHeightMm(value)
        syncSize()
        if (sizeError === "")
            Qt.callLater(space.fit)
        return sizeError === ""
    }
    function fitToHoop() {
        const factor = Math.min(usableWidth / imageWidth, usableHeight / imageHeight)
        resize("width", imageWidth * factor)
    }
    function syncSize() {
        widthField.text = Number(imageWidth).toLocaleString(Qt.locale(), "f", 0)
        heightField.text = Number(imageHeight).toLocaleString(Qt.locale(), "f", 0)
    }
    onImageWidthChanged: syncSize()
    onImageHeightChanged: syncSize()
    Component.onCompleted: syncSize()

    StudioLabel {
        Layout.fillWidth: true
        role: "heading"
        text: panel.redo ? qsTr("Recommencer depuis l'image") : qsTr("Transformer en broderie")
    }

    StudioLabel { role: "body"; text: qsTr("Taille finale"); font.weight: Theme.strongWeight; Layout.topMargin: 4 }
    RowLayout {
        Layout.fillWidth: true
        visible: panel.resizable
        spacing: 6
        StudioTextField {
            id: widthField
            objectName: "simpleImageWidth"
            Layout.fillWidth: true
            Layout.preferredWidth: 60
            Layout.minimumWidth: 50
            Accessible.name: qsTr("Largeur de la broderie en millimètres")
            enabled: !panel.space.working
            onEditingFinished: if (text !== Number(panel.imageWidth).toLocaleString(Qt.locale(), "f", 0)) panel.resize("width", text)
        }
        StudioLabel { text: "×" }
        StudioTextField {
            id: heightField
            objectName: "simpleImageHeight"
            Layout.fillWidth: true
            Layout.preferredWidth: 60
            Layout.minimumWidth: 50
            Accessible.name: qsTr("Hauteur de la broderie en millimètres")
            enabled: !panel.space.working
            onEditingFinished: if (text !== Number(panel.imageHeight).toLocaleString(Qt.locale(), "f", 0)) panel.resize("height", text)
        }
        StudioLabel { text: qsTr("mm") }
    }
    StudioLabel {
        Layout.fillWidth: true
        visible: !panel.resizable
        text: qsTr("%1 × %2 mm. Une broderie existe déjà : pour changer la taille, sélectionnez-la en entier dans la vue Broderie.")
              .arg(Number(panel.imageWidth).toLocaleString(Qt.locale(), "f", 0))
              .arg(Number(panel.imageHeight).toLocaleString(Qt.locale(), "f", 0))
    }
    StudioLabel {
        Layout.fillWidth: true
        visible: panel.sizeError.length > 0
        tone: "error"
        text: panel.sizeError
    }
    SimpleHoopRow { Layout.fillWidth: true; space: panel.space }
    ColumnLayout {
        Layout.fillWidth: true
        visible: panel.tooLarge
        spacing: 6
        StudioLabel {
            objectName: "simpleImageTooLarge"
            Layout.fillWidth: true
            tone: "warning"
            text: qsTr("L'image dépasse la zone utile du cadre (%1 × %2 mm).")
                  .arg(Math.round(panel.usableWidth)).arg(Math.round(panel.usableHeight))
        }
        StudioButton {
            objectName: "simpleFitToHoopButton"
            Layout.fillWidth: true
            text: qsTr("Ajuster au cadre")
            iconName: "fit"
            enabled: !panel.space.working
            onClicked: panel.fitToHoop()
        }
    }

    StudioLabel { role: "body"; text: qsTr("Niveau de détail"); font.weight: Theme.strongWeight; Layout.topMargin: 4 }
    Repeater {
        model: panel.space.detailLevels
        StudioButton {
            id: level
            required property var modelData
            objectName: "simpleDetail_" + modelData.id
            Layout.fillWidth: true
            topPadding: 9
            bottomPadding: 9
            leftPadding: 10
            rightPadding: 10
            implicitHeight: levelText.implicitHeight + 18
            active: panel.space.detailLevel === modelData.id
            enabled: !panel.space.working
            Accessible.role: Accessible.RadioButton
            Accessible.name: modelData.label + ". " + modelData.hint
            onClicked: panel.space.detailLevel = modelData.id
            contentItem: Column {
                id: levelText
                spacing: 2
                StudioLabel {
                    width: levelText.width
                    role: "body"
                    tone: level.active ? "accent" : "foreground"
                    font.weight: level.active ? Theme.strongWeight : Theme.bodyWeight
                    text: level.modelData.label
                }
                StudioLabel {
                    width: levelText.width
                    text: level.modelData.hint
                }
            }
        }
    }
}
