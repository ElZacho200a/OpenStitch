# Remplissage tatami

Public : utilisateur avancé, développeur.

> État : Présent dans le code : oui · Tests unitaires : oui (invariants de
> routage) · Tests visuels : partiels (SVG de diagnostic) · Import/export DST :
> oui · Test sur machine réelle : **non** · **Statut recommandé : partiel**
> (scanline + routage validé géométriquement ; **sous-couches, underpath caché et
> entrée** ajoutés au Lot 7 ; motifs de phase avancés non implémentés).

## Définition

Le tatami remplit une zone pleine par des **rangées parallèles** de points, avec
un décalage régulier des pénétrations d'une rangée à l'autre pour éviter un
sillon visible. C'est le remplissage de référence pour les surfaces larges.

## Génération par balayage (scanline)

`fill_tatami(region, params)` :

1. la géométrie (extérieur + trous) est virtuellement **tournée** de `-angle`
   pour travailler avec des rangées horizontales ;
2. pour chaque rangée `y`, on calcule les **intersections** avec tous les
   contours et on forme les **segments intérieurs** par paires (règle
   pair-impair) — une rangée peut donc comporter **plusieurs segments** (formes
   concaves, trous) ;
3. sur chaque segment, les pénétrations sont posées sur une **grille** de pas
   `stitch_length`, décalée d'une rangée à l'autre selon `stagger` ;
4. la géométrie est retournée dans le repère d'origine.

## Routage qui contourne les trous

C'est le point délicat. Les segments de rangée sont les **nœuds d'un graphe** :
deux segments de rangées voisines qui **se chevauchent en x** sont considérés
comme **candidats** à une liaison. Un **parcours glouton** suit ces candidats et
ne saute (aiguille levée) que vers un segment non relié.

Le chevauchement n'est **qu'une heuristique d'adjacence** : il ne prouve pas
qu'une liaison entre les extrémités des deux segments reste dans la région. Une
corde entre deux points posés sur les bords peut longer l'extérieur (encoche,
poche concave d'une forme en U, pont au-dessus d'un trou). **Chaque trajet cousu
est donc validé géométriquement** contre la région et ses trous
(`connector_invalid`) : le connecteur `[a,b]` est **découpé** à chaque
intersection paramétrique avec une arête (extérieur ou trou) — y compris un
contact **dégénéré par un sommet** (le connecteur touche exactement un coin
sans « croiser » franchement une arête) — puis le **milieu de chaque
sous-segment** ainsi obtenu doit rester dans la région :

- une arête **colinéaire** au connecteur (suivi de bord/frontière) ne produit
  aucune découpe → le suivi de bord reste cousu, quelle que soit son
  orientation ;
- toute autre intersection (croisement franc, **ou simple contact par un
  sommet**) découpe le connecteur ; si un sous-segment tombe hors de la région
  → saut. Ce test est **indépendant de l'écart en x** du connecteur : un
  connecteur **parfaitement vertical** qui traverse un trou de part en part en
  touchant exactement ses deux sommets (haut et bas) est donc détecté, alors
  qu'une version antérieure de `connector_invalid` — qui excluait les contacts
  sommet/extrémité du test de croisement **et** ne sondait l'intérieur que si
  l'écart en x dépassait `2 × row_spacing` — le laissait passer à tort (corrigé
  courant Lot 7, cf. `segment_stays_in_region` pour la validation exposée).

En l'absence de trajet intérieur valide, le moteur utilise un **saut**. Chaque
point est un `FillStitch { pos, jump }` (`jump = true` = aiguille levée). Ainsi
aucune couture ne traverse un trou ni ne sort de la région.

Note : Ce comportement corrige plusieurs défauts successifs signalés en revue
(les remplissages débordaient sur les régions à trou ; puis la justification
« chevauchement ⇒ liaison intérieure » était trop optimiste ; puis les contacts
par sommet échappaient à la validation géométrique). Vérification via
`openstitch-cli stitchdebug --shape ring` : sur un anneau, 0 couture traverse le
trou et le contournement ne coûte que ~2 sauts. Des tests couvrent aussi une
forme concave en **U** (aucune couture ne traverse l'encoche), une forme en
**L** — où l'on échantillonne chaque segment cousu à **cinq angles**
(0/20/45/90/135°) pour vérifier qu'**aucun ne sort de la région** (le test
tolère les coutures qui *longent* le bord) et où l'on vérifie spécifiquement
qu'un contact au **coin rentrant** ne laisse pas passer une couture vers
l'encoche —, et des trous en **losange** (sommets alignés verticalement,
pluralité de trous) qui exercent précisément le cas des contacts sommet. C'est
ce filet qui garantit que router les zones vers le tatami — plutôt que vers le
satin naïf — supprime le débordement (voir *Colonne satin*).

