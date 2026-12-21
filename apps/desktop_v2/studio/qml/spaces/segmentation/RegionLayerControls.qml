// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import "../.."

// Réglages d'affichage SEULS de la couche « regions » : image dessous, opacité, contours, et le
// résumé région(s)/sélection. Aucune action ici (« Segmenter l'image », « Mettre à jour les
// formes ») : elles vivent uniquement dans le panneau de droite (onglets Segmentation/Régions),
// pour qu'une même intention n'ait plus qu'un seul déclencheur à l'écran (audit UX panneaux
// Segmentation). Vue seule : rien ici ne modifie le document.
Rectangle {
    id: controls
    objectName: "regionLayerControls"
    required property var seg
    property alias showSource: sourceSwitch.checked
    property alias showRegions: regionsSwitch.checked
    // Fenêtre basse : la carte démarre repliée sur son résumé (dépliée, elle couvrait la moitié de
    // l'image à 1000 × 640). Le chevron la déplie ; le choix de l'utilisateur prime ensuite.
    property bool lowSpace: false
    property bool expanded: !lowSpace
    color: Theme.panel
    border.color: Theme.divider
    radius: Theme.cardRadius
    implicitWidth: 220
    implicitHeight: column.implicitHeight + 24

    // L'aperçu en direct recouvre les régions du document : régler leur affichage le ferme,
    // sinon le réglage semble sans effet.
    function showDocument() {
        if (typeof imageTools !== "undefined" && imageTools && imageTools.segPreviewActive)
            imageTools.cancelSegmentationPreview()
    }

    ColumnLayout {
        id: column
        anchors.fill: parent
        anchors.margins: 12
        spacing: 6
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Text {
                objectName: "segmentationSummary"
                Layout.fillWidth: true
                text: !controls.seg.hasSegmentation ? qsTr("Pas encore de segmentation")
                      : controls.seg.selectedCount > 0
                        ? qsTr("Document : %1 régions · %2 sélectionnée%3").arg(controls.seg.regionCount)
                              .arg(controls.seg.selectedCount).arg(controls.seg.selectedCount > 1 ? "s" : "")
                        : qsTr("Document : %1 régions").arg(controls.seg.regionCount)
                color: Theme.foreground
                font.family: Theme.fontFamily
                font.pixelSize: Theme.bodySize
                wrapMode: Text.WordWrap
            }
            StudioButton {
                objectName: "regionLayerToggle"
                quiet: true
                iconName: "chevron"
                // La carte est posée en bas : elle se déplie vers le haut, se replie vers le bas.
                iconRotation: controls.expanded ? 90 : -90
                tooltip: controls.expanded ? qsTr("Replier l'affichage des régions") : qsTr("Afficher les réglages des régions")
                Accessible.name: tooltip
                onClicked: controls.expanded = !controls.expanded
            }
        }
        StudioSwitch {
            id: sourceSwitch
            visible: controls.expanded
            objectName: "regionLayerSource"
            text: qsTr("Image dessous")
            checked: true
        }
        StudioSwitch {
            id: regionsSwitch
            objectName: "regionLayerRegions"
            text: qsTr("Régions")
            visible: controls.expanded
            checked: true
            onToggled: controls.showDocument()
        }
        RowLayout {
            Layout.fillWidth: true
            visible: controls.expanded
            enabled: regionsSwitch.checked
            Text {
                text: qsTr("Opacité")
                color: Theme.muted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.smallSize
            }
            StudioSlider {
                objectName: "regionLayerOpacity"
                Layout.fillWidth: true
                from: 0.1
                to: 1.0
                value: controls.seg.opacity
                onMoved: {
                    controls.showDocument()
                    controls.seg.opacity = value
                }
            }
        }
        StudioSwitch {
            objectName: "regionLayerContours"
            text: qsTr("Contours")
            visible: controls.expanded
            enabled: regionsSwitch.checked
            checked: controls.seg.contours
            onToggled: {
                controls.showDocument()
                controls.seg.contours = checked
            }
        }
        // Filtre par couleur : cliquer une pastille masque ou réaffiche ses régions.
        Flow {
            objectName: "regionColorFilter"
            Layout.fillWidth: true
            spacing: 4
            enabled: regionsSwitch.checked
            visible: controls.expanded && controls.seg.hasSegmentation
            Repeater {
                model: controls.seg.colors
                delegate: Controls.AbstractButton {
                    id: swatch
                    required property var modelData
                    objectName: "regionColor" + modelData.color
                    implicitWidth: 24
                    implicitHeight: 24
                    focusPolicy: Qt.StrongFocus
                    Accessible.name: (modelData.shown ? qsTr("Masquer la couleur %1 (%2 régions)")
                                                      : qsTr("Afficher la couleur %1 (%2 régions)"))
                                     .arg(modelData.color).arg(modelData.count)
                    StudioToolTip { text: swatch.Accessible.name; visible: swatch.hovered }
                    onClicked: {
                        controls.showDocument()
                        controls.seg.toggleColor(modelData.rgb)
                    }
                    background: Rectangle {
                        radius: Theme.radius
                        color: swatch.modelData.shown ? swatch.modelData.color : "transparent"
                        border.width: swatch.activeFocus ? 2 : 1
                        border.color: swatch.activeFocus ? Theme.accent
                                      : swatch.modelData.shown ? Theme.outline : swatch.modelData.color
                    }
                    contentItem: Text {
                        text: swatch.modelData.shown ? "" : "✕"
                        color: Theme.muted
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }
        }
        // Plage d'aire affichée ; 0 = pas de borne.
        GridLayout {
            Layout.fillWidth: true
            columns: 2
            enabled: regionsSwitch.checked
            visible: controls.expanded && controls.seg.hasSegmentation
            Text {
                text: qsTr("Aire min (mm²)")
                color: Theme.muted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.smallSize
            }
            StudioSpinBox {
                objectName: "regionMinArea"
                Layout.fillWidth: true
                from: 0
                to: 1000000
                editable: true
                value: controls.seg.minArea
                onValueModified: {
                    controls.showDocument()
                    controls.seg.minArea = value
                }
                Accessible.name: qsTr("Aire minimale affichée en mm², 0 pour aucune")
            }
            Text {
                text: qsTr("Aire max (mm²)")
                color: Theme.muted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.smallSize
            }
            StudioSpinBox {
                objectName: "regionMaxArea"
                Layout.fillWidth: true
                from: 0
                to: 1000000
                editable: true
                value: controls.seg.maxArea
                onValueModified: {
                    controls.showDocument()
                    controls.seg.maxArea = value
                }
                Accessible.name: qsTr("Aire maximale affichée en mm², 0 pour aucune")
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: controls.seg.hiddenCount > 0
            Text {
                objectName: "regionHiddenCount"
                Layout.fillWidth: true
                text: controls.seg.hiddenCount > 1 ? qsTr("%1 régions masquées").arg(controls.seg.hiddenCount) : qsTr("1 région masquée")
                wrapMode: Text.WordWrap
                color: Theme.muted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.smallSize
            }
            StudioButton {
                objectName: "regionFilterReset"
                text: qsTr("Tout afficher")
                onClicked: controls.seg.resetFilter()
            }
        }
    }
}
