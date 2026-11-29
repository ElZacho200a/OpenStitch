// SPDX-License-Identifier: Apache-2.0
// Zone de texte multiligne themed by Theme (éditeur de script, sortie en lecture seule).
// `code` : police à chasse fixe et aucun retour à la ligne automatique (indentation Python).
import QtQuick
import QtQuick.Controls as Controls
import "."

Controls.TextArea {
    id: control
    property bool code: false
    // Faux : pas de fond propre (l'appelant fournit le cadre, ex. éditeur dans un ScrollView).
    property bool framed: true

    hoverEnabled: true
    selectByMouse: true
    persistentSelection: true
    wrapMode: code ? TextEdit.NoWrap : TextEdit.Wrap
    color: !enabled ? Theme.faint : readOnly ? Theme.muted : Theme.foreground
    placeholderTextColor: Theme.faint
    selectionColor: Theme.accentSoft
    selectedTextColor: Theme.foreground
    font.family: code ? "Consolas" : Theme.fontFamily
    font.pixelSize: Theme.smallSize
    Accessible.role: Accessible.EditableText

    background: Rectangle {
        visible: control.framed
        color: control.readOnly ? Theme.raised : Theme.surface
        radius: Theme.radius
        border.width: control.readOnly ? 0 : Theme.borderWidth
        border.color: control.activeFocus ? Theme.focus : Theme.border
    }
}
