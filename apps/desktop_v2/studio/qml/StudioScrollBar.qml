// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtQuick.Controls as Controls
import "."

// Studio-styled ScrollBar for consistent theming across all panels.
// Uses Theme colors and respects reducedMotion preference.
Controls.ScrollBar {
    id: studioScrollBar

    policy: Controls.ScrollBar.AsNeeded
    readonly property int thickness: Theme.densityScale < 0.9 ? 6 : 8

    // Track background - subtle, only visible when scrolling
    background: Rectangle {
        implicitWidth: studioScrollBar.thickness
        implicitHeight: studioScrollBar.thickness
        color: Theme.background
        opacity: studioScrollBar.pressed || studioScrollBar.hovered ? 0.3 : 0.15
        radius: studioScrollBar.thickness / 2
        Behavior on opacity {
            NumberAnimation { duration: Theme.feedbackFastMs; easing.type: Theme.easingType }
        }
    }

    // Thumb (handle). Same implicit size on both axes: the bar serves both orientations.
    contentItem: Rectangle {
        implicitWidth: studioScrollBar.thickness
        implicitHeight: studioScrollBar.thickness
        radius: studioScrollBar.thickness / 2
        color: Theme.accent
        opacity: studioScrollBar.pressed ? 1 : studioScrollBar.hovered ? 0.9 : 0.7
        border.color: Theme.accentPressed
        border.width: studioScrollBar.pressed ? 1 : 0
        Behavior on opacity {
            NumberAnimation { duration: Theme.feedbackFastMs; easing.type: Theme.easingType }
        }
    }

    // A ratio of the track (0 to 1), so the thumb stays grabbable on long lists.
    minimumSize: 0.08
}
