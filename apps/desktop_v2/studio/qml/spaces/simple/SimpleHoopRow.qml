// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtQuick.Layouts
import "../.."

// Cadre du document (mode Simple) : sa taille, et un clic pour en choisir un autre.
RowLayout {
    id: row
    required property var space
    visible: space.hoop.widthMm > 0
    spacing: 6
    StudioLabel {
        Layout.fillWidth: true
        text: qsTr("Cadre : %1 × %2 mm").arg(Math.round(row.space.hoop.widthMm || 0))
                                      .arg(Math.round(row.space.hoop.heightMm || 0))
    }
    StudioButton {
        id: change
        objectName: "simpleHoopButton"
        implicitHeight: 28
        textSize: Theme.smallSize
        text: qsTr("Changer…")
        tooltip: qsTr("Choisir le cadre de votre machine")
        enabled: !studio.busy && !row.space.working
        onClicked: row.space.openHoop(change)
    }
}