Point subtil de `in_region` : le test pair-impair est ambigu **exactement sur
une frontière**. Pour un point sur le bord de l'**extérieur**, il se résout
correctement en « intérieur » ; pour un point sur le bord d'un **trou**, une
implémentation naïve le classerait à tort « dans le trou » (parité déclenchée
par l'arête opposée du trou), ce qui rejetterait un suivi de bord pourtant
légitime. `in_region` traite donc explicitement tout point **sur** une
frontière (distance quasi nulle à une arête, tolérance ~0,01 µm — une marge
numérique, pas géométrique) comme faisant partie de la région, avant le test
pair-impair.

Choix de l'auto-numérisation : comme le satin naïf déborde, **toute zone
remplissable est désormais numérisée en tatami** par défaut (fines bandes
comprises). Le tatami est le remplissage sûr tant que le vrai moteur satin
(squelette) n'est pas branché.

## Tatami avancé (Lot 7)

*État : Présent · Testé numériquement · Validé visuellement (SVG).* Tout est
**désactivé par défaut**, éditable (inspecteur) et persisté (`.osp`,
rétrocompatible). Chaque commande porte une `StitchPass` (§4) : sous-couches
`Underlay`, couche supérieure `TopStitch`, trajet caché `Travel`.

**Sous-couches** (`tatami_underlay`), cousues **avant** la couche supérieure :

- **Contour rentré** (`underlay_edge`) : running le long du bord **extérieur**,
  retrait `underlay_inset`. Les **bords de trous ne sont pas** longés (l'inset
  d'un trou le rétrécit vers son centre ; en longer le bord ferait passer la
  sous-couche au-dessus du trou — sûreté). **Politique sûre explicite** si le
  retrait échoue ou fait disparaître la forme (pièce trop petite pour
  `underlay_inset`) : **aucune** sous-couche de contour n'est émise pour cette
  forme — jamais de repli silencieux sur le bord **brut** (coudre exactement
  sur l'arête finale n'offre aucune marge de stabilisation et peut déborder une
  fois la compensation de bord de la couche supérieure appliquée par-dessus).
  Un retrait **explicitement nul** (`underlay_inset` = 0) est une intention
  distincte, pas un échec : le bord brut est alors bien celui voulu.
- **Rangées parallèles espacées** (`underlay_parallel`) : balayage tatami
  **perpendiculaire** aux rangées supérieures, pas `underlay_spacing`. Réutilise
  le routage (contourne les trous). Évite l'affaissement de la surface.

**Underpath caché** (`hidden_underpath`) : au lieu de sauter, une liaison est
**cousue et cachée** quand un trajet valide existe — soit **direct** (s'il reste
intérieur et court), soit **le long du contour extérieur rentré** (« autoroute »
qui **contourne les trous**). Les pénétrations intermédiaires sont taguées
`Travel`. Au-delà d'un plafond de longueur (`max(6·pas, 16 mm)`), on **saute**
(un déplacement à découvert long serait pire qu'une coupe). Toujours borné par la
validation géométrique : **jamais** de trajet caché à travers un trou.

**Entrée** (`entry_point`, optionnel) : le remplissage démarre par le segment le
plus proche du point d'entrée, puis chaque nouvelle composante est atteinte par
le segment non visité le plus proche.

Vérifié : sous-couche de contour rentrée dans la forme ; sous-couche parallèle
espacée ; underpath convertit au moins un saut en trajet cousu **sans jamais**
traverser le trou (invariant préservé) ; déterminisme ; l'entrée oriente le
démarrage ; aller-retour `.osp` ; retrait de contour impossible (pièce trop
petite) → aucune sous-couche émise (pas de repli sur le bord brut) ; retrait
explicitement nul → bord brut (intention voulue). SVG :
`openstitch-cli stitchdebug --shape ring --underlay 3 --underpath` (contour et
parallèle en vert, couche supérieure en gris, underpath en bleu, sauts en rouge).

![Tatami d'un anneau](../assets/generated/tatami-ring.svg)

*Figure — Trajectoire réelle (SVG de diagnostic) : anneau à trou central rempli
en tatami. Le remplissage contourne le trou ; aucune couture ne le traverse
(seulement ~2 sauts).*

## Sous-couche reliée au remplissage (2026-10-13)

**Symptôme** : chaque tracé de sous-couche (contour rentré, puis chaque tracé de rangées
parallèles) et le remplissage lui-même commençaient par un `Jump`. Au-delà de
`trim_threshold` (3 mm), `finish_sequence` transforme ce saut en **coupe** avec verrous de
sortie et d'entrée : sur le projet `BrodeSouslesMer.osp`, 347 des 1 229 coupes tombaient
entre deux tracés de sous-couche d'un même objet tatami, pour un trajet qui disparaît de
toute façon sous la couche supérieure.

**Cause racine** : `generate_tatami` / `generate_directional` émettaient chaque passe par
`emit_polyline` (un saut vers le premier point) puis `emit_fill` (un saut vers la première
pénétration) ; la liaison cachée de `hidden_underpath` n'existait qu'**à l'intérieur** de
`fill_tatami`, jamais **entre** la sous-couche et la couche supérieure.

**Correctif** : avec `hidden_underpath`, la fin de chaque tracé est reliée au suivant, puis
au remplissage, par des pénétrations cachées (passe `Travel`, au plus `stitch_length`).
Le trajet vient de `HiddenRouter` (`tatami.hpp`) : droit s'il reste dans la région, sinon
plus court chemin (A*, graphe de visibilité) par les sommets du contour rentré de
`underlay_inset` -- trous contournés --, avec en secours les sommets du bord de la région
pour les parties plus étroites que `2 x underlay_inset`. Chaque segment est validé par
`segment_stays_in_region` : **jamais** de couture à travers un trou ni hors de la forme.
Sans trajet valide (ou au-delà de 60 mm), le saut d'origine est conservé.

**Plafond de 60 mm** : une liaison est découpée en pénétrations de `stitch_length`, donc 60
mm font ~20 piqûres cachées (~1,7 s à 700 pts/min) contre une coupe (3 s) plus ses verrous.
Le plafond de 16 mm des liaisons *internes* de `fill_tatami` (audit marine) ne s'applique
pas ici : il visait de longs points uniques, pas des liaisons découpées.

**Mesure** (`BrodeSouslesMer.osp`, 218 objets) : coupes 1 229 -> 1 150 (-79), sauts 5 535 ->
5 249, points 61 427 -> 61 183 (les verrous évités compensent les liaisons), fil cousu
96,76 -> 97,24 m (+0,5 %). Les liaisons sont limitées à 24 points de passage par trajet : 12 points
donnent 1 174 coupes (+8 % de temps de génération), 24 points 1 150 (+16 %), 48 points 1 125
(+27 %) ; le coût vient des tests de visibilité, et chaque coupe évitée vaut ~3 s de machine.

**Hypothèses rejetées** : (1) un plafond plus haut (100 mm) et 120 points de passage ne
gagnent que 28 coupes pour un temps de génération triplé ; (2) construire les points de
passage paresseusement ne change pas le temps (le coût est dans les tests de visibilité,
pas dans le décalage Clipper).

### Sauts internes du remplissage (2026-10-13, suite)

**Symptôme** : même avec `hidden_underpath`, des coupes `Top -> Top` subsistent à l'intérieur
d'un objet tatami (308 sur `BrodeSouslesMer.osp`).

**Cause racine, par mesure** (coupes `Top -> Top` d'un même objet tatami) : 72 viennent
d'objets où `hidden_underpath` est **désactivé** (case « Liaisons cousues cachées » du panneau
Propriétés : un réglage, pas un défaut ; les objets de l'auto-numérisation l'ont actif par
défaut) ; 236 d'objets qui l'ont actif mais dont `fill_tatami` n'a pas su relier les rangées :
liaison au-delà de son plafond de 16 mm, ou sans trajet par le contour rentré. Un seul objet
(le réseau de lignes marine, 32 morceaux disjoints sur 173 x 206 mm) en porte 158.

**Correctif** : `emit_fill` reprend, pour un saut interne plus long que 3 mm (le seuil de coupe
par défaut), le même `HiddenRouter` que la sous-couche (60 mm, 24 points de passage, secours
par le bord) quand `fill_tatami` a laissé un saut. Les sauts de 3 mm ou moins restent des sauts
(pas de coupe, donc rien à gagner). Le routeur n'est plus construit qu'à la première liaison
tentée, pour ne rien coûter aux régions sans saut.

**Mesure** : coupes 1 150 -> 1 118 (-32 ; 1 229 au départ de la série), dont 235 -> 203 pour les
coupes internes au remplissage ; sauts 5 249 -> 5 214 ; fil cousu 97,24 -> 97,32 m ; génération
inchangée (~5,1 s).

**Ce qui reste, et pourquoi ce n'est pas un défaut de génération** : (1) les 72 coupes des objets
sans `hidden_underpath` ; (2) les sauts **entre morceaux disjoints** d'un même objet (aucun
trajet caché n'existe : les morceaux ne se touchent pas) -- l'objet marine en compte 32 morceaux ;
(3) les parties plus fines que le décalage du routeur, où un tatami sur une ligne de 0,5 à 0,9 mm
ne convient de toute façon pas (satin ou point droit).

**Limites connues** (non traitées ici) : ~280 coupes entre sous-couche et satin dans les objets
auto-satin (réseaux multi-sections), qui relèvent du routage satin.

### Extrémités de liaison hors région (2026-11-14)

**Symptôme** : l'auto-numérisation par défaut de `sample/` (382 x 287 mm, 97 objets, tous avec
`hidden_underpath`) garde 546 coupes ; un seul tatami porte 72 sauts internes.

**Cause racine, par mesure** (compteurs temporaires dans `HiddenRouter::route`) : sur 544
liaisons tentées par `emit_fill`, 368 échouent avant toute recherche parce que le départ (263)
ou l'arrivée (105) ne « voit » aucun point de passage. Ces extrémités sont des fins de rangée :
la compensation de tirage les pousse au-delà du bord de la région, et `stays_inside` strict
rejette tout segment qui en part. `fill_tatami` évite ce piège en raisonnant sur les positions
rognées (`prevC`, `rpC`) ; le routeur, lui, reçoit les positions réellement cousues. Le plafond
de longueur n'est pas en cause : le porter de 60 à 150 mm ne retire que 15 coupes.

**Correctif** : `HiddenRouter` applique une tolérance au bord de 0,3 mm (`kEndpointEdgeTol`)
aux SEULS tronçons qui touchent une extrémité (trajet direct, départ -> point de passage,
point de passage -> arrivée) ; les tronçons entre points de passage restent stricts, un trou
est toujours contourné. Le nombre de points de passage retenus par trajet passe de 24 à 96 :
24 ne gardait qu'un amas autour du segment direct.

**Mesure** (`openstitch-cli digitize`, options par défaut, build Debug) :

| image | coupes | sauts | points | fil |
|---|---|---|---|---|
| `sample/` | 546 -> 229 | 571 -> 232 | 140 960 -> 141 996 | 356,7 -> 363,9 m |
| marine synthétique | 32 -> 20 | 38 -> 20 | 7 232 -> 7 253 | 17,15 -> 17,40 m |
| `logo_small` | 4 -> 2 | 5 -> 2 | 399 -> 389 | 0,85 -> 0,85 m |

Par réglage sur `sample/` : tolérance seule (24 points de passage) 334 coupes ; avec 48 : 268 ;
avec 96 : 229. La tolérance est sur un plateau (229 à 0,3 mm, 226 à 0,6 mm, 212 à 1 mm) : la
plus petite valeur est retenue. Sortie identique sur deux exécutions.

**Coût** : la numérisation complète de `sample/` passe de 2,1 s à 4,0 s en Debug ; non mesuré
en Release.

**Ce qui reste** (compteurs relevés avec 48 points de passage, non refaits à 96) : 117
liaisons sans trajet par le contour rentré, 53 sans point de passage sous le plafond de 60 mm,
et les déplacements entre objets.

## Déplacements internes (audit marine plein cadre, 2026-09-22)

Trois défauts mesurés sur le tatami d'un grand ciel percé de nuages, avec
les outils de mesure du Lot G (*Analyse et validation*) :

- **Composante suivante.** Quand une composante de rangées est épuisée,
  `fill_tatami` reprenait au premier segment non visité **dans l'ordre de
  balayage**, souvent à l'autre bout de la forme. Il reprend désormais au
  segment non visité le **plus proche** du point courant (même règle que
  pour un point d'entrée), ce qui raccourcit le saut et permet plus souvent
  un trajet caché.
- **Liaisons cousues trop longues.** La liaison entre deux segments de
  rangées voisines (arête du graphe) était validée géométriquement mais pas
  bornée en longueur. Deux segments qui ne se chevauchent que sur une petite
  portion étaient reliés par un seul point de 12 à 62 mm, un fil flottant
  visible. Une liaison plus longue que `stitch_length` est maintenant
  découpée en pénétrations cachées (passe `Travel`) d'au plus
  `stitch_length`.
- **Sous-couche en rangées.** Elle était toujours générée sans trajet caché
  (625 sauts sur la marine). Elle hérite désormais de `hidden_underpath` :
  sous la couche supérieure, une liaison cousue de sous-couche est invisible.

Optimisation des déplacements (2026-10-12) : le trajet caché est désormais un
**graphe de visibilité** (plus court chemin, Dijkstra) sur les sommets du contour
rentré de la **région entière** -- extérieur rentré **et trous agrandis** --, borné
par `underpathCap` (16 mm) et validé segment par segment (`connector_invalid`) :
les trous sont contournés par leurs propres sommets, plus seulement par le
contour extérieur. Sur une image de 380 x 290 mm (`sample/`), avec un plafond de 8 mm les
déplacements passent de 1 619 à 860 ; le plafond est porté à **16 mm** (675 déplacements, 616 coupes ; décision
utilisateur du 2026-10-12). Les îlots d'un même objet
sont cousus du plus proche au plus loin (boîte englobante) et non dans l'ordre de
stockage. Limite restante : au-delà de `underpathCap` on saute ; les coutures
cachées jusqu'à 16 mm sont plus longues donc plus visibles que celles de 8 mm.

### Liaisons de bord : tolérance de 0,15 mm (audit Possible.osp, 2026-10-18)

Un projet réel (`Possible.osp`, 202 objets) produisait 928 coupes. Un compteur
temporaire dans `fill_tatami` a donné la cause : **973 des 1 459 sauts de
tatami** étaient des liaisons entre deux rangées voisines (arête du graphe) que
`connector_invalid` refusait, presque toutes de moins de 1 mm. Au bord d'une
fente ou d'un coin rentrant courbe, la corde qui relie deux fins de rangée
consécutives sort du polygone de quelques micromètres ; le test strict la
rejetait et la liaison devenait un saut, puis une coupe au-delà de
`trim_threshold`. Exemple : le disque du soleil (30 x 22 mm, un seul contour,
sans trou) faisait **141 sauts**.

`connector_invalid` prend désormais une tolérance au bord `edgeTol` (µm) : un
sous-segment dont le milieu est dehors reste admis si ses échantillons (quart,
milieu, trois quarts) sont tous à moins de `edgeTol` du contour. Les liaisons de
rangées l'utilisent avec `kLinkEdgeTol = 150 µm` (bien sous l'écartement de
0,4 mm : le fil reste sous la bordure). Les liaisons qui traversent un trou
restent refusées, et `segment_stays_in_region` (utilisé par la sous-couche, le
satin…) garde le test strict. Mesure sur `Possible.osp` : soleil 141 → 4 sauts ;
sauts 2 862 → 1 525, coupes 928 → 792. Test : `tatami : carre mordu par un arc`
(échoue sans la tolérance : 16 sauts, passe à 0).

Limites restantes : le parcours reste glouton (une branche laissée de côté coûte
toujours un saut) et le moteur directionnel garde sa propre copie du test strict
(`directional_fill.cpp`).

## Paramètres

Valeurs par défaut lues dans `TatamiParams`
(`libs/document/.../embroidery_object.hpp`).

| Paramètre | Unité | Défaut | Effet quand on augmente | Effet quand on diminue |
|---|---|---|---|---|
| `row_spacing` (densité) | mm | 0,4 | remplissage plus léger, risque de jours | remplissage plus dense, plus rigide |
| `stitch_length` | mm | 3,0 | points plus longs le long des rangées | points plus courts, plus de pénétrations |
| `angle` | ° (rad interne) | 0 | oriente les rangées | — |
| `inset` (retrait de bord) | mm | 0,2 | remplissage plus rentré | remplissage plus au bord (risque de débord) |
| `stagger` | rangées | 3 | pénétrations décalées sur plus de rangées | sillon plus visible (à 2, les trous s’alignent : aspect « pointillé » une fois brodé) |
| `underlay_edge` | bool | off | sous-couche de contour (Lot 7) | — |
| `underlay_inset` | mm | 0,6 | contour de sous-couche plus rentré (échec/disparition → aucune sous-couche émise, jamais le bord brut ; 0 = bord brut voulu) | contour plus proche du bord final |
| `underlay_parallel` | bool | off | sous-couche perpendiculaire espacée (Lot 7) | — |
| `underlay_spacing` | mm | 2,0 | rangées de sous-couche plus espacées | plus denses |
| `hidden_underpath` | bool | off | coud et cache les liaisons courtes (Lot 7) | plus de sauts |
| `entry_point` | µm | — | démarre le remplissage près de ce point (Lot 7) | — |
| `pull_compensation` | mm | 0 | chaque rangée dépasse du contour de cette longueur, dans l'axe du fil (HP-ENG-001) ; plage [0 ; 3] mm | aucune compensation |
| `underlay_mode` | Manuelle / Automatique | Manuelle | Automatique : le moteur choisit la sous-couche (voir *Moteur de génération de points*), les réglages `underlay_*` sont ignorés | réglages manuels appliqués tels quels |
| `row_end_clip` | mm | 0 | rabat les pointes de fin de rangée qui dépassent de plus de cette longueur les deux rangées voisines (bords « effilochés »), plage [0 ; 5] mm, ~1 mm courant | aucun écrêtage |
| `edge_outline` | bool | off | coud un point droit (2 mm) le long du bord et des trous, par-dessus le remplissage | aucun contour |

### Compensation du tirage (HP-ENG-001)

Le fil tire dans sa propre direction : une zone cousue en rangées rétrécit dans
l'axe des rangées, pas perpendiculairement. `pull_compensation` allonge donc
chaque rangée de `pull` **aux deux bouts**, dans l'axe du fil, quel que soit
l'`angle`. Seules les pénétrations d'extrémité de rangée dépassent ; la
validation des liaisons (cousues cachées ou sauts) et l'adjacence des rangées
se font sur les bornes réelles de la région (`prevC`/`rpC` dans `fill_tatami`),
donc le nombre de sauts ne change pas. Près d'un trou, les rangées dépassent
dans le trou d'au plus `pull` (le trou se rétrécit à la couture comme le
reste). La sous-couche en rangées reste dans la forme (`pull` forcé à 0). À 0
(défaut), la sortie est identique octet pour octet à celle d'avant ; la valeur
est bornée à 3 mm à la génération et à la lecture du .osp. Il n'existe pas de
notion de tissu dans le modèle : le réglage est manuel (0,2 à 0,4 mm est courant).
Le remplissage directionnel n'a pas encore cette compensation (HP-ENG-001
reste partiel). Tests : `tests/unit/stitch/test_engine_points.cpp` (« tirage : … »).

