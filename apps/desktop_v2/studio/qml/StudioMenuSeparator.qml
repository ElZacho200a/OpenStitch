// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtQuick.Controls as Controls
import "."

// Studio-styled MenuSeparator for use in StudioMenu.
Controls.MenuSeparator {
    id: studioMenuSeparator

    contentItem: Rectangle {
        implicitHeight: 1
        implicitWidth: 200
        color: Theme.divider
        anchors.leftMargin: Theme.gap
        anchors.rightMargin: Theme.gap
    }
}