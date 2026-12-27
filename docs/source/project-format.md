# Format de projet `.osp`

Public : développeur, mainteneur. État : **Implémenté**.

## Nature

Un projet `.osp` est une **archive ZIP** (via minizip-ng) contenant :

| Entrée | Contenu |
|---|---|
| `project.json` | tout le document, en JSON versionné |
| `original.png` | l'image source, encodée PNG (sans perte) |
| `segmentation.u32` | la carte des labels, en binaire little-endian (si présente) |

Le JSON et le binaire sont séparés pour ne pas alourdir le JSON (la carte des
labels peut faire plusieurs mégaoctets).

Le schéma **v10** ajoute `document.imageSources`. Chaque entrée référence un
calque et stocke sa résolution, sa pile d’opérations et les métadonnées de sa
segmentation. Ses données binaires sont sous `images/<id-du-calque>/` avec les
mêmes noms qu’à la racine, dont `detail_mask.u8` si un masque existe. Sur une forme
dérivée, `sourceImage` désigne le calque image et `sourceRegion` identifie la
région dans cette source. Déplacer la forme dans la pile de couture conserve
son lien d’origine. Les anciennes archives à image unique restent lisibles.

Compression (2026-10) : l'image PNG, déjà compressée, est stockée telle quelle dans le ZIP ; le JSON et les étiquettes sont en DEFLATE niveau rapide. Le fichier reste un ZIP standard, lisible par les versions précédentes.

## Contenu de `project.json`

