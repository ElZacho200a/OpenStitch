// SPDX-License-Identifier: Apache-2.0
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import "../.."

// Mode Simple, document vide : trois façons de commencer, puis les fichiers récents.
ColumnLayout {
    id: card
    objectName: "simpleStartCard"
    required property var space
    readonly property var recent: typeof files !== "undefined" && files !== null ? files.recent.slice(0, 3) : []
    spacing: 8

    StudioLabel {
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignHCenter
        role: "heading"
        text: qsTr("Que voulez-vous broder ?")
    }
    StudioLabel {
        Layout.fillWidth: true
        Layout.bottomMargin: 8
        horizontalAlignment: Text.AlignHCenter
        text: qsTr("Choisissez un point de départ, ou glissez un fichier ici.")
    }
    StudioButton {
        objectName: "simpleImportImageButton"
        Layout.fillWidth: true
        implicitHeight: Math.round(Theme.controlHeight * 1.25)
        text: qsTr("Une image ou une photo…")
        iconName: "image"
        emphasized: true
        enabled: !studio.busy
        tooltip: qsTr("PNG ou JPEG : l'image devient une broderie en un clic")
        onClicked: card.space.fileDialogs.importImageDialog()
    }
    StudioButton {
        objectName: "simpleStartTextButton"
        Layout.fillWidth: true
        implicitHeight: Math.round(Theme.controlHeight * 1.25)
        text: qsTr("Un texte ou un prénom…")
        iconName: "text"
        enabled: !studio.busy && card.space.canWrite
        onClicked: card.space.addText()
    }
    StudioButton {
        objectName: "simpleEmptyOpenButton"
        Layout.fillWidth: true
        implicitHeight: Math.round(Theme.controlHeight * 1.25)
        text: qsTr("Un projet ou un fichier de broderie…")
        iconName: "open"
        enabled: !studio.busy
        tooltip: qsTr("Projet OpenStitch (.osp) ou fichier machine (DST, PES…)")
        onClicked: card.space.host.openProject()
    }
    StudioLabel {
        Layout.fillWidth: true
        Layout.topMargin: 8
        visible: startShapes.visible
        text: qsTr("Une forme toute prête")
    }
    SimpleShapeRow {
        id: startShapes
        Layout.fillWidth: true
        visible: card.space.canDraw
        space: card.space
    }
    StudioLabel {
        Layout.fillWidth: true
        Layout.topMargin: 8
        visible: card.recent.length > 0
        text: qsTr("Reprendre un fichier récent")
    }
    Repeater {
        model: card.recent
        StudioButton {
            id: recentButton
            required property var modelData
            required property int index
            objectName: "simpleRecent" + index
            Layout.fillWidth: true
            quiet: true
            enabled: !studio.busy
            tooltip: modelData.path
            Accessible.name: qsTr("Ouvrir %1").arg(modelData.name)
            contentItem: Text {
                text: recentButton.modelData.name
                elide: Text.ElideMiddle
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                color: Theme.foreground
                font.family: Theme.fontFamily
                font.pixelSize: Theme.bodySize
            }
            onClicked: files.requestOpenRecent(index)
        }
    }
    // Un projet enregistré qui n'affiche rien ici n'est pas perdu : ses formes sont en Expert.
    StudioLabel {
        objectName: "simpleShapesOnlyHint"
        Layout.fillWidth: true
        Layout.topMargin: 8
        visible: card.space.savedProject
        horizontalAlignment: Text.AlignHCenter
        text: qsTr("Ce projet ne contient ni image ni broderie. S'il contient des formes, elles sont visibles en mode Expert.")
    }
}
