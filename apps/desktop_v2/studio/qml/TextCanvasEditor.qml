// SPDX-License-Identifier: Apache-2.0
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import "."

FocusScope {
    id: root
    objectName: "textCanvasEditor"
    property var canvas: null
    property var actionController: null
    property var threadController: null
    property var draft: ({})
    property var changes: ({})
    property var preview: ({})
    property string error: ""
    property point insertion: Qt.point(0, 0)
    property point anchorInWindow: Qt.point(0, 0)
    property rect draftRect: Qt.rect(0, 0, 0, 0)
    property string recentFont: ""
    property string recentFontFamily: ""
    property real recentHeight: 12
    property bool outsideArmed: false
    property string notice: ""
    readonly property bool editing: Boolean(draft.id)
    readonly property string fontPath: changes.font_file ?? draft.font_file ?? ""
    readonly property string fontFamily: preview.fontFamily
                                         || (changes.font_file !== undefined && changes.font_file !== draft.font_file
                                             ? fontPath.split(/[\\/]/).pop()
                                             : draft.font_family) || ""
    signal finished()
    visible: false

    function begin(vectorId, x, y) {
        if (!canvas || !actionController)
            return
        const data = actionController.textDraft(vectorId)
        if (!data.revision)
            return
        draft = data
        insertion = Qt.point(x, y)
        outsideArmed = false
        error = ""
        notice = ""
        preview = ({})
        details.checked = false
        const suggestedThread = threadController ? threadController.entries.find(entry => {
            const color = entry.color
            const lightness = 0.21 * color.r + 0.72 * color.g + 0.07 * color.b
            return lightness >= 0.36 && lightness <= 0.75
        }) : undefined
        changes = vectorId ? ({}) : ({
            origin_mm: [x, y],
            cap_height_mm: recentHeight,
            font_file: recentFont || data.font_file,
            rgb: suggestedThread ? suggestedThread.color.toString() : data.rgb
        })
        if (!vectorId && recentFontFamily)
            preview = {fontFamily: recentFontFamily}
        input.text = data.text || ""
        input.cursorPosition = input.length
        visible = true
        updatePreview()
        input.forceActiveFocus()
        // The release belonging to the click that opened the editor must never apply a draft.
        Qt.callLater(() => { if (root.visible) root.outsideArmed = true })
    }

    function close() {
        refresh.stop()
        visible = false
        finished()
    }

    function setValue(key, value) {
        changes = Object.assign({}, changes, {[key]: value})
        error = ""
        refresh.restart()
    }

    function updateAnchor() {
        if (!visible || !canvas)
            return
        const point = preview.anchor || insertion
        const pixels = canvas.modelToScreen([point])
        if (pixels.length === 2)
            anchorInWindow = canvas.mapToItem(root, pixels[0], pixels[1])
        const bounds = canvas.modelToScreen(preview.bounds || [])
        if (bounds.length === 4) {
            const a = canvas.mapToItem(root, bounds[0], bounds[1])
            const b = canvas.mapToItem(root, bounds[2], bounds[3])
            draftRect = Qt.rect(Math.min(a.x, b.x), Math.min(a.y, b.y),
                                Math.abs(a.x - b.x), Math.abs(a.y - b.y))
        } else {
            draftRect = Qt.rect(anchorInWindow.x, anchorInWindow.y, 0, 0)
        }
        outlines.requestPaint()
    }

    function updatePreview() {
        if (!visible)
            return
        preview = actionController.previewTextDraft(draft.id || "",
                    Object.assign({}, changes, {text: input.text}))
        updateAnchor()
    }

    function apply() {
        if (!input.text.trim().length)
            return
        refresh.stop()
        updatePreview()
        if (preview.error || !sizeField.acceptableInput) {
            error = preview.error || qsTr("Vérifiez la taille des lettres (1 à 500 mm).")
            return
        }
        // A no-op exits without replacing letter objects or adding an undo step.
        if (editing && input.text === draft.text && Object.keys(changes).length === 0) {
            close()
            return
        }
        error = actionController.commitTextDraft(draft.id || "", draft.revision,
                    Object.assign({}, changes, {text: input.text}))
        if (!error) {
            if (!editing) {
                recentFont = fontPath
                recentFontFamily = fontFamily
                recentHeight = changes.cap_height_mm
            }
            close()
        }
    }

    onCanvasChanged: if (visible) close()
    Connections {
        target: root.canvas
        function onViewChanged() { root.updateAnchor() }
    }
    Timer { id: refresh; interval: 65; onTriggered: root.updatePreview() }

    Shortcut { sequence: "Escape"; enabled: root.visible && !fontMenu.visible && !fontPicker.visible && !colorPicker.visible; onActivated: root.close() }
    Shortcut { sequences: ["Ctrl+Return", "Ctrl+Enter"]; enabled: root.visible && !fontMenu.visible; onActivated: root.apply() }

    TextFontMenu {
        id: fontMenu
        controller: root.actionController
        sample: input.text.trim() || qsTr("Mon texte")
        onSelected: (path, face) => {
            root.setValue("font_file", path)
            root.setValue("face_index", face)
            input.forceActiveFocus()
        }
        onImportRequested: fontPicker.open()
        onClosed: if (root.visible) input.forceActiveFocus()
    }
    FileDialog {
        id: fontPicker
        title: qsTr("Choisir un fichier de police")
        nameFilters: [qsTr("Polices, polices de broderie et Ink/Stitch (*.ttf *.otf *.osfont font.json)")]
        onAccepted: {
            const imported = root.actionController.importTextFont(selectedFile)
            if (imported.error) {
                root.error = imported.error
                return
            }
            root.setValue("font_file", imported.path)
            root.setValue("face_index", 0)
            root.notice = imported.notes || ""
        }
        onVisibleChanged: if (!visible && root.visible) input.forceActiveFocus()
    }
    ThreadColorDialog {
        id: colorPicker
        title: qsTr("Choisir la couleur du fil")
        onAccepted: root.setValue("rgb", selectedColor.toString())
        onVisibleChanged: if (!visible && root.visible) input.forceActiveFocus()
    }

    // Display the core's glyph outlines in model coordinates, clipped to the working view.
    Canvas {
        id: outlines
        anchors.fill: parent
        onPaint: {
            const ctx = getContext("2d")
            ctx.clearRect(0, 0, width, height)
            if (!root.canvas || !root.visible)
                return
            const topLeft = root.canvas.mapToItem(root, 0, 0)
            ctx.save()
            ctx.beginPath()
            ctx.rect(topLeft.x, topLeft.y, root.canvas.width, root.canvas.height)
            ctx.clip()
            ctx.fillStyle = root.changes.rgb || root.draft.rgb || Theme.accent
            ctx.strokeStyle = Theme.focus
            ctx.lineWidth = 1.5
            for (const shape of root.preview.shapes || []) {
                ctx.beginPath()
                for (const contour of shape) {
                    const xy = root.canvas.modelToScreen(contour)
                    if (xy.length < 6)
                        continue
                    ctx.moveTo(topLeft.x + xy[0], topLeft.y + xy[1])
                    for (let i = 2; i < xy.length; i += 2)
                        ctx.lineTo(topLeft.x + xy[i], topLeft.y + xy[i + 1])
                    ctx.closePath()
                }
                ctx.fillRule = Qt.OddEvenFill
                ctx.fill()
                ctx.stroke()
            }
            ctx.restore()
        }
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: mouse => {
            if (!root.outsideArmed || mouse.button !== Qt.LeftButton)
                return
            if (input.text.trim().length)
                root.apply()
            else
                root.close()
        }
    }

    Rectangle {
        id: card
        objectName: "textCanvasCard"
        width: Math.min(350, root.width - 24)
        height: Math.min(content.implicitHeight + 20, root.height - 24)
        readonly property real gap: 12
        readonly property real outlineBottom: root.draftRect.y + root.draftRect.height
        readonly property bool fitsBelow: outlineBottom + 2 * gap + height <= root.height
        readonly property bool fitsAbove: root.draftRect.y >= 2 * gap + height
        readonly property real outlineRight: root.draftRect.x + root.draftRect.width
        readonly property bool fitsRight: outlineRight + 2 * gap + width <= root.width
        x: {
            const nearAnchor = root.anchorInWindow.x + gap
            const target = fitsBelow || fitsAbove ? nearAnchor
                         : fitsRight ? outlineRight + gap : root.draftRect.x - gap - width
            return Math.max(gap, Math.min(root.width - width - gap, target))
        }
        y: {
            const target = fitsBelow ? outlineBottom + gap
                         : fitsAbove ? root.draftRect.y - height - gap : root.anchorInWindow.y
            return Math.max(gap, Math.min(root.height - height - gap, target))
        }
        radius: Theme.radius
        color: Theme.surface
        border.color: Theme.outline
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }
        Controls.ScrollView {
            anchors.fill: parent
            anchors.margins: 10
            contentWidth: availableWidth
            clip: true
            Controls.ScrollBar.horizontal.policy: Controls.ScrollBar.AlwaysOff

            ColumnLayout {
                id: content
                width: card.width - 22
                spacing: 6
                RowLayout {
                    Layout.fillWidth: true
                    StudioLabel {
                        Layout.fillWidth: true
                        text: root.editing ? qsTr("Modifier le texte") : qsTr("Ajouter du texte")
                        font.bold: true
                    }
                    StudioButton { text: qsTr("Annuler"); onClicked: root.close() }
                    StudioButton {
                        objectName: "textCanvasApply"
                        text: qsTr("Appliquer")
                        enabled: input.text.trim().length > 0
                        onClicked: root.apply()
                    }
                }
                StudioTextArea {
                    id: input
                    objectName: "textCanvasInput"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 66
                    clip: true
                    textFormat: TextEdit.PlainText
                    placeholderText: qsTr("Saisissez votre texte")
                    Accessible.name: placeholderText
                    font.pixelSize: Theme.bodySize
                    onTextChanged: {
                        root.error = ""
                        root.notice = ""
                        refresh.restart()
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    StudioButton {
                        Layout.fillWidth: true
                        objectName: "textCanvasFontButton"
                        text: root.fontFamily || qsTr("Choisir une police…")
                        Accessible.name: qsTr("Police du texte : %1").arg(text)
                        onClicked: fontMenu.open()
                    }
                    StudioLabel { text: qsTr("Taille") }
                    StudioTextField {
                        id: sizeField
                        Layout.preferredWidth: 58
                        Accessible.name: qsTr("Taille des lettres en millimètres")
                        text: Number(root.changes.cap_height_mm ?? root.draft.cap_height_mm ?? 12)
                          .toLocaleString(Qt.locale(), "f", 2)
                        validator: DoubleValidator { bottom: 1; top: 500; decimals: 2 }
                        onTextEdited: if (acceptableInput) root.setValue("cap_height_mm", Number.fromLocaleString(Qt.locale(), text))
                    }
                    StudioLabel { text: qsTr("mm") }
                    StudioButton {
                        text: qsTr("Fil")
                        Accessible.name: qsTr("Couleur du fil")
                        onClicked: {
                            colorPicker.selectedColor = root.changes.rgb || root.draft.rgb
                            colorPicker.open()
                        }
                    }
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: 5
                    visible: root.threadController && root.threadController.entries.length > 0
                    Repeater {
                        model: root.threadController ? root.threadController.entries : []
                        delegate: StudioButton {
                            id: threadSwatch
                            required property var modelData
                            implicitWidth: 25
                            implicitHeight: 24
                            padding: 3
                            Accessible.name: qsTr("Fil %1").arg(modelData.label)
                            contentItem: Rectangle {
                                radius: Theme.radius
                                color: threadSwatch.modelData.color
                            }
                            onClicked: root.setValue("rgb", modelData.color.toString())
                        }
                    }
                }
                StudioCheckBox { id: details; text: qsTr("Disposition et points") }
                GridLayout {
                    visible: details.checked
                    Layout.fillWidth: true
                    columns: 2
                    Repeater {
                        model: [
                            {key: "align", label: qsTr("Alignement"), codes: ["left", "center", "right"],
                             names: [qsTr("À gauche"), qsTr("Centré"), qsTr("À droite")]},
                            {key: "base", label: qsTr("Ligne de base"), codes: ["line", "arc", "circle"],
                             names: [qsTr("Droite"), qsTr("Arc"), qsTr("Cercle")]},
                            {key: "fill", label: qsTr("Remplissage"), codes: ["auto", "satin", "tatami", "contour"],
                             names: [qsTr("Automatique"), qsTr("Satin"), qsTr("Tatami"), qsTr("Contour")]}
                        ]
                        delegate: Item {
                            id: choiceRow
                            required property var modelData
                            Layout.columnSpan: 2
                            Layout.fillWidth: true
                            implicitHeight: choice.implicitHeight
                            RowLayout {
                                anchors.fill: parent
                                StudioLabel { text: choiceRow.modelData.label; Layout.fillWidth: true }
                                StudioComboBox {
                                    id: choice
                                    Accessible.name: choiceRow.modelData.label
                                    Layout.preferredWidth: 145
                                    model: choiceRow.modelData.names
                                    currentIndex: choiceRow.modelData.codes.indexOf(root.changes[choiceRow.modelData.key]
                                                ?? root.draft[choiceRow.modelData.key] ?? choiceRow.modelData.codes[0])
                                    onActivated: root.setValue(choiceRow.modelData.key, choiceRow.modelData.codes[index])
                                }
                            }
                        }
                    }
                    Repeater {
                        model: [
                            {key: "letter_spacing_mm", label: qsTr("Espacement des lettres (mm)"), low: -20, high: 50, fallback: 0},
                            {key: "line_spacing", label: qsTr("Interligne (× taille)"), low: 0.5, high: 5, fallback: 1.5},
                            {key: "rotation_deg", label: qsTr("Rotation (°)"), low: -360, high: 360, fallback: 0},
                            {key: "base_radius_mm", label: qsTr("Rayon (mm)"), low: 1, high: 1000, fallback: 50, curved: true}
                        ]
                        delegate: Item {
                            id: metric
                            required property var modelData
                            Layout.columnSpan: 2
                            Layout.fillWidth: true
                            visible: !modelData.curved || ["arc", "circle"].includes(root.changes.base ?? root.draft.base)
                            implicitHeight: metricField.implicitHeight
                            RowLayout {
                                anchors.fill: parent
                                StudioLabel { text: metric.modelData.label; Layout.fillWidth: true }
                                StudioTextField {
                                    id: metricField
                                    Accessible.name: metric.modelData.label
                                    Layout.preferredWidth: 75
                                    text: Number(root.changes[metric.modelData.key] ?? root.draft[metric.modelData.key] ?? metric.modelData.fallback)
                                          .toLocaleString(Qt.locale(), "f", 2)
                                    validator: DoubleValidator { bottom: metric.modelData.low; top: metric.modelData.high; decimals: 2 }
                                    onTextEdited: if (acceptableInput) root.setValue(metric.modelData.key, Number.fromLocaleString(Qt.locale(), text))
                                }
                            }
                        }
                    }
                    StudioCheckBox {
                        Layout.columnSpan: 2
                        visible: ["arc", "circle"].includes(root.changes.base ?? root.draft.base)
                        text: qsTr("Lettres vers l’intérieur")
                        checked: root.changes.base_inside ?? (root.draft.base_inside === "1")
                        onToggled: root.setValue("base_inside", checked)
                    }
                }
                StudioLabel {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    readonly property string diagnostic: root.error || (input.text.trim().length ? root.preview.error : "") || root.preview.warning || ""
                    color: diagnostic ? Theme.error : Theme.muted
                    text: diagnostic || root.notice || (input.text.length && root.preview.widthMm !== undefined
                          ? qsTr("%1 × %2 mm · Ctrl+Entrée pour appliquer")
                            .arg(Number(root.preview.widthMm).toLocaleString(Qt.locale(), "f", 1))
                            .arg(Number(root.preview.heightMm).toLocaleString(Qt.locale(), "f", 1))
                          : qsTr("Ctrl+Entrée pour appliquer · Échap pour annuler"))
                }
            }
        }
    }
}