- `schemaVersion` (entier) et un objet `document` ;
- `mmPerPx` (résolution de travail) et `objectIdLast` (compteur d'ids) ;
- `canvas` : taille du cadre de broderie (`width`, `height` en µm) et marge de
  sécurité optionnelle (`margin`, µm, écrite seulement si > 0 : la zone brodable est le
  cadre réduit de cette marge). **Optionnel et rétrocompatible** : un projet
  antérieur sans ce champ retombe sur 100×100 mm, et sans `margin` sur une marge nulle ;
- `ops` : la pile d'opérations d'image (chaque opération porte son `type`) ;
- `segmentation` : dimensions et régions (id, rgb, nombre de pixels ; les labels
  sont dans `segmentation.u32`) ;
- `vectorObjects` : id, nom, couleur, visibilité, région source, `paths`
  (chemins avec nœuds et tangentes optionnelles) ;
- `embroideryObjects` : id, nom, couleur, visibilité, vecteur source, et
  `params` (variant `running` | `tatami` | `satin` | `directional` | `autoSatin`). Le variant
  `autoSatin` (schéma v5) ne stocke **aucun rail** : colonnes et traversées sont dérivées du
  contour source ; il porte espacement, seuil `Lmax` et longueur `y`, réglages de finition,
  entrée/sortie et la liste de **guides** (`anchor` en µm, `angle`, `absolute`, `path` optionnel). Depuis
  SATIN-DIR-01 (lot L1), un guide peut être un **barreau directionnel bord à bord** : `barEnd`
  (`[x, y]` en µm, extrémité sur le bord B ; `anchor` est alors l'extrémité sur le bord A, sens A → B,
  `angle` = direction du barreau, `absolute` vrai), `id` (identité stable du guide dans l'objet),
  `origin` (`"automatic"` ; absent = manuel) et `terminal` (`true` ; absent = faux). Ces quatre clés
  sont **optionnelles** et écrites seulement hors défaut : un guide historique reste identique
  octet pour octet, sans changement de schéma. Aucune migration automatique à la lecture. Le `satin` porte ses deux
  rails et, depuis le schéma v2, ses **barreaux** (`rungs` : liste de segments
  `{ax, ay, bx, by}` en µm), ses réglages de finition (points courts, split,
  terminaisons), de sous-couche/compensation, et de **fixation/entrée-sortie**
  (`lockStart`/`lockEnd`, `lockLength`, `lockPasses`, `entryPoint`/`exitPoint`) —
  tous **optionnels** et rétrocompatibles (clés absentes → valeurs par défaut).
  Une section issue d'un réseau multi-rail peut aussi porter `topology` :
  `sectionIndex`, `sectionCount` et les identifiants optionnels
  `startJunction`/`endJunction`. Ces identifiants sont locaux au réseau défini
  par `sourceVector`; l'absence de `topology` désigne un satin isolé/historique.
  Le variant `crossStitch` (HP-STI-012, point de croix) porte `cell` (µm, [1000 ; 8000], défaut
  2500), `gridAngle` (radians, défaut 0), `fullCross` (booléen, défaut vrai ; faux = demi-croix),
  `passes` ([1 ; 3], défaut 1) et `hiddenUnderpath` (défaut vrai) — toutes les clés optionnelles ;
  un lecteur sans ce type refuse le fichier (« Type de point inconnu »), `schemaVersion` inchangé.
  Le variant `applique` (HP-SPEC-001, objet appliqué) porte `placementLength` (µm, [1000 ; 7000],
  défaut 2000), `tack` (0 point droit, 1 zigzag — défaut —, 2 feston), `tackWidth` (µm, [200 ; 20000],
  défaut 1500), `tackSpacing` (µm, [300 ; 20000], défaut 2000), `coverWidth` (µm, [500 ; 20000], défaut
  3000), `coverDensity` (µm, [200 ; 1500], défaut 400), `cutOffset` (µm, [-5000 ; 5000], défaut 0 ;
  positif = contour de découpe vers l'extérieur) et `stops` (booléen, défaut vrai : deux arrêts
  machine). Toutes les clés sont optionnelles et bornées à la lecture ; un `tack` hors [0 ; 2] est refusé.
  Un lecteur sans ce type refuse le fichier, `schemaVersion` inchangé.
  Le `running` (point de contour) porte en plus de `stitchLength`, `minLength`, `repeats`, `style`
  et `stemOffset` la clé optionnelle `chordTolerance` (µm entiers, défaut 0 = longueur de point
  fixe ; sinon flèche maximale entre un point et la courbe, voir *Point droit adaptatif*) : un
  ancien `.osp` se relit à l'identique.
  Le `satin` porte `continuous` (booléen, absent = faux) : colonne jamais interrompue entre deux
  barreaux ; écrit seulement s'il est vrai.
  Le `tatami` porte de même ses réglages avancés (Lot 7) : `underlayEdge`,
  `underlayParallel`, `underlayInset`, `underlaySpacing`, `hiddenUnderpath` et
  `entryPoint` — optionnels et rétrocompatibles. Le `directional`
  (remplissage directionnel, voir *Remplissage directionnel*) porte `guides`
  et `breakLines` (listes de chemins ouverts), `rowSpacing`, `stitchLength`,
  `edgeWeight`, `inset`, `stagger`, les réglages de sous-couche du tatami,
  `hiddenUnderpath`, `sectorOverlap`, `handmade`, `handmadeIntensity`,
  `seed`, `spacingRegularity` (réel [0 ; 1], absent = 0 ; borné à la
  lecture), `smoothField` (booléen, absent = faux : champ lissé) et l'objet `densityGradient` (`fromX`, `fromY`, `toX`, `toY`,
  `spacingFrom`, `spacingTo`, µm entiers ; `curve` entier 0 linéaire / 1 douce /
  2 marquée, absent = 0 ; absent = écart uniforme ; `densityStops` : arrêts
  `[position, poids]` d'un fondu, 2 à 64 ; avec `sharedRows: true`, arrêts
  `[position, poids, début]` d'une **grille de rangées partagée** : la couche coud
  la tranche `[début ; début + poids)` des rangées communes à tout le fondu,
  `début + poids ≤ 1` ; `sliceGrid` (2026-11-17, fondu à parts image) : grille
  `{originX, originY, cell, columns, rows, channels: 2, data}` dont les octets (base64,
  ligne par ligne, 2 par case) sont le début et la fin de la tranche de la couche sur 255,
  avec `sharedRows: true` ; sans `sharedRows`, la couche coud des rangées continues dont
  la densité est la part `fin − début`) — tous
  optionnels (défauts du modèle) ; son ajout n'a pas changé
  `schemaVersion`. Depuis le schéma v3, un objet
  peut aussi porter ses **retouches manuelles** (Lot 8.1, ADR-014) :
  `overrides` (**tableau** JSON obligatoire de `{index, pos?, type?, trimAfter}`
  — `index` désigne une position dans la vue brute de l'objet et doit être
  **unique** dans le tableau, `pos` un déplacement `{x, y}` en µm, `type`
  `"stitch"` ou `"jump"` ; chaque entrée doit porter au moins une modification
  effective — `pos`, `type`, ou `trimAfter: true`), `editedFingerprint`
  (empreinte FNV-1a 64 bits de la vue brute au moment de la dernière édition,
  entier **exact**, jamais passé par un `double`) et `editedPointCount` —
  **obligatoires et explicites** dès que `overrides` n'est pas vide (aucune
  valeur zéro implicite). Absents, ou `overrides` vide (métadonnées
  éventuellement présentes mais alors ignorées) → objet `Clean` (comportement
  actuel inchangé).
  L'ancre d'un **fondu multicolore** (`"type": "multicolorGradient"`) peut porter
  `imageWeights` (2026-11-17) : grille `{originX, originY, cell, columns, rows,
  channels, data}` (µm entiers ; `data` en base64, `channels` octets par case, ligne par
  ligne depuis le bas) donnant la part de chaque fil de `palette` sur 255, de somme 255
  par case. `channels` doit égaler le nombre de fils ; pas de 0,1 à 20 mm, au plus 1
  million de cases. Absente : profils par la rampe géométrique, fichier identique à
  l'octet près.
