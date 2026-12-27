# Comparaison auto-satin par objet — C02 (agent)

État : script d'orchestration du moteur OpenStitch réel, sans modification
du format OSP. Le client CLI fournit déjà les trois stratégies de satin et
les analyses de couverture. Le script évite les opérations répétitives aux
agents et conserve toutes les variantes pour comparaison.

## Exécution

~~~bash
python3 scripts/openstitch_satin_compare.py motif.osp \
    --object 48 --out-dir essais/satin_48 --cli /chemin/openstitch-cli
~~~

Options :
- --spacing-mm 0.4 : écartement identique pour les trois variantes.
- --no-render : désactiver les images réalistes pour un test rapide.
- --out-dir : répertoire de nouveaux essais ; tout fichier de variante
  existant entraîne un refus, aucun écrasement silencieux.

Trois variantes, produites à partir du **même OSP source** :
skeleton, parallel_sweep, medial_axis.

Le script utilise successivement :
1. project inspect --object : identifier l'objet et son type.
2. project apply --dry-run : tester la conversion native avant modification.
3. project apply -o variante.osp : produire une copie, jamais toucher la source.
4. project inspect --object et project check --only : mesurer points,
   sauts, couverture et débordement.
5. project render : prévisualiser le résultat avec OpenStitch.
6. Écrire comparison.json (schéma openstitch.satin-compare/1), avec les essais,
   les rejets motivés et les variantes non dominées.

Le choix du type de conversion est adapté : un tatami/running/directional
passe par l'opération native auto_satin ; un auto_satin existant se teste
en changeant ses paramètres de stratégie. Un refus moteur est conservé
dans le rapport au lieu d'être ignoré.

## Exemple mesuré sur les ruines

Sur un objet étroit de l'OSP des ruines (ID 48), avec l'artefact CLI
officiel Linux et 0,4 mm d'espacement :

| Stratégie | Couverture mesurée | Débordement | Points | Sauts |
|---|---:|---:|---:|---:|
| skeleton | 100,00 % | 23,08 % | 120 | 2 |
| parallel_sweep | 99,71 % | 22,55 % | 92 | 2 |
| medial_axis | 81,18 % | 21,59 % | 80 | 2 |

Les trois projets et trois rendus ont été générés, en préservant l'OSP original.
Ce benchmark n'est représentatif que de cette **forme précise**.

## Précautions

Le front de Pareto considère quatre objectifs : couverture maximale,
débordement minimal, sauts et points minimaux. Ce n'est **pas** une décision
artistique ni une validation textile. Le satin qui présente moins de points
peut avoir une mauvaise couverture. Un contrôle des PNG produits et de
la brodabilité sur le tissu réel est indispensable.

La CLI OpenStitch ne doit pas être doublée par un moteur indépendant :
le script n'implémente ni satin, ni rendu, ni géométrie, seulement des
appels aux commandes officielles. Les échecs restent traçables.

Tests rapides sans Qt ni réseau :

~~~bash
python3 -m unittest discover -s tests/scripts -p test_openstitch_satin_compare.py
~~~

## Recette reproductible des satins (SATIN-RECETTE-01)

`scripts/satin_recette.py` étend ce comparateur à un **corpus fixe** de 16 formes
minimales (`tests/fixtures/satin-recette/`, SVG en mm, viewBox 40 × 40 mm) :
rectangle, biseau, pointe, courbes large (r = 22 mm) et serrée (r = 5 mm), coude,
dents fines, trou, concavité, rail bruité, rail partiel, anneau, micro-région,
largeur variable, S et U. Le corpus est généré par le script et vérifié par les
tests : `python3 scripts/satin_recette.py corpus` le réécrit à l'identique.

