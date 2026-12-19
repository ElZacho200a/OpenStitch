// SPDX-License-Identifier: Apache-2.0
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import "."

Item {
    id: score
    objectName: "stitchScore"
    required property var controller
    required property int maxHeight
    signal dismissed()
    property bool folded: false
    property int requestedHeight: 0
    readonly property var tracks: controller.scoreTracks
    // Keep chronological passages for seeking; group their indices only once
    // per sequence, never during playback.
    readonly property var lanes: {
        const rows = []
        const passages = tracks
        for (let i = 0; i < passages.length; ++i) {
            const p = passages[i]
            if (!rows[p.lane])
                rows.push({ color: p.color, label: p.label, stitches: 0, indices: [] })
            rows[p.lane].indices.push(i)
            rows[p.lane].stitches += p.stitches
        }
        return rows
    }
    readonly property int currentLane: passage >= 0 && passage < tracks.length ? tracks[passage].lane : -1
    readonly property int total: tracks.length ? tracks[tracks.length - 1].firstStitch
                                                + tracks[tracks.length - 1].stitches : 0
    readonly property real progress: controller.scorePosition / Math.max(1, total)
    readonly property int rowHeight: Math.max(26, Theme.smallSize + 12)
    readonly property int legendWidth: Math.min(244, Math.round(width * 0.42))
    readonly property bool compact: width < 510
    readonly property int rackLeft: heading.visible ? heading.x + heading.width + 16 : 12
    readonly property int baseHeight: 60 + footer.implicitHeight
    readonly property int preferredHeight: folded ? baseHeight
        : Math.min(maxHeight, Math.max(baseHeight + 28 + rowHeight,
            requestedHeight || baseHeight + 28 + rowHeight * Math.min(8, lanes.length)))
    Keys.onEscapePressed: dismissed()

    function navigate(forward) {
        if (!controller.simActive) controller.toStart()
        switch (unit.currentIndex) {
        case 0: controller.seekScore(controller.scorePosition + (forward ? 1 : -1)); break
        case 1: forward ? controller.nextObject() : controller.previousObject(); break
        case 2: forward ? controller.nextColour() : controller.previousColour(); break
        case 3: forward ? controller.nextLayer() : controller.previousLayer(); break
        case 4: forward ? controller.toEnd() : controller.toStart(); break
        }
    }

    function clock(stitches) {
        const seconds = Math.round(stitches * 60 / Math.max(1, controller.machineSpm))
        return Math.floor(seconds / 60) + ":" + String(seconds % 60).padStart(2, "0")
    }

    // Descriptions des couleurs libres. Les références de nuancier restent prioritaires.
    function shade(c) {
        const light = c.hslLightness
        if (light < 0.055) return qsTr("Noir")
        if (light > 0.96) return qsTr("Blanc")
        if (c.hsvSaturation < 0.09) {
            if (light < 0.2) return qsTr("Anthracite")
            if (light < 0.34) return qsTr("Gris ardoise")
            if (light < 0.43) return qsTr("Gris graphite")
            if (light < 0.55) return qsTr("Gris acier")
            if (light < 0.72) return qsTr("Gris argent")
            if (light < 0.85) return qsTr("Gris clair")
            return qsTr("Gris perle")
        }
        const hue = c.hsvHue * 360
        if (hue < 15 || hue >= 345) return light > 0.68 ? qsTr("Rose") : qsTr("Rouge")
        if (hue < 43) return light < 0.4 ? qsTr("Brun") : light > 0.75 ? qsTr("Beige") : qsTr("Orange")
        if (hue < 70) return qsTr("Jaune")
        if (hue < 160) return qsTr("Vert")
        if (hue < 193) return qsTr("Turquoise")
        if (hue < 255) return light < 0.3 ? qsTr("Bleu nuit") : qsTr("Bleu")
        return hue < 300 ? qsTr("Violet") : qsTr("Framboise")
    }

    readonly property int passage: {
        if (!tracks.length) return -1
        if (!controller.simActive) return 0
        let lo = 0, hi = tracks.length
        while (lo + 1 < hi) {
            const mid = (lo + hi) >> 1
            if (tracks[mid].start <= controller.simPosition) lo = mid
            else hi = mid
        }
        return lo
    }

    component Caption: Text {
        font.family: Theme.fontFamily
        font.pixelSize: Theme.smallSize
        color: Theme.muted
        elide: Text.ElideRight
    }
    component Scrub: MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        function seekAt(px) {
            score.controller.seekScore(Math.round(Math.max(0, Math.min(1, px / Math.max(1, width))) * score.total))
        }
        onPressed: mouse => seekAt(mouse.x)
        onPositionChanged: mouse => { if (pressed) seekAt(mouse.x) }
    }

    MouseArea {
        id: grip
        objectName: "scoreGrip"
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(240, parent.width)
        height: 11
        enabled: !score.folded
        hoverEnabled: true
        cursorShape: Qt.SizeVerCursor
        property real origin
        onPressed: mouse => origin = score.height + mapToItem(null, mouse.x, mouse.y).y
        onPositionChanged: mouse => {
            if (pressed) score.requestedHeight = Math.max(1, Math.min(score.maxHeight,
                origin - mapToItem(null, mouse.x, mouse.y).y))
        }
        onDoubleClicked: score.requestedHeight = 0
        Rectangle {
            anchors.centerIn: parent
            width: 62; height: 3; radius: 1.5
            color: grip.containsMouse || grip.pressed ? Theme.accent : Theme.outline
        }
    }
    Caption {
        id: heading
        x: 14; y: 28 - height / 2
        visible: score.width >= 355
        color: Theme.foreground
        font.bold: true
        font.pixelSize: Theme.bodySize
        text: score.compact ? qsTr("Partition") : qsTr("Partition de couture")
    }
    Row {
        anchors.right: parent.right
        anchors.rightMargin: 8
        y: 28 - height / 2
        StudioButton {
            objectName: "scoreFold"
            quiet: true
            iconName: "chevron"
            iconRotation: score.folded ? -90 : 90
            tooltip: score.folded ? qsTr("Déplier les pistes") : qsTr("Replier les pistes")
            onClicked: score.folded = !score.folded
            Keys.onUpPressed: score.requestedHeight = Math.min(score.maxHeight, score.height + score.rowHeight)
            Keys.onDownPressed: score.requestedHeight = Math.max(1, score.height - score.rowHeight)
        }
        StudioButton {
            objectName: "scoreClose"
            quiet: true
            iconName: "close"
            tooltip: qsTr("Fermer la partition et afficher le motif")
            onClicked: score.dismissed()
        }
    }
    Item {
        id: body
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: 8
        y: 49
        height: Math.max(0, footer.y - y - 4)
        visible: !score.folded
        Caption {
            x: 4; y: 3
            width: score.legendWidth - 4
            color: Theme.accent
            text: score.controller.soloTrack >= 0
                  ? qsTr("Passage %1 isolé").arg(score.controller.soloTrack + 1)
                  : qsTr("%L1 / %L2 points").arg(score.controller.scorePosition).arg(score.total)
        }
        Item {
            id: ruler
            objectName: "scoreRuler"
            x: score.legendWidth + 6
            width: Math.max(1, parent.width - x - 12)
            height: 24
            readonly property int divisions: Math.max(1, Math.floor(width / 105))
            Repeater {
                model: ruler.divisions * 4 + 1
                Item {
                    id: tick
                    required property int index
                    readonly property real fraction: index / (ruler.divisions * 4)
                    x: Math.round(ruler.width * fraction)
                    height: ruler.height
                    Rectangle {
                        anchors.bottom: parent.bottom
                        width: 1; height: tick.index % 4 ? 4 : 8
                        color: tick.index % 4 ? Theme.divider : Theme.outline
                    }
                    Caption {
                        visible: tick.index % 4 === 0 && (ruler.width > 100 || tick.fraction === 1)
                        x: -width * tick.fraction
                        text: score.clock(score.total * tick.fraction)
                    }
                }
            }
            Scrub {}
        }
        ListView {
            id: sheet
            y: ruler.height + 2
            height: Math.max(0, parent.height - y)
            width: parent.width
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: score.lanes
            currentIndex: score.currentLane
            highlightMoveDuration: 0
            Controls.ScrollBar.vertical: Controls.ScrollBar {}
            Caption {
                anchors.centerIn: parent
                visible: sheet.count === 0
                text: qsTr("Aucun point à lire")
            }
            delegate: Rectangle {
                id: lane
                required property int index
                required property var modelData
                readonly property bool current: index === score.currentLane && score.controller.simActive
                readonly property bool solo: current && score.controller.soloTrack >= 0
                readonly property int selectedPassage: current ? score.passage : modelData.indices[0]
                width: sheet.width - 12
                height: score.rowHeight
                radius: Theme.radius
                color: current ? Theme.accentSoft : index % 2 ? Theme.surface : Theme.panel
                StudioButton {
                    objectName: "scoreSpool" + lane.index
                    width: score.legendWidth
                    height: parent.height
                    quiet: true
                    active: lane.solo
                    tooltip: qsTr("%1 · %2 points · %3").arg(lane.modelData.label)
                             .arg(lane.modelData.stitches).arg(lane.solo ? qsTr("Tout afficher") : qsTr("Isoler ce passage"))
                    onClicked: lane.solo ? score.controller.stopSimulation() : score.controller.isolateTrack(lane.selectedPassage)
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 4
                        anchors.rightMargin: 4
                        spacing: 6
                        Caption { text: lane.index + 1; color: lane.current ? Theme.accent : Theme.muted }
                        Rectangle {
                            implicitWidth: 10; implicitHeight: 10; radius: 5
                            color: lane.modelData.color
                            border.color: Theme.outline
                        }
                        Caption {
                            objectName: "scoreShade" + lane.index
                            Layout.fillWidth: true
                            text: lane.modelData.label.startsWith("#")
                                  ? score.shade(lane.modelData.color) : lane.modelData.label
                            color: Theme.foreground
                            font.bold: lane.current
                        }
                        Caption { visible: score.width > 420; text: qsTr("%L1 pts").arg(lane.modelData.stitches) }
                    }
                }
                Item {
                    x: ruler.x; width: ruler.width; height: parent.height
                    Rectangle {
                        width: parent.width; height: 1
                        anchors.verticalCenter: parent.verticalCenter
                        color: Theme.divider
                    }
                    Repeater {
                        model: lane.modelData.indices
                        Rectangle {
                            id: segment
                            required property int modelData
                            objectName: "scoreSegment" + modelData
                            readonly property var block: score.tracks[modelData]
                            readonly property bool current: lane.current && score.passage === modelData
                            x: block ? parent.width * block.firstStitch / Math.max(1, score.total) : 0
                            width: block ? Math.min(parent.width - x, Math.max(2, parent.width * block.stitches / Math.max(1, score.total))) : 0
                            anchors.verticalCenter: parent.verticalCenter
                            height: current ? 16 : 12
                            radius: 4
                            gradient: Gradient {
                                GradientStop { position: 0; color: Qt.lighter(lane.modelData.color, 1.28) }
                                GradientStop { position: 0.42; color: lane.modelData.color }
                                GradientStop { position: 1; color: Qt.darker(lane.modelData.color, 1.28) }
                            }
                            border.color: current ? Theme.foreground : Theme.outline
                            opacity: score.controller.soloTrack < 0 || current ? 1 : 0.35
                        }
                    }
                    Scrub {}
                }
            }
        }
        Rectangle {
            objectName: "scoreNeedle"
            visible: score.total > 0
            x: ruler.x + Math.round(score.progress * ruler.width) - 1
            y: 19
            width: 2; height: Math.max(0, parent.height - y)
            color: Theme.accent
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 8; height: 8; radius: 2
                rotation: 45
                color: Theme.accent
            }
        }
    }
    Flickable {
        id: footer
        objectName: "scoreTransport"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 8
        implicitHeight: transport.implicitHeight + 4
        contentHeight: height
        contentWidth: transport.width
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.HorizontalFlick
        Controls.ScrollBar.horizontal: Controls.ScrollBar {}

        RowLayout {
        id: transport
        width: Math.max(implicitWidth, footer.width)
        spacing: 4
        StudioButton {
            objectName: "scorePlay"
            emphasized: true
            enabled: score.passage >= 0
            text: score.controller.playing ? qsTr("Pause") : qsTr("Lire")
            onClicked: score.controller.playing ? score.controller.pause() : score.controller.play()
        }
        StudioButton {
            objectName: "scorePrevious"
            quiet: true
            iconName: "chevron"
            iconRotation: 180
            tooltip: qsTr("Reculer · %1").arg(unit.currentText)
            enabled: score.controller.simActive && score.controller.simPosition > 0
            onClicked: score.navigate(false)
        }
        StudioComboBox {
            id: unit
            objectName: "scoreUnit"
            implicitWidth: 102
            Accessible.name: qsTr("Unité de navigation")
            model: [qsTr("Point"), qsTr("Objet"), qsTr("Couleur"), qsTr("Calque"), qsTr("Motif")]
        }
        StudioButton {
            objectName: "scoreNext"
            quiet: true
            iconName: "chevron"
            tooltip: qsTr("Avancer · %1").arg(unit.currentText)
            enabled: score.total > 0 && (!score.controller.simActive
                     || score.controller.simPosition < score.controller.simTotal)
            onClicked: score.navigate(true)
        }
        StudioButton {
            objectName: "scoreStart"
            enabled: score.passage >= 0
            text: score.compact ? qsTr("Début") : qsTr("Début du fil")
            tooltip: qsTr("Revenir au début du passage en cours")
            onClicked: {
                score.controller.pause()
                score.controller.simPosition = score.tracks[score.passage].start
            }
        }
        StudioButton {
            objectName: "scoreAll"
            text: qsTr("Tout")
            tooltip: qsTr("Afficher le motif complet")
            onClicked: score.controller.stopSimulation()
        }
        StudioSlider {
            Layout.fillWidth: true
            Layout.preferredWidth: 90
            Accessible.name: qsTr("Position dans la partition")
            enabled: score.passage >= 0
            from: 0; to: Math.max(1, score.total); stepSize: 1
            value: score.controller.scorePosition
            onMoved: score.controller.seekScore(Math.round(value))
        }
        Caption {
            text: qsTr("%1 / %2").arg(score.clock(score.controller.scorePosition)).arg(score.clock(score.total))
        }
        StudioComboBox {
            implicitWidth: 78
            Accessible.name: qsTr("Vitesse de lecture")
            model: [1, 5, 20, 60, 200]
            displayText: "×" + score.controller.simSpeed
            currentIndex: model.indexOf(score.controller.simSpeed)
            onActivated: score.controller.simSpeed = model[currentIndex]
        }
        }
    }
}
