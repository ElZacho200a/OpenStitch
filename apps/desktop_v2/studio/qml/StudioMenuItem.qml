// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtQuick.Controls as Controls
import "."

// Studio-styled MenuItem for use in StudioMenu.
// Provides consistent theming with hover, pressed, disabled states.
Controls.MenuItem {
    id: studioMenuItem

    // Use Studio theme colors for all states
    contentItem: Text {
        text: studioMenuItem.text
        font.family: Theme.fontFamily
        font.pixelSize: Theme.bodySize
        // `accentInk` ne se lit que sur l'accent plein, pas sur le fond doux du survol.
        color: !studioMenuItem.enabled ? Theme.faint : studioMenuItem.pressed ? Theme.accentInk : Theme.foreground
        horizontalAlignment: Text.AlignLeft
        verticalAlignment: Text.AlignVCenter
        leftPadding: Theme.gap
        rightPadding: Theme.gap
        topPadding: 6
        bottomPadding: 6
        elide: Text.ElideRight
    }

    background: Rectangle {
        color: studioMenuItem.pressed ? Theme.accent : studioMenuItem.hovered || studioMenuItem.highlighted ? Theme.accentSoft : "transparent"
        border.color: "transparent"
        radius: Theme.radius
    }

    // Minimum height for touch targets
    implicitHeight: Math.max(Theme.controlHeight, contentItem.implicitHeight + 12)

    // Icon support (if needed later)
    // icon.source: studioMenuItem.icon
}