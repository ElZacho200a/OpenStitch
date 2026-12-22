// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtQuick.Shapes
import "."

Item {
    id: icon
    property string name: ""
    property color color: Theme.muted
    implicitWidth: 20
    implicitHeight: 20
    // Icône du thème : tracé SVG (icons.json, teinté comme les icônes intégrées) ou fichier
    // (assets/icons/<nom>.svg|png, en couleurs propres). Absente : icône intégrée.
    readonly property var themed: Theme.icons[name]
    readonly property string themedPath: themed && themed.path ? themed.path : ""
    readonly property string themedSource: themed && themed.source ? themed.source : ""

    function pathForName() {
        switch (name) {
        case "select": return "M4 3 L15 11 L10 12.5 L8 17 Z M10 12.5 L14 17";
        case "pan": return "M6 10 L6 5 C6 3.5 8 3.5 8 5 L8 9 L8 3.5 C8 2 10 2 10 3.5 L10 9 L10 4.5 C10 3 12 3 12 4.5 L12 9 L12 6 C12 4.5 14 4.5 14 6 L14 12 C14 15 12 17 9 17 C7 17 6 16 5 14 L2.5 10.5 C1.5 9 3 8 4 9 Z";
        case "fit": return "M3 7 L3 3 L7 3 M13 3 L17 3 L17 7 M17 13 L17 17 L13 17 M7 17 L3 17 L3 13 M7 7 L13 7 L13 13 L7 13 Z";
        case "open": return "M2 6 L2 4 L8 4 L10 6 L16 6 L16 8 M2 6 L2 16 L15 16 L18 8 L6 8 L3 16";
        case "check": return "M3 10 L8 15 L17 5";
        case "save": return "M3 3 L14 3 L17 6 L17 17 L3 17 Z M6 3 L6 8 L13 8 L13 3 M6 17 L6 12 L14 12 L14 17";
case "undo": return "M7 4 L3 8 L7 12 M3 8 L12 8 C15.5 8 17 10 17 13 C17 16 15 16 13 16";
case "redo": return "M13 4 L17 8 L13 12 M17 8 L8 8 C4.5 8 3 10 3 13 C3 16 5 16 7 16";
case "plus": return "M4 10 L16 10 M10 4 L10 16";
        case "minus": return "M4 10 L16 10";
        case "close": return "M5 5 L15 15 M15 5 L5 15";
        case "layers": return "M2 7 L10 3 L18 7 L10 11 Z M3 11 L10 15 L17 11 M3 15 L10 19 L17 15";
        case "needle": return "M4 17 L14 3 C16 1 19 3 17 5 Z M14.5 4.5 L15.5 3.5 M4 17 C2 13 2 10 5 10 C8 10 8 15 11 15";
        case "chevron": return "M8 5 L13 10 L8 15";
        // Icônes de l'espace « Points » (type de point, outils de numérisation, panneaux).
        case "satin": return "M3 15 C6 15 6 5 3 5 M17 15 C14 15 14 5 17 5 M4 14 L16 14 M4 11 L16 11 M4 8 L16 8";
        case "fade": return "M3 4 L17 4 M3 8 L14 8 M3 12 L11 12 M3 16 L8 16 M16 10 L16 16 M13 13 L19 13";
        case "guide": return "M3 16 L16 4 M16 4 L11 5 M16 4 L15 9 M3 10 L7 10 M3 14 L5 14";
        case "break": return "M3 6 L8 6 M12 6 L17 6 M3 14 L17 14 M10 2 L8 18";
        case "rungs": return "M4 3 L4 17 M16 3 L16 17 M4 6 L16 6 M4 10 L16 10 M4 14 L16 14";
        case "dirbars": return "M3 4 C7 8 7 12 3 16 M17 4 C13 8 13 12 17 16 M5 6 L15 4 M6 10 L14 10 M5 14 L15 16";
        case "stitches": return "M3 14 L7 6 L11 14 L15 6 L17 10 M3 14 L3 14 M5 17 L7 17 M12 17 L14 17";
        case "text": return "M4 5 L4 3.5 L16 3.5 L16 5 M10 3.5 L10 16.5 M7.5 16.5 L12.5 16.5";
        case "eyedropper": return "M13 3 L17 7 M12 4 L16 8 L8 16 L4 16 L4 12 Z M4 16 L2.5 17.5";
        case "measure": return "M2 13 L13 2 L18 7 L7 18 Z M5 10 L7 12 M8 7 L10 9 M11 4 L13 6";
        case "script": return "M7 5 L2.5 10 L7 15 M13 5 L17.5 10 L13 15 M11.5 3.5 L8.5 16.5";
        case "applique": return "M3 10 C3 5 8 3 10 3 C13 3 17 5 17 10 C17 14 13 17 10 17 C6 17 3 14 3 10 Z M7 10 L9 12 L13 8";
        case "pull": return "M3 10 L17 10 M3 10 L6 7 M3 10 L6 13 M17 10 L14 7 M17 10 L14 13 M10 4 L10 7 M10 13 L10 16";
        case "view": return "M2 10 C5 5 15 5 18 10 C15 15 5 15 2 10 Z M10 7.5 A2.5 2.5 0 1 1 9.99 7.5";
        case "thread": return "M6 3 L14 3 L14 6 L6 6 Z M6 6 L6 17 L14 17 L14 6 M6 9 L14 9 M6 12 L14 12 M6 15 L14 15";
        case "analysis": return "M3 17 L3 3 M3 17 L17 17 M6 14 L6 10 M10 14 L10 6 M14 14 L14 8";
        case "play": return "M6 3.5 L16 10 L6 16.5 Z";
        case "pause": return "M7 4 L7 16 M13 4 L13 16";
        case "image": return "M3 4 L17 4 L17 16 L3 16 Z M3 14 L8 9 L12 13 L14 11 L17 14 M13 7 L13.5 7";
        case "realistic": return "M10 2 L12 8 L18 10 L12 12 L10 18 L8 12 L2 10 L8 8 Z";
        case "link": return "M8 12 L12 8 M7 9 L5 11 C3.5 12.5 3.5 15 5 16 C6.5 17 8.5 16.5 9.5 15 L11 13 M13 11 L15 9 C16.5 7.5 16.5 5 15 4 C13.5 3 11.5 3.5 10.5 5 L9 7";
        case "edit": return "M3 17 L3 13 L13 3 L17 7 L7 17 Z M11 5 L15 9";
        case "tree": return "M4 3 L4 17 M4 6 L10 6 M4 11 L10 11 M4 16 L10 16 M10 4 L17 4 L17 8 L10 8 Z";
        case "list": return "M4 5 L17 5 M4 10 L17 10 M4 15 L17 15";
        // En-tête : palette de commandes (invite « >_ » : une loupe se confondait avec le zoom),
        // préférences (curseurs), aide (bulle « ? »).
        case "command": return "M3 4.5 L17 4.5 L17 15.5 L3 15.5 Z M6 8 L8.5 10 L6 12 M10 12.5 L14 12.5";
        case "settings": return "M3 5 L17 5 M3 10 L17 10 M3 15 L17 15 M7 3 L7 7 M13 8 L13 12 M9 13 L9 17";
        case "help": return "M10 2.5 A7.5 7.5 0 1 1 9.99 2.5 M7.5 8 C7.5 5.5 12.5 5.5 12.5 8 C12.5 10 10 10 10 12 M10 14.5 L10 15";
        // Corriger (espace Points) : clé plate, distincte du graphique de l'Analyse.
        case "fix": return "M12.5 3 C10 3 8.5 5 9 7.5 L3 13.5 C2 14.5 3.5 17 5 16 L11 10 C13.5 10.5 16 9 16.5 6.5 L14 7.5 L12.5 6 L13.5 3.5 Z";
        // Outils de la barre latérale des espaces (CanvasToolRail).
        case "crop": return "M5 2 L5 15 L18 15 M2 5 L15 5 L15 18";
        case "transparent": return "M3 3 L17 3 L17 17 L3 17 Z M3 10 L10 10 L10 17 M10 3 L10 10 L17 10";
        case "rectangle": return "M3 5 L17 5 L17 15 L3 15 Z";
        case "square": return "M4 4 L16 4 L16 16 L4 16 Z";
        case "circle": return "M3.5 10 A6.5 6.5 0 1 1 16.5 10 A6.5 6.5 0 1 1 3.5 10 Z";
        case "star": return "M10 2.5 L12.2 7.6 L17.7 8.1 L13.5 11.8 L14.8 17.2 L10 14.3 L5.2 17.2 L6.5 11.8 L2.3 8.1 L7.8 7.6 Z";
        case "heart": return "M10 17 C4 12.5 2.5 10 2.5 7.3 A3.9 3.9 0 0 1 10 5.8 A3.9 3.9 0 0 1 17.5 7.3 C17.5 10 16 12.5 10 17 Z";
        case "ellipse": return "M2.5 10 A7.5 5.5 0 1 1 17.5 10 A7.5 5.5 0 1 1 2.5 10 Z";
        case "polygon": return "M3 15 L5 5 L12 3 L17 9 L12 17 Z";
        case "regular": return "M10 2.5 L16.5 6.25 L16.5 13.75 L10 17.5 L3.5 13.75 L3.5 6.25 Z";
        case "bezier": return "M3 16 C3 8 17 12 17 4 M3 16 L7 10 M17 4 L13 10";
        case "freeform": return "M3 14 C5 8 7 16 10 10 C12 6 14 14 17 6";
        case "node": return "M3 15 L10 4 L17 15 Z M1.5 13.5 L4.5 13.5 L4.5 16.5 L1.5 16.5 Z M8.5 2.5 L11.5 2.5 L11.5 5.5 L8.5 5.5 Z M15.5 13.5 L18.5 13.5 L18.5 16.5 L15.5 16.5 Z";
        case "lasso": return "M10 3 C15 3 18 5.5 18 8.5 C18 11.5 14.5 13.5 10 13.5 C5.5 13.5 2 11.5 2 8.5 C2 5.5 5 3 10 3 Z M7 13 C6 15 6 16.5 8 17 C10 17.5 10.5 16 10 14";
        case "knife": return "M3 17 L14 6 L17 3 L16 8 L6 18 Z M11 9 L13 11";
        case "warp": return "M3 7 C6 4 8 10 11 7 C14 4 16 10 17 7 M3 13 C6 10 8 16 11 13 C14 10 16 16 17 13";
        case "bucket": return "M4 9 L10 3 L16 9 L10 15 Z M4 9 L16 9 M17 12 C17 14 18 15 18 16 A1 1 0 1 1 16 16 C16 15 17 14 17 12";
        case "detail": return "M8.5 3 A5.5 5.5 0 1 1 8.49 3 M12.5 12.5 L17 17 M6 8.5 L11 8.5 M8.5 6 L8.5 11";
        case "detail-erase": return "M8.5 3 A5.5 5.5 0 1 1 8.49 3 M12.5 12.5 L17 17 M6 8.5 L11 8.5";
        case "linework": return "M2 11 C4 5 6 14 9 8 C11 4 13 9 16 3 M13 16 L18 16 M15.5 13.5 L15.5 18.5";
        case "linework-erase": return "M2 11 C4 5 6 14 9 8 C11 4 13 9 16 3 M13 16 L18 16";
        case "brush": return "M17 3 L9 11 M9 11 C6 11 5 13 5 14 C5 16 3 17 3 17 C6 17 9 16 9 13 Z";
        // Calques : visibilité et verrou (traits seulement, couleur héritée du thème).
        case "eye": return "M2 10 C5 5 15 5 18 10 C15 15 5 15 2 10 Z M10 7.5 C11.5 7.5 12.5 8.5 12.5 10 C12.5 11.5 11.5 12.5 10 12.5 C8.5 12.5 7.5 11.5 7.5 10 C7.5 8.5 8.5 7.5 10 7.5 Z";
        case "eye-off": return "M2 10 C5 5 15 5 18 10 C15 15 5 15 2 10 Z M3 17 L17 3";
        case "lock": return "M5 9 L15 9 L15 17 L5 17 Z M7 9 L7 6 C7 3 13 3 13 6 L13 9 M10 12 L10 14";
        case "unlock": return "M5 9 L15 9 L15 17 L5 17 Z M7 9 L7 6 C7 3 12 2.5 13 5";
        case "solo": return "M10 3 C14 3 17 6 17 10 C17 14 14 17 10 17 C6 17 3 14 3 10 C3 6 6 3 10 3 Z M10 7 C11.7 7 13 8.3 13 10 C13 11.7 11.7 13 10 13 C8.3 13 7 11.7 7 10 C7 8.3 8.3 7 10 7 Z";
        case "eraser": return "M8 17 L3 12 L11 4 L17 10 L10 17 Z M7 8 L13 14 M10 17 L17 17";
        // Verrouillage d'une région (RegionTools, menu contextuel de segmentation).
        case "lock": return "M5 9 L5 17 L15 17 L15 9 Z M7 9 L7 6 C7 3 13 3 13 6 L13 9";
        // Détacher un panneau (DockPanel) dans une fenêtre séparée : cadre + flèche sortante.
        case "detach": return "M4 9 L4 16 L11 16 L11 13 M9 4 L16 4 L16 11 M16 4 L8 12";
        // Menu « Panneaux » : une fenêtre et son panneau latéral.
        case "panels": return "M3 4 L17 4 L17 16 L3 16 Z M12 4 L12 16 M13.5 7 L15.5 7 M13.5 10 L15.5 10";
        // Poignée de glisser (en-tête des DockPanel) : deux colonnes de points.
        case "grip": return "M7 5 L7 6.5 M13 5 L13 6.5 M7 9.5 L7 11 M13 9.5 L13 11 M7 14 L7 15.5 M13 14 L13 15.5";
        default: return "";
        }
    }

    Shape {
        visible: icon.themedSource.length === 0
        anchors.centerIn: parent
        width: 20
        height: 20
        scale: Math.min(icon.width, icon.height) / 20
        ShapePath {
            strokeColor: icon.color
            strokeWidth: Theme.iconStroke
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: icon.themedPath.length > 0 ? icon.themedPath : icon.pathForName() }
        }
    }
    Loader {
        active: icon.themedSource.length > 0
        anchors.fill: parent
        sourceComponent: Image {
            source: icon.themedSource
            sourceSize: Qt.size(width, height)
            fillMode: Image.PreserveAspectFit
            smooth: true
            asynchronous: false
        }
    }
}
