// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtQml
import QtQuick.Controls as Controls
import "."

// Menu contextuel du canevas (clic droit). Ouvert par `openAt` ; chaque entrée appelle l'EditController.
StudioMenu {
    id: menu
    objectName: "canvasContextMenu"
    readonly property bool hasSelection: editor.selectedCount > 0
    // Commandes propres aux points : seuls les objets brodés comptent (une forme non brodée de
    // l'espace Vecteur se déplace, se duplique et se supprime, mais n'a ni couleur ni rang).
    readonly property bool hasStitched: editor.selectedEmbroideryCount > 0
    // Espace Vecteur : « Supprimer » retire la forme et toutes ses couches de points. Espace Points :
    // l'objet, et sa forme s'il était sa dernière couche ; « Retirer les points » garde la forme.
    property bool shapeScope: false
    property real atX: 0
    property real atY: 0
    // Réglage du cadre, commun à tous les canevas (ouvert par SpaceHost).
    signal hoopRequested(real x, real y)
    // Espace Points : ouvre le panneau « Script » (SCRIPT-01) sur la sélection courante.
    property bool scriptAvailable: false
    signal scriptRequested()
    function openAt(x, y) { atX = x; atY = y; popup(x, y) }
    // Largeur = entrée la plus large : sans cela le style Basic tronque les libellés longs
    // (« Séparer en formes indépendantes », raccourcis) au lieu d'élargir le menu.
    width: { var w = 0; for (var i = 0; i < count; ++i) w = Math.max(w, itemAt(i).implicitWidth); return Math.max(w, implicitWidth) }

    StudioMenu {
        title: qsTr("Sélection")
        StudioMenuItem { text: qsTr("Tout sélectionner"); onTriggered: editor.selectAll() }
        StudioMenuItem { text: qsTr("Inverser la sélection"); onTriggered: editor.invertSelection() }
        StudioMenuItem { text: qsTr("Même couleur"); enabled: menu.hasStitched; onTriggered: editor.selectSameColor() }
        StudioMenuItem { text: qsTr("Avec les voisines"); enabled: menu.hasStitched; onTriggered: editor.selectNeighbors() }
        StudioMenuItem { text: qsTr("Désélectionner"); enabled: menu.hasSelection; onTriggered: editor.selectNone() }
    }
    StudioMenu {
        id: typeMenu
        title: qsTr("Type de points")
        Instantiator {
            model: editor.stitchTypes
            StudioMenuItem {
                required property string modelData
                text: modelData
                onTriggered: editor.selectByType(modelData)
            }
            onObjectAdded: function(index, object) { typeMenu.insertItem(index, object) }
            onObjectRemoved: function(index, object) { typeMenu.removeItem(object) }
        }
    }
    StudioMenuSeparator { }
    StudioMenuItem { objectName: "contextDuplicate"; text: qsTr("Dupliquer"); enabled: menu.hasSelection; onTriggered: editor.duplicate(5) }
    StudioMenuItem {
        objectName: "contextScript"
        text: qsTr("Script sur la sélection…")
        visible: menu.scriptAvailable
        height: visible ? implicitHeight : 0
        enabled: menu.hasStitched
        onTriggered: menu.scriptRequested()
    }
    StudioMenuItem {
        objectName: "contextDelete"
        // 0 : libellé neutre (l'entrée est grisée) ; sinon accord du nombre.
        text: menu.shapeScope
              ? (editor.selectedShapeCount === 0 ? qsTr("Supprimer")
                 : editor.selectedShapeCount === 1 ? qsTr("Supprimer 1 forme")
                 : qsTr("Supprimer %1 formes").arg(editor.selectedShapeCount))
              : (editor.selectedCount === 0 ? qsTr("Supprimer")
                 : editor.selectedCount === 1 ? qsTr("Supprimer 1 objet")
                 : qsTr("Supprimer %1 objets").arg(editor.selectedCount))
        enabled: menu.shapeScope ? editor.selectedShapeCount > 0 : menu.hasSelection
        onTriggered: menu.shapeScope ? editor.deleteShapes() : editor.deleteSelection()
    }
    // Espace Points : retirer les points SANS la forme est un choix explicite, jamais l'effet
    // silencieux de Suppr (qui supprime l'objet entier, comme dans l'espace Vecteur).
    StudioMenuItem {
        objectName: "contextRemoveStitches"
        visible: !menu.shapeScope
        height: visible ? implicitHeight : 0
        text: qsTr("Retirer les points (garder la forme)\tMaj+Suppr")
        enabled: !menu.shapeScope && menu.hasStitched
        onTriggered: editor.removeStitchesOnly()
    }
    StudioMenuSeparator { }
    // Opérations sur les formes : aussi au clic droit, là où la main est déjà.
    StudioMenu {
        id: shapesMenu
        objectName: "contextShapesMenu"
        readonly property var vec: typeof vectors !== "undefined" ? vectors : null
        readonly property bool two: vec !== null && vec.selectedCount > 1
        readonly property bool some: vec !== null && vec.selectedCount > 0
        title: qsTr("Formes")
        // Largeur = entrée la plus large : sans cela le style Basic tronque les libellés longs
        // (« Séparer en formes indépendantes », raccourcis) au lieu d'élargir le menu.
        width: { var w = 0; for (var i = 0; i < count; ++i) w = Math.max(w, itemAt(i).implicitWidth); return Math.max(w, implicitWidth) }
        enabled: some
        StudioMenuItem { objectName: "contextUnion"; text: qsTr("Union\tCtrl++"); enabled: shapesMenu.two; onTriggered: shapesMenu.vec.booleanOp("union") }
        StudioMenuItem { objectName: "contextSubtract"; text: qsTr("Soustraire\tCtrl+-"); enabled: shapesMenu.two; onTriggered: shapesMenu.vec.booleanOp("subtract") }
        StudioMenuItem { text: qsTr("Intersection\tCtrl+*"); enabled: shapesMenu.two; onTriggered: shapesMenu.vec.booleanOp("intersect") }
        StudioMenuItem { text: qsTr("Exclusion\tCtrl+^"); enabled: shapesMenu.two; onTriggered: shapesMenu.vec.booleanOp("exclude") }
        StudioMenuSeparator { }
        StudioMenuItem { objectName: "contextBreakApart"; text: qsTr("Séparer en formes indépendantes\tCtrl+Maj+K"); enabled: shapesMenu.some; onTriggered: shapesMenu.vec.breakApart() }
        StudioMenuItem { text: qsTr("Simplifier"); enabled: shapesMenu.some; onTriggered: shapesMenu.vec.simplify(0.1) }
        StudioMenuItem { text: qsTr("Lisser"); enabled: shapesMenu.some; onTriggered: shapesMenu.vec.smooth(0.15) }
        StudioMenuItem { text: qsTr("Combler les trous"); enabled: shapesMenu.some; onTriggered: shapesMenu.vec.fillHoles(4) }
        StudioMenuItem { text: qsTr("Convertir en courbes"); enabled: shapesMenu.some; onTriggered: shapesMenu.vec.convertToCurves() }
    }
    StudioMenu {
        title: qsTr("Transformer")
        enabled: menu.hasSelection
        StudioMenuItem { text: qsTr("Pivoter de 90° (horaire)"); onTriggered: editor.rotate90(true) }
        StudioMenuItem { text: qsTr("Pivoter de 90° (antihoraire)"); onTriggered: editor.rotate90(false) }
        StudioMenuItem { text: qsTr("Miroir horizontal"); onTriggered: editor.mirror(true) }
        StudioMenuItem { text: qsTr("Miroir vertical"); onTriggered: editor.mirror(false) }
    }
    StudioMenu {
        title: qsTr("Ordre de couture")
        enabled: menu.hasStitched
        StudioMenuItem { text: qsTr("Mettre au premier plan"); onTriggered: editor.stack("front") }
        StudioMenuItem { text: qsTr("Avancer"); onTriggered: editor.stack("forward") }
        StudioMenuItem { text: qsTr("Reculer"); onTriggered: editor.stack("backward") }
        StudioMenuItem { text: qsTr("Mettre à l'arrière-plan"); onTriggered: editor.stack("back") }
    }
    StudioMenu {
        title: qsTr("Aligner")
        enabled: editor.selectedEmbroideryCount > 1
        StudioMenuItem { text: qsTr("À gauche"); onTriggered: editor.align("left") }
        StudioMenuItem { text: qsTr("Centrer horizontalement"); onTriggered: editor.align("centerH") }
        StudioMenuItem { text: qsTr("À droite"); onTriggered: editor.align("right") }
        StudioMenuItem { text: qsTr("En haut"); onTriggered: editor.align("top") }
        StudioMenuItem { text: qsTr("Centrer verticalement"); onTriggered: editor.align("centerV") }
        StudioMenuItem { text: qsTr("En bas"); onTriggered: editor.align("bottom") }
        StudioMenuItem { text: qsTr("Répartir horizontalement"); enabled: editor.selectedEmbroideryCount > 2; onTriggered: editor.distribute(true) }
        StudioMenuItem { text: qsTr("Répartir verticalement"); enabled: editor.selectedEmbroideryCount > 2; onTriggered: editor.distribute(false) }
    }
    StudioMenuItem { text: qsTr("Grouper"); enabled: editor.selectedEmbroideryCount > 1; onTriggered: editor.group("") }
    StudioMenuItem { text: qsTr("Dégrouper"); enabled: menu.hasStitched; onTriggered: editor.ungroup() }
    StudioMenuSeparator { }
    StudioMenuItem {
        objectName: "contextHoop"
        text: qsTr("Cadre…")
        onTriggered: menu.hoopRequested(menu.atX, menu.atY)
    }
    StudioMenu {
        id: layerMenu
        title: qsTr("Déplacer vers le calque")
        enabled: menu.hasStitched && editor.layers.length > 0
        Instantiator {
            model: editor.layers
            StudioMenuItem {
                required property var modelData
                text: modelData.name
                onTriggered: editor.moveSelectionToLayer(modelData.id)
            }
            onObjectAdded: function(index, object) { layerMenu.insertItem(index, object) }
            onObjectRemoved: function(index, object) { layerMenu.removeItem(object) }
        }
    }
}