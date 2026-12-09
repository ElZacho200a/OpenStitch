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
