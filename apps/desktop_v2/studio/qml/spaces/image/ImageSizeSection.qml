// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtQuick.Layouts
import "../.."

// Taille physique de l'image source. Ratio conservé (les pixels ne changent pas). Tout est
// délégué à ImageSpaceController : une étape d'annulation, refus clair si des objets existent.
ColumnLayout {
    id: sizeSection
    objectName: "imageSizeSection"
    required property var space // ImageSpaceController
    property string hoopSize: ""
    spacing: 6

    function widthText() {
        return sizeSection.space ? sizeSection.space.imageWidthMm.toFixed(1) : ""
    }
    function heightText() {
        return sizeSection.space ? sizeSection.space.imageHeightMm.toFixed(1) : ""
    }

    function commitWidth() {
        sizeSection.space.setImageWidthMm(widthField.text.replace(",", "."))
        widthField.text = Qt.binding(function() { return sizeSection.widthText() })
    }
    function commitHeight() {
        sizeSection.space.setImageHeightMm(heightField.text.replace(",", "."))
        heightField.text = Qt.binding(function() { return sizeSection.heightText() })
    }

    SectionLabel { text: qsTr("TAILLE DE L'IMAGE") }
    StudioLabel {
        objectName: "imageHoopSize"
        visible: sizeSection.hoopSize.length > 0
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        role: "small"
        text: qsTr("Cadre : %1").arg(sizeSection.hoopSize)
    }
    GridLayout {
        columns: 3
        columnSpacing: 6
        rowSpacing: 4
        StudioLabel { text: qsTr("Largeur (mm)"); role: "small" }
        StudioTextField {
            id: widthField
            objectName: "imageWidthMm"
            wheelStep: 1
            wheelMin: 1
            wheelMax: 5000
            Layout.fillWidth: true
            enabled: sizeSection.space && sizeSection.space.canResize
            text: sizeSection.widthText()
            onEditingFinished: sizeSection.commitWidth()
        }
        Item { Layout.preferredWidth: 1 }
        StudioLabel { text: qsTr("Hauteur (mm)"); role: "small" }
        StudioTextField {
            id: heightField
            objectName: "imageHeightMm"
            wheelStep: 1
            wheelMin: 1
            wheelMax: 5000
            Layout.fillWidth: true
            enabled: sizeSection.space && sizeSection.space.canResize
            text: sizeSection.heightText()
            onEditingFinished: sizeSection.commitHeight()
        }
        Item { Layout.preferredWidth: 1 }
    }
    StudioLabel {
        visible: sizeSection.space && sizeSection.space.canResize
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        role: "small"
        text: qsTr("Entrée pour valider. Les proportions sont conservées.")
    }
    RowLayout {
        spacing: 4
        Repeater {
            model: [50, 75, 125, 150, 200]
            delegate: StudioButton {
                required property int modelData
                objectName: "imageScale_" + modelData
                text: modelData + " %"
                enabled: sizeSection.space && sizeSection.space.canResize
                tooltip: qsTr("Passer l'image à %1 % de sa taille actuelle").arg(modelData)
                onClicked: sizeSection.space.scaleImage(modelData)
            }
        }
    }
    StudioLabel {
        visible: sizeSection.space && !sizeSection.space.canResize
        objectName: "imageSizeLocked"
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        role: "small"
        text: qsTr("Des objets existent déjà : redimensionnez-les par la sélection.")
    }
}
