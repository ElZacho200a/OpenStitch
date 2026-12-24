// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtQuick.Layouts
import "../.."

// Barre compacte des panneaux de l'espace « Points » : réglages par type de point à gauche
// (Satin, Fondu, Retouche, Tirage, Appliqué, Script), affichage à droite (Réaliste, Vue, Fils, Analyse,
// Partition). Un seul panneau latéral est ouvert à la fois : l'espace ferme le hub frère dès
// qu'un hub ouvre un panneau. Étroite, la barre ne garde que les icônes (infobulles).
// Priorité des libellés d'après le journal d'usage (docs/desktop-v2/40-check-up-v1.md) : Vue,
// Fils et Analyse sont ouverts des dizaines de fois plus que les réglages par type de point ; ils
// gardent donc leur libellé le plus longtemps, les réglages passent en icônes les premiers.
Rectangle {
    id: bar
    objectName: "pointsPanelBar"
    required property var digitizeHub
    required property var viewHub
    readonly property var vw: typeof view !== "undefined" ? view : null
    readonly property bool compact: width < 640
    // Les deux groupes libellés tiennent ensemble à partir de cette largeur (titres de groupe compris).
    readonly property bool roomy: width >= 1180
    readonly property string openName: digitizeHub.openPanel !== "" ? digitizeHub.openPanel : viewHub.openPanel
    color: "transparent" // posée dans une carte (StudioCard) qui porte le fond
    implicitHeight: Theme.controlHeight + 10

    component Tab: StudioButton {
        quiet: true
        checkable: true
        implicitHeight: Theme.controlHeight - 4
    }
    function label(text) { return bar.compact ? "" : text }
    function labelSettings(text) { return bar.roomy ? text : "" }

    // Preserve access to every command when the canvas is narrow.
    Flickable {
        id: toolbarViewport
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        clip: true
        contentWidth: toolbarRow.implicitWidth
        contentHeight: height
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.HorizontalFlick

        RowLayout {
            id: toolbarRow
            height: toolbarViewport.height
            spacing: 4

        Text {
            visible: bar.digitizeHub.ready && bar.roomy
            text: qsTr("Réglages")
            color: Theme.faint
            font.family: Theme.fontFamily
            font.pixelSize: Theme.smallSize
            Layout.rightMargin: 4
        }
        Tab { objectName: "satinPanelButton"; visible: bar.digitizeHub.ready; iconName: "satin"; text: bar.labelSettings(qsTr("Satin")); tooltip: qsTr("Réglages du satin"); checked: bar.digitizeHub.openPanel === "satin"; onClicked: bar.digitizeHub.toggle("satin") }
        Tab { objectName: "pointEditPanelButton"; visible: bar.digitizeHub.ready; iconName: "stitches"; text: bar.labelSettings(qsTr("Retouche")); tooltip: qsTr("Retouche point à point"); checked: bar.digitizeHub.openPanel === "points"; onClicked: bar.digitizeHub.toggle("points") }
        Tab { objectName: "pullPanelButton"; visible: bar.digitizeHub.ready && typeof pull !== "undefined"; iconName: "pull"; text: bar.labelSettings(qsTr("Tirage")); tooltip: qsTr("Compensation du tirage du tissu"); checked: bar.digitizeHub.openPanel === "pull"; onClicked: bar.digitizeHub.toggle("pull") }
        Tab { objectName: "fixPanelButton"; visible: bar.digitizeHub.ready && typeof fix !== "undefined"; iconName: "fix"; text: bar.labelSettings(qsTr("Corriger")); tooltip: qsTr("Corriger les problèmes, réduire les fils"); checked: bar.digitizeHub.openPanel === "fix"; onClicked: bar.digitizeHub.toggle("fix") }
        Tab { objectName: "appliquePanelButton"; visible: bar.digitizeHub.ready && typeof applique !== "undefined"; iconName: "applique"; text: bar.labelSettings(qsTr("Appliqué")); tooltip: qsTr("Appliqué : placement, maintien, découpe"); checked: bar.digitizeHub.openPanel === "applique"; onClicked: bar.digitizeHub.toggle("applique") }
        Tab { objectName: "scriptPanelButton"; visible: bar.digitizeHub.ready && typeof selectionScript !== "undefined"; iconName: "script"; text: bar.labelSettings(qsTr("Script")); tooltip: qsTr("Script Python : régler la sélection selon couleur, taille, position…"); checked: bar.digitizeHub.openPanel === "script"; onClicked: bar.digitizeHub.toggle("script") }

        Item { Layout.fillWidth: true }

        Text {
            visible: bar.viewHub.ready && bar.roomy
            text: qsTr("Affichage")
            color: Theme.faint
            font.family: Theme.fontFamily
            font.pixelSize: Theme.smallSize
            Layout.rightMargin: 4
        }
        Tab { objectName: "realisticButton2"; visible: bar.viewHub.ready; iconName: "realistic"; text: bar.label(qsTr("Réaliste")); shortcutLabel: "Ctrl+Shift+T"; showShortcutLabel: false; tooltip: qsTr("Rendu réaliste (fils en relief, ombre, tissu)"); checked: bar.vw !== null && bar.vw.realistic; onClicked: bar.vw.toggleRealistic() }
        Tab { objectName: "viewPanelButton"; visible: bar.viewHub.ready; iconName: "view"; text: bar.label(qsTr("Vue")); tooltip: qsTr("Vue : filtres, calques, grille, zoom"); checked: bar.viewHub.openPanel === "view"; onClicked: bar.viewHub.toggle("view") }
        Tab { objectName: "threadsPanelButton"; visible: bar.viewHub.ready; iconName: "thread"; text: bar.label(qsTr("Fils")); tooltip: qsTr("Fils et ordre des couleurs"); checked: bar.viewHub.openPanel === "threads"; onClicked: bar.viewHub.toggle("threads") }
        Tab { objectName: "analysisPanelButton"; visible: bar.viewHub.ready; iconName: "analysis"; text: bar.label(qsTr("Analyse")); tooltip: qsTr("Analyse de la broderie"); checked: bar.viewHub.openPanel === "analysis"; onClicked: bar.viewHub.toggle("analysis") }
        Tab {
            objectName: "scoreButton"
            visible: bar.viewHub.ready
            iconName: "list"
            text: bar.label(qsTr("Partition"))
            tooltip: qsTr("Partition de couture : isoler un passage ou lire le motif")
            shortcutLabel: "Ctrl+L"
            showShortcutLabel: false
            checked: bar.viewHub.openPanel === "score"
            enabled: bar.viewHub.scoreAvailable
            disabledReason: qsTr("Aucun point à lire")
            onClicked: bar.viewHub.toggle("score")
        }
        }
    }
    Rectangle { anchors.bottom: parent.bottom; x: 12; width: parent.width - 24; height: 1; color: Theme.divider }
}
