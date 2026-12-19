# Simulation de couture

Public : utilisateur. État : **Implémenté** (base). Les trois sections qui suivent
décrivent l'ancienne interface à widgets ; Studio est décrit plus bas.

## But

Rejouer visuellement la couture pour repérer les sauts, l'ordre et la trajectoire
de l'aiguille avant l'export.

## Fonctionnement

La barre de simulation apparaît dès qu'une séquence de points existe. Elle offre :

- un bouton **Lecture / Pause** ;
- un **curseur** qui révèle la couture jusqu'à un index de point ;
- un **compteur** « point courant / total » ;
- un **repère d'aiguille** (cercle rouge) à la position courante.

Pendant la lecture, un minuteur (~60 pas/seconde) avance l'index proportionnellement
à la taille du motif. Seule la **couche des points** est reconstruite à chaque
image (l'image de fond et les vecteurs ne sont pas recalculés), pour rester
fluide.

Limitation : la simulation est **point par point** via le curseur. Le réglage de
vitesse explicite, l'avance objet-par-objet ou couleur-par-couleur, et
l'affichage de l'objet actif ne sont **pas** exposés (le modèle en garde
l'information : chaque `StitchCommand` porte son `ObjectId` source).

## Studio : la partition de couture

Dans Studio (`apps/desktop_v2`), une seule vue réunit lecture et navigation : la
**partition de couture**, ouverte par le bouton *Partition* ou Ctrl+L. Elle remplace
l'ancienne barre de simulation. Dans l'espace Points elle déplie la bande des fils ;
ailleurs elle se pose au bas du canevas.

- À l'ouverture, le motif entier reste affiché ; la lecture ne commence qu'à la demande.
- Une **piste par fil**, dans l'ordre de première utilisation. Un fil repris plus tard
  reste sur sa piste, avec un segment par passage, placé selon les points déjà cousus.
- Un clic sur la bobine **isole un passage** (lui seul est dessiné, sauts et coupes
  masqués) ; un second clic rend tout le motif. Lire reprend au début du passage.
- Cliquer ou glisser sur la règle ou sur une piste déplace la tête de lecture.
- Reculer / avancer par point, objet, couleur, calque ou motif ; *Début du fil*, *Tout*,
  curseur de position et vitesse.
- La hauteur se règle par la poignée ou les flèches sur le bouton de repli.

La partition ne modifie pas le document : aucune étape d'annulation. Les temps affichés
sont estimés d'après la cadence machine. Toute modification du motif arrête la lecture.

## Studio : réglages rapides sur la sélection

Avec un seul objet sélectionné dans l'espace Points (outil de sélection), une barre
flottante donne la couleur, le type de points, l'écart et l'angle quand l'objet en a. Elle
disparaît pendant un geste, pendant la lecture et quand un panneau latéral est ouvert ;
Échap ou la croix la masquent jusqu'à la sélection suivante. Chaque réglage passe par la
même commande annulable que l'inspecteur (`SelectionBar.qml`).

## Implémentation associée

- `apps/desktop/main_window.cpp` — `buildSimulationToolbar`, `toggleSimulation`,
  `onSimTick`, `onSimSliderMoved`, `renderStitches`.
- `apps/desktop_v2/studio/qml/StitchScore.qml`, `view_controller.cpp` (pistes,
  `isolateTrack`, `seekScore`), `canvas_renderer.cpp` (plage de segments visible).
- `libs/stitch/include/openstitch/stitch/sequence.hpp` — `StitchSequence`,
  `StitchCommand` (avec `source`).