### Bords effilochés : écrêtage et contour (2026-10-19)

Sur un bord presque parallèle aux rangées, la fin de rangée saute d'une rangée à
l'autre de `row_spacing / tan(θ)` et le moindre bruit du contour (nœuds
vectorisés serrés) produit des pointes isolées : le bord ressemble à un peigne
(« effiloché »). Deux remèdes, indépendants et sans effet par défaut :

- **Écrêtage des bouts** (`row_end_clip`, étape 1 bis de `fill_tatami`) : une
  extrémité de rangée qui dépasse de plus de `clip` les extrémités de **toutes**
  les rangées voisines (au-dessus *et* au-dessous, segments se chevauchant en x)
  est ramenée à `max(voisines) + clip` (idem côté gauche). Calcul sur les bornes
  d'origine, donc indépendant de l'ordre de visite ; une extrémité qui n'a de
  voisine que d'un côté (pointe réelle de la forme, première/dernière rangée) n'est
  jamais touchée. Les pénétrations, l'adjacence et la compensation du tirage
  partent des bornes écrêtées. Limite : une pointe aiguë dont le pas entre rangées
  dépasse `clip` est raccourcie — activer alors le contour.
- **Contour cousu par-dessus** (`edge_outline`, `emit_edge_outline` dans
  `generate.cpp`) : après le remplissage de chaque région, point droit de 2 mm le
  long du bord extérieur puis des trous (au retrait `inset` près), raccourci dans
  les virages pour ne pas s'écarter du bord de plus de 0,1 mm (point de 0,5 mm au
  moins). Chaque boucle démarre au plus près de l'aiguille ; plus rien ne cachera
  la liaison, qui n'est cousue que si elle tient en un point (sinon saut).

