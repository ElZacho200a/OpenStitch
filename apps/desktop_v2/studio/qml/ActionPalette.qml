// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import OpenStitch.Studio 1.0
import "."

// Universal command palette (Ctrl+K) over the engine's action catalog. Every catalog action is
// listed; actions with fields open a form generated from the catalog's own field definitions, so
// a new engine action appears here without any QML change.
Controls.Popup {
    id: paletteRoot
    // Ne pas nommer cet id « palette » : les contrôles des champs ont leur propre propriété
    // `palette` (QtQuick.Controls), qui masquait l'id et laissait les champs vides.
    objectName: "actionPalette"
    modal: true
    focus: true
    closePolicy: Controls.Popup.CloseOnEscape | Controls.Popup.CloseOnPressOutside
    parent: Controls.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(560, parent ? parent.width - 32 : 560)
    height: Math.min(520, parent ? parent.height - 32 : 520)
    padding: 12

    property string currentId: ""        // "" = list mode, otherwise the form of that action
    property string currentLabel: ""
    property var currentFields: []
    property string filePickerKey: ""
    property string error: ""

    function openList() {
        currentId = ""
        extraValues = ({})
        fromTool = false
        error = ""
        open()
        search.text = ""
        results.model = actions.searchAll("") // fresh enabled states even if the text was empty
        search.forceActiveFocus()
    }

    function choose(entry) {
        if (!entry.enabled) {
            error = entry.label + (entry.reason ? " : " + entry.reason : "")
            return
        }
        if (entry.kind === "command") {
            // Same path as the buttons and shortcuts: the window's dispatcher runs it.
            close()
            const why = actions.runCommand(entry.id)
            if (why !== "") {
                open()
                error = why
            }
            return
        }
        if (!entry.hasFields) {
            const refusal = actions.run(entry.id, {})
            if (refusal === "")
                close()
            else
                error = refusal
            return
        }
        currentId = entry.id
        currentLabel = entry.label
        currentFields = actions.fields(entry.id)
        const values = {}
        for (let i = 0; i < currentFields.length; ++i)
            values[currentFields[i].key] = currentFields[i].value
        formModel = values
        error = ""
        Qt.callLater(focusFirstField)
    }

    // Le premier champ reçoit le focus : on peut taper tout de suite, Entrée valide.
    function focusFirstField() {
        const first = fieldsRepeater.itemAt(0)
        if (!first || !first.fieldItem)
            return
        first.fieldItem.forceActiveFocus()
        // Valeur par défaut présélectionnée : taper la remplace au lieu de s'y ajouter.
        if (typeof first.fieldItem.selectAll === "function")
            first.fieldItem.selectAll()
    }

    property var formModel: ({})
    // Valeurs hors formulaire jointes à la validation (ex. position du texte posé à l'outil).
    property var extraValues: ({})
    // Formulaire ouvert depuis un outil du canevas (pas depuis la liste Ctrl+K) : « Annuler » ferme.
    property bool fromTool: false

    // Ouvre directement le formulaire d'une action, avec des valeurs cachées en plus.
    function openForm(id, extra) {
        const entry = actions.searchAll("").find(e => e.id === id)
        open()
        currentId = ""
        extraValues = extra || ({})
        fromTool = true
        if (!entry) {
            error = qsTr("Action introuvable : %1").arg(id)
            return
        }
        choose(entry)
    }

    function setValue(key, value) {
        const next = Object.assign({}, formModel)
        next[key] = value
        formModel = next
    }

    function submit() {
        const refusal = actions.run(currentId, Object.assign({}, formModel, extraValues))
        if (refusal === "")
            close()
        else
            error = refusal
    }

    background: StudioPopupBackground { }
    enter: StudioPopupEnter { }
    exit: StudioPopupExit { }

    FileDialog {
        id: fileDialog
        onAccepted: paletteRoot.setValue(paletteRoot.filePickerKey, selectedFile.toString().replace(/^file:\/\/(\/[A-Za-z]:)/, "$1").replace(/^file:\/\//, ""))
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        // ---- List mode ----
        StudioTextField {
            id: search
            objectName: "actionSearch"
            visible: paletteRoot.currentId === ""
            Layout.fillWidth: true
            placeholderText: qsTr("Rechercher une action (Ctrl+K)")
            Accessible.name: qsTr("Rechercher une action")
            onTextChanged: results.model = actions.searchAll(text)
            onAccepted: {
                if (results.count > 0)
                    paletteRoot.choose(results.model[0])
            }
            Keys.onDownPressed: results.forceActiveFocus()
        }
        Text {
            objectName: "actionSearchFeedback"
            Layout.fillWidth: true
            visible: paletteRoot.currentId === "" && search.text.length > 0
            text: results.count === 0 ? qsTr("Aucune action trouvée")
                                      : qsTr("%1 action(s) trouvée(s)").arg(results.count)
            color: results.count === 0 ? Theme.warning : Theme.faint
            font.family: Theme.fontFamily
            font.pixelSize: Theme.smallSize
            Accessible.role: Accessible.StaticText
            Accessible.name: text
        }

        ListView {
            id: results
            objectName: "actionResults"
            visible: paletteRoot.currentId === ""
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: actions.searchAll("")
            Keys.onReturnPressed: {
                if (results.count > 0 && results.currentIndex >= 0)
                    paletteRoot.choose(results.model[results.currentIndex])
            }
            section.property: "group"
            section.delegate: Text {
                text: section
                color: Theme.faint
                font.family: Theme.fontFamily
                font.pixelSize: Theme.captionSize
                topPadding: 6
            }
            delegate: Rectangle {
                required property var modelData
                width: ListView.view.width
                height: 30
                radius: Theme.radius
                color: ListView.isCurrentItem && results.activeFocus ? Theme.accentSoft
                       : hit.containsMouse ? Theme.hover : "transparent"
                opacity: modelData.enabled ? 1 : 0.55
                Behavior on color { ColorAnimation { duration: Theme.feedbackFastMs } }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.leftMargin: 8
                    text: modelData.label + (!modelData.enabled && modelData.reason ? "  · " + modelData.reason : "")
                    color: Theme.foreground
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.bodySize
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    text: modelData.shortcut || ""
                    color: Theme.faint
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.smallSize
                }
                MouseArea {
                    id: hit
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: paletteRoot.choose(modelData)
                }
                Accessible.role: Accessible.Button
                Accessible.name: modelData.label + (modelData.enabled ? "" : qsTr(" (indisponible : ") + modelData.reason + ")")
                Accessible.description: modelData.shortcut || ""
            }
        }

        // ---- Form mode ----
        Text {
            visible: paletteRoot.currentId !== ""
            text: paletteRoot.currentLabel
            color: Theme.foreground
            font.family: Theme.fontFamily
            font.pixelSize: Theme.headingSize
        }

        Flickable {
            visible: paletteRoot.currentId !== ""
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentHeight: form.implicitHeight
            ColumnLayout {
                id: form
                width: parent.width
                spacing: 8
                Repeater {
                    id: fieldsRepeater
                    model: paletteRoot.currentFields
                    delegate: RowLayout {
                        required property var modelData
                        readonly property var fieldItem: fieldLoader.item
                        Layout.fillWidth: true
                        Text {
                            Layout.preferredWidth: 190
                            text: modelData.label + (modelData.unit ? " (" + modelData.unit + ")" : "")
                            color: Theme.muted
                            wrapMode: Text.WordWrap
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.smallSize
                        }
                        Loader {
                            id: fieldLoader
                            Layout.fillWidth: true
                            sourceComponent: modelData.kind === "bool" ? boolField
                                : modelData.kind === "choice" ? choiceField
                                : modelData.kind === "file" ? fileField : textField
                            property var field: modelData
                        }
                    }
                }
            }
        }

        Text {
            objectName: "actionError"
            visible: paletteRoot.error !== ""
            Layout.fillWidth: true
            text: paletteRoot.error
            color: Theme.accent
            wrapMode: Text.WordWrap
            font.family: Theme.fontFamily
            font.pixelSize: Theme.smallSize
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }

        RowLayout {
            visible: paletteRoot.currentId !== ""
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            StudioButton {
                text: paletteRoot.fromTool ? qsTr("Annuler") : qsTr("Retour")
                quiet: true
                onClicked: paletteRoot.fromTool ? paletteRoot.close() : paletteRoot.openList()
            }
            StudioButton {
                objectName: "actionApply"
                text: qsTr("Appliquer")
                emphasized: true
                onClicked: paletteRoot.submit()
            }
        }
    }

    Component {
        id: textField
        StudioTextField {
            text: paletteRoot.formModel[field.key] !== undefined ? paletteRoot.formModel[field.key] : ""
            inputMethodHints: field.kind === "number" || field.kind === "integer"
                              ? Qt.ImhFormattedNumbersOnly : Qt.ImhNone
            placeholderText: (field.kind === "number" || field.kind === "integer")
                             ? field.min + " … " + field.max : ""
            Accessible.name: field.label
            onTextEdited: paletteRoot.setValue(field.key, text)
            onAccepted: paletteRoot.submit()
        }
    }
    Component {
        id: boolField
        StudioCheckBox {
            checked: paletteRoot.formModel[field.key] === "1"
            Accessible.name: field.label
            onToggled: paletteRoot.setValue(field.key, checked ? "1" : "0")
        }
    }
    Component {
        id: choiceField
        StudioComboBox {
            model: field.choices
            textRole: "label"
            valueRole: "value"
            Accessible.name: field.label
            Component.onCompleted: {
                const index = indexOfValue(paletteRoot.formModel[field.key])
                if (index >= 0)
                    currentIndex = index
            }
            onActivated: paletteRoot.setValue(field.key, currentValue)
        }
    }
    Component {
        id: fileField
        RowLayout {
            StudioTextField {
                Layout.fillWidth: true
                text: paletteRoot.formModel[field.key] !== undefined ? paletteRoot.formModel[field.key] : ""
                Accessible.name: field.label
                onTextEdited: paletteRoot.setValue(field.key, text)
            }
            StudioButton {
                text: qsTr("Parcourir…")
                onClicked: {
                    paletteRoot.filePickerKey = field.key
                    fileDialog.open()
                }
            }
        }
    }
}
