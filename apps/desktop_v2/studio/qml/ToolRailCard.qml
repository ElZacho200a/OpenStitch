// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtQuick.Controls as Controls
import "."

// Carte de la barre latérale d'outils, commune aux quatre espaces. Fenêtre basse : la barre défile
// dans sa carte (barre de défilement fine, hors des boutons) au lieu de déborder sur la barre
// d'état ; « Ajuster » reste ainsi atteignable partout. L'espace pose la barre comme enfant et
// fixe `availableHeight` (hauteur dont la carte dispose).
StudioCard {
    id: card
    default property alias railContent: holder.data
    property real availableHeight: 10000
    property alias scrollObjectName: scroll.objectName
    readonly property Item rail: holder.children.length > 0 ? holder.children[0] : null
    readonly property bool scrolling: scroll.interactive

    implicitWidth: Theme.controlHeight + 16
    implicitHeight: Math.min((rail ? rail.implicitHeight : 0) + 16, availableHeight)

    Flickable {
        id: scroll
        anchors.fill: parent
        anchors.topMargin: 8
        anchors.bottomMargin: 8
        clip: true
        contentWidth: width
        contentHeight: holder.height
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height + 0.5
        Controls.ScrollBar.vertical: StudioScrollBar {
            thickness: 4
            policy: scroll.interactive ? Controls.ScrollBar.AlwaysOn : Controls.ScrollBar.AlwaysOff
        }
        Item {
            id: holder
            width: scroll.width
            height: card.rail ? card.rail.implicitHeight : 0
        }
    }
}
