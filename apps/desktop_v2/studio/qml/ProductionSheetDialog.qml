// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import OpenStitch.Studio 1.0
import "."

// Fiche de production lisible dans l'application : les pages du PDF, peintes par le même code
// (`productionSheet`, ProductionSheetController). Chargée à la première ouverture par FilePanel.
Item {
    id: root
    signal exportRequested()
    function open() { dialog.open() }

    Controls.Popup {
        id: dialog
        objectName: "productionSheetDialog"
        readonly property var sheet: productionSheet
        readonly property bool hasPages: sheet.pageCount > 0

        // Largeur d'une page A4 à 100 % (96 points par pouce).
        readonly property real naturalWidth: 794
        readonly property real fitScale: Math.max(0.4, Math.min(1.25, (flick.width - 40) / naturalWidth))
        property real zoom: 0 // 0 : ajusté à la largeur
        readonly property real pageScale: zoom > 0 ? zoom : fitScale

        // Change l'échelle en gardant au centre ce qui y était.
        function zoomTo(scale) {
            const cx = (flick.contentX + flick.width / 2) / flick.contentWidth
            const cy = (flick.contentY + flick.height / 2) / flick.contentHeight
            zoom = scale > 0 ? Math.max(0.4, Math.min(3, scale)) : 0
            flick.contentX = Math.max(0, Math.min(flick.contentWidth - flick.width, cx * flick.contentWidth - flick.width / 2))
            flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, cy * flick.contentHeight - flick.height / 2))
        }
        function scrollBy(dy) {
            flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY + dy))
        }

        modal: true
        focus: true
        closePolicy: Controls.Popup.CloseOnEscape
        parent: Controls.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(980, parent ? parent.width - 32 : 980)
        height: parent ? parent.height - 32 : 700
        padding: 14
        background: StudioPopupBackground { }
        enter: StudioPopupEnter { }
        exit: StudioPopupExit { }
        onAboutToShow: {
            zoom = 0
            flick.contentY = 0
            sheet.active = true
        }
        onOpened: flick.forceActiveFocus()
        onHasPagesChanged: if (hasPages && opened) flick.forceActiveFocus()
        onClosed: sheet.active = false

        contentItem: ColumnLayout {
            spacing: 10
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                StudioLabel {
                    role: "heading"
                    text: qsTr("Fiche de production")
                    wrapMode: Text.NoWrap
                    Accessible.role: Accessible.Heading
                }
                StudioLabel {
                    objectName: "sheetUpdating"
                    Layout.fillWidth: true
                    Layout.leftMargin: 8
                    wrapMode: Text.NoWrap
                    elide: Text.ElideRight
                    text: dialog.sheet.busy && dialog.hasPages ? qsTr("Mise à jour…") : ""
                }
                StudioButton {
                    objectName: "sheetZoomOut"
                    iconName: "minus"
                    quiet: true
                    enabled: dialog.hasPages && dialog.pageScale > 0.4
                    tooltip: qsTr("Réduire (Ctrl + molette)")
                    onClicked: dialog.zoomTo(dialog.pageScale / 1.25)
                }
                StudioLabel {
                    objectName: "sheetZoomValue"
                    Layout.preferredWidth: 44
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("%1 %").arg(Math.round(dialog.pageScale * 100))
                }
                StudioButton {
                    objectName: "sheetZoomIn"
                    iconName: "plus"
                    quiet: true
                    enabled: dialog.hasPages && dialog.pageScale < 3
                    tooltip: qsTr("Agrandir (Ctrl + molette)")
                    onClicked: dialog.zoomTo(dialog.pageScale * 1.25)
                }
                StudioButton {
                    objectName: "sheetZoomFit"
                    iconName: "fit"
                    quiet: true
                    enabled: dialog.hasPages
                    active: dialog.zoom === 0
                    tooltip: qsTr("Ajuster à la largeur")
                    onClicked: dialog.zoomTo(0)
                }
                StudioButton {
                    objectName: "sheetExportPdf"
                    Layout.leftMargin: 8
                    text: qsTr("Exporter en PDF…")
                    iconName: "save"
                    emphasized: true
                    enabled: dialog.hasPages
                    disabledReason: qsTr("Rien à exporter pour le moment")
                    onClicked: root.exportRequested()
                }
                StudioButton {
                    objectName: "sheetClose"
                    iconName: "close"
                    quiet: true
                    tooltip: qsTr("Fermer (Échap)")
                    onClicked: dialog.close()
                }
            }
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: Theme.background
                radius: Theme.radius
                border.width: flick.activeFocus ? Theme.borderWidth : 0
                border.color: Theme.outline

                Flickable {
                    id: flick
                    objectName: "sheetFlick"
                    // Les flèches font défiler la fiche ; elles ne déplacent pas la sélection. Toujours
                    // visible, même sans page : un élément caché ne reçoit pas le clavier, qui
                    // resterait alors sur la broderie derrière la fiche.
                    readonly property bool ownsKeyboard: true
                    anchors.fill: parent
                    anchors.margins: 1
                    clip: true
                    activeFocusOnTab: true
                    boundsBehavior: Flickable.StopAtBounds
                    contentWidth: Math.max(width, pages.width + 40)
                    contentHeight: Math.max(height, pages.height + 40)
                    Controls.ScrollBar.vertical: StudioScrollBar { }
                    Controls.ScrollBar.horizontal: StudioScrollBar { }
                    Keys.onPressed: event => {
                        const page = flick.height * 0.9
                        if (event.key === Qt.Key_Down) dialog.scrollBy(60)
                        else if (event.key === Qt.Key_Up) dialog.scrollBy(-60)
                        else if (event.key === Qt.Key_PageDown || event.key === Qt.Key_Space) dialog.scrollBy(page)
                        else if (event.key === Qt.Key_PageUp) dialog.scrollBy(-page)
                        else if (event.key === Qt.Key_Home) dialog.scrollBy(-flick.contentHeight)
                        else if (event.key === Qt.Key_End) dialog.scrollBy(flick.contentHeight)
                        else if (event.key === Qt.Key_Plus) dialog.zoomTo(dialog.pageScale * 1.25)
                        else if (event.key === Qt.Key_Minus) dialog.zoomTo(dialog.pageScale / 1.25)
                        else return
                        event.accepted = true
                    }
                    WheelHandler {
                        acceptedModifiers: Qt.ControlModifier
                        onWheel: event => dialog.zoomTo(dialog.pageScale * (event.angleDelta.y > 0 ? 1.1 : 1 / 1.1))
                    }
                    Column {
                        id: pages
                        x: Math.max(20, (flick.contentWidth - width) / 2)
                        y: 20
                        spacing: 16
                        Repeater {
                            model: dialog.sheet.pageCount
                            ProductionSheetPage {
                                required property int index
                                objectName: "sheetPage" + index
                                source: dialog.sheet
                                page: index
                                width: Math.round(dialog.naturalWidth * dialog.pageScale)
                                height: Math.round(width * ratio)
                                Accessible.role: Accessible.StaticText
                                Accessible.name: {
                                    dialog.sheet.busy // relu quand la fiche est refaite
                                    return dialog.sheet.pageText(index)
                                }
                            }
                        }
                    }
                }
                StudioLabel {
                    objectName: "sheetMessage"
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 48, 440)
                    visible: !dialog.hasPages
                    role: "body"
                    tone: dialog.sheet.error.length > 0 ? "error" : "muted"
                    horizontalAlignment: Text.AlignHCenter
                    text: dialog.sheet.error.length > 0 ? qsTr("La fiche n'a pas pu être calculée : %1").arg(dialog.sheet.error)
                          : dialog.sheet.busy ? qsTr("Calcul de la fiche…")
                          : qsTr("Rien à broder pour le moment. Créez une broderie ou ouvrez un projet : la fiche se remplira toute seule.")
                }
            }
        }
    }
}