Clés `.osp` facultatives `rowEndClip` (µm, [0 ; 5000]) et `edgeOutline`, écrites
hors défaut. Inspecteur : « Écrêtage des bouts » et « Contour cousu par-dessus ».
Le remplissage directionnel n'a que le contour (`edge_outline`, même `emit_edge_outline`) : ses lignes suivent un champ de directions, pas des rangées voisines, donc l'écrêtage n'y a pas de sens. CLI projet : `row_end_clip_mm`, `edge_outline`. Tests : `test_engine_points.cpp`
(« bords : … »), `test_engine_persistence.cpp`, `test_properties_panel.cpp`.

Le paramètre principal de **densité** est `row_spacing` (entre rangées) — à ne
pas confondre avec `stitch_length` (le long d'une rangée). Le retrait de bord
est appliqué **en amont** (offset intérieur du polygone) par `generate_tatami`.
Tous ces paramètres, y compris `underlay_inset` et `underlay_spacing`, sont
éditables dans l'inspecteur (`PropertiesPanel`), avec undo/redo générique
(`SetStitchParamsCommand`).

### Orientation éditable (angle des fils)

L'`angle` se règle à la création, puis se **modifie après coup** : soit
numériquement (menu *Broderie ▸ Orientation du remplissage…*, ou clic droit sur
la forme), soit **directement dans la scène** en faisant glisser une **poignée de
rotation** (un axe bleu au centre du remplissage). Le nouvel angle est appliqué
au relâchement via une commande annulable (`SetFillAngleCommand`) ; les points
sont régénérés (ADR-014). L'angle est modulo 180° (orientation d'une droite).

