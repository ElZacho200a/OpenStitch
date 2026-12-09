// SPDX-License-Identifier: Apache-2.0
import QtQuick
import "."

Image {
    id: brand
    property bool signature: false
    property bool splash: false
    readonly property string iconVariant: Theme.light ? "clair"
        : (Theme.themeId === "abysse" || Theme.themeId === "marin") ? Theme.themeId : "neo"

    source: "qrc:/studio/brand/" + (signature
        ? "signature-horizontale-" + (Theme.light ? "clair" : "sombre") + "-512.png"
        : splash ? "demarrage-embleme-" + iconVariant + ".png"
                 : "icone-" + iconVariant + "-64.png")
    fillMode: Image.PreserveAspectFit
    Accessible.ignored: true

    StudioIcon {
        anchors.fill: parent
        visible: !brand.signature && brand.status !== Image.Ready
        name: "needle"
        color: Theme.foreground
    }
}