- `finishing` : finitions de la séquence (coupes automatiques, points d'arrêt,
  points courts -- `document::SequenceFinishing`) : `enabled`,
  `trimThreshold` (µm), `trimBeforeColorChange`, `lockType` (0 aucun, 1
  aller-retour, 2 triangle, 3 micro-zigzag), `lockLength` (µm), `lockPasses`,
  `filterShortStitches`, `minStitchLength` (µm). **Bloc absent** (projet
  antérieur) → finitions désactivées, séquence identique à avant ; clé absente
  dans un bloc présent → valeur par défaut. Ajout sans changement de
  `schemaVersion`. Clés ajoutées par le lot « moteur » (absentes = désactivé) :
  `splitLongStitches` (bool, défaut faux), `maxStitchLength` (µm, défaut 7000,
  borné à [1000 ; 12100]), `autoJoin` (bool, défaut faux ; entrée/sortie
  automatiques, HP-ENG-010).
  Sous-bloc `hiddenTravel` (HP-SEQ-006, absent = désactivé) : `enabled` (bool,
  défaut faux), `maxHiddenJump` (µm, défaut 2000, [0 ; 20000]),
  `maxBridgeLength` (µm, défaut 15000, [0 ; 100000]), `bridgeStitchLength` (µm,
  défaut 2500, [500 ; 12100]), `coverThreadWidth` (µm, défaut 400, [100 ; 2000]),
  `coverMargin` (µm, défaut 150, [0 ; 2000]), `allowSameColorSurface` (bool,
  défaut faux), `betweenObjects`, `withinObject`, `reorderUnderlay` (bool, défaut vrai : niveaux de
  l'optimisation des trajets), `reorderRegions` (bool, défaut faux : mode avancé).
  Sous-bloc `speed` (HP-SEQ-009, écrit seulement si une valeur est réglée ; absent = tout
  désactivé, longueurs en µm, 0 = désactivé) : `shortRunSingleLock` ([0 ; 50000]), `directLink`
  ([0 ; 2000]), `hiddenMaxStitch` et `straightMaxStitch` ([0 ; 7000]), `minUnderlayRun` et
  `minIsland` ([0 ; 20000]), `dropHiddenRuns` et `reorderIslands` (bool).
- Lot « moteur de points », clés additives d'un objet de broderie, écrites
  seulement hors défaut et bornées à la lecture : `join` (0 hérite du projet, 1
  automatique, 2 désactivé) ; `knockout` / `knockoutMargin` (HP-ENG-011 : absent = désactivé ; booléen, recouvrement conservé en µm, défaut 300) ; `connector` (HP-SEQ-005 : 0 hérite, 1 toujours couper, 2 ne jamais couper) ; dans `params` : tatami `pullCompensation` (µm,
  [0 ; 3000], HP-ENG-001 ; aussi `pullCompensation` et `pullMode` (0 manuelle, 1 automatique) pour echo, motif, radial, spirale et crosshatch, HP-STI-033, écrits seulement hors défaut), tatami `rowEndClip` (µm, [0 ; 5000], écrêtage des bouts de rangée) et `edgeOutline` (booléen, contour cousu par-dessus ; aussi pour le directionnel) et, pour tatami, directionnel, satin et auto-satin,
  `underlayMode` (0 manuelle, 1 automatique, HP-ENG-002) ; satin `border`
  (`width` µm [500 ; 20000], `side` 0 centré / 1 intérieur / 2 extérieur,
  `corner` 0 vifs / 1 arrondis, `pathSet`, `ring` : anneau suivi du vecteur
  source, HP-STI-004) ; satin et auto-satin `cornerMode` (0 aucun, 1 onglet, 2 chevauchement, 3 coupe)
  et `cornerThreshold` (radians, [15° ; 150°], défaut 60° ; HP-ENG-005) ; satin et auto-satin
  `jagged` (0 aucun, 1 côté A, 2 côté B, 3 les deux), `jaggedAmplitude` (µm, [200 ; 6000], défaut 1500)
  et `jaggedSeed` (entier non signé, défaut 1) : bord irrégulier, écrits hors défaut seulement
  (HP-STI-022). Concentrique (`contourFill`, FILL-CENTER) : clé facultative
  `center: {x, y}` (µm entiers, comme pour `radialFill` et `spiralFill`) ; absente →
  anneaux décalés du bord (comportement historique, fichier inchangé) ; présente →
  anneaux homothétiques du contour vers ce point (voir *Objets de broderie*).
  Aucun changement de `schemaVersion` : un ancien lecteur
  ignore ces clés.

### Fil de nuancier d'un objet (schéma v6)

Un objet de broderie peut référencer un fil : `"thread": {"chart": "<id du
nuancier>", "code": "<référence fabricant>"}` (= `thread_palette::ThreadKey`).
Le champ est **facultatif** : absent → couleur libre. Le `rgb` de l'objet reste
la **seule source de rendu** et de blocs de couleur ; assigner un fil copie la
couleur du fil dans `rgb`. Un fil dont le nuancier n'est pas chargé (nuancier
importé retiré) n'altère donc ni l'affichage ni l'export : seul son nom n'est
plus résolu. **Migration** : un projet v1 à v5 se charge sans `thread` (couleurs
libres) ; il est enregistré en v6 à la prochaine sauvegarde (copie `.vN.osp.bak`
conservée, comme pour les autres migrations). Un `thread` sans `chart` ou `code`
texte est refusé (`InvalidFile`). Les **nuanciers eux-mêmes** ne sont jamais
stockés dans le `.osp` (voir *Palettes et fils*).

