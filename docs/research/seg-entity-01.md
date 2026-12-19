# SEG-ENTITY-01 — Segmentation par entités et parties : lots L1 à L7

*Lots du 2026-11-30 au 2026-12-01 (L1 : banc et baseline ; L2 : regroupement post hoc ; L3 : granularités SAM 2.1 ; L4 : première image réelle). Aucun nouveau modèle installé ni exécuté, aucune intégration
dans `ai-worker/`, aucun changement de Studio ni du moteur. Fiche Notion : SEG-ENTITY-01 (chantier pivot
AUTO-DIGITIZE, lot AD-9).*

## Objectif rappelé

Une **entité** sort comme **une** région, quelle que soit sa couleur (montagne à trois couleurs) ; deux
entités de même couleur ne fusionnent pas (deux pommes rouges qui se touchent) ; les **parties** d'une
entité restent accessibles (tentacules d'un calamar, de la couleur du manteau).

## Ce que ce lot ajoute au banc existant

Pas de second banc : on étend `scripts/openstitch_ai_bench.py` (protocole, rapport et métriques de PR-01).

| Élément | Où | Rôle |
|---|---|---|
| Cas `entity-synth-01` (CC0, 320×240 px = 160×120 mm) | `scripts/ai_bench/entity_scene.py`, `tests/fixtures/ai-benchmark/entity-manifest.json` | Montagne multicolore, calamar à 4 tentacules séparés de même couleur et œil (trou), arbre dont le houppier a la couleur de la forêt, deux pommes rouges qui se touchent, aqueduc à arches ouvertes, fond tissu en serge à deux tons. Une entité = une famille du manifeste. |
| Sur-segmentation | `metrics.FamilyScore.pure_regions` | Nombre de régions majoritairement contenues dans l'entité. |
| Sous-segmentation | `metrics.family_merges` → `merged_with` | La meilleure région d'une entité couvre aussi ≥ 50 % d'une autre entité. Sans ce contrôle, deux pommes rendues en une région ont chacune IoU ≈ 0,5 et paraissent « présentes ». |
| Entité en une région | `entity_ok` | Meilleure région unique à IoU ≥ 0,8 **et** aucune fusion. Seuil provisoire : à 0,5, la roche seule d'une montagne tricolore passerait pour la montagne (IoU 0,51). |
| Témoin `entity_oracle` | `scripts/ai_bench/backends.py` | Une région par famille : 6/6 entités, mais échoue la porte des parties. L'oracle de parties (`oracle`) fait l'inverse (3/6 entités, porte des parties OK). Les deux niveaux sont complémentaires. |

    python scripts/openstitch_ai_bench.py --out out --manifest tests/fixtures/ai-benchmark/entity-manifest.json \
      --backends cielab,sam2,sam2_entities --sam-profile balanced+detail --controls --cli <openstitch-cli> --sam-models <dossier> --sam-python <python avec torch+sam2>

## Baseline mesurée (2026-11-30)

Machine : RTX 5060 Ti 16 Go. SAM 2.1 small, génération automatique, profil `balanced` (`sam2.1_hiera_small.pt`,
SHA-256 `6d1aa6f3…dc4d38`), environnement hors dépôt (Python 3.10, PyTorch 2.11 + CUDA 12.8).
CIELAB : `openstitch-cli` Release compilé à `f7108dd9` (options de segmentation ajoutées depuis, #479,
désactivées par défaut), `--max-colors 12 --skip-background no`. Runner à `467d7915` + ce lot.
Une exécution par configuration, une image synthétique : **ces chiffres valident la chaîne et la métrique,
ils ne classent pas les modèles sur de vraies illustrations.**

### `entity-synth-01` — IoU de la meilleure région unique par entité

| entité | piège | CIELAB | SAM 2.1 small auto | oracle de parties | entity_oracle |
|---|---|---|---|---|---|
| montagne | 3 couleurs, 1 entité | 0,50 (3 morceaux) ✗ | 0,51 (3 morceaux) ✗ | 0,51 ✗ | 1,00 ✓ |
| aqueduc | arches (concavités) | 0,86 ✓ | 1,00 ✓ | 1,00 ✓ | 1,00 ✓ |
| arbre | houppier couleur de la forêt | 0,72 ✗ | 1,00 ✓ | 0,76 ✗ | 1,00 ✓ |
| calamar | tentacules séparés, même couleur | 0,80 ✓ | 0,76 ✗ (tentacules perdus) | 0,75 ✗ | 1,00 ✓ |
| pomme gauche | même couleur, se touchent | 0,45, **fusionnée** ✗ | 0,97 ✓ | 0,98 ✓ | 1,00 ✓ |
| pomme droite | idem | 0,46, **fusionnée** ✗ | 0,97 ✓ | 0,98 ✓ | 1,00 ✓ |
| **entités en 1 région** | | **2/6** | **4/6** | 3/6 | 6/6 |
| fond tissu (non sujet) | serge 2 tons | 298 régions, IoU 0,07 | 1 région, IoU 0,98 | — | — |
| porte des parties requises | | échec : tentacules, 2 pommes | échec : tentacules | OK | échec (pas de parties) |

Sur `marine-synth-01` (inchangé), aucune des deux configurations réelles ne rend le voilier ou le phare en
une région (SAM 2.1 : 0,36 et 0,26 ; 0/2 entités), conformément aux résultats du 2026-10-26.

### Lecture

- **Ce que SAM 2.1 automatique fait déjà** : séparer deux objets de même couleur par leur forme (les pommes),
  regrouper un objet bicolore compact (l'arbre), absorber un fond texturé en une région. CIELAB échoue sur
  ces trois points par construction (couleur seule).
- **Ce qui manque aux deux** : l'entité multicolore étendue (montagne, voilier, phare : aucun ne dépasse 0,51)
  et les parties fines de même couleur (tentacules de 3 px absents chez SAM 2.1, pas de masque).
- Le manque visé par SEG-ENTITY-01 est donc **réel et mesurable** sur le banc : regroupement d'entités
  multicolores sans planner texte. Les seuils d'adoption restent à fixer sur corpus réel.
- **Non mesuré dans ce lot** : temps d'inférence par image et pic VRAM/RAM (l'exécution complète des deux
  cas, contrôles et chargement du modèle compris, a pris 70 s + 21 s, ce qui n'est pas un temps d'inférence),
  1K/2K/4K et crops, nombre de retouches, cas réels (calamar, arbre, aqueduc, train photographiés).

## Candidats : audit des licences (pièces publiques lues le 2026-11-30)

| Candidat | Code | Poids | Verdict L1 |
|---|---|---|---|
| CropFormer (`qqlu/Entity`, Entityv2) | **CC BY-NC 4.0** (fichier `LICENSE` lu) | même licence annoncée par le README ; Google Drive / Hugging Face | **Exclu** de l'intégration : non commercial, incompatible avec la distribution Apache-2.0 d'OpenStitch. Comparateur de recherche hors dépôt seulement, sur décision du mainteneur. |
| Semantic-SAM (`UX-Decoder/Semantic-SAM`) | **aucune licence publiée** (pas de fichier `LICENSE`, rien au README) | aucune licence indiquée (GitHub Releases) | **Bloqué** : « non confirmé interdit l'intégration ». Techniquement le plus proche du besoin (mode automatique, granularités 1–6 du tout aux parties), mais PyTorch 1.13.1/CUDA 11.3 et fork Detectron2. |
| UnSAM (`frank-xwang/UnSAM`) | README : « majority … licensed under the CC-BY-NC license » ; fichier `LICENSE` introuvable | non indiquée (Google Drive, Hugging Face) | **Exclu** de l'intégration : non commercial. |

Conséquence : **aucun des trois candidats ne peut être intégré via `Backend.predict` en l'état.** Les lots
« CropFormer », « Semantic-SAM » et « UnSAM » de la fiche se réduisent à des comparaisons de recherche hors
dépôt, à n'engager qu'après décision explicite du mainteneur (poids à télécharger, environnements CUDA anciens).

## L2 — regroupement *post hoc* des masques SAM 2.1 (2026-11-30)

Piste intégrable sans nouveau modèle : `scripts/ai_bench/entity_group.py`, backend `sam2_entities`
(mêmes masques que `sam2`, une seule inférence partagée). Python pur, entiers, déterministe.

- **Méthode** : partition visible (le plus petit masque l'emporte, pixels non couverts = étiquette 0),
  atomes 4-connexes, fond = atome qui touche au moins deux bords de l'image, puis agglomération de la paire
  adjacente au plus fort rapport *contact / min(périmètres)* tant qu'il vaut au moins **0,25**. Les parties
  d'un objet s'emboîtent (la neige borde la roche sur une grande part de son contour) ; deux objets
  distincts se touchent seulement (deux pommes rondes : ≈ 0,1).
- **Seuil fixé avant la mesure**, ni appris ni ajusté ; balayage de sensibilité ci-dessous, à titre
  d'information seulement.
- **Sortie hiérarchique** : les masques d'origine restent les *parties* ; les groupes forment un niveau
  *entité* (`BackendResult.entity_regions`) noté seulement par les métriques d'entités. Sans cette séparation,
  la région « montagne » passait pour pure dans la roche (≥ 50 % de sa surface) et faisait tomber l'IoU
  d'union de la roche de 0,99 à 0,50 : artefact de notation, pas un effet réel.
- **Nouvelle mesure de garde** : `entities.entity_regions_spanning` liste les régions du niveau entité qui
  couvrent au moins 50 % de deux familles ou plus (regroupement abusif). Un tel groupe peut avaler toute la
  scène sans être la meilleure région d'aucune entité, donc rester invisible pour `merged_with`.

### Résultats (SAM 2.1 small, `balanced`, mêmes poids qu'en L1 ; trois exécutions identiques)

| cas / entité | `sam2` | `sam2_entities` |
|---|---|---|
| montagne | 0,51 ✗ | **0,98 ✓** |
| aqueduc, arbre, pommes | ✓ (inchangé) | ✓ (inchangé, pommes **non** fusionnées) |
| calamar | 0,76 ✗ | 0,76 ✗ (tentacules toujours hors des masques) |
| **entités en 1 région** (`entity-synth-01`) | **4/6** | **5/6** |
| voilier (`marine-synth-01`) | 0,36 ✗ | 0,78 ✗ (sous le seuil de 0,8) |
| phare | 0,26 ✗ | 0,31 ✗ |
| **entités en 1 région** (`marine-synth-01`) | 0/2 | 0/2 |
| parties (objets, porte, protégés) | — | **identiques** à `sam2` sur les deux cas |
| groupes à cheval sur plusieurs entités | — | aucun sur les deux cas |

### Sensibilité au seuil (information, pas réglage)

| seuil | 0,10 | 0,15 | 0,20 | **0,25** | 0,30 | 0,40 | 0,50 |
|---|---|---|---|---|---|---|---|
| montagne | 0,98 ✓ | 0,98 ✓ | 0,98 ✓ | **0,98 ✓** | 0,56 | 0,51 | 0,51 |
| calamar | 0,91 ✓ | 0,91 ✓ | 0,76 | **0,76** | 0,76 | 0,76 | 0,76 |
| voilier | 0,36 | 0,60 | 0,60 | **0,78** | 0,78 | 0,78 | 0,51 |
| phare | 0,26 | 0,38 | 0,31 | **0,31** | 0,40 | 0,26 | 0,26 |

Aucun seuil ne règle tout : la montagne demande ≤ 0,25 (0,25 est donc au bord), le calamar complet
(tentacules non couverts recollés au manteau) ≤ 0,15, seuil auquel le voilier se dégrade. Les pommes ne
fusionnent à aucun seuil testé.

### Limites établies

- **Fond fragmenté** : avec le faux worker des tests (un masque par composante de couleur, donc la serge
  en centaines de bandes), les bandes s'enchaînent et un groupe avale toute la scène (2/6 entités, groupe à
  cheval sur les six). Le regroupement suppose un fond rendu en un seul masque, ce que SAM 2.1 a fait ici ;
  une vraie photo de tissu reste à vérifier. Test `test_sam2_entities_scores_parts_on_parts_only`.
- Une partie absente des masques ne peut pas être regroupée (tentacules à 0,25).
- Deux images synthétiques seulement ; temps du regroupement (Python pur, 320×240) non mesuré.

## L3 — plusieurs granularités SAM 2.1 (2026-12-01)

Option `--sam-profile` du banc (`main_shapes`, `balanced`, `detail`, `balanced+detail`). Les profils sont
ceux du worker existant (`sam-worker/sam_service.py`), inchangés. `balanced+detail` envoie deux requêtes
dans la même session du worker (un seul chargement du modèle) et réunit les masques, doublons exacts retirés.
Le regroupement L2 reste à son seuil de 0,25.

**Exploratoire** : cette combinaison a été choisie *après* avoir vu les deux profils séparés sur les deux
mêmes images. Ce n'est pas une validation, c'est une piste à confirmer sur corpus réel.

| profil | backend | entités `entity-synth-01` | porte parties `marine` | protégés `marine` | entités `marine` | durée totale (entité / marine) |
|---|---|---|---|---|---|---|
| balanced | sam2 | 4/6 | échec (grand-voile, mât) | 6/9 | 0/2 | 14 s / 12 s |
| balanced | sam2_entities | 5/6 | idem | 6/9 | 0/2 | (même inférence) |
| detail | sam2 | 4/6 (calamar ✓ 0,99, arbre ✗ 0,76) | échec (foc) | 7/9 | 0/2 | 31 s / 21 s |
| detail | sam2_entities | 5/6 | idem | 7/9 | 0/2 | |
| balanced+detail | sam2 | 5/6 | **OK** | 8/9 | 0/2 | 34 s / 24 s |
| **balanced+detail** | **sam2_entities** | **6/6** | **OK** | 8/9 | 0/2 (voilier 0,78, phare 0,40) | |

Durées : exécution complète du banc (démarrage du worker, chargement du modèle, inférence, notation en
Python pur), pas un temps d'inférence. VRAM non mesurée.

- Le profil `detail` rend un masque du calamar entier, tentacules compris ; `balanced` rend l'arbre entier.
  Aucun profil seul ne fait les deux, et le regroupement apporte la montagne.
- **Toujours en échec** : la partie « tentacules » (aucun masque de tentacule seul, quel que soit le
  profil) ; le voilier et le phare comme entités (0,78 et 0,40, au mieux).
- Aucun groupe à cheval sur plusieurs entités, aucune fusion des pommes, dans les six configurations.

## L4 — première image réelle, test par points (2026-12-01)

Image : illustration brodée « galion au couchant » fournie par l'utilisateur (3840×2160, réduite à 1000×562).
Image versée au dépôt le 2026-12-01 avec l'accord de son auteur (le mainteneur), sous Apache-2.0 :
`tests/fixtures/ai-benchmark/galion-couchant-01/` (image réduite, `points.json` avec empreinte SHA-256 et droits).

- **Protocole** (`scripts/ai_bench/points_probe.py`) : pas de masque or, mais quelques points par entité. Un
  point `pos` par partie de couleur différente (coque, voile sombre, voile jaune, voile rouge, voile claire du
  galion) et des points `neg` à refuser (nuages voisins, mer sous la coque). Une entité est rendue en une
  région si une même région contient tous ses `pos` et aucun `neg`. C'est une condition nécessaire, pas
  suffisante : chaque configuration produit une image de contrôle, inspectée à l'œil.
- Cinq entités : galion (5 `pos`, 3 `neg`), voilier du centre, voilier de droite (petit, sur les collines),
  soleil, falaise rouge et bleue (multicolore).

| configuration | entités en 1 région | durée du backend | régions |
|---|---|---|---|
| CIELAB (`openstitch-cli` à `f7108dd9`) | 1/5 (soleil seul) | 4,4 s | 305 |
| SAM 2.1 `balanced` | 4/5 (voilier de droite absent) | 15,8 s | 55 |
| SAM 2.1 `balanced` + regroupement | 4/5 (voilier de droite **fusionné** : groupe abusif) | + 1,6 s | 56 |
| SAM 2.1 `detail` | **5/5** | 24,6 s | 101 |
| SAM 2.1 `detail` + regroupement | 5/5 | + 2,4 s | 103 |
| SAM 2.1 `balanced+detail` | 5/5 | 28,7 s | 156 |
| SAM 2.1 `balanced+detail` + regroupement | 5/5 | + 4,6 s | 161 |

Durées : démarrage du worker, chargement du modèle, inférence et décodage des masques (pas un temps
d'inférence seul) ; regroupement en Python pur sur 1000×562. VRAM non mesurée.

**Inspection des images de contrôle** :

- SAM 2.1 rend le galion en **une** silhouette propre : coque, quatre voiles de couleurs différentes,
  mâts et pavillon, sans les nuages voisins. Il ne manque qu'une partie du beaupré à gauche. Les espaces de
  ciel entre les haubans sont inclus dans la silhouette.
- CIELAB ne rend en une région que le soleil ; galion, voiliers et falaise
  sont éclatés par couleur.
- **Le regroupement L2 n'apporte rien ici et nuit** : en `balanced`, il fabrique un groupe qui avale le
  voilier de droite, les collines, des bandes de ciel et la mer devant la falaise. C'est le défaut du fond
  fragmenté observé avec le faux worker, cette fois sur une vraie image. Le test par points ne le voit que
  parce qu'un point `neg` tombe sur les collines ; il faut l'image de contrôle pour en voir l'étendue.

**Lecture** : sur cette image (illustration à contours noirs épais, cas favorable), le besoin d'entités est
couvert par SAM 2.1 seul, à condition d'utiliser le profil `detail` pour les petits objets. Le regroupement
géométrique, utile sur la montagne synthétique, n'est **pas** à porter tel quel : il crée des groupes abusifs
dès que le fond est en plusieurs morceaux. Une image ne fait pas un corpus. Les parties ne sont pas mesurées
ici (pas de points par partie).

## L5 — deux images réelles de plus : train sur viaduc, paysage monochrome (2026-12-01)

Deux illustrations du mainteneur, versées sous Apache-2.0 avec leurs points (`train-viaduc-01`,
`lac-monochrome-01`, 1000×750, réduites depuis 1448×1086). Même protocole que L4 ; points recalés
automatiquement sur la couleur attendue (rayon 14 px, pour ne pas tomber sur un contour noir) puis vérifiés à l'œil.

| Configuration | Train : entités en 1 région (régions, s) | Lac (régions, s) |
|---|---|---|
| CIELAB (`openstitch-cli`) | 0/5 (989, 13,3) | 0/4 (7 056, 21,0) |
| SAM 2.1 balanced | 0/5 (72, 22,3) | 1/4 (18, 16,2) |
| SAM 2.1 detail | 0/5 (161, 28,2) | 1/4 (45, 19,1) |
| SAM 2.1 balanced+detail | 0/5 (233, 34,2) | 1/4 (63, 20,2) |
| les mêmes + regroupement L2 | identiques | identiques |

Temps : backend complet, chargement du modèle compris. Entités du train : train, viaduc, montagne,
rivière, sapin de droite ; du lac : branche, eau, rive, arbres lointains (seule la rive passe).

Inspection de toutes les régions SAM detail (pas seulement celles retenues par le test) :

- **Train** : locomotive, premier et second wagon sont trois régions distinctes ; le viaduc se décompose
  en tablier + arches d'un côté et chaque pile de l'autre ; la rivière est surtout non couverte (eau sombre
  à reflets). Ce sont de bonnes *parties*, mais aucune *entité* multicolore n'est rendue entière. Le
  regroupement L2 n'en réunit aucune (scores identiques ; cause non mesurée, probablement le faible
  contact locomotive-wagon, limité à l'attelage).
- **Lac monochrome** : SAM ne couvre que 18 % de l'image (feuillages, nuages, buissons, rive) ; ni les
  branches fines, ni l'eau texturée, ni le ciel (toile nue). CIELAB y découpe la texture en 7 056 régions.
- **Lecture** : le galion (L4) était un cas favorable, des aplats cernés de noir épais. Sur ces deux
  images, aucun backend disponible ne rend les entités ; SAM 2.1 en masques automatiques donne des parties,
  et l'image monochrome échappe à la fois à la couleur et à SAM. Les invites ciblées (un clic par entité,
  à la façon des points de ce test) sont la piste suivante à mesurer, pas encore essayée.

Non vérifié : VRAM, parties mesurées contre un or (seulement inspectées), invites ciblées.

## L6 — invites par clics : un clic par objet (2026-12-01)

**Worker** : nouvelle requête `segment_points` (additive, le protocole v1 et `segment_image` sont inchangés).
Pour chaque invite `{"id", "points", "labels"}` (1 = inclure, 0 = exclure, pixels source), les trois masques
candidats de SAM 2.1 et leur IoU prédite, image encodée une seule fois ; réponse `points_result` qui rattache
chaque candidat à son invite. Invite invalide → `INVALID_PROMPT`. Tests pytest du worker : 47/47 en local,
**dans un environnement jetable** : ils ne tournent dans aucun job de CI.

**Protocole** (`points_probe.py`) : un seul clic, sur le premier point `pos` de l'entité ; le test porte sur les
autres points, invisibles pour le modèle. Choix du candidat : meilleure IoU prédite (`score`), le plus large
(`large`), ou l'un des trois si l'un passe (`un des 3`, l'utilisateur fait défiler les candidats). `tous
les points` donne en invite les points `pos` et `neg` (clics de correction) : borne haute optimiste.

**Règle durcie pour toutes les configurations** : les points `pos` des autres entités comptent comme `neg`.
Sans elle, le masque « viaduc » qui englobait les wagons passait. Les scores des masques automatiques
(L4, L5) sont inchangés sous cette règle (relancés).

| Configuration | Galion | Train | Lac | Total |
|---|---|---|---|---|
| CIELAB | 1/5 | 0/5 | 0/4 | 1/14 |
| SAM 2.1 automatique, meilleur réglage (detail) | 5/5 | 0/5 | 1/4 | 6/14 |
| 1 clic, candidat de meilleur score | 4/5 | 0/5 | 3/4 | 7/14 |
| 1 clic, candidat le plus large | 0/5 | 3/5 | 2/4 | 5/14 |
| **1 clic, l'un des 3 candidats** | 4/5 | 3/5 | **4/4** | **11/14** |
| clics de correction (tous les points, borne haute) | 5/5 | **5/5** | 3/4 | **13/14** |

Temps : 8 à 9 s par image pour toutes les invites, chargement du modèle compris (16 à 34 s en automatique).
Masques identiques d'une exécution à l'autre (vérifié sur deux passes).

Inspection des images de contrôle :

- **Galion** : silhouette propre, mais le masque garde un îlot détaché sur le voilier du centre (le point
  croisé qui le fait échouer) ; aucun des trois candidats ne passe.
- **Train** : en un clic, train, montagne et sapin entiers ; le viaduc englobe les wagons, la rivière
  s'arrête à mi-course. Avec les clics de correction, les cinq passent.
- **Lac** : un clic suffit pour la branche, l'eau, la rive et (avec le bon candidat) les arbres lointains ;
  mais la « branche » est tout le houppier, ciel entre les feuilles compris : brodé tel quel, ce serait un
  aplat. À traiter comme une entité à trous, pas comme un masque plein.
- **Lecture** : le candidat par défaut n'est pas stable d'une image à l'autre (score pour le galion et le
  lac, le plus large pour le train). Un clic + défilement des candidats + clics d'exclusion est le geste
  qui marche ; un choix automatique du candidat ne suffit pas.

Non vérifié : VRAM ; contours contre un or (seulement points + inspection) ; plusieurs utilisateurs réels
(le clic est toujours le premier point `pos`, pas un clic humain) ; branchement dans Studio.

## L7 — de la segmentation à la broderie : SAM pour les ensembles, couleur dans chaque calque (2026-12-01)

Question du mainteneur : des segmentations *complètes* et des résultats **brodables**, pas seulement le
test par points. Trois images réelles du dépôt, 120 mm de large (211,67 dpi), rendus réalistes du moteur
et DST exportés ; captures dans `build/seg-entity-captures/` (hors dépôt).

**Segmentations complètes (train).** Couleur actuelle : 989 morceaux, aucun objet. SAM automatique
(`detail`) : 161 masques, 28 % de l'image non couverts (tous les traits noirs), train et viaduc toujours
morcelés. SAM par clics : cinq objets nets (viaduc et rivière avec clics d'exclusion).

**Ce qui ne suffit pas : identité SAM + palette globale.** Objets SAM découpés par les 7 classes de
couleur du projet actuel, importés par `semantic_import` : rendu quasi identique au projet actuel, et
jusqu'à 5 fois plus de changements de fil (la couture suit les objets). L'identité seule ne change ni
les couleurs ni le choix des points.

**Ce qui marche : la couleur refaite DANS chaque objet** (idée du mainteneur : « SAM est bon pour les
gros ensembles, notre segmentation pour les détails »). Livré par les calques existants (HP-OBJ-024),
qui portent déjà chacun leur image et leur segmentation, et dont la transparence est du fond pour la
segmentation :

- `scripts/ai_bench/click_layers.py` : clics → masques SAM 2.1 (premier candidat qui passe le test par
  points, sinon invite inclure/exclure) → fichier OpenRaster, calque « reste » au fond puis objets du
  plus grand au plus petit, sans recouvrement ; `--contours eau,rive` étiquette des calques en traits ;
- `openstitch-cli project digitize-layers` (`project_ops::digitize_layers_into`) : chaque calque est
  segmenté et numérisé seul par la chaîne commune (`digitize_objects`), un seul projet, un seul DST,
  l'ordre des calques étant l'ordre de couture (voir `docs/source/cli-project.md`).

| Image | Actuel, défaut | Actuel, formes+ | Calques SAM, formes+ |
|---|---|---|---|
| Galion : points / fils / coupes | 11 381 / 4 / 169 | 23 153 / 5 / 255 | 23 006 / 20 / 370 |
| Train | 10 997 / 6 / 375 | 22 820 / 8 / 635 | 25 283 / 42 / 755 |
| Lac (formes+ ; calques : eau, rive, arbres en traits) | 18 682 / 6 / 747 | 45 273 / 7 / 1 435 | 38 790 / 38 / 1 397 |

« formes+ » = `--satin-bands --flow-fill --solid-block --fine-structures`. Inspection des rendus :

- **Galion** : nettement meilleur en calques. Coque, mâts et voiles lisibles, petits voiliers et soleil
  présents, bandes du couchant ; le projet entier mélange coque et nuages ;
- **Train** : train et viaduc d'un bloc, montagne avec sa neige ; la locomotive (rouge très sombre) est
  en partie rendue au tissu noir par la règle de la couleur du fond, et la pierre du viaduc reste
  morcelée ;
- **Lac** : l'eau en traits (hachures) est la bonne technique pour une gravure ; feuillage et branche en
  aplats restent lourds. Aucun réglage global ne convient à cette image : il faut une technique par objet,
  ce que les étiquettes de calque permettent ;
- **Coût** : 4 à 7 fois plus de changements de fil (une palette par calque, couture par calque).

**Studio (même lot).** Après l'import d'un `.ora` (déjà existant), l'espace Segmentation affiche en tête
une carte « IMAGE EN CALQUES » et le bouton « Numériser chaque calque séparément »
(`RegionController::regenerateAllLayers` → `desktop_v2::resegmentAllLayers`) : mêmes règles que la
commande CLI, objets dessinés à la main conservés, un seul Ctrl+Z ; le message d'import indique où se
trouve le geste. Parcours : environ 3 gestes par calque avant (choisir, segmenter, régénérer), 1 après.

Non vérifié : essai sur machine ; clics réels d'un utilisateur ; erreurs « hors-cadre » des contrôles
(cadre par défaut de 100 mm pour un dessin de 120 mm, même défaut pour `project digitize`) ; clic réel dans Studio avec le vrai
SAM 2 (mesures faites au niveau du worker, ci-dessous).

**Session persistante (même lot).** `ObjectPickSession` garde le worker IA ouvert tant que l'outil est
actif (fermé en le quittant, relancé au clic suivant s'il tombe). Mesure réelle, SAM 2.1 small sur le
galion, un seul worker : démarrage 10,1 s une fois, premier clic 2,7 s (poids chargés), puis 0,1 s pour
le soleil et 0,1 s pour la falaise — contre ~24 s à chaque clic quand le worker était relancé.

**Studio, lot 2 : « Cliquer sur un objet ».** Le protocole `openstitch.ai.backend/1` accepte l'invite
`point` (clics inclure/exclure ; plusieurs candidats de même `prompt_index`), le backend `sam2-box` la
traite avec `multimask_output` (trois candidats), le faux backend aussi. Dans l'onglet Segmentation, la
carte « SÉPARER LES OBJETS » active l'outil : un clic sur l'objet (Alt ou clic droit : exclure) donne les
propositions, la mieux notée d'abord, Tab pour défiler, Entrée crée le calque (l'objet quitte l'image,
qui garde le reste), Échap recommence. Le parcours complet tient dans Studio : cliquer chaque objet,
puis « Numériser chaque calque séparément ».

## Prochaines étapes proposées

1. Décision du mainteneur : autoriser ou non des comparaisons de recherche hors dépôt avec CropFormer/UnSAM
   (CC BY-NC), et demander une licence aux auteurs de Semantic-SAM.
2. Corpus réel (AD-1/E14) : photos ou illustrations du calamar, de l'arbre, de la montagne, de l'aqueduc/train,
   avec droits consignés ; relever temps et VRAM par image. **Préalable** à toute conclusion sur le
   regroupement L2 et à son portage en C++ : deux scènes synthétiques ne suffisent pas.
3. Regroupement L2 : ne pas le porter tel quel (groupe abusif sur le galion, aucun gain sur le train et le lac) ; le reprendre seulement
   avec une garde contre le fond fragmenté, jugée sur plusieurs images réelles ; parties fines (tentacules) toujours absentes des masques SAM 2.1 : invites ciblées ou autre segmenteur.