> Validation physique : non effectuée. Ces valeurs sont des points de départ
> logiciels, pas des réglages éprouvés sur machine.

Limitation réelle (au-delà du Lot 7, cf. ci-dessus qui **est** implémenté) :
les **motifs de phase avancés** (staggering non uniforme, densité variable)
restent **prévus, non implémentés**.

## Implémentation associée

- `libs/document/.../embroidery_object.hpp` — `TatamiParams`.
- `libs/stitch_generation/include/openstitch/stitch_generation/tatami.hpp` —
  `FillStitch`, `fill_tatami`, `tatami_underlay`, `segment_stays_in_region`
  (validation géométrique exposée pour test).
- `libs/stitch_generation/src/tatami.cpp` — scanline, graphe de routage,
  `connector_invalid` (validation géométrique des trajets cousus, découpe
  paramétrique robuste aux contacts sommet), `in_region` (frontière traitée
  comme intérieure, tolérance numérique).
- `libs/stitch_generation/src/generate.cpp` — `generate_tatami`, `emit_fill`.
- `libs/geometry/src/offset.cpp` — `inset_path_set` (retrait de bord).
- `apps/desktop/properties_panel.cpp` — inspecteur : tous les champs
  `TatamiParams`, y compris `underlay_inset`/`underlay_spacing`.
- Tests : `tests/unit/stitch/test_tatami.cpp` (invariants : aucune couture dans
  le trou ; aucune couture hors région sur une forme en L à tous les angles ;
  contacts sommet — trou en losange, multi-trous, coin rentrant d'un L ;
  politique sûre de `tatami_underlay` sur retrait impossible/nul),
  `tests/unit/geometry/test_offset.cpp`.
- `libs/commands/.../project_commands.hpp` — `SetFillAngleCommand` (orientation),
  `ConvertFillsToTatamiCommand`, `SetStitchTypeCommand`.