### Méthode de l'auto-satin (schéma v7, conditionnel)

L'objet `autoSatin` porte la **méthode de calcul de ses traversées**, choisie par
l'utilisateur pour sa région :

- `strategy` : **nom** de la méthode, jamais un entier : `parallel_sweep` (balayage parallèle)
  ou `medial_axis` (axe médian vectoriel). Clé **absente** = squelette (le défaut) ;
- `sweepAngle` (radians, repère du modèle) : angle des traversées du balayage parallèle ;
  absent = automatique (perpendiculaire à l'axe principal de la forme).

**Règle de version** : le fichier n'est écrit en `schemaVersion` **7** que s'il contient au
moins un auto-satin dont la méthode n'est pas le squelette ; sinon il reste en **6** et se lit
dans les versions précédentes. Raison : un lecteur v6 ignorerait la clé `strategy` et
régénérerait un **autre** satin à l'export, à l'insu de l'utilisateur ; mieux vaut qu'il
refuse le fichier v7. Une méthode **inconnue** (fichier d'une version plus récente) est
refusée au chargement avec un message nommé : elle n'est jamais remplacée par le squelette.
Le presse-papiers d'objets transporte la méthode comme le fichier.

### Typographie fine d'un texte (schéma v8, conditionnel)

Un objet texte (`textObjects`) peut porter deux réglages de lettrage (HP-TXT-007, HP-TXT-012) :

- `kerningPairs` : tableau de `{left, right, adjust}` — `left`/`right` sont des **points de
  code Unicode** (entiers), `adjust` un écart en µm entiers (négatif = rapproche) qui
  **remplace** le crénage de la police pour la paire. Clé **absente** = aucun crénage manuel ;
  une entrée dont `left` ou `right` vaut 0 est ignorée à la lecture ;
- `ligatures` : booléen (ff, fi, fl, ffi, ffl quand la police les porte). Clé **absente** =
  `false`.

Ces clés ne sont écrites **que si elles sortent du défaut** (tableau non vide, `ligatures`
vrai). **Règle de version** (même principe que la méthode d'auto-satin) : le fichier n'est
écrit en `schemaVersion` **8** (`kSchemaVersionTextTypography`) que si au moins un texte
porte l'un de ces réglages ; sinon il garde sa version antérieure (6 ou 7), **octet pour
octet**. Raison : un lecteur v7 ignorerait ces clés et recomposerait le texte autrement à
la prochaine édition ; mieux vaut qu'il refuse le fichier v8. Les points ne sont toujours pas
stockés : les mêmes champs vides redonnent exactement les mêmes points qu'avant
(`tests/unit/lettering/test_text_typography.cpp`).

### Calques du document (schéma v9, conditionnel)

Le document peut définir des calques (HP-OBJ-024) : une clé `calques` au niveau du document,
tableau ordonné du **fond vers le dessus** de `{id, name, visible, locked}`, et une clé `calque`
(identifiant) sur les objets vectoriels. Un objet sans `calque`, ou dont le calque est inconnu,
appartient au calque du fond ; sans clé `calques`, le document a un seul calque implicite. Le rang
du calque est la clé principale de l'ordre de couture, l'ordre des `embroideryObjects` ne
départageant que les objets d'un même calque.

Le fichier n'est écrit en **v9 que si le document définit des calques** ; sinon il garde sa
version antérieure, octet pour octet. Raison : un lecteur v8 ignorerait les calques et coudrait
dans un autre ordre (`tests/unit/project_io/test_calque_persistence.cpp`).

### Préréglages de points (HP-ENG-013)

Clé facultative `stitchPresets` au niveau du document : tableau de `{name, params}` où `params`
a exactement la forme du champ `params` d'un objet de broderie. Absente = aucun préréglage ; une
entrée sans `params` lisible est ignorée. Aucune montée de `schemaVersion` : un lecteur plus ancien
ignore la clé sans conséquence sur la couture.

### Palette de segmentation épinglée (SEG-PALETTE-01)

Clé facultative `segmentationPalette` d'une source d'image : `{maxColors, references:[{id, rgb:
[r,g,b], samples:[[r,g,b]…]}]}`. Absente (projets antérieurs, ou aucune couleur épinglée) =
segmentation historique. Aucune montée de `schemaVersion` : un lecteur plus ancien ignore la clé.

## Versionnement et validation

`schemaVersion` vaut **6**, **7** si un auto-satin utilise une méthode autre que le squelette, ou **8** si un texte porte un crénage manuel ou des ligatures, ou **9** si le document définit des calques (v8 → v9 : clés `calques` et `calque`, voir plus haut ; v7 → v8 : `kerningPairs` et `ligatures` d'un texte, voir plus haut ; v6 → v7 : clé `strategy` et `sweepAngle` de l'auto-satin, voir plus haut ; v5 → v6 : fil de nuancier `thread` des objets de broderie (`{chart, code}`, voir *Palettes et fils*) ; objets texte du lettrage, clé `textObjects`
(id, text, fontFamily/fontFile/fontBuiltin/faceIndex, capHeight, letterSpacing, wordSpacing,
lineSpacing, kerning, align, justifyWidth, origin, rotation, rgb, fill, maxSatinWidth, density ;
µm entiers, rotation en radians) et `textOwner` sur les objets vectoriels, voir `lettering.md` ;
v1 → v2 : cadre `canvas` et barreaux satin
`rungs` ; v2 → v3 : retouches manuelles `overrides`/`editedFingerprint`/
`editedPointCount` par objet de broderie, Lot 8.1 ; v3 → v4 : intermédiaire ; v4 → v5 :
variant `autoSatin`, auto-satin par squelette ; v5 → v6 : fil de nuancier
`thread` d'un objet de broderie, HP-THR-004). La lecture est
**rétrocompatible** : un fichier v1 ou v2 se charge (cadre 100×100 par défaut
si absent, aucun barreau, aucune retouche → état `Clean`). Une version
**supérieure** à celle du binaire est refusée proprement (`UnsupportedFormat`) ;
  un JSON invalide, une topologie satin incohérente (`sectionCount == 0` ou
  `sectionIndex >= sectionCount`), une valeur hors bornes (index négatif, non entier, ou
au-delà de `numeric_limits<size_t>::max()`, coordonnée au-delà d'un `int32`,
compteur au-delà d'un `uint32`, type de point inconnu), un `overrides` qui
n'est pas un tableau, un `index` en double, une entrée sans modification
effective, des métadonnées `editedFingerprint`/`editedPointCount` manquantes
pour un tableau non vide, ou une carte de labels incohérente renvoie une
erreur utile (`InvalidFile`), jamais une troncature silencieuse.

### Migrations de schéma (HP-FMT-021)

`libs/project_io/src/migrations.cpp` tient une **table d'étapes versionnées** `vN → vN+1`
(`migration_steps()`), contiguë de v1 à `kMaxReadableSchemaVersion - 1` (garde
`static_assert`). `load_project` appelle `migrate_project_json` après les contrôles de
version : le JSON d'un fichier de version N subit, dans l'ordre, les étapes N, N+1, … jusqu'à
la version lisible la plus récente, puis seulement `project_from_json` le lit. Un fichier
déjà à jour ne subit aucune étape (idempotent) ; la sortie est déterministe.

| Étape | Transformation explicite |
|---|---|
| v1 → v2 | satin sans `rungs` → `rungs: []` ; document sans `canvas` → 100×100 mm |
| v2 → v3 | aucune réécriture (absence de `overrides` = objet `Clean`) |
| v3 → v4 | satin sans `maxWidthHard` → 48 000 µm |
| v4 → v5 | aucune (finitions optionnelles, défauts du lecteur) |
| v5 → v6 | aucune (absence de `thread` / `textObjects` = aucun) |
| v6 → v7 | aucune (absence de `strategy` = squelette) |
| v7 → v8 | aucune (absence de `kerningPairs` / `ligatures` = pas de crénage manuel, pas de ligatures) |
| v8 → v9 | aucune (absence de `calques` / `calque` = un seul calque implicite) |

Les étapes « aucune » existent quand même : la table reste sans trou et une future version
n'a qu'à ajouter une ligne. Un fichier d'une version **future** (> `kMaxReadableSchemaVersion`)
est refusé en `UnsupportedFormat` avec un message nommant les deux versions. Tests :
`tests/unit/project_io/test_schema_migrations.cpp` construit un `project.json` par version
(v1 à v9) et le relit. `tests/fixtures/osp/` n'existe pas : les anciens fichiers sont forgés
en test, plus lisibles qu'un binaire figé.

## Sauvegarde atomique

`save_project` écrit d'abord un fichier temporaire `.osp.tmp` puis le **renomme** :
un plantage pendant l'écriture ne corrompt jamais le fichier existant.

## Aller-retour

Le test d'intégration vérifie que `save` puis `load` restitue exactement l'image
(PNG sans perte), les opérations, les labels de segmentation, les tangentes de
nœuds et les paramètres des trois types de points.

Limitation : la **sauvegarde automatique** et la **récupération après crash** sont
**prévues**, non implémentées.
Le cache des points générés n'est pas stocké (il est recalculé au chargement).

## Implémentation associée

- `libs/project_io/include/openstitch/project_io/project_io.hpp` —
  `save_project`, `load_project`, `kSchemaVersion`.
- `libs/project_io/src/json_serialize.cpp` — sérialisation du document.
- `libs/project_io/src/archive.cpp` — lecture/écriture ZIP (minizip-ng encapsulé).
- `libs/project_io/src/project_io.cpp` — orchestration, écriture atomique.
- `libs/project_io/include/openstitch/project_io/migrations.hpp`, `src/migrations.cpp` —
  table de migrations versionnées.
- Tests : `tests/unit/project_io/test_roundtrip.cpp`,
  `tests/unit/project_io/test_overrides_persistence.cpp` (retouches v3,
  migration v1/v2, topologie satin optionnelle/rétrocompatible, validation
  stricte).
