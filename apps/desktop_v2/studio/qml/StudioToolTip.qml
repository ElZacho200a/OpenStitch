// SPDX-License-Identifier: Apache-2.0
// Tooltip child of a hoverable control. Also expose help to keyboard users.
import QtQuick
import QtQuick.Controls as Controls
import "."

Controls.ToolTip {
    id: tip
    // Focus clavier seulement (visualFocus) : après un clic souris, l'infobulle ne reste pas collée.
    readonly property bool keyboardFocused: parent && (parent.visualFocus !== undefined
                                                         ? parent.visualFocus === true
                                                         : parent.activeFocus === true)
    visible: parent && (parent.hovered === true || keyboardFocused) && text.length > 0
    delay: keyboardFocused ? 0 : 600
    padding: 6
    readonly property var themeStyle: Theme.style("tooltip", "default", "normal")
    contentItem: Text {
        text: tip.text
        color: tip.themeStyle.text !== undefined ? tip.themeStyle.text : Theme.foreground
        font.family: Theme.fontFamily
        font.pixelSize: Theme.smallSize
        wrapMode: Text.WordWrap
    }
    background: ThemedSurface {
        themeStyle: tip.themeStyle
        fill: Theme.raised
        radius: Theme.radius
        borderWidth: 1
        border: Theme.border
        animated: false
    }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.feedbackFastMs }
    }
}
