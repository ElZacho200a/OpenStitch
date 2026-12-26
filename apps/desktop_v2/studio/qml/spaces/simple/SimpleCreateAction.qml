// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import "../.."

// Mode Simple : passer aux couleurs, ou « Créer la broderie » en un clic avec les choix proposés ;
// confirmation avant tout remplacement, attente et annulation. Le calcul est celui de l'Expert (RegionController) : une seule étape d'annulation.
ColumnLayout {
    id: action
    objectName: "simpleCreateAction"
    required property var space
    spacing: 8

    readonly property bool waiting: space.working || space.confirmCreate

    StudioButton {
        objectName: "simpleColoursButton"
        Layout.fillWidth: true
        implicitHeight: Math.round(Theme.controlHeight * 1.2)
        visible: !action.waiting && !action.space.showColours && !action.space.layered
        text: qsTr("Choisir les couleurs")
        iconName: "thread"
        emphasized: true
        enabled: action.space.canCreate
        tooltip: qsTr("Réduit l'image à quelques fils ; vous décidez de ce qui est rempli, dessiné ou laissé au tissu")
        disabledReason: qsTr("L'image est en cours de préparation")
        onClicked: action.space.chooseColours()
    }
    StudioButton {
        objectName: "simpleColoursBack"
        Layout.fillWidth: true
        visible: !action.waiting && action.space.showColours
        text: qsTr("Retour à la taille")
        onClicked: action.space.colourStep = false
    }
    StudioButton {
        objectName: "simpleCreateButton"
        Layout.fillWidth: true
        implicitHeight: Math.round(Theme.controlHeight * 1.2)
        visible: !action.waiting
        text: action.space.hasEmbroidery ? qsTr("Recréer la broderie") : qsTr("Créer la broderie")
        iconName: "stitches"
        emphasized: action.space.showColours || action.space.layered
        enabled: action.space.canCreate
        tooltip: qsTr("Découpe l'image en zones de couleur, puis calcule les points de chaque zone")
        disabledReason: qsTr("L'image est en cours de préparation")
        onClicked: action.space.requestCreate()
    }
    // Couleurs changées, zones déplacées ou supprimées : le moteur ne sait pas les distinguer d'un
    // résultat brut. On prévient donc à chaque fois, avant de remplacer quoi que ce soit.
    Rectangle {
        objectName: "simpleCreateConfirm"
        Layout.fillWidth: true
        visible: action.space.confirmCreate && !action.space.working
        implicitHeight: confirmColumn.implicitHeight + 20
        radius: Theme.radius
        color: Theme.accentSoft
        ColumnLayout {
            id: confirmColumn
            anchors.fill: parent
            anchors.margins: 10
            spacing: 8
            StudioLabel {
                Layout.fillWidth: true
                tone: "foreground"
                text: qsTr("Les zones issues de l'image seront refaites : vos changements de couleur et de place seront perdus. Les textes et les formes que vous avez ajoutés sont conservés. Ctrl+Z annule tout.")
            }
            StudioButton {
                objectName: "simpleConfirmYes"
                Layout.fillWidth: true
                text: qsTr("Remplacer la broderie")
                emphasized: true
                enabled: action.space.canCreate
                onClicked: action.space.create()
            }
            StudioButton {
                objectName: "simpleConfirmNo"
                Layout.fillWidth: true
                text: qsTr("Garder ma broderie")
                onClicked: action.space.keepEmbroidery()
            }
        }
    }
    RowLayout {
        objectName: "simpleCreateProgress"
        Layout.fillWidth: true
        visible: action.space.working
        spacing: 8
        Controls.BusyIndicator {
            running: action.space.working && !Theme.reducedMotion
            visible: !Theme.reducedMotion
            implicitWidth: 24
            implicitHeight: 24
        }
        StudioLabel {
            Layout.fillWidth: true
            tone: "foreground"
            text: action.space.createdHere ? qsTr("Création de la broderie…") : qsTr("Lecture des couleurs…")
        }
        StudioButton {
            objectName: "simpleCancelCreate"
            text: qsTr("Annuler")
            onClicked: action.space.cancelCreate()
        }
    }
    StudioLabel {
        objectName: "simpleCreateMessage"
        Layout.fillWidth: true
        visible: text.length > 0 && !action.space.working
        tone: "error"
        text: action.space.createError
    }
}
