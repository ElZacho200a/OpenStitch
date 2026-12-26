# Guide de prise en main

Public : utilisateur débutant. Ce tutoriel mène d'une image à un fichier de broderie avec
**OpenStitch Studio**. L'installation est décrite dans [Installation](installation.md).

Important : les fichiers produits n'ont **pas encore été validés sur une machine à broder
réelle** (voir [Limitations](limitations.md)). Faites un essai sur une chute de tissu avant tout
ouvrage.

## Deux modes

Au premier lancement, Studio demande quel mode utiliser. Le choix se change ensuite avec
**Simple / Expert**, en bas à gauche de la fenêtre.

- **Simple** : l'essentiel, guidé pas à pas (image, broderie, export). Commencez par là.
- **Expert** : les quatre espaces **Image**, **Segmentation**, **Vecteurs** et **Points**, avec
  tous les outils.

On passe de l'un à l'autre à tout moment, sur le même projet.

## 1. Choisir un point de départ

L'écran d'accueil propose une image, un texte ou un prénom, un projet ou un fichier de broderie
existant, ou une forme toute prête. On peut aussi glisser un fichier dans la fenêtre. Un logo à
quelques couleurs franches donne les meilleurs résultats.

## 2. Régler la taille et le cadre

Dans la vue **Image** :

- **Taille finale** : la largeur ou la hauteur de la broderie, en millimètres. Les proportions sont
  conservées ;
- **Cadre** : *Changer…* pour choisir celui de votre machine, puis *Ajuster au cadre* si l'image
  dépasse ;
- **Niveau de détail** : *Simple* (grandes zones), *Équilibré* (le plus courant) ou *Détaillé*
  (plus long à coudre).

## 3. Créer la broderie

Cliquez sur **Créer la broderie**. L'image est découpée en zones de couleur, puis les points de
chaque zone sont calculés. Le calcul peut être annulé. Si le résultat ne convient pas, revenez à la
vue Image, changez le niveau de détail et relancez : une confirmation est demandée avant de refaire
les zones.

## 4. Retoucher

Dans la vue **Broderie** :

- cliquez sur une zone pour changer sa couleur, sa taille ou sa place, la tourner, la dupliquer ou
  la supprimer ;
- **Points** : remplissage, satin (brillant, pour les formes étroites), contour, croisé, point de croix
  ou motif ;
- **Découper** : tracez une ligne qui traverse la zone pour la séparer en deux ;
- **Fusionner** : Ctrl+clic sur plusieurs zones, puis *Fusionner*. La dernière choisie donne sa couleur
  et ses points ;
- cliquez sur une couleur du panneau pour remplacer ce fil partout ;
- ajoutez un texte ou une forme ;
- **Réduire au cadre** si le motif est trop grand.

Chaque geste s'annule avec **Ctrl+Z**.

## 5. Regarder la couture

**Lecture** rejoue la broderie point par point. C'est le moyen le plus rapide de repérer un ordre de
couture étrange ou un long fil sauté.

## 6. Exporter pour la machine

**Exporter pour la machine…** ouvre le choix du format : DST (Tajima), PES (Brother), JEF (Janome),
VP3 (Husqvarna, Pfaff) ou EXP (Melco). Studio signale un motif qui dépasse le cadre avant d'écrire
le fichier.

Un fichier machine ne contient que des points. Enregistrez aussi votre projet `.osp` (**Ctrl+S**) :
lui seul garde l'image, les formes et les réglages.

## Aller plus loin en mode Expert

| Espace | Raccourci | À quoi il sert |
|---|---|---|
| Image | Ctrl+1 | recadrer, régler la lumière, nettoyer l'image |
| Segmentation | Ctrl+2 | choisir les couleurs, corriger les régions |
| Vecteurs | Ctrl+3 | reprendre les contours |
| Points | Ctrl+4 | choisir le type de point de chaque objet, ses réglages et l'ordre de couture |

**Ctrl+K** ouvre la palette de commandes : tapez ce que vous cherchez. Le bouton d'aide donne les
raccourcis, l'aide de l'outil actif et un résumé de ce guide.

L'auto-satin par squelette est **expérimental et non validé sur machine** : vérifiez l'aperçu avant de
broder, et préférez un tatami en cas de doute.

## Un problème ?

Voir [Dépannage](troubleshooting.md) et [Limitations](limitations.md).

## Implémentation associée

- `apps/desktop_v2/studio/qml/spaces/simple/` — mode Simple.
- `apps/desktop_v2/studio/qml/Main.qml` — en-tête, espaces, bascule Simple / Expert.
- `apps/desktop_v2/studio/qml/FilePanel.qml` — menu Fichier et exports.
