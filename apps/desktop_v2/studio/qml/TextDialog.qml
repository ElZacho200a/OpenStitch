// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "."

// Dialogue de texte brodé : « Ajouter du texte » (outil Texte, clic droit, palette) et « Modifier
// le texte » (texte sélectionné). Aucune logique métier : les champs, leurs bornes et les valeurs
// actuelles viennent du catalogue d'actions (`actions.fields`), l'exécution de `actions.run`
// (une étape d'annulation). L'essentiel est visible d'emblée ; le reste est sous « Réglages
// avancés ». Un clic hors du dialogue ne perd jamais la saisie (Échap ou Annuler ferment).
Controls.Popup {
    id: dialog
    objectName: "textDialog"
    readonly property var ctl: typeof actions !== "undefined" ? actions : null
    readonly property var toolCtl: typeof tools !== "undefined" ? tools : null
    readonly property var threadCtl: typeof threads !== "undefined" ? threads : null
    // Couleurs des fils du projet (#rrggbb, ordre de couture, sans doublon) : un clic suffit.
    readonly property var projectColors: readProjectColors(threadCtl ? threadCtl.entries : [])
    // Nom de chaque fil (#rrggbb -> libellé du nuancier) pour l'infobulle des pastilles.
    readonly property var projectColorNames: {
        const names = {}
        const entries = threadCtl ? threadCtl.entries : []
        for (let i = 0; i < entries.length; ++i) {
            const hex = String(entries[i].color).toLowerCase()
            if (names[hex] === undefined && entries[i].label)
                names[hex] = String(entries[i].label)
        }
        return names
    }
    property string actionId: "text.add"
    readonly property bool editing: actionId === "text.edit"
    property var values: ({})
    property var fieldInfo: ({})
    property var fontList: []
    property string error: ""
    property bool advanced: false

    modal: true
    focus: true
    closePolicy: Controls.Popup.CloseOnEscape
    parent: Controls.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(520, parent ? parent.width - 32 : 520)
    height: Math.min(implicitHeight, parent ? parent.height - 32 : implicitHeight)
    padding: 16
    background: StudioPopupBackground { }
    enter: StudioPopupEnter { }
    exit: StudioPopupExit { }

    // Nouveau texte, sa ligne de base passant par (xMm, yMm) du document (Y vers le haut).
    function openAdd(xMm, yMm) {
        load("text.add")
        // Champ vide (indication « Votre texte ») : rien à effacer avant d'écrire.
        setValue("text", "")
        // Noir par défaut : peu lisible sur le canevas sombre de l'espace Vecteurs. Un fil
        // clair du projet le remplace ; sans fil assez clair, le premier fil du projet.
        if (projectColors.length > 0 && luminance(values.rgb) < 0.1)
            setValue("rgb", contrastedColor())
        if (xMm !== undefined && yMm !== undefined && isFinite(xMm) && isFinite(yMm)) {
            setValue("origin_x_mm", Number(xMm).toFixed(1))
            setValue("origin_y_mm", Number(yMm).toFixed(1))
        }
        open()
        textArea.forceActiveFocus()
    }
    // Texte de la sélection, ouvert sur ses réglages actuels.
    function openEdit() {
        load("text.edit")
        open()
        textArea.forceActiveFocus()
    }
    function load(id) {
        actionId = id
        error = ""
        if (!ctl)
            return
        const fields = ctl.fields(id)
        const v = {}
        const info = {}
        for (let i = 0; i < fields.length; ++i) {
            v[fields[i].key] = fields[i].value
            info[fields[i].key] = fields[i]
        }
        fieldInfo = info
        values = v
        fontList = ctl.fonts()
        syncFont()
    }
    function readProjectColors(entries) {
        const out = []
        for (let i = 0; i < entries.length && out.length < 12; ++i) {
            const hex = String(entries[i].color).toLowerCase()
            if (/^#[0-9a-f]{6}$/.test(hex) && out.indexOf(hex) < 0)
                out.push(hex)
        }
        return out
    }
    function luminance(hex) {
        if (!/^#[0-9a-fA-F]{6}$/.test(String(hex || "")))
            return 0
        const c = Qt.color(hex)
        return 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b
    }
    function contrastedColor() {
        for (let i = 0; i < projectColors.length; ++i) {
            if (luminance(projectColors[i]) >= 0.35)
                return projectColors[i]
        }
        return projectColors[0]
    }
    function setValue(key, value) {
        const next = Object.assign({}, values)
        next[key] = String(value)
        values = next
        error = ""
    }
    function syncFont() {
        if (!ctl)
            return
        const index = ctl.fontIndex(values.font_file || "", Number(values.face_index || 0))
        fontBox.currentIndex = index
    }
    function choicesOf(key) { return fieldInfo[key] ? fieldInfo[key].choices : [] }
    function fileName(path) {
        const parts = String(path || "").split(/[\\/]/)
        return parts.length > 0 ? parts[parts.length - 1] : ""
    }
    function submit() {
        if (!ctl)
            return
        if (String(values.text || "").trim() === "") {
            error = qsTr("Écrivez le texte à broder.")
            textArea.forceActiveFocus()
            return
        }
        const refusal = ctl.run(actionId, values)
        if (refusal === "") {
            // Texte ajouté : retour à la Sélection, pour qu'un clic sur le texte le sélectionne
            // (au lieu d'ouvrir un nouveau « Ajouter du texte »).
            if (!editing && toolCtl && toolCtl.activeTool === "text")
                toolCtl.activeTool = "select"
            close()
        }
        else
            error = refusal
    }

    // Ctrl+Entrée valide depuis n'importe quel champ du dialogue (pas seulement le texte).
    Shortcut {
        sequences: ["Ctrl+Return", "Ctrl+Enter"]
        enabled: dialog.opened
        onActivated: dialog.submit()
    }

    FileDialog {
        id: fontFileDialog
        title: qsTr("Choisir un fichier de police")
        nameFilters: [qsTr("Polices (*.ttf *.otf *.ttc)")]
        onAccepted: {
            dialog.setValue("font_file", selectedFile.toString().replace(/^file:\/\/(\/[A-Za-z]:)/, "$1").replace(/^file:\/\//, ""))
            dialog.setValue("face_index", 0)
            dialog.syncFont()
        }
    }

    component FieldLabel: Text {
        color: Theme.muted
        font.family: Theme.fontFamily
        font.pixelSize: Theme.smallSize
        Layout.preferredWidth: 150
        wrapMode: Text.WordWrap
    }
    // Champ numérique lié à une clé du catalogue : bornes et unité viennent du catalogue.
    component NumberField: RowLayout {
        id: numberRow
        required property string key
        required property string label
        property real step: 0.5
        Layout.fillWidth: true
        FieldLabel {
            text: numberRow.label + (dialog.fieldInfo[numberRow.key] && dialog.fieldInfo[numberRow.key].unit
                                     ? " (" + dialog.fieldInfo[numberRow.key].unit + ")" : "")
        }
        StudioTextField {
            objectName: "textField_" + numberRow.key
            Layout.fillWidth: true
            text: dialog.values[numberRow.key] !== undefined ? dialog.values[numberRow.key] : ""
            inputMethodHints: Qt.ImhFormattedNumbersOnly
            wheelStep: numberRow.step
            wheelMin: dialog.fieldInfo[numberRow.key] ? dialog.fieldInfo[numberRow.key].min : -1e9
            wheelMax: dialog.fieldInfo[numberRow.key] ? dialog.fieldInfo[numberRow.key].max : 1e9
            placeholderText: dialog.fieldInfo[numberRow.key]
                             ? dialog.fieldInfo[numberRow.key].min + " … " + dialog.fieldInfo[numberRow.key].max : ""
            invalid: {
                const raw = String(text).replace(",", ".").trim()
                const x = Number(raw)
                const f = dialog.fieldInfo[numberRow.key]
                return raw === "" || isNaN(x) || (f && (x < f.min || x > f.max))
            }
            Accessible.name: numberRow.label
            onTextEdited: dialog.setValue(numberRow.key, text)
            onEditingFinished: dialog.setValue(numberRow.key, text)
        }
    }
    // Choix exclusif en boutons (2 à 4 valeurs) : tout est visible, un seul clic.
    component Segmented: RowLayout {
        id: seg
        required property string key
        required property string label
        Layout.fillWidth: true
        FieldLabel { text: seg.label }
        Flow {
            Layout.fillWidth: true
            spacing: 4
            Repeater {
                model: dialog.choicesOf(seg.key)
                StudioButton {
                    required property var modelData
                    objectName: "textChoice_" + seg.key + "_" + modelData.value
                    text: modelData.label
                    active: dialog.values[seg.key] === modelData.value
                    Accessible.checkable: true
                    Accessible.checked: active
                    onClicked: dialog.setValue(seg.key, modelData.value)
                }
            }
        }
    }
    component Choice: RowLayout {
        id: choiceRow
        required property string key
        required property string label
        Layout.fillWidth: true
        FieldLabel { text: choiceRow.label }
        StudioComboBox {
            objectName: "textCombo_" + choiceRow.key
            Layout.fillWidth: true
            model: dialog.choicesOf(choiceRow.key)
            textRole: "label"
            valueRole: "value"
            currentIndex: {
                const list = dialog.choicesOf(choiceRow.key)
                for (let i = 0; i < list.length; ++i)
                    if (list[i].value === dialog.values[choiceRow.key])
                        return i
                return -1
            }
            Accessible.name: choiceRow.label
            onActivated: dialog.setValue(choiceRow.key, currentValue)
        }
    }

    contentItem: ColumnLayout {
        spacing: 10

        Text {
            objectName: "textDialogTitle"
            text: dialog.editing ? qsTr("Modifier le texte") : qsTr("Ajouter du texte")
            color: Theme.foreground
            font.family: Theme.fontFamily
            font.pixelSize: Theme.headingSize
            font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }

        Flickable {
            id: scroller
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: Math.min(body.implicitHeight, 560)
            Layout.minimumHeight: 120
            contentHeight: body.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Controls.ScrollBar.vertical: Controls.ScrollBar { policy: scroller.contentHeight > scroller.height ? Controls.ScrollBar.AlwaysOn : Controls.ScrollBar.AlwaysOff }

            ColumnLayout {
                id: body
                width: scroller.width - 12
                spacing: 8

                // ---- Le texte : plusieurs lignes possibles (Entrée = nouvelle ligne).
                Text {
                    text: qsTr("Texte (Entrée : nouvelle ligne)")
                    color: Theme.muted
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.smallSize
                }
                StudioTextArea {
                    id: textArea
                    objectName: "textDialogText"
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.max(64, Math.min(140, contentHeight + topPadding + bottomPadding))
                    text: dialog.values.text !== undefined ? dialog.values.text : ""
                    placeholderText: qsTr("Votre texte")
                    Accessible.name: qsTr("Texte à broder")
                    onTextChanged: if (dialog.values.text !== text) dialog.setValue("text", text)
                    Keys.onPressed: (event) => {
                        if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                                && (event.modifiers & Qt.ControlModifier)) {
                            dialog.submit()
                            event.accepted = true
                        }
                    }
                }

                // ---- Police : liste des polices installées, ou un fichier au choix.
                RowLayout {
                    Layout.fillWidth: true
                    FieldLabel { text: qsTr("Police") }
                    StudioComboBox {
                        id: fontBox
                        objectName: "textDialogFont"
                        Layout.fillWidth: true
                        model: dialog.fontList
                        textRole: "label"
                        displayText: currentIndex >= 0 ? currentText
                                     : (dialog.values.font_file ? dialog.fileName(dialog.values.font_file) : qsTr("Aucune police trouvée"))
                        Accessible.name: qsTr("Police")
                        onActivated: (index) => {
                            const f = dialog.fontList[index]
                            dialog.setValue("font_file", f.file)
                            dialog.setValue("face_index", f.face)
                        }
                    }
                    StudioButton {
                        objectName: "textDialogFontFile"
                        text: qsTr("Fichier…")
                        tooltip: qsTr("Utiliser un fichier de police TTF, OTF ou TTC qui n'est pas installé")
                        onClicked: fontFileDialog.open()
                    }
                }

                NumberField { key: "cap_height_mm"; label: qsTr("Taille des lettres") }
                Segmented { key: "fill"; label: qsTr("Remplissage") }
                Segmented { key: "align"; label: qsTr("Alignement") }

                RowLayout {
                    Layout.fillWidth: true
                    FieldLabel { text: qsTr("Couleur du fil") }
                    // Fils du projet : un clic choisit la couleur ; le code reste modifiable.
                    Flow {
                        visible: dialog.projectColors.length > 0
                        Layout.fillWidth: true
                        spacing: 4
                        Repeater {
                            model: dialog.projectColors
                            Rectangle {
                                required property string modelData
                                required property int index
                                objectName: "textDialogThread_" + index
                                width: 18; height: 18; radius: 9
                                color: modelData
                                readonly property bool current: String(dialog.values.rgb || "").toLowerCase() === modelData
                                readonly property bool hovered: swatchMouse.containsMouse
                                border.color: activeFocus ? Theme.focus : current ? Theme.accent : Theme.outline
                                border.width: current || activeFocus ? 2 : 1
                                // Clavier : Tab atteint chaque fil, Espace ou Entrée le choisit.
                                activeFocusOnTab: true
                                Keys.onSpacePressed: dialog.setValue("rgb", modelData)
                                Keys.onReturnPressed: (event) => {
                                    if (event.modifiers & Qt.ControlModifier) { event.accepted = false; return }
                                    dialog.setValue("rgb", modelData)
                                }
                                StudioToolTip {
                                    text: dialog.projectColorNames[parent.modelData]
                                          ? dialog.projectColorNames[parent.modelData] + " · " + parent.modelData
                                          : qsTr("Fil %1").arg(parent.modelData)
                                }
                                Accessible.role: Accessible.RadioButton
                                Accessible.name: dialog.projectColorNames[modelData] || qsTr("Fil %1").arg(modelData)
                                Accessible.checkable: true
                                Accessible.checked: current
                                Accessible.onPressAction: dialog.setValue("rgb", modelData)
                                MouseArea {
                                    id: swatchMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: dialog.setValue("rgb", parent.modelData)
                                }
                            }
                        }
                    }
                    Rectangle {
                        objectName: "textDialogSwatch"
                        width: 22; height: 22; radius: 4
                        readonly property bool valid: /^#[0-9a-fA-F]{6}$/.test(String(dialog.values.rgb || ""))
                        color: valid ? dialog.values.rgb : "transparent"
                        border.color: Theme.outline
                        border.width: 1
                        Accessible.ignored: true
                    }
                    StudioTextField {
                        objectName: "textField_rgb"
                        Layout.fillWidth: dialog.projectColors.length === 0
                        Layout.preferredWidth: 96
                        text: dialog.values.rgb !== undefined ? dialog.values.rgb : ""
                        placeholderText: qsTr("#RRGGBB")
                        invalid: text.length > 0 && !/^#[0-9a-fA-F]{6}$/.test(text)
                        Accessible.name: qsTr("Couleur du fil, au format #RRGGBB")
                        onTextEdited: dialog.setValue("rgb", text.trim())
                    }
                }

                StudioButton {
                    objectName: "textDialogAdvanced"
                    quiet: true
                    text: (dialog.advanced ? "▾ " : "▸ ") + qsTr("Réglages avancés")
                    Accessible.name: qsTr("Réglages avancés")
                    Accessible.checkable: true
                    Accessible.checked: dialog.advanced
                    onClicked: dialog.advanced = !dialog.advanced
                }
                ColumnLayout {
                    visible: dialog.advanced
                    Layout.fillWidth: true
                    spacing: 8
                    // Position : le clic sur le canevas la donne déjà ; seulement pour un nouveau texte.
                    RowLayout {
                        visible: !dialog.editing
                        Layout.fillWidth: true
                        FieldLabel { text: qsTr("Position X / Y (mm)") }
                        StudioTextField {
                            objectName: "textField_origin_x_mm"
                            Layout.fillWidth: true
                            text: dialog.values.origin_x_mm !== undefined ? dialog.values.origin_x_mm : ""
                            wheelStep: 1
                            Accessible.name: qsTr("Position X en millimètres")
                            onTextEdited: dialog.setValue("origin_x_mm", text)
                        }
                        StudioTextField {
                            objectName: "textField_origin_y_mm"
                            Layout.fillWidth: true
                            text: dialog.values.origin_y_mm !== undefined ? dialog.values.origin_y_mm : ""
                            wheelStep: 1
                            Accessible.name: qsTr("Position Y en millimètres")
                            onTextEdited: dialog.setValue("origin_y_mm", text)
                        }
                    }
                    NumberField { key: "rotation_deg"; label: qsTr("Rotation"); step: 5 }
                    NumberField { key: "letter_spacing_mm"; label: qsTr("Espacement des lettres"); step: 0.1 }
                    NumberField { key: "word_spacing_mm"; label: qsTr("Espacement des mots"); step: 0.5 }
                    NumberField { key: "line_spacing"; label: qsTr("Interligne (× capitale)"); step: 0.1 }
                    RowLayout {
                        Layout.fillWidth: true
                        FieldLabel { text: qsTr("Crénage de la police") }
                        StudioCheckBox {
                            objectName: "textDialogKerning"
                            checked: dialog.values.kerning === "1"
                            Accessible.name: qsTr("Crénage de la police")
                            onToggled: dialog.setValue("kerning", checked ? "1" : "0")
                        }
                    }
                    Choice { key: "base"; label: qsTr("Base du texte") }
                    NumberField {
                        visible: dialog.values.base === "arc" || dialog.values.base === "circle"
                        key: "base_radius_mm"; label: qsTr("Rayon de l'arc"); step: 5
                    }
                    RowLayout {
                        visible: dialog.values.base === "arc" || dialog.values.base === "circle"
                        Layout.fillWidth: true
                        FieldLabel { text: qsTr("Texte sous l'arc") }
                        StudioCheckBox {
                            checked: dialog.values.base_inside === "1"
                            Accessible.name: qsTr("Texte sous l'arc, sommets vers le centre")
                            onToggled: dialog.setValue("base_inside", checked ? "1" : "0")
                        }
                    }
                    NumberField { key: "density_mm"; label: qsTr("Densité (écart des traversées)"); step: 0.05 }
                    NumberField { key: "max_satin_width_mm"; label: qsTr("Largeur satin maximale"); step: 0.5 }
                    Choice { key: "letter_connector"; label: qsTr("Entre les lettres") }
                    Choice { key: "word_connector"; label: qsTr("Entre les mots") }
                }
            }
        }

        Text {
            objectName: "textDialogError"
            visible: dialog.error !== ""
            Layout.fillWidth: true
            text: dialog.error
            color: Theme.error
            wrapMode: Text.WordWrap
            font.family: Theme.fontFamily
            font.pixelSize: Theme.smallSize
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }

        RowLayout {
            Layout.fillWidth: true
            Text {
                Layout.fillWidth: true
                text: qsTr("Ctrl+Entrée : valider · Échap : annuler")
                color: Theme.faint
                font.family: Theme.fontFamily
                font.pixelSize: Theme.captionSize
                elide: Text.ElideRight
            }
            StudioButton {
                objectName: "textDialogCancel"
                text: qsTr("Annuler")
                quiet: true
                onClicked: dialog.close()
            }
            StudioButton {
                objectName: "textDialogApply"
                text: dialog.editing ? qsTr("Appliquer") : qsTr("Ajouter")
                emphasized: true
                onClicked: dialog.submit()
            }
        }
    }
}
