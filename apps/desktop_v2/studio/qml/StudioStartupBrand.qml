// SPDX-License-Identifier: Apache-2.0
import QtQuick
import "."

Item {
    id: startup
    property bool opening: false
    readonly property bool shown: card.active
    property bool delayed: false

    onOpeningChanged: {
        if (!opening)
            delayed = false
    }

    Timer {
        interval: 120
        running: startup.opening
        onTriggered: startup.delayed = true
    }

    Loader {
        id: card
        anchors.centerIn: parent
        active: startup.opening && startup.delayed
        sourceComponent: Rectangle {
            id: splashCard
            objectName: "startupBrandCard"
            property bool revealed: false
            width: 248
            height: 184
            color: Theme.panel
            radius: Theme.radius
            border.width: 1
            border.color: Theme.border

            StudioBrand {
                id: emblem
                objectName: "startupBrandEmblem"
                splash: true
                width: 104
                height: 104
                anchors.horizontalCenter: parent.horizontalCenter
                y: 20
                visible: splashCard.revealed || Theme.reducedMotion
            }

            Path {
                id: threadPath
                startX: 66; startY: 279
                PathCubic { x: 82; y: 197; control1X: 25; control1Y: 264; control2X: 38; control2Y: 225 }
                PathCubic { x: 226; y: 203; control1X: 148; control1Y: 175; control2X: 179; control2Y: 220 }
                PathCubic { x: 211; y: 69; control1X: 302; control1Y: 193; control2X: 301; control2Y: 96 }
                PathMove { x: 163; y: 63 }
                PathCubic { x: 103; y: 139; control1X: 94; control1Y: 59; control2X: 64; control2Y: 111 }
            }

            Canvas {
                id: thread
                objectName: "startupBrandThread"
                property real phase: 0
                property bool artworkReady: false
                readonly property url artwork: "qrc:/studio/brand/demarrage-fil-" + emblem.iconVariant + ".png"
                anchors.fill: emblem
                visible: !emblem.visible

                function loadArtwork() {
                    if (!available || !visible)
                        return
                    if (isImageLoaded(artwork)) {
                        artworkReady = true
                        drawThread.restart()
                    } else {
                        loadImage(artwork)
                    }
                }

                onAvailableChanged: loadArtwork()
                onVisibleChanged: loadArtwork()
                onArtworkChanged: {
                    artworkReady = false
                    loadArtwork()
                }
                onImageLoaded: {
                    if (!visible)
                        return
                    artworkReady = isImageLoaded(artwork)
                    if (artworkReady)
                        drawThread.restart()
                    else if (isImageError(artwork))
                        splashCard.revealed = true
                }
                onPhaseChanged: requestPaint()
                onPaint: {
                    const context = getContext("2d")
                    context.reset()
                    context.clearRect(0, 0, width, height)
                    if (!isImageLoaded(artwork))
                        return
                    context.scale(width / 320, height / 320)
                    context.beginPath()
                    for (let i = 0; i <= Math.floor(phase * 64); ++i) {
                        const point = threadPath.pointAtPercent(i / 64)
                        context.moveTo(point.x + 30, point.y)
                        context.arc(point.x, point.y, 30, 0, 2 * Math.PI)
                    }
                    context.clip()
                    context.drawImage(artwork, 0, 0, 320, 320)
                }
                NumberAnimation on phase {
                    id: drawThread
                    running: false
                    from: 0
                    to: 1
                    duration: 320
                    onFinished: splashCard.revealed = true
                }
                Timer {
                    interval: 200
                    running: thread.visible && !thread.artworkReady
                    onTriggered: splashCard.revealed = true
                }
            }

            Text {
                anchors.top: emblem.bottom
                anchors.topMargin: 12
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("Ouverture du fichier…")
                color: Theme.foreground
                font.family: Theme.fontFamily
                font.pixelSize: Theme.bodySize
                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }
        }
    }
}
