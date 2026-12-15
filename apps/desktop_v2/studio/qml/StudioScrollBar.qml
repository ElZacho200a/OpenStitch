// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtQuick.Controls as Controls
import "."

// Studio-styled ScrollBar for consistent theming across all panels.
// Uses Theme colors and respects reducedMotion preference.
Controls.ScrollBar {
    id: studioScrollBar

    policy: Controls.ScrollBar.AsNeeded

    // Track background - subtle, only visible when scrolling
    background: Rectangle {
        implicitWidth: Theme.densityScale < 0.9 ? 6 : 8
        color: Theme.background
        opacity: studioScrollBar.pressed || studioScrollBar.hovered ? 0.3 : 0.15
        radius: width / 2
        Behavior on opacity {
            NumberAnimation { duration: Theme.feedbackFastMs; easing.type: Theme.easingType }
        }
    }

    // Thumb (handle) - accent color, rounded
    contentItem: Rectangle {
        implicitWidth: Theme.densityScale < 0.9 ? 6 : 8
        implicitHeight: 30
        radius: width / 2
        color: Theme.accent
        opacity: studioScrollBar.pressed ? 1 : studioScrollBar.hovered ? 0.9 : 0.7
        border.color: Theme.accentPressed
        border.width: studioScrollBar.pressed ? 1 : 0
        Behavior on opacity {
            NumberAnimation { duration: Theme.feedbackFastMs; easing.type: Theme.easingType }
        }
        Behavior on y {
            NumberAnimation {
                duration: Theme.reducedMotion ? 0 : 100
                easing.type: Theme.easingType
            }
        }
    }

    // No horizontal scrollbar styling needed for now (vertical only in panels)
    // But we can add it if needed

    // Ensure minimum size for touch
    minimumSize: Theme.densityScale < 0.9 ? 6 : 8
}
