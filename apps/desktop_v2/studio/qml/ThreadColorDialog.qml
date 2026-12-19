// SPDX-License-Identifier: Apache-2.0
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "."

// Sélecteur de couleur de fil : les couleurs déjà présentes dans le projet (un clic applique), puis
// une couleur libre. Même interface que ColorDialog (title, selectedColor, open, accepted).
Controls.Dialog {
    id: dialog
    property color selectedColor: "white" // lint-ok: default thread colour (document data)
    // Couleurs proposées ; par défaut les fils du projet.
    property var choices: typeof threads !== "undefined" && threads
                          ? threads.entries.map(entry => entry.color) : []
    readonly property var swatchColors: [...new Set(choices.map(c => c.toString()))]

    // Teinte, saturation, valeur : conservées à part pour qu'un gris ne perde pas la teinte.
    property real hue: 0
    property real saturation: 0
    property real brightness: 1

    function pick(h, s, v) {
        hue = Math.max(0, Math.min(1, h))
        saturation = Math.max(0, Math.min(1, s))
        brightness = Math.max(0, Math.min(1, v))
        selectedColor = Qt.hsva(hue, saturation, brightness, 1)
    }
    function syncFromColor() {
        if (Qt.colorEqual(selectedColor, Qt.hsva(hue, saturation, brightness, 1)))
            return
        if (selectedColor.hsvHue >= 0)
            hue = selectedColor.hsvHue
        saturation = selectedColor.hsvSaturation
        brightness = selectedColor.hsvValue
    }
    onSelectedColorChanged: syncFromColor()
    onAboutToShow: syncFromColor()

    modal: true
    focus: true
    parent: Controls.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(340, parent ? parent.width - 32 : 340)
    padding: 14
    background: StudioPopupBackground { }
    enter: StudioPopupEnter { }
    exit: StudioPopupExit { }

    header: Text {
        text: dialog.title
        color: Theme.foreground
        font.family: Theme.fontFamily
        font.pixelSize: Theme.bodySize
        font.weight: Font.DemiBold
        elide: Text.ElideRight
        leftPadding: 14
        rightPadding: 14
        topPadding: 12
        Accessible.role: Accessible.Heading
        Accessible.name: text
    }

    contentItem: ColumnLayout {
        spacing: 8

        SectionLabel {
            visible: dialog.swatchColors.length > 0
            text: qsTr("FILS DU PROJET")
        }
        Flickable {
            id: swatchViewport
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(swatchFlow.implicitHeight, 98)
            visible: dialog.swatchColors.length > 0
            contentHeight: swatchFlow.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Controls.ScrollBar.vertical: StudioScrollBar {}

            Flow {
                id: swatchFlow
                width: swatchViewport.width
                spacing: 5
                Repeater {
                    model: dialog.swatchColors
                    delegate: Rectangle {
                        id: swatch
                        required property string modelData
                        required property int index
                        readonly property bool current: Qt.colorEqual(modelData, dialog.selectedColor)
                        function choose() {
                            dialog.selectedColor = modelData
                            dialog.accept()
                        }
                        objectName: "threadChoice" + index
                        width: 28
                        height: 28
                        radius: 14
                        color: modelData
                        border.width: current || activeFocus ? 3 : 1
                        border.color: current || activeFocus ? Theme.foreground : Theme.border
                        activeFocusOnTab: true
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Utiliser le fil %1").arg(modelData)
                        Accessible.onPressAction: choose()
                        Keys.onSpacePressed: choose()
                        Keys.onReturnPressed: choose()
                        HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: swatch.choose() }
                        StudioToolTip { visible: hover.hovered; text: swatch.modelData }
                    }
                }
            }
        }

        SectionLabel { text: qsTr("AUTRE COULEUR") }
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 160
            color: Qt.hsva(dialog.hue, 1, 1, 1)
            Accessible.ignored: true
            Rectangle {
                anchors.fill: parent
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: "white" } // lint-ok: colour picker axis
                    GradientStop { position: 1; color: "transparent" }
                }
            }
            Rectangle {
                anchors.fill: parent
                gradient: Gradient {
                    GradientStop { position: 0; color: "transparent" }
                    GradientStop { position: 1; color: "black" } // lint-ok: colour picker axis
                }
            }
            Rectangle {
                x: dialog.saturation * parent.width - width / 2
                y: (1 - dialog.brightness) * parent.height - height / 2
                width: 14
                height: 14
                radius: 7
                color: dialog.selectedColor
                border.width: 2
                border.color: dialog.brightness > 0.6 ? "black" : "white" // lint-ok: cursor contrast
            }
            MouseArea {
                anchors.fill: parent
                preventStealing: true
                function apply(event) {
                    dialog.pick(dialog.hue, event.x / width, 1 - event.y / height)
                }
                onPressed: event => apply(event)
                onPositionChanged: event => apply(event)
            }
        }
        StudioSlider {
            id: hueSlider
            objectName: "threadColorHue"
            Layout.fillWidth: true
            value: dialog.hue
            onMoved: dialog.pick(value, dialog.saturation, dialog.brightness)
            Accessible.name: qsTr("Teinte")
            background: Rectangle {
                x: hueSlider.leftPadding
                y: hueSlider.topPadding + (hueSlider.availableHeight - height) / 2
                width: hueSlider.availableWidth
                height: 10
                radius: Theme.radius
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0.000; color: Qt.hsva(0.000, 1, 1, 1) }
                    GradientStop { position: 0.167; color: Qt.hsva(0.167, 1, 1, 1) }
                    GradientStop { position: 0.333; color: Qt.hsva(0.333, 1, 1, 1) }
                    GradientStop { position: 0.500; color: Qt.hsva(0.500, 1, 1, 1) }
                    GradientStop { position: 0.667; color: Qt.hsva(0.667, 1, 1, 1) }
                    GradientStop { position: 0.833; color: Qt.hsva(0.833, 1, 1, 1) }
                    GradientStop { position: 1.000; color: Qt.hsva(1.000, 1, 1, 1) }
                }
            }
            handle: Rectangle {
                x: hueSlider.leftPadding + hueSlider.visualPosition * (hueSlider.availableWidth - width)
                y: hueSlider.topPadding + (hueSlider.availableHeight - height) / 2
                width: 16
                height: 16
                radius: Theme.radius
                color: Qt.hsva(dialog.hue, 1, 1, 1)
                border.width: hueSlider.activeFocus ? 3 : 2
                border.color: Theme.foreground
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Rectangle {
                implicitWidth: 28
                implicitHeight: 28
                radius: Theme.radius
                color: dialog.selectedColor
                border.color: Theme.border
            }
            StudioTextField {
                objectName: "threadColorHex"
                Layout.fillWidth: true
                text: dialog.selectedColor.toString()
                Accessible.name: qsTr("Couleur hexadécimale")
                onTextEdited: {
                    if (/^#[0-9a-fA-F]{6}$/.test(text))
                        dialog.selectedColor = text
                }
                onAccepted: dialog.accept()
            }
            StudioButton {
                objectName: "threadColorAdvanced"
                text: qsTr("Pipette…")
                tooltip: qsTr("Palette avancée avec pipette")
                onClicked: {
                    advanced.selectedColor = dialog.selectedColor
                    advanced.open()
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            StudioButton { objectName: "threadColorCancel"; text: qsTr("Annuler"); quiet: true; onClicked: dialog.reject() }
            StudioButton { objectName: "threadColorOk"; text: qsTr("OK"); emphasized: true; onClicked: dialog.accept() }
        }
        ColorDialog {
            id: advanced
            title: dialog.title
            onAccepted: dialog.selectedColor = selectedColor
        }
    }
}
