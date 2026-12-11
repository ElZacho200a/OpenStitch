// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtQuick.Layouts
import "."

Text {
    color: Theme.muted
    font.family: Theme.fontFamily
    font.pixelSize: Theme.captionSize
    font.weight: Theme.strongWeight
    font.letterSpacing: Theme.sectionLetterSpacing
    // Un titre long passe à la ligne au lieu d'élargir la colonne (voir StudioCheckBox).
    wrapMode: Text.WordWrap
    Layout.fillWidth: true
    Layout.maximumWidth: implicitWidth
}
