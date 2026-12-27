// SPDX-License-Identifier: Apache-2.0
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import "."

// Premier lancement : choix du mode Simple ou Expert. Sans fermeture implicite (Échap, clic à côté) :
// la question ne revient plus une fois la réponse donnée. Le choix se change ensuite dans la barre
// d'état.
Controls.Popup {
    id: dialog
    objectName: "modeChoiceDialog"
    // Un projet peut être en cours d'ouverture : le mode ne change qu'une fois le document posé.
    property bool ready: true
    signal chosen(bool simple)

    modal: true
    focus: true
    closePolicy: Controls.Popup.NoAutoClose
    parent: Controls.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(640, parent ? parent.width - 32 : 640)
    padding: 24

    background: StudioPopupBackground { }
    enter: StudioPopupEnter { }
    exit: StudioPopupExit { }
    onOpened: simpleChoice.button.forceActiveFocus()

    function choose(simple) {
        close()
        chosen(simple)
    }

    component Choice: StudioCard {
        id: choice
        property alias button: chooseButton
        property alias title: titleLabel.text
        property alias text: textLabel.text
        property alias hint: hintLabel.text
        property bool recommended: false
        signal picked()
        elevated: false
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.preferredWidth: 1
        implicitHeight: choiceColumn.implicitHeight + 32

        ColumnLayout {
            id: choiceColumn
            anchors.fill: parent
            anchors.margins: 16
            spacing: 8
            StudioLabel { id: titleLabel; Layout.fillWidth: true; role: "heading" }
            StudioLabel { id: hintLabel; Layout.fillWidth: true; tone: choice.recommended ? "accent" : "muted" }
            StudioLabel { id: textLabel; Layout.fillWidth: true; role: "body" }
            Item { Layout.fillHeight: true }
            StudioButton {
                id: chooseButton
                objectName: choice.recommended ? "modeChoiceSimple" : "modeChoiceExpert"
                Layout.fillWidth: true
                Layout.topMargin: 8
                text: qsTr("Choisir %1").arg(titleLabel.text)
                emphasized: choice.recommended
                enabled: dialog.ready
                onClicked: choice.picked()
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 16
        StudioLabel {
            Layout.fillWidth: true
            role: "heading"
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("Bienvenue ! Comment voulez-vous travailler ?")
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 16
            Choice {
                id: simpleChoice
                recommended: true
                title: qsTr("Simple")
                hint: qsTr("Conseillé pour débuter")
                text: qsTr("Une image ou un texte devient une broderie en quelques étapes guidées, jusqu'au fichier pour la machine.")
                onPicked: dialog.choose(true)
            }
            Choice {
                title: qsTr("Expert")
                hint: qsTr("Pour tout régler")
                text: qsTr("Tous les outils : couleurs, contours, type de points, densité et ordre de couture.")
                onPicked: dialog.choose(false)
            }
        }
        StudioLabel {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("Vous pourrez changer à tout moment, en bas à gauche de la fenêtre.")
        }
    }
}
