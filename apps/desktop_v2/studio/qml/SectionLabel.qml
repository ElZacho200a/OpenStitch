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
    // Faux : une seule ligne, comme avant (panneaux dont la hauteur est comptée au pixel près).
    property bool wrapLabel: true
    wrapMode: wrapLabel ? Text.WordWrap : Text.NoWrap
    Layout.fillWidth: wrapLabel
    Layout.maximumWidth: wrapLabel ? implicitWidth : Number.POSITIVE_INFINITY
}
