// SPDX-License-Identifier: Apache-2.0
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import "../.."

// Mode Simple, étape « Couleurs » (UX-NOVICE-02) : les fils retenus dans l'image et ce que chacun
// devient. L'aperçu est sur le canevas ; survoler une ligne y montre ses zones.
ColumnLayout {
    id: panel
    objectName: "simpleColourPanel"
    required property var space
    readonly property var plan: space.plan
    readonly property var rows: plan ? plan.rows : []
    readonly property var roles: [
        { id: "fill", label: qsTr("Remplir") },
        { id: "detail", label: qsTr("Trait") },
        { id: "omit", label: qsTr("Ne pas broder") }
    ]
    spacing: 8

    function rowLabel(row) {
        if (row.fabric === "outer")
            return qsTr("Fond")
        if (row.fabric === "inner")
            return qsTr("Fond dans le motif")
        return row.percent < 1 ? qsTr("< 1 %") : qsTr("%1 %").arg(Math.round(row.percent))
    }

    StudioLabel { Layout.fillWidth: true; role: "heading"; text: qsTr("Choisir les couleurs") }
    StudioLabel {
        Layout.fillWidth: true
        text: qsTr("« Remplir » couvre la zone. « Trait » suit les contours et les lettres, cousus par-dessus. « Ne pas broder » laisse voir le tissu.")
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 6
        StudioLabel {
            objectName: "simpleColourCount"
            Layout.fillWidth: true
            role: "body"
            font.weight: Theme.strongWeight
            text: panel.plan && panel.plan.sewnCount === 1 ? qsTr("1 couleur de fil")
                                                           : qsTr("%1 couleurs de fil").arg(panel.plan ? panel.plan.sewnCount : 0)
        }
        StudioButton {
            objectName: "simpleFewerColours"
            implicitHeight: 28
            text: qsTr("Moins")
            textSize: Theme.smallSize
            enabled: panel.plan !== null && !panel.space.working && panel.plan.colourCount > 2
            tooltip: qsTr("Réduire le nombre de couleurs : les teintes proches se réunissent")
            disabledReason: qsTr("Deux couleurs au minimum")
            onClicked: panel.space.chooseColours(panel.space.nextColourCount(-1))
        }
        StudioButton {
            objectName: "simpleMoreColours"
            implicitHeight: 28
            text: qsTr("Plus")
            textSize: Theme.smallSize
            enabled: panel.plan !== null && !panel.space.working && panel.plan.colourCount < 24
            tooltip: qsTr("Garder plus de nuances")
            disabledReason: qsTr("24 couleurs au maximum")
            onClicked: panel.space.chooseColours(panel.space.nextColourCount(1))
        }
    }

    Repeater {
        model: panel.rows
        Rectangle {
            id: line
            required property var modelData
            required property int index
            objectName: "simpleColourRow" + index
            Layout.fillWidth: true
            implicitHeight: content.implicitHeight + 8
            radius: Theme.radius
            color: hover.hovered ? Theme.hover : "transparent"
            HoverHandler {
                id: hover
                onHoveredChanged: {
                    if (hovered)
                        panel.plan.highlighted = line.modelData.rank
                    else if (panel.plan.highlighted === line.modelData.rank)
                        panel.plan.highlighted = -1
                }
            }
            RowLayout {
                id: content
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 4
                anchors.rightMargin: 4
                spacing: 8
                StudioButton {
                    id: swatch
                    objectName: "simpleColourSwatch" + line.index
                    implicitWidth: 32
                    implicitHeight: 32
                    padding: 4
                    enabled: !panel.space.working
                    tooltip: qsTr("Changer ce fil ou le réunir avec un autre")
                    contentItem: Rectangle {
                        radius: Theme.radius - 2
                        color: line.modelData.hex
                        opacity: line.modelData.role === "omit" ? 0.35 : 1
                        border.width: 1
                        border.color: Theme.outline
                    }
                    onClicked: {
                        colourMenu.row = line.modelData
                        colourMenu.openAt(swatch)
                    }
                }
                StudioLabel {
                    Layout.fillWidth: true
                    tone: line.modelData.role === "omit" ? "muted" : "foreground"
                    elide: Text.ElideRight
                    wrapMode: Text.NoWrap
                    text: panel.rowLabel(line.modelData)
                          + (line.modelData.merged.length > 0 ? " +" + line.modelData.merged.length : "")
                }
                StudioComboBox {
                    objectName: "simpleColourRole" + line.index
                    Layout.preferredWidth: 128
                    enabled: !panel.space.working
                    model: panel.roles
                    textRole: "label"
                    valueRole: "id"
                    currentIndex: panel.roles.findIndex(role => role.id === line.modelData.role)
                    Accessible.name: qsTr("Rôle de cette couleur")
                    onActivated: index => panel.plan.setRole(line.modelData.rank, panel.roles[index].id)
                }
            }
        }
    }

    Controls.Popup {
        id: colourMenu
        objectName: "simpleColourMenu"
        property var row: null
        readonly property var others: row ? panel.rows.filter(other => other.rank !== row.rank && other.fabric === "") : []
        function openAt(item) {
            const at = item.mapToItem(panel, 0, item.height + 4)
            x = 0
            y = at.y
            open()
        }
        width: panel.width
        padding: 12
        background: StudioPopupBackground { }
        contentItem: ColumnLayout {
            spacing: 8
            StudioButton {
                objectName: "simpleColourChange"
                Layout.fillWidth: true
                text: qsTr("Choisir un autre fil…")
                iconName: "thread"
                onClicked: {
                    const row = colourMenu.row
                    colourMenu.close()
                    panel.space.pickPlanColour(row.rank, row.hex)
                }
            }
            StudioLabel {
                Layout.fillWidth: true
                visible: colourMenu.others.length > 0
                text: qsTr("Réunir avec :")
            }
            Flow {
                Layout.fillWidth: true
                visible: colourMenu.others.length > 0
                spacing: 6
                Repeater {
                    model: colourMenu.others
                    StudioButton {
                        id: other
                        required property var modelData
                        required property int index
                        objectName: "simpleColourMerge" + index
                        implicitWidth: 32
                        implicitHeight: 32
                        padding: 4
                        tooltip: qsTr("Coudre les deux couleurs avec ce fil")
                        contentItem: Rectangle {
                            radius: Theme.radius - 2
                            color: other.modelData.hex
                            border.width: 1
                            border.color: Theme.outline
                        }
                        onClicked: {
                            const from = colourMenu.row.rank, to = modelData.rank
                            colourMenu.close()
                            panel.plan.mergeInto(from, to)
                        }
                    }
                }
            }
            StudioLabel {
                Layout.fillWidth: true
                visible: separated.count > 0
                text: qsTr("Réunies ici, cliquez pour séparer :")
            }
            Flow {
                Layout.fillWidth: true
                visible: separated.count > 0
                spacing: 6
                Repeater {
                    id: separated
                    model: colourMenu.row ? colourMenu.row.merged : []
                    StudioButton {
                        id: joined
                        required property var modelData
                        required property int index
                        objectName: "simpleColourSeparate" + index
                        implicitWidth: 32
                        implicitHeight: 32
                        padding: 4
                        contentItem: Rectangle {
                            radius: Theme.radius - 2
                            color: joined.modelData.hex
                            border.width: 1
                            border.color: Theme.outline
                        }
                        onClicked: {
                            const rank = modelData.rank
                            colourMenu.close()
                            panel.plan.separate(rank)
                        }
                    }
                }
            }
        }
    }
}
