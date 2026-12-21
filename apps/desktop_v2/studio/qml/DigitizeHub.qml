// SPDX-License-Identifier: Apache-2.0
import QtQuick
import "."

// Hub « numérisation avancée » (satin, retouche des points, tirage, appliqué, script) : UN
// panneau à la fois, posé sur le bord droit du canevas. Les boutons et les gestes ne sont plus
// flottants : l'espace « Points » les porte dans sa barre de panneaux et sa barre d'options
// (`toolbarVisible: false`). Inerte si l'hôte ne fournit pas les adaptateurs.
Item {
    id: hub
    objectName: "digitizeHub"
    property string openPanel: ""
    signal guidedTraceRequested()
    signal fillGuideTraceRequested()
    // Vrai : le hub dessine sa propre barre de boutons (usage historique). L'espace « Points » la
    // remplace par ses barres et la met à faux.
    property bool toolbarVisible: true
    readonly property bool ready: loader.status === Loader.Ready
    function toggle(name) { openPanel = openPanel === name ? "" : name }

    Loader {
        id: loader
        anchors.fill: parent
        active: typeof satin !== "undefined" && typeof pointEdit !== "undefined"
        sourceComponent: Item {
            Loader {
                active: hub.toolbarVisible
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.margins: 10
                anchors.leftMargin: 44
                sourceComponent: Row {
                    objectName: "digitizeToolbar"
                    spacing: 4
                    StudioButton { objectName: "satinPanelButton"; text: qsTr("Satin"); checkable: true; checked: hub.openPanel === "satin"; onClicked: hub.toggle("satin") }
                    StudioButton { objectName: "pointEditPanelButton"; text: qsTr("Points"); checkable: true; checked: hub.openPanel === "points"; onClicked: hub.toggle("points") }
                    StudioButton { objectName: "pullPanelButton"; visible: typeof pull !== "undefined"; text: qsTr("Tirage"); checkable: true; checked: hub.openPanel === "pull"; onClicked: hub.toggle("pull") }
                    StudioButton { objectName: "fixPanelButton"; visible: typeof fix !== "undefined"; text: qsTr("Corriger"); checkable: true; checked: hub.openPanel === "fix"; onClicked: hub.toggle("fix") }
                    StudioButton { objectName: "appliquePanelButton"; visible: typeof applique !== "undefined"; text: qsTr("Appliqué"); checkable: true; checked: hub.openPanel === "applique"; onClicked: hub.toggle("applique") }
                    StudioButton { objectName: "scriptPanelButton"; visible: typeof selectionScript !== "undefined"; text: qsTr("Script"); checkable: true; checked: hub.openPanel === "script"; onClicked: hub.toggle("script") }
                }
            }
            Loader {
                active: hub.toolbarVisible && typeof digitizer !== "undefined"
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.bottomMargin: 76
                anchors.leftMargin: 44
                sourceComponent: Row {
                    objectName: "gestureToolbar"
                    spacing: 4
                    Repeater {
                        model: [["points", qsTr("Geste points")], ["satin", qsTr("Geste satin")],
                                ["guide", qsTr("Guide")], ["break", qsTr("Rupture")], ["rungs", qsTr("Barreaux")]]
                        StudioButton {
                            objectName: "gesture_" + modelData[0]
                            text: modelData[1]
                            checkable: true
                            checked: typeof digitizer !== "undefined" && digitizer.mode === modelData[0]
                            onClicked: digitizer.mode = checked ? modelData[0] : ""
                        }
                    }
                }
            }
            Item {
                id: drawer
                objectName: "digitizeDrawer"
                readonly property bool opened: hub.openPanel !== ""
                visible: opened || opacity > 0
                enabled: opened
                opacity: opened ? 1 : 0
                scale: opened ? 1 : 0.98
                transformOrigin: Item.Right
                Behavior on opacity { NumberAnimation { duration: Theme.feedbackSlowMs; easing.type: Easing.OutCubic } }
                Behavior on scale { NumberAnimation { duration: Theme.feedbackSlowMs; easing.type: Easing.OutCubic } }
                // Hauteur du contenu du panneau ouvert, plafonnée à l'espace libre : un tiroir
                // pleine hauteur pour trois boutons laissait un grand pavé vide sur le canevas.
                // Le Script garde toute la hauteur (éditeur et aperçu défilants).
                readonly property real availableHeight: parent.height - y - (hub.toolbarVisible ? 70 : 12)
                readonly property var activePanel: hub.openPanel === "satin" ? satinPanel
                                                 : hub.openPanel === "points" ? pointEditPanel
                                                 : hub.openPanel === "pull" ? pullPanel
                                                 : hub.openPanel === "applique" ? appliquePanel
                                                 : hub.openPanel === "fix" ? fixPanel : null
                y: hub.toolbarVisible ? 54 : 12
                height: activePanel ? Math.min(availableHeight, Math.max(120, activePanel.preferredHeight))
                                    : availableHeight
                // Barre d'outils historique : à gauche. Espace « Points » : bord droit, comme
                // le tiroir de la Vue (jamais deux tiroirs ouverts : le hub frère se ferme).
                x: hub.toolbarVisible ? 44 : parent.width - width - 12
                width: Math.min(hub.openPanel === "satin" && satinPanel.compactPresentation ? 240 : 340,
                                parent.width - (hub.toolbarVisible ? 90 : 24))
                SatinPanel {
                    id: satinPanel
                    anchors.fill: parent
                    visible: hub.openPanel === "satin"
                    controller: satin
                    onGuidedTraceRequested: hub.guidedTraceRequested()
                    onFillGuideTraceRequested: hub.fillGuideTraceRequested()
                }
                PointEditPanel { id: pointEditPanel; anchors.fill: parent; visible: hub.openPanel === "points"; controller: pointEdit }
                PullPanel { id: pullPanel; anchors.fill: parent; visible: hub.openPanel === "pull"; controller: typeof pull !== "undefined" ? pull : null }
                AppliquePanel { id: appliquePanel; anchors.fill: parent; visible: hub.openPanel === "applique"; controller: typeof applique !== "undefined" ? applique : null }
                FixPanel { id: fixPanel; anchors.fill: parent; visible: hub.openPanel === "fix"; controller: typeof fix !== "undefined" ? fix : null }
                ScriptPanel { anchors.fill: parent; visible: hub.openPanel === "script"; controller: typeof selectionScript !== "undefined" ? selectionScript : null }
            }
        }
    }
}
