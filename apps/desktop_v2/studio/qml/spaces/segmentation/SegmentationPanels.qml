// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import "../.."

// Panneaux de l'espace « Segmentation » : les sections existantes (segmentation couleur, édition
// des régions, IA) instanciées directement, sans PreparePanel. Aucune logique ici : tout passe
// par imageTools / regionTools (RegionController, une étape d'annulation par geste).
Item {
    id: panel
    objectName: "segmentationPanels"
    property int tab: 0
    signal showDrawing() // le dessin IA est prêt : l'espace hôte montre la broderie
    // Réglages courants de la segmentation (utilisés par l'action « Segmenter l'image »).
    readonly property var segmentationOptions: segSection.options
    readonly property var tabLabels: [qsTr("Segmentation"), qsTr("Régions"), qsTr("IA")]
    // L'aperçu de segmentation remplace les régions sur le canevas : hors de son onglet, il
    // masquerait les régions que l'on retouche (clics et pinceau porteraient sur une image qui
    // n'est pas le document).
    onTabChanged: {
        // Aussi pendant le calcul : un aperçu fini après le changement d'onglet réapparaîtrait.
        if (tab !== 0 && typeof imageTools !== "undefined")
            imageTools.cancelSegmentationPreview()
    }
    // Carte/bordure fournies par DockPanel (segmentationPanelsDock, SegmentationSpace.qml) : ce
    // composant n'est plus utilisé nu ailleurs, pas besoin de son propre habillage.

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 8
        spacing: 6
        StudioComboBox {
            objectName: "segmentationLayerSelector"
            enabled: !studio.busy
            Layout.fillWidth: true
            readonly property bool ready: typeof imageTools !== "undefined"
            // Un seul calque : rien à choisir (même règle que l'espace Vecteurs).
            visible: ready && imageTools.imageLayers.length > 1
            model: ready ? imageTools.imageLayers : []
            currentIndex: ready ? imageTools.imageLayerIndex : -1
            Accessible.name: qsTr("Calque à segmenter")
            onActivated: index => imageTools.selectImageLayer(index)
        }
        Row {
            spacing: 4
            Repeater {
                model: panel.tabLabels
                delegate: StudioButton {
                    required property string modelData
                    required property int index
                    objectName: "segmentationTab_" + index
                    text: modelData
                    checkable: true
                    checked: panel.tab === index
                    onClicked: panel.tab = index
                }
            }
        }
        Controls.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true
            Item {
                width: parent.width
                implicitHeight: pages.implicitHeight
                StackLayout {
                    id: pages
                    width: parent.width - 4
                    currentIndex: panel.tab
                    SegmentationSection { id: segSection; Layout.fillWidth: true; Layout.alignment: Qt.AlignTop }
                    RegionTools {
                        Layout.fillWidth: true
                        Layout.alignment: Qt.AlignTop
                        // Re-segmenting must use the same live values as Preview/Apply.
                        segmentationOptions: panel.segmentationOptions
                    }
                    AiSection {
                        Layout.fillWidth: true
                        Layout.alignment: Qt.AlignTop
                        onShowDrawing: panel.showDrawing()
                    }
                }
            }
        }
    }
}
