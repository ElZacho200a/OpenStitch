// SPDX-License-Identifier: Apache-2.0
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import "."

Controls.Popup {
    id: menu
    objectName: "textFontMenu"
    property var controller: null
    property string sample: ""
    property var allFonts: []
    property var favorites: []
    property var recent: []
    signal selected(string path, int face)
    signal importRequested()
    parent: Controls.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(460, parent ? parent.width - 24 : 460)
    height: Math.min(440, parent ? parent.height - 24 : 440)
    modal: true
    focus: true
    padding: 12
    background: StudioPopupBackground {}

    function pick(font) {
        recent = [font.key].concat(recent.filter(key => key !== font.key)).slice(0, 12)
        close()
        selected(font.path, font.face)
    }

    onAboutToShow: {
        search.text = ""
        category.currentIndex = 0
        allFonts = controller ? controller.textFonts() : []
    }
    onOpened: search.forceActiveFocus()

    contentItem: ColumnLayout {
        spacing: 8
        RowLayout {
            Layout.fillWidth: true
            StudioTextField {
                id: search
                objectName: "textFontSearch"
                Layout.fillWidth: true
                placeholderText: qsTr("Rechercher une police")
                Keys.onDownPressed: {
                    if (list.count) {
                        list.currentIndex = 0
                        list.forceActiveFocus()
                    }
                }
            }
            StudioButton {
                text: qsTr("Importer…")
                tooltip: qsTr("Police .ttf, .otf ou .osfont, ou le fichier font.json d'une police Ink/Stitch")
                onClicked: {
                    menu.close()
                    menu.importRequested()
                }
            }
        }
        StudioComboBox {
            id: category
            Layout.fillWidth: true
            Accessible.name: qsTr("Filtrer les polices")
            model: [qsTr("Toutes les polices"), qsTr("Intégrées"), qsTr("Système"),
                    qsTr("Favoris"), qsTr("Récentes"), qsTr("Polices de broderie")]
        }
        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            keyNavigationEnabled: true
            spacing: 3
            model: {
                const needle = search.text.trim().toLocaleLowerCase()
                return menu.allFonts.filter(font => {
                    if (needle && !font.name.toLocaleLowerCase().includes(needle))
                        return false
                    switch (category.currentIndex) {
                    case 1: return font.bundled
                    case 2: return !font.bundled && !font.stitched
                    case 3: return menu.favorites.includes(font.key)
                    case 4: return menu.recent.includes(font.key)
                    case 5: return font.stitched
                    default: return true
                    }
                }).sort((a, b) => category.currentIndex === 4
                        ? menu.recent.indexOf(a.key) - menu.recent.indexOf(b.key)
                        : a.stitched !== b.stitched ? (a.stitched ? -1 : 1)
                        : a.bundled === b.bundled ? a.name.localeCompare(b.name) : a.bundled ? -1 : 1)
            }
            Keys.onReturnPressed: if (currentIndex >= 0) menu.pick(model[currentIndex])
            Controls.ScrollBar.vertical: StudioScrollBar {}
            delegate: RowLayout {
                id: row
                required property var modelData
                required property int index
                width: list.width - 12
                spacing: 5
                StudioButton {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 50
                    Accessible.name: row.modelData.name
                    emphasized: row.index === list.currentIndex
                    onClicked: menu.pick(row.modelData)
                    contentItem: Column {
                        spacing: 1
                        Text {
                            width: parent.width
                            text: menu.sample.split("\n")[0]
                            elide: Text.ElideRight
                            color: Theme.foreground
                            // Une police de broderie n'est pas une police d'écran : l'aperçu exact
                            // est celui du canevas.
                            font.family: row.modelData.stitched ? Qt.application.font.family
                                                                : row.modelData.family
                            font.bold: /bold|gras/i.test(row.modelData.style)
                            font.italic: /italic|italique|oblique/i.test(row.modelData.style)
                            font.pixelSize: Theme.bodySize
                        }
                        StudioLabel {
                            width: parent.width
                            text: row.modelData.detail
                                  ? row.modelData.name + " — " + row.modelData.detail
                                  : row.modelData.name
                            elide: Text.ElideRight
                        }
                    }
                }
                StudioButton {
                    Layout.preferredWidth: 38
                    Layout.preferredHeight: 38
                    readonly property bool favorite: menu.favorites.includes(row.modelData.key)
                    text: favorite ? "★" : "☆"
                    Accessible.name: favorite ? qsTr("Retirer des favoris") : qsTr("Ajouter aux favoris")
                    tooltip: Accessible.name
                    onClicked: {
                        menu.favorites = favorite
                            ? menu.favorites.filter(key => key !== row.modelData.key)
                            : menu.favorites.concat(row.modelData.key)
                    }
                }
            }
        }
        StudioLabel {
            Layout.fillWidth: true
            visible: list.count === 0
            text: qsTr("Aucune police ne correspond à la recherche.")
        }
    }
}
