// SPDX-License-Identifier: Apache-2.0
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import "../.."

// Mode Simple, découpe en cours : une consigne, le refus éventuel, une sortie.
ColumnLayout {
    id: panel
    objectName: "simpleCutPanel"
    required property var space
    spacing: 10

    StudioLabel {
        Layout.fillWidth: true
        role: "heading"
        text: qsTr("Découper")
    }
    StudioLabel {
        Layout.fillWidth: true
        role: "body"
        text: qsTr("Tracez une ligne qui traverse la zone d'un bord à l'autre : cliquez d'un côté, glissez, relâchez de l'autre.")
    }
    StudioLabel {
        objectName: "simpleCutError"
        Layout.fillWidth: true
        visible: text.length > 0
        tone: "error"
        text: panel.space.editError
    }
    StudioButton {
        objectName: "simpleCancelCutButton"
        Layout.fillWidth: true
        text: qsTr("Annuler")
        tooltip: qsTr("Ne rien découper (Échap)")
        onClicked: panel.space.stopCut()
    }
}
