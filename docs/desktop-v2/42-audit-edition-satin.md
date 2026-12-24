# 42. Audit de l'édition des satins dans Studio (2026-12-23)

Périmètre : les outils **Colonne satin**, **Nouvelle colonne satin** et **Barreaux directionnels**
de l'espace Points, le panneau **Satin**, et les services `satin_column`, `satin_dir_bars` et
`node_edit`. Le calcul des points (`stitch_generation`, `auto_satin`) n'est pas modifié.

Méthode : lecture du code, puis un test à la souris ou au clavier par défaut, écrit et vu en échec
**avant** la correction (`satinAudit*` dans `tests/unit/desktop_v2/test_studio_digitize2.cpp`), puis
captures avant et après. Les défauts 23 à 25 ont été vus en corrigeant les autres ; le 25 n'a pas de
test dédié, seulement les captures.

## Défauts corrigés

| # | Défaut constaté | Comportement actuel |
|---|---|---|
| 1 | Refus et défauts des gestes affichés nulle part | Résultat dans la barre d'options ; un refus ou un défaut reste, en couleur d'alerte, jusqu'au geste suivant |
| 2 | Maj+clic ne retirait jamais un barreau d'une colonne tracée à la main | Maj+clic sur toute la longueur du barreau |
| 3 | Un nœud de rail déplacé laissait ses barreaux en arrière, et les points partaient de l'ancien endroit | Les barreaux posés sur le rail le suivent, même étape ; vaut aussi pour l'outil Nœuds et les poignées de courbe |
| 4 | L'extrémité d'un barreau pouvait être lâchée hors de son rail | Elle glisse le long du rail |
| 5 | Barreau inséré au milieu de la corde, donc hors des rails dans un virage | À mi-chemin le long de chaque rail |
| 6 | Barreau tracé dans l'autre sens : rails croisés | Mis dans le sens de son voisin |
| 7 | Barreau ajouté après coup entre deux autres : colonne en zigzag | Rangé à sa place |
| 8 | Retour arrière sans effet pendant la pose | Retire le dernier barreau posé |
| 9 | Colonne verrouillée modifiable | Refus expliqué (objet ou calque) |
| 10 | Barreaux d'un satin verrouillé modifiables | Idem |
| 11 | Un barreau tracé sur un tatami en créait quinze, en plusieurs étapes | Un barreau, une étape |
| 12 | Barreau refusé : le tatami restait converti en satin | Rien ne change |
| 13 | Glisser le milieu d'un barreau en créait un second, croisé | Le barreau se déplace, même angle, extrémités sur les bords |
| 14 | Suppr sur un barreau supprimait l'objet entier | Suppr retire le barreau survolé (trait épais) ; rien dessous : un message, l'objet reste |
| 15 | Ni angle ni longueur pendant le geste | « 45.4° · 8.4 mm » près du pointeur |
| 16 | Retirer le dernier barreau en faisait revenir quatorze | La proposition n'est faite qu'à la prise de l'outil |
| 17 | Déplacement vers la même position : étape d'annulation fantôme | Refusé, sans étape |
| 18 | Alt+clic prenait toujours le rail A sur une colonne étroite | Le rail le plus proche, courbes comprises |
| 19 | Panneau : X et Y vides, nœuds comptés depuis 0, champs coupés | Position actuelle, « 1 sur 3 », deux rangées visibles |
| 20 | Aucune commande d'ensemble sur les barreaux | Nombre, **Barreaux auto** ou **Remplacer par auto**, **Tout retirer** |
| 21 | **Supprimer le barreau superflu** toujours grisé ; **Barreau dans le plus grand vide** visait toujours le premier vide | Les deux visent le bon barreau (fonctions C++ lues comme des propriétés) |
| 22 | Un nœud de rail ajouté ne pouvait plus être retiré | Maj+clic ou Suppr ; les deux extrémités du rail sont gardées |
| 23 | Outil **Points** : Suppr effaçait l'objet au lieu des points choisis | Les points choisis |
| 24 | L'écran d'accueil recouvrait le tracé dans un projet vide | Il s'efface dès qu'un outil de tracé est pris |
| 25 | Le cadre de sélection, inerte, masquait les poignées des barreaux | Masqué avec les outils de satin |

Textes : les infobulles du rail décrivaient les outils à l'envers (« tracer une colonne » modifiait) ;
les messages disent « barreau » partout, au singulier ou au pluriel réel.

Aucun type de point, aucune méthode ni aucun réglage visible n'est ajouté.

## Choix à connaître

- Un barreau à plus de 0,05 mm de son rail est considéré comme détaché exprès : il ne suit pas.
- Un barreau tracé est inséré entre deux autres seulement s'il est presque sur leur chemin (détour de
  10 % au plus) : une colonne en U tracée dans l'ordre continue par le bout.
- Retirer le dernier barreau repasse la méthode Directionnel à Squelette, ce que le générateur cousait
  déjà dans ce cas.
- Prendre l'outil Barreaux directionnels sur un satin sans barreau en propose toujours, en une étape
  annulable. À revoir avec les utilisateurs.

## Limites

- Rien n'a été cousu sur machine.
- L'outil **Guide de direction** garde l'ancien effet de Suppr (objet entier).
- L'aide des barreaux est coupée dans une fenêtre étroite ; le texte entier s'affiche au survol.
