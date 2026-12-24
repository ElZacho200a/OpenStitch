// SPDX-License-Identifier: Apache-2.0
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import "../.."

// Mode Simple : quatre formes prêtes à broder, ajoutées d'un clic puis sélectionnées.
RowLayout {
    id: row
    objectName: "simpleShapeRow"
    required property var space
    spacing: 6
    Repeater {
        model: [{ kind: "square", label: qsTr("Carré") }, { kind: "circle", label: qsTr("Rond") },
                { kind: "heart", label: qsTr("Cœur") }, { kind: "star", label: qsTr("Étoile") }]
        StudioButton {
            required property var modelData
            objectName: "simpleShape_" + modelData.kind
            Layout.fillWidth: true
            iconName: modelData.kind
            enabled: !studio.busy && !row.space.working
            tooltip: qsTr("Ajouter une forme : %1").arg(modelData.label)
            Accessible.name: tooltip
            onClicked: row.space.addShape(modelData.kind)
        }
    }
}