`run` exécute chaque forme avec les quatre méthodes réelles (`skeleton`,
`parallel_sweep`, `medial_axis`, `guided_satin` avec la ligne centrale du
manifeste ; non applicable à l'anneau et à la micro-région) et mesure, via
`project inspect` et `project check` :

- statut ou refus nommé (`reason_code` du moteur) ;
- points, sauts, couverture et débordement mesurés sur les points ;
- **orientation des fils réellement émis** (bloc `stitches.orientation` de
  `project inspect`, calculé par `stitch_analysis::thread_orientation`) :
  `p95_deg_per_mm`, `max_deg_per_mm`, idem par fil, et nombre de paires
  au-delà de 15°/mm. Le fil i est comparé au fil i + 2 (même sens du
  zigzag), modulo 180° ; un fil fractionné compte pour un seul fil.

~~~bash
python3 scripts/satin_recette.py run --cli build/.../openstitch-cli --out-dir out/recette
python3 scripts/satin_recette.py compare tests/fixtures/satin-recette/baseline/results.json \
    out/recette/results.json   # code 3 si une régression dépasse les tolérances
~~~

La **baseline** versionnée (`baseline/results.json`, `--no-timing`) est épinglée
au moteur de `main` c4d5fe9a (2026-12-08, build `linux-core` apt). Les durées
ne sont jamais comparées. Tolérances : couverture −0,5 %, débordement +0,5 %,
p95 +max(1°/mm ; 10 %), nombre de points ±5 % ; à recalibrer avec
SATIN-ORIENT-01. Contrôle analytique : sur un virage de rayon r, la vitesse
attendue est 1/r rad/mm (5 mm → 11,5°/mm ; mesuré 11,8 en guidé).

Constats de la baseline (mesures, pas des verdicts textiles) : le squelette
dépasse 15°/mm sur `dents` (p95 29,6, 51 paires), `coude` (17,4), `courbe_serree`
(16,3) et `trou` (15,3) ; le balayage parallèle reste sous 5°/mm partout ; la
micro-région donne 35°/mm sur quelques fils seulement (9 fils).

~~~bash
python3 -m unittest discover -s tests/scripts -p test_satin_recette.py
~~~

## Mesures visuelles (SATIN-VISUEL-01)

*État : testé sur points simulés, seuils provisoires, rien n'a été cousu.*

La couverture est une moyenne de surface : elle reste à 99 % quand un bout de colonne manque
ou qu'un coin se hérisse. `stitch_analysis::satin_visual` cherche le **pire endroit** sur les
points réellement émis ; `project inspect --satin-quality --json` le publie par objet
(`stitches.visual`). Par ordre d'importance visuelle :

| Mesure | Ce qu'elle voit | Seuil provisoire |
|---|---|---|
| `gap_mm` | profondeur du plus grand trou, là où un fil peut tenir | 0,2 mm |
| `spill_mm` | plus grande sortie de l'axe du fil hors du contour (compensation de tirage comprise) | 0,3 mm |
| `break_ratio` | part de surface où le fil change de plus de 25° en 0,5 mm (reflet cassé), virage régulier exclu | 1 % |
| `density_peak` | 95e centile / médiane de l'épaisseur de fil lissée sur 1 mm (paquets) | 1,5 |
| `oblique_ratio` | part des bouts de fil à moins de 30° du bord (bord en escalier), bouts de colonne exclus | 15 % |

`run` les ajoute à chaque essai (clé `visual`, colonnes du CSV), `compare` signale leurs
régressions, et `measure` les applique aux satins de vrais projets, sans les modifier :

~~~bash
python3 scripts/satin_recette.py measure mes-projets/*.osp --cli build/.../openstitch-cli \
    --out-dir out/satins
~~~

`measure` sépare les **miettes** (moins de 1 mm²) des colonnes et compte à part les satins qui
ne produisent aucun point (`empty`). La référence `baseline-visuelle/results.json` est épinglée
au moteur satin de `main` f8d38682, mesuré avec les seuils ci-dessus ; l'ancienne
`baseline/` n'a pas ces mesures et reste inchangée.

**Constats à la création des mesures** (seuils d'alors : débord 0,2 mm, obliquité 45° et 10 %) :

- 25 des 93 essais du corpus couverts à 99 % ou plus ont au moins un défaut visuel.
- La PR #543 améliore le corpus : essais sans défaut 13 → 15 sur 22 en squelette, 11 → 15 en
  axe médian. Mais `courbe_serree` en squelette recule (trou 0,55 → 0,85 mm) et `coude` garde
  un trou de 0,46 mm.
- Elle n'améliore pas 25 projets réels de 50 mm (451 satins en squelette) : colonnes sans défaut
  141 → 137 sur 195, et trois petits satins (0,17 à 0,8 mm²) ne produisent plus aucun point.
- Sur ces mêmes colonnes, le balayage parallèle donne 169 sans défaut sur 191 mesurées, l'axe
  médian 144 sur 195. Le balayage reste mauvais sur les anneaux et les S (`oblique_ratio`).
- 57 % de ces 451 satins font moins de 1 mm² : trop petits pour former une colonne.

**Reprise des projets existants** (`improve_satins`, 14 444 satins visibles de 265 projets réels,
4 985 formes uniques de 1 mm² ou plus au départ, même moteur et même mesure avant et après) :

| Sans défaut | Avant `improve_satins` | Après |
|---|---|---|
| formes uniques de plus de 10 mm² | 1 670 sur 2 670 (63 %) | 2 464 sur 2 641 (93 %) |
| formes uniques de 1 à 10 mm² | 1 946 sur 2 315 (84 %) | 2 244 sur 2 293 (98 %) |
| tous les satins de 1 mm² ou plus | 11 765 sur 14 062 (84 %) | 13 692 sur 14 062 (97,4 %) |
| projets sans aucun défaut | 91 sur 265 | 176 sur 265 |

Aucun satin sans défaut au départ n'en a un ensuite. Six satins déjà fautifs ont une gravité un peu
plus haute dans le projet que cousus seuls ; à l'œil, un seul est moins bon (un coin nu de lettre).

**Tourner avec la forme plutôt qu'un sens unique.** Une première version du choix donnait 13 857
satins sans défaut, mais en passant 1 587 satins en balayage parallèle : `break_ratio` compte les
changements de sens et un sens unique n'en a jamais, donc il gagnait d'office, y compris sur une
lettre T remplie de hachures. L'utilisateur l'a vu tout de suite. Le balayage a maintenant un coût
fixe, et des barreaux perpendiculaires à l'axe lissé de la forme (`auto_satin::axis_bars`) sont
essayés en plus des bords appariés : 375 satins passent en parallèle, surtout des formes trouées ou
à plusieurs branches. Tourner ne justifie pas un trou qu'une autre méthode couvre (0,25 mm de
marge). À retenir : ces mesures repèrent des défauts, elles ne disent pas qu'un satin est beau.

Les fils qui tournent se serrent au creux des virages. Les retraits étagés (`MultiLevelInset`, voir
`moteur-de-points.md`) y laissent un trou d'aiguille tous les 0,25 mm : sur un projet de 129 satins,
106 → 117 sans défaut.

**Sens de couture.** Quand le fil arrivait par l'autre bout, l'auto-satin recalculait la colonne à
l'envers : les diagonales basculaient et le satin cousu n'était plus celui qui avait été mesuré. 402
des 617 satins encore fautifs étaient sans défaut cousus seuls ; il en reste 6. Les mêmes fils sont
maintenant cousus dans l'ordre inverse, comme pour le satin manuel. Un projet déjà enregistré change
donc un peu à la régénération : sans `improve_satins`, 274 satins deviennent sans défaut et 130 en
gagnent un, dans 13 projets en recul de 1 à 6 satins, tous rattrapés par `improve_satins`.

Le contour n'est jamais retouché sur une forme verrouillée ou partagée. Un escalier de pixels est
lissé (écart d'environ un pixel) si le satin y gagne ; les branches latérales ne sont séparées de
leur tronc, par une coupe de 20 µm, que si le satin devient sans défaut ou si sa gravité est divisée
par deux. Les autres formes ne changent pas.

Restent 368 satins avec un défaut, dont 96 au-delà du double d'un seuil : des fils encore serrés au
creux de virages très fermés, et des formes que la
découpe aux jonctions ne suffit pas à nettoyer (le fil change de sens, quelques poches nues). 33 sont
guidés à la main, que l'opération ne touche pas. Deux filets d'environ 0,3 mm de large, trop fins
pour un satin, ne produisent aucun point.

**Quand le satin ne convient pas.** `improve_satins` nomme dans `unsuited` les formes sans aucun
point, et les satins non guidés qui restent au-delà du double d'un seuil, jugés sur leurs points
dans le projet amélioré. `convert_unsuited=true` passe en point droit un filet que son contour
couvre, en tatami les autres, si le tatami ne laisse pas de trou plus grand que le satin ; un contour
par-dessus est ajouté s'il faut fermer les creux entre bouts de rangées. Comptés à part, 94 satins de
1 mm² ou plus sont convertis (92 en tatami, 2 en point droit) ; aucun n'était propre. Il reste
13 968 satins, dont les mêmes 13 692 sans défaut : la conversion n'ajoute aucun satin propre. Un tatami dans un trait d'un demi-millimètre fait
beaucoup de points courts : à regarder avant de broder.

Sur les 276 satins encore fautifs, 33 sont guidés à la main et 243 non. Une seule forme non guidée dépasse le double, un globe quadrillé présent dans cinq
projets : ses traits se croisent, le fil y change forcément de sens. Avec conversion, 191 projets sur
265 n'ont plus que des satins propres ou convertis.

Contrôle indépendant de `gap_mm` (dessin des fils et des contours, courbes comprises, puis carte de
distance) sur les 135 contours lissés : 0,031 mm d'écart au plus. Essai abandonné : balayer tous les
5° les formes encore fautives (+8 satins propres, 1 dégradé, 40 % de calcul en plus).

Essai abandonné : recoudre les
poches nues par de petites colonnes ajoutées (+24 satins propres sur 5 212, mais 43 dégradés et des
formes simples morcelées).

Deux faux défauts de la mesure ont été corrigés en regardant les planches : un anneau serré qui
tourne régulièrement n'est pas cassé, et une colonne d'un seul fil couvre le tissu.

**Limites.** Le fil est un trait de 0,4 mm, sans tirage ni gonflement. Un satin de moins de deux
fils n'est pas mesuré. Un bord irrégulier voulu (`jagged`) ne compte pas dans `gap_mm`. Les seuils
n'ont pas été calés sur un jugement humain ni sur un essai brodé.
