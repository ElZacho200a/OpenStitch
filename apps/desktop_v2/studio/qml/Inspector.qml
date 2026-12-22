// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import "."

// Contextual inspector driven by the engine's parameter table (param_spec). No business logic
// here: the controller lists the fields, validates and applies each edit as one undo step.
Item {
    id: root
    objectName: "inspector"
    // Absent in hosts that do not provide it (the shell tests of the other families).
    readonly property var ctl: typeof inspector !== "undefined" ? inspector : null
    readonly property var fadeCtl: typeof fade !== "undefined" ? fade : null
    readonly property var blendCtl: typeof boundaryBlend !== "undefined" ? boundaryBlend : null
    property var layoutModel: []
    // Folded sections by title; kept here so the state survives selection changes.
    property var collapsedSections: ({})
    readonly property bool searching: ctl !== null && ctl.query.trim().length > 0
    readonly property bool active: ctl !== null && ctl.count > 0

    function setAllCollapsed(value) {
        const next = {};
        for (let i = 0; i < layoutModel.length; ++i)
            next[layoutModel[i].title] = value;
        collapsedSections = next;
    }
    function toggleSection(title) {
        const next = Object.assign({}, collapsedSections);
        next[title] = !next[title];
        collapsedSections = next;
    }

    function refreshLayout() {
        if (ctl === null)
            return;
        const next = ctl.sections.map(s => ({ title: s.title, keys: s.fields.map(f => f.key) }));
        if (JSON.stringify(next) !== JSON.stringify(layoutModel))
            layoutModel = next;
    }
    Connections {
        target: root.ctl
        function onChanged() { root.refreshLayout(); }
    }
    Component.onCompleted: refreshLayout()

    implicitHeight: column.implicitHeight
    visible: active

    Flickable {
        id: flick
        objectName: "inspectorFlick"
        anchors.fill: parent
        contentWidth: width
        contentHeight: column.implicitHeight + 24
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        // Visible tant que le contenu déborde : sur une fenêtre basse (1000×640) les réglages
        // sous les en-têtes ne sont atteignables qu'en défilant, et une barre masquée ne le dit pas.
        Controls.ScrollBar.vertical: StudioScrollBar {
            id: flickBar
            objectName: "inspectorScrollBar"
            policy: flick.contentHeight > flick.height + 1 ? Controls.ScrollBar.AlwaysOn
                                                          : Controls.ScrollBar.AsNeeded
            // Piste et poignée contrastées : la fine barre par défaut passe inaperçue.
            implicitWidth: 10
            background: Rectangle {
                implicitWidth: 10
                radius: Theme.radius
                color: Theme.raised
                visible: flickBar.size < 1
            }
            contentItem: Rectangle {
                implicitWidth: 6
                radius: Theme.radius
                color: flickBar.pressed ? Theme.accent : Theme.muted
                visible: flickBar.size < 1
            }
        }

        ColumnLayout {
            id: column
            // Marge droite de 20 px : la barre (10 px) ne recouvre jamais un champ.
            width: flick.width - 38
            x: 18
            y: 12
            spacing: 8

            RowLayout {
                Layout.fillWidth: true
                // Titre sur une ligne : c'est le compteur à droite qui s'abrège.
                SectionLabel { text: qsTr("RÉGLAGES DE POINTS"); wrapLabel: false }
                // Elide au lieu d'élargir la colonne : un sous-titre long ne doit pas pousser
                // les champs sous la barre de défilement.
                Text {
                    objectName: "inspectorCount"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    horizontalAlignment: Text.AlignRight
                    elide: Text.ElideRight
                    text: root.ctl ? (root.ctl.count <= 1 ? qsTr("%1 objet · %2") : qsTr("%1 objets · %2"))
                                     .arg(root.ctl.count).arg(root.ctl.typeLabel) : ""
                    color: Theme.faint
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.captionSize
                }
            }

            // Conversion of the stitch type (applies to the whole selection).
            StudioComboBox {
                id: typeBox
                objectName: "typeBox"
                Layout.fillWidth: true
                model: root.ctl ? root.ctl.types : []
                textRole: "label"
                currentIndex: {
                    if (!root.ctl || root.ctl.typeMixed)
                        return -1;
                    const t = root.ctl.types;
                    for (let i = 0; i < t.length; ++i)
                        if (t[i].current)
                            return i;
                    return -1;
                }
                displayText: root.ctl && root.ctl.typeMixed ? qsTr("Types différents")
                             : currentIndex >= 0 ? currentText : (root.ctl ? root.ctl.typeLabel : "")
                font.family: Theme.fontFamily
                font.pixelSize: Theme.bodySize
                Accessible.name: qsTr("Type de points")
                // Trois points courants d'abord, les effets à part.
                sectionIndex: root.ctl ? root.ctl.types.findIndex(t => !t.common) : -1
                sectionText: qsTr("Effets et points spéciaux")
                maxPopupHeight: 480
                onActivated: index => {
                    const type = root.ctl.types[index].id
                    root.ctl.setStitchType(type)
                    // Le fondu multicolore se crée immédiatement avec des réglages par défaut
                    // (deux fils) : faire défiler jusqu'au panneau dédié pour les affiner.
                    if (type === "multicolor_gradient")
                        flick.contentY = Math.max(0, fadeInspector.y - 24)
                }
            }

            // Réglages calculés par le moteur, pour ne pas les reprendre un à un.
            StudioButton {
                objectName: "autoFillAngle"
                Layout.fillWidth: true
                visible: root.ctl !== null && root.ctl.canAutoAngle
                text: qsTr("Angle automatique")
                tooltip: qsTr("Oriente chaque tatami selon sa forme, différemment de ses voisins")
                onClicked: root.ctl.autoFillAngle()
            }
            StudioButton {
                objectName: "bestSatin"
                Layout.fillWidth: true
                visible: root.ctl !== null && root.ctl.canBestSatin
                text: qsTr("Optimiser ce satin")
                tooltip: qsTr("Recalcule les fils au mieux pour cette forme ; les autres réglages ne changent pas")
                onClicked: root.ctl.bestSatin()
            }

            Text {
                objectName: "inspectorTypesNote"
                Layout.fillWidth: true
                visible: root.ctl && root.ctl.typesNote.length > 0
                text: root.ctl ? root.ctl.typesNote : ""
                wrapMode: Text.WordWrap
                color: Theme.muted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.smallSize
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                StudioTextField {
                    id: search
                    objectName: "paramSearch"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Chercher un réglage…")
                    text: root.ctl ? root.ctl.query : ""
                    color: Theme.foreground
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.smallSize
                    selectByMouse: true
                    Accessible.name: qsTr("Chercher un réglage")
                    background: Rectangle {
                        radius: Theme.radius
                        color: Theme.raised
                        border.width: 1
                        border.color: search.activeFocus ? Theme.accent : Theme.border
                    }
                    onTextChanged: if (root.ctl && root.ctl.query !== text) root.ctl.query = text
                }
                StudioButton {
                    objectName: "resetAll"
                    iconName: "undo"
                    tooltip: qsTr("Réinitialiser tous les réglages de ce type")
                    quiet: true
                    implicitWidth: 28
                    implicitHeight: 28
                    onClicked: root.ctl.resetAll()
                }
            }

            // Couleur de toute la sélection (types de points différents compris).
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Rectangle {
                    objectName: "inspectorColourSwatch"
                    implicitWidth: 24
                    implicitHeight: 24
                    radius: Theme.radius
                    border.width: 1
                    border.color: Theme.outline
                    color: root.ctl && root.ctl.colour !== "" ? root.ctl.colour : Theme.raised
                    Text {
                        anchors.centerIn: parent
                        visible: root.ctl && root.ctl.colourMixed
                        text: "≠"
                        color: Theme.foreground
                        font.pixelSize: Theme.smallSize
                    }
                }
                Text {
                    objectName: "inspectorColourLabel"
                    Layout.fillWidth: true
                    text: !root.ctl ? "" : root.ctl.colourMixed ? qsTr("Couleurs différentes") : root.ctl.colour
                    color: Theme.foreground
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.smallSize
                    elide: Text.ElideRight
                }
                StudioButton {
                    objectName: "inspectorColourButton"
                    text: qsTr("Couleur…")
                    tooltip: qsTr("Changer la couleur de la sélection")
                    onClicked: {
                        if (root.ctl.colour !== "")
                            colourDialog.selectedColor = root.ctl.colour
                        colourDialog.open()
                    }
                }
            }
            ThreadColorDialog {
                id: colourDialog
                objectName: "inspectorColourDialog"
                title: qsTr("Couleur de la sélection")
                onAccepted: root.ctl.setColour(selectedColor.toString())
            }

            // Le fondu multicolore (mission 2026-11-14) est un véritable type de points
            // autonome (MulticolorGradientParams) ; ce panneau règle sa palette, sa méthode et
            // sa transition une fois l'objet créé, sans jamais le recréer.
            // Fondu à la frontière entre deux zones voisines (docs/studio-fondu-frontiere-spec.md) :
            // proposé quand deux zones sont sélectionnées, résumé et réglé sur une zone qui en porte un.
            BoundaryBlendPanel {
                objectName: "inspectorBoundaryBlend"
                controller: root.blendCtl
                Layout.fillWidth: true
            }

            FadeProperties {
                id: fadeInspector
                objectName: "inspectorFadeSection"
                controller: root.fadeCtl
                prefix: "inspectorFade"
                embedded: true
                Layout.fillWidth: true
                Layout.preferredHeight: implicitHeight
                // Le fondu est un type de points à part : son éditeur n'apparaît que sur un fondu
                // existant (créé en choisissant « Fondu multicolore » dans le type ci-dessus),
                // jamais comme proposition de conversion sur un tatami, un satin, etc.
                visible: root.fadeCtl !== null && root.ctl !== null && root.ctl.count === 1
                         && root.fadeCtl.hasFade
            }
            Text {
                objectName: "inspectorFadeDistinction"
                Layout.fillWidth: true
                visible: fadeInspector.visible
                text: qsTr("Les paramètres de densité et d'orientation des points restent dans les réglages du remplissage ci-dessous.")
                color: Theme.faint
                font.family: Theme.fontFamily
                font.pixelSize: Theme.captionSize
                wrapMode: Text.WordWrap
            }

            // Les deux niveaux sur une seule ligne : à 1000×640 chaque ligne de moins rapproche
            // le premier réglage du haut du panneau.
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                StudioSwitch {
                    objectName: "advancedSwitch"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: qsTr("Avancés") + (root.ctl && root.ctl.hiddenAdvancedCount > 0
                                             ? " (" + root.ctl.hiddenAdvancedCount + ")" : "")
                    checked: root.ctl ? root.ctl.showAdvanced : false
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.smallSize
                    palette.windowText: Theme.foreground
                    Accessible.name: qsTr("Réglages avancés")
                    onToggled: root.ctl.showAdvanced = checked
                }
                StudioSwitch {
                    objectName: "expertSwitch"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: qsTr("Expert") + (root.ctl && root.ctl.hiddenExpertCount > 0
                                            ? " (" + root.ctl.hiddenExpertCount + ")" : "")
                    checked: root.ctl ? root.ctl.showExpert : false
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.smallSize
                    palette.windowText: Theme.foreground
                    Accessible.name: qsTr("Niveau expert")
                    onToggled: root.ctl.showExpert = checked
                }
            }

            Text {
                Layout.fillWidth: true
                visible: root.ctl && root.ctl.typeMixed
                text: qsTr("Types différents : seuls les réglages communs à tous les types sont affichés ; ils s'appliquent à chaque objet. Choisissez un type pour les convertir et accéder à tous leurs réglages.")
                color: Theme.faint
                wrapMode: Text.WordWrap
                font.family: Theme.fontFamily
                font.pixelSize: Theme.smallSize
            }
            Text {
                Layout.fillWidth: true
                objectName: "noParams"
                visible: root.ctl && root.ctl.totalFieldCount === 0
                text: root.ctl && root.ctl.typeMixed
                      ? qsTr("Ces types de points n'ont aucun réglage en commun : convertissez-les en un même type.")
                      : qsTr("Ce type de points n'expose pas encore de réglages dans l'inspecteur.")
                color: Theme.faint
                wrapMode: Text.WordWrap
                font.family: Theme.fontFamily
                font.pixelSize: Theme.smallSize
            }

            Text {
                objectName: "inspectorSearchEmpty"
                Layout.fillWidth: true
                visible: root.ctl && root.ctl.query.trim().length > 0
                         && root.layoutModel.length === 0 && root.ctl.totalFieldCount > 0
                text: qsTr("Aucun réglage ne correspond à cette recherche.")
                color: Theme.warning
                wrapMode: Text.WordWrap
                font.family: Theme.fontFamily
                font.pixelSize: Theme.smallSize
                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }

            RowLayout {
                Layout.fillWidth: true
                visible: root.layoutModel.length > 1
                spacing: 6
                StudioButton {
                    objectName: "collapseAllSections"
                    text: qsTr("Tout replier")
                    tooltip: qsTr("Replier toutes les sections de réglages")
                    onClicked: root.setAllCollapsed(true)
                }
                StudioButton {
                    objectName: "expandAllSections"
                    text: qsTr("Tout déplier")
                    tooltip: qsTr("Déplier toutes les sections de réglages")
                    onClicked: root.setAllCollapsed(false)
                }
                Item { Layout.fillWidth: true }
            }

            Repeater {
                model: root.layoutModel
                delegate: ParamSection {
                    required property var modelData
                    Layout.fillWidth: true
                    ctl: root.ctl
                    title: modelData.title
                    keys: modelData.keys
                    // A search always shows its matches.
                    collapsed: !root.searching && !!root.collapsedSections[modelData.title]
                    onToggleRequested: root.toggleSection(modelData.title)
                }
            }

            Text {
                Layout.fillWidth: true
                objectName: "inspectorMessage"
                visible: text.length > 0
                text: root.ctl ? root.ctl.message : ""
                color: root.ctl && root.ctl.messageOk ? Theme.success : Theme.error
                wrapMode: Text.WordWrap
                font.family: Theme.fontFamily
                font.pixelSize: Theme.smallSize
            }

            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.divider }

            // Presets: named setting sets stored in the project (undoable).
            RowLayout {
                Layout.fillWidth: true
                SectionLabel { text: qsTr("PRÉRÉGLAGES") }
                Item { Layout.fillWidth: true }
                StudioCheckBox {
                    objectName: "allPresets"
                    text: qsTr("Tous les types")
                    checked: root.ctl ? root.ctl.allPresets : false
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.captionSize
                    palette.windowText: Theme.muted
                    onToggled: root.ctl.allPresets = checked
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                StudioTextField {
                    id: presetName
                    objectName: "presetName"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Nom du préréglage")
                    color: Theme.foreground
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.smallSize
                    selectByMouse: true
                    background: Rectangle {
                        radius: Theme.radius
                        color: Theme.raised
                        border.width: 1
                        border.color: presetName.activeFocus ? Theme.accent : Theme.border
                    }
                }
                StudioButton {
                    objectName: "savePreset"
                    iconName: "plus"
                    tooltip: qsTr("Enregistrer les réglages de la sélection")
                    quiet: true
                    implicitWidth: 28
                    implicitHeight: 28
                    onClicked: {
                        if (root.ctl.savePreset(presetName.text) === "")
                            presetName.text = "";
                    }
                }
            }
            Text {
                Layout.fillWidth: true
                visible: presetList.count === 0
                objectName: "noPreset"
                text: qsTr("(aucun préréglage)")
                color: Theme.faint
                font.family: Theme.fontFamily
                font.pixelSize: Theme.smallSize
            }
            Repeater {
                id: presetList
                model: root.ctl ? root.ctl.presets : []
                delegate: RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 6
                    objectName: "preset_" + modelData.index
                    Text {
                        Layout.fillWidth: true
                        text: modelData.name + (modelData.matches ? "" : "  · " + modelData.typeLabel)
                        elide: Text.ElideRight
                        color: modelData.matches ? Theme.foreground : Theme.faint
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.smallSize
                    }
                    StudioButton {
                        objectName: "applyPreset_" + modelData.index
                        text: qsTr("Appliquer")
                        onClicked: root.ctl.applyPreset(modelData.index)
                    }
                    StudioButton {
                        objectName: "renamePreset_" + modelData.index
                        text: qsTr("Renommer")
                        tooltip: qsTr("Renomme avec le nom saisi ci-dessus")
                        onClicked: {
                            if (root.ctl.renamePreset(modelData.index, presetName.text) === "")
                                presetName.text = "";
                        }
                    }
                    StudioButton {
                        objectName: "removePreset_" + modelData.index
                        iconName: "close"
                        tooltip: qsTr("Supprimer le préréglage")
                        quiet: true
                        implicitWidth: 24
                        implicitHeight: 24
                        onClicked: root.ctl.removePreset(modelData.index)
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.divider }

            // Stitch recipes (STCH-CROS-01): illustrated catalogue, one undo step per apply.
            RecipeCatalog {
                objectName: "recipeCatalog"
                Layout.fillWidth: true
                ctl: root.ctl
            }
        }
    }
}
