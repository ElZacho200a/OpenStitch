# Guide utilisateur détaillé

Public : utilisateur débutant et avancé. Ce chapitre documente chaque menu,
outil et raccourci **réellement présents** dans `apps/desktop/`. Pour un premier
motif pas à pas, voir le [Guide de prise en main](getting-started.md) ; pour un
problème, [Dépannage](troubleshooting.md) ; pour les mots techniques,
[Glossaire](glossary.md).

> **Ce chapitre décrit l'ancienne interface** (Qt Widgets), sauf mention « Studio ». Elle n'est pas
> installée avec la version 1.0.0. Les principes et les réglages de points restent valables, mais
> les menus et leur emplacement diffèrent dans OpenStitch Studio. Pour débuter avec Studio, suivez le
> [Guide de prise en main](getting-started.md) ; **Ctrl+K** y retrouve une commande par son nom.

## Disposition générale

L'interface place le **canevas au centre** et l'entoure de zones fonctionnelles :

```
Menus
Barre d'outils principale
Barre contextuelle (suit la sélection)
[Palette d'outils] [ CANEVAS ] [ Inspecteur ]
[Document / Ordre] [ Workflow ]
Barre de simulation (zone réservée)
Barre d'état
```

Tous les panneaux sont des **docks** redimensionnables, déplaçables et masquables
(**Ctrl+Shift+P** = mode canevas). Leur disposition, la géométrie de la fenêtre,
le **thème** et la **densité** sont mémorisés d'une session à l'autre (préférences
d'interface, distinctes du projet `.osp`).

## État d'accueil

Tant qu'aucun document n'est ouvert, le centre du canevas propose **Ouvrir une
image**, **Ouvrir un projet** et **Importer un DST**, avec une courte explication
et les cinq derniers projets (le menu Fichier ▸ Récents en garde dix).

## Ouvrir un fichier depuis l'Explorateur ou par glisser-déposer

Un fichier peut être ouvert sans passer par les menus : double-clic sur un `.osp`
(ou « Ouvrir avec » OpenStitch Studio), nom de fichier passé en argument de la
ligne de commande, ou glisser-déposer sur la fenêtre. L'application route par
extension : `.osp` (projet), `.dst` (import machine), `.svg` et images PNG/JPEG/BMP/TIFF.
Les mêmes gardes que les menus s'appliquent : si le projet courant a des
modifications non enregistrées, l'application demande d'abord d'enregistrer. Une
extension non prise en charge est signalée en barre d'état, sans rien ouvrir.

## Le canevas

La zone centrale est un canevas dont l'unité est le **millimètre** (origine au
centre, Y vers le haut). Des **règles** graduées en mm bordent le haut et la
gauche ; une **grille** adaptative et le **cadre** de broderie (rectangle rouge,
défini par l'utilisateur, cf. *Taille du cadre*) sont dessinés. La position du
curseur en mm apparaît dans la barre d'état.

Le **mode d'interaction** vient de la palette d'outils (à gauche) :

- **Sélection** (`V`) : sélectionner une région/un objet (Maj ajoute, Ctrl bascule, glisser dans le vide trace un rectangle de sélection) ; la vue se déplace au clic molette ou à Espace + glisser.
- **Déplacer la vue** (`H`) : déplacement pur (le clic ne sélectionne pas).
- **Recadrer l'image** (`M`) : glissez le cadre à conserver ; l'image est recadrée **au
  relâchement** (Échap : annuler). Le message de la barre d'état le rappelle, et une confirmation est
  demandée si des objets existent déjà (ils ne suivraient pas l'image). Pour dessiner un rectangle,
  utilisez l'outil `R`.
- **Outils de dessin** (palette de gauche) : **Rectangle** (`R`), **Ellipse** (`O`,
  Maj = cercle), **Polygone** (`P`), **Polygone régulier** (`G`, nombre de côtés
  dans la palette), **Courbe de Bézier** (`B`), **Main levée** (`L`) et **Colonne
  satin** (`S`, clics alternés côté A / côté B). Entrée ou double-clic termine
  le tracé, Retour arrière retire le dernier point, Échap l'annule.
- **Tracé ouvert** (`U`) : option, pas un outil. Cochée, le **Polygone** devient une ligne brisée ouverte (2 points suffisent) et la **Courbe de Bézier** une courbe ouverte : rien ne relie le dernier point au premier. À utiliser pour un point de contour ou un satin de bordure le long d'une ligne.
- **Couteau** (`K`) : trace une ligne qui découpe les formes traversées (voir *Menu Forme*).
- **Zoom** : molette (ancrée sous le curseur) ou barre d'outils / menu Affichage.
- **Échap** : revient à la Sélection et annule le mode fusion en cours. Quand il n'y a plus rien à annuler, Échap désélectionne les objets.

### Sélection multiple

Avec l'outil Sélection, **Maj + clic** ajoute un objet à la sélection, **Ctrl +
clic** le bascule, et **glisser dans le vide** trace un rectangle (vers la droite :
objets entièrement englobés ; vers la gauche : objets touchés ; Maj/Ctrl
s'appliquent aussi au rectangle). Une sélection de plusieurs **objets vectoriels**
se déplace d'un bloc (glisser), se
duplique (Alt + glisser) et se supprime ensemble (clic droit ▸ « Supprimer N
objets »). Les entrées qui n'ont de sens que pour un seul objet (type de points,
décaler, orientation) disparaissent alors du menu. **Les régions de segmentation**
ont leur propre sélection multiple (voir *Menu Segmentation*) ; la dernière région cliquée est la
« région active ».

La sélection d'un objet est tracée en **double contraste** (halo clair + trait
d'accent), lisible sur tout fond. Le rendu est organisé en deux couches
(image/vecteurs/régions d'une part, points d'autre part) pour rester fluide sur
de gros motifs.

## Souris et clavier

Le comportement de la souris et du clavier dans le canevas suit une **table
unique** (`apps/desktop/interaction_map.cpp`) : c'est elle qui pilote le
comportement du canevas, la ligne d'indications de la barre d'état et le
tableau ci-dessous. Principes : la **molette** zoome sous le curseur (**Ctrl + molette** aussi ;
c'est ainsi que Windows livre le pincement d'un pavé tactile), le **clic
molette** ou **Espace** + glisser déplace la vue, **Maj** ajoute à la sélection,
**Ctrl** ajoute ou retire, un **appui long** ou **Alt + clic** ouvre
« Sélectionner dessous ». La correspondance est exacte : Maj + clic n'est pas un
clic simple, et le panoramique reste disponible pendant un outil de dessin. Sous
Windows, un pavé tactile se distingue mal d'une molette : le préréglage de
navigation « Pavé tactile » (Affichage ▸ Navigation) y met en avant
Espace + glisser et Ctrl + molette.

**Espace respecte le focus clavier** : si Tab a focalisé un bouton, une case,
une liste ou un champ hors canevas, la touche reste à ce contrôle, même lorsque
le pointeur survole le canevas. Revenez au canevas pour utiliser Espace + glisser.
Les poignées conservent un dessin de 8 × 8 DIP et une cible de 22 DIP,
indépendante du zoom et du facteur d'échelle de l'écran.

Le tableau est **généré** par `openstitch_gesture_table --markdown` ; ne pas le
modifier à la main (le test `docs_gestures_in_sync` échoue si la table du code
et ce bloc divergent). Pour le régénérer, recopier la sortie de la commande
entre les deux marqueurs.

<!-- GESTURES:BEGIN -->
| Réf. | Contexte | Geste | Action |
|---|---|---|---|
| G1 | Partout | Molette | Zoom au curseur |
| G2 | Partout | Ctrl + Maj + clic molette + glisser | Zoom continu |
| G3 | Partout | Clic molette + glisser | Panoramique |
| G4 | Partout | Double-clic molette | Cadrer le design |
| G5 | Partout | Espace + glisser | Panoramique (sans clic molette) |
| G6 | Partout | Maj + molette | Défilement horizontal |
| G7 | Partout | Alt + molette | Défilement vertical |
| G8 | Partout | Défilement à deux doigts | Panoramique |
| G9 | Partout | Pincement | Zoom au curseur |
| G10 | Sélection | Clic droit | Menu contextuel |
| G10b | Déplacement | Clic droit | Menu contextuel |
| G10c | Édition de nœuds | Clic droit | Menu contextuel |
| G10d | Édition de points | Clic droit | Menu contextuel |
| G11 | Partout | Suppr | Supprimer la sélection |
| G12 | Partout | Échap | Annuler l'outil en cours |
| G13 | Partout | Ctrl + molette | Zoom au curseur |
| G14 | Partout | F | Ajuster au canevas |
| G15 | Partout | Flèches | Déplacer l'objet de 0,1 mm |
| G15b | Partout | Maj + Flèches | Déplacer l'objet de 1 mm |
| P1 | Déplacer la vue | Glisser | Panoramique |
| S1 | Sélection | Clic | Sélectionner (le vide désélectionne) |
| S2 | Sélection | Maj + clic | Ajouter à la sélection |
| S3 | Sélection | Ctrl + clic | Basculer dans la sélection |
| S3b | Sélection | Ctrl + Maj + clic | Basculer dans la sélection |
| S4 | Sélection | Appui long | Sélectionner dessous |
| S5 | Sélection | Alt + clic | Sélectionner dessous |
| S6 | Sélection | Glisser | Sélection par rectangle (vers la droite : englobe, vers la gauche : croise) |
| S7 | Sélection | Maj + glisser | Rectangle : ajouter à la sélection |
| S8 | Sélection | Ctrl + glisser | Rectangle : basculer dans la sélection |
| S8b | Sélection | Ctrl + Maj + glisser | Rectangle : basculer dans la sélection |
| S10 | Sélection | Double-clic | Entrer en édition de l'objet |
| S11 | Sélection | Survol | Surbrillance de pré-sélection |
| M1 | Déplacement | Glisser | Déplacer l'objet |
| M2 | Déplacement | Maj + glisser | Verrouiller l'axe |
| M4 | Déplacement | Alt + glisser | Dupliquer en déplaçant |
| D1 | Dessin (clics) | Clic | Ajouter un point |
| D2 | Dessin (clics) | Double-clic | Terminer le tracé |
| D2b | Dessin (clics) | Entrée | Terminer le tracé |
| D3 | Dessin (cadre) | Maj | Contraindre la forme (carré, cercle) |
| D4 | Dessin (cadre) | Alt | Dessiner depuis le centre |
| D5 | Dessin (clics) | Ctrl | Suspendre l'accroche |
| D6 | Dessin (clics) | Retour arrière | Retirer le dernier point |
| D7 | Dessin (clics) | Échap | Annuler l'outil en cours |
| N1 | Édition de nœuds | Glisser | Déplacer le nœud |
| N2 | Édition de nœuds | Maj + glisser | Verrouiller l'axe |
| N2b | Édition de nœuds | Ctrl + glisser | Suspendre l'accroche |
| N4 | Édition de nœuds | Suppr | Supprimer les nœuds sélectionnés |
| V1 | Règle | Glisser | Mesurer une distance (règle temporaire) |
| V3 | Pinceau | Glisser | Pousser / tirer le contour de la forme sélectionnée (Maj : lisser) |
| V2 | Pipette | Clic | Échantillonner la couleur et choisir un fil |
| V4 | Pot de peinture | Clic | Remplir le vide fermé entre les formes |
| V5 | Clic-pour-broder | Clic | Broder la zone de couleur sous le curseur |
| V6 | Zones de détail | Glisser | Peindre (ou gommer) une zone de détail pour la segmentation |
<!-- GESTURES:END -->

### Outils Règle et Pipette

- **Règle (Q)** : cliquez-glissez sur le canevas ; une règle temporaire affiche la
  distance en mm, les écarts Δx / Δy et l'angle (0° = est, sens antihoraire). Le
  résultat est repris dans la barre d'état et copiable (bouton **Copier la mesure**
  de la palette d'outils). La mesure est purement visuelle : aucune commande n'est
  créée, rien n'entre dans l'historique d'annulation, et la règle disparaît quand
  on change d'outil (Échap interrompt une mesure en cours). Le calcul vient de
  `geometry::measure_segment`.
- **Pipette (I)** : cliquez sur l'image affichée ; la couleur est moyennée sur
  5 × 5 pixels (`thread_palette::pick_thread`) et un petit menu propose les cinq fils
  les plus proches du nuancier choisi dans le panneau Fils (écart CIEDE2000). Choisir
  un fil l'assigne aux objets de broderie sélectionnés par la commande annulable
  `SetObjectThreadCommand` ; le menu propose aussi la couleur échantillonnée en
  couleur libre et, si le clic tombe sur une forme déjà brodée, de reprendre le fil de
  cet objet. Sans objet de broderie sélectionné, les entrées sont grisées.

Précisions sur les gestes du tableau :

- **Surbrillance** : avec l'outil Sélection, le contour en pointillés de l'objet non
  sélectionné situé sous le curseur est mis en évidence ; elle disparaît quand le
  curseur quitte le canevas ou pendant un glisser.
- **Alt** : *Alt + clic* ouvre « Sélectionner dessous », y compris sur le corps d'un
  objet déjà sélectionné ; *Alt tenu avant l'appui*, puis glisser le corps d'un objet
  **déjà sélectionné**, le **duplique** en déplaçant la copie (un seul pas
  d'annulation) ; la copie ne reprend **aucun objet de broderie** de l'original (il
  faut lui en créer un), de même que la commande « Dupliquer ». En dessin de
  rectangle, ellipse ou polygone régulier, *Alt* dessine le cadre depuis son centre
  (le point d'appui).
- **Maj** pendant un glisser verrouille l'axe dominant (objets et nœuds) ; il ne
  suspend **pas** l'accroche. **Ctrl** suspend l'accroche pendant le tracé d'un polygone
  ou d'une colonne satin et pendant le glisser d'un nœud.
- **Glisser un nœud** : le nœud ne bouge qu'après le seuil de glisser (un clic légèrement
  tremblé ne crée ni déplacement ni pas d'annulation) ; la barre d'état affiche ses
  coordonnées en mm et un cercle marque le sommet visé quand l'accroche est active ;
  **Échap** annule le glisser sans rien modifier.
- **Redimensionner** : les quatre poignées carrées (zone de 22 px, curseur diagonal propre
  à chaque coin) redimensionnent autour du coin opposé ; **Maj** conserve les proportions,
  un cadre en pointillés et « Taille : L × H mm » (barre d'état) montrent le résultat,
  **Échap** annule. La forme ne peut ni être retournée par inadvertance (miroir) ni
  tomber sous 5 % de sa taille.
- **Accrochage des nœuds au glisser** (Affichage ▸ *Accrochage des nœuds au
  glisser*, réglage `edit/snapNodesOnDrag`, **désactivé par défaut**) : un nœud
  relâché à moins de 1 mm (et 10 px) d'un sommet d'un autre objet s'y accroche ;
  Ctrl pendant le glisser l'évite. La bascule **Accroche** de la barre d'état reflète
  et pilote ce réglage. Glisser un objet entier n'a pas d'accroche.


## Menu Fichier

| Action | Raccourci | Effet |
|---|---|---|
| Nouveau projet | Ctrl+N | Repart d'un document vierge (voir ci-dessous) |
| Ouvrir… | Ctrl+O | Ouvre un projet `.osp`, un fichier de broderie (DST/PES/JEF/EXP), un SVG ou une image selon l'extension ; propose d'enregistrer le projet en cours |
| Importer une image ou un SVG… | Ctrl+Maj+I | Charge PNG/JPEG/BMP/TIFF ou SVG puis demande la taille physique ; propose d'enregistrer le projet en cours |
| Enregistrer le projet | Ctrl+S | Réécrit le `.osp` courant (demande où enregistrer la première fois) |
| Enregistrer le projet sous… | Ctrl+Maj+S | Écrit le document dans un nouveau `.osp`, qui devient le fichier courant |
| Ouvrir un projet… | — | Recharge un `.osp` |
| Récents | — | Sous-menu des 10 derniers projets ouverts ou enregistrés (voir ci-dessous) |
| Vider la liste des récents | — | Efface la liste |
| Exporter une broderie machine… | Ctrl+E | Dialogue : format (DST, PES, JEF, EXP), options (coupes, arrêts, changements de couleur) et résumé pré-export (dimensions, points, analyse, limites du format) ; puis le fichier, avec l'extension du format (points uniquement). Pour un **DST** ou un **EXP**, la case « Écrire aussi le fichier de couleurs à côté » écrit un second fichier de même nom (`.csv` lisible dans un tableur, ou `.inf` binaire) qui liste les fils, un par bloc de couleur |
| Importer une broderie machine… | — | Relit un `.dst`, `.pes`, `.jef` ou `.exp` comme séquence de points, avec les couleurs de fil pour PES et JEF, ou pour DST et EXP celles d'un fichier de couleurs voisin (`.inf` puis `.csv`, même nom) s'il existe ; un fichier de couleurs absent ou invalide n'empêche jamais l'import (propose d'enregistrer le projet en cours) ; le glisser-déposer accepte les mêmes extensions |
| Exporter l'image (PNG, JPEG)… | — | Image du motif brodé pour un devis ou un client (HP-FMT-011). Dialogue : résolution (px/mm), marge, fond de tissu opaque ou transparent (PNG), qualité Rapide ou Haute, format PNG ou JPEG (qualité réglable) ; la taille de l'image en pixels est annoncée et la résolution est abaissée si l'image serait trop grande. Le rendu est celui du rendu réaliste (fils texturés) de la séquence effective, avec la couleur des objets ; un gros motif est calculé derrière une fenêtre d'attente. L'écriture est atomique |
| Fiche de production… | — | Aperçu, impression ou export PDF A4 d'une fiche (dimensions, points, temps estimé, blocs de couleur, avertissements, notes) ; voir [fiche de production](production-sheet.md) |
| Importer un DXF… / Exporter en DXF… | — | Échange de contours vectoriels avec un logiciel de dessin (les points ne sont pas concernés) |
| Quitter | Ctrl+Q | Ferme l'application |

**Nouveau projet** : si le document courant a été modifié, une garde propose
d'enregistrer, d'abandonner les modifications ou d'annuler — la même que celle
de la fermeture de la fenêtre. Le document repart à vide (aucune image, aucun
objet, aucune région), la pile Annuler/Rétablir est vidée, et **tout l'état
d'édition de la fenêtre est relâché** : sélections, mode d'édition des points,
modes satin (barreaux et rails), guides de direction, tracé en cours
(polygone, main levée, colonne satin, Bézier) et simulation. L'outil revient à
Sélection. Cette réinitialisation est partagée par tous les chemins qui
remplacent le document (ouvrir une image, un SVG, un projet, importer un DST).

**Import** : le dialogue affiche un aperçu, les dimensions en pixels, la
résolution (**mm/pixel et dpi**) en direct, la taille du cadre, et **alerte si l'image
dépasse le cadre**. La taille proposée d'emblée **tient dans le cadre** (96 dpi, ramenée au cadre
si besoin) et **Ajuster au cadre** y revient en un clic ; le cadre et sa marge
sont conservés à l'import. **Conserver les proportions** est imposé et expliqué
dans son infobulle : le projet utilise une seule résolution mm/pixel. Modifier
la hauteur ajuste la largeur et inversement ; les bornes des champs respectent
le ratio. L'étirement raster anisotrope n'est pas implémenté (l'ancien choix
de hauteur indépendante était ignoré). Le dossier du dernier import est mémorisé.
**Export DST** : un **résumé** (dimensions, points, sauts,
coupes, changements de couleur, fil estimé, cadre, dépassement éventuel) est
présenté avant écriture, avec un rappel que le DST ne conserve pas les objets.
**Fichier de couleurs** (HP-FMT-009, HP-FMT-005) : le DST n'emporte que des arrêts
couleur et l'EXP aucune couleur ; le fichier compagnon écrit à côté conserve les RVB des fils
dans l'ordre des blocs. Il n'est écrit que sur demande, jamais pour PES/JEF (qui portent leurs
couleurs), et un échec d'écriture du compagnon est signalé sans invalider le motif déjà écrit.
En ligne de commande : `openstitch-cli osp2dst projet.osp motif.dst --color-file csv|inf`.
La structure du `.inf` n'est pas validée par un logiciel tiers (voir
[formats PES, JEF, EXP](formats-pes-jef-exp.md)) ; le `.csv` est le choix prudent.

**Enregistrer** : le document retient le fichier `.osp` auquel il est rattaché
(celui qu'on vient d'ouvrir ou d'enregistrer). Ctrl+S réécrit ce fichier
directement ; le sélecteur n'apparaît que pour un document encore sans fichier,
ou via **Enregistrer sous…** (Ctrl+Maj+S), qui adopte ensuite le nouveau
fichier. Tout changement de document (Nouveau, ouvrir une image/un SVG/un
projet, importer un DST) oublie ce rattachement, pour qu'un Ctrl+S ne puisse
jamais écraser le projet précédent. L'écriture est **atomique** (fichier
temporaire puis renommage) : une coupure en cours d'enregistrement ne détruit
pas le `.osp` existant.

Le titre de la fenêtre affiche le nom du fichier courant (ou « Sans titre ») et
un indicateur **modifié** (`*`) ; quitter avec des modifications non
enregistrées propose **Enregistrer / Ignorer / Annuler**.

### Projets récents

**Fichier ▸ Récents** liste les derniers projets ouverts ou enregistrés (10 au plus, le
plus récent en tête) et l'écran d'accueil les reprend. Un fichier qui n'existe plus est retiré
de la liste à l'ouverture suivante. La liste est une préférence de l'application,
pas du projet : elle est stockée avec les autres préférences (voir
[Installation](installation.md), « Où l'application range ses données »).

### Sauvegarde automatique et récupération

Toutes les **2 minutes**, si le document a été modifié et n'est pas vide,
l'application écrit un instantané dans son dossier de données (le message « Sauvegarde automatique à HH:MM » apparaît
brièvement dans la barre d'état). Cet instantané **ne remplace jamais votre `.osp`** : c'est un fichier à part,
dans `%APPDATA%\OpenStitch\OpenStitch Studio\autosave\`. Une fermeture normale le supprime. Si l'application
s'arrête anormalement, le démarrage suivant affiche **Récupération après un arrêt
anormal** : **Récupérer** ouvre l'instantané comme un document modifié. Si son
chemin d'origine est connu, **Ctrl+S** le réécrit ; sinon, utilisez
**Enregistrer sous…**. **Ignorer** supprime l'instantané. Un
projet jamais enregistré est proposé comme « projet sans nom ».

Après récupération, revenir au début de l'historique avec **Annuler** ne marque
pas le document comme enregistré : la demande de sauvegarde reste active
jusqu'à un enregistrement explicite.

Un document **sans image** reste un document : SVG/dessin/lettrage avec objets
de broderie et import machine seul suivent le même rafraîchissement des points,
de la simulation et des panneaux. Un design machine seul peut être enregistré
en `.osp` ; s'il est modifié, il entre aussi dans la sauvegarde automatique.

## Menu Édition

| Action | Raccourci | Effet |
|---|---|---|
| Annuler | Ctrl+Z | Défait la dernière opération (le libellé nomme l'action) |
| Rétablir | Ctrl+Maj+Z (Ctrl+Y sous Windows) | Refait l'opération annulée |
| Supprimer la sélection | Suppr | Supprime la région, l'objet de broderie ou les objets vectoriels sélectionnés |
| Dupliquer la forme | — | Duplique la forme sélectionnée |
| Décaler la forme… | — | Décale ou rétrécit la forme sélectionnée |
| Préférences — Intelligence artificielle… | — | Configure la segmentation par IA (voir *Menu Segmentation*) |
| Paramètres… | Ctrl+, | Ouvre l'onglet **Paramètres** (réglages d'interface et d'édition, voir ci-dessous) |
| Aligner la sélection | — | À gauche, centrés, à droite, en haut, centrés verticalement, en bas : range les formes sélectionnées (au moins deux) sur la boîte de la sélection, en un seul pas d'annulation |

### Paramètres et fichier de réglages

**Édition ▸ Paramètres…** (Ctrl+,) regroupe les réglages d'interface et de gestes d'édition :
opacité de la carte des régions, délai de l'appui long, accrochage des nœuds au glisser, écart
soudé par **Unir** (0,05 mm par défaut), largeur de la coupe du **Couteau** (0,02 mm) et longueur
minimale de son trait (0,5 mm). **Rétablir les défauts** remet les valeurs d'origine ; chaque
valeur est bornée. Ces réglages ne changent pas les points de broderie générés.

Tous les réglages de l'application (ceux-ci, la disposition des panneaux et la taille de la
fenêtre, le thème, les fichiers récents, les préférences IA) sont conservés dans un fichier INI,
`OpenStitch Studio.ini`, dans le dossier de configuration de l'utilisateur
(`%APPDATA%\OpenStitch` sous Windows ; le chemin exact est affiché en bas du dialogue). La
fenêtre retrouve donc son dernier cadre d'une session à l'autre. Au premier lancement, les
anciennes valeurs enregistrées dans le registre sont importées une fois dans ce fichier, qui n'est
jamais écrasé ensuite.

L'annulation couvre les opérations d'image, la segmentation (segmenter, fusionner,
supprimer, recolorer), la création et le déplacement de nœuds vectoriels, la
création d'objets de broderie, le **changement de type**, l'**orientation** d'un
remplissage, la conversion satin→tatami et le réordonnancement.

Choisir à nouveau le **type de points déjà actif** ne réinitialise pas les
paramètres, ne fusionne pas les sections d'une forme et n'ajoute pas d'étape
d'annulation. Une commande explicite d'application de réglages reste distincte.

Les libellés d'historique sont des verbes à l'infinitif (« Déplacer la forme », « Modifier :
Espacement des rangées »). Une **rafale** de modifications du même champ du même objet
(molette d'un champ, flèches du clavier, angle d'un guide) dans une fenêtre de 0,6 s ne forme
qu'**un** pas d'annulation. Le panneau **Historique** (Affichage ▸ Panneaux) liste les pas :
un clic revient à cet état, les pas annulés (en italique) restent rétablissables.

## Menu Image

Toutes ces opérations sont non destructives (pile de transformations sur
l'original) :

- Niveaux de gris ;
- Luminosité/contraste… (aperçu en direct) ;
- Débruitage léger / moyen (médian) ;
- Quantifier les couleurs… (k-means, nombre de couleurs 2–64, **aperçu en direct** sur le canevas,
  dernier choix mémorisé) ;
- Symétrie horizontale / verticale ;
- Rotation 90° horaire / antihoraire ;
- Recadrer l'image (glisser un cadre) — voir l'outil `M` ci-dessus.

## Menu Segmentation

- Segmenter l'image… (**F6** ; nombre de couleurs, taille min de région avec son équivalent en
  mm², lissage — les derniers réglages sont mémorisés). Le dialogue reste **ouvert pendant que vous
  travaillez** : chaque changement de réglage affiche, après un court délai, un **aperçu** de la
  carte des régions sur l'image, avec le nombre de régions et de couleurs et celles trop petites
  pour un remplissage. Rien n'est modifié tant que vous ne cliquez pas **Segmenter** ; fermer le
  dialogue abandonne l'aperçu. La case *Aperçu sur l'image* le masque ;
- **Palette (Studio)** — choisir des couleurs à garder telles quelles : **Prélever sur l'image**
  (ou l'outil pipette, **K**) puis cliquer ; ou épingler d'un clic une couleur proposée par
  l'aperçu. Les autres places sont complétées automatiquement, sans quasi-doublon. Un clic sur une
  couleur épinglée la libère ; **Échap** quitte la pipette. *Couleurs* reste un maximum ;
- **Zones de fondu (expérimental)** — case du panneau de segmentation de Studio, pour les
  peintures (ciels, eau, brume) : l'image est découpée à ses seuls bords nets au lieu d'être
  réduite à N couleurs ; *Fils de la palette* (2 à 16, 12 par défaut). Après **Appliquer**,
  **Mettre à jour les formes** coud chaque zone en fondu de 1 à 3 fils lus dans l'image. Selon
  l'image, plus de coupes ou des couleurs moins fidèles qu'une segmentation classique : à
  essayer, puis comparer (voir *Auto-numérisation*, « Zones de fondu ») ;
- **Fusionner les couleurs…** — panneau des couleurs de la segmentation (voir la page
  *Segmentation*) : fusionne des teintes ou réduit la palette à N couleurs, avec aperçu ;
- Segmenter avec l'IA… (régions proposées par un modèle ; grisée tant qu'aucune image n'est
  ouverte) ;
- Afficher la carte des régions (bascule, **W**) et **Opacité de la carte** (glissière 20–100 %,
  mémorisée) : baissez-la pour juger les régions d'après la photo dessous ;
- **Fusionner la sélection** (Ctrl+M ou **J**) — fusionne toutes les régions sélectionnées dans la
  dernière cliquée (la **région active**, qui garde sa couleur), en un seul pas d'annulation ;
- **Fusionner dans la voisine principale** (Ctrl+Maj+M ou **A**) — la région rejoint la voisine
  avec laquelle elle partage la plus longue frontière (aussi dans le menu contextuel d'une
  région) ;
- Fusionner avec… (puis clic sur la région cible) — absorbe toute la sélection dans la région
  cliquée. Le mode s'annonce dans la barre d'état et par un curseur « main » ; un clic sur une
  région déjà sélectionnée ou dans le vide n'annule pas le mode mais explique quoi cliquer
  (Échap annule) ;
- **Sélectionner la même couleur** (**C**), **Sélectionner les voisines** (**N**), **Tout
  sélectionner** (Ctrl+A) ;
- **Région suivante** / **Région précédente** (**Alt+→** / **Alt+←**) — parcourent les régions
  dans l'ordre de leurs numéros, avec retour au début, et sélectionnent chacune à son tour (ses
  infos s'affichent dans la barre d'état). Ni `Tab` (il sert à passer d'un panneau à l'autre) ni
  `Entrée` (valide un champ, termine un tracé) ne sont pris ;
- **Recolorer la sélection…** — un sélecteur de couleur, appliqué à toutes les régions
  sélectionnées (un pas d'annulation) ;
- **Rétablir la couleur d'origine** — rend à chaque région sa couleur moyenne dans l'image ;
- Supprimer : voir le menu Édition (Suppr) — les régions supprimées redeviennent du fond ;
- **Vectoriser la sélection** (**F7** : dernier détail utilisé, sans dialogue ; **Maj+F7** ou le menu : règle le détail) — convertit **toutes** les régions sélectionnées en objets
  vectoriels, en un seul pas d'annulation (le niveau de détail demandé s'applique à toutes et
  est mémorisé). Une région déjà vectorisée n'est jamais dupliquée : la boîte propose de
  **remplacer** son objet, de l'**ignorer** (ou de sélectionner l'objet existant) ou d'annuler.

Fusionner ou supprimer des régions **déjà vectorisées** demande quoi faire de leurs objets
(les conserver — ils ne sont pas mis à jour —, les supprimer avec les objets de broderie qui en
dépendent, ou annuler), en un seul pas d'annulation. La barre d'état permanente affiche le
**nombre de régions** de la segmentation (trop de petites régions : fusionnez-les dans leur
voisine principale).

**Survol** : sur la carte des régions, la région sous le curseur est surlignée avant le clic
(sauf si elle est déjà sélectionnée).

**Sélection multiple de régions** (carte des régions affichée) : clic = une région ;
**Ctrl + clic** ajoute ou retire une région ; **Maj + clic** en ajoute une ; un **cadre** tracé
sur la carte (objets vectoriels masqués) sélectionne les régions qu'il touche — vers la gauche —
ou qu'il contient entièrement — vers la droite ; Ctrl/Maj + cadre ajoute ou bascule. Objets
vectoriels affichés : un cadre qui ne touche aucun objet sélectionne les régions ; un cadre qui en
touche saisit les objets, et un message rappelle de les masquer (menu Affichage) pour viser les
régions. La liste
*Régions* du panneau Document accepte aussi Ctrl/Maj + clic. L'**inspecteur** montre alors le
nombre de régions, l'aire totale, la pastille de couleur de la région active (un clic ouvre le
sélecteur) et les boutons des actions ci-dessus. Le **clic droit** sur une région ouvre un menu :
fusionner la sélection ou « Fusionner dans… » (voisines classées de la plus proche à la plus
lointaine, avec leur couleur), recolorer, sélectionner, vectoriser, supprimer.

Sélection : cliquez une région ; ses statistiques (pixels, mm², RGB) s'affichent.
La dernière région cliquée est la « région active » ; fusionner, recolorer, supprimer et
vectoriser s'appliquent à toute la sélection.

### Segmentation par IA

La fonction est **facultative et n'est pas livrée avec les binaires de release** :
elle s'appuie sur un petit programme Python séparé (le « worker », dossier
`sam-worker/` du dépôt) que l'application lance et interroge. Prérequis, à
préparer vous-même :

- un **environnement Python** pour le worker, avec `torch` et `sam2` installés
  (CPU ou CUDA) en plus de `sam-worker/requirements.txt` ;
- les **fichiers de modèle** SAM 2.1 (par exemple `sam2.1_hiera_small.pt`) placés
  dans le dossier des modèles ;
- soit une distribution **WSL** (Ubuntu par défaut), soit un Python natif.

Dans **Édition ▸ Préférences — Intelligence artificielle…** : case *Activer la
segmentation par IA*, environnement (WSL ou Python natif), distribution WSL,
Python du venv, script du worker, dossier des modèles, modèle par défaut
(quatre tailles de SAM 2.1, de « Tiny (rapide) » à « Large »), processeur (automatique/CPU/GPU CUDA), résolution
maximale d'analyse, conservation des fichiers de diagnostic et niveau de
journalisation du worker. Le bouton **Tester la configuration** démarre le worker
et affiche le résultat ou l'erreur exacte dans le journal du dialogue. Lancée
depuis un dépôt cloné, l'application préremplit les chemins avec `sam-worker/` ;
un build installé sans dépôt demande de les saisir.

**Segmenter avec l'IA** : le dialogue détecte des formes (pas des couleurs) avec SAM 2. Choisissez
le modèle et le profil, **Analyser** (« Annuler l'analyse » fonctionne aussi pendant le démarrage
du worker), cochez les masques à garder, **protégez** ceux que le nettoyage ne doit pas absorber
(les infobulles des en-têtes *IoU*, *Stabilité* et *Protéger* expliquent les colonnes ; un clic sur
un en-tête trie le tableau), puis **Valider** (bouton grisé pendant le calcul). Relancer l'analyse
ou fermer avec des masques en cours de revue demande confirmation ; les réglages sont mémorisés.
Les identifiants et statistiques sont **en lecture seule** ; trier le tableau
ne change pas le masque visé par l'aperçu, la fusion ou la validation. Une fusion
hérite de la protection si au moins un de ses masques sources est protégé.
« **Après validation, créer** » choisit le résultat : des **régions éditables** (la segmentation
du document, à fusionner, recolorer puis vectoriser comme après « Segmenter l'image… »), ou
directement les **objets de broderie** (avec les options *ignorer le fond* et *détail de
vectorisation*). Une erreur de configuration s'affiche en rouge avec **Ouvrir les préférences…** et
**Afficher le détail** ; l'analyse relancée utilise alors les nouveaux réglages.

## Copier, transformer, design entier (menu Édition)

Ces actions visent les formes sélectionnées (ou la forme de la broderie
sélectionnée dans l'ordre de couture) **avec leur broderie** ; chacune est un
seul pas d'annulation.

- **Couper / Copier / Coller** (Ctrl+X / Ctrl+C / Ctrl+V) : la copie emporte la
  forme, ses objets de broderie, leurs réglages et leur fil. Chaque collage est
  décalé de 5 mm de plus que le précédent ; **Coller sur place** (Ctrl+Maj+V)
  garde la position d'origine. Le presse-papiers est du JSON au format du
  `.osp` : on peut coller dans un autre projet ou une autre fenêtre
  d'OpenStitch. Limites : un collage décalé ne garde pas les retouches manuelles
  de points ; les lettres d'un texte collées deviennent des formes ordinaires.
- **Dupliquer avec la broderie** (Ctrl+D) : copie décalée de 2 mm, broderie
  comprise (« Dupliquer la forme » ne copie que le contour).
- **Sélectionner tous les objets** (Ctrl+Maj+A) et **Sélectionner les objets de
  même couleur** (couleur de la broderie, sinon de la forme). Ctrl+A reste
  « toutes les régions ».
- **Couleur de la broderie…** : couleur libre appliquée à la broderie de toute
  la sélection (le fil de nuancier éventuel est retiré).
- **Transformer** : pivoter de 90° à gauche / à droite (Ctrl+[ / Ctrl+]),
  pivoter d'un angle (positif = sens anti-horaire), miroir horizontal /
  vertical, autour du centre de la sélection. L'orientation des rangées, les
  guides, les lignes de rupture, les dégradés et les rails des satins suivent.
- **Poignée de rotation** : quand une seule forme est sélectionnée, un carré
  plein au-dessus d'elle se glisse pour la faire pivoter autour de son centre
  (Maj : pas de 15°). Les quatre carrés des coins redimensionnent toujours.
- **Pastille de couleur de l'inspecteur** : sur un objet de broderie, le bouton
  « Couleur » ouvre le même sélecteur que *Couleur de la broderie…*.
- **Design entier** : centrer dans le cadre, ajuster à la zone brodable
  (réduit ou agrandit puis centre), redimensionner en %, pivoter de 90°,
  miroirs. Les points sont recalculés à la nouvelle taille. Un design importé
  d'un fichier machine (points sans formes) n'est pas concerné.

## Menu Forme

Opérations sur les formes vectorielles, façon « Pathfinder » : chacune est **un seul pas
d'annulation** et garde les objets de broderie de la forme conservée.

- **Fondre deux zones** (Ctrl+Maj+F) — unit deux formes remplies de couleurs différentes
  et crée un dégradé de fils entre elles (voir *Remplissage directionnel*, « Fondre deux
  zones voisines ») ;
- **Exclure** (Ctrl+Alt+X) — ne garde que ce qui appartient à une seule des formes
  sélectionnées (l'inverse d'Intersecter) ;
- **Supprimer les trous** / **Combler les petits trous…** — retire tous les trous des formes
  sélectionnées, ou seulement ceux sous une aire donnée en mm² ;
- **Unir** (Ctrl+Maj+U) — fusionne au moins deux formes sélectionnées (Maj + clic) en une seule ;
  la dernière sélectionnée garde son identité, ses réglages de point et son nom. Les autres formes
  (et leurs broderies) disparaissent. Deux formes juxtaposées séparées par un écart d'au plus
  0,05 mm (par exemple deux morceaux issus du Couteau) sont soudées en un seul contour ; les trous
  plus étroits que 0,05 mm sont comblés au passage.
- **Soustraire** (Ctrl+Alt+S) — retire de la forme la plus **basse** du document toutes les autres
  formes sélectionnées, qui sont supprimées. Un résultat vide est refusé.
- **Intersecter** (Ctrl+Alt+I) — ne garde que la partie commune à toutes les formes.
- **Séparer les morceaux** (Ctrl+Maj+B) — une forme composée de plusieurs morceaux disjoints
  devient autant d'objets.
- **Couteau** (touche **K**) — cliquez-glissez une ligne à travers une ou plusieurs formes pour
  les découper. Seul le segment tracé coupe : une forme n'est découpée que si le trait la
  traverse de part en part (il doit dépasser de chaque côté) ; un trait qui s'arrête dans la forme
  ou qui passe à côté ne fait rien. Sans sélection, toutes les formes visibles traversées sont coupées ; avec une
  sélection, seules les formes sélectionnées le sont. Le plus grand morceau garde l'identité de la
  forme d'origine ; chaque autre morceau devient un nouvel objet, avec une **copie des réglages de
  broderie** (tatami, directionnel, auto-satin ; les satins à rails et les retouches manuelles
  point par point ne sont pas copiés). La coupe retire une bande de 0,02 mm, sans effet sur la
  couture.
- **Lisser…** — pour les formes sélectionnées, réduit le nombre de nœuds et remplace les parties
  arrondies par des courbes de Bézier, sans s'écarter du tracé d'origine de plus de la tolérance
  demandée (0,2 mm par défaut ; coins francs et extrémités des tracés ouverts conservés). Une
  forme déjà lisse ou trop simple est laissée telle quelle ; si rien ne change, un message le dit.
- **Convertir en courbes** — arrondit les sommets doux des polygones sélectionnés en courbes qui
  passent par les mêmes points ; les coins francs (angle de plus de 60°) restent des coins.
  Lisser comme Convertir s'appliquent à toute la sélection en **un seul pas d'annulation**.
- **Formes prédéfinies** — sous-menu qui insère, au centre de la vue, une **étoile** (nombre de
  branches au choix), un **cœur**, une **flèche**, un **rectangle arrondi**, un **arc** ou une
  **spirale**. La taille (40 mm par défaut) est demandée ; la forme créée est un objet vectoriel
  ordinaire, sélectionné et annulable, que l'on convertit ensuite en broderie comme les autres.

## Menu Texte (lettrage)

Voir [Lettrage](lettering.md) pour le fonctionnement détaillé.

- **Outil Texte** (touche **T**) — cliquez sur le canevas : le dialogue s'ouvre, le texte est
  posé à cet endroit (début de la ligne de base, ou centre / bord droit selon l'alignement).
- **Nouveau texte…** — idem, au centre du cadre.
- **Modifier le texte…** (**F2**, double-clic sur une lettre, ou bouton de l'inspecteur) — rouvre
  le dialogue ; les lettres sont régénérées (un seul pas d'annulation). Un déplacement du texte
  entier est conservé ; les retouches faites à la main sur une lettre sont remplacées.
- **Supprimer le texte** — retire toutes les lettres.

Dans le dialogue : police (deux polices intégrées, puis polices installées), hauteur de
capitale, couleur, type de point (**Automatique** : satin pour les traits fins, tatami pour les
gros ; **Satin**, **Tatami**, **Contour**), alignement, espaces entre lettres et mots,
interligne, crénage de la police, **crénage manuel** (une paire par ligne, par exemple
`AV: -0,3 mm` : l'écart remplace celui de la police pour cette paire), **ligatures** (ff, fi,
fl… quand la police les contient), position, rotation. L'aperçu montre les contours ; les avertissements
(texte sous 5 mm, trait trop fin, lettre cousue en tatami faute de satin possible, caractère
absent de la police) s'affichent sous l'aperçu et dans le panneau Analyse.

## Recettes de points (Studio)

L'inspecteur de Studio se termine par **Recettes de points** : des points de broderie à la main
(point de tige, Holbein, point de croix, passé empiétant, treillis, point de Bayeux, semis…)
reproduits avec les types de points du moteur. Chaque vignette est **rendue par OpenStitch** sur
une forme témoin. Le champ de recherche accepte le nom français ou anglais ; les filtres
*Contours*, *Remplissages* et *Simulations* réduisent la grille. Un clic choisit la recette et
affiche sa note ; **Appliquer à la sélection** (ou un double clic) remplace le type et les
réglages des objets sélectionnés, en un seul pas d'annulation. Les réglages restent ensuite
modifiables comme ceux de n'importe quel objet.

Une pastille **≈** marque une *simulation* : la machine à point noué ne reproduit pas la
boucle, le nœud ou le passage par l'envers du point à la main, seulement son aspect. Exemple :
le semis isole chaque graine, d'où beaucoup de coupes sur une grande surface.

En ligne de commande : `openstitch-cli recipes` liste les recettes, l'opération de lot
`apply_recipe` les applique (voir [Projets en ligne de commande](cli-project.md)).

## Type de points pour plusieurs formes

La sélection multiple de formes (Maj + clic, Ctrl + clic, rectangle) accepte **tous les types de
points d'un coup**, exactement comme pour une forme seule :

- **Inspecteur** : avec plusieurs formes sélectionnées, le bloc « Type de points » propose
  *Contour cousu*, *Tatami*, *Satin automatique* et *Remplissage directionnel* ; l'espacement et
  l'angle cochés s'appliquent aux nouveaux réglages. **Appliquer à N objets** valide.
- **Menu Broderie** : « Créer un objet de point de contour… », « Créer un remplissage tatami… » et
  « Créer un satin automatique… » s'appliquent à toute la sélection (un seul dialogue de réglages).
- **Clic droit** sur une forme de la sélection : « Type de points (tous) ».

**Réglages communs.** Quand toutes les coutures des formes sélectionnées ont le **même type**
(par exemple plusieurs tatamis, plusieurs satins automatiques), l'inspecteur affiche sous le bloc
« type de points » le **même formulaire que pour une forme seule**. Chaque champ modifié est
appliqué à **toutes** les formes, **champ par champ** : les autres réglages de chaque forme
(angle, retrait, guides…) ne sont pas touchés. Une modification est un seul pas d'annulation,
nommé d'après le champ.

**Guides en lot.**
- *Satin automatique* : choisissez un angle (relatif à l'axe de chaque forme, ou absolu dans le
  dessin) puis **Poser ce guide sur toutes les formes** (un guide ancré au centre de chaque
  forme, qui remplace les guides existants) ; **Retirer les guides de toutes** les supprime.
- *Remplissage directionnel* : **Guides automatiques pour tous** calcule le guide de chaque forme
  d'après son axe ; **Retirer guides et ruptures de tous** les efface. Le tracé fin d'un guide
  reste propre à chaque forme (sélectionnez-la seule).

Une forme déjà cousue est **convertie** (toutes ses sections), une forme sans couture en reçoit une
nouvelle. Les formes qui ne peuvent pas être cousues en satin sont ignorées et listées (en satin
automatique, on peut leur donner un tatami à la place). Tout le geste est **un seul pas
d'annulation**.

Le calcul des points se fait **en parallèle sur plusieurs coeurs** (contours, tatamis, remplissages
directionnels et squelettes de satin) ; le résultat est identique quel que soit le nombre de coeurs.
La variable d'environnement `OPENSTITCH_THREADS=1` force le calcul séquentiel (mesures, diagnostic).

## Menu Broderie

- **Remplissage Uni / Dégradé** (Propriétés) : sélectionnez une forme remplie
  (tatami ou directionnel), choisissez **Dégradé**, puis réglez les deux couleurs
  (boutons de couleur, **⇄ Inverser**), le **début** et la **fin** de la
  transition (en % de la forme) et la **courbe** (linéaire, douce, marquée).
  Sans image ni dialogue. Cochez **Poignées sur le canevas** (ou **Broderie ▸
  Poignées du dégradé**) pour déplacer le début et la fin, tourner l'axe ou le
  déplacer ; Maj garde début et fin symétriques, Échap annule un glissement, un
  glissement = une annulation. Le dégradé est **un seul remplissage** : sélectionner
  l'une de ses deux couches suffit, déplacer, copier ou supprimer traite l'ensemble.
  La section **Avancé** donne les écarts, le profil (densités complémentaires ou
  fond uniforme) et l'assistant avec aperçu des points (non fidèle au tissu).
  **Uni** revient à un remplissage ordinaire (couleur de départ conservée). Si la
  forme ne peut pas devenir un dégradé (satin, contour, plusieurs remplissages),
  l'inspecteur explique pourquoi. L'ordre réel de couture reste visible dans
  *Couches de couture*.
- **Fondu de couleurs à deux fils…** : sélectionnez un remplissage tatami ou
  directionnel unique, puis choisissez deux couleurs, l'angle et les écarts
  début/fin dans un dialogue avec aperçu (même résultat que le choix Dégradé,
  rééditable par l'inspecteur). Avec ou sans image ; l'analyse raster
  est facultative. Valider crée fond puis dessus, annulables en une fois.
  **Propriétés ▸ Couches de couture** permet ensuite de choisir et d'éditer
  chaque couche séparément. Voir [Remplissage directionnel](directional-fill.md).
- **Fondu depuis l'image** (Studio, panneau *Fondu multicolore* de l'inspecteur) : avec un
  remplissage tatami ou directionnel (ou un fondu existant) sélectionné et une image
  source dans le projet, choisissez le nombre de fils (2 à 8, 6 par défaut), la case de
  la grille (0,5 à 5 mm, 3 par défaut) et « Rangées continues (moins de coupes) »
  (cochée par défaut), puis « Fondu depuis l'image » : les parts de chaque fil sont lues
  dans l'image. Le calcul tourne hors du fil d'interface ; le résultat s'annule en une
  étape. Sans image ou sur une forme incompatible, le bouton est grisé et la raison est
  affichée.
- **Numérisation automatique** (**F8**, grisée tant qu'il n'y a ni segmentation ni objets
  vectoriels) — crée des objets pour toutes les régions. Les zones
  remplissables deviennent des **tatamis** ; le satin se crée ensuite, région par région,
  par « Créer un satin automatique ». Le dialogue propose :
  - **Ignorer la plus grande région (probablement le fond)** : cochée d'office
    seulement pour un fond quasi blanc qui encadre le motif (couleur, part de l'image
    et bords touchés sont affichés) ;
  - **Formes pleines** (remplissages ; curseur « Détail vectorisation ») ou
    **Contours (dessin au trait / Line Art)** : coud les **lignes médianes** des
    traits en point droit au lieu de remplir les formes ; curseur de détail (bas =
    lignes très simplifiées, petits traits ignorés) et technique *Automatique* ou
    *Running (point droit)*. La barre d'état résume (objets, segments, jonctions,
    longueur de point droit, replis, rejets) et un dialogue liste les traits qui n'ont pas
    pu être cousus tels quels ;
- **Créer un objet de point de contour…** (longueur, type simple/double/triple) ;
- **Créer un remplissage tatami…** (espacement, longueur, angle) ;
- **Créer un satin automatique…** — satin par squelette et traversées orientées : aucun rail
  à poser. Une **fenêtre de réglages** s'ouvre (espacement, compensation de tirage,
  sous-couche centrale, fractionnement des traversées longues) avec l'avertissement « non
  validé sur machine » ; l'aperçu annonce le nombre de colonnes et la couverture
  estimée, et **refuse avec une raison** les formes qui ne s'y prêtent pas (disque,
  forme compacte) en proposant un tatami. Le contour utilisé est celui de la région
  segmentée. **Non validé sur machine** : vérifiez le résultat avant de broder ;
- **Convertir en satin automatiquement…** — **même moteur, sans fenêtre de
  réglages** : réglages par défaut et une seule confirmation (« Créer le satin ?
  annulable »). *Choisissez « Créer un satin automatique » pour régler, « Convertir
  automatiquement » pour aller vite* ;
- **Orientation du remplissage…** — change l'angle des fils du tatami sélectionné
  (aussi réglable à la souris, voir *poignée de rotation* plus bas) ;
- **Convertir les satins auto en tatami** — répare un projet dont les satins
  automatiques débordent ;
- **Options de génération…** — finitions du projet : voir *Coupes et finitions DST*
  ci-dessous ;
- **Éditer les points…** (`E`) — déplace un à un les points cousus de l'objet
  sélectionné (la forme source ne bouge pas) ;
- **Modifier la colonne satin (rails + guides)…** (`Maj+E`) — nœuds des deux rails et
  guides transversaux d'une colonne satin **à rails** ; le sous-menu **Remodelage
  satin (avancé)** n'affiche que les guides ou que les rails, avec **Ajouter un guide
  satin** (`Maj+G`) et **Supprimer le guide satin sélectionné**. Cette voie à rails
  manuels est **en partie archivée** (voir [Colonne satin](satin.md)) ;
- **Guides de direction…** (`D`) / **Générer un guide depuis la forme** / **Tracer un
  guide de direction** / **Tracer une ligne de rupture** — orientent les fils d'un
  remplissage directionnel (voir [Remplissage directionnel](directional-fill.md)) ; pour
  un satin automatique, le bouton « Placer un guide sur le canevas… » de l'inspecteur
  pose un guide d'orientation ;
- **Barreaux directionnels d'un satin automatique** (Studio, espace **Points**, outil du
  rail latéral, SATIN-DIR-01) : glisser d'un bord du satin à l'autre trace un barreau
  qui impose la direction des fils à cet endroit. Chaque extrémité est **aimantée** sur
  le bord le plus proche (1,5 mm). Glisser une extrémité change l'angle, lu en degrés près
  du pointeur ; glisser le milieu déplace le barreau sans changer son angle. **Maj+clic**,
  ou **Suppr** sur le barreau survolé, le retire ; **Alt+clic** inverse son sens,
  **Ctrl+clic** le marque terminal. La barre d'options donne le nombre de barreaux,
  **Remplacer par auto** et **Tout retirer**. Sur un tatami, le premier barreau convertit
  l'objet en satin dans la même étape. Barreaux manuels en trait plein, proposés par le
  moteur en fantôme, survolé en trait épais, terminaux avec une butée à chaque bout.
  Un défaut (barreaux croisés, extrémité loin du bord, barreau qui traverse un vide) est
  marqué d'un point sur le canevas et annoncé dans la barre d'options ; le barreau est gardé
  tel quel, jamais corrigé en silence. Chaque geste est une étape d'annulation. Le moteur
  du satin directionnel (lot L2) n'est pas encore livré : en attendant, les moteurs
  existants lisent un barreau comme un guide d'orientation absolu ;
- **Colonne satin** (Studio, même rail) : glisser un nœud de rail emmène les barreaux posés
  dessus ; l'extrémité d'un barreau glisse le long de son rail. **Alt+clic** sur un rail
  insère un nœud, **Maj+clic** ou **Suppr** retire le barreau ou le nœud visé. **Nouvelle
  colonne satin** pose les barreaux un à un : l'ordre et le sens du tracé sont corrigés,
  **Retour arrière** retire le dernier, **Entrée** crée la colonne ;
- Les **Statistiques…** (points, sauts, coupes, changements de couleur, dimensions,
  longueur de fil) sont dans le menu Analyse.

Avertissement : si une colonne satin dépasse la largeur recommandée, un dialogue
propose de continuer ou de préférer un remplissage tatami.

### Coupes et finitions DST

**Broderie ▸ Options de génération…** règle, pour tout le projet (annulable) :

- **Finitions automatiques** (case générale : désactivée, la séquence reste telle
  quelle ; activée par défaut pour un nouveau projet) ;
- **Couper au-delà de** (seuil, 3 mm par défaut) : un déplacement plus long devient
  *point d'arrêt, coupe, déplacement, point d'arrêt* ; plus court, un simple saut ;
- **Couper avant chaque changement de fil** ;
- **Point d'arrêt** : aucun, aller-retour, triangle ou micro-zigzag, avec sa longueur
  et son nombre de répétitions ;
- **Fusionner les points trop courts** et la longueur minimale de point ;
- **Découper les points trop longs** et la longueur maximale de point (7 mm) ;
- **Entrée/sortie automatiques des objets** : chaque objet est cousu dans le sens qui
  rapproche son début de la fin du précédent (moins de sauts). Chaque objet peut
  suivre ou refuser ce réglage (« Entrée/sortie » dans l'inspecteur).

### Réglages de moteur par objet (inspecteur)

- **Compensation du tirage** (tatami) : les rangées dépassent du contour de la
  valeur choisie (0 à 3 mm ; 0,2 à 0,4 mm est courant) pour compenser le
  rétrécissement dans l'axe du fil.
- **Sous-couche : Automatique** (tatami, directionnel, satin, auto-satin) : le
  moteur choisit la sous-couche selon la taille et la largeur de la forme ; les
  cases manuelles sont alors grisées.
- **Satin de bordure** : sélectionnez une forme, réglez *Satin de bordure*
  (largeur, côté centré/intérieur/extérieur, coins vifs/arrondis) puis
  **Créer le satin de bordure** ; un satin par contour et par trou. Changer les
  réglages du satin créé le régénère depuis le contour.
- Ces réglages ne sont **pas validés sur machine réelle**.

La séquence se termine toujours par une **coupe finale**, et à l'export vers une
machine chaque coupe est écrite en **trois sauts de 0,1 mm non nuls** suivis du
déplacement réel (certaines machines ignorent les sauts de déplacement nul : voir
[Format DST](dst-format.md)). **À tester sur votre machine** : ces conventions n'ont
pas été validées sur une machine réelle ; si la machine ne coupe pas, essayez un
seuil plus bas ou signalez le modèle.

## Menu Affichage

Le sous-menu **Plans d'affichage** (ex-« Calques ») regroupe des interrupteurs indépendants.
Il choisit seulement ce que le canevas montre ; les *couches de couture* d'une forme
se gèrent dans la liste Document (voir « Couches de couture » ci-dessous) :

| Plan | Effet |
|---|---|
| Image | Affiche/masque l'image de travail |
| Carte des régions | Affiche/masque la segmentation |
| Vecteurs | Affiche/masque les objets vectoriels |
| Broderie (points) | Affiche/masque les points générés |

| Action | Raccourci | Effet |
|---|---|---|
| Zoom avant | Ctrl++ | Agrandit |
| Zoom arrière | Ctrl+- | Réduit |
| Ajuster au canevas | Ctrl+0 ou F | Cadre la vue sur le canevas |
| Rendu réaliste ▸ Activer | Ctrl+Maj+R | Dessine chaque point comme un fil texturé (voir ci-dessous) |
| Rendu réaliste ▸ Réglages… | — | Épaisseur du fil, relief, brillance, torsion, ombre, tissu, qualité |
| Carte de densité | — | Surimpression colorée de la densité de points (voir ci-dessous) |
| Carte d'épaisseur | — | Surimpression colorée de l'épaisseur estimée du fil, en mm (voir ci-dessous) |
| Taille du cadre… | — | Définit la zone physique de broderie (voir ci-dessous) |
| Thème | — | Clair / Sombre |
| Densité | — | Confortable / Compact |
| Navigation | — | Préréglage souris : **OpenStitch** (souris à trois boutons) ou **Pavé tactile** (Espace + glisser, Ctrl + molette) ; mémorisé |
| Accrochage des nœuds au glisser | — | Voir *Souris et clavier* (désactivé par défaut) |
| Panneaux | — | Affiche/masque chaque dock et **Réinitialiser la disposition** |
| Masquer les panneaux | Ctrl+Shift+P | Mode canevas (masque puis restaure les docks) |

**Cadre de broderie** : **modèle** courant (liste de cadres usuels, du 50×50 au
300×400 mm, plus vos propres cadres), largeur/hauteur en mm (10–500), bouton
**Pivoter** (échange largeur/hauteur) et **marge de sécurité**. La **zone
brodable** est le cadre réduit de cette marge sur chaque côté : elle est
affichée sur le canevas (la bande de marge est hachurée, le contour plein
délimite la zone brodable) et c'est elle que l'analyse « hors cadre » et la
fiche de production contrôlent. **Enregistrer ce cadre…** garde une taille sous
un nom (mémorisée entre les sessions, **Supprimer** la retire) ; le dernier
cadre choisi (taille et marge) est repris par les **nouveaux projets**. Le cadre
est une donnée du projet (persistée dans le `.osp`, annulable ; marge à 0 pour
un projet qui n'en avait pas). Accessible aussi via le bouton **« Cadre : W×H
mm… »** de la barre contextuelle quand rien n'est sélectionné.

Les points cousus sont tracés **dans la couleur de fil de chaque objet** (un fil
très clair est légèrement assombri pour rester visible) ; les **sauts** en
pointillés orange ; des pastilles marquent les pénétrations (masquées au-delà de
4000 points pour la fluidité, et pendant la simulation).

### Rendu réaliste (façon « TrueView »)

**Affichage ▸ Rendu réaliste ▸ Activer** (Ctrl+Maj+R) remplace les lignes par un
aperçu proche de la broderie réelle : chaque point est dessiné comme un **fil**
d'une épaisseur donnée, à section cylindrique éclairée (relief), avec reflet
brillant, torsion visible, extrémités qui plongent dans le tissu et **ombre
portée** sur le tissu et sur les points déjà cousus dessous. Les fils sont
empilés dans l'ordre de couture réel (un point plus tardif passe par-dessus).

![Rendu réaliste : satin, tatami et contour](../assets/screenshots/rendu-realiste.png)

**Affichage ▸ Rendu réaliste ▸ Réglages…** ouvre une fenêtre non modale : chaque
changement se voit tout de suite sur le canevas et est mémorisé entre deux
sessions (comme les autres préférences d'affichage).

| Réglage | Effet |
|---|---|
| Épaisseur | Diamètre apparent du fil, 0,10–1,00 mm (un fil 40 wt fait environ 0,3 mm ; défaut 0,35 mm) |
| Relief | Intensité de l'ombrage cylindrique sur la largeur du fil |
| Brillance | Intensité du reflet de la lumière sur le fil |
| Torsion | Visibilité des stries obliques de torsion (visibles dès ~10 px/mm de zoom) |
| Ombre portée | Intensité de l'ombre du fil sur le tissu et les points dessous |
| Tissu | Fond opaque ou transparent (l'image reste alors visible), couleur, texture (Uni, Toile tissée, Feutrine) et relief de la texture |
| Qualité | **Haute** : torsion, ombre et texture fine du tissu ; **Rapide** : fils ombrés seulement, pour les très gros motifs |

Le rendu est calculé **une seule fois** puis mis en cache : il n'est recalculé
que lorsque les points, les réglages, le zoom ou la zone visible changent
(avec un court délai après un zoom ou un défilement), jamais à chaque
mouvement de souris. Il est limité à la zone visible, donc reste fluide sur un
motif de plus de 50 000 points. Deux cas retombent volontairement sur
l'affichage en **lignes colorées** : un **dézoom fort** (quand le fil fait
moins de ~1,6 pixel d'épaisseur, l'ombrage n'est plus lisible) et la
**simulation** de couture. Les objets masqués par les filtres d'affichage ne
sont pas dessinés. Le tissu est peint autour du motif (zone englobante), pas
sur tout le cadre.

### Carte de densité

**Affichage ▸ Carte de densité** (case à cocher, mémorisée entre deux sessions comme
les autres préférences d'affichage) pose sur le canevas une **surimpression colorée** :
la grille de cases de 1 mm compte, pour chaque case, les pénétrations d'aiguille par
mm² de la séquence réellement cousue (retouches manuelles incluses). La palette va du
**bleu** (peu de points) au **rouge** (très dense) en passant par le vert et le jaune ;
les cases au-delà du seuil sont plus opaques. Une **légende** (dégradé, valeur maximale
et repère du seuil, en pén./mm²) s'affiche en bas à gauche de la vue.

Le calcul se fait hors du fil d'interface (fenêtre « Veuillez patienter ») et son
résultat est mis en cache : l'image n'est recalculée que si les points ou le seuil
changent ; tant que le motif vient de changer, l'ancienne image n'est jamais montrée.
La carte est un simple affichage : elle ne modifie jamais le document et n'entre pas
dans l'historique d'annulation. Elle est masquée pendant la simulation de couture et
quand le calque *Broderie (points)* est masqué.

Dans le panneau **Analyse**, la section *Carte de densité* règle le **seuil de zone
sur-dense** (4,0 pén./mm² par défaut, une heuristique d'ingénierie non mesurée sur un
corpus ; mémorisé) et liste les **zones sur-denses** : un clic (ou Entrée) sur une
zone **centre la vue** dessus.

### Carte d'épaisseur

**Affichage ▸ Carte d'épaisseur** (case à cocher, mémorisée, **exclusive** avec la carte de
densité : une seule surimpression à la fois) colore chaque zone selon l'**épaisseur estimée du
fil**, en millimètres, toutes passes comprises (sous-couche + dessus). Même palette que la
densité, du **bleu** (mince) au **rouge** (épais) ; les zones au-delà du seuil sont plus opaques.
La **légende** en bas à gauche donne l'échelle en mm et le repère du seuil.

**C'est une estimation, pas une mesure.** OpenStitch connaît la longueur de fil déposée par zone ;
il la convertit en millimètres avec une épaisseur supposée de **0,20 mm par couche dense** et
suppose que les couches s'empilent linéairement (en réalité elles se tassent : l'estimation est
plutôt optimiste). Ces valeurs viennent d'une veille documentaire et d'un calcul sur les données
du fil, **pas d'un relevé sur machine** (`docs/veille-epaisseur-2026-10.md`).

La carte **suit le zoom** : la case est plus fine en zoom avant (jusqu'à 0,5 mm), plus grossière
et donc plus rapide en zoom arrière (jusqu'à 8 mm). Le recalcul se fait hors du fil d'interface,
après un court délai qui regroupe une rafale de molette ; le résultat est mis en cache.

Dans le panneau **Analyse**, la section *Carte de densité* règle aussi l'**épaisseur d'une couche**
(0,20 mm par défaut) et le **seuil d'épaisseur** (3 couches par défaut, comme la règle
`couches-superposees`), tous deux mémorisés. Quand la carte d'épaisseur est active, la liste montre
la **zone la plus épaisse** (épaisseur, nombre de couches, objet) : un clic **centre la vue** dessus.
La carte ne modifie jamais le document.

## Menu contextuel (clic droit)

Un **clic droit** sur une forme ouvre un menu :

- **Type de points** ▸ Contour cousu / Remplissage tatami / Colonne satin (le
  type courant est coché) — bascule instantanée et annulable ;
- **Orientation du remplissage…** (si la forme est un tatami) ;
- **Plans d'affichage** — les mêmes interrupteurs que le menu Affichage.

## Poignée de rotation (orientation à la souris)

Quand un remplissage tatami est sélectionné, un **axe bleu avec une poignée**
apparaît en son centre. Faites glisser la poignée pour tourner l'orientation des
fils ; l'angle est appliqué au relâchement (annulable). C'est l'équivalent
visuel de *Orientation du remplissage…*.

## Viseur de centre (radial, spirale, concentrique)

Dans Studio, espace **Points**, quand **un seul** objet radial, spirale ou concentrique est
sélectionné, un viseur en **losange** marque le centre du remplissage (le point zéro de
l'aiguille, lui, est un cercle) ; le bandeau d'aide au-dessus du canevas rappelle le geste :

- **« Centre auto · glisser pour déplacer »** (pointillés) : aucun centre fixé ; le centre affiché
  est le milieu de l'emprise des points de l'objet ;
- **« Anneaux du bord · glisser pour centrer »** (concentrique sans centre) : les anneaux suivent
  le bord et n'ont pas de centre ; glisser le viseur passe aux anneaux centrés sur ce point ;
- **« Centre du remplissage »** (trait plein, couleur d'accent) : centre fixé par l'utilisateur.

Faites **glisser** le viseur pour fixer le centre : une seule étape d'annulation (Ctrl+Z).
Un simple clic sans déplacement ne fige rien. **Double-cliquez** sur un centre fixé pour revenir
au centre automatique. Les poignées de la sélection restent prioritaires sur le viseur (petit
objet). Le centre fixé suit l'objet quand on le déplace, le fait pivoter, le met à l'échelle ou le
retourne. La saisie numérique reste possible dans l'inspecteur (champ « Centre … », X/Y en mm,
groupe « Géométrie et guides », visible sans activer Avancés ni Expert ; vide = automatique).
Pour le concentrique, un centre décentré resserre les anneaux du côté proche : vérifier la
densité (voir *Objets de broderie*).

## Panneau Filtres d'affichage

Dock (à droite, dès qu'il existe des objets) pour **isoler** ce qu'on regarde :

- **Types de points** : cases Contour / Tatami / Satin ;
- **Taille min. des zones** : masque les zones dont l'aire source est sous le
  seuil (mm²) — utile pour cacher les micro-régions ;
- **Couleurs de fil** : une case par couleur distincte, pour n'afficher que
  certains fils.

**Raccourcis** : un clic droit sur un type ou une couleur du panneau (ou sur une
broderie du canvas) propose *Afficher uniquement ce type / cette couleur* ; le
bouton **Tout afficher** (ou l'entrée *Tout afficher (filtres)* du menu du canvas,
présente dès qu'un filtre est actif) réinitialise types, couleurs et taille min.
Les sélecteurs de couleur de fil (*Couleur de la broderie…*, *Couleur de la
couche*) proposent les couleurs de l'image dans leurs « Custom colors ».

Ces filtres n'affectent que **l'affichage** (pas l'export ni les points générés).
Ils s'appliquent aussi aux **formes vectorielles** : une forme est masquée si
elle est plus petite que la taille minimale, ou si toutes ses broderies sont
d'un type ou d'une couleur masqués (une forme sans broderie n'est filtrée que
par sa taille). Une forme **sélectionnée** reste visible ; une forme masquée
n'est ni survolée ni cliquable.

## Barre d'outils principale

Actions fréquentes, icônes monochromes avec infobulle (qui rappelle le raccourci) : ouvrir
image/projet, enregistrer, annuler/rétablir, zoom −/ajuster/+, analyser, aperçu des points,
exporter DST. Ce sont les mêmes actions que dans les menus : une action indisponible est
grisée aux deux endroits, et son infobulle (et la barre d'état) dit quoi faire pour
l'activer.

## Barre d'outils contextuelle

Sous la barre principale, son contenu **suit la sélection** :

- **objet de broderie** : bascule rapide du type (Contour/Tatami/Satin) +
  *Orientation…* si tatami ;
- **objet vectoriel** : boutons de création rapide (Contour/Tatami/Satin) ;
- **région** : aire + *Fusionner* / *Supprimer* / *Vectoriser la sélection* (les mêmes actions
  que les menus, avec leurs raccourcis) ;
- **aucune sélection** : résumé du motif + bouton *Cadre…*.

## Inspecteur de propriétés

Dock (droite) affichant l'élément sélectionné. Pour un **objet de broderie**, il
expose ses **paramètres de couture éditables après création** (contour :
longueur/min/passages ; tatami : espacement/longueur/angle/retrait/décalage ;
satin : espacement/compensation/sous-couche). Chaque changement passe par une
commande **annulable** et régénère les points.

- **Un champ = une modification** : seul le champ touché change dans le document (les autres
  valeurs ne sont ni relues ni arrondies ; l'angle se règle au dixième de degré). Après une
  annulation ou un changement de type de points, le formulaire est reconstruit d'après le
  document. L'historique nomme le champ modifié.
- **Bornes** : espacement des rangées ≥ 0,1 mm ; longueurs de point ≥ 0,5 mm (contour) ou
  1 mm (tatami, directionnel, satin) ; l'infobulle de chaque champ donne sa plage.
- **Molette** : un champ ne réagit à la molette que s'il a le focus (clic ou Tab) ; sinon la
  molette fait défiler l'inspecteur.
- **Champs dépendants** : retrait et espacement de sous-couche grisés si la case est
  décochée ; en auto-satin, « Longueur max des segments (y) » est bornée par Lmax et les deux
  sont grisées si le fractionnement est désactivé. Satin manuel et auto-satin emploient les
  mêmes termes : *Forme du bout* (début/fin) et *Point d'arrêt* (début/fin).
- **Guides d'orientation** (auto-satin) : l'angle est en degrés ; relatif = écart à la
  perpendiculaire de l'axe (0° = perpendiculaire), absolu = depuis l'horizontale du dessin,
  sens trigonométrique. Cliquer un guide dans la liste entoure son ancre sur le canevas.
- **Objet vectoriel** : *X*, *Y* (coin bas-gauche, Y vers le haut comme l'indicateur de
  curseur), *Largeur* et *Hauteur* en mm, avec « Conserver les proportions » ; le
  déplacement/redimensionnement est un seul pas d'annulation.
- **Plusieurs objets sélectionnés** : le bloc « Appliquer à N objets » règle le type de
  points (contour cousu ou tatami), l'espacement des rangées et l'angle (tatami) des coutures
  de tous les objets, en un seul pas d'annulation. Directionnel et satin se règlent objet par
  objet.

Une région affiche ses informations en lecture seule.

## Panneau Document

Dock (gauche) à deux onglets, **Objets** et **Régions**, tabifié avec l'**Ordre
de couture**. Sélectionner une ligne met l'élément en évidence au canevas et dans
l'inspecteur ; une sélection au canevas surligne la ligne correspondante
(synchronisation bidirectionnelle).

Chaque ligne d'objet commence par son **rang de couture** (« 3. Satin — … »). Deux cases :
**Vis.** (visible : décocher masque l'objet, qui n'est plus ni dessiné ni cousu) et **Figé**
(ordre figé, voir ci-dessous) ; un **double-clic** sur le nom le renomme ; **Suppr** supprime
l'objet sélectionné ; un clic sur le nœud d'un **groupe de sections** (même forme) sélectionne
toute la forme. Toutes ces actions sont des pas d'annulation.

## Indicateur de workflow

Bandeau (sous Document) listant les étapes **Image → Régions → Vecteurs →
Broderie → Vérification → Export**. L'état de chaque étape (à faire / disponible /
en cours / terminé / attention) est déduit du document et rendu par pastille +
libellé + mot d'état. Un clic **lance l'action de l'étape** quand elle est disponible (ouvrir une
image, segmenter, vectoriser la sélection, numérisation automatique, analyser, exporter) ;
sinon la barre d'état en donne la raison et le chemin de menu exact.

## Menu Analyse et panneau

**Analyser le motif** (F5) remplit le panneau *Analyse* (dock) avec les problèmes
détectés, triés par gravité.

- Chaque ligne commence par la **gravité en toutes lettres** (Erreur, Avertissement,
  Information), le **nom de l'objet fautif** entre guillemets, puis le message avec
  les longueurs en millimètres à la française (« 3,5 mm »).
- En tête du panneau : les **compteurs par gravité** et un **filtre** (Tout, Erreurs,
  Avertissements, Informations).
- Un **clic** ou **Entrée** sur un problème sélectionne l'objet concerné et centre la
  vue sur lui (y compris quand le problème se trouve à l'origine du canevas). Le clic
  droit propose « Sélectionner l'objet » et « Centrer la vue sur le problème ».
- Sous la liste, une **piste de correction** accompagne le problème sélectionné.
- Le bouton **Corriger** applique la correction proposée quand il y en a une (ramener
  un objet dans le cadre, agrandir un texte à 5 mm, ramener une longueur de point dans
  la plage du projet, découper les points trop longs, activer les finitions). C'est une
  commande ordinaire : **Ctrl+Z** l'annule. Il est grisé quand le résultat est périmé.
- Chaque catégorie est plafonnée à 50 problèmes ; une ligne « … et N autre(s)
  problème(s) » dit combien n'ont pas été listés.
- Quand le motif change, le résultat est marqué **périmé** puis recalculé après
  300 ms si le panneau est visible (sinon à sa prochaine ouverture).
- Règles ajoutées par HP-PROD-007 : *détail trop petit* (objet de moins de 1 mm sur les
  deux axes), *objet sans point d'arrêt* (quand les finitions sont actives) — listées
  comme les autres, avec l'objet nommé et le centrage au clic. Deux règles sont
  **désactivées par défaut** et s'activent dans la section *Règles optionnelles* du
  panneau : *trop de coupes* (au-delà d'un nombre de coupes, 50 proposé) et *densité
  excessive* (au-delà d'un nombre de pénétrations par mm², 4,0 proposé). Les réglages sont
  mémorisés ; en modifier un marque le résultat périmé puis relance l'analyse.

## Panneau Ordre de couture

Onglet du panneau Document listant les objets de broderie dans l'ordre, avec les mêmes
libellés que le panneau Document (rang, type, nom, masqué, ordre figé). **Monter**
(Alt+Haut) et **Descendre** (Alt+Bas) sont grisés aux extrémités. **Figer l'ordre**
(bouton à bascule) empêche *Optimiser l'ordre* de déplacer l'objet : ce n'est **pas** un
verrou d'édition (l'objet reste déplaçable et modifiable ; l'ancien nom « Verrouiller » prêtait
à confusion). Les stratégies : ordre du document, par couleur, par proximité, couleur puis
proximité. Le libellé *Trajet estimé* donne la distance à vide entre objets et le nombre de
changements de fil.

## Panneau Fils et menu Fils

Le panneau **Fils** (menu *Fils* ou *Affichage ▸ Panneaux*, masqué par défaut) relie le
motif aux fils réels. Il a trois onglets ; une ligne en tête rappelle la sélection courante.

- **Projet** — les fils utilisés dans l'ordre de première couture (pastille, marque et
  référence ou `#RRGGBB` pour une couleur libre, nombre d'objets, de points, longueur de fil
  et durée estimée en infobulle). *Sélectionner les objets de ce fil* ; *Remplacer ce fil par
  celui du catalogue* (tout le motif, un seul pas d'annulation) ; *Couleurs libres → fil le
  plus proche* (associe chaque objet sans fil au fil le plus proche du nuancier choisi, sur la
  sélection ou sur tout le motif) ; **Limiter à N fils** (fusionne les couleurs les plus
  proches jusqu'à N, la couleur du plus grand aplat l'emporte) ; *Exporter la liste des
  fils (CSV)…* (tableur : ordre, marque, nuancier, référence, nom, couleur, objets, points,
  longueur, durée).
- **Catalogues** — un nuancier à la fois (ou tous), recherche par référence, nom ou gamme.
  **Un clic sur un fil l'assigne à tous les objets sélectionnés** (sélection multiple
  comprise ; un seul Ctrl+Z annule l'ensemble). La couleur de l'objet devient celle du fil.
  *Fils les plus proches de la sélection* classe les 8 fils les plus proches (distance
  CIEDE2000) de la couleur du premier objet sélectionné. *Importer un nuancier…* charge un
  fichier CSV ou JSON (format décrit dans *Fils ▸ Format d'import des nuanciers…*) ; les
  nuanciers importés sont conservés d'une session à l'autre et peuvent être retirés. Le
  nuancier **Générique** (couleurs usuelles sans marque) est toujours disponible ;
  aucune carte de marque n'est livrée : importez les vôtres. La case **Je possède ce fil** ajoute le
  fil sélectionné à *Mes fils*.
- **Mes fils** — votre stock de bobines : les fils cochés « Je possède ce fil » et ceux de votre
  nuancier personnel (*Ajouter un fil personnel…* : référence, nom, couleur ; *Retirer de mes
  fils*). La case *Limiter la recherche du fil le plus proche à mes fils* restreint *Fils les
  plus proches de la sélection* et *Couleurs libres → fil le plus proche* aux fils que vous
  possédez. Le stock est une préférence personnelle (fichier `my_threads.json` à côté du
  fichier de réglages), pas une donnée du projet : il n'entre pas dans l'historique d'annulation
  et n'est pas enregistré dans le `.osp`.
- **Film couleur** — les blocs de couleur dans l'ordre de couture. Glissez un bloc (ou
  *Monter*/*Descendre*) pour réordonner les couleurs ; les objets dont l'ordre est figé ne
  bougent pas. *Fusionner les blocs de même fil* regroupe les passages d'un même fil pour
  réduire les changements ; attention, un fil cousu plus tard passe plus tôt (ordre des
  couches), d'où l'annulation en un pas.

Dans la numérisation automatique, la case **Limiter à N fils** applique la même fusion des
couleurs proches avant de créer les objets.

## Barre de simulation

Boutons de lecture/pause et un curseur qui révèle la couture jusqu'à un index de
point, avec un repère d'aiguille. Une liste **Vitesse** (×0,25, ×1, ×4, ×16) règle
l'avance de la lecture ; la **pastille de couleur** et le **nom de l'objet** en cours de
couture s'affichent à droite du compteur. Le dessin est incrémental : seul le tronçon
nouveau est ajouté à chaque pas, la lecture reste fluide sur un gros motif.
Toute modification du document **réinitialise** la simulation (elle ne continue pas sur
des points qui n'existent plus). La barre occupe une **zone réservée** (toujours
visible, contrôles grisés tant qu'aucune séquence n'existe) pour ne pas faire
sauter la mise en page.

## Erreurs et messages

Les opérations impossibles (recadrage hors image, satin non constructible,
export d'une séquence vide…) affichent un message clair et **n'appliquent rien**.
Les erreurs connues et les entrées invalides **couvertes par les tests**
renvoient une erreur structurée au lieu de provoquer un arrêt du programme.
Aucun plantage n'a été observé dans le corpus de tests actuel — ce qui ne
constitue pas une garantie absolue en version 0.1.0.

## Où trouver les journaux

L'application n'écrit **aucun fichier de log** : les messages (spdlog) sortent
sur la **sortie d'erreur** de la console. Pour les lire, lancez `openstitch.exe` depuis
un terminal (`.\openstitch.exe 2> journal.txt` pour les garder). Pour les
**préférences** et la **sauvegarde automatique**, voir
[Installation](installation.md). Le worker IA a son propre niveau de journalisation
(préférences IA) et un journal visible dans le test de configuration.

## Menu Aide

Le menu **Aide** compte six entrées, chacune avec une infobulle et un texte
d'aide dans la barre d'état :

- **Tutoriel : de l'image à la broderie…** : génère une image d'exemple (un disque,
  un rectangle et un triangle de trois couleurs, créés par le logiciel, sans fichier
  ni droit d'auteur), l'ouvre par l'import habituel et affiche le *Guide de prise en
  main* pour la suivre pas à pas jusqu'au fichier de broderie.
- **Manuel d'utilisation** : ce guide, affiché dans l'application avec un champ de
  recherche (Entrée lance la recherche).
- **Aide sur l'outil ou le panneau actif** (**Maj+F1**) : ouvre le manuel directement à
  la section du panneau où se trouve le focus (Propriétés, Document, Fils, Ordre de
  couture, Analyse, Filtres, Workflow, Historique) ou, à défaut, de l'outil actif
  (dessin, texte, règle, pipette…). **F1** reste réservé aux gestes ci-dessous.

- **Guide de prise en main** : une fenêtre **non modale** (elle reste ouverte
  pendant que vous travaillez, une seule à la fois) qui déroule les six étapes de
  l'image au fichier DST : ouvrir une image, segmenter, vectoriser ou numériser
  automatiquement, choisir le type de point (tatami, satin, contour), analyser
  (F5), exporter en DST. Chaque étape porte un bouton qui lance la vraie commande
  du menu ; il est grisé tant que la commande n'est pas disponible (par exemple
  « Analyser » sans motif).
- **Gestes souris et clavier** (**F1**) : fenêtre non modale qui liste, dans un
  tableau Contexte / Geste / Action filtrable par la recherche, tous les gestes de
  la souris (table de la section *Souris et clavier*) et tous les raccourcis des
  commandes. Elle propose aussi le choix du préréglage de navigation ; elle remplace
  l'ancienne boîte « Raccourcis clavier », supprimée.
- **À propos** : nom, version, licence et dépôt du code source.

La **ligne d'indications** de la barre d'état (à gauche des indicateurs d'outil et
de position) rappelle en permanence les gestes de l'outil actif ; elle se met à
jour quand on change d'outil, de sélection ou qu'on tient Maj, Ctrl ou Alt, et
n'est jamais masquée par les messages de la barre d'état. Le préréglage de
navigation se choisit aussi dans **Affichage ▸ Navigation** (**OpenStitch** :
souris à trois boutons ; **Pavé tactile** : Espace + glisser et Ctrl + molette
mis en avant) ; le choix est mémorisé entre deux sessions.

## Raccourcis

Tous lus dans `apps/desktop/main_window.cpp` et `main_window_directional.cpp` ;
la liste complète et filtrable est dans **Aide ▸ Gestes souris et clavier** (F1).

| Raccourci | Action |
|---|---|
| Ctrl+N | Nouveau projet (garde des modifications non enregistrées) |
| Ctrl+O / Ctrl+S | Ouvrir (projet, fichier de broderie, SVG ou image) / Enregistrer le projet (sans redemander le chemin) |
| Ctrl+Maj+I | Importer une image ou un SVG |
| 1 / 2 / 3 / 4 | Afficher ou masquer l'image / les régions / les vecteurs / les points |
| Z / Maj+Z / Ctrl+1 | Zoom sur la sélection / zoom précédent / taille réelle |
| Ctrl+A | Tout sélectionner dans la couche affichée (objets si les vecteurs sont visibles, sinon régions) |
| Clic répété au même point | Sélectionne l'objet suivant dessous |
| Ctrl+Maj+S | Enregistrer le projet sous… |
| Ctrl+Z | Annuler |
| Ctrl+Y ou Ctrl+Maj+Z | Rétablir |
| Ctrl+E | Exporter une broderie machine (format et résumé, puis choix du fichier) |
| Suppr | Supprimer la sélection (région, objet de broderie ou objets vectoriels) |
| Ctrl++ / Ctrl+- / Ctrl+0 | Zoom avant / arrière / ajuster |
| F | Ajuster au canevas |
| F5 | Analyser le motif |
| F6 / F7 / F8 | Segmenter l'image / Vectoriser la sélection (Maj+F7 : régler le détail) / Numérisation automatique |
| F9 | Statistiques de broderie |
| V / H / M | Outils : Sélection / Déplacer la vue / Recadrer l'image |
| Échap | Revenir à la Sélection (annule la fusion, le tracé ou le geste en cours) ; s'il n'y a rien à annuler, **désélectionne les régions** |
| W | Afficher / masquer la carte des régions |
| J / A | Régions : fusionner la sélection / fusionner dans la voisine principale (aussi Ctrl+M / Ctrl+Maj+M) |
| C / N | Régions : sélectionner la même couleur / les voisines |
| Alt+→ / Alt+← | Région suivante / précédente |
| Entrée / Retour arrière | Terminer le tracé en cours / retirer le dernier point (actifs seulement pendant un tracé ; sinon ils servent aux champs et aux listes) |
| R / O / P / G / B / L | Dessin : rectangle / ellipse / polygone / polygone régulier / Bézier / main levée |
| S | Outil Colonne satin (rails manuels) |
| **E** | **Éditer les points** de l'objet de broderie sélectionné (bascule) |
| **Maj+E** | **Modifier la colonne satin** (rails + guides) d'une colonne satin à rails |
| **Maj+G** | **Ajouter un guide satin** (partage le plus grand intervalle) |
| D | Guides de direction d'un remplissage directionnel (bascule) |
| Flèches / Maj + flèches | Déplacer l'objet de 0,1 mm / 1 mm |
| K | Outil Couteau |
| Q | Outil Règle : mesurer une distance au canevas (sans modifier le document) |
| I | Outil Pipette : échantillonner une couleur de l'image et choisir un fil |
| U | Option « Tracé ouvert » (polygone et courbe non fermés) |
| F1 | Ouvrir « Gestes souris et clavier » |
| Maj+F1 | Aide sur l'outil ou le panneau actif (ouvre le manuel à la bonne section) |
| Ctrl+Shift+P | Masquer / afficher les panneaux |
| Ctrl+Shift+R | Activer / désactiver le rendu réaliste des points |
| Ctrl+Q | Quitter |

Attention à ne pas confondre : `G` choisit l'outil *Polygone régulier* tandis que
`Maj+G` ajoute un guide satin ; `E` édite les **points cousus** tandis que `Maj+E`
remodèle une **colonne satin**.

Les raccourcis standard proviennent des séquences Qt (Rétablir suit la convention de la
plateforme) ; `Ctrl+0`, `F5`–`F8`, `F`,
`V/H/M`, `Ctrl+Shift+P` sont définis explicitement, sans conflit avec la
navigation clavier (Tab reste réservé au parcours des contrôles). Les **touches
simples** des outils (V H M R O P G B L S E D F) ne sont **pas interceptées quand le
focus est dans une liste ou une liste déroulante** (la frappe y sert à la recherche),
et Entrée / Retour arrière / Échap restent disponibles pour les champs de saisie.
Ctrl+= zoome aussi (Ctrl++ demande Maj sur un clavier AZERTY).

## Interface : langue, thème, enregistrement

- Les boutons standard de Qt (Annuler, Oui, Non, « Afficher les détails »…) sont en
  **français** quand les traductions de Qt sont livrées avec l'application (dossier
  `translations`) ; sinon l'interface reste utilisable avec les libellés anglais de Qt.
- Au **premier lancement**, le thème suit celui du système (clair ou sombre) ; le choix
  fait ensuite dans Affichage ▸ Thème est mémorisé.
- La barre d'état affiche en permanence « **Enregistré à HH:mm** », « Non enregistré » ou
  « Nouveau document ». Les messages d'état s'effacent d'eux-mêmes (10 s au plus).
- Le mode **Masquer les panneaux** est levé à la fermeture : le lancement suivant ne
  démarre jamais sans panneau. La taille de la fenêtre est bornée à l'écran disponible ;
  une disposition enregistrée illisible est remplacée par la disposition par défaut.
- La segmentation et la numérisation automatique classiques utilisent une fenêtre
  d'attente avec calcul en arrière-plan. Certains autres parcours (génération après
  édition, vectorisation et validation IA notamment) restent synchrones : leur
  réactivité et leur annulation ne sont pas garanties par ce premier lot de correctifs.

## Implémentation associée

- `apps/desktop/main_window.cpp/.hpp` — menus, barres, docks, sélection, cadre.
- `apps/desktop/app_theme.*`, `design_tokens.*` — thème et tokens.
- `apps/desktop/properties_panel.*`, `document_panel.*`, `workflow_panel.*`,
  `empty_state_widget.*` — panneaux.
- `apps/desktop/tools.hpp`, `ui_icons.*` — modes d'interaction et icônes.
- `apps/desktop/canvas_view.cpp` — zoom, déplacement, grille, cadre, rendu points.
- `apps/desktop/main_window_realistic.cpp`, `realistic_render_dialog.*`,
  `realistic_preferences.*`, `realistic_view_state.hpp` — rendu réaliste :
  sous-menu, fenêtre de réglages, préférences QSettings (`view/realistic/*`)
  et peinture du pixmap en cache. Le calcul (brins de fil, ombrage, tissu)
  vit dans `libs/stitch_render` (sans Qt, testé par Catch2 ; image RGBA
  rendue en bandes parallèles, déterministe).
- `apps/desktop/ruler.cpp` — règles en mm.
- `apps/desktop/import_dialog.cpp`, `brightness_dialog.cpp` — dialogues.
- `apps/desktop/generation_options_dialog.cpp` — options de génération (coupes, points d'arrêt).
- `apps/desktop/main_window_satin_auto.cpp` — « Créer un satin automatique » / « Convertir automatiquement ».
- `apps/desktop/autosave.*`, `recent_files.*` — sauvegarde automatique, récents.
- `apps/desktop/ai_preferences*.cpp` — préférences et test de la segmentation par IA.
