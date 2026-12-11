// SPDX-License-Identifier: Apache-2.0
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import "."

// SEG-PALETTE-01 : la palette de la segmentation en UNE grille — couleurs épinglées (gardées
// telles quelles) puis couleurs automatiques de l'aperçu, qu'on épingle d'un clic. Aucune logique :
// le brouillon et la pipette sont dans `imageTools`.
ColumnLayout {
    id: root
    objectName: "segmentationPalette"
    spacing: 6
    property bool guided: true // faux : zones de fondu, la palette ne s'applique pas

    readonly property var pinned: imageTools.paletteReferences
    readonly property var automatic: imageTools.previewColors.filter(
        colour => !root.pinned.some(r => r.rgb === colour))

    SectionLabel { text: qsTr("PALETTE") }
    Text {
        objectName: "paletteCounter"
        Layout.fillWidth: true
        text: !root.guided ? qsTr("Indisponible avec les zones de fondu ; les épingles sont conservées.")
              : root.pinned.length === 0 ? qsTr("Toutes les couleurs sont automatiques. Prélevez ou épinglez celles à garder.")
              : qsTr("%1 épinglée(s) · %2 automatique(s) au plus").arg(root.pinned.length)
                    .arg(imageTools.paletteMaxColors - root.pinned.length)
        wrapMode: Text.WordWrap
        color: Theme.muted; font.pixelSize: Theme.smallSize; font.family: Theme.fontFamily
    }
    Flow {
        Layout.fillWidth: true
        spacing: 6
        enabled: root.guided
        Repeater {
            model: root.pinned
            StudioButton {
                id: pinnedChip
                required property var modelData
                required property int index
                objectName: "palettePinned_" + index
                iconName: "lock"
                text: modelData.rgb
                textSize: Theme.smallSize
                active: true
                tooltip: qsTr("Libérer %1 : la couleur redevient automatique").arg(modelData.rgb)
                Accessible.name: qsTr("Couleur épinglée %1, libérer").arg(modelData.rgb)
                onClicked: imageTools.removeReference(pinnedChip.modelData.id)
                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 5
                    color: pinnedChip.modelData.rgb
                    border.color: Theme.divider
                }
            }
        }
        Repeater {
            model: root.automatic
            StudioButton {
                id: autoChip
                required property string modelData
                required property int index
                objectName: "paletteAuto_" + index
                text: modelData
                textSize: Theme.smallSize
                quiet: true
                tooltip: qsTr("Épingler %1").arg(modelData)
                Accessible.name: qsTr("Couleur automatique %1, épingler").arg(modelData)
                enabled: root.pinned.length < imageTools.paletteMaxColors
                onClicked: imageTools.pinColor(autoChip.modelData)
                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 5
                    color: autoChip.modelData
                    border.color: Theme.divider
                }
            }
        }
    }
    Flow {
        Layout.fillWidth: true
        spacing: 6
        StudioButton {
            objectName: "palettePick"
            iconName: "eyedropper"
            text: qsTr("Prélever sur l'image")
            checkable: true
            checked: imageTools.palettePicking
            enabled: root.guided && imageTools.hasImage
            tooltip: qsTr("Cliquez sur l'image pour épingler des couleurs ; Échap pour terminer")
            onClicked: {
                imageTools.palettePicking = !imageTools.palettePicking
                checked = Qt.binding(() => imageTools.palettePicking)
            }
        }
        StudioButton {
            objectName: "paletteUndo"
            visible: imageTools.paletteCanUndo
            quiet: true
            text: qsTr("Annuler le prélèvement")
            onClicked: imageTools.undoPaletteChange()
        }
        StudioButton {
            objectName: "paletteClear"
            visible: root.pinned.length > 0
            quiet: true
            text: qsTr("Tout libérer")
            onClicked: imageTools.clearReferences()
        }
    }
    Text {
        objectName: "paletteMessage"
        Layout.fillWidth: true
        visible: text.length > 0
        text: imageTools.paletteMessage
        wrapMode: Text.WordWrap
        color: imageTools.palettePending.length > 0 ? Theme.accent : Theme.muted
        font.pixelSize: Theme.smallSize; font.family: Theme.fontFamily
    }
    Flow {
        Layout.fillWidth: true
        spacing: 6
        visible: imageTools.palettePending.length > 0
        StudioButton {
            objectName: "paletteKeepSeparate"
            visible: imageTools.palettePending === "near"
            text: qsTr("Garder à part")
            onClicked: imageTools.resolvePick("separate")
        }
        StudioButton {
            objectName: "paletteAttach"
            visible: imageTools.palettePending === "near"
            text: qsTr("Rattacher")
            onClicked: imageTools.resolvePick("attach")
        }
        StudioButton {
            objectName: "paletteGrow"
            visible: imageTools.palettePending === "full"
            enabled: imageTools.paletteMaxColors < 64
            text: qsTr("Augmenter le maximum")
            onClicked: imageTools.resolvePick("grow")
        }
        StudioButton {
            objectName: "paletteReplace"
            visible: imageTools.palettePending === "full"
            text: qsTr("Remplacer la plus proche")
            onClicked: imageTools.resolvePick("replace")
        }
        StudioButton {
            objectName: "paletteDismiss"
            quiet: true
            text: qsTr("Ignorer")
            onClicked: imageTools.resolvePick("cancel")
        }
    }
}
