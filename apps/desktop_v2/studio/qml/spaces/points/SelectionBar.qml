// SPDX-License-Identifier: Apache-2.0
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import "../.."

// Coordinates are local to the Points viewport, like TransformHandles.
Rectangle {
    id: bar
    objectName: "pointsSelectionBar"
    required property var canvas
    required property var controller
    required property string selectionId
    readonly property rect box: canvas.selectionRect
    readonly property bool narrow: canvas.width < 460
    readonly property int margin: 10
    readonly property real above: box.y - 40 - height // leave the rotation handle free
    readonly property real below: box.y + box.height + 14
    readonly property real lowest: canvas.height - height - 64 // above the zoom controls
    property bool dismissed: false
    onSelectionIdChanged: dismissed = false
    visible: !dismissed && selectionId !== "" && canvas.width >= 226 && lowest >= margin
             && (box.width > 0 || box.height > 0) && box.x < canvas.width && box.y < canvas.height
             && box.x + box.width >= 0 && box.y + box.height >= 0
             && canvas.gestureInfo === "" && canvas.marquee.width === 0 && !canvas.fillCenter.dragging
    width: Math.min(canvas.width - 2 * margin, layout.implicitWidth + 14)
    height: layout.implicitHeight + 12
    x: Math.round(Math.max(margin, Math.min(canvas.width - width - margin,
                                           box.x + box.width / 2 - width / 2)))
    y: Math.round(above >= margin ? Math.min(above, lowest)
                  : below <= lowest ? below : margin)
    radius: Theme.radius
    color: Theme.panel
    border.color: Theme.outline
    Accessible.role: Accessible.ToolBar
    Accessible.name: qsTr("Réglages de la sélection")

    function dismiss() {
        canvas.forceActiveFocus()
        dismissed = true
    }
    function report(error) {
        if (error) feedback.show(error, 3500)
    }
    function firstField(keys) {
        // field() is invokable: subscribe to inspector changes, including undo/redo.
        const revision = controller.revision
        for (const key of keys) {
            const spec = controller.field(key)
            if (spec.key) return spec
        }
        return null
    }
    readonly property var spacing: firstField(["row_spacing_mm", "density_mm", "spacing_mm", "stitch_length_mm"])
    readonly property var angle: firstField(["angle_deg", "sweep_angle_deg", "grid_angle_deg"])
    Keys.onEscapePressed: dismiss()
    MouseArea { anchors.fill: parent }
    StudioToolTip { id: feedback }
    ThreadColorDialog {
        id: picker
        objectName: "selectionColourDialog"
        title: qsTr("Couleur de l’objet")
        property string targetId
        onAccepted: if (targetId === bar.selectionId) bar.report(bar.controller.setColour(selectedColor.toString()))
    }

    component QuickLabel: Text {
        color: Theme.muted
        font.family: Theme.fontFamily
        font.pixelSize: Theme.captionSize
        Layout.alignment: Qt.AlignVCenter
    }

    component QuickNumber: StudioTextField {
        id: input
        required property var spec
        required property string caption
        readonly property string display: spec ? spec.text : ""
        property string editedId
        property string editedKey
        visible: spec !== null
        implicitWidth: 86
        Accessible.name: spec ? spec.label : caption
        placeholderText: caption
        text: display
        onDisplayChanged: resetText()
        function resetText() {
            editedId = ""
            text = display
        }
        onTextEdited: {
            editedId = bar.selectionId
            editedKey = spec.key
        }
        onEditingFinished: {
            if (spec && editedId === bar.selectionId && editedKey === spec.key && text !== display)
                bar.report(bar.controller.setParamText(spec.key, text))
            resetText()
        }
        Keys.onEscapePressed: {
            resetText()
            bar.canvas.forceActiveFocus()
        }
        StudioToolTip {
            visible: input.hovered && !input.activeFocus
            text: input.spec ? input.spec.label + " · " + input.spec.min + " – "
                               + input.spec.max + " " + input.spec.unit : ""
        }
    }

    // Champs à gauche, fermeture toujours au bord droit (et non entre le type et les valeurs).
    RowLayout {
        id: layout
        anchors.fill: parent
        anchors.margins: 6
        spacing: 4
        GridLayout {
            Layout.fillWidth: true
            columns: bar.narrow ? 1 : 2
            columnSpacing: 6
            rowSpacing: 4
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                StudioButton {
                    objectName: "selectionColour"
                    quiet: true
                    tooltip: qsTr("Changer la couleur de l’objet")
                    implicitWidth: 30
                    implicitHeight: 30
                    Rectangle {
                        anchors.centerIn: parent
                        width: 21; height: 21; radius: 11
                        color: bar.controller.colour || Theme.raised
                        border.color: Theme.outline
                    }
                    onClicked: {
                        picker.targetId = bar.selectionId
                        if (bar.controller.colour) picker.selectedColor = bar.controller.colour
                        picker.open()
                    }
                }
                StudioComboBox {
                    id: typeBox
                    objectName: "selectionType"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 98
                    implicitWidth: 150
                    Accessible.name: qsTr("Type de points de l’objet")
                    textRole: "label"
                    model: bar.controller.types
                    sectionIndex: bar.controller.types.findIndex(t => !t.common)
                    sectionText: qsTr("Effets et points spéciaux")
                    maxPopupHeight: 480
                    currentIndex: model.findIndex(t => t.current)
                    displayText: currentIndex >= 0 ? currentText : bar.controller.typeLabel
                    onActivated: index => bar.report(bar.controller.setStitchType(model[index].id))
                }
            }
            RowLayout {
                visible: bar.spacing !== null || bar.angle !== null
                spacing: 5
                // Étiquettes visibles : seules, « 0.4 » ou « Automatique » ne disaient pas ce qu'elles règlent.
                QuickLabel { text: qsTr("Écart"); visible: bar.spacing !== null }
                QuickNumber {
                    objectName: "selectionSpacing"
                    caption: qsTr("Écart")
                    spec: bar.spacing
                }
                QuickLabel { text: qsTr("Angle"); visible: bar.angle !== null; leftPadding: 4 }
                QuickNumber {
                    objectName: "selectionAngle"
                    caption: qsTr("Angle")
                    spec: bar.angle
                }
            }
        }
        StudioButton {
            objectName: "selectionDismiss"
            quiet: true
            iconName: "close"
            implicitWidth: 28
            implicitHeight: 28
            tooltip: qsTr("Masquer jusqu’à la prochaine sélection")
            Layout.alignment: Qt.AlignTop
            onClicked: bar.dismiss()
        }
    }
}
