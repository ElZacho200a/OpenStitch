// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtQuick.Layouts
import "../.."

// Mode Simple : lecture de la couture, point par point. Même simulation que l'Expert.
StudioCard {
    id: player
    objectName: "simplePlayer"
    required property var viewer
    required property var speeds
    implicitHeight: 52

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        spacing: 10
        StudioButton {
            objectName: "simplePlayPause"
            iconName: player.viewer.playing ? "pause" : "play"
            tooltip: player.viewer.playing ? qsTr("Pause") : qsTr("Lecture")
            onClicked: player.viewer.playing ? player.viewer.pause() : player.viewer.play()
        }
        StudioSlider {
            objectName: "simplePlayerSlider"
            Layout.fillWidth: true
            from: 0
            to: Math.max(1, player.viewer.simTotal)
            stepSize: 1
            value: player.viewer.simPosition
            Accessible.name: qsTr("Avancement de la couture")
            onMoved: {
                player.viewer.pause()
                player.viewer.simPosition = Math.round(value)
                value = Qt.binding(() => player.viewer.simPosition)
            }
        }
        StudioLabel {
            objectName: "simplePlayerText"
            text: qsTr("%1 % cousu").arg(Math.floor(100 * player.viewer.simPosition / Math.max(1, player.viewer.simTotal)))
        }
        StudioButton {
            objectName: "simplePlayerSpeed"
            quiet: true
            text: "×" + Math.round(player.viewer.simSpeed)
            tooltip: qsTr("Vitesse de lecture : cliquez pour changer")
            onClicked: {
                const next = player.speeds.find(speed => speed > player.viewer.simSpeed)
                player.viewer.simSpeed = next === undefined ? player.speeds[0] : next
            }
        }
        StudioButton {
            objectName: "simplePlayerClose"
            text: qsTr("Fermer")
            onClicked: player.viewer.stopSimulation()
        }
    }
}
