// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtQuick.Controls as Controls
import "."

// Studio-styled ScrollBar for consistent theming across all panels.
// Uses Theme colors and respects reducedMotion preference.
Controls.ScrollBar {
    id: studioScrollBar

    policy: Controls.ScrollBar.AsNeeded
    property int thickness: Theme.densityScale < 0.9 ? 6 : 8
    // Rien à faire défiler : ni piste ni poignée. Une poignée pleine hauteur n'apporte rien et
    // recouvrait le bord des panneaux (valeurs des curseurs, bobines de l'espace Points).
    readonly property bool needed: size < 1.0

    // Track background - subtle, only visible when scrolling
    background: Rectangle {
        implicitWidth: studioScrollBar.thickness
        implicitHeight: studioScrollBar.thickness
        visible: studioScrollBar.needed
        color: Theme.background
        opacity: studioScrollBar.pressed || studioScrollBar.hovered ? 0.3 : 0.15
        radius: studioScrollBar.thickness / 2
        Behavior on opacity {
            NumberAnimation { duration: Theme.feedbackFastMs; easing.type: Theme.easingType }
        }
    }

    // Thumb (handle). Same implicit size on both axes: the bar serves both orientations.
    // Neutre au repos (la couleur d'accent signale ce qui est actif, pas une barre de défilement),
    // accent au survol et à la prise.
    contentItem: Rectangle {
        implicitWidth: studioScrollBar.thickness
        implicitHeight: studioScrollBar.thickness
        visible: studioScrollBar.needed
        radius: studioScrollBar.thickness / 2
        color: studioScrollBar.pressed || studioScrollBar.hovered ? Theme.accent : Theme.outline
        opacity: studioScrollBar.pressed ? 1 : studioScrollBar.hovered ? 0.9 : 0.75
        border.color: Theme.accentPressed
        border.width: studioScrollBar.pressed ? 1 : 0
        Behavior on opacity {
            NumberAnimation { duration: Theme.feedbackFastMs; easing.type: Theme.easingType }
        }
    }

    // A ratio of the track (0 to 1), so the thumb stays grabbable on long lists.
    minimumSize: 0.08
}
