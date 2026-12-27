# Colonne satin

> **Archive technique partielle (2026-10).** L'auto-satin décrit dans ce chapitre
> (deux rails, barreaux, appariement, `satin_planning`, `satin_coverage`, SGSD) a été
> **supprimé** et remplacé par l'auto-satin par squelette et traversées orientées,
> documenté dans [satin-squelette.md](satin-squelette.md). Restent valables ici : le
> satin **manuel** à deux rails (`SatinParams`, `fill_satin_columns`), les guides de
> barreaux, les sous-couches, compensations, points courts, découpes, verrous et le
> routage. Les sections sur la construction automatique de colonnes, le squelette
> multi-sections, `satin_planning` et la couverture géométrique décrivent du code
> qui n'existe plus ; ne pas s'y fier pour modifier le moteur actuel.

Public : utilisateur avancé, développeur.

> État : Présent dans le code : oui · Tests unitaires : oui · Tests visuels :
> partiels · Import/export DST : oui · Test sur machine réelle : **non** ·
> **Statut recommandé : expérimental** — génération satin simple à deux rails.
> Plusieurs propriétés d'un générateur satin correct manquent (voir
> *Limitations* ci-dessous). Vérifiez impérativement le résultat avant tout
> passage sur machine.

## Définition

Une colonne satin est un zigzag serré entre **deux rails** (bords gauche et
droit) qui remplit une bande. Elle donne un effet lisse et brillant, adapté aux
lettrages et aux bordures étroites.

## Modèle

`SatinParams` porte `rail_a` et `rail_b` (deux `geometry::Path`), la densité
(`density`), la compensation de tirage (`pull_compensation`), et l'activation
d'une sous-couche centrale (`center_underlay`).

## Génération

`fill_satin(rail_a, rail_b, config)` :

1. calcule une **correspondance locale monotone** entre les deux rails
   (`ladder_correspondence`, voir *Correction de l'appariement* ci-dessous) —
   les rails peuvent avoir des longueurs, courbures et échantillonnages
   différents ;
2. ré-échantillonne cette correspondance par pas fixe le long de sa **ligne
   médiane** (≈ perpendiculaire aux fils), et produit un **zigzag alterné**
   d'un bord à l'autre (L0, R0, L1, R1, …) ;
3. la **densité** fixe ce pas d'avancement, mesuré sur la ligne médiane (donc
   proche de la perpendiculaire aux fils, y compris en section inclinée ou
   courbe) ;
4. la **compensation de tirage** écarte les deux rails le long de leur
   médiatrice, pour compenser le resserrement du fil ;
5. la **sous-couche centrale** (optionnelle) est un point droit grossier sur
   l'axe, cousu avant le zigzag, dérivée de la même correspondance.

Le résultat (`SatinResult`) fournit les points de sous-couche, du satin, et la
**largeur maximale** rencontrée (pour l'avertissement).

## Paramètres

Valeurs par défaut lues dans `SatinParams`.

| Paramètre | Unité | Défaut | Effet |
|---|---|---|---|
| `density` | mm | 0,4 | pas d'avancement le long de la colonne (plus petit = plus dense) |
| `pull_compensation` | mm | 0 | élargit la colonne (compense la traction du fil) |
| `center_underlay` | bool | vrai | ajoute une sous-couche centrale (point droit sur l'axe) |
| `max_width` | mm | 9 | seuil d'avertissement de largeur excessive |

> Validation physique : non effectuée. La densité satin devrait idéalement se
> mesurer perpendiculairement au fil (voir l'avertissement ci-dessus).

## Correction de l'appariement rail gauche / rail droit (audit rails, 2026-08-01)

*État : Présent · Testé numériquement (fixtures géométriques dédiées) · non
validé simulateur/physique.*

**Défaut trouvé.** L'ancien appariement (`fill_satin` sans barreaux, et
l'interpolation à l'intérieur d'un intervalle entre deux barreaux dans
`fill_satin_columns`) associait les deux rails par la **même fraction
d'abscisse curviligne** appliquée indépendamment à chacun (ou, avec barreaux,
la même fraction `u` sur tout l'intervalle). Dès que les deux rails divergent
en longueur ou en courbure — virage, coude, largeur variable — cette
hypothèse de proportionnalité est fausse : les fils cessent d'être localement
perpendiculaires au ruban. Symptôme observé : orientation des points en
retard sur la direction locale des rails, éventails, quasi-croisements et
densité visuelle irrégulière dans un ruban courbe ou anguleux.

**Correction.** Remplacé par une correspondance locale **"ladder"**
(triangulation de bande par la diagonale la plus courte entre deux chaînes —
technique classique de géométrie algorithmique, indépendante de tout logiciel
de broderie) :

1. chaque rail est sous-échantillonné entre deux ancres exactes (barreaux, ou
   les deux extrémités de colonne si aucun barreau) à une résolution bornée
   (`maxStep`, fonction de la densité) — donne assez de détail même si les
   sommets d'origine sont épars (rail dessiné à la main, contour simplifié) ;
2. à chaque pas, la correspondance avance sur le rail dont le **prochain
   sommet forme la diagonale la plus courte** avec le point courant de
   l'autre rail (`ladder_correspondence`) — un garde-fou rejette une avance
   qui croiserait la diagonale précédente et force l'autre côté ;
3. cette correspondance dense est ré-échantillonnée par pas fixe le long de
   sa **ligne médiane** (`resample_by_medial_spacing`) : l'interpolation de
   (sa, sb) se fait dans le pas LOCAL du ladder qui encadre chaque cible,
   jamais sur tout l'intervalle — l'erreur reste bornée par la résolution du
   ladder, pas par la longueur de l'intervalle.

**Invariants garantis** (vérifiés par fixtures, voir ci-dessous) :

- **Monotonie** : les indices/abscisses avancent sur chaque rail dans le même
  sens que le parcours, jamais en arrière.
- **Absence de croisement** : deux fils consécutifs (et, mesuré sur les
  fixtures, deux fils quelconques) ne se croisent jamais.
- **Stabilité à l'échantillonnage** : la correspondance ne dépend pas du
  nombre de sommets d'origine de chaque rail (rails de résolutions très
  différentes acceptés).
- **Déterminisme** : aucune donnée non déterministe, résultat identique à
  entrée identique.
- **Complexité** : O(nA + nB) par intervalle entre deux barreaux (linéaire) —
  la ladder ne revisite jamais un sommet, comme la triangulation de bande
  classique dont elle s'inspire.

**Limite assumée** : à un coude **C0 franc** (angle vif sans congé), la
notion de « normale locale » est elle-même discontinue ; un seul fil au
sommet du coude absorbe nécessairement une déviation angulaire importante.
Aucun appariement ne peut faire autrement sans mitre/congé explicite (relève
de `ShortStitchMode`, hors périmètre de l'appariement de base). Ce que la
correction garantit dans ce cas : la déviation reste localisée à ce fil
unique (pas d'éventail étendu sur plusieurs fils) et aucun croisement
n'apparaît.

**Fixtures et métriques** (`tests/unit/stitch/test_satin_pairing_metrics.cpp`,
13 tests, indépendants des tests de non-régression `test_satin.cpp`) : ruban
droit (cas trivial), ruban en S, coude à 90° franc, largeur variable, cas
combiné courbe+coude+largeur (inspiré d'un ruban capturé par l'utilisateur),
plus la même correspondance via `fill_satin_columns` (barreaux), et 7 fixtures
adverses (revue corrective ci-dessous). Chaque test mesure croisements
(adjacents et toute paire), monotonie sur les deux rails, angle fil/normale
locale (moyenne + pire cas), continuité angulaire entre fils consécutifs,
régularité de la densité médiane, longueurs min/max, et déterminisme. Une
réplique isolée de l'ancien algorithme (jamais utilisée en production) sert
de référence comparative dans les mêmes tests. Résultats mesurés : ruban en
S, angle max fil/normale 2,7° (nouveau) contre 58,4° (ancien), angle moyen
1,2° contre 33,5° ; coude à 90°, 0 croisement (nouveau) contre 3 (ancien) ;
cas combiné, angle max 4,9° contre 44,3°, 0 croisement dans les deux cas sur
cette fixture précise mais éventail moyen réduit d'un facteur 12 (2,0° contre
24,0°).

### Revue corrective (audit adverse, 2026-08-01)

*État : Présent · Testé numériquement (fixtures adverses dédiées) · non
validé simulateur/physique.*

Audit ciblé de `ladder_correspondence` avec des fixtures délibérément
défavorables (rails tête-bêche, échantillonnage très asymétrique avec
doublons/segments nuls, longueurs très différentes + largeur quasi nulle,
épingle à cheveux ~170°, barreaux désordonnés/dupliqués). Deux défauts réels
trouvés et corrigés, un comportement clarifié :

- **Rails fournis tête-bêche** (bout 0 de A proche du bout N de B) : le
  commentaire de `fill_satin` exigeait déjà des rails « orientés dans le même
  sens », mais rien ne le vérifiait — un appel avec des rails inversés
  produisait un nœud papillon (chaque fil tend vers la diagonale opposée,
  croisements en O(n²)) au lieu d'un ruban. Aucun chemin de production
  actuel ne peut produire ce cas (`rails_from_contour` et
  `auto_satin::build_satin_columns` garantissent déjà le même sens), mais
  c'est une précondition silencieuse d'une fonction de bibliothèque publique
  — risquée pour un futur appelant (import, script, saisie manuelle). Corrigé
  par une détection bon marché (`opposite_orientation` : compare la somme des
  distances bout-à-bout dans les deux sens possibles) et une ré-orientation
  interne automatique, dans `fill_satin` et `fill_satin_columns`.
- **Barreaux non triés** : `fill_satin_columns` ne gardait un barreau que si
  sa projection avançait sur les deux rails par rapport au **dernier barreau
  GARDÉ dans l'ORDRE DU VECTEUR D'ENTRÉE** — un barreau placé en tête du
  vecteur mais loin le long de la colonne verrouillait cette référence et
  faisait rejeter silencieusement tous les barreaux suivants, repliant sur
  `fill_satin` sans barreaux (alors que la doc promet des barreaux toujours
  traversés exactement). Un barreau est une station transversale, pas un
  élément de séquence : il n'y a aucune raison que son ordre dans le vecteur
  soit signifiant. Corrigé par un tri par position projetée avant le filtre
  anti-croisement — le résultat ne dépend plus de l'ordre d'entrée des
  barreaux (vérifié : résultat bit-à-bit identique entre un vecteur trié et
  le même mélangé).
- **Barreaux dupliqués/quasi-dupliqués** : deux barreaux dont la projection
  n'avance que d'une quantité minuscule (mais non nulle) sur les deux rails
  créaient un intervalle dégénéré. Comme le garde-fou anti-croisement de
  `ladder_correspondence` n'agit qu'À L'INTÉRIEUR d'un intervalle (jamais
  entre deux intervalles voisins), les deux fils-ancres qui encadraient cet
  intervalle dégénéré n'étaient jamais comparés l'un à l'autre — s'il tombait
  près d'un virage serré, ils pouvaient se croiser (reproduit et corrigé,
  fixture "barreau dupliqué/quasi-dupliqué"). Corrigé en fusionnant (après
  tri) tout barreau dont la projection avance de moins de la moitié du pas de
  densité (`anchorMinGap = density / 2`) par rapport au dernier barreau
  gardé — élimine la cause (l'intervalle dégénéré) plutôt que de tenter de
  détecter le croisement a posteriori.
- **Échantillonnage très asymétrique / segments nuls / longueurs très
  différentes / largeur quasi nulle / épingle à cheveux serrée (~170°)** :
  déjà robustes sans modification — aucun croisement, monotonie et
  déterminisme préservés, aucune coordonnée dégénérée (vérifié par bornes
  larges plutôt que `isfinite` sur les micromètres entiers, qui ne peuvent
  pas représenter NaN).

**Complexité vérifiée** : le tri des barreaux ajouté est O(m log m) avec `m`
= nombre de barreaux (petit, jamais lié à la résolution des rails) — ne
change pas la complexité globale. Mesure empirique (release, ruban sinusoïdal
8 périodes, densité fixe) : temps de `fill_satin` stable (~6 ms) et nombre de
fils constant pour un nombre de sommets d'entrée par rail variant de 500 à
8000 — confirme l'absence de comportement quadratique cachée dans le nombre
de sommets d'origine.

**Fixtures ajoutées** (mêmes métriques que ci-dessus) : rails tête-bêche,
longueurs très différentes + largeur quasi nulle, épingle à cheveux (mesure
`crossings_total`, pas seulement `crossings_adjacent`, pour couvrir un
croisement non adjacent), barreaux désordonnés (comparaison bit-à-bit avec la
version triée), barreau dupliqué/quasi-dupliqué. S'ajoutent à la fixture
d'échantillonnage asymétrique avec doublons/segments nuls déjà présente.

## Colonne trop large

À la création, si la largeur dépasse le seuil recommandé, l'interface **prévient**
et propose de préférer un remplissage tatami — la limite physique n'est jamais
masquée.

## Rails automatiques

`rails_from_contour(contour)` découpe un contour fermé en deux rails, coupé aux
**deux sommets les plus éloignés** (les « bouts » de la colonne).

**Débordement — désactivé par défaut.** Cette heuristique ne connaît pas l'axe
de la forme : sur un contour **concave ou branchu**, les deux rails traversent
l'intérieur et les barreaux (rungs) enjambent les creux, ce qui fait **sortir
les points de la région**. Mesuré sur un projet réel, jusqu'à **57 % des
barreaux d'une colonne hors de sa région**. En conséquence :

- l'auto-numérisation **n'utilise plus** le satin naïf par défaut. Elle essaie
  d'abord `auto_satin::build_satin_columns` (`use_auto_satin`, défaut `true`) ;
  une forme refusée retombe sur le **tatami**. L'option
  `AutoOptions::use_naive_satin` (défaut `false`) ne subsiste que comme repli
  explicite pour essais/tests ;
- l'action **Broderie ▸ Convertir les satins auto en tatami** répare un projet
  qui contient déjà des satins débordants ;
- le satin reste créable **manuellement** (menu Broderie, ou clic droit ▸ *Type
  de points ▸ Colonne satin*) — à vérifier visuellement, c'est la même
  heuristique de rails.

Limitation : `rails_from_contour` reste une heuristique (utilisée seulement pour
la création **manuelle** de satin). La bonne méthode est le moteur géométrique
ci-dessous.

## Colonnes automatiques par squelette (`build_satin_columns`)

*État : Présent · Testé numériquement · Validé visuellement (SVG) · non validé
simulateur/physique.*

`auto_satin::build_satin_columns(region, params)` construit une ou plusieurs
**colonnes éditables** (`SatinColumnGeometry` : deux rails + **barreaux**) depuis
une région, via le pipeline : rasterisation → transformée de distance → squelette
(Zhang-Suen) → graphe élagué → satinabilité → **sections transversales** →
rails → barreaux → validation.

Pour chaque branche du squelette : l'axe est lissé (Chaikin) et ré-échantillonné
par longueur d'arc ; à chaque station on calcule la tangente puis la **normale**,
on l'intersecte avec le contour et on retient l'**intervalle intérieur encadrant
l'axe** (jamais la bounding box, jamais une association par index). Les deux
extrémités donnent les rails ; la stabilité gauche/droite vient du signe de la
normale (le rail A est toujours à gauche du sens de parcours). Les barreaux sont
posés aux extrémités, aux virages, aux changements de largeur et à intervalle
maximal. Un nettoyage anti-croisement retire les stations qui replieraient la
colonne.

### Extension des bouts ouverts jusqu'au bord réel

*État : Présent · Testé numériquement · Validé visuellement (SVG).* Activé par
défaut (`SatinColumnsParameters::extend_open_ends`), rétrocompatible.

**Défaut trouvé par revue** (mission « auto-satin béton », audit du squelette
existant confronté à la littérature — voir *Sources* ci-dessous) : un bout
**ouvert** du squelette (sans jonction) s'arrête, par construction de
l'amincissement (Zhang-Suen érode la forme progressivement depuis le bord),
sensiblement **avant** le bord réel de la région. Démontré visuellement sur
`capsule` (rectangle de 40 mm + deux demi-cercles de rayon 2,5 mm, longueur
bout-à-bout réelle 45 mm) : avant correction, la colonne s'arrêtait à ~38,8 mm
— les deux embouts arrondis (≈ 11 % de la longueur totale) restaient **entièrement
hors couture**, un rectangle purement rendu vide au bout de chaque colonne. Le
même retrait (proportionnel à la demi-largeur locale) affecte aussi un bout
**carré** : sur `rectangle` (bouts plats, 40 mm), le retrait mesuré est de
~2,55 mm par bout — un défaut générique de l'amincissement, pas spécifique aux
formes arrondies.

**Correction** (`extend_tip` dans `satin_column.cpp`) : pour chaque bout
**sans jonction** (un bout de jonction reste inchangé — il doit rester
exactement au nœud du squelette pour la reconciliation multi-sections), on
marche depuis la dernière station le long de la tangente sortante par pas de
`station_spacing`, en ré-évaluant une section transversale réelle (intersection
avec le contour, pas une approximation) à chaque pas tant qu'elle continue de
**rétrécir** (tolérance 5 % contre une marche qui déborderait dans une autre
partie de la forme). La fermeture finale est localisée par **bissection** sur
un test point-dans-région pur (robuste même quand la section transversale
devient numériquement dégénérée tout près du bord), avec une marge de sûreté de
quelques µm avant l'arrondi final en micromètres entiers — sans cette marge, la
bissection converge si près du bord analytique que l'arrondi peut faire
retomber le point de l'autre côté du polygone discrétisé (trouvé par un test
en échec, corrigé avant commit). Le point de fermeture reçoit une **largeur
plancher non nulle** (`tip_min_width`, 0,05 mm par défaut) plutôt qu'un barreau
littéralement nul, pour rester exploitable tel quel par `fill_satin_columns`.
Marche et bissection sont toutes deux **bornées** (200 pas / 24 bissections) :
jamais de boucle infinie, même sur une géométrie pathologique. Les rails
**se terminent désormais sur le contour réel** → plus de débordement structurel
ET plus de zone non couverte.

Vérifié : la longueur bout-à-bout d'une colonne `capsule` passe de ~38,8 mm à
45,0 mm (±1 mm) — la valeur géométrique exacte ; un bout carré (`rectangle`)
est également corrigé (40,0 mm au lieu de ~34,9 mm) ; les bouts de jonction
d'un réseau Y restent géométriquement identiques désactivé/activé (seuls les
bouts ouverts s'allongent) ; aucun barreau dégénéré après extension ; extension
déterministe ; le bascule `extend_open_ends=false` restaure l'ancien
comportement (SVG avant/après dans `tests/golden/auto-satin/columns-*.svg`).

**Sources.** Ce mécanisme reprend, en le réimplémentant intégralement à partir
des principes documentés (aucun code tiers consulté ni copié — projet
Apache-2.0, jamais de dépendance à du code GPL) : le brevet Pulse Microsystems
US6804573B2 *« Automatically generating embroidery designs from a scanned
image »* ([Google Patents](https://patents.google.com/patent/US6804573)), qui
décrit l'extension du nœud terminal du squelette « dans la direction de la
branche squelettique entrante », proportionnellement à l'épaisseur locale, pour
que le tracé final couvre l'embout entier d'un objet fin. Le même brevet motive
deux pistes non retenues dans ce lot (portée limitée à la couverture des bouts) :
la classification fin/épais par statistiques de transformée de distance
(max/moyenne/écart-type le long du squelette, plus riche que nos seuils actuels
largeur min/max) et l'ancrage des jonctions sur les concavités réelles du
contour plutôt que sur la seule topologie du squelette. Voir aussi Bai, Latecki
& Liu, *« Skeleton Pruning by Contour Partitioning with Discrete Curve
Evolution »*, IEEE TPAMI 2007
([PDF](https://cis.temple.edu/~latecki/Papers/skeletonPAMI06.pdf)) pour un
élagage de squelette plus fidèle à la forme que notre seuil longueur/rayon
actuel (`graph_cleanup.cpp`) — piste de travail future, non implémentée ici.

### Ancrage des jonctions sur les sommets reflex du contour

*État : Présent · Testé numériquement · Validé visuellement (SVG).* Activé par
défaut (`SatinColumnsParameters::anchor_junction_ends`), rétrocompatible.

**Défaut trouvé par revue** (suite de la mission « auto-satin béton », piste
« ancrage des jonctions » du même brevet). Mesuré précisément sur `y` : la
largeur d'une branche reste stable (~5,0 mm) loin de sa jonction, mais **dérive
nettement** sur les toutes dernières stations avant le nœud du squelette —
jusqu'à ~9,2 mm sur la dernière station de la branche principale, une
croissance quasi linéaire station après station. Cause : la section
transversale d'une branche est calculée depuis sa **seule tangente locale** ;
près d'une confluence, plusieurs branches se recouvrent physiquement, et le
rayon perpendiculaire balaie alors ce **bourrelet de la confluence** — pas la
ceinture réelle de cette branche seule. Conséquence démontrée : les 3 sections
d'un Y ne se rejoignaient PAS au même point — jusqu'à **~5 mm d'écart** entre
deux rails censés coïncider exactement à la confluence, laissant un vide ou un
repli selon les branches.

**Correction** (`trim_and_anchor_junction_end` dans `satin_column.cpp`) en
deux temps, pour chaque bout de JONCTION (jamais un bout ouvert — traité par
l'extension des bouts ouverts, § précédente) :

1. **Amputation** de la queue instable : les stations terminales sont retirées
   tant que leur largeur dépasse de plus de 10 % celle de leur voisine plus
   intérieure — signature précise de la dérive mesurée (croissance nette et
   soudaine, à distinguer d'une variation progressive légitime ailleurs dans
   la colonne, jamais touchée par cette règle).
2. **Ancrage** indépendant de chaque rail sur le **sommet reflex** (concave) du
   contour le plus proche, dans un rayon borné
   (`junction_anchor_radius`, 6 mm par défaut) : les sommets reflex sont
   exactement les « encoches » où le contour réel bascule d'une branche à sa
   voisine. Les deux rails d'une même branche touchent généralement **deux
   encoches distinctes** — jamais ancrés au même point. Si les deux rails
   convoitent le même sommet (cas réel trouvé sur un « T » où une moitié de
   barre n'a qu'un seul côté avec une vraie encoche voisine), seul le plus
   proche le garde ; l'autre cherche son propre sommet **distinct** ou renonce
   — sans cette règle d'exclusion, les deux rails convergeaient par erreur
   vers l'unique encoche, créant un barreau de largeur nulle. Sans ancre à
   portée, un rail conserve sa position amputée (repli sans erreur — toutes
   les jonctions ne sont pas des étoiles symétriques à *n* encoches pour *n*
   branches).

Vérifié : sur un Y symétrique (3 branches), les 6 extrémités de rail touchant
la jonction se regroupent en **exactement 3 sommets, chacun partagé par
exactement 2 rails** de sections différentes (`length_um` < 5 µm entre les
deux) ; sur un T (topologie asymétrique, 2 encoches réelles pour 3 branches),
**aucune collision** (jamais 3 rails ou plus au même sommet) et aucun barreau
dégénéré ; aucune dérive de largeur résiduelle (> 1,2× la médiane) sur aucune
section ; déterminisme ; le bascule `anchor_junction_ends=false` restaure
l'ancienne dérive (régression volontairement reproduite pour prouver que le
bascule agit réellement).

### Amas de pixels de jonction et ancrage indépendant par branche (audit jonctions branchées/concaves, 2026-08-03)

*État : Présent · Testé numériquement.* Correctif de revue,
`skeleton_graph.cpp` + `satin_column.cpp`.

**Défaut trouvé par revue** (capture d'une forme branchée/concave réelle,
suite de la mission « ancrage des jonctions » ci-dessus). Deux causes
distinctes, une même conséquence visible : les rails venant de deux branches
angulairement voisines d'une même confluence ne se raccordent pas exactement
— derniers barreaux en éventail, rails terminaux qui ne partagent pas le même
point, zone triangulaire mal couverte près du centre.

1. **`build_skeleton_graph` ne consolidait pas les amas de pixels de
   jonction.** Sur une confluence à 3+ branches — surtout asymétrique —,
   l'amincissement Zhang-Suen laisse souvent un petit amas de PLUSIEURS
   pixels adjacents ayant chacun un nombre de croisement ≥ 3, plutôt qu'un
   unique pixel net. L'ancien code créait un `SkeletonNode` **par pixel** de
   cet amas, reliés entre eux par des micro-arêtes internes (`length_um` de
   quelques dizaines de µm) que `graph_cleanup.cpp` ne pouvait pas élaguer
   (son seuil ne s'applique qu'aux arêtes **terminales**, degré 1 — une
   micro-arête entre deux pixels de jonction a ses deux extrémités de degré
   ≥ 3). Chaque branche incidente se retrouvait donc ancrée sur un nœud
   légèrement différent selon le pixel de l'amas par lequel son tracé y
   entrait.
2. **`trim_and_anchor_junction_end` ancrait chaque rail indépendamment**, y
   compris après la consolidation ci-dessus : chaque rail de chaque branche
   cherchait pour son propre compte le sommet reflex le plus proche
   (`reflex_vertices`, liste globale du contour), sans aucune coordination
   avec les rails des branches VOISINES de la même confluence. Deux branches
   angulairement adjacentes pouvaient donc élire des sommets différents pour
   ce qui est géométriquement la MÊME encoche.

**Correction**, deux volets :

1. `build_skeleton_graph` regroupe désormais les pixels de jonction
   8-connexes (union-find) en un seul amas logique avant de créer les
   `SkeletonNode` : position stable = le pixel de plus grand rayon dans le
   `DistanceField` au sein de l'amas (départagé par (y, x) croissants pour le
   déterminisme — toujours un pixel réel, jamais un barycentre flottant),
   toutes les branches incidentes pointent vers ce même identifiant, et toute
   micro-arête interne à l'amas (`from == to` après consolidation) est
   rejetée sans condition.
2. L'ancrage sur sommet reflex est sorti de `build_column` (qui ne fait plus
   que l'AMPUTATION de la queue instable, `trim_unstable_junction_tail`) et
   devient une résolution **globale par jonction**
   (`resolve_junction_anchors`, `satin_column.cpp`), appelée une fois toutes
   les colonnes construites : les branches incidentes à une jonction sont
   triées par angle autour de son centre, et chaque ESPACE ANGULAIRE entre
   deux branches adjacentes reçoit au plus une ancre (le sommet reflex le
   plus proche du centre dans ce secteur), appliquée **identiquement** aux
   deux rails qui se font face — le rail gauche (A) de la branche « avant »
   dans l'ordre angulaire et le rail droit (B) de la branche « après ».
   Une branche sans encoche à portée dans son secteur garde sa position brute
   (repli, comme avant — toutes les confluences n'ont pas autant d'encoches
   que de branches, cf. le T ci-dessus). Défaut annexe trouvé en cours
   d'audit : la section transversale brute d'une branche rétrécit
   naturellement vers zéro du côté qui longe une encoche (géométrie réelle,
   pas une erreur) ; quand seul le côté OPPOSÉ de cette branche reçoit une
   ancre partagée, le côté non ancré restait à cette position quasi nulle —
   barreau terminal dégénéré. Corrigé par un plancher de largeur
   (`tip_min_width`, même paramètre que la fermeture de `extend_tip`) qui ne
   déplace QUE le côté non ancré, jamais le côté ancré (qui doit rester
   exactement coïncident avec la branche voisine).

Une validation finale par jonction (`validate_junctions`, appelée après la
résolution des ancres) refuse proprement la génération de TOUTE la région
plutôt que de renvoyer un raccord incohérent : arêtes incidentes manquantes
(une branche non construite sur une confluence sinon partiellement ancrée),
rails terminaux qui ne coïncident pas et s'éloignent trop du centre (éventail
non résolu), croisement entre barreaux terminaux de branches voisines, ou
secteur angulaire anormalement large sans aucune ancre commune (trou
triangulaire). `extend_tip` reste structurellement impossible côté jonction
(un bout de jonction n'emprunte jamais ce chemin, inchangé par cet audit).

Vérifié : suite `test_auto_satin` complète inchangée (`y`, `t`, `cross`, `h`
toujours sans collision ni barreau dégénéré) ; nouvelle fixture `trident`
(grande branche verticale épaisse, branche interne pointue — triangle effilé,
pas une bande à largeur constante — et branche latérale étroite, confluence
délibérément non étoilée) : raccord cohérent, aucune collision à 3+ rails,
aucun barreau dégénéré, aucun croisement entre les trois barreaux terminaux,
tous les barreaux dans la région ; déterminisme.

### Remplacement de l'ancrage par des bridges verrouillés, sans mutation de rail (2026-08-03, suite)

*État : Présent · Testé numériquement.* Remplacement architectural,
`satin_column.cpp` + `satin_column.hpp` + `debug_export.cpp`.

**Défaut trouvé en usage réel sur `trident`** (confluence à 3 branches très
inégales — 6 mm / 1,2 mm / pointe effilée) : `resolve_junction_anchors`
(§ ci-dessus) reste correct sur les confluences symétriques ou peu contrastées
(`y`, `t`, `cross`, `h`), mais sur `trident`, l'ancre trouvée pour un espace
angulaire pouvait se situer à plusieurs millimètres de la dernière station
réellement stable de la branche. `set_terminal_point` déplaçait alors le
dernier nœud du rail **en ligne droite** jusqu'à cette ancre — une corde
artificielle traversant l'intérieur de la confluence au lieu de suivre le bord
réel de la forme, visible comme une grande diagonale dans le SVG de
diagnostic. Le même mécanisme (`tip_min_width` plancher, repli symétrique)
souffrait du même défaut de principe : déplacer un point plutôt que construire
la géométrie.

**Correction : suppression complète de la mutation.** `resolve_junction_anchors`,
`best_anchor_in_sector`, `boundary_anchor_on_sector_bisector`,
`set_terminal_point` et `reflex_vertices` sont retirés. Un bout de jonction
n'est plus jamais déplacé après coup : la dernière station stable que
`trim_unstable_junction_tail` (inchangée dans son principe) laisse en place
devient directement le **`JunctionBridge`** verrouillé de la colonne —
`rail_a_point`/`rail_b_point` (déjà des points réels du contour, `cross_section`
les calcule par intersection avec le bord), `axis_point`, `tangent`,
`width_um`. Deux branches angulairement adjacentes ne sont plus forcées à
coïncider : le petit vide géométrique qui peut subsister entre leurs bridges
respectifs (`JunctionCore`, exposé dans `SatinColumnsResult::junction_cores`,
jamais dissimulé) est calculé séparément et n'entraîne PAS de refus — seul un
défaut structurel réel (bridge égaré, croisement) refuse encore la génération
(`validate_junction_bridges`).

Deux effets de bord de la suppression de l'ancrage, trouvés en generalisant
sur `trident` puis sur un réseau en T issu d'une image segmentée réelle :

1. **Le critère de stabilité de `trim_unstable_junction_tail` devait devenir
   plus robuste.** L'ancien plafond de distance (lié à `junction_anchor_radius`,
   qui ne bornait à l'origine que le rayon de recherche d'une ancre — notion
   disparue) arrêtait parfois l'amputation alors que la largeur était encore en
   pleine dérive (bourrelet de `trident` dépassant 6 mm d'abscisse curviligne) ;
   supprimé, plus aucun plafond de distance. Le critère de largeur lui-même
   (décroissance stricte station à station) échouait sur un PALIER de largeur
   (deux stations quasi égales mais toutes deux énormes) — remplacé par une
   comparaison à `representative_station_width` : la médiane du **tiers
   médian** des stations de la branche (ni le premier tiers, qui peut être
   contaminé par un bout OUVERT qui rétrécit légitimement vers une pointe —
   `trident`, branche interne effilée — ni le dernier, potentiellement gonflé
   par le bourrelet de jonction).
2. **Un bridge peut légitimement croiser celui d'une branche voisine sans
   dérive de largeur mesurable**, si l'angle entre les deux branches est
   proche de 90° et que l'une d'elles est nettement plus large que l'autre (la
   coupe transversale, perpendiculaire à la branche fine, atteint alors le
   bord de la branche large sans que sa PROPRE largeur ait significativement
   augmenté). `resolve_and_validate_junctions` recule alors itérativement
   d'une station RÉELLE supplémentaire (`retract_bridge_station`, jamais un
   déplacement) sur les deux branches en conflit, jusqu'à ce que le croisement
   disparaisse ou que le plancher de stations soit atteint.

Nouvelles primitives internes (diagnostic uniquement, jamais utilisées pour
construire ou déplacer un rail) : `ContourPolyline`/`project_to_contour`/
`extract_contour_arc` (polygone fermé, abscisse curviligne, projection,
extraction d'arc) — utilisées par `compute_junction_core` pour approximer le
bord réel du noyau central entre deux bridges, et par `columns_to_svg` pour
l'afficher (remplissage magenta pointillé) aux côtés des bridges terminaux
(barreaux rouges épais) et des identifiants de colonne/jonction.

Vérifié : suite `test_auto_satin` complète (44 cas) ; nouveau test dédié
`trident` sur la géométrie des rails (aucun segment terminal excédant 4×
`station_spacing`, progression curviligne strictement monotone,
`junction_cores` non vide et borné) ; test `y` symétrique réécrit (l'ancienne
coïncidence exacte forcée n'est plus un invariant recherché — remplacé par
« bridges locaux au centre de confluence, noyau résiduel petit ») ; suite
`test_autodigitize` (réseau en T issu d'image segmentée, régression trouvée et
corrigée par la retractation itérative ci-dessus) ; suite d'intégration
complète (`tentabrode`) ; déterminisme.

**Limite connue** : la décomposition d'une branche en sous-région fermée
propre (rail A + bridge + rail B inversé + autre bridge, comme dans Ink/Stitch)
et le remplissage explicite du `JunctionCore` par un objet tatami distinct ne
sont pas implémentés — le noyau reste un diagnostic (aire + contour approximatif)
non cousu. Les corps de branche restent construits par échantillonnage de
sections transversales le long de l'axe du squelette (inchangé), pas par une
paire d'arcs de contour indépendants.

### Optimisation globale des bridges de jonction + correctif d'un polygone auto-croisé (suite)

*État : Présent · Testé numériquement.* Remplacement de `resolve_
junction_anchors`/`retract_bridge_station` par une recherche combinatoire,
`satin_column.cpp` + `satin_column.hpp` + `debug_export.cpp`.

**Défaut signalé en usage réel sur `trident`** : la capture indépendante « une
seule candidate par branche » (§ ci-dessus) choisissait toujours la toute
dernière station de chaque branche comme bridge, sans coordination avec ses
voisines — sur une confluence aussi asymétrique que `trident`, ces bridges
restaient parfois francs millimètres les uns des autres, et le `JunctionCore`
qui en résultait apparaissait comme un grand polygone concave recouvrant
toute la confluence.

**Deux défauts distincts corrigés, pas un seul** :

1. **Optimisation combinatoire des bridges (la demande initiale).** Chaque
   branche conserve désormais plusieurs sections transversales CANDIDATES
   (`collect_bridge_candidates`) — des stations déjà présentes dans son rail,
   jamais un point fabriqué — prises dans un rayon local
   (`junction_core_radius`, nouveau paramètre, 4 mm par défaut) autour du nœud
   de squelette. `optimize_junction_bridges` évalue toutes les combinaisons
   raisonnables (une candidate par branche, budget total borné quel que soit
   le degré de la jonction) et retient celle de coût minimal — aire du
   `JunctionCore`, distance maximale au centre, recul total le long des
   branches, discontinuités de largeur — parmi celles qui interdisent tout
   croisement bridge/bridge (`find_crossing_bridge_pair`) et toute traversée
   d'une branche voisine (`bridge_crosses_other_rail`). **Aucun rail n'est
   modifié** : seul l'index de la station retenue varie d'une combinaison à
   l'autre. `retract_bridge_station` (qui tronquait réellement les rails) est
   supprimé — l'invariant « les rails restent ceux produits par
   `build_column` » est désormais strict, plus seulement documenté.

2. **Bug préexistant trouvé EN OPTIMISANT, indépendant du point 1 : l'ordre
   des sommets de `compute_junction_core` reliait les mauvais côtés.** `rail_a`
   (+N) n'est PAS toujours le côté qui fait face à la branche suivante dans
   l'ordre angulaire : sa convention gauche/droite est relative au sens de
   parcours interne du rail (`build_column`), qui va tantôt de la jonction
   vers le bout ouvert, tantôt l'inverse, selon l'orientation de l'arête de
   squelette (`atEnd`) — alors que `tangent` (`outward_tangent`) pointe
   toujours correctement vers l'intérieur de la branche, quel que soit
   `atEnd`. L'ancien code connectait systématiquement `rail_b(cur)` à
   `rail_a(next)` : sur une branche où `atEnd` inverse la convention (le cas
   des deux bras courts de `trident`), ce n'était PAS le côté qui fait
   réellement face au voisin. L'arc de contour « le plus court » entre deux
   points qui ne se font pas face part alors dans une direction non
   pertinente, et le polygone assemblé s'auto-croise — la formule du lacet
   annule alors une partie de l'aire réelle par recouvrement, produisant un
   nombre artificiellement PETIT (le fameux 3,24 mm² observé) pour un
   polygone géométriquement INVALIDE. Corrigé par un calcul explicite,
   `leading_point`/`trailing_point`, dérivé de `tangent` tourné de +90°
   (fiable quel que soit `atEnd`) plutôt que des labels `rail_a`/`rail_b` bruts.

**Garde-fous ajoutés une fois le bug de connexion corrigé** :
`polygon_self_intersects` détecte tout polygone auto-croisé restant ;
`compute_junction_core` construit désormais le noyau en DEUX PASSES — d'abord
la version repli (segments droits uniquement entre bridges successifs ; si
elle-même s'auto-croise, la combinaison entière est invalide) puis, pour
chaque connecteur, un remplacement par l'arc de contour réel UNIQUEMENT s'il
garde le polygone simple ET ne fait pas grossir son aire (sur une confluence
où 3+ branches se chevauchent mutuellement, l'arc « le plus court » au sens
de la longueur de contour peut rester simple tout en empruntant un grand
détour convexe).

**Résultat mesuré** : une fois le polygone correctement calculé (simple, non
auto-croisé), l'aire réelle du noyau de `trident` est de l'ordre de 22 à
23,5 mm² selon les seuils — **plus grande**, pas plus petite, que l'ancien
3,24 mm² invalide. Ceci n'est PAS une régression : `y`, `t`, `cross` et `h`
donnent des noyaux carrés/triangulaires parfaitement simples de 20 à 30 mm²
une fois rendus en SVG et inspectés visuellement (bandes de test larges de
5 mm, donc recouvrement mutuel substantiel aux confluences par construction),
confirmant que ces ordres de grandeur sont réalistes pour ces fixtures, pas
un artefact. `JunctionCore::requires_fill` (nouveau champ, seuil
`junction_core_significant_area_um2` = 0,5 mm² par défaut) signale qu'un
noyau de cette taille appelle un objet de remplissage séparé plutôt qu'une
zone non couturée silencieuse — la synthèse de cet objet reste hors périmètre
(diagnostic seul, cf. limite connue ci-dessus).

Diagnostic enrichi : `SatinColumnsResult::junction_bridge_candidates`
(nouveau, toutes les candidates évaluées par branche + laquelle est retenue)
et `JunctionCore::radius_um` sont exposés et affichés par `columns_to_svg`
(candidates en gris pointillé fin, bridge retenu en vert, disque de
recherche/contenance en pointillé gris autour du nœud de squelette).

Vérifié : suite `test_auto_satin` complète (44 cas, déterminisme inclus) ;
test `trident` étendu (rails inchangés — déterminisme + chaque nœud à moins de
0,2 mm du contour réel —, noyau local à J1 au rayon `core.radius_um` près,
aire bornée à une valeur réaliste et documentée comme telle) ; inspection
visuelle des SVG rendus (`y`, `cross`, `h`, `trident`) confirmant des noyaux
simples, bien formés, sans auto-croisement ni grand polygone parasite.

### Séparation StableBranchEnd / JunctionSeparator : le noyau n'est plus « région entière moins colonnes » (suite)

*État : Présent · Testé numériquement.* Remplacement de l'optimisation
combinatoire de bridges (§ ci-dessus) par une partition explicite,
`satin_column.cpp` + `satin_column.hpp` + `debug_export.cpp`.

**Défaut architectural signalé en usage réel sur `trident`** : la recherche
combinatoire (§ précédente) choisit, PARMI plusieurs reculs candidats d'une
même branche, celui qui minimise l'aire du `JunctionCore` — mais reculer une
section transversale ne change pas où se trouve la vraie frontière
géométrique entre deux branches (l'encoche réelle du contour). Sur `trident`,
aucune combinaison de reculs ne pouvait donc produire un noyau petit ; le
résultat mesuré (22 à 23,5 mm², quasiment toute la confluence) était réel,
pas un artefact — mais architecturalement le mauvais résultat.

**Correction : séparer deux notions jusqu'ici confondues.**

1. **`StableBranchEnd`** — la dernière section transversale RÉELLEMENT
   stable d'une branche (ce qu'on appelait le « bridge »), inchangée dans son
   principe (`trim_unstable_junction_tail`) : point d'entrée du traitement de
   jonction, jamais déplacée.
2. **`JunctionSeparator`** — la frontière locale PARTAGÉE entre deux branches
   angulairement adjacentes, construite DANS la zone de confluence (sommet
   reflex du contour le plus profond, ou repli sur le milieu curviligne de
   l'arc de contour reliant les deux branches) : ce n'est ni une section
   transversale, ni jamais un point sur un rail.

La région locale de jonction (disque de rayon adaptatif — `1,2 ×` la plus
éloignée des `StableBranchEnd` au nœud, jamais une constante fixe, plafonné
par `junction_core_radius`) est partitionnée en un secteur par branche
(bordé par ses deux `JunctionSeparator` voisins, l'arc de contour réel, et sa
propre `StableBranchEnd`). Le `JunctionCore` résiduel est calculé **comme
`local_region − union(secteurs)`**, jamais comme « région entière moins
colonnes » : concrètement, le polygone des `JunctionSeparator` eux-mêmes,
simple par construction (sommets triés par angle autour d'un centre commun =
polygone en étoile).

**Deux bugs trouvés en généralisant, tous deux avec un symptôme identique
(noyau anormalement grand) mais des causes distinctes :**

1. **Recherche de séparateur par SECTEUR ANGULAIRE au lieu de CONTIGUÏTÉ DE
   CONTOUR.** La première implémentation cherchait le sommet reflex d'un
   espace angulaire `[angle(branche i), angle(branche i+1)]`, basé sur
   l'angle du rayon squelette de chaque branche. Sur `trident`, la branche
   verticale (6 mm) a ses points `leading`/`trailing` écartés de plus de 90°
   autour du nœud : l'encoche réelle entre elle et sa voisine fine tombait
   alors, en angle pur, dans le secteur voisin — laissant DEUX des trois
   espaces sans aucun candidat, repliés sur un rayon lancé depuis le nœud qui
   pouvait heurter le mur d'une branche sans rapport (noyau mesuré : 14,4 mm²,
   toujours trop grand). Corrigé en cherchant plutôt sur l'arc de contour qui
   relie réellement `leading_point(branche i)` à `trailing_point(branche
   i+1)` (`ContourDirection::Shortest`) : la contiguïté de contour reflète la
   vraie adjacence géométrique, pas l'angle depuis un centre qui peut être
   trompeur pour une branche large. Résultat après correction : 0,94 mm².
2. **Une `StableBranchEnd` peut être stable en LARGEUR tout en restant
   géométriquement dans le corridor d'une voisine.** `trim_unstable_junction_tail`
   ne détecte que la dérive de largeur du bourrelet — pas sa position. Sur un
   réseau en T très asymétrique (bras large, branche fine, régression trouvée
   par `test_autodigitize`), la toute première section d'un bras pouvait avoir
   une largeur déjà plausible (donc jamais amputée) tout en croisant le rail
   de la branche voisine, un défaut que le seul critère de largeur ne peut pas
   voir. Corrigé par une retractation itérative bornée dans `resolve_junction`
   (jamais dans `build_column`) : toute paire de `StableBranchEnd` dont les
   coupes se croisent (`find_crossing_end_pair`/`end_crosses_other_rail`) fait
   reculer les deux branches impliquées d'une station réelle supplémentaire
   (`make_stable_branch_end` généralisé avec un paramètre `offset`), jusqu'à
   ce que la confluence soit cohérente ou qu'il n'y ait plus de station
   disponible (refus propre, comme avant).

**Diagnostic enrichi** : `SatinColumnsResult` expose désormais
`stable_branch_ends`, `junction_separators` et `junction_sectors` (en plus de
`junction_cores`, dont les champs `radius_um` unique est remplacé par
`configured_radius_um`/`local_radius_um`/`actual_max_radius_um` — le premier
est un plafond de sécurité, jamais le rayon réel). `columns_to_svg` affiche
les `StableBranchEnd` en rouge, les `JunctionSeparator` en vert, un secteur
par branche en teinte translucide distincte, le noyau en magenta, et le
disque de région locale en pointillé — avec les trois rayons étiquetés
séparément pour ne plus jamais laisser croire que le plafond configuré est
une mesure.

Vérifié : suite `test_auto_satin` complète (44 cas) ; test `trident` étendu
(3 secteurs, 3 séparateurs partagés exactement entre secteurs adjacents,
aire du noyau très inférieure à l'ancien résultat invalide, aucun point du
noyau au-delà du rayon local réellement calculé) ; suite `test_autodigitize`
complète (réseau en T, régression trouvée et corrigée par la retractation
itérative ci-dessus) ; inspection visuelle des SVG rendus (`trident`, `y`,
`t`, `cross`, `h`) : noyaux petits et centrés sur `trident`/`y` (encoches
réelles présentes), noyaux carrés honnêtes sur `t`/`cross`/`h` (branches de
même largeur se croisant à angle droit sans aucune encoche — un noyau non
trivial y est le résultat géométriquement correct, pas un défaut).

### Traçage du graphe de squelette : priorité aux nœuds, exclusion de l'origine

*État : Présent · Testé numériquement.* Correctif de revue, `skeleton_graph.cpp`.

**Défaut trouvé par revue** (deux symptômes distincts, même cause racine). Le
traçage d'une arête (`build_skeleton_graph`) suit une chaîne de pixels de
degré 2 depuis un pixel-nœud jusqu'au prochain pixel-nœud, en choisissant à
chaque pas le **prochain voisin** parmi les 8 directions. L'ancien code
s'arrêtait sur le **premier candidat rencontré** dans l'ordre fixe des 8
directions, qu'il s'agisse d'un vrai nœud ou d'un simple pixel de
continuation — alors qu'un pixel juste avant une jonction a souvent, en plus
de la jonction elle-même, un pixel de degré 2 d'une **autre branche** dans
son 8-voisinage (les branches se recouvrent physiquement près d'une
confluence, cf. section précédente).

1. **Jonction "croix" ramenée à un degré 2 au lieu de 4** (le défaut
   initialement identifié, stable sur toutes les résolutions testées) : deux
   bras opposés étaient fusionnés en une seule arête traversante quand le
   pixel de l'un d'eux apparaissait avant le pixel de la jonction elle-même
   dans l'ordre de balayage.
2. **Branche entière perdue sur un réseau "y" avec arête parasite en boucle**
   (défaut distinct, non documenté avant cette revue) : le pixel d'**origine**
   de la trace pouvait être ré-atteint par un chemin de 2 pas différent de
   celui emprunté au départ — seul le pixel immédiatement précédent était
   exclu des candidats, pas le pixel d'origine de toute la trace. La tige du
   "y" (une branche entière) disparaissait alors du graphe, remplacée par une
   arête `from == to` de quelques centaines de µm sur la jonction, sans aucune
   arête ni diagnostic pour l'utilisateur.

**Correction** : priorité **absolue** à un nœud sur tout le 8-voisinage
(balayage complet des 8 directions pour un nœud avant de retomber sur un
pixel de continuation, au lieu du premier candidat rencontré), et exclusion
du pixel d'**origine** de la trace (pas seulement le pixel précédent) pendant
toute la marche.

Vérifié : la jonction d'une `cross` a désormais un degré réel de 4 dans le
graphe élagué (4 arêtes, 4 extrémités, 1 jonction) ; un réseau `y` conserve
ses 3 branches (aucune arête `from == to`) ; aucune régression sur les formes
déjà testées (`rectangle`, `t`, `capsule`, `ribbon`, `s`, `ring`, `wide`,
`circle`).

### Contrat de `graph_cleanup.cpp` : aucune suppression silencieuse

*État : Présent · Testé numériquement.* Correctif de revue.

**Défaut trouvé par revue** : `graph_cleanup.hpp` documente explicitement
« ne supprime rien silencieusement (chaque suppression est diagnostiquée) »,
mais `prune_graph` ne réinsérait un nœud dans le graphe élagué que s'il était
référencé par au moins une arête vivante — un nœud du graphe brut **sans
aucune arête** (isolé dès le départ, comme le point unique auquel se réduit
le squelette d'un disque plein, ou devenu orphelin après élagage d'une arête
terminale courte) disparaissait donc du résultat sans jamais apparaître dans
`removed`, contredisant le contrat documenté.

**Correction** : tout nœud du graphe d'origine non repris dans le graphe
élagué (aucune arête vivante incidente, quelle qu'en soit la raison) est
désormais systématiquement ajouté à `removed`, avec un motif explicite.
Vérifié sur `circle` (squelette réduit à un point isolé) : le graphe élagué
reste vide, mais le nœud isolé apparaît dans le diagnostic.

### Arête Jonction-Jonction (pont d'un "H") convertie en colonne

*État : Présent · Testé numériquement.* Correctif de revue, `satin_column.cpp`.

**Défaut trouvé par revue** : `build_satin_columns` (cas `RequiresDecomposition`)
ne convertissait en colonne que les arêtes du squelette élagué touchant au
moins une **extrémité** (« une colonne par branche menant à une extrémité, bras
du Y/T »). Une arête reliant **deux jonctions** — le pont horizontal d'un "H",
topologie absente des formes de test précédentes (Y/T/croix n'ont qu'une seule
jonction) — n'était donc jamais essayée : `r.columns` restait non vide (les
bras des deux barres verticales étaient bien produits) et `r.refusal` restait
vide (aucun signal d'erreur), mais le pont lui-même — une portion entière et
visible de la région — ne recevait **aucun point de broderie**.

**Correction** : toutes les arêtes du graphe élagué sont désormais essayées,
sans distinction sur le type de leurs deux extrémités — `try_edge` gère déjà
chaque bout indépendamment selon son type (extension si extrémité ouverte,
ancrage si jonction), aucune branche de code particulière n'était nécessaire.
Vérifié sur une fixture "H" dédiée (deux barres verticales de 40 mm reliées
par un pont horizontal de 5 mm) : 5 colonnes produites (les 4 demi-barres +
le pont), aucune collision aux deux jonctions, aucun barreau dégénéré.

### Amputation de la queue instable : décroissance stricte, pas un seuil fixe

*État : Présent · Testé numériquement.* Correctif de revue, `satin_column.cpp`.

**Défaut trouvé par revue**, révélé par le correctif de traçage ci-dessus (la
branche "y" auparavant perdue expose maintenant ce second défaut, jusque-là
invisible faute d'atteindre `satin_column.cpp`). L'étape 1 de l'ancrage des
jonctions (§ précédente) amputait la queue instable en comparant chaque
station à sa **seule voisine immédiate** (seuil relatif fixe, +10 %) : ce
critère suppose que le bourrelet de confluence retombe en un seul saut net.
Mesuré sur la tige du "y" : la largeur décroît **progressivement** sur
plusieurs stations (9200 → 8586 → 7576 → 6566 → 5554 → 5000 µm, stable),
où **chaque écart pris isolément reste sous 10 %** (le premier, 9200 vs 8586,
n'est que 7 %) mais la dérive cumulée atteint +72 % — l'ancien critère
s'arrêtait dès le tout premier écart local insuffisant, laissant la
quasi-totalité du bourrelet en place.

**Correction** : le critère devient une décroissance **stricte** (avec une
tolérance de 1 µm pour le bruit flottant) au lieu d'un seuil relatif fixe —
toute décroissance signale qu'on est encore dans la zone d'influence de la
confluence, sans hypothèse sur l'ampleur du saut d'une station à l'autre.
Vérifié : la largeur de la tige du "y" (résolution 0,1 mm, où les 3 branches
survivent désormais grâce au correctif de traçage) reste sous 1,2× la médiane
sur toutes les stations, y compris celles immédiatement après la jonction ;
aucune régression sur les cas déjà couverts (Y symétrique à 50 µm, T).

Décision : `Suitable` → une colonne (axe principal) ; `RequiresDecomposition`
(Y/T) → une colonne par branche menant à une extrémité. Un anneau fin à un
trou est ouvert sur une couture déterministe puis décomposé en quatre sections
cycliques ; ses barreaux sont contrôlés sur plusieurs échantillons et contre
les croisements locaux/globaux. `Ambiguous` (quasi circulaire sans trou) et les
formes trop larges/étroites ou non appariables → **refus explicite**.
Déterministe. Vérifié visuellement via `openstitch-cli auto-satin-debug --shape
<forme> --output-svg` (SVG dans `tests/golden/auto-satin/`).

Intégration : la numérisation automatique et **Broderie ▸ Convertir
automatiquement en satin…** créent une `EmbroideryObject` par section. Toutes
les sections d'un réseau gardent la même source/couleur ; le routage Lot 6 les
traite donc comme un groupe multi-rail. Chaque objet reste un `SatinParams`
historique à deux rails : aucune rupture du format. Les **barreaux sont stockés**
dans `SatinParams.rungs` et sérialisés (`.osp` schéma v2, rétrocompatible).

Chaque section générée porte désormais une topologie explicite et déterministe :
`section_index`/`section_count`, plus `start_junction` et `end_junction` quand
l'extrémité touche une jonction du squelette. Les anneaux forment un cycle de
quatre jonctions ; les réseaux Y/T réutilisent le même identifiant au point
partagé. Ces métadonnées deviennent le bloc `SatinParams.topology` optionnel
dans le document et le `.osp`. Un ancien satin sans ce bloc reste une colonne
isolée. Ce lot fournit une identité de jonction fiable ; il ne modifie pas encore
le routage ni l'édition coordonnée des guides.

Régressions couvertes : bande simple, réseau en T (au moins trois sections),
anneau rasterisé (quatre sections, trou préservé) et pipeline complet sur
`tests/fixtures/tentabrode.png`, en Debug et Release. Cette validation reste
logicielle ; la qualité textile et les cas très concaves demandent encore un
contrôle visuel puis machine.

### Génération partielle sur formes concaves : trous silencieux dans `build_column`

*État : Présent · Testé numériquement.* Correctif de revue, `satin_column.cpp`
(audit 2026-08-03).

**Défaut trouvé par revue.** `build_column` échantillonne l'axe (squelette
lissé) station par station et calcule à chaque point une section transversale
(`cross_section`, intersection de la normale locale avec le contour). Sur une
forme **concave ou très large**, cette section transversale peut légitimement
échouer pour certaines stations (normale qui rase une encoche voisine, section
plus large que `max_satin_width`, milieu de l'intervalle retombant hors
région) — un cas déjà connu et documenté (§ *Rails automatiques* plus haut, à
propos de l'heuristique naïve). Le code de `build_column`, lui, traitait cet
échec par un simple `continue` : la station disparaissait de l'axe **sans
aucune trace**, et les deux stations valides encadrant le trou se retrouvaient
reconnectées directement, quelle que soit la distance réelle entre elles. Le
nettoyage anti-croisement qui suit (retrait d'une station dont le quadrilatère
avec la précédente s'auto-intersecte) souffrait du même défaut : les stations
retirées n'étaient jamais comptées ni bornées. Sur un projet réel présentant
une échancrure prononcée, ceci produisait — selon la forme — de larges zones
de la région sans aucun point de broderie, des rails visiblement discontinus,
des éventails ou pointes artificielles à l'endroit de la reconnexion, ou une
colonne partiellement construite là où un refus propre aurait été attendu.

**Correction**, entièrement dans `build_column` (le squelette Zhang-Suen et le
graphe de squelette ne sont pas en cause — le défaut est postérieur, dans la
conversion centerline → rails) :

1. `cross_section` retourne désormais un `std::expected<..., CrossSectionFailure>`
   au lieu d'un `std::optional` indifférencié : la raison exacte de l'échec
   (axe hors région, intersection négative/positive manquante, largeur
   supérieure à `max_satin_width`, intervalle invalide) est conservée et
   propagée jusqu'aux diagnostics (`SatinColumnsResult::warnings`).
2. Chaque échantillon d'axe garde son indice et son résultat (succès ou
   échec) avant tout filtrage. Un échec **isolé** (une seule station,
   encadrée de deux succès) est comblé par **interpolation linéaire** des
   rails voisins, acceptée seulement si le résultat reste géométriquement
   plausible (intérieur à la région, largeur non aberrante, aucun croisement
   avec les deux stations voisines) — sinon il est traité comme un trou
   irrésolu. Des échecs en tête ou en queue d'axe restent un bord légitime
   (comportement inchangé, absorbé silencieusement comme avant : ce n'est pas
   un trou interne).
3. Tout trou interne non résolu par interpolation (échecs consécutifs, ou
   isolé mais géométriquement invalide) **refuse la colonne entière**
   plutôt que de la reconnecter à travers le trou. Le nettoyage anti-croisement
   applique le même principe : retirer une ou quelques stations sur un virage
   serré reste toléré (comportement préexistant, nécessaire sur `ribbon`/`y`),
   mais si la distance d'axe réellement pontée dépasse
   `max_station_gap_ratio × station_spacing`, la colonne est refusée.
4. Parce qu'un trou interne irrésolu refuse systématiquement la colonne plutôt
   que de conserver le plus long fragment, `st.front()`/`st.back()` restent
   toujours de vrais bouts d'axe au moment d'appeler `extend_tip` : aucune
   extrémité artificielle issue d'une coupure interne n'est jamais étendue
   comme s'il s'agissait d'un vrai bout du squelette.
5. Une validation finale (sur le cœur de l'axe, **avant** extension des bouts
   et ancrage de jonction — ces deux étapes ont leurs propres tolérances déjà
   testées, notamment le saut de largeur délibéré du point de fermeture
   `tip_min_width`) vérifie l'absence de trou résiduel, l'absence de saut de
   largeur incohérent entre stations adjacentes, et une couverture minimale
   (`min_axis_coverage_ratio`) de la longueur d'axe réellement convertie en
   stations. Une dernière passe, une fois les barreaux posés, rejette tout
   barreau retombant hors région ou toute paire de barreaux qui se croisent.

Calibration : les trois nouveaux seuils (`max_station_gap_ratio` = 5,0 ×
`station_spacing`, `min_axis_coverage_ratio` = 85 %, `max_adjacent_width_jump_ratio`
= 75 %) ont été choisis pour ne régresser aucune fixture existante — `ribbon`
et `y`, sur des virages serrés, écartent normalement 1 à 3 stations d'affilée
lors du nettoyage anti-croisement, et une jonction à haut degré (`cross`, `h`)
peut légitimement voir sa couverture chuter autour de 80 % tout près du nœud du
squelette (bourrelet de confluence, cf. *Ancrage des jonctions* plus haut).

Vérifié : suite complète `test_auto_satin` inchangée (aucune régression sur
`rectangle`, `capsule`, `ribbon`, `s`, `y`, `t`, `cross`, `h`, `ring`, `wide`) ;
nouvelle fixture `notch` (bande de 40 × 5 mm entaillée d'une encoche en V
profonde sur un bord, resserrant la largeur locale à 1 mm) et sa variante plus
sévère `pinch` (resserrement à 0,3 mm) produisent, à chaque exécution, **soit**
un refus explicite (`refusal` non vide, aucune colonne), **soit** une colonne
complète sans trou entre stations consécutives, avec tous les barreaux dans la
région et aucun croisement entre barreaux — jamais un résultat partiel ;
déterminisme vérifié (mêmes rails à chaque exécution sur les deux fixtures).

### HP-STI-018 Phase B.5b : `extend_tip` direction-aware sur les fourches Y (2026-10)

*État : Présent · Testé sur le chemin corridor.*

Après la collecte direction-aware de Phase B.5, `y` et `y_symmetric`
échouaient encore sous `SatinColumnsParameters::use_corridor_tracing_dev_only`
avec un refus `croisement entre barreaux #0/1`. L'isolation
`extend_open_ends=false` montrait que les trois branches étaient déjà
construites : le défaut venait de l'extension du bout ouvert, pas de
`trace_corridor` ni de `find_stable_corridor_end`.

La tentative naïve de réutiliser directement le partage par demi-plan de
`nearest_boundary_feet_oriented` n'était pas suffisante dans `extend_tip` :
la marche d'embout interroge un point très proche du cap ouvert, donc le point
le plus proche de chaque demi-plan peut être le mur d'embout lui-même au lieu
du rail latéral.

Correction : `extend_tip` tente d'abord une sonde latérale par cône angulaire
autour de `+N` et `-N`, ce qui écarte les candidats quasi tangentiels du cap.
Le résultat est raccordé à la station précédente par continuité A/B ; si la
station finale au plancher `tip_min_width` croiserait immédiatement le barreau
précédent, elle est simplement omise, et la dernière station saine reste le
bout de colonne.

Vérifié : le test corridor Phase B.5b affirme que `y` et `y_symmetric`
produisent 3 colonnes, sans refus et sans diagnostic `croisement entre
barreaux`. `trident` reste une limite distincte : sa branche en pointe est un
effilement géométrique réel où les deux côtés convergent vers le même point du
contour.

### Pointes de colonne réduites à quelques dizaines de µm : plancher franchi en un seul pas dans `extend_tip`

*État : Présent · Testé numériquement (unitaire + intégration sur projet réel).*
Correctif d'audit (2026-08-11), retour utilisateur : *« le satin fait
n'importe quoi »* sur un logo circulaire à motif de circuit imprimé
finement détaillé (nombreuses formes fines à extrémité OUVERTE — pointe de
piste, plot de connecteur).

**Défaut trouvé en investiguant le retour utilisateur.** `extend_tip`
prolonge un bout ouvert de colonne au-delà de ce que le squelette aminci
couvre, en marchant par pas de `stepLen` le long de la tangente sortante et
en ré-échantillonnant une section transversale à chaque pas, tant que la
largeur rétrécit. La boucle **poussait la station dans `ext` avant de
vérifier** si sa largeur avait déjà atteint le plancher voulu
(`tip_min_width`) :

```cpp
Station st;
st.width = width;
ext.push_back(st);        // ← poussée d'abord...
...
if (width <= tipMinWidth) {
    return ext;            // ← ...le plancher n'est vérifié qu'ensuite
}
```

Or rien ne borne la largeur **au-dessus** du plancher au moment de la
poussée : si un pas de marche fait chuter la largeur de, disons, 200 µm à
34 µm en une seule itération (taper serré, pas de marche relativement
grossier par rapport à la vitesse de rétrécissement — le cas courant pour
une petite forme pointue), c'est cette station à 34 µm qui se retrouve
poussée dans `ext`, **avant** que la condition d'arrêt n'ait la main. La
bissection de fermeture qui suit (laquelle, elle, respecte correctement
`tipMinWidth` : `half = max(tipMinWidth * 0.5, 1.0)`) n'était alors jamais
atteinte pour cette extrémité — sa station de tête restait celle,
sous-plancher, déjà poussée.

Un second facteur amplifiait la fréquence du défaut sans en changer la
nature : `tip_min_width` valait **50 µm par défaut**, sous le pas de
quantification DST lui-même (0,1 mm, cf. `formats/dst.hpp`) — un barreau à
tout juste 50 µm n'aurait de toute façon jamais représenté un point cousu
exploitable, même sans le défaut d'ordre de poussée ci-dessus.

**Impact mesuré sur un projet réel** (logo circulaire, ~340 régions
segmentées, `tests/integration/test_pipeline.cpp`, diagnostic
« satin pointes fines (GISTRE) ») : **178 des 190 colonnes satin (94 %)**
avaient au moins un barreau sous 0,8 mm, la plupart entre 33 et 51 µm —
quasiment toute colonne à extrémité ouverte était concernée, puisque
`extend_tip` s'applique à chacune. Une colonne satin dont le dernier
barreau mesure quelques dizaines de µm génère, selon la machine et le fil,
un point quasi nul, un bourrage de fil ou une casse — exactement le
symptôme rapporté (*« ça fait n'importe quoi »*), et son omniprésence sur
ce type d'image (nombreuses petites formes en pointe) explique pourquoi il
n'était pas passé inaperçu plus tôt sur des images plus simples (peu de
bouts ouverts fins).

**Correction, deux volets indépendants** :

1. **Ordre de la boucle inversé** : la largeur est comparée au plancher
   *avant* de pousser la station, pas après. Une station déjà sous le
   plancher n'est jamais poussée — la marche s'arrête un pas plus tôt et
   laisse la bissection de fermeture (déjà correcte) fermer proprement au
   plancher exact.
2. **`tip_min_width` porté de 50 à 300 µm** : reste nettement sous
   `min_satin_width` (0,8 mm, le seuil « satin digne de ce nom » pour toute
   la colonne — la pointe reste une pointe, pas un bout à pleine largeur),
   tout en dépassant largement le pas DST avec une marge de sécurité (×3).

Un défaut apparenté, dans la boucle dense principale de
`compute_column_stations` (partagée par `build_column` et
`build_parametric_object`, donc par les deux modes de géométrie) : aucun
plancher de largeur n'existait pour une station de CORPS (pas de bout),
qu'elle vienne de l'axe principal ou d'une interpolation comblant un échec
isolé de `cross_section` (§ *Génération partielle sur formes concaves*
ci-dessus). Une région globalement fine mais localement très étroite sur
une portion de son squelette pouvait ainsi passer le test d'éligibilité
(`satinability.cpp` compare `max_satin_width` à la largeur **maximale**
relevée sur toute la région, pas à sa largeur typique) puis dégénérer en
aval. Ajout d'un nouveau cas d'échec `CrossSectionFailure::TooNarrow`
(largeur sous `min_satin_width`), traité par le mécanisme d'échec déjà en
place (§ *Génération partielle*) : un échec isolé est comblé par
interpolation *si l'interpolée elle-même dépasse le plancher* (`minWidth`
ajouté aux critères de `interpolated_station_valid`, qui ne vérifiait
jusqu'ici que `maxWidth` — sans quoi une station trop étroite se faisait
réaccepter telle quelle par simple interpolation de position avec ses
voisines, sans jamais revalider sa largeur) ; un échec étendu refuse la
colonne entière plutôt que de produire des rails quasi confondus sur toute
sa longueur.

Vérifié : suite `test_auto_satin` complète inchangée (1999 assertions, 51
cas, aucune régression sur les fixtures existantes) ; nouveau cas sur la
géométrie EXACTE d'une région du projet réel en cause
(`tests/unit/auto_satin/test_columns.cpp`) ; diagnostic d'intégration sur
le projet réel complet (`tests/integration/test_pipeline.cpp`, § GISTRE) :
0 barreau sous 0,29 mm après correctif contre 178/190 colonnes touchées
avant, pire séparation observée 299 µm (au plancher voulu, à l'arrondi µm
près).

## Ligne de coupe manuelle pour les jonctions satin (`geometry::cut_path_set`, 2026-08-12)

*État : Présent (outil `DrawSatinCutLine`) · Complément, pas remplacement, de
la détection automatique de jonctions ci-dessus.*

### Origine : audit de la pipeline Ink/Stitch

Sur des logos complexes réels (ex. sceau circulaire à motif de circuit
imprimé), le squelette automatique (`build_satin_columns`) peine parfois sur
des jonctions ambiguës — nœuds en Y/T proches, branches très courtes,
squelette bruité par un contour segmenté imparfaitement. Un audit de la
pipeline auto-satin d'Ink/Stitch (GPL ; documentation publique consultée,
aucun code repris — implémentation ci-dessous entièrement originale) a montré
que cet outil ne tente PAS de détecter les jonctions automatiquement : son
"Stroke to Satin" calcule une ligne centrale puis s'appuie sur des "cut
lines" tracées à la main par l'utilisateur pour séparer une forme aux
endroits voulus, avant conversion en colonnes. Le remplissage tatami sur
formes complexes suit le même principe ("break apart" manuel documenté comme
solution officielle).

Plutôt que de renoncer à la détection automatique (qui reste supérieure sur
la majorité des formes — voir toutes les sections ci-dessus), l'outil de
ligne de coupe est ajouté en complément : un geste manuel simple pour
les cas où l'automatique reste ambigu, sans jamais devenir la voie par
défaut.

### Primitive géométrique : `geometry::cut_path_set`

`libs/geometry/include/openstitch/geometry/cut.hpp` /
`libs/geometry/src/cut.cpp`. Signature :

```cpp
Result<std::vector<PathSet>> cut_path_set(const PathSet& region, Vec2um a, Vec2um b,
                                           Micrometers cut_width = Micrometers{20});
```

Retire une fine bande rectangulaire (`cut_width`, quelques dizaines de µm par
défaut — négligeable une fois cousu) centrée sur le segment `a`-`b`, prolongée
très au-delà de la région dans les deux sens pour garantir une traversée
complète quels que soient les deux points fournis (l'utilisateur n'a donc
qu'à tracer un segment qui *croise* la jonction visée, pas à viser
précisément les bords de la forme). Implémentation via une booléenne Clipper2
`Difference` (même encapsulation par fichier que le reste de `libs/geometry` —
ADR-005 : aucun type Clipper2 ne sort de `cut.cpp`), qui garantit une vraie
séparation topologique — une coupe infiniment fine laisserait parfois deux
morceaux qui se retouchent en un point, toujours une seule composante
connexe aux yeux d'un traitement ultérieur.

Renvoie un morceau par composante connexe résultante : 1 seul morceau (la
région quasi inchangée) si la ligne ne traverse pas réellement la région ou
est dégénérée (`a == b`) — à l'appelant de vérifier `size() >= 2` pour savoir
si la coupe a réellement séparé quelque chose. Testé
(`tests/unit/geometry/test_cut.cpp`, 6 cas / 29 assertions) : séparation
d'un carré, coupe du pont d'un haltère (cas de jonction Y/T), ligne hors
région sans effet, points confondus sans effet, déterminisme, largeur de
bande bornée.

### Outil desktop (`Tool::DrawSatinCutLine`)

Réutilise le mécanisme presser-glisser-relâcher déjà en place pour l'outil
Bézier (`CanvasView::bezierPointDraggingMm`/`bezierPointCommittedMm`) — un
second couple de connexions sur les mêmes signaux, sans aucune modification
de `CanvasView` (les gestionnaires Bézier existants font déjà un retour
anticipé hors de l'outil `DrawBezier`, donc no-op automatique quand l'outil
actif est `DrawSatinCutLine`).

Séquence (`apps/desktop/main_window.cpp`,
`createSatinObjectWithCutLine`) :

1. Requiert une forme vectorielle sélectionnée (`selectedObject_`) ; sinon,
   message dans la barre de statut plutôt qu'une boîte de dialogue bloquante.
2. Glisser trop court (< 200 µm, clic net) ignoré silencieusement — geste
   probablement involontaire.
3. `geometry::cut_path_set` sur `source->paths.front()` ; `< 2` morceaux ->
   avertissement explicite ("tracez la ligne bien d'un bord à l'autre").
4. Boîte de dialogue densité/compensation/sous-couche, identique à celle de
   `createSatinObject()` (création automatique) pour cohérence d'expérience.
5. Chaque morceau est passé indépendamment à `auto_satin::build_satin_columns`
   (mode `Parametric`) : un morceau qui ne produit aucune colonne (trop
   petit/dégénéré) est simplement ignoré plutôt que d'annuler toute
   l'opération — la coupe a pu réussir pour la jonction visée même si un
   fragment marginal ne l'est pas.
6. Avertissement de largeur excessive identique à §*Colonne trop large*.
7. Un seul `commands::AddObjectBatchCommand` ("Colonne satin (ligne de
   coupe)"), annulable en un geste comme toutes les créations de forme de
   cette fenêtre.

Un seul geste = une seule coupe (portée v1, pas d'accumulation
multi-coupes) : succès -> retour automatique sur l'outil Sélection pour
enchaîner sur la retouche du résultat ; échec -> reste sur l'outil pour
retracer.

Testé (`tests/unit/desktop/test_main_window.cpp`,
`satinCutLineToolSplitsSelectedShapeIntoTwoSatinColumns`) : glisser souris
réel à travers un rectangle allongé sélectionné -> deux objets satin
indépendants, undo/redo, retour automatique sur Sélection.

## Objets satin paramétriques (mode `Parametric`, refonte 2026-08-04)

*État : Présent, activable par `SatinColumnsParameters::geometry_mode` (CLI :
`--satin-geometry=parametric`) · Mode par défaut toujours `Legacy` · Testé
numériquement (44 cas legacy inchangés + 6 nouveaux cas parametric) · Validé
visuellement (SVG) sur `rectangle`, `capsule`, `y`, `t`, `cross`, `trident`.*

**Défaut architectural du pipeline `Legacy`.** `build_column` convertit
chaque station dense (une tous les `station_spacing` = 500 µm) directement en
un nœud de rail `Corner` (`rail_path`) et un barreau (`SatinRung`) — alors
que `geometry::PathNode` porte déjà `tan_in`/`tan_out` (Bézier, cf.
`polyline.hpp::flatten`, De Casteljau adaptatif) et que
`stitch_generation::fill_satin_columns` implémente déjà l'essentiel de
l'étape « génération par longueur d'arc entre guides » (`ladder_correspondence`
et `resample_by_medial_spacing`, § section suivante). Le vrai problème n'était
donc pas une architecture Bézier manquante, mais que **rien ne l'utilisait** :
même en y injectant des `tan_in`/`tan_out`, `to_points` (dans `satin.cpp`)
lisait `node.pos` brut sans jamais appeler `flatten` — corrigé (§ plus bas).
Les jonctions (`StableBranchEnd`/`JunctionSeparator`/secteurs/`JunctionCore`)
opéraient sur ces nœuds denses avec une contrainte de partition exacte —
fragile par construction : c'est cette contrainte de partition, pas le
nombre de nœuds en soi, qui produisait la parade de défauts historiques
(ancre centrale, diagonale, éventail, noyau énorme, bridges égarés).

**Principe du mode `Parametric`** : au lieu d'une polyligne dense, un objet
satin devient `ParametricSatinObject` — deux rails Bézier ÉPARS
(`geometry::Path`, quelques `PathNode` à tangentes) couplés par un petit
nombre de `SatinControlPair`/`SatinAngleGuide`. Les points de couture ne
font PAS partie de cette représentation : ils sont dérivés à la demande par
`fill_satin_columns`, qui aplatit `rail_a`/`rail_b` avant de les parcourir.
La couche d'analyse dense (`compute_column_stations`, extraite de l'ancien
`build_column` sans changement de comportement) reste PARTAGÉE par les deux
modes — seule la finalisation diffère.

1. **Sélection des paires structurantes** (`select_structural_indices`) :
   union de critères déterministes — les deux extrémités, les extrema de
   largeur (`width_extrema_indices`), les sauts de largeur ADJACENTS
   (`adjacent_width_jump_indices` — cf. bug ci-dessous), les maxima de
   courbure (`curvature_maxima_indices`), et une simplification
   Douglas-Peucker de CHAQUE rail en réutilisant `geometry::simplify`
   (indices retrouvés par correspondance exacte de position, jamais une
   réimplémentation de l'algorithme). Fusion des indices trop proches
   (`minimum_control_pair_spacing`).
2. **Ajustement Bézier conjoint** (`fit_both_rails`/`fit_both_rails_recursive`) :
   un seul ensemble d'ancrages PARTAGÉ par les deux rails (jamais deux
   subdivisions indépendantes qui dériveraient l'une de l'autre — § étape 6,
   chaque paire structurante correspond exactement à une paire de points sur
   les deux rails). Par intervalle, `fit_cubic_segment` résout un cubique
   simple (Schneider, moindres carrés à tangentes fixées, sans
   reparamétrisation itérative) ; subdivision ADAPTATIVE (station la plus
   déviante, ou milieu si dépassement pur d'espacement) tant que l'erreur
   (distance OU tangente) ou l'espacement dépasse les seuils configurés,
   bornée par `minimum_control_pair_spacing` et une profondeur maximale.
3. **Lignes d'angle** (`SatinAngleGuide`) : une par paire structurante, avec
   son abscisse curviligne sur chaque rail APLATI (pas un paramètre Bézier
   brut) — consommées telles quelles par `fill_satin_columns`.

**Deux bugs de fit trouvés en généralisant sur les six formes cibles, tous
deux avec un symptôme identique (rail sortant de la région) mais des causes
distinctes :**

1. **Longueur de poignée = corde brute, pas sa PROJECTION sur la tangente.**
   Sur un bout OUVERT à plat (`extend_tip`, plancher `tip_min_width`), la
   station de fermeture saute presque uniquement en LARGEUR sur une distance
   d'axe minime — sa tangente fixée (avant/horizontale) est alors quasi
   PERPENDICULAIRE à la corde réelle. `fallbackP1 = p0 + tangente ×
   (corde/3)` utilisait la longueur de corde totale (dominée par le saut
   perpendiculaire) comme échelle de poignée le long d'une direction
   quasi-orthogonale — la poignée partait très loin dans le mauvais axe avant
   de devoir rebrousser chemin, débordant largement hors la forme (démontré :
   rectangle, poignée à x=40775 pour un bord à x=39995, soit +780 µm de
   débordement). Corrigé : la longueur d'échelle des poignées est la
   PROJECTION de la corde sur la tangente (`scale0`/`scale1` =
   `|dot(p3-p0, tangente)|`), jamais la corde brute — sur un coin quasi
   perpendiculaire, la projection est naturellement courte, produisant une
   poignée courte proche d'un coin SANS code spécial pour détecter « est-ce
   une pointe » (§ étape 5 : « discontinuité de tangente sur un coin
   structurel » — la géométrie seule tranche).
2. **`width_extrema_indices` ne détecte que les pics/creux LOCAUX, pas un
   SAUT suivi d'un PALIER.** Une station de fermeture (largeur plancher)
   collée à la première vraie station de corps (largeur pleine) n'est ni un
   maximum ni un minimum local (elle est suivie d'un PALIER à largeur pleine,
   pas d'une redescente) — ce schéma passait inaperçu, laissant un seul
   intervalle couvrir un saut de largeur de 100×, avec la même conséquence
   que le bug précédent. Ajouté `adjacent_width_jump_indices` : détecte tout
   saut relatif entre deux stations ADJACENTES (pas seulement les extrema),
   complémentaire et nécessaire.

**Robustesse de la subdivision adaptative** : le point de coupure « idéal »
(pire erreur, ou milieu) peut violer `minimum_control_pair_spacing` — typiquement
collé au tout premier/dernier point d'un intervalle contenant un saut de
largeur en bordure. Plutôt que d'abandonner toute subdivision (et garder un
segment unique très imprécis, potentiellement débordant), le point valide le
plus proche de la coupure idéale est recherché.

**Validation** (`validate_parametric_object`, § étape 12) : échantillonnage
dense des rails APLATIS (jamais les seuls nœuds de contrôle) — région
(tolérance dérivée de `bezier_fit_tolerance` : un rail trace le contour PAR
CONSTRUCTION donc est légitimement sur le bord, `in_region` seul est ambigu
pile sur une arête discrétisée), auto-intersection, croisement entre les
deux rails, lignes d'angle non dégénérées et non croisées, correspondance
monotone. Un objet refusé n'écarte QUE cette branche (`warnings`), jamais la
génération entière.

### Jonctions : recouvrement local, sans ancre (remplace StableBranchEnd/JunctionSeparator/secteurs/JunctionCore en mode `Parametric`)

Une branche = un `ParametricSatinObject` INDÉPENDANT (déjà vrai
structurellement : `build_satin_columns` construit une colonne par arête de
squelette). Aucune ancre centrale commune, aucun sommet de bissectrice,
aucun déplacement de nœud terminal, aucune diagonale, aucune rampe, aucun
noyau résiduel calculé par soustraction globale — l'apparat entier
`StableBranchEnd`/`JunctionSeparator`/secteurs/`JunctionCore` (toujours
présent et actif en mode `Legacy`) est simplement absent du chemin
`Parametric`.

À la place : après amputation de la queue instable
(`trim_unstable_junction_tail`, inchangée), `extend_into_confluence`
(variante de `extend_tip` sans critère de convergence — la largeur PEUT
légitimement croître en entrant dans le bourrelet, c'est le recouvrement
voulu) ré-échantillonne quelques sections transversales réelles au-delà du
dernier point stable, jusqu'à une distance bornée
(`junction_overlap_target` = fraction `junction_overlap_ratio` de la largeur
locale, bornée par `junction_overlap_min`/`junction_overlap_max`). S'arrête
dès que `cross_section` échoue (bord réel atteint, ou — cas `t`/`cross`,
voir plus bas — section perpendiculaire qui balaie la branche voisine).

**Cas `t`/`cross` (branches perpendiculaires de même largeur) : recouvrement
mesuré = 0, et c'est correct.** Rien n'est amputé par
`trim_unstable_junction_tail` (aucun bourrelet à détecter sur une confluence
symétrique à largeur constante), donc chaque rail atteint déjà le bord de la
confluence par son propre corps — la couverture visuelle de la confluence
est déjà complète sans extension. Y prolonger échouerait de toute façon dès
le premier pas : une section transversale prise DANS le carré de confluence,
perpendiculaire à cette branche, balaie alors la longueur de la branche
perpendiculaire et dépasse `max_satin_width` immédiatement. **Cas
`y`/`trident`** (branches à angle, largeurs différentes) : une queue
instable est réellement amputée, et le recouvrement mesuré est non nul
(0,3 à 2,5 mm selon la largeur locale).

**Ordre de couture** (`SatinJunctionPlan`, `plan_junction_stitch_order`) :
heuristique déterministe — branche la plus large en premier (cousue
dessous), branches plus fines ensuite par largeur décroissante (cousues
dessus, masquent les transitions des précédentes). Ne modifie aucune
géométrie, ordonne seulement les indices déjà construits.

**Résultat mesuré sur `trident`** (critère explicite : 3 objets, un par
branche, aucune diagonale, aucun rail traversant la confluence, aucun
éventail, recouvrements locaux visibles et bornés, déterministe) : 3 objets
indépendants (17/27/48 stations denses → 5/3/10 paires structurantes),
aucun croisement de rail entre branches (vérifié sur les rails APLATIS, pas
les seuls nœuds de contrôle), recouvrement 0,3–1 mm sur les deux branches
fines, ordre de couture `[large, moyenne, fine]`. Inspection visuelle
(`trident-parametric.svg`) : rails visuellement lisses (courbure Bézier, pas
une succession de petits segments), zone de recouvrement visible en jaune
translucide, aucune grande diagonale, aucun grand trou central.

**Branché côté `apps/desktop` ET `autodigitize.cpp` (audit satin,
2026-08-10, suite).** Les trois chemins de création satin manuelle
(`autoConvertToSatin`, `createSatinObject`, `setStitchType`) ET la
numérisation automatique (`auto_digitize`, quand `AutoOptions::use_auto_satin`
est actif — le défaut) demandent désormais `geometry_mode = Parametric` et
lisent `SatinColumnsResult::parametric_columns` en priorité — repli
automatique sur `columns` (mode `Legacy`) géré À L'INTÉRIEUR de
`build_satin_columns` lui-même (anneaux, cas refusés), donc aucun cas ne perd
de couverture. Un seul point de conversion vers `document::SatinParams`
(`autodigitize::satin_params_from_column`, template sur
`SatinColumnGeometry`/`ParametricSatinObject` — mêmes noms de champs,
exporté depuis `libs/autodigitize` et réutilisé tel quel par
`apps/desktop`) évite de dupliquer la logique entre les deux modes ET entre
les deux appelants. Les commandes d'édition de rail satin existantes
(`MoveSatinRailNodeCommand`, etc.) opèrent sans modification sur les rails
`Parametric` : ce sont de simples `geometry::Path`, seulement plus épars.

**Limites connues restantes** : les anneaux (`region.holes.size()==1`)
restent exclusivement `Legacy` même en mode `Parametric` demandé
(`parametric_columns` vide, `columns` peuplé comme avant) ; aucune
intégration éditeur DÉDIÉE (déplacer une `SatinControlPair` comme entité
propre, verrouiller une `SatinAngleGuide` indépendamment du nœud de rail
qu'elle partage aujourd'hui) n'est implémentée — seule l'édition de nœud de
rail générique est disponible, ce qui couvre l'usage courant mais pas la
manipulation fine des paires structurantes en tant que telles.

## Génération par barreaux (`fill_satin_columns`, Lot 2)

*État : Présent · Testé numériquement · Validé visuellement (SVG) · non validé
simulateur/physique.*

Quand un satin porte des **barreaux** (`SatinParams.rungs` ≥ 2), la génération
utilise `fill_satin_columns` au lieu de `fill_satin` :

- **Correspondance par sections** : chaque paire de barreaux consécutifs découpe
  les rails en intervalles correspondants, appariés par correspondance locale
  **ladder** (voir *Correction de l'appariement* plus haut — rails de
  longueurs, nombres de nœuds et courbures différents autorisés, sans
  éventail). Les barreaux sont **traversés exactement**.
- **Espacement perpendiculaire** : le pas n'est plus mesuré le long d'un rail
  mais sur la **ligne médiane** (≈ perpendiculaire aux fils) — on ré-échantillonne
  la médiane de chaque intervalle par la densité demandée.
- **Séquence** L0, R0, L1, R1, … déterministe (chaque point cousu traverse la
  colonne). Un satin **sans barreaux** (manuel/legacy) retombe sur `fill_satin`.

Un barreau est cousu exactement là où il est stocké : laissé derrière un rail déplacé, il tire les
points hors de la colonne. Dans Studio, l'édition repose donc sur le rail tout barreau qui en est à
moins de 0,05 mm (`rungsFollowingRail`, voir `docs/desktop-v2/42-audit-edition-satin.md`).

Vérifié : espacement médian régulier, barreaux exacts, rails de longueurs
différentes, déterminisme (`tests/unit/stitch/test_satin.cpp`) ; zigzag superposé
dans les SVG `tests/golden/auto-satin/`.

### Saut plutôt qu'un point continu disproportionné entre deux barreaux non-ruban (audit lettres, 2026-08-12)

*État : Présent (`SatinResult::jump_before`) · Testé numériquement (géométrie
synthétique + géométrie réelle) · non validé simulateur/physique.*

**Origine** : retour utilisateur sur un projet réel (sceau "GISTRE", texte en
périphérie) — le satin automatique produisait un résultat visuellement
incohérent sur les lettres, en particulier au coude intérieur d'une lettre en
T. Export debug de l'objet en cause (`Satin region 301 - section 1/4`) : deux
barreaux consécutifs, `rung0` quasi ponctuel (301 µm, une pointe de section)
immédiatement suivi de `rung1` à 5431 µm — rail A avance presque
horizontalement entre les deux, rail B presque verticalement (~88° d'écart).
`fill_satin_columns` interpolait quand même un ruban continu sur cet
intervalle : la ré-échantillonnage par ligne médiane
(`resample_by_medial_spacing`) atteint son abscisse cible sur un rail AVANT
l'autre quand les deux rails divergent autant, produisant un avant-dernier fil
dont un côté est déjà au barreau cible et l'autre non — un point continu
d'environ 5 mm, puis le barreau exact lui-même à la même largeur : une
diagonale visible qui traverse la lettre, suivie d'un aller-retour quasi
identique.

**Piste écartée** : un seuil de largeur absolue (barreau > X mm ⇒ saut). Les
sections de lettre touchant une jonction ont légitimement des barreaux larges
(5 à 6 mm, cf. *Jonctions : recouvrement local* plus haut —
`extend_into_confluence` fait CROÎTRE la largeur en entrant dans le
recouvrement, par conception) : un seuil absolu aurait déclenché un saut sur
un ruban parfaitement valide, juste large.

**Correctif** — `non_ribbon_interval` (`libs/stitch_generation/src/satin.cpp`) :
compare la DIRECTION d'avance de chaque rail entre deux barreaux consécutifs
(`a1.pa - a0.pa` vs `a1.pb - a0.pb`), pas leur largeur. Au-delà de ~75°
d'écart (et seulement si les deux avances dépassent 0,8 mm — sous ce plancher,
le bruit sous-résolution ne justifie aucun saut), la colonne ne se comporte
plus comme un ruban sur cet intervalle : aucun fil intermédiaire n'est
interpolé, le barreau suivant devient un point de reprise après un SAUT
(aiguille levée) plutôt qu'un point cousu. Une terminaison effilée ORDINAIRE
(largeur qui décroît jusqu'à un point, rails toujours co-directionnels) garde
des directions colinéaires et ne déclenche donc jamais de saut — seul un
changement de direction franc le fait, jamais une simple variation de
largeur. Pratique standard en broderie (logiciels commerciaux du métier :
lever le fil plutôt que forcer un point disproportionné) plutôt qu'une
invention propre au projet.

`SatinResult::jump_before` (indices dans `satin`) porte l'information jusqu'à
`stitch_generation::generate.cpp`, qui émet un `Jump` (aiguille levée) au lieu
d'enchaîner un `Stitch` à ces indices (`emit_polyline_with_breaks`, distincte
d'`emit_polyline` pour ne pas perturber les passes sans saut — sous-couches,
locks). L'orientation entrée/sortie (§ *Entrée/sortie et points de fixation*)
inverse `result.satin` : les indices de `jump_before` sont recalculés
(`idx_after = taille - idx_avant`, l'arête cassée reste la même arête
physique, cf. commentaire dans `generate.cpp`) puis retriés.

**Vérifié** : `tests/unit/stitch/test_satin.cpp` (coin quasi perpendiculaire →
saut, garde-fou anti-faux-positif sur une terminaison effilée ordinaire) ;
`tests/unit/auto_satin/test_columns.cpp`, géométrie EXACTE de la lettre en T
en cause (contour à 37 sommets) — invariant testé : aucun point cousu ne
dépasse la largeur du plus large barreau RÉEL qui l'encadre (pas "aucun point
large", qui serait faux pour une jonction légitimement large) ; le mécanisme
de saut s'engage bien sur cette géométrie réelle (2 des 4 sections).

### Seuil angle/distance plutôt qu'angle brut (deuxième cas réel, 2026-08-13)

*État : Présent (`kJumpDegPerMm`) · Testé numériquement (deux cas réels
distincts + garde-fous synthétiques) · non validé simulateur/physique.*

**Défaut trouvé en usage réel** : un DEUXIÈME export debug (même sceau,
`Satin region 267 - section 1/6`) montrait le même artefact — un point
continu d'environ 3,3 mm faisant l'aller-retour — sur un coude à seulement
**~68,5°**, sous le seuil de 75° calibré sur le premier cas (~88°). Baisser
le seuil brut à 50° corrigeait ce deuxième cas mais **régressait** le test
« virage » existant (Lot 3, § *Sous-couches et compensation*) : un virage
LÉGITIME (rail intérieur droit et court, rail extérieur en long détour)
présente un angle bout-à-bout de **~55°** — à peine 13° sous le vrai défaut à
68,5°. La fenêtre de seuil brut sûre entre ces deux cas était trop étroite
(quelques degrés) pour être fiable face à un futur troisième cas.

**Correctif** — l'angle brut est remplacé par un rapport **angle/distance
parcourue** (`kJumpDegPerMm = 10°/mm`) : ce qui distingue réellement un
virage légitime d'un défaut n'est pas l'angle en lui-même, mais la BRUTALITÉ
du changement de direction. Le virage légitime étale son virage sur ~14 mm
(≈4°/mm) ; les deux défauts réels observés concentrent un angle comparable
sur seulement 3,7 mm (≈24°/mm) et 1,5 mm (≈45°/mm) — plus d'un ordre de
grandeur d'écart entre le cas légitime le plus proche et le défaut le plus
proche, une marge bien plus sûre qu'un seuil d'angle brut ne pouvait
l'offrir. `kJumpMinSpan` (0,8 mm) inchangé.

**Vérifié** : nouveau cas dans `tests/unit/stitch/test_satin.cpp`, géométrie
EXACTE des rails/barreaux du deuxième export debug (7 nœuds Bézier épars par
rail) ; suite complète de `test_satin.cpp`/`test_satin_pairing_metrics.cpp`
sans régression, y compris le test « virage » qui avait révélé la limite du
seuil brut.

**Précision a posteriori** (audit complémentaire, même jour) : les largeurs
proches de `max_satin_width` observées sur 2 des 4 sections dès leur première
station ne sont PAS un artefact de recouvrement de jonction (`extend_into_confluence`)
comme d'abord supposé — vérifié en dumpant le graphe de squelette brut de
cette lettre (`SkeletonGraph`, 5 arêtes/6 nœuds) : ces deux sections sont deux
branches INDÉPENDANTES (aucune jonction), et leur largeur de départ élevée
reflète simplement la largeur réelle de l'empattement à cet endroit. Le
squelette complet a en réalité 5 arêtes ; la 5e (~28 mm, reliant le crochet
latéral gauche à la jonction du bas) est REJETÉE dans son intégralité :
`compute_column_stations` y mesure une largeur locale >6 mm sur la totalité
de ses ~54 stations échantillonnées (vérifié : ~8,1 mm à mi-parcours, calcul
indépendant par intersection de segments) — un empattement réellement trop
large pour du satin à cet endroit, pas un bug de mesure. Voir *Avertissements
auto-satin remontés à l'utilisateur* ci-dessous pour la suite donnée à cette
branche rejetée.

### Repli tatami sur une branche auto-satin rejetée, jamais de zone sans point (2026-08-13)

*État : Présent (`geometry::subtract_polygons`, `AutoResult::warnings`) ·
Testé numériquement (chaîne complète, géométrie réelle rasterisée,
vérification de couverture géométrique de bout en bout) · non validé
simulateur/physique.*

**Défaut trouvé en usage réel** (suite directe de l'audit ci-dessus) : quand
`build_satin_columns` rejette une branche de squelette (ex. trop large,
comme la 5e arête de la lettre en T ci-dessus), le rejet est bien
diagnostiqué (`SatinColumnsResult::warnings`) mais `autodigitize.cpp` ne
lisait jamais ce champ. Tant qu'au moins UNE branche de la même région
réussit (`sectionCount > 0`), la numérisation automatique se poursuit
normalement, satisfaite d'avoir produit *quelque chose* — la portion couverte
par la branche rejetée, elle, ne reçoit RIEN (ni satin, ni tatami, ni
contour), sans le moindre signal dans l'interface. Sur la lettre en T de
l'audit : ~28 mm de squelette disparaissaient silencieusement à chaque
numérisation automatique de ce logo.

**Première itération (incomplète)** : remonter `SatinColumnsResult::warnings`
jusqu'à une boîte de dialogue utilisateur (`AutoResult::warnings`), sans
générer de point de repli. Retour utilisateur explicite : *"il faut
absolument que ça couvre toute la zone"* — un avertissement, aussi visible
soit-il, laisse toujours un trou physique dans le motif cousu. Étendu en
repli tatami automatique.

**Primitive géométrique** — `geometry::subtract_polygons(base, cutouts)`
(nouveau, `libs/geometry`) : différence booléenne Clipper2 (règle
**NonZero**, pas EvenOdd comme `clean.cpp`/`cut.cpp`) entre `base` et l'union
de `cutouts`. NonZero choisi délibérément : des bandes de colonnes satin
adjacentes qui se chevauchent légèrement (même barreau partagé) s'annuleraient
localement sous EvenOdd, laissant un trou parasite au milieu d'une zone
pourtant couverte. Comme NonZero est sensible à l'orientation (contrairement
à EvenOdd), `base.outer`/`base.holes`/chaque `cutout` sont renormalisés en
interne (CCW/CW) avant l'opération — l'orientation d'entrée n'est PAS
garantie ailleurs dans `geometry/`, qui utilise EvenOdd précisément pour s'en
affranchir.

**Détection du besoin de repli** — signal STRUCTUREL, jamais une
correspondance de texte sur `warnings` : `network.debug.graph.edges.size() >
sectionCount` (le squelette élagué compte plus d'arêtes que de sections
produites). Une correspondance sur le texte des avertissements a été tentée
puis abandonnée : `warnings` porte aussi des messages purement informatifs
sans rapport avec une couverture manquante (ex. *"couture fermée : routage
cyclique de quatre sections"* sur un anneau déjà parfaitement couvert), et un
simple calcul d'aire du reliquat géométrique SANS ce garde-fou déclenchait à
tort sur des réseaux satin entièrement réussis : un rail satin (surtout en
mode Parametric, ajusté en Bézier épars) approxime toujours la forme source
avec une légère tolérance même quand tout réussit, produisant plusieurs mm²
de reliquat "naturel" aux pointes/jonctions — repérage régressé sur les
fixtures existantes ("réseau en T", "anneau fin") avant d'ajouter ce
garde-fou structurel.

**Recouvrement délibéré, pas une couture pile au bord** — `shrink_strips_for_cutout`
rétrécit chaque bande satin de 0,4 mm avant de la soustraire de la région :
le territoire de repli déborde ainsi À L'INTÉRIEUR de la bande satin plutôt
que de s'arrêter exactement à son bord. Défaut trouvé par revue lors du
premier essai (grandir la bande AVANT soustraction plutôt que la rétrécir) :
l'effet est inversé — le repli recule et laisse un interstice, pas un
recouvrement. Un recouvrement (léger double-point) est anodin ; un
interstice ne l'est pas. Même principe que le recouvrement de jonction
(`extend_into_confluence` ci-dessus) et la pratique standard du métier
(chevaucher plutôt que raccorder pile, cf. audit Wilcom Hatch — Column
B/miter joints : *"les trous ne sont pas des échecs, c'est de la physique
attendue ; il faut faire disparaître le trou par le recouvrement, pas par la
géométrie seule"*).

**Mise en œuvre** (`libs/autodigitize/src/autodigitize.cpp`) : pour chaque
section satin réussie, une bande approximative (rail A aller + rail B
retour, rails aplatis) ; la région source moins l'union rétrécie de ces
bandes donne le(s) reliquat(s) ; chaque reliquat ≥ 0,5 mm² (seuil
délibérément bas et INDÉPENDANT de `min_fill_area_mm2` — ce dernier répond à
"cette région entière vaut-elle un remplissage ?", pas à "ce reliquat déjà
largement couvert mérite-t-il d'être comblé ?") devient un nouvel objet
vectoriel + un objet de broderie tatami, nommés explicitement ("zone non
couverte par le satin" / "Remplissage repli région"). `AutoResult::warnings`
reste rempli (préfixé par la région source) : les avertissements expliquent
maintenant POURQUOI une zone est en tatami plutôt qu'en satin comme le reste
de la région, la boîte de dialogue desktop (`autoDigitize()`/`segmentWithAi()`)
étant reformulée en conséquence.

**Vérifié** : `tests/unit/geometry/test_boolean.cpp` (7 cas : trou net,
recouvrement toute la région, deux cutouts qui se chevauchent avec des
orientations OPPOSÉES sans trou parasite, déterminisme) ;
`tests/unit/autodigitize/test_autodigitize.cpp` — géométrie EXACTE de la
lettre en T (37 sommets, la même que l'audit ci-dessus), **rasterisée** et
passée par la VRAIE chaîne segmentation → vectorisation → auto-satin (pas
`build_satin_columns` en isolation) : reconstruction indépendante de la
couverture (bandes satin des sections réussies + zones de repli tatami) et
vérification géométrique que la région source moins cette couverture ne
laisse aucun reliquat significatif ; suite complète (506 cas) sans
régression, y compris les fixtures "réseau en T" et "anneau fin" qui
auraient (à tort) déclenché un repli sans le garde-fou structurel.

### Barreaux par défaut pour un satin manuel (`default_rungs`)

*État : Présent · Testé numériquement.* Correctif de revue.

**Défaut trouvé par revue** : un satin créé **manuellement** (deux rails
seuls, `MainWindow::createSatinObject` via **Broderie ▸ Colonne satin…**, cf.
`rails_from_contour`) n'avait jamais de barreau, et retombait donc sur
`fill_satin` — qui n'implémente qu'un **sous-ensemble** de `SatinConfig`
(densité, compensation pull symétrique, sous-couche centrale). Les autres
réglages Lot 3/4 (terminaisons, split, sous-couches de bord/zigzag,
compensation push/pull asymétrique) restaient **silencieusement sans effet**,
alors que l'inspecteur les expose et les laisse éditer sans aucune
distinction ni avertissement pour ce type de satin : un utilisateur pouvait
activer « Terminaison : Effilée » sur un satin manuel, voir le champ persister
dans le `.osp`, sans jamais observer le moindre changement dans le résultat
cousu.

**Correction** : `default_rungs(rail_a, rail_b, spacing)` (nouvelle fonction
publique de `satin.hpp`) génère des barreaux par défaut en réutilisant **la
même correspondance ladder** que `fill_satin` (aucun nouvel algorithme de
correspondance, aucun risque de régression géométrique), à l'espacement
`density`. `createSatinObject` les assigne à `SatinParams.rungs`, ce qui fait
désormais passer **tout nouveau satin manuel** par `fill_satin_columns` — le
seul chemin implémentant l'intégralité de `SatinConfig`. Portée volontairement
restreinte à ce seul point d'entrée : un projet historique chargé depuis un
`.osp` sans barreaux continue de suivre `fill_satin` sans changement de
comportement (rétrocompatibilité), et `fill_satin` lui-même n'est pas modifié.

Vérifié : `default_rungs` produit au moins deux barreaux sur une colonne
simple (vide sur des rails dégénérés) ; avec `cap_end = Tapered`, le même
rail/config produit un bout à pleine largeur via `fill_satin` (réglage
ignoré, ancien comportement) contre un bout réellement effilé via
`fill_satin_columns` + `default_rungs` (réglage appliqué) — démontre que le
défaut est bien corrigé, pas seulement que des barreaux existent.

### Édition interactive de plusieurs guides

Sélectionner une colonne satin puis activer **Broderie ▸ Éditer les guides
satin…** (raccourci `Maj+E`) affiche chaque barreau et deux poignées. Une extrémité
peut être glissée indépendamment : elle est projetée exactement sur son rail et
la colonne est régénérée. Plusieurs guides successifs imposent donc plusieurs
orientations locales ; `fill_satin_columns` interpole la correspondance de
façon monotone entre chaque paire de guides.

Un geste est refusé s'il ferait franchir deux guides sur un seul rail ou les
rapprocherait de moins d'un demi-pas de densité. Cette validation partage
l'invariant du générateur, ce qui évite qu'un guide visible soit ensuite ignoré
silencieusement. Chaque glisser produit une seule commande annulable
**Déplacer un guide satin**. Les guides restent les `SatinParams.rungs`
historiques : la persistance `.osp` demeure rétrocompatible.

Un clic sur le segment d'un guide le sélectionne et le met en évidence. La
commande **Ajouter un guide satin** (`Maj+G`) partage automatiquement le plus
grand intervalle disponible sur les deux rails ; elle est refusée si le nouveau
guide serait trop proche de ses voisins. **Supprimer le guide satin
sélectionné** conserve toujours au moins deux guides, seuil nécessaire à une
colonne paramétrique. Ajout, suppression et déplacement utilisent trois
commandes distinctes et sont entièrement annulables/rétablissables. L'insertion
préserve aussi l'ordre de progression croissant ou décroissant des guides, afin
que les extrémités employées par le routage textile restent exactes.

Le guide terminal qui porte une **jonction de réseau** est structurel : il reste
sélectionnable et explicitement marqué comme verrouillé, mais ses poignées et
l'action de suppression sont désactivées. Le générateur ne couvre que
l'intervalle compris entre ses guides extrêmes ; déplacer ou supprimer ce guide
pourrait donc raccourcir une section et créer un vide ou un repli à la jonction.
Quand ce guide verrouillé est sélectionné, **Ajouter un guide satin** crée un
guide interne dans l'intervalle directement adjacent de chacune des sections
incidentes — jamais dans un grand vide éloigné de la jonction. L'opération est
globale : si le réseau est incomplet, une section dupliquée ou un intervalle
inadmissible, aucun guide n'est ajouté. Une seule commande undo/redo couvre
toutes les sections. Chaque guide interne reste ensuite déplaçable section par
section ; ce mécanisme amorce l'orientation de toutes les branches sans déplacer
la jonction structurelle. Celle-ci est reconnue par l'ordre géométrique des
stations projetées sur les deux rails, et non par son index de stockage, y
compris après un import aux barreaux inversés ou désordonnés.

Chaque groupe de guides internes créés ensemble par un ajout coordonné à une
jonction porte un `link_id` (`SatinRung.link_id`, optionnel) — un identifiant
local au réseau (`source_vector`), alloué de façon déterministe et monotone par
`next_satin_guide_link_id` (échoue explicitement si les identifiants uint32 du
réseau sont épuisés plutôt que d'en réémettre un déjà utilisé). Un guide ajouté
indépendamment n'a pas de `link_id` ; les projets historiques n'en ont jamais.
Persisté dans le `.osp` (`rungs[].linkId`, validation stricte : entier `uint32`
exact, aucune troncature silencieuse d'une valeur négative/flottante/hors
bornes).

**Invariant central** : un groupe lié est identifié par la paire
`(source_vector, link_id)` — jamais par le seul `link_id`, qui n'est pas
globalement unique entre réseaux distincts. `satin_linked_guides` énumère les
membres d'un groupe (un guide par section touchée par la jonction d'origine,
jamais plus), rejette la totalité si une section porte deux guides du même
`link_id` (donnée corrompue), si une section déclarée manque, si les membres ne
touchent pas la même jonction ou si leur progression n'est pas strictement
monotone sur les deux rails, et
trie le résultat par `(section_index, embroidery_id, guide_index)` — mutation
et énumération restent donc déterministes indépendamment de l'ordre des objets
dans le document, et un même identifiant numérique réutilisé dans un autre
réseau (`source_vector` différent) n'est jamais confondu avec le groupe.

**Suppression de groupe atomique.** Supprimer un guide lié (`Broderie ▸
Supprimer le guide satin sélectionné`) supprime désormais l'identité logique
entière : tous les guides du groupe, dans toutes leurs sections, en une seule
commande **Supprimer des guides satin coordonnés** (`RemoveSatinGuidesCommand`)
annulable/rétablissable comme un tout. Refusée en bloc — aucune section n'est
touchée — si une section tomberait à moins de deux guides restants.

**Déplacement de groupe atomique — geste explicite.** Un glisser ordinaire
d'une extrémité de guide (sans modificateur) reste **local** : il ne modifie
que l'angle de cette section, comme avant (édition d'angle intrinsèquement
locale — deux sections d'un même réseau peuvent légitimement avoir des largeurs
et orientations différentes). Pour déplacer tout le groupe de façon cohérente,
l'utilisateur maintient **Maj** en glissant une extrémité d'un guide lié :
`move_satin_guide_group` calcule, pour la section glissée, sa position
normalisée `t` dans l'intervalle `[station de la jonction, station du voisin
suivant]` (sur chaque rail), en déduit un delta normalisé unique à partir du
point relâché, puis applique **ce même delta** à `t` dans **chaque** section du
groupe — recalculée entièrement à partir de la géométrie propre de cette
section (ses propres rails, sa propre densité). Aucune coordonnée ni angle brut
n'est jamais recopié d'une section à l'autre ; seul le delta normalisé
traverse la frontière. Le résultat est appliqué par une seule commande **Déplacer
des guides satin coordonnés** (réutilise `MoveSatinGuidesCommand`), tout ou
rien : si une seule section sortirait de son intervalle admissible (moins d'un
demi-pas de densité de sa marge, ou guide plus adjacent à sa jonction — topologie
modifiée entretemps), aucune section n'est mutée et un message explique le refus.
Un Maj+clic sans déplacement est un no-op exact et ne crée pas d'entrée dans
l'historique. L'infobulle du guide et le message de statut du mode documentent
ce geste.

Limite actuelle : le déplacement de groupe ne s'applique qu'aux guides internes
directement adjacents à leur jonction (ceux créés par l'ajout coordonné) — un
guide qui aurait perdu cette adjacence (un autre guide inséré entre lui et la
jonction) redevient local et refuse le geste de groupe plutôt que de deviner un
intervalle arbitraire. Le guide structurel de jonction lui-même reste
volontairement verrouillé (ni déplaçable ni supprimable) ; le déverrouiller
exigerait un calcul garantissant simultanément la couverture, la monotonie et
l'absence de repli dans toutes les sections incidentes.

## Finitions : points courts, split, terminaisons (Lot 3)

*État : Présent · Testé numériquement · Validé visuellement (SVG).* Toutes ces
options sont **désactivées par défaut** (comportement inchangé) et éditables dans
l'inspecteur (section satin) ; elles sont persistées dans le `.osp`.

- **Points courts** (`ShortStitchMode`) : dans un virage serré (le rail intérieur
  avance beaucoup moins que l'extérieur), les pénétrations intérieures sont
  *rentrées* vers l'axe pour ne pas s'entasser sur le bord (`SingleInset` : toutes
  de la même profondeur ; `MultiLevelInset` : chaque fil aussi près du bord que la
  place le permet, un trou d'aiguille tous les 0,25 mm), ou allégées
  (`RemoveAndRedistribute` : un fil serré sur deux, jamais un barreau, jamais deux
  d'affilée).
- **Split** (`SplitStitchMode`) : une traversée plus longue que `max_stitch_length`
  reçoit des pénétrations intermédiaires. `Simple` (colinéaire régulier),
  `Staggered` (décalage cyclique) et `DeterministicJitter` (variation
  **reproductible**, graine = identifiant de l'objet) évitent une **ligne centrale**
  visible. Jamais d'aléa non déterministe.
- **Terminaisons** (`SatinCapType`) : `Flat` (barreau final), `Rounded` (réduction
  arrondie de largeur), `Tapered` (effilé vers une pointe **sans** empiler sur une
  coordonnée unique — largeur minimale ~18 %), `Automatic`.

Vérifié : inset modifie le rail intérieur en virage, `RemoveAndRedistribute`
réduit les pénétrations, split ajoute des points décalés (staggered ≠ ligne
centrale ; jitter déterministe), taper réduit la largeur au bout sans l'annuler
(SVG `tests/golden/auto-satin/lot3-*.svg` : effilé 5,00 → 0,91 mm).

## Sous-couches et compensation (Lot 4)

*État : Présent · Testé numériquement · Validé visuellement (SVG).* Toutes
désactivées par défaut, éditables (inspecteur) et persistées (`.osp`).

**Modèle de passes** (§4) : chaque commande de la séquence porte une `StitchPass`
(`Underlay`, `TopStitch`, `Travel`, `Lock`, `Manual`) — non sérialisée (la
séquence est régénérée), qui permet d'**identifier, filtrer et analyser** les
passes séparément. Les sous-couches sont émises **avant** la couche supérieure.

- **Center walk** : point droit sur la médiane (retrait aux extrémités).
- **Edge walk** : deux chemins internes rentrés des rails (`underlay_edge_inset`).
- **Zigzag underlay** : satin léger (largeur réduite, pas plus grand).
- Ordre : **center → edge → zigzag → satin** (recommandé).

**Compensation** (§11), appliquée à la géométrie des paires avant génération :

- **Pull latérale asymétrique** : décalage par côté = base symétrique
  (`pull_compensation`) + fixe gauche/droite (`pull_left`/`pull_right`) +
  proportionnel à la largeur, borné (`pull_max`).
- **Push longitudinale** : `push_start`/`push_end` étendent (ou rétractent) la
  colonne aux extrémités le long de l'axe.

**Correctif de revue — rétraction bornée.** Contrairement à la compensation
pull (bornée par `pull_max`), `push_start`/`push_end` n'avaient **aucune
borne** : une rétraction excessive (`push` très négatif, p. ex. une valeur
saisie par erreur en mm au lieu de µm) faisait passer le premier (ou dernier)
fil de la colonne **de l'autre côté** de son voisin, inversant leur ordre le
long de l'axe — un point auto-croisé visible en tout début/fin de colonne, la
sous-couche `mids`/`cumMid` étant elle-même calculée **après** ce décalage
(§ sous-couches ci-dessus, potentiellement corrompue en cascade). Corrigé :
une rétraction ne dépasse désormais jamais la station voisine (borne dérivée,
pas un seuil arbitraire — la même logique que l'exclusion des rails à
l'ancrage des jonctions plus haut). Une extension (push positif) reste
volontairement non bornée : elle éloigne le fil sans jamais croiser un autre
point. Vérifié : une rétraction demandée de −50 mm sur une colonne de 1 mm de
densité reste proche de son point d'origine (`tests/unit/stitch/test_satin.cpp`).

Vérifié : center/edge/zigzag = 4 passes distinctes ordonnées, pull élargit **un
seul côté** (asymétrique), push étend le bout, déterminisme, aller-retour `.osp`
(SVG `tests/golden/auto-satin/lot4-*.svg` : sous-couches en vert).

**Défaut trouvé en usage réel (2026-08-13)** — sous-couche centrale à la
densité du zigzag principal au lieu de `underlay_spacing` : sur un satin
**avec barreaux** (`fill_satin_columns`, auto-satin ou satin manuel avec
barreaux par défaut — le chemin réellement emprunté par la quasi-totalité des
satins de l'application), la sous-couche centrale reprenait simplement le
milieu (`mids`) de **chaque fil** du zigzag principal, lui-même espacé à
`density` (souvent 0,4 mm) — au lieu d'être ré-échantillonnée à
`underlay_spacing` (2 mm par défaut). `underlay_spacing` existe et est
correctement utilisé par `fill_satin` (satin manuel/legacy, sans barreaux) ;
`fill_satin_columns` l'ignorait silencieusement en réutilisant `mids` tel
quel. Conséquence concrète : des points de sous-couche de 0,3-0,4 mm au lieu
de ~2 mm, systématiquement signalés `point-court` par l'analyse (risque de
casse du fil et de sur-densité) — et un nombre de points de sous-couche
inutilement élevé (5x plus que nécessaire à densité 0,4 mm). Corrigé en
ré-échantillonnant `mids`/`cumMid` (déjà calculés pour `keepEnd`) à
`underlay_spacing` via `point_at` (même primitive que le reste du fichier),
sur l'intervalle `[retract, totalMid - retract]` — bornes identiques à
l'ancien filtre par indice `keepEnd`. Vérifié :
`tests/unit/stitch/test_satin.cpp` (colonne de 20 mm, densité 0,4 mm,
`underlay_spacing` 2 mm → ~10 points de sous-couche, tous espacés de plus de
0,5 mm — pas ~50 points à 0,4 mm comme avant le correctif).

Reste (lots suivants) : tatami avancé (Lot 7). Voir
`docs/stitch-feature-gap-audit.md`.

## Entrée/sortie et points de fixation (Lot 5)

*État : Présent · Testé numériquement · Validé visuellement (SVG).* Éditables
(inspecteur) et persistés (`.osp`).

**Points d'entrée/sortie** (§12) : `entry_point` et `exit_point` (optionnels)
orientent la couture. Le satin est **retourné** si son extrémité de départ est
plus proche du point de sortie que du point d'entrée (coût = somme des distances
extrémités↔points) — jamais de réordonnancement partiel, seulement le sens. Sans
point, l'orientation issue du générateur est conservée.

**Points de fixation** (`SatinLock`, émis en passe `Lock` uniquement) : ancrent
le fil au **début** et à la **fin** de l'objet, jamais par sous-passe (un lock au
départ, un à l'arrivée). Chaque bout se règle indépendamment
(`lock_start`/`lock_end`), avec longueur (`lock_length`) et nombre de passages
(`lock_passes`) communs.

- **`None`** : aucun point de fixation.
- **`BackAndForth`** : aller-retour court le long du premier/dernier point.
- **`Triangle`** : petit triangle d'ancrage.
- **`MicroZigzag`** : micro-zigzag progressant dans l'axe de couture.

Toutes les formes sont **bornées** (`lock_length`, défaut 0,8 mm) et ancrées à
l'extrémité exacte du satin (continuité : pas de saut parasite grâce à
l'enchaînement de passes à position identique).

**Correctif de revue — borne réelle, pas seulement nominale.** `lock_length`
n'était en réalité **jamais comparée** à la distance disponible : `toward`
(le point voisin qui donne la direction du lock) est le point du rail
**opposé** — donc la largeur locale du barreau, pas un point lointain le long
de la couture. Sur une colonne fine (largeur < `lock_length`, cas courant
pour du texte fin ou un petit motif), le lock piquait **hors de la matière
déjà cousue**, dans du tissu vierge, sans qu'aucune borne ne l'en empêche.
Corrigé : la longueur effective du lock ne dépasse désormais jamais la
distance réelle vers `toward` (repli sur la longueur demandée uniquement
dans le cas dégénéré où `toward == anchor`, sans référence géométrique
fiable). Vérifié : sur une colonne de 0,3 mm de large avec `lock_length` par
défaut (0,8 mm), tous les points du lock restent dans la largeur réelle,
quel que soit le type (`tests/unit/stitch/test_satin.cpp`).

Vérifié : `None` → vide ; les autres progressent dans l'axe de couture et restent
bornés ; le point d'entrée fait démarrer la couture à la bonne extrémité ; locks
en passe `Lock`, exactement deux groupes (début/fin) ; aller-retour `.osp` des
champs Lot 5 (SVG `tests/golden/auto-satin/lot5-lock-*.svg` : fixations en rouge).

## Routage multi-colonnes (Lot 6)

*État : Présent · Testé numériquement · Validé visuellement (SVG).* Automatique
à la génération ; aucun réglage persisté.

Une forme décomposée (Y, T, croix…) devient **plusieurs colonnes satin** de même
couleur et même source. Sans routage, elles seraient cousues dans l'ordre du
document, avec de longs sauts. §13 les ordonne et les oriente ensemble
(`route_columns`) :

- **Ordre** : une jonction explicite commune et géométriquement admissible
  prime sur une proximité fortuite ; à égalité, glouton plus proche voisin
  depuis la position courante de l'aiguille, puis amélioration **2-opt**.
  Déterministe.
- **Orientation** : pour un ordre donné, le sens de chaque colonne est résolu
  **exactement** par programmation dynamique sur ses deux extrémités : maximum
  de liaisons par jonction, puis distance minimale
  (l'orientation choisie est imposée à `generate_satin` via entrée/sortie).
- **Liaisons** : une transition **justifiée par une jonction commune validée**
  tolère jusqu'à `underpath_max` (défaut 8 mm) en **trajet caché** (passe
  `Travel`, running stitch — pas de coupe) ; **sans** jonction, seul un
  quasi-contact (`underpath_max_without_junction`, défaut 1,5 mm — bien plus
  strict) l'autorise. Au-delà de la borne applicable, la liaison reste un
  **saut**. Minimise les coupes et les déplacements à découvert.

Une jonction déclarée mais séparée de plus de `underpath_max` est traitée comme
incohérente et n'influence ni l'ordre ni le type de liaison. Cette garde évite
qu'un `.osp` altéré force un trajet caché arbitraire. Limite actuelle : le trajet
entre deux sections reste un segment échantillonné ; il ne suit pas encore le
centre d'une branche déjà cousue lors d'un retour vers une jonction.

**Correctif « auto-satin béton » (suite)** : `route_columns` ne regardait la
jonction que pour l'ORDRE et l'ORIENTATION ; le TYPE de liaison (trajet caché ou
saut) ne dépendait que de la distance, sans jamais vérifier qu'elle était
justifiée par cette même jonction. Deux colonnes **sans aucun lien
topologique** mais distantes de 5 à 8 mm — deux lettres rapprochées, une forme
en C dont les deux bouts se frôlent sans être reliés — étaient donc cousues en
trajet caché à travers un espace dont rien ne garantissait qu'il était couvert
de tissu. Corrigé : le type de liaison distingue désormais explicitement les
deux cas (jonction validée vs proximité seule), chacun avec sa propre borne.
Une jonction reste géométriquement anchrée exactement (§ ancrage des jonctions
ci-dessus), donc digne de confiance jusqu'à 8 mm ; une simple proximité, sans
cette garantie, ne l'est que jusqu'à 1,5 mm.

Le groupe routé est **contigu** et limité aux colonnes auto (porteuses de
barreaux) de couleur et source identiques : l'ordre inter-groupes et le reste du
document sont préservés. Un satin manuel isolé n'est pas réordonné.

**Correctif de revue — le point de décision doit être le point réellement
cousu.** `column_endpoints` (extrémités représentatives d'une colonne pour le
routage) utilisait le milieu **brut** des barreaux d'about, alors que la
génération réelle (`fill_satin_columns`) peut **décaler** ces mêmes extrémités
via `push_start`/`push_end` (§ sous-couches et compensation, Lot 4) avant de
coudre. La décision Underpath/saut se fondait donc sur un point différent de
celui effectivement cousu : un écart évalué juste sous le seuil pouvait, une
fois le décalage réel appliqué, le dépasser (trajet caché accordé à travers un
espace non garanti couvert — précisément le défaut visé par le correctif
« auto-satin béton (suite) » ci-dessus, réintroduit par un chemin différent),
ou inversement imposer un saut évitable. Corrigé : `column_endpoints`
reproduit désormais le même décalage (et la même borne de rétraction, § Lot 4)
que celui réellement appliqué à la génération. Vérifié : deux colonnes dont
l'écart **brut** entre barreaux (900 µm, sous le seuil sans jonction de
1,5 mm) aurait autorisé un trajet caché, mais dont l'écart **réel** une fois
`push_end` (rétraction de 700 µm) appliqué dépasse ce seuil (1,6 mm),
produisent désormais un saut — pas un trajet caché injustifié
(`tests/unit/stitch/test_routing.cpp`).

Vérifié : liste vide → plan vide ; une colonne → liaison de départ, aucun saut ;
réordonnancement minimisant le déplacement ; orientation par l'extrémité proche ;
liaison longue → saut, liaison courte → trajet caché ; **liaison proche (5 mm)
SANS jonction commune → désormais un saut** (défaut corrigé) ; la même liaison
justifiée par une jonction reste un trajet caché ; un quasi-contact (1 mm) sans
jonction reste toléré ; à la génération, un groupe adjacent n'émet qu'un saut
initial (le reste cousu), un groupe éloigné **ou sans jonction commune**
conserve ses sauts (SVG `tests/golden/auto-satin/lot6-route-*.svg` : trajets
cachés en bleu, sauts en rouge pointillé).

Limite : le trajet caché est un segment **direct** (échantillonné en points
cousus) ; il n'est garanti *sous* la broderie que pour des colonnes reliées par
une jonction (ou en quasi-contact). Un routage suivant réellement la matière
viendra avec le tatami avancé (Lot 7).

## Satin Coverage Analyzer : mesurer objectivement la surface couverte (2026-08-13)

*État : Présent (`satin_coverage::analyze_satin_coverage`) · Testé numériquement
(7 cas géométriques à résultat connu) · Observateur indépendant, n'influence
encore aucune décision du générateur.*

### Origine

L'audit des ruptures de ruban (§ *Saut plutôt qu'un point continu...* et
*Seuil angle/distance...* ci-dessus) et le repli tatami sur branche rejetée
(§ précédente) partagent un point aveugle commun : aucun des deux ne répond,
de façon indépendante et vérifiable, à la question « les colonnes générées
couvrent-elles réellement l'intégralité de la forme d'origine ? ». Les
validations existantes portent sur la cohérence des rails, du squelette, des
largeurs ou des jonctions — jamais sur une comparaison de SURFACE entre la
région source et ce que les colonnes balaient effectivement. Un squelette
valide, des sections toutes construites sans refus, et pourtant une zone
entière peut rester sans le moindre point : rien dans les validations
structurelles précédentes ne le détecte directement.

### Principe : comparer deux surfaces, jamais une heuristique de squelette

`satin_coverage::analyze_satin_coverage(target, columns, config)`
(`libs/satin_coverage/`, nouvelle bibliothèque, dépend uniquement de `core`,
`geometry`, `stitch_generation` — jamais de `auto_satin` ni `document`, pour
rester un **observateur totalement indépendant du générateur**, utilisable
depuis un test synthétique aussi bien que depuis `autodigitize`) calcule :

1. pour chaque colonne, la suite ordonnée de stations (Lᵢ, Rᵢ) via
   `stitch_generation::satin_stations` (nouvelle fonction publique, extraite
   sans changement de comportement de la correspondance ladder déjà utilisée
   par `fill_satin_columns` — cf. *Correction de l'appariement* plus haut) :
   la géométrie STRUCTURELLE des rails/barreaux, jamais les points de couture
   finaux (compensation pull, split-stitch, terminaisons), qui répondent à un
   besoin de couture et non à la question « les rails couvrent-ils la forme
   d'origine ? ». Une rupture de ruban (`SatinStation::jump_before`, § audit
   lettres/seuil angle-distance ci-dessus) coupe la colonne : aucun
   quadrilatère de couverture ne relie deux stations de part et d'autre d'un
   saut — le même mécanisme qui empêche un point cousu disproportionné
   empêche aussi un quadrilatère de couverture artificiel ;
2. chaque intervalle entre deux stations consécutives devient un quadrilatère
   (Lᵢ, Rᵢ, Rᵢ₊₁, Lᵢ₊₁), décomposé en DEUX TRIANGLES (diagonale Lᵢ-Rᵢ₊₁) —
   robuste à un quadrilatère non convexe, et surtout : un garde-fou défensif
   (`segments_cross_strict` sur Lᵢ-Rᵢ vs Lᵢ₊₁-Rᵢ₊₁) exclut et COMPTE tout
   intervalle où les deux rails se croiseraient, plutôt que de laisser un
   quadrilatère dégénéré s'ajouter silencieusement à l'union — l'analyseur ne
   fait jamais confiance aveuglément à l'invariant anti-croisement de
   l'appariement amont, même si celui-ci est déjà testé séparément ;
3. tous les triangles de toutes les colonnes sont réunis par une union
   booléenne NonZero (`geometry::union_nonzero`) → `C`. Chaque triangle est
   explicitement réorienté CCW avant l'union : `union_nonzero`, contrairement
   à `intersect_polygons`/`difference_polygons` (ajoutés par ce lot, voir plus
   bas), ne renormalise pas l'orientation d'entrée — deux triangles
   chevauchants d'orientations opposées s'annuleraient localement sous
   NonZero, créant un trou parasite qui masquerait précisément le genre de
   défaut que cet outil doit révéler (piège identifié dès la conception, pas
   trouvé après coup) ;
4. `C` est comparé à la région cible `P` (`geometry::PathSet`, trous compris)
   par intersection/différence booléennes NonZero, trous compris DES DEUX
   CÔTÉS (`geometry::intersect_polygons`/`difference_polygons`, nouvelles
   primitives de `libs/geometry` — contrairement à `subtract_polygons`
   existant, dont les `cutouts` sont de simples contours sans trou, ces deux
   nouvelles fonctions gèrent le cas d'une poche non couverte elle-même
   entourée de couverture de tous côtés, c'est-à-dire un TROU dans `C`) :
   `covered = aire(P ∩ C)`, `missing = aire(P \ C)`, `outside = aire(C \ P)`.

### Composantes manquantes et profondeur des trous

Chaque composante connexe de `missing` est déjà un élément distinct du
`vector<PathSet>` renvoyé par `difference_polygons` (issu directement du
`PolyTree64` de Clipper2) : aucun algorithme de composantes connexes séparé
n'est nécessaire. Pour chacune (`MissingRegion`) : aire, part de la cible,
centroïde/bbox (barycentre des sommets), et un `max_gap_radius_mm` — le rayon
du plus grand disque inscrit, obtenu par **recherche binaire d'érosions
successives** (`geometry::inset_path_set`, déjà présent, déjà testé) jusqu'à
disparition de la région, plutôt qu'un raster + transformée de distance
OpenCV : précision continue, aucune dépendance nouvelle, et cette bibliothèque
reste sans dépendance OpenCV. Distingue une frange fine de plusieurs mm² le
long d'un bord (rayon petit, peu grave) d'une poche ronde de même aire en
plein milieu (rayon significatif, vrai défaut).

Une **couverture du cœur** (`core_coverage_ratio`) complète la couverture
brute : `P` est érodé de `boundary_tolerance_mm` (0,1 mm par défaut) avant de
recalculer le manquant — absorbe les approximations de discrétisation le long
du bord sans masquer une vraie poche interne. Sur une forme trop fine pour
survivre à cette érosion, repli documenté sur la couverture brute plutôt
qu'une division par zéro.

### Rapport et seuils explicites

`SatinCoverageReport` (aires cible/couverte/manquante/hors-forme, ratios brut
et cœur, régions manquantes triées par aire décroissante, rayon de trou
maximal, `passed`, message texte diagnostic prêt à logger — jamais un simple
« couverture insuffisante », toujours les chiffres et la raison précise du
refus) et `SatinCoverageConfig` (tous les seuils : couverture brute/cœur
minimales, aire/rayon de trou maximaux, ratio hors-forme maximal, tolérance
de bord, résolution de la recherche de rayon — valeurs par défaut
raisonnables, explicitement PAS des constantes universelles du métier,
ajustables sans toucher au code de l'analyseur).

### Vérifié

Sept cas géométriques à résultat connu (`tests/unit/satin_coverage/test_coverage.cpp`,
43 assertions) : rectangle entièrement couvert (~100 %, PASS) ; rectangle
couvert à moitié (~50 %, FAIL, une seule région manquante de l'aire attendue) ;
trou de la forme source (anneau tuilé par quatre colonnes) jamais compté comme
manquant ; vraie poche non couverte entourée de matière (FAIL, rayon de trou
mesuré conforme au rectangle de la poche à 0,05 mm près) ; débordement hors
cible (`outside_area` > 0, cible elle-même toujours entièrement couverte) ;
deux colonnes qui se chevauchent (l'union fait foi, aucun double comptage) ;
et surtout **`trident`** (jonction concave asymétrique à 3 branches inégales,
forme historiquement problématique pour Auto-Satin, cf. audits ci-dessus) :
couverture complète (toutes branches) 88,1 %, plus grande zone manquante
18,0 mm² (le noyau de jonction résiduel déjà documenté § *Optimisation globale
des bridges...* — un résidu CONNU, pas un défaut de cet audit) ; en retirant
la branche PRINCIPALE (simulant un rejet amont), couverture 9,4 %, plus grande
zone manquante 157,8 mm² — démonstration que l'analyseur distingue nettement
« toutes les branches présentes » de « une branche absente », par une mesure
de surface et non un décompte de branches/stations traitées. Suite complète
(514 cas ctest) sans régression, Debug et Release, y compris la suite
`stitch`/`auto_satin`/`autodigitize` complète après l'extraction de
`satin_stations` (comportement bit-à-bit identique à l'ancien
`fill_satin_columns`).

**Portée actuelle et limites assumées** : observateur pur, n'influence encore
aucune décision de génération. Pas de second mode « couverture des points
finaux » (§16 de la demande d'origine). `degenerate_interval_count` reste à 0
sur toutes les fixtures testées à ce jour (l'invariant anti-croisement amont
tient) ; le garde-fou existe pour le jour où ce ne sera plus le cas plutôt que
pour un défaut déjà observé.

### Non-régression sur le corpus de formes historiques

*État : Présent (`tests/unit/auto_satin/test_coverage_regression.cpp`).*

Photographie la couverture géométrique actuelle de dix formes du corpus
`auto_satin::shapes` (`rectangle`, `capsule`, `ribbon`, `s`, `y`, `t`,
`cross`, `h`, `ring`, `trident` — `circle`/`tiny`/`notch`/`pinch` exclus,
testés ailleurs pour leur comportement de refus, pas pour leur couverture) :
un plancher de couverture brute par forme, mesuré en calibrant ce test puis
abaissé de quelques points de marge — un vrai plancher de non-régression,
**pas** un objectif de qualité (les résidus de noyau de jonction sur
`y`/`t`/`cross`/`h`/`trident`, § *Optimisation globale des bridges...* et §
*Séparation StableBranchEnd/JunctionSeparator...* plus haut, sont un fait déjà
documenté, pas un défaut que ce test cherche à faire disparaître). Sans
surprise, `rectangle`/`ring` sont quasi parfaits (96 %/99,99 %) ; les formes à
jonction se situent entre 85,8 % (`cross`) et 88,7 % (`t`).

`wide` (rectangle délibéré 100 × 20 mm, `shapes.cpp` : « un vrai cas trop
large pour satin ») refuse entièrement dès l'analyse de satinabilité
(`Unsuitable`, `has_wide_area` : sa largeur de 20 mm dépasse `max_satin_width`,
9 mm par défaut, `satinability.cpp:76`) — **comportement voulu par
construction**, pas un défaut. Exclue du corpus de ce test pour la même
raison que `circle`/`tiny`/`notch`/`pinch`.

### Diagnostic « wide » (2026-08-13) : confirmation, pas de défaut trouvé

*Investigation demandée explicitement pour vérifier l'hypothèse ci-dessus.*
Trace complète : `evaluate_satinability` (`satinability.cpp:76`) calcule
`maxWidthUm` à partir de la transformée de distance du raster de la région
(le rayon maximal du disque inscrit, doublé) ; pour `wide` (100 × 20 mm),
cette largeur maximale est bien ~20 mm, très au-delà de `max_satin_width`
(9 mm, `SatinColumnsParameters::analysis.thresholds`) — `has_wide_area` passe
vrai, `status` devient `Unsuitable`, message « Zone trop large pour un satin
(envisagez un tatami). », et `build_satin_columns` s'arrête avant toute
construction de rail (`satin_column.cpp:2977`, refus immédiat sur statut
`Unsuitable`). Aucune trace d'un défaut de squelette, de section transversale
ou de jonction : le refus intervient AVANT que le pipeline géométrique ne
s'exécute, sur un seuil de configuration simple et correctement appliqué.
**Conclusion : `wide` fonctionne exactement comme conçu** (rediriger une
forme trop large vers un remplissage tatami, cf. § *Colonne trop large* plus
haut) ; la note précédente (« surprenant, piste non investiguée ») provenait
d'une lecture incomplète de `shapes.cpp` avant d'avoir vérifié le seuil
réellement en cause — corrigée ici plutôt que laissée en l'état.

### Diagnostic « trident »/pixel_size (2026-08-13) : pas de perte de couverture réelle, fragilité Legacy documentée

*Investigation demandée explicitement, en plusieurs passes (deux hypothèses
de correctif tentées et invalidées par la mesure avant la conclusion
ci-dessous — aucune des deux n'a été committée).*

**Symptôme observé** (`openstitch-cli auto-satin-debug --shape trident`,
mode Legacy, `--satin-geometry=legacy`) : à `pixel_size = 0,05 mm` (défaut
CLI), la branche latérale de `trident` échoue («&nbsp;colonne refusée : saut
de largeur incohérent entre stations finales #1/2&nbsp;»), ce qui fait
échouer la validation de jonction («&nbsp;jonction 1 incomplète, 2/3 branches
disponibles&nbsp;») et refuse **toute la région**. À `pixel_size = 0,1 mm`
(convention des fixtures de test), la même forme réussit (88,1 % de
couverture).

**Deux hypothèses testées, toutes deux invalidées par instrumentation
directe** (dump des largeurs de station réelles, `OS_DEBUG_STATIONS`,
retiré avant commit) :

1. *Pointe effilée mal exemptée près du bout OUVERT.* Correctif tenté :
   n'appliquer le contrôle de saut de largeur qu'au tiers médian de l'axe
   (mêmes bornes que `representative_station_width`). **Invalidé** : la
   branche fautive ne compte que 5 stations après amputation de jonction, un
   tiers médian trop étroit pour exempter l'intervalle fautif — aucun
   changement observé après correctif.
2. *Amputation de jonction qui s'arrête trop tôt faute de palier stable.*
   Correctif tenté : étendre `trim_unstable_junction_tail` pour continuer
   d'amputer tant que la frontière reste incohérente avec sa voisine
   immédiate (même seuil que la validation séparée). **Invalidé** :
   l'intervalle fautif (stations #1/#2, largeurs 881 µm puis 4393 µm) se
   situe près du bout **OUVERT**, pas du bout de jonction — `trim_unstable_
   junction_tail` n'amputant QUE côté jonction par construction, aucune
   amputation supplémentaire ne pouvait l'atteindre. Widths réelles observées
   sur cette branche : 807,5 → 881,1 → **4393,0** → 7606,2 → 9423,7 µm — un
   saut brutal et isolé juste après la pointe, puis une remontée globalement
   cohérente vers la confluence.

**Cause probable** (non creusée plus loin, cf. portée ci-dessous) : la
station à 4393 µm correspond à la station d'axe #23, signalée ailleurs comme
« interpolée » (échec isolé de `cross_section` comblé par interpolation
linéaire, § *Génération partielle sur formes concaves*). Sur cette branche
courte et proche d'une confluence très asymétrique, la section transversale
calculée depuis la seule tangente locale peut basculer brutalement de
« mesure de cette branche seule » à « balayage de la branche voisine bien
plus large », dès la station suivant la pointe — un phénomène de bord
plausible pour une géométrie aussi contrastée, mais dont le mécanisme exact
dans `cross_section` n'a pas été tracé en détail.

**Conclusion — pas de correctif nécessaire, car pas de perte de couverture
réelle.** Relecture de `libs/autodigitize/src/autodigitize.cpp` :

1. `autodigitize.cpp` utilise le mode **`Parametric`** par défaut
   (`geometry_mode = SatinGeometryMode::Parametric`, ligne 189), jamais
   `Legacy` — alors que le CLI `auto-satin-debug` testé ci-dessus utilise
   `Legacy` par défaut (`--satin-geometry=legacy`). Le symptôme observé n'a
   donc jamais été observé dans le chemin réellement emprunté par la
   numérisation automatique.
2. Même le mécanisme de refus en cascade (« jonction incohérente ») qui
   transforme un échec de branche isolé en refus de LA RÉGION ENTIÈRE est
   spécifique à `Legacy` : le mode `Parametric` n'a « aucune ancre centrale
   commune, aucun sommet de bissectrice... » (§ *Jonctions : recouvrement
   local, sans ancre* plus haut) — un échec de branche y resterait
   individuel, sans faire échouer les deux autres.
3. Et si malgré tout `build_satin_columns` refusait la totalité (`columns` ET
   `parametric_columns` vides), `autodigitize.cpp` (ligne 300-315) retombe
   automatiquement sur un remplissage **tatami de la région entière** dès que
   `sectionCount == 0` — aucune zone sans point, juste un changement de type
   de point (satin → tatami).

Trois filets indépendants (mode par défaut différent de celui testé,
refus non cascadé en mode Parametric, repli tatami région entière en dernier
recours) protègent donc la couverture livrée à l'utilisateur, même dans le
pire des cas où cette fragilité de construction de colonne Legacy se
manifeste. **Rien à corriger côté couverture** ; la fragilité elle-même
(refus d'une branche courte proche d'une confluence très asymétrique, à
certaines résolutions de raster, en mode Legacy) reste une piste
d'amélioration future légitime de robustesse — pas urgente, et hors du
périmètre de cet audit de couverture.

### Balayage du corpus de formes (mode × pixel_size) : deux défauts réels trouvés et corrigés (2026-08-13)

*État : Présent, corrigé.* `geometry::inset_path_set` (`libs/geometry/src/offset.cpp`)
et le câblage `--coverage-svg` du CLI (`apps/cli/main.cpp`).

Utilisation directe de l'analyseur pour balayer les 15 formes du corpus
`auto_satin::shapes`, en Legacy ET Parametric, à `pixel_size` 0,05 et 0,1 mm
(60 exécutions, `openstitch-cli auto-satin-debug --coverage-svg`) — pas
encore automatisé en test, exploration manuelle guidée par les chiffres bruts.
Deux défauts RÉELS trouvés, tous deux corrigés séance tenante, vérifiés sans
régression (517 cas ctest, Debug+Release) :

1. **`geometry::inset_path_set` ne réoriente pas les trous avant Clipper2**
   (contrairement à `boolean.cpp`, qui le fait déjà pour `subtract_polygons`
   et pour `intersect_polygons`/`difference_polygons` ajoutés par ce lot).
   `InflatePaths` offsette chaque contour par rapport à SA PROPRE
   orientation : un trou de même orientation que son extérieur (au lieu de
   l'opposée) grandit ou rétrécit à l'envers lors d'une érosion. Repéré sur
   `ring` (`shapes.cpp`, dont le trou et l'extérieur sont générés par le même
   parcours d'angle croissant de `circle()`) : couverture brute correcte
   (99,99 %, les opérations d'union/différence QUE cet audit a ajoutées se
   réorientent déjà correctement) mais **couverture du cœur mesurée à
   71,18 %** au lieu d'un ~100 % attendu — rien d'autre dans le pipeline
   Auto-Satin n'étant sensible à l'orientation d'un trou, ce défaut latent
   était invisible avant que `core_coverage_ratio` (qui appelle
   `inset_path_set` sur la région cible) ne l'expose. Corrigé par le même
   motif `oriented_as` que `boolean.cpp` (dupliqué localement, ADR-005) ;
   `shapes.cpp` corrigé en complément (trou de `ring` réorienté à la
   construction) pour que la fixture soit correcte par construction, pas
   seulement tolérée par une réorientation défensive en aval. Nouveau test
   dédié (`tests/unit/geometry/test_offset.cpp`, anneau carré dont le trou
   partage délibérément l'orientation de l'extérieur) vérifiant l'aire nette
   après érosion. Après correctif : `ring` couverture cœur 100,00 %, PASSED.
2. **Le câblage `--coverage-svg` du CLI lisait `parametric_columns` sur le
   seul indicateur `--satin-geometry` demandé**, pas sur la liste
   RÉELLEMENT peuplée par `build_satin_columns` — alors que certaines formes
   (anneaux, cas refusés en Parametric) retombent automatiquement sur
   `columns` (Legacy) À L'INTÉRIEUR de `build_satin_columns` même quand
   Parametric est demandé (§ *Objets satin paramétriques* plus haut).
   Symptôme : `ring --satin-geometry=parametric` rapportait 0 colonne, 0 %
   de couverture, alors que des colonnes existaient bel et bien (côté
   `columns`, jamais lu). Corrigé en testant `!parametric_columns.empty()`
   plutôt que l'indicateur demandé — même motif que `autodigitize.cpp`
   (`useParametric`, déjà correct). Bug de câblage CLI, jamais de défaut
   Auto-Satin lui-même ; le bloc pré-existant de génération du SVG
   `--output-svg` (`parametric_to_svg`) partage la même faiblesse mais n'a
   pas été touché ici (hors périmètre de cet audit, à corriger séparément).

**Piste non investiguée, potentiellement plus significative que les deux
ci-dessus** : `notch` (bande à encoche en V profonde) montre un écart
systématique et notable entre modes — couverture brute **~86-87 % en
Legacy contre ~77-78 % en Parametric**, alors que Parametric est le mode
utilisé par défaut dans `autodigitize.cpp` (contrairement au cas `trident`
ci-dessus, aucun filet ne compense ici puisque Parametric produit bien une
colonne, juste avec une couverture dégradée). Zone manquante la plus grande
mesurée jusqu'à 39,4 mm² (22 % de la cible) selon la résolution de raster.
Hypothèse de départ, non vérifiée : l'ajustement Bézier à paires structurantes
éparses (`select_structural_indices`/`fit_both_rails`) capturerait moins
fidèlement une encoche concave profonde que l'échantillonnage dense de
`Legacy`. À investiguer en profondeur dans une prochaine session (tracer
`fit_both_rails`/l'erreur d'ajustement autour de l'encoche, comme fait ici
pour `trident`/pixel_size) avant toute tentative de correctif.

### Diagnostic sur image réelle (`tentabrode.png`) : le repli tatami ne protège pas toutes les régions (2026-08-13)

*État : Présent, diagnostic seul (aucun correctif) — test permanent*
`TEST_CASE("DIAGNOSTIC TEMPORAIRE couverture satin (tentabrode)")`
(`tests/integration/test_pipeline.cpp`), toujours en échec (`CHECK(false)`),
même convention que les diagnostics GISTRE existants.

Applique l'analyseur à la sortie réelle d'`autodigitize::auto_digitize` sur
`tests/fixtures/tentabrode.png` (pas une forme synthétique du corpus), en
regroupant par `source_region` (`document::VectorObject::source_region`) pour
combiner chaque vecteur satin avec son éventuel repli tatami — le filet décrit
plus haut (§ *Repli tatami sur une branche auto-satin rejetée*) ne se déclenche
QUE sur le signal structurel `network.debug.graph.edges.size() > sectionCount`
(branche entière rejetée), jamais sur une couverture partielle d'une branche
par ailleurs acceptée.

Sur les 14 régions satin-portantes de cette image :

- **Couverture satin seule (sans repli), agrégée sur toute l'image : 21,3 %.**
  Ce chiffre seul est trompeur — il ignore le filet tatami — mais confirme que
  l'écart entre colonnes générées et surface cible n'est pas anecdotique sur
  une image réelle.
- **Couverture réelle (satin + repli tatami combiné par région), agrégée :
  97,3 %.** Le filet comble donc l'essentiel de l'écart, comme conçu.
- **Mais 9 des 14 régions restent sous le seuil de 99,5 % même après
  combinaison**, dont deux sévèrement et **sans aucun repli** (le signal
  structurel qui déclenche le filet n'a pas été franchi) : un vecteur à
  **46,6 %** et un autre à **59,3 %** de couverture réelle.

Ce résultat corrobore et QUANTIFIE, sur une image réelle, la même catégorie de
défaut que la piste `notch`/Parametric non investiguée ci-dessus (écart de
couverture sur une branche acceptée, pas un rejet structurel) : le filet
tatami actuel protège contre le cas « branche entièrement refusée » mais pas
contre le cas « branche acceptée avec une géométrie de colonnes qui ne couvre
pas fidèlement sa région », qui semble être la situation la plus courante en
pratique sur des formes réelles bruitées. C'est le constat central qui motive
la refonte d'architecture décrite ci-dessous (§ *Décomposition guidée par
squelette*) : plutôt que d'élargir encore le filet de repli, traiter la
décomposition d'une région branchée en sous-régions satinables comme une étape
de planification à part entière, en amont du générateur actuel.

**Suite (2026-08-14)** : ce constat a depuis motivé le plan SGSD en entier
(§ ci-dessous, 9 phases livrées) puis son branchement en production dans
`autodigitize.cpp` (§ *Intégration production*, tout en bas de ce chapitre).
Ce même diagnostic, réexécuté après le branchement, mesure une couverture
réelle agrégée de **98,9 %** (contre 97,3 % avant) — un gain net, mais plus
modeste et plus mitigé région par région que sur le corpus synthétique propre
(§ *Outil CLI `sgsd-debug`*, gains de +4,6 à +7,4 points) : sur cette image
réelle bruitée, SGSD s'appuie plus souvent sur le filet tatami plutôt que sur
une couverture satin propre, plutôt que d'améliorer la couverture satin
elle-même comme sur les formes synthétiques. Détails dans la section
d'intégration.

### Visualisation de debug (`coverage_to_svg`)

*État : Présent · Câblé dans `openstitch-cli auto-satin-debug --coverage-svg`.*

`satin_coverage::coverage_to_svg(target, columns, report)` superpose, mêmes
conventions que `auto_satin::debug_export` (millimètres, Y inversé) : la
couverture en vert translucide, les zones manquantes en rouge (une par
composante connexe, `fill-rule="evenodd"` pour respecter leurs propres
trous), le débordement en orange, le contour de la cible en gris, et pour
chaque colonne ses deux rails (bleu/orange) et ses stations structurelles
(points — rouges aux stations atteintes par un saut, cf.
`SatinStation::jump_before`). Un commentaire d'en-tête résume le rapport en
texte (aires, ratios, nombre de régions manquantes), lisible sans rendu
graphique, plus une ligne par région manquante (aire, part de la cible, rayon
de trou, centroïde).

`openstitch-cli auto-satin-debug --shape <forme> --coverage-svg <fichier>`
calcule la couverture des colonnes réellement construites (Legacy ou
Parametric selon `--satin-geometry`) et écrit à la fois le diagnostic texte
sur la sortie standard et ce SVG. Vérifié en conditions réelles sur `trident` :
à la résolution de raster par défaut (0,05 mm/px), le mode Legacy REFUSE
entièrement la forme (« jonction 1 incomplète, 2/3 branches disponibles ») —
le SVG rend alors 100 % de la cible en rouge, cohérent avec zéro colonne
produite ; à 0,1 mm/px, 88,14 % de couverture avec quatre composantes
manquantes (la plus grande, 18,05 mm², est le noyau de jonction déjà
documenté). Cette sensibilité de `trident` à la résolution de raster en mode
Legacy n'était pas documentée avant cet outil ; investiguée en profondeur
ci-dessous (§ *Diagnostic « trident »/pixel_size*) — conclusion : sans impact
réel sur la couverture livrée à l'utilisateur, grâce aux filets déjà en place
en amont de ce chemin CLI brut.

Testé (`tests/unit/satin_coverage/test_coverage.cpp`) : SVG bien formé
(`<svg>`…`</svg>`), couleurs de remplissage vert/rouge et rails bleu/orange
effectivement présents pour un cas de couverture partielle connu.

## Décomposition guidée par squelette (SGSD) : planification globale au-dessus de l'Auto-Satin (2026-08-13)

### Motivation : une forme = une colonne est une hypothèse trop restrictive

*État : En cours — phase 1 sur 9 livrée (planification topologique pure,
aucune génération de géométrie).*

`build_satin_columns` (§ *Colonnes automatiques par squelette* plus haut)
traite déjà une région branchée en construisant une colonne par arête du
squelette, mais TOUJOURS par rapport au contour ORIGINAL non découpé : les
sections transversales de chaque branche sont mesurées contre la même
`geometry::PathSet` entière, jamais contre une sous-région dédiée. Les
jonctions sont donc résolues a posteriori par des heuristiques locales
(`trim_unstable_junction_tail`, `StableBranchEnd`/`JunctionSeparator` en
Legacy, recouvrement borné en Parametric) qui amputent ou recouvrent, mais ne
peuvent jamais réellement replanifier la forme. Le diagnostic `tentabrode.png`
ci-dessus montre l'impact réel de cette limite : des régions acceptées (pas
rejetées) dont la couverture reste significativement incomplète, sans qu'aucun
filet ne s'en aperçoive.

L'objectif de la SGSD (*Skeleton-Guided Satin Decomposition*) est d'introduire
un étage de PLANIFICATION avant l'Auto-Satin existant, qui devient un solveur
LOCAL : découper une région branchée en un petit nombre de sous-régions
simples (chacune proche d'un chemin squelette `endpoint — endpoint`, sans
jonction interne), construire une colonne satin par sous-région avec le
générateur actuel INCHANGÉ, mesurer la couverture de chaque sous-région et de
l'assemblage avec `satin_coverage` (déjà générateur-agnostique, § plus haut),
puis fusionner/router. L'Auto-Satin existant n'est ni supprimé ni modifié : il
est réutilisé tel quel comme générateur d'une région simple, et comme oracle
de qualité pour comparer des découpages candidats.

Déploiement en 9 phases, chacune testable et commitée séparément, sans jamais
toucher au générateur de rails existant avant que la décomposition elle-même
soit validée :

1. **Graphe de squelette + appariement de branches (diagnostic seul).**
2. **Décomposition du graphe en `SatinPath`** (chemins topologiques maximaux)
   — livrée avec la phase 1, § *Phase 1* ci-dessous.
3. **Génération de candidats de coupe + découpage réel du polygone en
   `SatinRegion`.**
4. **`SatinabilityAnalyzer`** (la région candidate est-elle satinable ?) —
   livrée, § *Phase 4* ci-dessous.
5. **Auto-Satin par région + Coverage Analyzer comme oracle de sélection** —
   livrée, § *Phase 5* ci-dessous.
6. **Recherche à faisceau (*beam search*) sur les découpages candidats** —
   livrée (portée réduite à une décision de coupe à la fois, § *Phase 6*
   ci-dessous), aucune recherche combinatoire multi-jonctions.
7. **Passe de fusion (*merge*) post-découpage pour minimiser le nombre de
   segments** — livrée (une seule passe, pas de fusion en cascade, § *Phase 7*
   ci-dessous).
8. **Recouvrements (*overlaps*) entre régions adjacentes + génération de
   géométrie de couture** — livrée (paires directement adjacentes
   uniquement, § *Phase 8* ci-dessous).
9. **Routage multi-colonnes (continuité directe / travel / jump / trim)** —
   livrée, pont vers le moteur `stitch_generation` existant (§ *Phase 9*
   ci-dessous), toutes les phases du plan sont désormais couvertes.

### Phase 1 : réutilisation du `SkeletonGraph` existant + appariement de branches (`libs/satin_planning`)

*État : Présent, testé, aucune régression.*
`libs/satin_planning/include/openstitch/satin_planning/branch_pairing.hpp` +
`src/branch_pairing.cpp` (nouvelle bibliothèque, ne dépend que de
`openstitch::core` et `openstitch::auto_satin` — jamais l'inverse, la
couche `auto_satin` reste indépendante de la planification).

Le graphe de squelette voulu par la SGSD (nœuds typés `Endpoint`/`Junction`,
arêtes portant une centerline et des rayons locaux) EXISTAIT DÉJÀ presque
intégralement avant cette session :
`auto_satin::SkeletonGraph`/`SkeletonNode`/`SkeletonEdge`
(`libs/auto_satin/include/openstitch/auto_satin/skeleton_graph.hpp`),
construit par `build_skeleton_graph` et élagué par `prune_graph`
(`graph_cleanup.hpp`), tous deux déjà exposés via
`auto_satin::analyze_region(region, params).debug.graph` (graphe élagué,
déterministe). La phase 1 ne réimplémente donc RIEN de cette partie — elle
consomme directement ce graphe existant. Ce qui manquait réellement : une
façon de décider, à chaque jonction, quelles branches se prolongent
naturellement l'une l'autre plutôt que de traiter chaque arête indépendamment.

**Coût de continuation** (`continuation_cost`, `ContinuationCostWeights` —
poids `angle=1.0`, `width=0.6`, `curvature=0.4`, tout centralisé, aucun
coefficient dispersé) entre deux arêtes incidentes à une même jonction :

- `angle_cost` = `(1 + cos θ) / 2` où `θ` est l'angle entre les tangentes
  SORTANTES des deux branches (moyenne pondérée par longueur sur une fenêtre
  de `tangent_window_um` = 1,5 mm depuis la jonction, cohérent avec
  `GraphCleanupParameters::minimum_branch_length`) : 0 pour une continuation
  en ligne droite (tangentes opposées), 1 pour un repli sur soi-même.
- `width_cost` = `|log(rayonA / rayonB)|` (rayon local moyen sur la même
  fenêtre) — différence RELATIVE plutôt qu'absolue, pour qu'une transition
  4,1 mm→4,0 mm coûte presque rien alors qu'une transition 1 mm→8 mm coûte
  cher.
- `curvature_cost` = stabilité de la tangente sur la fenêtre (écart entre le
  premier et le dernier segment échantillonné) — pénalise une branche qui
  tourne déjà fortement près de la jonction.

**Résolution d'une jonction** (`pair_branches_at_junction`) : toutes les
paires d'arêtes incidentes sont testées (`C(degré, 2)` candidats, triés par
coût croissant) et la moins coûteuse devient la continuation principale
(`selected_pair`) ; les autres arêtes restent `detached` — chacune devient
l'extrémité d'un `SatinPath` secondaire. Pour un degré 3 (T, Y), c'est un choix
entre 3 appariements. Pour un degré ≥ 4 (croix), stratégie délibérément
simple : une seule continuation principale, toutes les autres branches
détachées individuellement — les appariements multiples simultanés (ex.
`A↔C` ET `B↔D`) sont reportés à une phase ultérieure car ils peuvent produire
des colonnes qui se croisent géométriquement au centre de la jonction, ce que
la phase 1 (aucune géométrie générée) ne peut pas encore vérifier.

**Décomposition complète** (`decompose_into_paths`) : parcourt tous les nœuds
`Junction`, construit la carte des continuations retenues, puis assemble des
`SatinPath` maximaux en suivant les appariements de proche en proche —
partition EXACTE des arêtes du graphe (chaque arête apparaît dans exactement
un chemin, vérifié par test sur tout le corpus de formes). Un pont
Jonction-Jonction (le cas `h`, § plus haut) qui continue naturellement aux
DEUX bouts fusionne les deux montants et le pont en un seul chemin, exactement
la même intuition que la conversion pont→colonne déjà en place côté
générateur. `format_decomposition_report` produit un rendu texte structuré
(jonction par jonction, candidats avec leurs coûts, sélection, chemins
résultants) pour le debug — aucun `fprintf` direct dans la bibliothèque.

Aucune géométrie n'est générée à cette phase : ni découpage de polygone, ni
appel à `build_satin_columns`. C'est une étape de planification topologique
pure, décorrélée du générateur, exactement comme demandé.

**Testé** (`tests/unit/satin_planning/test_branch_pairing.cpp`, 12 cas) :

- Cas synthétique fait main (jonction en T à trois branches, coûts calculés à
  la main) vérifiant numériquement les trois formules de coût.
- Formes réelles du corpus `auto_satin::shapes` passées par le VRAI pipeline
  de rasterisation/squelettisation (`analyze_region`) : `rectangle` (0
  jonction, 1 chemin), `t` (1 jonction degré 3, 2 chemins), `cross` (1
  jonction degré 4, 1 continuation + 2 détachées, 3 chemins), `h` (2
  jonctions, le pont détaché aux deux bouts confirmé par introspection du
  graphe, 3 chemins), `trident` (1 jonction degré 3, 2 chemins).
- Propriété de partition (chaque arête dans exactement un chemin) vérifiée
  génériquement sur 12 formes du corpus.
- Rendu `format_decomposition_report` non vide et contenant les marqueurs
  attendus.

### Phase 3 : candidats de coupe + découpage réel du polygone (`libs/satin_planning/region_split`)

*État : Présent, testé, aucune régression — v1 purement géométrique (pas
encore d'oracle Auto-Satin, cf. phase 5).*
`libs/satin_planning/include/openstitch/satin_planning/region_split.hpp` +
`src/region_split.cpp`.

Cette phase transforme chaque `SatinPath` (chemin topologique, phase 1) en un
véritable sous-polygone (`SatinRegion`), en réutilisant tel quel l'outil de
coupe manuelle déjà existant (`geometry::cut_path_set`, § *Ligne de coupe
manuelle* plus haut) plutôt que d'écrire un nouveau moteur de découpe — la
seule brique manquante était de choisir AUTOMATIQUEMENT où et dans quelle
direction couper.

**Un point important sur `cut_path_set`** : ce n'est jamais une entaille
locale — la coupe est toujours prolongée en une ligne complète qui traverse
toute la boîte englobante de la région, quels que soient les points fournis
(pensé pour un geste utilisateur qui vise la jonction sans forcément atteindre
les bords exacts). Un candidat de coupe automatique doit donc être validé
géométriquement avant d'être accepté, pas seulement calculé : la ligne peut en
principe traverser une zone sans rapport si la forme n'est pas localement
simple près de la jonction.

**Recherche de candidats** (`generate_cut_candidates`) : pour une branche
détachée (jonction + arête, directement issues de `JunctionPairingReport::detached`),
balaie des distances croissantes depuis la jonction
(`search_min_um`=300&nbsp;µm à `search_max_um`=1500&nbsp;µm par pas de
150&nbsp;µm, §11 spec SGSD — jamais exactement au pixel de jonction). À
chaque distance, calcule le point et la tangente locale sur la centerline,
construit la ligne de coupe selon la normale, et appelle `cut_path_set`.
Rejette immédiatement (§13 spec SGSD, sous-ensemble géométrique — l'oracle
Auto-Satin complet est phase 5)&nbsp;:

- un résultat qui n'a pas EXACTEMENT 2 morceaux (ligne qui a traversé une zone
  sans rapport) ;
- un fragment plus petit que `min_piece_area_mm2` (0,3&nbsp;mm² par défaut).

Le premier candidat valide (le plus proche de la jonction) est retenu — un
choix délibérément simple pour cette v1 géométrique pure ; la sélection par
score global (§13 complet, oracle de couverture) est reportée à la phase 5/6,
une fois `SatinabilityAnalyzer` et l'intégration Auto-Satin par région en
place.

**Découpage complet** (`split_region`) : traite chaque événement de
détachement (une jonction, une arête de son `detached`) dans un ordre
déterministe (jonction puis arête croissantes), en localisant à chaque fois
le morceau COURANT du pool qui contient le point de jonction (test
point-dans-polygone par ray casting, implémenté localement — les chemins
manipulés ici sont toujours polygonaux, jamais des courbes de contrôle) avant
d'y appliquer la coupe retenue. Le morceau découpé est remplacé par les deux
résultants dans le pool. **Aucun traitement spécial n'est nécessaire pour une
branche à deux bouts de jonction** (le pont d'un « H ») : le second événement
de détachement retrouve naturellement, dans le pool, le morceau laissé par le
premier — la même mécanique générique s'applique. Assignation finale : chaque
`SatinPath` reçoit le morceau du pool qui contient un point sonde intérieur à
son propre tracé (un nœud strictement interne au chemin s'il y en a un, sinon
le milieu de ses deux extrémités — jamais un point exactement sur une coupe).
Une branche qu'aucune coupe valide ne sépare reste fusionnée avec son morceau
parent, reportée dans `unresolved_paths` plutôt que silencieusement ignorée.

**Testé** (`tests/unit/satin_planning/test_region_split.cpp`, 4 cas) contre le
VRAI pipeline de rasterisation/squelettisation, pas de fixtures synthétiques
faites main pour cette phase — la géométrie réelle du contour est indispensable
ici (contrairement à la phase 1, purement topologique) :

- `rectangle` (0 jonction) : aucune coupe tentée, la région ressort inchangée.
- `t` : une coupe à la distance minimale testée (300&nbsp;µm) isole le pied
  (100,44&nbsp;mm²) de la barre (238,84&nbsp;mm²) sur les 9 candidats testés,
  tous valides et croissants avec la distance — confirme que le balayage se
  comporte de façon monotone et prévisible.
- Propriété générale sur `t`, `y`, `cross`, `h`, `trident` : **tous les
  chemins de ces cinq formes sont intégralement résolus** (`unresolved_paths`
  vide dans les cinq cas), y compris `h` (les deux coupes successives du pont
  fonctionnent sans logique dédiée) et `cross` (les deux branches détachées
  de l'unique jonction degré 4 sont isolées l'une après l'autre du même
  morceau restant). Aire cumulée des régions résolues toujours inférieure à
  l'aire d'origine (une coupe ne peut que retirer une fine bande, jamais en
  ajouter), `path_index` assignés uniques.
- Rendu `format_region_split_report` non vide et contenant les marqueurs
  attendus.

Aucune géométrie satin n'est générée à cette phase non plus — c'est un
découpage de polygone pur, décorrélé du générateur.

**Mise à jour (phase 4, voir ci-dessous) : la validation purement géométrique
ci-dessus s'est révélée insuffisante et a été renforcée**, pas remplacée —
`generate_cut_candidates` intègre désormais un garde-fou de satinabilité
(§ *Phase 4*) qui a directement corrigé un défaut réel trouvé sur `t`, `y` et
`cross` : une coupe jugée valide par les seuls critères géométriques
(exactement 2 morceaux, aucun fragment trop petit) pouvait en réalité trancher
AUSSI la branche voisine près d'une confluence où plusieurs branches se
chevauchent géométriquement, laissant une jonction résiduelle bien réelle
dans le morceau censé être isolé.

### Phase 4 : `SatinabilityAnalyzer` — et un défaut réel trouvé et corrigé dans la phase 3 (`libs/satin_planning/region_satinability`)

*État : Présent, testé, aucune régression.*
`libs/satin_planning/include/openstitch/satin_planning/region_satinability.hpp`
et `src/region_satinability.cpp`.

**Bonne surprise, même schéma qu'aux phases précédentes** : la spec SGSD (§14)
demande de « créer une vraie fonction `analyzeSatinability` » examinant le
nombre de jonctions/extrémités du squelette, la largeur, la variation de
largeur, etc. — exactement ce que `auto_satin::evaluate_satinability` /
`auto_satin::analyze_region` font déjà (§ *Analyse de satinabilité* plus
haut). Rien à réimplémenter : `check_region_satinability(region, params)`
fait simplement tourner le VRAI pipeline existant (rasterisation → distance →
squelette → graphe → `evaluate_satinability`) sur une `SatinRegion` déjà
découpée, exactement comme le ferait `build_satin_columns` en interne, et
classe le verdict `ready_for_generation` selon que le statut résultant est
`Suitable`/`SuitableWithWarnings`. `check_all_regions` applique ça à tout un
`RegionSplitReport` (phase 3), en reportant aussi automatiquement dans
`not_ready` les chemins jamais isolés (`unresolved_paths`) — pas de verdict
sans région, mais pas d'omission silencieuse non plus.

**Défaut réel trouvé en testant bout-en-bout (décompose + découpe + vérifie)
sur le corpus branché** : chaque `SatinRegion` fraîchement découpée à la
phase 3 était réanalysée isolément, et le résultat était systématiquement
`RequiresDecomposition` (une jonction résiduelle) pour `t`, `y`, `cross` ET le
pont d'un « H » — jamais `Suitable` comme attendu pour une branche qui vient
d'être proprement détachée. Diagnostic en trois temps (instrumentation
temporaire, retirée une fois la cause confirmée, même méthode que l'audit
`trident`/pixel_size) :

1. **D'abord écarté : artefact de rasterisation.** Un balayage de
   `pixel_size` de 50 à 6,25&nbsp;µm sur la région coupable ne change RIEN au
   résultat (`junctions=1` à toutes les résolutions) — élimine l'hypothèse
   d'un escalier de pixellisation au bord de la coupe (contrairement au cas
   `trident`/pixel_size documenté plus haut, qui LUI dépendait bien de la
   résolution).
2. **Cause confirmée : la coupe par défaut (300–1500&nbsp;µm de la jonction)
   tombe encore dans la zone où les empreintes de deux branches voisines se
   chevauchent.** Sur `t`, la branche du pied (2,5&nbsp;mm de demi-largeur)
   est testée à des distances qui restent À L'INTÉRIEUR de l'emprise en X de
   la barre horizontale (elles se croisent exactement à la jonction) : la
   ligne de coupe, bien que géométriquement valide au sens « exactement 2
   morceaux, aucun fragment trop petit », tranche EN RÉALITÉ un peu de la
   barre en même temps que le pied, laissant un résidu détectable comme une
   vraie troisième branche. Balayage direct de la distance de coupe
   (300&nbsp;µm à 7&nbsp;mm) : le morceau isolé reste branché
   (`RequiresDecomposition`) jusqu'à 2000&nbsp;µm inclus, et devient
   proprement `Suitable` (0 jonction) à partir de 2600&nbsp;µm — la marge par
   défaut de la phase 3 (max 1500&nbsp;µm) n'atteignait jamais cette
   distance.
3. **Corrigé** : `CutCandidateParams` élargit la plage de recherche par
   défaut (`search_max_um` 1500→4000&nbsp;µm, `search_step_um`
   150→300&nbsp;µm) ET `generate_cut_candidates` ajoute un garde-fou —
   quand le bout distal de la branche détachée est une VRAIE extrémité (pas
   une autre jonction), le morceau isolé par chaque candidat est réanalysé
   avec `auto_satin::analyze_region` et le candidat est rejeté si une
   jonction résiduelle subsiste, avant même de le proposer comme sélection.
   Le cas d'un bout de jonction (le pont d'un « H », § plus haut) est
   délibérément EXCLU de ce garde-fou : ce chemin a besoin de DEUX coupes
   successives, et le vérifier après la première le rejetterait à tort — il
   est encore légitimement branché à ce stade-là. Documenté comme limite
   connue plutôt que « corrigé » : une validation correcte du pont
   demanderait de ne réappliquer le garde-fou qu'après la DERNIÈRE coupe
   d'un chemin à deux bouts de jonction, une information que
   `generate_cut_candidates` (qui ne traite qu'un événement de détachement à
   la fois, sans mémoire du chemin complet) n'a pas.

**Vérifié après correctif** (`tests/unit/satin_planning/test_region_satinability.cpp`,
5 cas) :

- `rectangle` : déjà simple, prête sans découpe.
- `t`, `y`, `cross` (branches détachées se terminant toutes par une vraie
  extrémité) : **100&nbsp;% des régions ressortent propres**
  (`junction_count == 0`, `ready_for_generation`) — le défaut ci-dessus est
  bien corrigé pour ces trois formes.
- `h` : les deux montants (jamais coupés qu'à une seule extrémité chacun)
  ressortent propres ; le pont (les deux bouts sur une jonction) reste
  honnêtement classé `not_ready` — limite connue, pas un échec silencieux.
- `trident` : la branche latérale, étroite et courte, peut ne trouver AUCUNE
  distance de coupe qui échappe complètement à l'emprise de sa voisine dans
  la plage testée — le garde-fou rejette alors TOUTES les distances
  candidates plutôt que d'accepter une coupe défectueuse, et `split_region`
  reporte honnêtement le chemin en `unresolved_paths` plutôt que de produire
  une région silencieusement fausse. Vérifié : quand une région EST résolue,
  elle est toujours effectivement propre (`junction_count == 0`).

Le coût de ce garde-fou est un `analyze_region` complet (rasterisation +
squelettisation) par candidat testé sur une branche à extrémité réelle — pas
gratuit, mais borné (13 candidats maximum par branche avec les paramètres par
défaut) et seulement pendant la planification, jamais pendant la génération
de points elle-même.

### Phase 5 : Auto-Satin réel par région + Coverage Analyzer comme oracle complet (`libs/satin_planning/region_oracle`)

*État : Présent, testé, aucune régression.*
`libs/satin_planning/include/openstitch/satin_planning/region_oracle.hpp` et
`src/region_oracle.cpp`.

Contrairement à la phase 4 (qui ne vérifie que le STATUT de satinabilité
avant toute génération), cette phase construit réellement les colonnes satin
sur chaque `SatinRegion` (`auto_satin::build_satin_columns`, mode
`Parametric` pour reproduire le comportement de production
d'`autodigitize.cpp` — repli automatique vers `Legacy` déjà géré en interne)
puis mesure la couverture obtenue avec `satin_coverage::analyze_satin_coverage`
— exactement l'oracle demandé par la spec SGSD (§15) : « la preuve finale
reste, est-ce que l'Auto-Satin généré couvre réellement correctement la
région ? ». `satin_coverage` reste totalement indépendant du décomposeur (ne
connaît que des rails/barreaux génériques, jamais un type `auto_satin` ou
`satin_planning`) — même garantie qu'à sa création (§ *Satin Coverage
Analyzer* plus haut).

`evaluate_region_generation(region, genParams, coverageConfig, density)`
convertit la sortie de `build_satin_columns` (`parametric_columns` si non
vide, sinon `columns` — même sélection que `autodigitize.cpp`/le CLI, même
défaut corrigé cette session, § *Balayage du corpus de formes*) en
`satin_coverage::SatinColumnInput`, puis appelle l'analyseur.
`evaluate_decomposition_generation` l'applique à tout un `RegionSplitReport`
et agrège une couverture globale (aire couverte / aire cible sur toutes les
régions).

**Résultats mesurés sur le corpus branché** (mode Parametric, seuils par
défaut de `satin_coverage`, dont `min_core_coverage = 99,5 %`) :

- `t`, `y`, `cross` : chaque région (toutes propres depuis le correctif
  phase 4) atteint **97–99 % de couverture brute/cœur** — cohérent avec la
  limite déjà documentée des résidus de noyau de jonction/bouts (§ *Vérifié*,
  section Satin Coverage Analyzer) : aucune de ces régions ne franchit le
  seuil strict de 99,5 % (`passed = false` partout), mais ce n'est PAS un
  défaut nouveau — c'est la même limite connue de l'Auto-Satin actuel,
  simplement mesurée ici région par région plutôt que sur la forme entière.
- `h` : les deux montants (jamais coupés qu'à une seule extrémité chacun,
  propres dès la phase 4) couvrent aussi **~98 %** — mais **le pont (encore
  branché après découpe, `not_ready` en phase 4) chute à ~70 %** de
  couverture. L'oracle phase 5 confirme AVEC DES CHIFFRES ce que la phase 4
  ne pouvait que signaler qualitativement (statut `RequiresDecomposition`) :
  un écart net et mesurable, pas juste un statut binaire.
- `trident` : la branche isolée avec succès couvre ~98 % ; la branche non
  résolue (§ phase 4, aucune coupe n'échappe à sa voisine) reste
  honnêtement absente du rapport de couverture plutôt que représentée par un
  chiffre inventé.

Ce résultat borne précisément le périmètre encore à couvrir par les phases
suivantes : la phase 6 (recherche à faisceau) pourra comparer plusieurs
découpages candidats en utilisant CET oracle comme fonction de score ; la
phase 7 (fusion) pourra détecter qu'une paire de régions adjacentes aux
couvertures individuellement bonnes redeviendrait encore meilleure fusionnée
(ou, pour le pont du H, qu'une meilleure position de coupe/fusion est
nécessaire avant que sa couverture ne devienne acceptable) ; aucune des deux
n'est encore implémentée à ce stade.

**Testé** (`tests/unit/satin_planning/test_region_oracle.cpp`, 4 cas) :

- `rectangle` : couverture > 90 % sans aucune décomposition.
- Boucle complète sur `t`, `y`, `cross`, `h`, `trident` : chaque région
  effectivement construite produit un rapport de couverture exploitable
  (aire cible non nulle), que le seuil strict soit franchi ou non.
- `h` dédié : vérifie numériquement que le pont couvre nettement moins bien
  (< 85 %) que le meilleur montant (> 95 %) — non-régression directe sur la
  découverte ci-dessus.
- Rendu `format_generation_report` non vide et contenant les marqueurs
  attendus.

### Phase 6 : recherche à faisceau guidée par l'oracle (`libs/satin_planning/beam_search`)

*État : Présent, testé, aucune régression — portée réduite à une décision de
coupe à la fois (voir plus bas).*
`libs/satin_planning/include/openstitch/satin_planning/beam_search.hpp` et
`src/beam_search.cpp`.

Jusqu'ici, `split_region` retenait toujours le premier candidat
géométriquement/topologiquement valide (le plus proche de la jonction,
§ *Phase 3/4*) — un choix arbitraire parmi plusieurs qui passaient déjà les
garde-fous. La phase 6 remplace ce choix par une vraie décision de qualité,
en utilisant l'oracle de la phase 5 pour ARBITRER entre plusieurs candidats
plutôt que d'en accepter un au hasard.

**Portée volontairement réduite** par rapport à la spec (§16) : une recherche
à faisceau complète explorerait des combinaisons de coupes sur PLUSIEURS
jonctions simultanément (la spec avertit elle-même du risque d'explosion
combinatoire). Cette phase se limite à une recherche locale, une décision de
coupe à la fois — un vrai `beamWidth` (candidats évalués, meilleur retenu),
mais appliqué indépendamment à chaque événement de détachement plutôt qu'à
l'arbre complet des décompositions possibles. Une recherche multi-jonctions
arborescente reste un travail futur, explicitement hors périmètre ici.

**Mécanisme** : `region_split.hpp` gagne un point d'injection,
`CutCandidateSelector` (`std::function<optional<size_t>(PathSet, vector<CutCandidate>)>`),
stocké dans `CutCandidateParams::selector` — vide par défaut (comportement
historique inchangé, aucune régression pour les appelants existants). Ce
point d'injection permet à `beam_search` de brancher une stratégie de
sélection SANS que `region_split.hpp`/`.cpp` (qui reste un découpeur de
polygone pur) n'acquière de dépendance vers `region_oracle.hpp` — c'est
`beam_search` qui dépend des deux, jamais l'inverse, la même discipline de
couches que partout ailleurs dans `libs/satin_planning`.

`OracleGuidedSelector` (`operator()` compatible `CutCandidateSelector`, à
injecter via `std::ref`) matérialise, pour chaque événement de détachement,
jusqu'à `beam_width` candidats déjà valides (les plus proches de la jonction
d'abord — le pré-filtrage géométrique/satinabilité de la phase 3/4
s'applique toujours en amont, ce sélecteur ne peut jamais choisir un
candidat que ces garde-fous ont déjà rejeté), construit réellement des
colonnes satin sur chacun et mesure sa couverture (oracle phase 5 complet),
puis retient celui dont la couverture brute est la meilleure. Chaque décision
est journalisée (`decisions()`) pour le debug.

**Résultat mesuré sur le pont du « H »** (le cas le plus dégradé identifié en
phase 5, ~70 % de couverture) : avec `beam_width = 3` et mode `Parametric`,
sa couverture passe de **69,9 % à 92,3 %** — un gain net de plus de
20 points, obtenu SANS modifier le générateur de rails ni la logique de
découpage elle-même, seulement en arbitrant, parmi des positions de coupe
déjà valides, laquelle produit réellement le meilleur résultat une fois
générée. Les deux montants (déjà propres à ~98 %) restent globalement stables
(97,6 % et 98,4 %, les positions de coupe ayant légèrement bougé en
conséquence).

**Coût** : jusqu'à `beam_width` générations + mesures complètes PAR
événement de détachement, en plus des analyses de satinabilité déjà faites
par `generate_cut_candidates` — réservé à un usage hors ligne (planification,
CLI de debug, tests), jamais au chemin interactif.

**Testé** (`tests/unit/satin_planning/test_beam_search.cpp`, 4 cas) :

- `t` : résout toujours la branche, journalise une décision (au plus
  `beam_width` candidats évalués).
- Boucle sur `t`, `y`, `cross`, `h`, `trident` : le nombre de régions
  résolues avec le sélecteur guidé par l'oracle n'est jamais inférieur au
  comportement par défaut (le sélecteur ne peut que choisir MIEUX parmi les
  candidats déjà valides, jamais en révéler de nouveaux).
- `h` : deux décisions journalisées (les deux bouts du pont), au plus
  `beam_width` candidats chacune.
- `h`, non-régression numérique dédiée : confirme le gain de couverture du
  pont (< 80 % avant, > 85 % après, écart > 10 points) — verrouille la
  découverte ci-dessus.

### Phase 7 : passe de fusion post-découpage (`libs/satin_planning/merge_pass`)

*État : Présent, testé, aucune régression — une seule passe, pas de fusion en
cascade (voir plus bas).*
`libs/satin_planning/include/openstitch/satin_planning/merge_pass.hpp` et
`src/merge_pass.cpp`, plus une extension de `region_split.hpp`/`.cpp`
(`RegionSplitReport::merge_candidates`, `MergeCandidate`).

**Repérer les candidats de fusion sans reconstruction géométrique
approximative** — c'est le point délicat de cette phase. Une paire de
régions adjacentes pourrait sembler se recombiner par une simple union
Clipper2, mais la bande retirée par chaque coupe (`cut_width`, 20 µm par
défaut) laisserait un interstice entre les deux morceaux : une union
classique ne les refusionnerait PAS en un seul contour extérieur. La
solution retenue évite le problème plutôt que de le contourner&nbsp;:
`split_region` (phase 3) connaît déjà, à l'instant précis de chaque coupe,
la géométrie EXACTE du morceau juste avant qu'elle ne soit appliquée —
c'est littéralement l'union des deux résultats, sans aucun interstice. Il
suffisait de la conserver. `split_region` trace maintenant, pour chaque
coupe réussie, un petit arbre de filiation (quel morceau vient d'où) et
expose `merge_candidates`&nbsp;: une entrée par coupe dont les DEUX
résultats sont restés des feuilles jusqu'à la fin du découpage (jamais
redécoupés par un événement ultérieur — cf. `cross`, où une seule des deux
coupes qualifie, l'autre ayant son « reste » redécoupé ensuite). Chaque
candidat porte directement la géométrie pré-coupe capturée en mémoire, prête
à être réanalysée sans recalcul.

**Décision de fusion** (`evaluate_merge_pass`) : pour chaque candidat,
construit réellement (oracle phase 5) les deux régions séparées ET la région
fusionnée, compare la couverture obtenue (moyenne pondérée par aire des deux
séparées, contre la couverture unique de la version fusionnée), et
recommande la fusion si l'écart ne dépasse pas une tolérance configurable
(`coverage_tolerance`, 2 points par défaut) — un seul segment vaut une
petite perte de couverture, l'inverse (fusionner malgré une dégradation
importante) non.

**Portée volontairement réduite**, même discipline que la phase 6&nbsp;:
chaque candidat est évalué INDÉPENDAMMENT, sans fusion en cascade (une
région fusionnée n'est jamais elle-même retestée contre un troisième
voisin). La spec (§16/§18) avertit explicitement du risque d'explosion
combinatoire d'une passe itérative « jusqu'à stabilité » sur l'ensemble du
graphe de décomposition — reportée à un travail futur.

**Résultat vérifié sur `t`** : la fusion est correctement **rejetée**
(couverture séparée 97,68&nbsp;%, couverture fusionnée 90,32&nbsp;% — la
version fusionnée réexpose exactement la complexité de jonction que la phase
3 avait résolue en coupant, un écart de 7,4 points bien au-delà de la
tolérance). C'est la preuve que la passe ne réduit pas aveuglément le nombre
de segments&nbsp;: elle mesure réellement, via le même oracle qu'ailleurs
dans le plan SGSD, et ne fusionne QUE quand la qualité le justifie.

**Testé** (`tests/unit/satin_planning/test_merge_pass.cpp`, 4 cas) :

- `t` : exactement un candidat de fusion exposé, dont la géométrie fusionnée
  a une aire égale à l'aire d'origine (preuve indirecte qu'aucun interstice
  de coupe ne subsiste — la reconstruction est exacte, pas une union
  approximative).
- `cross` : sur les deux coupes, une seule expose ses deux enfants comme
  feuilles finales (l'autre a son « reste » redécoupé par l'événement
  suivant) — exactement un candidat de fusion, comme attendu de l'arbre de
  décision décrit ci-dessus.
- `t` : décision de fusion exploitable dans les deux sens (le test ne
  préjuge pas du sens de la recommandation, seulement de la cohérence des
  mesures).
- Rendu `format_merge_pass_report` non vide et contenant les marqueurs
  attendus.

### Phase 8 : recouvrements entre régions adjacentes (`libs/satin_planning/overlap`)

*État : Présent, testé, aucune régression — limité aux paires directement
adjacentes (même restriction qu'à la phase 7, voir plus bas).*
`libs/satin_planning/include/openstitch/satin_planning/overlap.hpp` et
`src/overlap.cpp`.

**Le problème** (§19 spec SGSD) : deux régions séparées exactement sur une
ligne de coupe laisseraient, une fois cousues indépendamment, un interstice
physique visible — la bande retirée par `cut_width` (20 µm par défaut).
Il faut une petite extension de chaque région vers l'autre, mais SANS
modifier les régions structurelles utilisées pour toute mesure de couverture
(phases 4 à 7) : une géométrie dédiée à la broderie, distincte.

**Méthode, entièrement construite sur des primitives déjà existantes** —
aucune nouvelle opération géométrique bas niveau n'a été nécessaire.
Dilater une région de `overlap_distance` est un simple appel à
`geometry::inset_path_set` avec un delta NÉGATIF (l'outil existant
d'érosion/dilatation, déjà utilisé pour les sous-couches). Reste à garantir
que l'extension « reste dans la shape originale » (§19) sans reconstruire une
ligne de coupe déplacée : la région dilatée est recadrée
(`geometry::intersect_polygons`) directement dans `MergeCandidate::merged_region`
— la géométrie EXACTE d'avant coupe, déjà capturée sans interstice à la
phase 7. Deux appels à des primitives existantes suffisent donc à produire
une extension géométriquement correcte et bornée.

**Résultat vérifié sur `t`** (`overlap_distance` = 300 µm par défaut) :
chaque région élargie est strictement plus grande que l'originale, jamais
au-delà de la géométrie fusionnée de référence, et surtout — la preuve
centrale de cette phase — **les deux régions élargies se chevauchent
réellement désormais** (aire d'intersection mesurée : 2,95 mm²), là où les
régions structurelles d'origine ne se touchaient pas (séparées par
`cut_width`). L'interstice est fermé.

**Limite connue**, même restriction qu'à la phase 7 et pour la même raison :
ne couvre que les paires DIRECTEMENT adjacentes dont les deux côtés sont
restés des feuilles jusqu'à la fin du découpage
(`RegionSplitReport::merge_candidates`, réutilisé tel quel — c'est déjà
exactement l'ensemble des paires dont la géométrie exacte d'avant coupe est
connue). Une couture plus profonde dans l'arbre de décision (un côté
redécoupé ensuite, ex. le pont d'un « H » vis-à-vis d'un montant) n'a pas
encore de mécanisme de recouvrement — déterminer l'adjacence finale au-delà
d'une seule coupe reste un travail futur. La densité de points dans la zone
de recouvrement (§19 : « ne pas créer une surdensité énorme ») est hors
périmètre de cette phase, purement géométrique — à traiter quand
`stitch_generation` consommera cette géométrie dédiée.

**Testé** (`tests/unit/satin_planning/test_overlap.cpp`, 3 cas) :

- `t` : aire élargie strictement supérieure à l'originale pour les deux
  régions, jamais au-delà de la géométrie fusionnée, ET intersection non
  vide entre les deux régions élargies (l'invariant central : l'interstice
  est bien fermé).
- `cross` : un recouvrement généré par paire directement adjacente, en
  correspondance exacte avec `merge_candidates`.
- Rendu `format_overlap_report` non vide et contenant les marqueurs attendus.

### Phase 9 : routage multi-régions (`libs/satin_planning/region_routing`)

*État : Présent, testé, aucune régression — pont vers le moteur de routage
existant, aucune logique de routage réimplémentée. Toutes les phases du plan
SGSD (1 à 9) sont désormais livrées.*
`libs/satin_planning/include/openstitch/satin_planning/region_routing.hpp` et
`src/region_routing.cpp`.

**Encore une bonne surprise, le schéma qui revient tout au long de ce
chantier** : le moteur de routage que la spec réclame (§20 : continuité
directe / travel run / jump, le trim comme conséquence du choix plutôt qu'une
contrainte imposée au générateur) **existait déjà**, complet et testé —
`stitch_generation::route_columns`/`RoutePlan` (Lot 6, § *Routage
multi-colonnes* plus haut). Son vocabulaire diffère légèrement de celui de la
spec (`ConnectorKind::Underpath` pour un trajet caché plutôt que « travel
run », `Jump` qui porte déjà la coupe — donc le « trim » — dans sa propre
définition) mais couvre exactement le même problème : ordonner et orienter
des colonnes pour minimiser le déplacement, en préférant un trajet caché
quand il est topologiquement justifié, un saut sinon. Rien à réimplémenter :
la phase 9 est un pont, pas un nouveau moteur.

**Le pont** (`route_regions`) construit réellement une colonne satin par
`SatinRegion` résolue (même conversion que l'oracle phase 5), la réduit à ses
deux extrémités (centre des barreaux d'about, `stitch_generation::RouteColumn`)
et confie l'ensemble à `route_columns`.

**Limite connue, documentée plutôt que masquée** : `RouteColumn::start_junction`/
`end_junction` ne sont pas renseignés. Dans le cas normal (une seule région
non décomposée produisant plusieurs colonnes), ces champs portent un
identifiant de jonction PARTAGÉ entre colonnes, ce qui autorise
`route_columns` à valider un trajet caché avec une portée généreuse
(`underpath_max`, 8 mm). Ici, chaque `SatinRegion` est réanalysée
INDÉPENDAMMENT par `build_satin_columns` (son propre appel interne à
`analyze_region`), avec sa PROPRE numérotation locale de jonctions — non
comparable d'une région à l'autre. `route_columns` retombe donc sur son seuil
de quasi-contact le plus strict (`underpath_max_without_junction`, 1,5 mm)
pour toutes les liaisons entre régions SGSD : sûr (jamais de trajet caché
injustifié à travers du vide), mais plus conservateur qu'il ne pourrait
l'être — l'adjacence RÉELLE entre régions est pourtant déjà connue avec
certitude via `RegionSplitReport::merge_candidates` (phase 7). Relier cette
connaissance à la numérotation de jonctions attendue par `route_columns`
reste un travail futur, qui débloquerait des trajets cachés à la portée
normale précisément là où on sait déjà que deux régions étaient adjacentes
avant découpage.

**Testé** (`tests/unit/satin_planning/test_region_routing.cpp`, 3 cas) :

- `rectangle` : une seule région, un seul pas de départ (`ConnectorKind::Start`),
  aucun saut.
- `t` : les deux régions sont routées, le plan contient exactement un pas de
  départ et le reste en trajets cachés/sauts, chaque chemin de la
  décomposition représenté exactement une fois (aucune région omise ni
  dupliquée dans le plan).
- Rendu `format_region_routing_report` non vide et contenant les marqueurs
  attendus.

## Outil CLI `sgsd-debug` : brancher le pipeline complet, mesurer l'effet réel (2026-08-13)

*État : Présent.* `openstitch-cli sgsd-debug --shape <forme> [--pixel-size mm]
[--beam-width n]` (`apps/cli/main.cpp`, `run_sgsd_debug`).

Les 9 phases du plan SGSD n'étaient jusqu'ici exercées que par des tests
unitaires — aucun point d'entrée ne permettait de faire tourner le pipeline
complet sur une forme et de voir, concrètement, si la décomposition change
quoi que ce soit pour un utilisateur. `sgsd-debug` fait exactement ça,
suivant le même modèle que `auto-satin-debug` (outil de diagnostic, aucune
géométrie satin définitive écrite) : `analyze_region` → `decompose_into_paths`
→ `split_region` (avec un `OracleGuidedSelector`, phase 6, actif par défaut à
`--beam-width 3`) → `evaluate_decomposition_generation` (phase 5) →
`evaluate_merge_pass` (phase 7) → `generate_overlaps` (phase 8) →
`route_regions` (phase 9), en imprimant le rapport texte de CHAQUE phase (les
mêmes `format_*` déjà testés unitairement, rien de nouveau à faire confiance
ici) puis une comparaison chiffrée&nbsp;: couverture agrégée du pipeline SGSD
contre un appel direct à `build_satin_columns` sur la forme entière, non
décomposée (l'approche historique).

### Résultat balayé sur tout le corpus de formes

| Forme | SGSD | Direct | Écart |
|---|---|---|---|
| `rectangle`, `capsule`, `ribbon`, `s`, `notch` | = Direct | — | 0 (aucune décomposition nécessaire, comportement identique) |
| `y` | 97,9 % | 92,6 % | **+5,3** |
| `t` | 97,7 % | 90,3 % | **+7,4** |
| `cross` | 97,8 % | 90,6 % | **+7,2** |
| `h` | 94,9 % | 89,5 % | **+5,4** |
| `trident` | 95,1 % | 90,5 % | **+4,6** |
| `wide`, `tiny`, `pinch`, `circle` | refus (identique) | refus | 0 (SGSD hérite fidèlement du refus de `build_satin_columns` par région, aucun faux négatif introduit) |
| `ring` | **0 %** (0 région) | **100 %** | **régression connue, voir ci-dessous** |

Sur toutes les formes BRANCHÉES du corpus historique, la décomposition
apporte un gain de couverture réel et mesurable (+4,6 à +7,4 points) par
rapport à l'appel direct non décomposé — la validation concrète, chiffrée,
que le chantier SGSD visait depuis le début. Sur les formes déjà simples ou
déjà refusées, SGSD se comporte de façon strictement identique à l'existant
: aucune régression silencieuse introduite par la décomposition elle-même.

### Défaut réel trouvé et corrigé : `probe_point` sur un chemin sans nœud interne (`notch`)

En balayant le corpus avec cet outil, `notch` (bande à encoche concave
profonde, § *Diagnostic sur formes concaves* — SANS AUCUNE jonction, un seul
arc de squelette) ressortait à **0 région résolue sur 1** — un chemin
pourtant trivialement résolu (aucune coupe nécessaire) rapporté comme
« jamais isolé ». Cause : `probe_point` (utilisée par `split_region` pour
retrouver, en fin de découpage, quel morceau du pool appartient à quel
`SatinPath`) retombait, faute de nœud interne (un seul arc, donc deux nœuds
seulement), sur le MILIEU DROIT entre les deux extrémités du chemin — une
corde qui sort de la forme dès que le tracé courbe suffisamment autour d'une
concavité profonde, faisant échouer l'assignation d'un chemin par ailleurs
parfaitement valide.

Corrigé en préférant, dans tous les cas, un point pris DIRECTEMENT sur la
centerline de l'arc médian du chemin — toujours intérieur à la forme par
construction (c'est l'axe médian lui-même), quelle que soit la courbure ; le
repli « milieu des extrémités » ne reste qu'un dernier recours théorique.
Vérifié après correctif : `notch` ressort à 76,6 % de couverture, identique à
l'appel direct (aucune décomposition n'était de toute façon nécessaire).
Non-régression dédiée (`tests/unit/satin_planning/test_region_split.cpp`,
« notch -- chemin unique sans jonction résolu malgré une forte courbure ») ;
la propriété générale du corpus a aussi été renforcée pour exiger
`unresolved_paths` vide sur toute forme sans jonction (`s`, `ribbon`, `wide`
ajoutés au balayage général en plus de `notch`).

### Limite réelle découverte, non corrigée : les anneaux (`ring`)

Le balayage a aussi révélé un vrai trou de couverture fonctionnelle du
pipeline SGSD, distinct du défaut ci-dessus (pas un bug de bookkeeping, une
lacune de conception) : **`ring` (anneau) n'est pas décomposé du tout**
(`decompose_into_paths` renvoie zéro chemin) alors que l'appel direct le
gère parfaitement via un chemin spécial dédié
(`build_annular_sections`, § *Colonnes automatiques par squelette*). La
raison structurelle : le squelette d'un anneau est une boucle fermée sans
aucune vraie extrémité (`Endpoint`) ni jonction détectable par les règles
actuelles de classification de `SkeletonGraph` — exactement le même
mécanisme dégénéré déjà identifié pour `circle` lors de l'inspection initiale
du code existant (§ *Première mission*), mais jamais quantifié jusqu'ici.
**Documenté comme limite connue plutôt que masqué** : `sgsd-debug --shape
ring` rapporte honnêtement 0 région et 0 % plutôt qu'un chiffre trompeur.
Traiter la topologie annulaire dans `decompose_into_paths` (détecter un cycle
fermé et le traiter comme un cas spécial, à l'image de
`build_annular_sections` côté générateur) reste un travail futur.

## Intégration production : SGSD dans `autodigitize.cpp` (2026-08-14)

*État : Présent, seul chemin disponible (§ section suivante — le bascule
`AutoOptions::use_sgsd_decomposition` mentionné ci-dessous a depuis été
supprimé).* `libs/autodigitize/src/autodigitize.cpp`
(`try_sgsd_decomposition` à l'origine).

Le CLI `sgsd-debug` (§ ci-dessus) a permis de MESURER le gain SGSD, mais rien
ne l'utilisait encore pour de vrai : `autodigitize.cpp` appelait toujours
`build_satin_columns` directement sur la région entière. Cette étape branche
enfin le pipeline sur le chemin réellement emprunté par l'application
(numérisation automatique depuis une image).

### Où et comment

Sur une région dont le squelette est réellement branché
(`analyze_region(main).debug.graph.junction_count() > 0`), tente d'abord
`decompose_into_paths` → `split_region` (recherche à faisceau active,
`beam_width = 3`) → `build_satin_columns` RÉEL sur chaque `SatinRegion`
résolue. Repli **intégral** sur l'appel direct historique dès que SGSD ne
résout rien (`split.regions` vide — c'est exactement le gate qui protège les
anneaux, § *Limite réelle découverte* ci-dessus : leur squelette n'a pas de
jonction, donc SGSD n'est même pas tenté, et le chemin spécial
`build_annular_sections` reste seul aux commandes). Les deux chemins
(direct et SGSD) convergent ensuite dans le MÊME code d'émission de sections
et le MÊME mécanisme de repli tatami structurel déjà en place — seule la
manière dont les colonnes sont produites diffère, jamais le format de sortie
ni les garanties de couverture.

### Un vrai défaut trouvé en le branchant, corrigé avant d'aller plus loin

Faire tourner la suite de tests existante (`tests/unit/autodigitize`) contre
ce nouveau chemin par défaut a immédiatement révélé un cas réel non couvert
par les tests SGSD précédents (tous basés sur le corpus de formes propres,
jamais sur le pipeline de rejet complet d'`autodigitize`) : quand SGSD isole
une branche localement trop large en sa propre `SatinRegion`, cette
sous-région — n'ayant plus la jonction voisine — n'est plus
`RequiresDecomposition` mais passe par le chemin « colonne unique » de
`build_satin_columns`, qui NE POUSSE PAS le même message « colonne refusee »
que la boucle par arête du chemin direct en cas d'échec. Résultat : le
remplissage de repli comblait bien la zone (aucun trou physique), mais
`AutoResult::warnings` restait complètement VIDE — silence total sur la
raison du repli, brisant la garantie explicite « jamais silencieux » du
contrat documenté sur ce champ. Corrigé en poussant explicitement un message
(incluant `built.refusal` s'il est renseigné) chaque fois qu'une sous-région
SGSD ne produit aucune colonne.

### Résultat mesuré

Sur le CORPUS SYNTHÉTIQUE (formes propres), l'intégration en production
préserve exactement les gains déjà mesurés par `sgsd-debug` (+4,6 à +7,4
points sur les formes branchées, comportement strictement identique aux
formes déjà simples ou refusées).

Sur une IMAGE RÉELLE (`tentabrode.png`, § diagnostic ci-dessus), le même
diagnostic permanent, réexécuté après ce branchement, montre un résultat
positif mais plus mesuré : couverture réelle agrégée (satin + repli tatami)
**98,9 %**, contre 97,3 % avant l'intégration — un gain net, mais SGSD s'y
appuie plus fréquemment sur le filet tatami que sur une couverture satin
directement meilleure, contrairement au corpus synthétique propre. Cause
probable, cohérente avec les limites déjà documentées (`notch`, branches
étroites du `trident`) : les régions vectorisées depuis une vraie image sont
nettement plus bruitées que les formes procédurales du corpus de test, et la
recherche de coupe (phase 3, plage 300–4000&nbsp;µm) échoue plus souvent à
isoler proprement une branche courte ou irrégulière — auquel cas SGSD reporte
honnêtement le chemin en `unresolved_paths` plutôt que de forcer une coupe
défectueuse (§ phase 3/4), et le filet tatami prend le relais. La garantie de
couverture reste intacte (aucune régression, gain net mesuré) ; améliorer la
robustesse de la recherche de coupe sur des squelettes bruités reste un
travail futur.

### Testé

`tests/unit/autodigitize/test_autodigitize.cpp` : à l'introduction (avec
bascule encore présente), le test historique du « réseau en T » (validant la
topologie de jonction partagée du chemin direct) était conservé avec
`use_sgsd_decomposition = false` explicite, à côté d'un nouveau test
couvrant le comportement SGSD sur la même forme (2 sections indépendantes au
lieu de 3, `topology` absent — état déjà documenté comme « colonne
indépendante » dans `document::SatinParams`) ; le test de non-silence sur
une lettre réelle trop large (`tests/unit/autodigitize`, fixture GISTRE)
confirme le correctif ci-dessus. Depuis la suppression du bascule (§ section
suivante), le test « réseau en T » côté direct pur a été retiré ici — cette
garantie reste couverte indépendamment par
`tests/unit/auto_satin/test_columns.cpp`, qui exerce `build_satin_columns`
directement. Suite complète sans régression sur les 4 diagnostics permanents
déjà connus.

## SGSD exclusif : suppression du bascule + intégration UI desktop (2026-08-14)

*État : Présent.* SGSD n'est désormais plus une option activable/désactivable
côté application : `AutoOptions::use_sgsd_decomposition` (§ section
précédente) a été **supprimé** de
`libs/autodigitize/include/openstitch/autodigitize/autodigitize.hpp`. Sur une
région dont le squelette est branché, la décomposition guidée par squelette
est désormais le SEUL chemin emprunté par l'application — plus d'échappatoire
côté `AutoOptions`. L'appel direct historique à `build_satin_columns` sur la
région entière reste utilisé, mais uniquement en INTERNE comme filet de
sécurité structurel (région non branchée dès le départ, ou anneau — squelette
en boucle fermée sans jonction détectable) : jamais une zone laissée sans le
moindre point.

### Point d'entrée unique partagé

Toute la logique auparavant privée à `autodigitize.cpp`
(`try_sgsd_decomposition` + `sections_from_result`) a été extraite en une
fonction publique, `autodigitize::build_satin_sections`, déclarée dans
`autodigitize.hpp` aux côtés de `satin_params_from_column` :

```cpp
[[nodiscard]] SatinBuildReport build_satin_sections(
    const geometry::PathSet& region,
    const auto_satin::SatinColumnsParameters& genParams,
    Micrometers density, Micrometers pullCompensation,
    bool centerUnderlay, Micrometers maxWidth,
    const std::string& warningLabel = {});
```

`SatinBuildReport` regroupe les sections construites (`BuiltSatinSection`,
géométrie + `document::SatinParams`), un indicateur `used_sgsd`, un signal
`structural_gap` (zone potentiellement non couverte, pour un éventuel repli
tatami côté appelant), les avertissements accumulés, l'analyse de
satinabilité de la région ENTIÈRE (`whole_region_report`, toujours calculée
en amont, utile pour un aperçu même quand SGSD décompose ensuite en
sous-régions) et un message de refus le plus pertinent si rien n'a pu être
construit.

Ce point d'entrée est désormais utilisé par LES DEUX consommateurs de satin
automatique de l'application, garantissant les mêmes garanties de couverture
partout plutôt que de dupliquer la logique de décomposition + repli :

- `auto_digitize()` (`libs/autodigitize/src/autodigitize.cpp`), déjà branché
  depuis la section précédente ;
- trois des quatre points d'appel satin manuel de
  `apps/desktop/main_window.cpp` (§ ci-dessous).

### Migration de l'UI desktop

`apps/desktop/main_window.cpp` appelait `auto_satin::build_satin_columns`
directement à quatre endroits. Trois sont migrés vers
`build_satin_sections` :

- **`createSatinObject()`** (« Colonne satin ») : la géométrie des rails ne
  dépend pas de la densité/compensation/sous-couche choisies dans le
  dialogue (uniquement des réglages de remplissage des points, appliqués en
  aval) — `build_satin_sections` est donc appelée UNE SEULE FOIS, avant le
  dialogue, avec les valeurs par défaut de `document::SatinParams`, puis les
  champs `density`/`pull_compensation`/`center_underlay` de chaque section
  sont réécrits avec les valeurs choisies par l'utilisateur une fois le
  dialogue validé — évite de relancer la recherche à faisceau (potentiellement
  coûteuse) une seconde fois pour la même forme. Les avertissements SGSD sont
  désormais remontés via `warnAboutSkippedAutoSatinBranches` (déjà utilisé
  après la segmentation IA), auparavant silencieux sur ce chemin.
- **Outil ligne de coupe** (`createSatinObjectWithCutLine`) : le dialogue
  étant affiché AVANT la boucle sur les morceaux coupés, la densité est déjà
  connue — chaque morceau appelle `build_satin_sections` directement avec les
  valeurs finales. Un morceau ne produisant aucune section reste ignoré
  (comportement inchangé), et les avertissements de tous les morceaux sont
  accumulés puis remontés en une seule fois en fin d'opération.
- **`autoConvertToSatin()`** (aperçu + confirmation avant conversion) :
  l'aperçu de satinabilité (statut, largeurs, nombre de branches) utilise
  désormais `whole_region_report` — l'analyse de la région ENTIÈRE, calculée
  une seule fois en amont même quand SGSD décompose ensuite en plusieurs
  sous-régions — plutôt que `SatinColumnsResult::report`, qui ne portait que
  sur l'appel direct.

**`setStitchType()` (cas 2, conversion de type d'un objet existant) reste
INCHANGÉ**, intentionnellement : cette action exige EXACTEMENT une colonne
unique (modèle « un objet, un type »), un cas explicitement hors du champ de
la décomposition SGSD — commentaire déjà présent dans le code avant ce
chantier. Elle continue d'appeler `build_satin_columns` directement.

### Tests

`tests/unit/autodigitize/test_autodigitize.cpp` : le test « réseau en T »
scindé par bascule (§ section précédente) n'était plus exprimable une fois
`use_sgsd_decomposition` supprimé — la variante « SGSD désactivé » a été
retirée (garantie du moteur direct seul déjà couverte indépendamment par
`tests/unit/auto_satin/test_columns.cpp`), la variante SGSD renommée pour ne
plus référencer un bascule qui n'existe plus. Suite complète (Debug +
Release) sans régression sur les 4 diagnostics permanents déjà connus.
Aucun nouveau test desktop ajouté pour la migration UI : le comportement
géométrique exercé (`build_satin_sections`) est déjà couvert côté
`autodigitize`, et les trois fonctions migrées n'ont pas de suite Qt dédiée
préexistante à étendre.

## Défaut réel : une sous-région SGSD acceptée peut laisser un reliquat massif non couvert (2026-08-14)

*État : Corrigé.* Signalé par une capture d'écran utilisateur montrant une
zone visiblement sans le moindre point (ni satin, ni repli tatami) sur une
grande partie d'une forme réelle (une lettre avec contre-poinçon — un trou
proche d'une jonction de branches).

### Root cause

`build_satin_sections` (§ *Intégration production* ci-dessus) déterminait
`structural_gap` — le signal qui déclenche le remplissage tatami de repli —
à partir de signaux purement STRUCTURELS : un chemin SGSD non isolé
(`unresolved_paths`), ou une sous-région ayant produit **zéro** colonne. Ce
signal ne détecte que l'absence totale de colonne sur une branche — jamais
une colonne **acceptée** (au moins une colonne produite, statut
`SuitableWithWarnings` ou `RequiresDecomposition`) dont la géométrie
n'approxime qu'une fraction de la surface de sa propre sous-région.

Rejoué avec les coordonnées exactes exportées par l'utilisateur
(`tests/unit/satin_planning/test_region_split.cpp`, nouveau test de
régression) : la région (60,8 mm², un trou/boucle + 3 jonctions) se
décompose en 4 chemins SGSD, **tous isolés, tous acceptés** (`regions=4,
non_isoles=0`, chaque sous-région produit au moins une colonne) — succès
structurel complet, donc `structural_gap` restait `false`. Pourtant, la
sous-région contenant la boucle (21,2 mm², topologie proche d'un anneau) est
si mal approximée par un unique ruban satin que le reliquat géométrique réel
(région moins bandes réellement produites, mesuré par
`geometry::subtract_polygons`) atteint **31,5 mm² sur 60,8 mm² (52 %)** —
sans qu'aucun signal structurel n'ait jamais existé pour le détecter. C'est
la même famille de limite que celle déjà mesurée sur `tentabrode.png`
(§ *Intégration production* : « une branche **acceptée** dont la géométrie
de colonne ne couvre pas fidèlement sa région »), mais ici démontrée
**après** décomposition SGSD, pas seulement sur l'appel direct pré-SGSD.

### Correctif

`structural_gap` est désormais calculé une seule fois, à la fin de
`build_satin_sections`, à partir d'une mesure géométrique RÉELLE plutôt que
d'un proxy structurel : `geometry::subtract_polygons(region, bandes des
sections produites)`, avec un seuil mixte fixe **et** proportionnel
(`max(1 mm², 3 % de l'aire totale)`) pour tolérer le reliquat NATUREL d'une
pointe/jonction (quelques mm² même quand tout réussit, § *Intégration
production*) sans le confondre avec un vrai trou structurel, quelle que soit
la taille de la région. Ce calcul généralise et remplace les deux anciens
signaux (arêtes du squelette vs sections produites côté direct ; chemins non
isolés/refusés côté SGSD) : un chemin jamais isolé ou une sous-région
refusée n'ont, par construction, aucune bande dans le calcul, donc leur
surface apparaît déjà dans le reliquat mesuré.

Point de calibration important, trouvé en cours de correctif : la première
version utilisait `shrink_strips_for_cutout` (le même rétrécissement de
0,4 mm par bande que la découpe du remplissage de repli lui-même, pour faire
légèrement déborder le repli DANS la bande satin plutôt que de laisser un
interstice) pour la MESURE du reliquat — ce qui gonflait artificiellement le
reliquat mesuré d'une valeur proportionnelle au périmètre total des bandes,
au point de déclencher un repli même sur le réseau en T et l'anneau fin du
corpus synthétique (couverture déjà mesurée à 97,7 % et 100 % respectivement,
§ *Outil CLI `sgsd-debug`*) — un faux positif immédiat sur les deux tests
existants. Corrigé en mesurant le reliquat sur les bandes à leur taille
RÉELLE, non rétrécies ; le rétrécissement reste réservé, comme avant, à la
découpe du polygone de repli lui-même côté appelant (`auto_digitize`).

### Résultat mesuré

Sur le réseau en T (corpus synthétique, jusqu'ici considéré « sans repli
nécessaire » alors que sa couverture SGSD mesurée était déjà de 97,7 %, pas
100 %) : le reliquat naturel près de l'ancienne jonction est désormais
correctement détecté et comblé par un remplissage tatami — comportement
attendu, test mis à jour en conséquence (`tests/unit/autodigitize/
test_autodigitize.cpp`). Sur l'anneau fin (couverture 100 % mesurée) : aucun
repli ne se déclenche, confirmant l'absence de faux positif sur un cas
réellement complet. Sur la forme utilisateur ayant motivé ce correctif :
31,5 mm² désormais comblés en tatami plutôt que silencieusement absents.

### Tests

- `tests/unit/satin_planning/test_region_split.cpp` — nouveau test
  (« région réelle avec boucle -- SGSD accepte chaque sous-région mais
  laisse un reliquat massif non couvert ») rejouant les coordonnées exactes
  de la forme utilisateur : vérifie le succès structurel complet
  (`regions=4, non_isoles=0`, chaque sous-région produit ≥ 1 colonne) **et**
  le reliquat géométrique réel (> 30 % de l'aire totale) malgré ce succès —
  la preuve que le signal structurel seul est insuffisant.
- `tests/unit/autodigitize/test_autodigitize.cpp` — le test « réseau en T »
  mis à jour pour vérifier explicitement l'apparition du remplissage de
  repli (`result->vectors.size() == 2`, un objet tatami présent) plutôt que
  son absence.
- Suite complète (Debug + Release) sans régression sur les 4 diagnostics
  permanents déjà connus.

## Refonte du contrat satin : le planner récursif `create_satin_plan` (2026-08-14)

*État : Présent.* Changement de paradigme, pas une nouvelle optimisation
locale : jusqu'ici, une région trop complexe pouvait se voir répondre
« pas directement satinable » comme résultat FINAL, avec un repli tatami
silencieux ou une heuristique naïve dégradée en substitut. Le contrat
devient désormais&nbsp;: **une intention SATIN explicite (utilisateur ou
classification automatique) doit toujours déclencher une recherche de
partition satinable, jamais un refus direct** — `RequiresDecomposition`
(et tout statut de satinabilité) redevient une information INTERNE au
planner, jamais une réponse finale à l'utilisateur.

### Le planner : `satin_planning::create_satin_plan`

Nouveau module (`libs/satin_planning/include/openstitch/satin_planning/
satin_plan.hpp` + `src/satin_plan.cpp`), point d'entrée unique désormais
partagé par TOUS les chemins de création satin de l'application
(auto-numérisation, création manuelle, ligne de coupe, conversion de type)
via `autodigitize::build_satin_sections`, qui n'est plus qu'un mince
adaptateur document au-dessus de lui.

```cpp
SatinPlan create_satin_plan(const geometry::PathSet& source,
                            const SatinPlanConfig& config = {});
```

Algorithme, réellement récursif (contrairement à l'ancienne décomposition
SGSD à une seule passe, § sections précédentes) :

1. **Essaie toujours le solveur local d'abord** (`auto_satin::
   build_satin_columns`, inchangé — jamais patché, exactement l'esprit du
   chantier SGSD original) sur la région telle quelle.
2. **Mesure la couverture réellement obtenue** (`satin_coverage::
   analyze_satin_coverage`, le même oracle indépendant que les phases 5 à 7
   de SGSD) — jamais une règle théorique sur la topologie du squelette
   (nombre de jonctions, largeur agrégée…). Si la couverture passe
   (`SatinCoverageReport::passed`) ou que la profondeur maximale de
   récursion est atteinte, la région est acceptée telle quelle.
3. **Sinon, décompose** (réutilise `decompose_into_paths` + `split_region` +
   `OracleGuidedSelector`, exactement l'infrastructure SGSD existante,
   jamais réimplémentée) et **replanifie récursivement CHAQUE sous-région**
   — c'est ici la vraie nouveauté&nbsp;: une région fille encore médiocre
   peut à son tour être redécoupée, au lieu de s'arrêter après une seule
   passe.
4. Si la décomposition ne produit rien de mieux (aucune jonction, ou aucune
   coupe valide), le meilleur effort local est conservé tel quel plutôt que
   perdu.
5. **Réparation de résidu** (une fois l'arbre de récursion épuisé) : mesure
   la couverture AGRÉGÉE sur la région SOURCE entière et tente de
   replanifier chaque composante manquante significative comme une nouvelle
   région à part entière — jusqu'à `max_residual_repair_rounds` passes.

```text
plan(region):
    candidate = try_local_satin(region)
    if candidate.couverture suffisante OU profondeur max atteinte:
        return candidate
    decompositions = decompose(region)
    if rien de mieux:
        return candidate  (meilleur effort)
    return concat(plan(sous-région) pour chaque sous-région)

# une fois la racine entièrement planifiée :
reliquat = couverture_agregee(source) - union(toutes les régions acceptées)
pour chaque composante significative du reliquat :
    tenter plan(composante) -- vraie tentative recursive, jamais un remplissage automatique
```

### Ce que `create_satin_plan` ne fait JAMAIS

Ce module ne connaît même pas `document::TatamiParams` — il ne produit
QUE de la géométrie satin + un résidu explicite
(`SatinPlan::unresolved_residual`, une liste de `geometry::PathSet` brute,
jamais transformée). Aucune décision de repli n'est prise ici&nbsp;: c'est
strictement à l'appelant (§ section suivante) de décider quoi faire d'un
résidu non nul — jamais une substitution automatique et silencieuse de
l'intention SATIN.

### Trois défauts réels trouvés en construisant le planner

**1. Filtrer un reliquat individuellement négligeable peut masquer un vrai
trou agrégé.** Première version : une composante manquante sous un seuil
de signifiance (aire, rayon de trou) était simplement écartée du résidu
rapporté. Sur une forme réelle (lettre T d'un vrai logo, empattement
large), ce filtrage a d'abord masqué un trou de **384,8&nbsp;mm² sur
392,3&nbsp;mm² source (98 %)** composé de nombreuses petites composantes
individuellement sous le seuil. Corrigé en séparant les deux décisions
que ce seuil confondait&nbsp;: il ne décide plus JAMAIS de ce qui est
*rapporté* (`unresolved_residual` reste exhaustif, toute composante
manquante y apparaît), seulement de ce qui mérite une *tentative de
réparation individuelle* coûteuse (éviter de relancer `build_satin_columns`
et une mesure de couverture complète sur chaque micro-résidu d'arrondi).
Le filtrage de signifiance pour la décision finale (« faut-il alerter
l'utilisateur ? ») vit désormais uniquement chez l'appelant
(`autodigitize::build_satin_sections`, § section suivante), sur la somme
totale du résidu — jamais composante par composante.

**2. Une couverture invérifiable n'est pas une réussite.**
`analyze_satin_coverage` ne peut échouer (une vraie erreur, jamais un
simple score bas) que sur une région cible dégénérée (moins de 3 sommets)
— un artefact occasionnel d'un découpage ou d'une réparation de résidu.
`build_satin_columns` construit parfois quand même des colonnes (souvent
quasi vides) sur une telle région dégénérée. Accepter cela sans distinction
d'une vraie réussite mesurée fabriquait une « réussite » invérifiable en
silence&nbsp;: sur la même forme réelle, un plan se déclarait complet avec
4 régions acceptées alors que la couverture agrégée RÉELLE n'était que de
**1,9 %**. Corrigé en routant explicitement ce cas vers le résidu plutôt
que vers une acceptation aveugle — seule la profondeur de récursion
maximale (dernier recours documenté, pas un raccourci général) accepte
encore un résultat non vérifié.

**3. Une couverture mesurée mais dérisoire n'est pas non plus une
réussite.** Trouvé en rejouant le diagnostic permanent `tentabrode.png`
(une vraie image, § chapitre *Analyse et validation*) après les deux
premiers correctifs&nbsp;: la couverture agrégée RÉELLE s'est effondrée à
**16,0&nbsp;%** (contre 98,9&nbsp;% avant ce chantier), alors que le plan
se déclarait sans résidu significatif. Cause&nbsp;: sur une région sans
aucune jonction interne (un gros blob rond, aucune décomposition possible
par construction), le « meilleur effort local » — une colonne unique
mesurée à 1,2&nbsp;% de couverture réelle — était accepté SANS aucun seuil
minimal, simplement parce que sa couverture avait pu être *mesurée* (donc
distincte du défaut n°2 ci-dessus) et qu'aucune décomposition n'était
possible pour faire mieux. Corrigé en ajoutant
`SatinPlanConfig::min_fallback_coverage_ratio` (50&nbsp;% par défaut) : un
« meilleur effort » en dessous de ce seuil est désormais rapporté comme
résidu au lieu d'être accepté tel quel — que ce soit au dernier niveau de
récursion ou après un échec de décomposition. Ce seuil s'applique de la
même façon à la boucle de réparation de résidu (§ ci-dessus), qui aurait
sinon pu « réparer » un trou en y empilant plusieurs colonnes toutes
individuellement dérisoires sans jamais s'apercevoir que la couverture
agrégée restait mauvaise.

### Intégration : `autodigitize::build_satin_sections` devient un adaptateur mince

`libs/autodigitize/include/openstitch/autodigitize/autodigitize.hpp` —
`SatinBuildReport` expose désormais `unresolved_residual` (géométrie brute
complète, jamais filtrée) et `aggregate_coverage`
(`satin_coverage::SatinCoverageReport` sur la région source entière).
`structural_gap` reste un raccourci booléen pour les appelants existants,
mais recalculé à partir de la somme AGRÉGÉE du résidu (seuil mixte, fixe
et proportionnel, même calibration que le correctif précédent) — jamais
composante par composante, pour ne pas répéter le premier défaut ci-dessus
à ce niveau.

### Les deux workflows, distingués comme demandé (§24)

- **`auto_digitize()`** (auto-numérisation, classification automatique
  « AutoChoice » — aucun utilisateur interactif à qui proposer un choix)
  reste la seule voie qui crée encore un remplissage tatami de repli
  automatique sur un résidu significatif — mais plus jamais silencieusement&nbsp;:
  un avertissement explicite (« satin incomplet : X&nbsp;% de la région
  couverte, Y&nbsp;mm² comblés par un remplissage tatami de repli
  (classification automatique) ») est systématiquement poussé dans
  `AutoResult::warnings` avant toute création.
- **Les créations satin explicites côté desktop**
  (`createSatinObject`, l'outil ligne de coupe, `autoConvertToSatin`) ne
  créent plus JAMAIS de tatami de repli automatiquement. Un nouvel
  avertisseur partagé, `MainWindow::warnAboutIncompleteSatinCoverage`
  (`apps/desktop/main_window.cpp`/`.hpp`), informe l'utilisateur (couverture
  estimée, surface manquante, options — retoucher la coupe, créer un
  tatami manuellement, ou accepter le résultat partiel) au lieu de décider
  à sa place. `autoConvertToSatin()` va plus loin&nbsp;: la couverture
  estimée apparaît directement dans l'aperçu, AVANT la création (§23 du
  plan de refonte), pas seulement après coup.
- **`setStitchType()` (conversion de type d'un objet existant, cas satin)**
  passe désormais par le même point d'entrée unifié
  (`build_satin_sections`), bénéficiant de la même qualité de solveur
  récursif — mais reste honnêtement limitée par une contrainte
  STRUCTURELLE de `SetStitchTypeCommand` (remplace un seul
  `EmbroideryObject` par un seul jeu de paramètres, pas un lot). Sur une
  décomposition à plusieurs sections, la plus grande est conservée et
  l'utilisateur en est explicitement informé (« Cette forme nécessite
  plusieurs sections… ») plutôt qu'une substitution silencieuse par
  l'ancienne heuristique naïve dégradée.

### Adjacence et recouvrement reliés au planner (§19/§20, 2026-08-14)

`satin_planning::generate_overlaps` (phase 8 du plan SGSD) existait déjà,
testé et fonctionnel, depuis une phase antérieure du chantier — mais rien ne
l'appelait depuis `create_satin_plan`, et `SatinPlan::adjacency` restait un
vecteur systématiquement vide. Corrigé&nbsp;: `decompose_and_recurse` calcule
maintenant, à chaque niveau de récursion, l'adjacence directe entre les
sous-régions issues d'une même coupe (`RegionSplitReport::merge_candidates`)
ET leur recouvrement de couture (`generate_overlaps`), puis réindexe ces
paires vers leur position finale dans `SatinPlan::regions` au fur et à mesure
que les résultats remontent la récursion (et, séparément, à travers la
boucle de réparation de résidu, §17).

Deux nouveaux champs sur `SatinPlan`&nbsp;:

- `adjacency` — paires d'index dans `regions` connues comme directement
  adjacentes (une même coupe, les deux côtés restés des feuilles).
- `overlaps` — aligné 1:1 sur `adjacency` : la géométrie de couture dédiée
  (chaque côté élargi vers l'autre, `SatinPlanConfig::overlap_distance`,
  300&nbsp;µm par défaut) — repli sur la région non modifiée si le calcul
  échoue ou si `SatinPlanConfig::compute_overlaps` est désactivé, jamais un
  vecteur désaligné ou plus court.

**Limite assumée, héritée de `generate_overlaps` lui-même**&nbsp;: une paire
dont un côté a été redécoupé ultérieurement (donc devenu plusieurs feuilles)
n'est pas rapportée — déterminer l'adjacence à travers un redécoupage plus
profond reste un travail futur. Le module continue de ne faire QUE calculer
cette géométrie&nbsp;: aucune fusion ni génération de points n'y est reliée
ici — c'est à un futur consommateur (génération de points, §20) d'en faire
usage.

Tests dédiés dans `tests/unit/satin_planning/test_satin_plan.cpp`&nbsp;:
vérifient sur le réseau en T que `adjacency`/`overlaps` sont bien peuplés,
alignés en taille, que chaque extension de recouvrement ne rétrécit jamais la
région d'origine, et que désactiver `compute_overlaps` laisse `adjacency`
intact (deux informations indépendantes) tout en retombant proprement sur la
géométrie identité.

### Deuxieme famille de coupes candidates : JunctionSeparator reutilise (§14, 2026-08-14)

`generate_cut_candidates` ne produisait qu'une seule famille (normale au
squelette, distance croissante depuis la jonction) — la cause directe du
résultat catastrophique mesuré sur la lettre T réelle (1,9&nbsp;% de
couverture agrégée). Le plan de refonte demandait explicitement de
réutiliser les `JunctionSeparatorInfo` déjà calculés par le moteur
Legacy (`resolve_junction`, sommet reflex du contour à chaque confluence, ou
à défaut intersection de bissectrice) plutôt que de deviner une position par
balayage — c'est fait, sans réimplémenter la moindre géométrie de détection
d'encoche.

**Le principe** : avant `split_region`, `decompose_and_recurse` appelle une
fois `auto_satin::build_satin_columns` en mode Legacy FORCÉ (indépendamment
du mode réellement utilisé pour la génération de rails) sur la région
entière, uniquement pour récolter `junction_separators` — un appel
diagnostique, jamais utilisé pour la géométrie satin produite. Pour chaque
événement de détachement, `generate_cut_candidates` projette chaque
séparateur de la même jonction sur la centerline de l'arête testée (distance
d'arc + distance perpendiculaire) ; un séparateur suffisamment proche
(`junction_separator_max_perpendicular_um`, 6&nbsp;mm par défaut — calibré
empiriquement sur `t`, où les vrais séparateurs mesurent 2,5 à 3,5&nbsp;mm
depuis la centerline, une tolérance de 2&nbsp;mm initiale les rejetait tous
à tort) devient une distance de coupe candidate **testée en premier**, avant
le balayage régulier.

**Ordre critique** : `OracleGuidedSelector` (phase 6, beam search) n'évalue
que les `beam_width` premiers candidats VALIDES du vecteur retourné (3 par
défaut) — ajouter les candidats §14 en fin de vecteur les aurait
pratiquement condamnés à ne jamais être évalués. Testés en premier, ils
concourent en priorité pour le budget du beam search, cohérent avec le fait
que ce sont les candidats les mieux motivés géométriquement.

**Effet mesuré** : sur le corpus synthétique branché (`y`/`cross`/`h`/
`trident`), la couverture agrégée est passée à 95–98&nbsp;% (bien au-delà du
seuil de test à 75&nbsp;%). Sur la lettre T réelle en revanche, aucun
changement — le moteur Legacy lui-même échoue à résoudre les mêmes jonctions
incohérentes sur cette forme pathologique, donc `junction_separators` reste
vide et la famille supplémentaire n'a simplement rien à proposer : dégradation
honnête, jamais un crash ni une fabrication.

**Effet de bord découvert en testant** : le corpus `h`/`trident`/`cross`
n'a plus jamais besoin d'une deuxième passe de récursion — la première
décomposition, désormais meilleure, suffit. Bon signe de qualité, mais cela
invalidait la prémisse du test dédié à la PROPRIÉTÉ de récursion (`create_
satin_plan : recursion reelle...`, qui vérifiait `depth > 1` quelque part
dans ce corpus) : corrigé en désactivant `use_junction_separator_cuts` dans
ce test spécifique — il isole désormais le mécanisme de récursion, pas la
qualité d'une famille de coupes particulière.

Nouveau `SatinPlanConfig::use_junction_separator_cuts` (`true` par défaut) —
désactivable pour éviter le coût d'un appel Legacy supplémentaire par niveau
de récursion, ou pour isoler l'ancienne seule famille en test.

Testé (`tests/unit/satin_planning/test_region_split.cpp`) : la famille
apparaît bien en premier et priorise le budget du beam search sur `t` ;
un séparateur d'une autre jonction, ou trop éloigné perpendiculairement,
est correctement ignoré. Suite complète (satin_planning, autodigitize,
desktop) sans régression après le fix de calibration ci-dessus.

### Passe de fusion reliée au planner (§18, phase 7 SGSD, 2026-08-14)

`evaluate_merge_pass` existait déjà, testé et fonctionnel, depuis la phase 7
du chantier SGSD — mais comme `generate_overlaps` avant lui, rien ne
l'appelait depuis `create_satin_plan`. La sélection de coupe (recherche à
faisceau guidée par l'oracle) choisit déjà le découpage jugé le plus
favorable au moment de couper, mais ne reconsidérait jamais après coup si NE
PAS couper aurait donné un résultat comparable avec moins de segments (§18 :
« le plus petit nombre de segments permettant une couverture et un satin
corrects »).

**Le principe** : dans `decompose_and_recurse`, juste après `split_region`,
`evaluate_merge_pass` est appelé sur le rapport de découpage complet. Pour
chaque paire recommandée à la fusion, les deux régions ne sont PAS recousues
individuellement — une seule récursion est lancée sur la géométrie fusionnée
exacte (`MergeCandidate::merged_region`) à leur place. Chaque région issue de
`split_region` participe à au plus un `merge_candidates` (celui de la coupe
qui l'a créée), donc aucune ambiguïté sur quelles paires fusionner.
Nouveau `SatinPlanConfig::use_merge_pass` (`true` par défaut) et
`merge_pass_coverage_tolerance` (2&nbsp;%, même défaut que `MergePassParams`).

**Effet mesuré, honnêtement rapporté** : sur tout le corpus de formes
délibérément branchées (`t`/`y`/`cross`/`h`/`trident`), §18 ne recommande
**aucune** fusion — le nombre de régions final est strictement identique
avec ou sans la passe. Attendu : ces formes sont conçues pour nécessiter
réellement une découpe, donc défusionner dégraderait la couverture au-delà
de la tolérance. Le chemin « fusion appliquée » du wiring restait donc
totalement inexercé par le corpus existant — pour le tester honnêtement
(plutôt que de le laisser sans preuve), le test dédié force la
recommandation via une tolérance de 100&nbsp;% (`merge_recommended` devient
vrai dès que la région fusionnée construit ne serait-ce qu'une colonne,
indépendamment de la comparaison réelle de couverture) : confirme que le
nombre de régions diminue réellement (2→1 sur `t`) quand la recommandation
est positive — sans dépendre d'une forme du corpus où §18 gagnerait par
hasard.

Testé (`tests/unit/satin_planning/test_satin_plan.cpp`) : fusion forcée
réduit réellement le nombre de régions ; suite complète (satin_planning,
autodigitize, desktop) sans régression.

### Coupes concavité→concavité et concavité→bord opposé (§14, suite, 2026-08-14)

Les deux familles précédentes (normale au squelette, JunctionSeparator) sont
toutes deux ancrées sur un événement de détachement à une JONCTION du
squelette. Une région SANS jonction interne — un seul chemin topologique,
comme `notch`/`pinch` du corpus (bande entaillée d'un profond V) — n'avait
donc **rien** à quoi elles puissent s'accrocher : `decompose_and_recurse`
renonçait immédiatement dès que `junction_count() == 0`, même quand le
solveur local échouait clairement.

**Le principe** (nouveau module `libs/satin_planning/concavity_cuts`) :
pure géométrie de CONTOUR, sans aucun graphe de squelette.
- `concavité→concavité` : chaque PAIRE de sommets reflex (concaves) du
  contour extérieur, coupée en ligne droite entre les deux — le cas d'un
  sablier (deux entailles se faisant face).
- `concavité→bord opposé` : chaque sommet reflex seul, coupé selon la
  direction perpendiculaire moyenne des deux arêtes qui s'y rejoignent —
  orientée **empiriquement** vers l'intérieur de la matière (testée
  point par point via un test point-dans-polygone, jamais supposée depuis
  le sens de parcours du contour, qui peut différer d'une concavité à
  l'autre sur une forme non convexe) — le cas d'une entaille unique.

Chaque candidat est filtré par les mêmes règles que les familles
précédentes (exactement 2 morceaux, aucun trop petit), puis le meilleur est
choisi en construisant réellement les deux moitiés et en mesurant leur
couverture combinée (même principe que le beam search phase 6).

**Effet mesuré, honnêtement rapporté** :

| Forme | Avant | Après |
|---|---|---|
| `pinch` (encoche à 0,3mm du bord opposé) | 0 région, **0%** (échec total) | 4 régions, **86,5%** |
| `notch` (encoche à 1mm du bord opposé) | 1 région, 76,6% (repli dégradé) | 3 régions, **79,9%** |

**Deux garde-fous trouvés par des régressions réelles** en construisant
cette famille (`tests/unit/autodigitize/test_autodigitize.cpp`) :
1. **Jamais pendant la réparation de résidu** (`fromResidualRepair`) : un
   fragment de résidu est une géométrie de DÉCOUPE (Clipper2,
   `subtract_polygons` sur la couverture déjà produite), souvent petite et
   irrégulière par construction — un sommet reflex « parasite » issu de ce
   bruit géométrique fragmentait le résidu en éclats au lieu de le laisser
   honnêtement rapporté (le réseau en T voyait son reliquat mesuré
   augmenter malgré l'« acceptation » de ces éclats).
2. **Jamais sur une région avec un trou** : un anneau a déjà son propre
   solveur local dédié et excellent (`build_annular_sections`, appelé
   inconditionnellement dès qu'il y a exactement un trou) — la famille
   concavité ne considère que le contour EXTÉRIEUR, jamais les trous, donc
   une coupe rectiligne y ignore complètement la topologie du trou. Sur un
   anneau réel (segmentation → vectorisation, contour légèrement
   irrégulier), un sommet reflex marginal du contour tranchait l'anneau en
   9 fragments au lieu des 4 sections annulaires propres — préféré
   inconditionnellement (même règle que le chemin basé sur le squelette :
   la décomposition l'emporte sans comparaison de qualité dès qu'elle
   produit quoi que ce soit).

Nouveau `SatinPlanConfig::use_concavity_cuts` (`true` par défaut),
`concavityCutParams`, `concavity_cut_beam_width` (6 par défaut).

**Troisième défaut trouvé, en validation manuelle après les deux
garde-fous ci-dessus** : la famille concavité→concavité génère une paire de
candidats par PAIRE de sommets reflex (O(n²)), chacune une vraie coupe
Clipper2 — un contour issu de vectorisation réelle peut compter des
dizaines de sommets « reflex » au sens strict mais géométriquement
négligeables (quasi rectilignes, bruit de tracé), faisant exploser le temps
de calcul sans qu'aucun ne représente une vraie encoche. Corrigé par un
filtre d'angle minimal (`min_reflex_turn_deg`, 15° par défaut) appliqué
AVANT toute construction de candidat, plus une borne dure de défense en
profondeur (`max_reflex_vertices`, 12 par défaut — garde les concavités les
plus prononcées, triées par magnitude de virage).

Testé (`tests/unit/satin_planning/test_concavity_cuts.cpp`, nouveau
fichier) : aucune concavité sur un rectangle convexe ; `notch` n'a qu'**une
seule** concavité réelle (contrairement à l'intuition visuelle — vérifié
empiriquement : les « épaules » du V sont convexes, pas concaves, seule la
pointe l'est) donc seule la famille bord-opposé s'y applique ; une forme
« sablier » construite à la main (deux notches en vis-à-vis) exerce
spécifiquement concavité→concavité. Suite complète (satin_planning,
autodigitize, desktop) sans régression après les deux garde-fous ci-dessus.

### Dialogue à choix multiples pour un satin incomplet (§23, 2026-08-15)

`warnAboutIncompleteSatinCoverage` était une simple `QMessageBox::information`
— un résumé en prose des options (« retoucher la coupe, créer un tatami, ou
accepter tel quel ») dont AUCUNE n'était réellement actionnable depuis la
boîte elle-même. Remplacée par `askAboutIncompleteSatinCoverage`, qui
retourne un choix réel (`ContinuePartial` / `UseTatami` / `Cancel`) via une
`QMessageBox` à boutons personnalisés (« Continuer avec satin partiel » /
« Utiliser tatami pour le reliquat » / « Annuler »), le détail par zone
disponible via le bouton « Détails » que Qt ajoute automatiquement
(`setDetailedText`) — couvrant « Voir le problème » sans un quatrième bouton
dédié.

**Changement d'architecture nécessaire** : les deux appelants historiques
(`createSatinObject`, `createSatinObjectWithCutLine`) committaient déjà
l'`AddObjectBatchCommand` AVANT d'afficher l'ancien avertissement — un
« Annuler » n'aurait donc pu qu'annuler une commande déjà appliquée. Le choix
est désormais demandé AVANT toute création ; `Cancel` retourne sans avoir
rien muté ; `UseTatami` construit des paires `VectorObject`+`EmbroideryObject`
supplémentaires (même schéma que le repli automatique d'`autodigitize.cpp`,
`appendTatamiFallbackObjects`, jamais réimplémenté différemment) et les
inclut dans le MÊME `AddObjectBatchCommand` que les sections satin — un seul
geste annulable, satin et repli tatami ensemble.

`autoConvertToSatin()` avait déjà son propre gate Oui/Non pré-création avec
un aperçu de couverture, mais pas d'option tatami — unifié pour utiliser le
même dialogue quand le reliquat est significatif (le Oui/Non simple reste le
geste de confirmation le plus léger pour une conversion propre, sans
interrompre inutilement l'utilisateur).

**Défaut trouvé en écrivant les tests** : le helper de test existant
(`autoDismissModalDialogs`) appelait `QDialog::accept()` directement plutôt
que de cliquer un bouton — invisible pour une `QMessageBox` à boutons
`QDialogButtonBox::Ok`/`Yes` standards (accept() en est l'équivalent), mais
`askAboutIncompleteSatinCoverage` n'utilise QUE des boutons personnalisés
(`addButton(text, role)`) : `clickedButton()` restait `nullptr` après
`accept()`, lu à tort comme « Annuler ». Corrigé en cliquant réellement le
bouton par défaut (`QMessageBox::defaultButton()->click()`), routant par la
vraie machinerie de clic de Qt comme un appui sur Entrée. Nouveau
`clickModalDialogButton(widget, texte)` pour choisir explicitement un bouton
par son texte à travers plusieurs boîtes modales successives (densité puis
§23) dans un test.

Testé (`tests/unit/desktop/test_main_window.cpp`, fixture `buildPinchShapeFixture`
— encoche en V sans jonction de squelette, ~86 % de couverture réelle après
§14, un reliquat largement significatif) : les trois choix bout en bout
depuis `createSatinObject()` — satin seul sans tatami, satin + tatami de
repli (un seul geste annulable), et document totalement inchangé sur
annulation. Suite complète (61 tests desktop, +3) + Debug/Release (582
tests, mêmes 4 diagnostics permanents connus, aucune régression).

### Recouvrement consommé par la génération de points (§20, 2026-08-16)

`generate_overlaps` (phase 8 SGSD) était relié au planner depuis le
2026-08-14 (`SatinPlan::adjacency`/`overlaps` peuplés) mais rien n'utilisait
encore cette géométrie — les colonnes de chaque `SatinPlanRegion` restaient
générées sur la géométrie structurelle seule, laissant l'interstice de
coupe entre deux régions voisines visuellement ouvert malgré l'information
déjà calculée.

**Le principe** : après la réparation de résidu (§17) et juste avant la
mesure finale d'`aggregate_coverage`, `extend_columns_into_known_overlaps`
reconstruit les colonnes de chaque région ayant un voisin direct connu
(`SatinPlan::adjacency`) sur sa géométrie de recouvrement DÉDIÉE
(`SatinPlan::overlaps`, jamais la géométrie structurelle — qui reste
inchangée, seule référence pour toute mesure de couverture, comme documenté
dès la création de ce champ). Garde-fou central : la reconstruction n'est
acceptée que si la couverture mesurée sur la région STRUCTURELLE ne se
dégrade pas par rapport aux colonnes d'origine — repli automatique et
silencieux sur les colonnes d'origine sinon (échec de construction sur la
géométrie étendue, ou couverture moindre) — jamais une dégradation acceptée
au nom de fermer un interstice.

**Effet mesuré, honnêtement rapporté** : sur le réseau en T, la couverture
d'une des deux régions passe de 98,3&nbsp;% à 99,8&nbsp;% (l'autre reste
inchangée — son extension n'a simplement rien apporté), la couverture
agrégée de 98,3&nbsp;% à 99,0&nbsp;%. Une amélioration réelle mais modeste,
cohérente avec ce que fait la fonctionnalité&nbsp;: fermer un interstice de
`cut_width` (20&nbsp;µm) déjà petit, pas résoudre un déficit de couverture
majeur (ça, c'est le rôle des quatre familles de coupes et de la réparation
de résidu).

Nouveau `SatinPlanConfig::extend_columns_into_overlap` (`true` par défaut,
sans effet si `compute_overlaps` est désactivé).

Testé (`tests/unit/satin_planning/test_satin_plan.cpp`) : garde-fou —
chaque région couvre au moins autant avec l'extension qu'sans elle, jamais
moins ; et effet réel — la couverture agrégée s'améliore réellement sur le
réseau en T (pas seulement « ne se dégrade pas »), preuve que le
recouvrement est réellement consommé et non un no-op. Suite complète
(satin_planning, autodigitize, desktop) + Debug/Release sans régression.

### Ce qui reste hors périmètre (limites connues, honnêtement documentées)

*(État au 2026-08-16 : aucune limite logicielle connue à cette date. Voir
la section « Durcissement du contrat du SatinPlanner » plus bas, datée du
2026-08-17, pour un audit délibérément adverse qui en a trouvé plusieurs —
la philosophie de documentation change à partir de là : une liste vide
n'est plus le but recherché, cf. §26 de cette mission.)*

### Champ EmbroideryIntent et regroupement du panneau d'objets (§21/§24, 2026-08-16)

La distinction AutoChoice/ForcedUserChoice (§24) restait implicite dans le
CODE (quel chemin d'appel a créé l'objet), jamais un concept explicite du
modèle de document — et les sections d'un même plan satin multi-régions
apparaissaient en liste plate dans le panneau d'objets (§21), sans
regroupement visuel.

**Modèle de données** : nouveau `document::EmbroideryIntent` (`AutoChoice` /
`ForcedUserChoice`) sur `EmbroideryObject::intent`, `AutoChoice` par défaut
(comportement historique, absent d'un `.osp` antérieur ⇒ `AutoChoice`, jamais
une supposition différente — champ purement additif, aucun bump de
`kSchemaVersion` nécessaire, même convention que `overrides`/`topology`).
Fixé à chaque site de construction : `AutoChoice` dans `autodigitize.cpp`
(classification automatique, sans utilisateur interactif à qui proposer un
choix) ; `ForcedUserChoice` dans les trois créations satin manuelles côté
desktop (`createSatinObject`, `createSatinObjectWithCutLine`,
`autoConvertToSatin`), le repli tatami explicite du dialogue §23
(`appendTatamiFallbackObjects`), et les créations manuelles de contour/tatami
(`createRunningStitchObject`/`createTatamiObject`). `SetStitchTypeCommand`
marque `ForcedUserChoice` à `apply()` (toute conversion de type via cette
commande est une action explicite de l'utilisateur, menu contextuel ou
inspecteur) et restaure l'intention précédente à `revert()` — undo/redo
exacts, comme `params_`.

**Regroupement du panneau d'objets** : `DocumentPanel::objectsList_` migré
de `QListWidget` à `QTreeWidget` — les `EmbroideryObject` partageant le même
`source_vector` (les sections d'un plan satin) sont regroupées sous un nœud
parent, mais SEULEMENT quand il y en a plus d'une ; un objet seul reste un
simple item de premier niveau, visuellement identique à l'ancienne liste
plate. API publique (`refresh`/`syncSelection`/signaux) inchangée — migration
contenue entièrement dans `document_panel.hpp/.cpp`.

**Défaut trouvé en écrivant les tests** : `source_vector.value == 0` est la
valeur *invalide* de `ObjectId` (`Id::valid()`, `ids.hpp`) — grouper
naïvement par `source_vector` aurait mélangé à tort tous les objets qui n'en
ont jamais reçu (ex. les deux objets indépendants de la fixture historique de
`test_document_panel.cpp`, tous deux à `source_vector` par défaut). Corrigé
en ne comptant/regroupant QUE les `source_vector` valides.

Testé (`tests/unit/desktop/test_document_panel.cpp`, 4 nouveaux cas ;
`tests/unit/project_io/test_intent_persistence.cpp`, nouveau fichier ;
`tests/unit/commands/test_undo_stack.cpp`) : regroupement correct (3 sections
plus 1 objet autonome ⇒ 1 groupe plus 1 item de premier niveau, jamais 4
items plats) ; sélectionner une section groupée émet son propre id ; sélectionner
le nœud de groupe lui-même n'émet rien (aucun ObjectId propre) ;
`syncSelection` retrouve un enfant groupé en descendant dans l'arbre ; round-trip
exact de `intent` (API publique) et absence ⇒ `AutoChoice` (fichier forgé à la
main) ; `SetStitchTypeCommand` marque/restaure `intent` sur undo/redo. Suite
complète (desktop, project_io, commands, autodigitize) + Debug/Release (585
tests, mêmes 4 diagnostics permanents connus, aucune régression).

### Coupes polygonales (§14, dernier élément, 2026-08-16)

Dernière limite honnêtement documentée du plan de refonte (§14) : les
quatre familles de coupe candidates (normale au squelette, JunctionSeparator,
concavité→concavité, concavité→bord opposé) ne suivent qu'une ligne DROITE
entre leurs deux extrémités — aucune ne gère une coupe en plusieurs segments
(un « coude »). Contrairement aux trois familles précédentes, chacune motivée
par un cas RÉEL en échec dans le corpus de test, **aucune forme du corpus
connu ne déclenche ce besoin à ce jour** : les coupes polygonales ont donc
été implémentées et validées sur une forme synthétique construite
spécifiquement pour exercer honnêtement le mécanisme, pas sur une régression
de corpus. Travail repris à ce stade précis après plusieurs tours explicites
de validation de la portée (l'équipe a confirmé vouloir ce dernier élément
malgré l'absence de cas réel connu).

**Le principe** : quand la coupe DROITE entre deux concavités (famille
concavité→concavité) échoue parce que son point médian tombe hors de la
région — la ligne « coupe dans le vide » plutôt qu'à travers la matière —,
`find_elbow_waypoint` cherche un point de passage intérieur (recherche bornée,
12 pas le long de la perpendiculaire au segment direct depuis son milieu,
deux sens) tel que les deux segments obtenus (concavité→coude,
coude→concavité) restent chacun entièrement dans la région (vérifié par
échantillonnage : le point de passage et le milieu de chaque sous-segment).
Si un tel point existe, `try_polyline` construit et mesure la coupe en coude
exactement comme `try_segment` le fait pour une ligne droite (mêmes règles
d'acceptation : deux morceaux exactement, aucun trop petit) ; sinon,
comportement inchangé (rejet « point médian hors de la région »).
Désactivable via `ConcavityCutParams::try_elbow_cuts` pour isoler le
comportement lignes-droites seul (comparaison A/B, non-régression).

**Trois défauts géométriques réels trouvés en construisant la forme de
preuve** (aucun n'était visible sur le corpus existant, puisque cette
famille n'y était jamais exercée) :

1. *Coin non coupé côté extérieur du coude* — les deux quadrilatères de coupe
   (un par segment) ne se touchaient qu'en un seul point exact (le coude),
   laissant un triangle de matière intacte du côté convexe du virage dès que
   l'angle n'était pas parfaitement rectiligne. Corrigé par un petit carré
   centré au point de coude (`make_square`, 3× la demi-largeur de coupe) qui
   referme ce coin quel que soit l'angle, sans mitre à calculer.
2. *Extension trop longue aux deux extrémités* — les segments d'entrée/sortie
   étaient prolongés très au-delà de la région (même marge que la famille
   concavité→bord opposé, 1&nbsp;m) dans la direction du segment ENTRANT ;
   pour un coude, cette direction n'a aucun rapport avec la géométrie locale
   de la concavité visée et pouvait raser l'épaule voisine de la même
   encoche avant de ressortir par un bord sans rapport, y découpant un
   fragment parasite. Corrigé en réutilisant la bissectrice locale déjà
   calculée par la famille concavité→bord opposé (`inward_bisector`,
   extraite en fonction partagée) — la seule direction garantissant de
   « sortir proprement » de la matière près de ce sommet précis — avec une
   marge courte (200&nbsp;µm) au lieu d'une extension arbitrairement longue.
3. *Sens de l'extension inversé* — première tentative de correctif du point
   précédent : la bissectrice pointe VERS L'INTÉRIEUR de la matière (c'est
   sa définition), mais le quadrilatère doit au contraire dépasser LÉGÈREMENT
   dans le VIDE de l'encoche pour que la soustraction traverse réellement le
   contour au lieu d'y être tangente (sans quoi la coupe ne sépare rien du
   tout — constaté empiriquement : un seul morceau en sortie). Corrigé en
   inversant le signe (`sub` plutôt que `add`).

Testé (`tests/unit/satin_planning/test_concavity_cuts.cpp`) : une forme
synthétique dédiée (`elbow_obstructed_hourglass_shape`, un ruban 100×8&nbsp;mm
entaillé de deux notches pointus sur des bords opposés mais désalignés, plus
une obstruction rectangulaire physique entre les deux qui bloque
spécifiquement la ligne droite sans toucher aux notches) prouve que (a) la
coupe droite échoue bien pour cette paire (point médian dans le trou de
l'obstruction), (b) la coupe polygonale réussit et sépare la région en deux
moitiés comparables, (c) avec `try_elbow_cuts=false`, la même paire est
rejetée proprement sans qu'aucun candidat « (polygonale) » n'apparaisse
(ancre de non-régression pour le comportement lignes-droites seul). Suite
`test_satin_planning` complète (695 assertions, 67 cas), suites
`test_autodigitize` et `test_main_window`, et Debug/Release complets (mêmes 4
diagnostics permanents connus, aucune régression) : le mécanisme est inerte
sur tout le corpus existant (aucune forme ne le déclenche), confirmant qu'il
s'agit d'un ajout pur, pas d'un changement de comportement pour les formes
déjà gérées.

### Tests

- `tests/unit/satin_planning/test_satin_plan.cpp` (nouveau) — corpus
  complet (rectangle, T, y/cross/h/trident, anneau), propriété de
  non-décomposition inutile sur une forme simple, preuve de récursion
  réelle (profondeur > 1 atteinte sur le corpus branché), garde-fou de
  profondeur maximale, et régression dédiée sur la lettre T réelle
  (couverture agrégée mesurée, résidu honnêtement non nul, jamais de
  région acceptée sans mesure de couverture).
- `tests/unit/autodigitize/test_autodigitize.cpp` — tests réseau en T et
  anneau rendus robustes à la présence ou non d'un petit repli tatami
  (détail de calibration interne, plus un compte exact d'objets) en
  vérifiant directement la garantie qui compte&nbsp;: couverture de bout en
  bout (satin seul, ou satin + repli) sans trou résiduel significatif.
- `tests/unit/satin_planning/test_concavity_cuts.cpp` — forme synthétique
  dédiée aux coupes polygonales (§14, dernier élément) : succès du coude
  là où la ligne droite échoue, et ancre de non-régression pour
  `try_elbow_cuts=false`.
- Suite complète (Debug + Release) sans régression sur les 4 diagnostics
  permanents déjà connus.

## Durcissement du contrat du SatinPlanner (mission adverse, 2026-08-17)

*État : Présent, partiellement.* Le chantier précédent (§1-33) a livré
l'architecture — `create_satin_plan` comme cœur récursif commun. Cette
mission repart du principe inverse&nbsp;: « l'implémentation existe, donc
il faut essayer de démontrer qu'elle NE respecte PAS encore son contrat »,
pas la considérer terminée parce que les tests passent. Elle a
délibérément cherché des contre-exemples plutôt que d'ajouter de la
couverture de tests pour la forme.

### Phase 1 — Audit architectural (aucune modification de code)

Traçage des points d'entrée réels (pas la documentation) sur
`desktop → autodigitize → satin_planning → auto_satin`. Quatre réponses,
avec preuves de call sites&nbsp;:

- **`create_satin_plan` a un unique appelant** en tout et pour tout dans le
  code de production&nbsp;: `build_satin_sections` (alors dans
  `libs/autodigitize`). Le binaire desktop devait donc lier `autodigitize`
  — et transitivement `segmentation`/`vectorization`, deux bibliothèques
  d'auto-classification d'image — uniquement pour créer un satin MANUEL.
- **`build_satin_sections` était localisée dans `autodigitize` par accident
  historique** confirmé par son propre commentaire de tête (« seul point
  d'appel restant vers `libs/satin_planning` ») — écrite pour
  l'auto-numérisation, réutilisée telle quelle par le desktop, jamais
  déplacée vers une couche neutre alors qu'elle ne dépend d'aucune
  primitive d'auto-classification.
- **Deux workflows contournaient réellement `create_satin_plan`**&nbsp;:
  `createSatinObject()` et `setStitchType()` (cas satin) basculaient sur
  `stitch_generation::rails_from_contour` — une heuristique naïve,
  documentée ailleurs comme débordante sur les formes concaves/branchues et
  **désactivée par défaut** côté auto-numérisation (`AutoOptions::
  use_naive_satin{false}`) — dès que le planner renvoyait zéro section, sans
  garde-fou équivalent sur les chemins `ForcedUserChoice`. Le résidu
  affiché dans le dialogue §23 pouvait de plus devenir obsolète après cette
  bascule (calculé avant, jamais recalculé après).
- **La conversion de type (`setStitchType`) utilise le même planner en
  RECHERCHE, mais pas en RESTITUTION**&nbsp;: `SetStitchTypeCommand` ne sait
  porter qu'UN seul `StitchParams` (contrainte du modèle de commande, pas du
  planner) — une décomposition multi-régions réussie était donc tronquée à
  la plus grande section, avec avertissement explicite mais perte réelle de
  territoire déjà résolu.

### Phase 2 — Contrat de résultat explicite

`SatinPlan` gagne un champ `status` (`SatinPlanStatus::Complete`/
`Incomplete`/`Impossible`) calculé une seule fois en fin de
`create_satin_plan`, jamais à déduire de `regions.empty()`. Critères A-E&nbsp;:

- **A** (résidu) — aucune pièce d'`unresolved_residual` ne dépasse le même
  seuil de significativité que la réparation de résidu.
- **B** (colonnes) — déjà garanti par construction (`accept_as_leaf`
  n'accepte jamais une région sans colonnes), re-vérifié explicitement
  (diagnostic `RegionWithoutColumns` si jamais violé).
- **C** (couverture globale) — **délibérément distincte** du seuil strict
  de l'analyseur de couverture (`coverageConfig.min_core_coverage`, 99,5&nbsp;%,
  calibré pour la décision interne « redécouper ou accepter » PENDANT la
  récursion). Défaut réel trouvé en écrivant le tout premier test&nbsp;: un
  simple RECTANGLE, sans aucun défaut de génération, ne franchissait pas ce
  seuil (0,98995 mesuré — résidu naturel aux coins). Nouveau seuil dédié
  `SatinPlanConfig::complete_min_raw_coverage` (0,95, couverture BRUTE,
  moins sensible à ce bruit ponctuel).
- **D** (trou local) — `max_gap_radius_mm` de la couverture agrégée contre
  le seuil de l'analyseur.
- **E** (géométrie invalide) — réutilise `degenerate_interval_count` déjà
  calculé par l'analyseur de couverture indépendant (rails croisés).

Budgets d'exploration explicites (§18)&nbsp;: `max_total_regions`,
`max_planning_iterations` et `max_oracle_evaluations`. Ils sont tous fondés
sur des compteurs déterministes&nbsp;: la vitesse de la machine et la charge
CPU ne peuvent plus changer le point d'arrêt ni le plan émis. Toute limite
atteinte produit `Incomplete`/`Impossible` avec diagnostic
`SearchBudgetExceeded`, jamais un faux `Complete`.

### Phase 3 — Extraction de l'adaptateur générique, suppression des bypass

`BuiltSatinSection`/`SatinBuildReport`/`build_satin_sections` déplacés vers
`libs/satin_planning` (`satin_sections.hpp/.cpp`) — `satin_planning` gagne
`document` en dépendance PUBLIQUE (aucun cycle&nbsp;: `document` ne dépend
d'aucun module de planification). `autodigitize` appelle désormais
`satin_planning::build_satin_sections` comme n'importe quel autre
consommateur ; le desktop lie `openstitch::satin_planning` directement et
n'a plus besoin d'`autodigitize` pour créer un satin manuel (il le lie
séparément, pour SA fonctionnalité propre&nbsp;: l'auto-numérisation).

Les deux bascules `rails_from_contour` (Phase 1) sont **supprimées** sur
les chemins `ForcedUserChoice`&nbsp;: un plan sans la moindre section
déclenche désormais un dialogue honnête (statut du planificateur affiché,
choix tatami-ou-annuler), jamais une substitution silencieuse par une
géométrie de moindre qualité.

### Phase 4-5 — Corpus de torture et tests bout en bout

Douze nouvelles fixtures (`libs/auto_satin/shapes.cpp`)&nbsp;: `star5`,
`asymmetric_star`, `comb`, `E`, `deep_recursive`, `multi_neck`, `dumbbell`,
`deep_channel`, `two_holes`, `ring_branch`, `junction_with_hole`,
`polygonal_cut_fixture` (portage exact de la forme qui a validé les coupes
polygonales, exposée ici pour un test bout en bout du planner COMPLET).
Nouveau fichier `tests/unit/satin_planning/test_torture_corpus.cpp`&nbsp;:
invariants génériques sur tout le corpus (source jamais modifiée, aucune
région n'explique une surface hors source, chaque feuille produit des
colonnes, `Complete` implique l'absence de résidu significatif), preuve de
récursion réelle à profondeur ≥ 3 (`deep_recursive`), déterminisme (§19,
répétitions), invariance à la translation (§20).

### Phase 7 — Défauts réels trouvés (et sort de chacun)

Le corpus de torture a immédiatement trouvé plus de défauts que
l'architecture précédente n'en avait révélé en plusieurs semaines de
corpus stable — signe que la philosophie « chercher activement les
contre-exemples » fonctionne.

1. **Rectangle jamais `Complete`** (Phase 2, ci-dessus) — corrigé (seuil de
   complétude dédié, distinct du seuil interne strict).
2. **`comb` (6 jonctions en série) et `star5` (une jonction à 5 branches)
   prenaient chacun 16 à 44 secondes** pour une seule tentative de
   décomposition (mesures Debug, cf. mise en garde ci-dessous). Isolé
   précisément (§33&nbsp;: diagnostic avant correctif)&nbsp;:
   le solveur local seul (`auto_satin::build_satin_columns`) reste rapide
   (moins d'une seconde, refuse ou réussit proprement) — c'est la
   génération de candidats de décomposition de `satin_planning` qui est
   coûteuse PAR ITÉRATION sur ces topologies. Cause probable&nbsp;:
   `OracleGuidedSelector`, le sélecteur PAR DÉFAUT de chaque décomposition,
   est documenté par son propre fichier source comme « réservé à un usage
   hors ligne (CLI de debug, tests), jamais au chemin interactif » — utilisé
   pourtant sans amortissement par `create_satin_plan`. Corrigé
   **partiellement**&nbsp;: `beam_width` effectif réduit à 1 au-delà d'un seuil
   de complexité locale ET d'un budget global d'évaluations à pleine
   qualité (`SatinPlanConfig::beam_width`, `max_junctions_for_full_beam_
   search`, `max_oracle_evaluations_at_full_beam_width`) — a réduit le
   coût sans l'éliminer (le vrai goulot, la génération de candidats de
   `split_region` elle-même sur une jonction à haut degré, est identifié
   mais délibérément NON corrigé, cf. §33 : pas de patch opportuniste du
   générateur/planner sous la pression d'une seule fixture). Le budget
   déterministe d'oracle borne le nombre d'ITÉRATIONS de la récursion, mais
   **ne préempte pas un appel unique** à
   `split_region`/`generate_concavity_cut_candidates` déjà en cours&nbsp;: le
   budget n'est revérifié qu'au retour de cet appel, pas pendant. Sur une
   jonction pathologique où une seule génération de candidats prend déjà
   plusieurs dizaines de secondes (mesuré isolément, ci-dessus), le
   coût réel d'un appel peut donc rester élevé avant que le plan ne s'arrête. Constaté
   concrètement en exécutant la suite `test_satin_planning` complète
   (nombreux appels à `create_satin_plan` sur les formes lentes, cumulés
   par les tests d'invariants qui parcourent tout le corpus) : durée totale
   de plusieurs dizaines de minutes. Le budget garantit la terminaison EN
   NOMBRE D'ITÉRATIONS, pas un plafond de temps strict par appel.

   **Mise en garde vérifiée, pas supposée (§37) : ceci mélange DEUX
   limitations distinctes que les mesures Debug seules ne permettent pas de
   séparer.** Un test Release identique (2026-08-17) montre que `star5`,
   `comb` et `E` terminent tous les trois **sans jamais toucher le budget
   wall-clock** (aucun diagnostic `SearchBudgetExceeded`) — la génération de
   candidats, en code optimisé, va assez vite pour que la récursion
   s'achève naturellement. Et pourtant, aucun des trois n'atteint
   `Complete` même dans ce cas : la couverture/le résidu agrégés restent
   insuffisants, une limitation de QUALITÉ de la famille de coupes actuelle
   sur les jonctions à haut degré/branches nombreuses — indépendante de la
   vitesse, et donc réelle en production (Release), pas seulement un
   artefact de test. Les deux observations (lenteur Debug, qualité
   insuffisante même rapide) partagent la même cause structurelle
   (génération de candidats de coupe pas assez raffinée sur ces
   topologies), mais seule la seconde est une limitation logicielle de
   production à documenter comme telle ; la première n'est qu'un
   ralentissement de build à ne jamais coder en dur dans un test (cf. point
   7 ci-dessous, où l'inverse se produit : une lenteur Debug PURE, sans
   aucune limitation de qualité réelle en Release).
3. **`E`, `multi_neck`, `deep_channel`, `asymmetric_star` partagent la même
   limitation** que `comb`/`star5` (branches ou concavités multiples) —
   trouvés en élargissant le corpus, pas corrigés individuellement (même
   cause racine).
4. **Régions à 2+ trous sans AUCUNE stratégie de décomposition**
   (`two_holes`) — ni le solveur annulaire dédié (`build_annular_sections`,
   qui ne gère qu'EXACTEMENT un trou) ni la famille concavité (gardée par
   `region.holes.empty()`) ne s'appliquaient. Corrigé **partiellement**&nbsp;:
   le garde-fou concavité passe de `holes.empty()` à `holes.size() != 1`
   (n'exclut plus que le cas où le solveur annulaire dédié, strictement
   meilleur, s'applique déjà) — insuffisant pour la fixture `two_holes`
   elle-même, dont le contour EXTÉRIEUR est un simple rectangle convexe
   sans sommet reflex à exploiter (aucune famille de coupe actuelle ne peut
   agir sur un contour convexe) : une vraie famille « couper ENTRE deux
   trous » resterait à écrire, hors de portée de cette mission.
5. **`polygonal_cut_fixture` échoue en bout en bout malgré une coupe
   valide** — le mécanisme géométrique fonctionne (`generate_concavity_
   cut_candidates` trouve un candidat polygonal valide, prouvé en moins
   d'une milliseconde), mais `select_best_concavity_cut` (qui CHOISIT en
   construisant et mesurant réellement des colonnes sur chaque morceau)
   échoue à construire une colonne satisfaisante sur les morceaux résultant
   de cette géométrie précise — défaut déjà connu et volontairement
   descopé plus tôt dans le développement des coupes polygonales (couche
   `satin_coverage`/`auto_satin`, pas la coupe elle-même), maintenant
   redécouvert par un test bout en bout plutôt que caché par un test isolé.
6. **Double comptage d'aire entre régions lors de la réparation de résidu**
   (`notch`, `pinch`, `deep_recursive`, `junction_with_hole`) — trouvé par
   le tout premier lancement complet du nouveau test d'invariant « aucune
   région n'explique une surface arbitrairement extérieure » (§8/§23) :
   jusqu'à 9&nbsp;% de surface source en trop dans la somme des régions.
   Cause : la géométrie « manquante » (`missing.region`, issue de
   `source \ colonnes-émises`) peut recouper le territoire STRUCTUREL d'une
   région déjà acceptée dès que cette dernière a une couverture interne
   imparfaite — normal, jamais 100&nbsp;% (cf. `complete_min_raw_coverage`)
   — et se retrouvait replanifiée telle quelle comme une NOUVELLE région
   structurellement chevauchante. **Corrigé PUIS REVERTÉ** (§37&nbsp;:
   vérifier qu'un correctif est une amélioration RÉELLE, pas seulement
   qu'il fait taire un test) — un premier correctif recoupait
   (`geometry::difference_polygons`) la géométrie manquante contre les
   régions déjà acceptées avant replanification, ne gardant que le
   reliquat réellement non revendiqué&nbsp;: l'invariant d'aire passait,
   mais `test_autodigitize` (réseau en T RÉEL, pas une fixture synthétique)
   s'est mis à laisser 33,8&nbsp;mm² de tissu réellement non point-piqué
   (repli tatami compris), contre moins de 0,5&nbsp;mm² avant — recouper
   produit des lambeaux fins le long des frontières entre régions, bien
   plus difficiles à point-piquer correctement que la géométrie manquante
   brute. Un vrai résidu de couverture est un défaut bien plus grave qu'un
   chevauchement de comptabilité interne entre le polygone structurel d'une
   région et celui de son patch de réparation — le correctif a donc été
   **reverté**, et c'est le TEST d'invariant qui a été corrigé à la place&nbsp;:
   il distingue désormais les régions de la décomposition primaire (dont la
   somme ne doit jamais déborder la source, vraie partition géométrique)
   des régions issues de la réparation de résidu (`SatinPlanRegion::
   from_residual_repair`, chevauchement avec leur parent toléré par
   conception, borné à une marge large plutôt qu'à zéro).
7. **Le budget par défaut (calibré pour la réactivité interactive) est trop
   étroit pour les mêmes formes en build Debug non optimisé** — trouvé sur
   `cross`, puis `h` (formes ordinaires du corpus, présentes bien avant
   cette mission) : le test « budget généreux » (censé prouver que le
   budget par défaut ne se déclenche jamais sur le corpus habituel)
   échouait de façon parfaitement reproductible en Debug (~10,5 à 11&nbsp;s
   pour un seul appel de génération de candidats sur une jonction),
   *alors qu'un test Release identique résout les deux formes en
   `Complete` net, sans le moindre diagnostic de budget*. Vérifié
   explicitement avant de conclure (§37&nbsp;: ne pas supposer) plutôt que
   documenté comme une limitation architecturale de plus — c'est un
   artefact de configuration de build (code géométrique/Clipper2 non
   optimisé en Debug), pas une propriété structurelle de `cross`/`h`
   elles-mêmes. Distinction importante avec le point 2&nbsp;: `star5`/
   `comb`/`E` ne touchent PAS non plus le budget en Release (même
   constat), mais eux n'atteignent quand même jamais `Complete` — une
   limitation de QUALITÉ réelle, indépendante du build. `cross`/`h`
   n'ont AUCUNE limitation résiduelle en Release (`Complete` net, aucun
   diagnostic) : leur cas est un pur artefact de vitesse Debug, sans
   contrepartie de qualité. **Corrigé** en
   distinguant clairement les deux usages du budget&nbsp;: le défaut de
   production (`max_oracle_evaluations=32`) reste borné et déterministe,
   tandis que le test qui vérifie « la décomposition réussit avec des
   ressources suffisantes » utilise un budget d'oracle explicitement
   généreux. Ce test n'a jamais eu vocation à valider un plafond de temps,
   seulement la logique de décomposition elle-même.
8. **`unresolved_residual` pouvait se vider à tort quand le budget
   s'épuisait PENDANT une réparation de résidu** — trouvé en investiguant le
   revert du point 6 ci-dessus (`test_autodigitize`, réseau en T réel,
   33,8&nbsp;mm² non signalés). Hypothèse initiale erronée&nbsp;: supposer
   que c'était le MÊME artefact Debug que `cross`/`h` (point 7) et
   simplement remonter `max_planning_wall_clock_ms` à 20&nbsp;000 —
   invalidée en vérifiant (§37) : le temps écoulé réel à l'échéance SUIT le
   plafond configuré (~15,4&nbsp;s à 10&nbsp;s de plafond, ~29,6&nbsp;s à
   20&nbsp;s de plafond) au lieu de se stabiliser, signe d'un coût qui
   CROÎT avec le budget disponible (même famille que `comb`/`star5`/`E`),
   pas d'un simple appel ponctuel un peu lent — remonter le plafond global
   n'aidait donc pas ce cas (juste plus lent avant le même échec) et
   ralentissait inutilement toute la suite sur les cas déjà pathologiques.
   Cause racine réelle, isolée par instrumentation directe (`std::cerr`
   temporaire dans `autodigitize.cpp`, retiré après diagnostic)&nbsp;: quand
   le budget s'épuise PENDANT un appel de réparation, `plan_recursive`
   applique délibérément son repli « meilleur effort local »
   (`adequateFallback`, §7 défaut du 2026-08-14&nbsp;: ne jamais perdre une
   pièce) et accepte une région dont la couverture interne est à peine
   au-dessus de `min_fallback_coverage_ratio` — cette acceptation faisait
   alors disparaître la pièce de la liste de résidu accumulée round par
   round, sans qu'aucun round suivant n'ait la chance de re-mesurer et
   re-signaler ce qui restait réellement non couvert À L'INTÉRIEUR de cette
   région à peine acceptée (le round suivant s'arrête immédiatement sur
   `budget.exceeded`). Un résidu bien réel disparaissait donc
   silencieusement du rapport final. **Corrigé** à la source&nbsp;:
   `create_satin_plan` dérive désormais `unresolved_residual` de la mesure
   de couverture FINALE (déjà calculée, authoritative, sur l'état
   réellement émis) plutôt que du bookkeeping accumulé round par round
   pendant la boucle — qui peut devenir périmé exactement dans ce cas de
   bord. Le plafond wall-clock décrit dans cette investigation a depuis été
   supprimé au profit du compteur déterministe `max_oracle_evaluations`.
   Non-régression&nbsp;: `test_autodigitize` complet + `test_satin_planning`
   complet, Debug ET Release.

### Phase 19 — Déterminisme

Répétitions (5×) sur `polygonal_cut_fixture`, `two_holes`&nbsp;: nombre de
régions, statut, couverture agrégée, `regions_explored`/
`oracle_evaluations` identiques à chaque exécution. Le filet wall-clock qui
rendait auparavant `deep_recursive`, `comb` ou `star5` sensibles à la charge
machine a été supprimé&nbsp;: les limites de recherche sont maintenant des
compteurs déterministes. Les formes pathologiques peuvent toujours terminer
en `Incomplete`, mais leur point d'arrêt et leur sortie ne changent plus
selon la vitesse du runner.

### Limitations connues (honnêtement documentées, trois catégories)

**Limitations logicielles connues et reproduites** (corpus de torture,
`tests/unit/satin_planning/test_torture_corpus.cpp`)&nbsp;:

- Couverture/résidu agrégés insuffisants pour atteindre `Complete` sur les
  régions à branches ou concavités nombreuses au-delà de ~4 événements de
  détachement&nbsp;: `star5`, `asymmetric_star`, `comb`, `E`, `multi_neck`,
  `deep_channel` — limitation de QUALITÉ de la famille de coupes actuelle,
  confirmée indépendante du build (Debug ET Release, cf. Phase 7 point 2)
  : ce n'est jamais un problème de lenteur en soi. En Debug (code
  géométrique non optimisé), la génération de candidats par itération est
  de surcroît assez lente pour épuiser le budget wall-clock AVANT même
  d'atteindre ce plafond de qualité ; en Release, la décomposition va assez
  vite pour s'achever naturellement, mais le résultat reste `Incomplete`
  pour la même raison de fond. Cause isolée (génération de candidats de
  `satin_planning::split_region`/`concavity_cuts`), correctif de fond
  délibérément reporté (§33).
- Aucune stratégie de décomposition pour une région à 2+ trous dont le
  contour extérieur est convexe (`two_holes`).
- Les coupes polygonales (§13 du plan de refonte précédent) fonctionnent
  géométriquement mais peuvent échouer à produire des colonnes
  satisfaisantes sur les morceaux résultants pour certaines géométries
  (`polygonal_cut_fixture`) — limite de la couche `auto_satin`/
  `satin_coverage`, pas du mécanisme de coupe.

**Limitations textile/physiques connues**&nbsp;: aucune (ce chantier ne
touche pas à la génération de points elle-même).

**Zones non encore validées**&nbsp;: **aucun passage sur machine à broder
réelle** — statut expérimental déjà affiché en tête de ce chapitre,
inchangé par cette mission. Sensibilité à la résolution de rasterisation
(§21 de la mission) non explorée faute de temps. Fuzzing procédural (§22)
non implémenté.

### Tableau de comparaison (corpus complet, 2026-08-17)

Mesures **Release** (données Debug écartées&nbsp;: la Phase 7 a montré qu'un
sous-ensemble de ces formes a un statut sensible au build — cf. points 2 et
7 — un tableau Debug aurait donc affiché des `Impossible`/`Incomplete`
partiellement artefactuels). Machine de développement — les colonnes
`Régions`/`Explorées` restent indicatives, non comparables à un budget CPU
de production.

| Forme | Statut | Régions | Explorées |
|---|---|---|---|
| rectangle | Complete | 1 | 1 |
| capsule | Incomplete | 1 | 1 |
| ribbon | Incomplete | 1 | 1 |
| s | Incomplete | 1 | 1 |
| notch | Incomplete | 2 | 3 |
| pinch | Incomplete | 2 | 3 |
| t | Complete | 2 | 3 |
| y | Complete | 2 | 3 |
| cross | Complete | 3 | 4 |
| h | Complete | 3 | 4 |
| trident | Complete | 4 | 7 |
| ring | Complete | 1 | 1 |
| star5 | Incomplete¹ | 7 | 13 |
| asymmetric_star | Incomplete¹ | 6 | 15 |
| comb | Incomplete¹ | 0 | 10 |
| E | Incomplete¹ | 0 | 10 |
| multi_neck | Incomplete¹ | 0 | 4 |
| deep_recursive | Incomplete (profondeur≥3) | 2 | 6 |
| dumbbell | Incomplete | 1 | 4 |
| deep_channel | Incomplete¹ | 0 | 2 |
| two_holes | Impossible² | 0 | 3 |
| ring_branch | Complete | 1 | 1 |
| junction_with_hole | Incomplete | 3 | 8 |
| polygonal_cut_fixture | Incomplete³ | 0 | 2 |

¹ Limitation de QUALITÉ (couverture/résidu agrégés insuffisants avec la
famille de coupes actuelle, cf. Phase 7.2-3) — confirmée indépendante du
build (ni un artefact Debug, ni résolue par plus de budget). `cross`/`h`
n'apparaissent PLUS dans cette catégorie&nbsp;: leur `Incomplete` mesuré en
Debug (tableau précédent, avant vérification Release) était un artefact de
build pur, corrigé en Phase 7 point 7 — les deux atteignent `Complete` net
dès qu'on mesure correctement. ² Aucune famille de coupe applicable
(contour convexe, 2+ trous, cf. Phase 7.4). ³ Coupe valide mais
construction de colonne insatisfaisante sur les morceaux (cf. Phase 7.5).

### Critères de succès de cette mission

**Atteints**&nbsp;: contrat générique unique (A), statut explicite jamais
confondu avec un succès (F), le planner ne connaît toujours aucun type
Tatami (G), `ForcedUserChoice::Satin` ne change jamais silencieusement
d'intention (H, déjà garanti par `SetStitchTypeCommand`), budgets bornés
avec `Incomplete` honnête plutôt qu'un faux succès (I), corpus adversarial
qui a réellement trouvé et documenté des limitations (J).

**Partiellement atteints**&nbsp;: tous les workflows explicites passent par
le contrat commun (B) — vrai pour la recherche, pas pour la restitution
multi-régions de `setStitchType` (limite structurelle déjà documentée en
Phase 1, non corrigée — changerait le contrat de `SetStitchTypeCommand`,
hors périmètre). Récursion réelle jusqu'aux feuilles (C) — prouvée
(profondeur ≥ 3), mais le budget peut désormais interrompre cette
récursion avant son terme naturel sur les formes complexes. Coupes
polygonales exercées bout en bout (D) — le mécanisme l'est, la sélection
finale échoue sur la fixture dédiée (Phase 7.5). Formes cycliques/trouées
testées (E) — testées, et une lacune réelle trouvée (2+ trous) plutôt que
masquée.

### Tests

- `tests/unit/satin_planning/test_torture_corpus.cpp` (nouveau) — corpus
  de torture complet, invariants génériques, déterminisme, invariance à la
  translation.
- `tests/unit/satin_planning/test_satin_plan.cpp` — tests dédiés au
  contrat de statut (`SatinPlanStatus`, diagnostics, budgets).
- Suite complète (satin_planning, autodigitize, desktop) + Debug/Release
  sans régression sur les 4 diagnostics permanents déjà connus.

## Implémentation associée

- `libs/document/.../embroidery_object.hpp` — `SatinParams`, `SatinRung`.
- `libs/stitch_generation/src/satin.cpp` — `fill_satin`, `fill_satin_columns`
  (par barreaux), `rails_from_contour`, `ladder_correspondence` +
  `resample_by_medial_spacing` (correspondance locale rail A/rail B, audit
  rails 2026-08-01).
- `libs/stitch_generation/src/satin_guides.cpp` — projection sur rail et
  validation monotone partagées par l'éditeur de guides.
- `libs/stitch_generation/src/generate.cpp` — `generate_satin` (route vers
  `fill_satin_columns` si barreaux présents, oriente par entrée/sortie, émet les
  locks).
- `libs/stitch_generation/src/lock.cpp` — `lock_stitches`, `LockType` (Lot 5).
- `libs/stitch_generation/src/routing.cpp` — `route_columns`, `RoutePlan`
  (ordre/orientation/liaisons, Lot 6) ; `generate_satin_group` dans
  `generate.cpp` (émission des groupes routés).
- `libs/auto_satin/.../satin_column.hpp` + `src/satin_column.cpp` —
  `build_satin_columns`, `SatinColumnGeometry`, `SatinRung`, `JunctionCore`
  (moteur géométrique) ; `extend_tip` (bouts ouverts) et
  `trim_unstable_junction_tail`/`representative_station_width` (amputation de
  la queue instable d'un bout de jonction jusqu'à sa dernière section
  réellement stable) ; `cross_section`/`CrossSectionFailure`,
  `interpolate_station`/`interpolated_station_valid` (assemblage des stations
  tolérant aux trous, audit génération partielle 2026-08-03) ;
  `collect_junction_branches`/`StableBranchEnd`/`make_stable_branch_end`/
  `reflex_vertices`/`build_separator`/`build_sector`/`resolve_junction`
  (partition StableBranchEnd/JunctionSeparator/secteurs par jonction, sans
  mutation de rail, noyau calculé comme `local_region − union(secteurs)` —
  remplace l'optimisation combinatoire de bridges, 2026-08-04) ;
  `station_point`/`outward_tangent_at` (variantes à `offset` de
  `terminal_point`/`outward_tangent`, retractation itérative d'une
  `StableBranchEnd` qui croise une branche voisine) ; `polygon_self_intersects` ;
  `ContourPolyline`/`project_to_contour`/`extract_contour_arc` (utilitaires de
  contour, diagnostic uniquement, aussi utilisés pour la recherche de
  séparateur par contiguïté de contour). Tout ce paragraphe est le moteur
  `Legacy` (`SatinGeometryMode::Legacy`, mode par défaut), inchangé.
- `libs/auto_satin/.../satin_column.hpp` + `src/satin_column.cpp` — mode
  `Parametric` (refonte 2026-08-04) : `ParametricSatinObject`,
  `SatinControlPair`, `SatinAngleGuide`, `SatinJunctionPlan`,
  `SatinGeometryMode` ; `compute_column_stations` (couche d'analyse dense
  PARTAGÉE avec `Legacy`, extraite de l'ancien `build_column`) ;
  `select_structural_indices`/`width_extrema_indices`/
  `adjacent_width_jump_indices`/`curvature_maxima_indices`/
  `douglas_peucker_indices` (sélection des paires structurantes) ;
  `fit_cubic_segment`/`cubic_eval`/`cubic_point_distance` (moindres carrés à
  tangentes fixées, longueur de poignée = projection de la corde sur la
  tangente) ; `fit_both_rails`/`fit_both_rails_recursive`/`JointRailSegment`/
  `RailFit` (ajustement conjoint des deux rails, ancrages partagés,
  subdivision adaptative) ; `rail_bezier_path`/`build_control_pairs_and_guides` ;
  `build_parametric_object` (finalisation paramétrique complète d'une
  branche) ; `extend_into_confluence`/`junction_overlap_target` (recouvrement
  local de jonction, remplace `resolve_junction` pour ce mode) ;
  `plan_junction_stitch_order` (§ étape 10) ;
  `validate_parametric_object`/`distance_to_polys` (§ étape 12).
- `libs/auto_satin/src/skeleton_graph.cpp` — `build_skeleton_graph` :
  consolidation des amas de pixels de jonction 8-connexes en un seul
  `SkeletonNode` (`DisjointSet`), suppression des micro-arêtes internes à
  l'amas (audit jonctions branchées/concaves, 2026-08-03).
- `libs/auto_satin/src/debug_export.cpp` — `columns_to_svg` (mode `Legacy`) ;
  `parametric_to_svg` (mode `Parametric`, 2026-08-04 : rails aplatis,
  poignées Bézier, paires structurantes, recouvrement, ordre de couture,
  statistiques par objet en commentaire).
- `libs/auto_satin/.../shapes.hpp` + `src/shapes.cpp` — corpus de formes de
  test (`make_shape`), dont `notch`/`pinch` (encoche concave, audit génération
  partielle 2026-08-03) et `trident` (jonction concave asymétrique à 3
  branches inégales, audit jonctions branchées/concaves, 2026-08-03).
- `apps/cli/main.cpp` — `run_auto_satin_debug` : option `--satin-geometry=
  legacy|parametric` (2026-08-04, défaut `legacy`).
- Tests : `tests/unit/stitch/test_satin.cpp` (dont « rail Bezier eparse ->
  points suivent la courbe, pas la corde », 2026-08-04 — vérifie que
  `fill_satin_columns`/`to_points` aplatit réellement un rail à tangentes),
  `tests/unit/stitch/test_satin_pairing_metrics.cpp` (fixtures et métriques de
  l'appariement, audit rails 2026-08-01),
  `tests/unit/auto_satin/test_columns.cpp` (§ « parametrique : ... », six
  nouveaux cas 2026-08-04 : simplification réelle, embouts arrondis dans la
  région, trident à 3 objets sans croisement, recouvrement borné,
  correspondance monotone, lignes d'angle non croisées),
  `tests/unit/auto_satin/test_pipeline.cpp`.
- `libs/satin_coverage/include/openstitch/satin_coverage/coverage.hpp` +
  `src/coverage.cpp` — `analyze_satin_coverage`, `SatinColumnInput`,
  `SatinCoverageReport`, `MissingRegion`, `SatinCoverageConfig` (Satin
  Coverage Analyzer, 2026-08-13, § ci-dessus).
- `libs/stitch_generation/include/openstitch/stitch_generation/satin.hpp` +
  `src/satin.cpp` — `SatinStation`, `satin_stations` (correspondance
  structurelle rail A/rail B exposée publiquement, extraite sans changement de
  comportement de `fill_satin_columns`, 2026-08-13).
- `libs/geometry/include/openstitch/geometry/boolean.hpp` + `src/boolean.cpp`
  — `path_set_area_um2`, `intersect_polygons`, `difference_polygons` (booléens
  NonZero généralisés `vector<PathSet> × vector<PathSet>`, trous compris des
  deux côtés, 2026-08-13).
- `libs/geometry/src/offset.cpp` — `inset_path_set`, réoriente désormais
  chaque contour (`oriented_as`) avant Clipper2 (correctif balayage
  auto-satin, 2026-08-13).
- `libs/auto_satin/src/shapes.cpp` — trou de `ring` réorienté à la
  construction (2026-08-13).
- Tests : `tests/unit/satin_coverage/test_coverage.cpp` ;
  `tests/unit/auto_satin/test_coverage_regression.cpp` (non-régression sur le
  corpus de formes historiques, 2026-08-13) ;
  `tests/unit/geometry/test_offset.cpp` (érosion d'un trou de même
  orientation que son extérieur, 2026-08-13) ;
  `tests/integration/test_pipeline.cpp` (« DIAGNOSTIC TEMPORAIRE couverture
  satin (tentabrode) », combinaison satin + repli tatami par `source_region`
  sur une image réelle, 2026-08-13, § ci-dessus).
- `libs/satin_planning/include/openstitch/satin_planning/branch_pairing.hpp` +
  `src/branch_pairing.cpp` — `continuation_cost`, `pair_branches_at_junction`,
  `decompose_into_paths`, `format_decomposition_report`, `SatinPath`,
  `JunctionPairingReport` (SGSD phase 1, appariement de branches au-dessus du
  `SkeletonGraph` existant, 2026-08-13, § ci-dessus) ; `find_edge`/`find_node`
  (recherche par id, exposées publiquement pour réutilisation par
  `region_split`).
- `libs/satin_planning/include/openstitch/satin_planning/region_split.hpp` +
  `src/region_split.cpp` — `generate_cut_candidates`, `split_region`,
  `format_region_split_report`, `SatinRegion`, `CutCandidate`, `CutAttempt`
  (SGSD phase 3, candidats de coupe + découpage réel du polygone via
  `geometry::cut_path_set`, 2026-08-13, § ci-dessus) ; garde-fou de
  satinabilité intégré à `generate_cut_candidates` + plage de recherche
  élargie (`CutCandidateParams::search_max_um` 1500→4000µm, correctif phase 4,
  2026-08-13, § ci-dessus).
- `libs/satin_planning/include/openstitch/satin_planning/region_satinability.hpp`
  et `src/region_satinability.cpp` — `check_region_satinability`,
  `check_all_regions`, `format_satinability_report`, `RegionSatinabilityVerdict`
  (SGSD phase 4, réanalyse de satinabilité d'une `SatinRegion` déjà découpée
  via `auto_satin::analyze_region`, 2026-08-13, § ci-dessus).
- `libs/satin_planning/include/openstitch/satin_planning/region_oracle.hpp`
  et `src/region_oracle.cpp` — `evaluate_region_generation`,
  `evaluate_decomposition_generation`, `format_generation_report`,
  `RegionGenerationVerdict` (SGSD phase 5, `build_satin_columns` réel +
  `satin_coverage::analyze_satin_coverage` par région, 2026-08-13,
  § ci-dessus).
- `libs/satin_planning/include/openstitch/satin_planning/region_split.hpp`
  — ajoute `CutCandidateSelector` + `CutCandidateParams::selector` (point
  d'injection phase 6, vide par défaut, comportement historique inchangé,
  2026-08-13, § ci-dessus).
- `libs/satin_planning/include/openstitch/satin_planning/beam_search.hpp`
  et `src/beam_search.cpp` — `OracleGuidedSelector`, `BeamSearchParams`,
  `BeamCandidateScore` (SGSD phase 6, recherche à faisceau locale guidée par
  l'oracle phase 5, gain mesuré de 69,9→92,3 % sur le pont du « H »,
  2026-08-13, § ci-dessus).
- `libs/satin_planning/include/openstitch/satin_planning/region_split.hpp`
  — ajoute `MergeCandidate` + `RegionSplitReport::merge_candidates`, tracés
  par un petit arbre de filiation interne à `split_region` (phase 7,
  2026-08-13, § ci-dessus).
- `libs/satin_planning/include/openstitch/satin_planning/merge_pass.hpp`
  et `src/merge_pass.cpp` — `evaluate_merge_pass`, `format_merge_pass_report`,
  `MergeDecision`, `MergePassParams` (SGSD phase 7, décision de fusion
  guidée par l'oracle phase 5, 2026-08-13, § ci-dessus).
- `libs/satin_planning/include/openstitch/satin_planning/overlap.hpp` et
  `src/overlap.cpp` — `generate_overlaps`, `format_overlap_report`,
  `RegionOverlap`, `OverlapParams` (SGSD phase 8, dilatation
  `geometry::inset_path_set` recadrée dans `MergeCandidate::merged_region`,
  aucune nouvelle primitive géométrique bas niveau, 2026-08-13, § ci-dessus).
- `libs/satin_planning/include/openstitch/satin_planning/region_routing.hpp`
  et `src/region_routing.cpp` — `route_regions`, `format_region_routing_report`,
  `RoutedRegion`, `RegionRoutingReport` (SGSD phase 9, pont vers
  `stitch_generation::route_columns` existant, aucune logique de routage
  réimplémentée, 2026-08-13, § ci-dessus).
- Tests : `tests/unit/satin_planning/test_branch_pairing.cpp`,
  `tests/unit/satin_planning/test_region_split.cpp`,
  `tests/unit/satin_planning/test_region_satinability.cpp`,
  `tests/unit/satin_planning/test_region_oracle.cpp`,
  `tests/unit/satin_planning/test_beam_search.cpp`,
  `tests/unit/satin_planning/test_merge_pass.cpp`,
  `tests/unit/satin_planning/test_overlap.cpp`,
  `tests/unit/satin_planning/test_region_routing.cpp`.
- `apps/cli/main.cpp` — `run_sgsd_debug`, sous-commande
  `sgsd-debug --shape <forme> [--pixel-size mm] [--beam-width n]` (pipeline
  SGSD complet 1-9 + comparaison chiffrée contre l'appel direct à
  `build_satin_columns`, 2026-08-13, § ci-dessus).
- `libs/satin_planning/src/region_split.cpp` — `probe_point` corrigée
  (centerline de l'arc médian plutôt que corde droite entre extrémités,
  défaut réel trouvé sur `notch` via `sgsd-debug`, 2026-08-13, § ci-dessus).
- Tests : `tests/unit/satin_planning/test_region_split.cpp` (« notch --
  chemin unique sans jonction résolu malgré une forte courbure »,
  2026-08-13).
- `libs/autodigitize/include/openstitch/autodigitize/autodigitize.hpp` —
  `AutoOptions::use_sgsd_decomposition` introduit puis retiré le même jour
  (2026-08-14, § *Intégration production* puis *SGSD exclusif* ci-dessus) ;
  remplacé par l'API publique partagée `BuiltSatinSection`,
  `SatinBuildReport`, `build_satin_sections` (point d'entrée unique pour
  `auto_digitize()` et les créations satin manuelles côté desktop).
- `libs/autodigitize/src/autodigitize.cpp` — `try_sgsd_decomposition` +
  `BuiltSection`/`sections_from_result` privés consolidés dans
  l'implémentation publique de `build_satin_sections` (branchement SGSD dans
  le pipeline de numérisation automatique, repli intégral sur l'appel direct
  si SGSD ne résout rien, 2026-08-14, § ci-dessus).
- `apps/desktop/main_window.cpp` — `createSatinObject()`,
  `createSatinObjectWithCutLine()`, `autoConvertToSatin()` migrées vers
  `autodigitize::build_satin_sections` ; `setStitchType()` (cas 2) laissée
  inchangée (sémantique « un objet, un type » incompatible avec la
  décomposition, 2026-08-14, § *SGSD exclusif* ci-dessus).
- Tests : `tests/unit/autodigitize/test_autodigitize.cpp` — le test
  « réseau en T » a d'abord été scindé en variante
  `use_sgsd_decomposition = false` + nouvelle variante par défaut (correctif
  de silence sur refus isolé vérifié par « branche squelette localement trop
  large », 2026-08-14), puis la variante « désactivé » a été retirée à la
  suppression du bascule (garantie équivalente déjà couverte par
  `tests/unit/auto_satin/test_columns.cpp`).
- `libs/satin_planning/include/openstitch/satin_planning/satin_plan.hpp` +
  `src/satin_plan.cpp` (nouveau, 2026-08-14, § *Refonte du contrat satin*
  ci-dessus) — `SatinPlanConfig`, `SatinPlanRegion`, `SatinPlan`,
  `create_satin_plan`, `format_satin_plan` : planner récursif unifié,
  seul point d'appel restant vers ce module depuis `libs/autodigitize`.
- `libs/autodigitize/include/openstitch/autodigitize/autodigitize.hpp` +
  `src/autodigitize.cpp` — `build_satin_sections` réécrit pour déléguer
  entièrement à `create_satin_plan` ; `SatinBuildReport` gagne
  `unresolved_residual` et `aggregate_coverage`, `structural_gap` recalculé
  sur la somme agrégée du résidu. `AutoOptions::use_auto_satin` redocumenté
  comme classification « AutoChoice » (§24 du plan de refonte), distincte
  d'une intention satin explicitement forcée ailleurs dans l'application.
- `libs/autodigitize/CMakeLists.txt` — `openstitch::satin_coverage` ajouté
  en dépendance PUBLIQUE (le header expose désormais
  `satin_coverage::SatinCoverageReport`).
- `apps/desktop/main_window.hpp`/`.cpp` — nouvel avertisseur partagé
  `warnAboutIncompleteSatinCoverage`, appelé par `createSatinObject()`,
  l'outil ligne de coupe et (sous forme d'aperçu pré-création plutôt que
  post-création) `autoConvertToSatin()` ; `setStitchType()` (cas satin)
  migré vers `build_satin_sections`, conserve la plus grande section sur une
  décomposition multi-régions avec message explicite plutôt qu'un repli
  silencieux sur `rails_from_contour`.
- Tests : `tests/unit/satin_planning/test_satin_plan.cpp` (nouveau, corpus
  complet + régression lettre T réelle) ; `tests/unit/autodigitize/
  test_autodigitize.cpp` (tests réseau en T et anneau rendus robustes à la
  présence ou non d'un petit repli tatami, vérifient la couverture de bout
  en bout plutôt qu'un compte exact d'objets) ; `tests/unit/satin_planning/
  test_region_split.cpp` (régression région87 mise à jour, seuil de
  reporting du résidu recalibré).

## Correctif « trace d'arête sans retour arrière » (2026-08-21)

Signalement utilisateur&nbsp;: une région convexe (décagone ~4,8×3,7&nbsp;mm)
refusée pour le satin, dialogue « Satin impossible… statut du
planificateur&nbsp;: Incomplete ». Vérifié avant de conclure quoi que ce soit
(§37&nbsp;: calculer les produits vectoriels aux 10 sommets confirme un
polygone STRICTEMENT CONVEXE — aucun sommet reflex, donc rien à décomposer
par les familles de coupe existantes) : le refus lui-même s'est avéré
correct et déjà documenté (« cercle plein/forme large refusés »,
`limitations.md`) — une forme ronde n'a structurellement pas d'axe satin
bien défini. Mais l'investigation demandée par l'utilisateur (« il reste des
bugs sur le satin ») a mis au jour un défaut réel, distinct du refus
lui-même.

**Défaut trouvé** : rejouer la géométrie exacte à travers
`auto_satin::analyze_region` montrait un amincissement (Zhang-Suen)
parfaitement connexe (31 pixels de squelette, deux extrémités détectées),
mais `build_skeleton_graph` produisait **zéro arête** entre les deux
nœuds — `estimated_length_mm` retombait à 0 (une valeur factice, jamais
mesurée), et le diagnostic « Ambiguous » se fondait sur des métriques de
secours plutôt que sur une vraie mesure. Cause racine, isolée en rejouant
l'algorithme pixel par pixel contre la grille réelle&nbsp;: sur un
« escalier » de squelette à 2&nbsp;px de large (deux pixels valides au même
pas, artefact normal de l'amincissement sur une diagonale), la marche
gloutonne de `build_skeleton_graph` (aucun retour arrière) pouvait choisir
le mauvais pixel, s'échouer dans une impasse quelques pas plus loin, et
laisser les pixels visités marqués `used` **de façon permanente** — bloquant
au passage toute tentative ultérieure depuis l'AUTRE extrémité, qui
traverse le même territoire. Un défaut de la même famille que les deux
défauts de `skeleton_graph.cpp` déjà corrigés lors de l'« audit satin
adversarial » (voir plus haut, priorité de nœud / boucle sur l'origine),
mais jamais couvert par ces correctifs-là.

**Impact réel pour CETTE région** : nul — recalculée correctement
(`estimated_length_mm=1,75&nbsp;mm`, `min_width_mm≈2,77&nbsp;mm`, élongation
≈0,63, très en dessous du seuil de 2,5), elle reste honnêtement classée
`Ambiguous`/refusée, exactement comme avant. **Impact réel plus large** :
ce défaut peut frapper N'IMPORTE QUELLE forme, y compris une forme
réellement allongée et satinable, dès que son squelette traverse un
escalier de 2&nbsp;px à un angle défavorable — une classification
« Ambiguous » ou une arête manquante pouvaient donc être de FAUX négatifs
géométriques, pas seulement affecter les formes rondes.

**Corrigé** : la marche devient une recherche en profondeur AVEC retour
arrière explicite (pile de « frames », candidats précalculés par pixel,
`used` levé et le pixel marqué « mort pour cette tentative » au retour
arrière plutôt que rendu disponible sans mémoire). Un second défaut,
DÉCOUVERT EN MESURANT APRÈS COUP plutôt que supposé correct (§37)&nbsp;: la
toute première version de ce retour arrière allouait un buffer de la
taille du masque À CHAQUE tentative de direction de départ (jusqu'à 8 par
nœud), un coût qui semblait plausible mais s'est avéré, une fois mesuré,
ne PAS être le facteur dominant — un chronométrage isolé de `analyze_region`
seul, comparé par `git stash` à la version d'avant tout correctif, a montré
un profil de temps STRICTEMENT IDENTIQUE avec et sans le correctif de
performance, prouvant que le temps déjà long observé sur certaines formes
(`t`, `y`, `cross`, `h`… jusqu'à la limite du budget wall-clock en Debug)
était un comportement PRÉEXISTANT, sans rapport avec ce correctif — la
même limite Debug-vs-Release déjà documentée en Phase 7 point 7,
simplement plus répandue qu'établi à l'époque. Le remplacement d'allocation
(compteur de génération partagé plutôt qu'un buffer réalloué) a été
conservé malgré son effet mesuré nul&nbsp;: il reste une amélioration
correcte et sans coût, pas un correctif de performance nécessaire.

**Régression permanente** : nouvelle forme nommée `thick_diagonal_blob`
dans `auto_satin::make_shape` (géométrie exacte de la région utilisateur,
volontairement non minimisée — la marche gloutonne est sensible à l'ordre
exact des pixels), testée dans `tests/unit/auto_satin/test_pipeline.cpp`
(vérifie `raw_graph.edges.size() >= 1` et `estimated_length_mm > 0`, au
pixel_size par défaut réel de l'application — 50&nbsp;µm, pas les 100&nbsp;µm
plus rapides utilisés par le reste de ce fichier de test).

**Un troisième défaut trouvé EN VALIDANT le correctif** (§37&nbsp;: ne jamais
supposer qu'un correctif est une amélioration nette sans faire tourner tout
le corpus) — `junction_with_hole` (déjà dans le corpus de torture, un trou
près d'une confluence à 3 jonctions) passait de 4 régions acceptées/93,93&nbsp;%
de couverture à **0 région, 0&nbsp;%**, en Debug ET en Release (donc pas
l'artefact Debug habituel — vérifié explicitement par `git stash` avant de
conclure). Le graphe de squelette de la région ENTIÈRE s'est avéré
STRICTEMENT IDENTIQUE avant/après correctif (mêmes 6&nbsp;nœuds, mêmes
6&nbsp;arêtes, mêmes longueurs) — la régression ne venait donc pas d'un
changement de topologie au niveau supérieur. Cause racine, isolée en lisant
`region_split.cpp`&nbsp;: `split_region` valide chaque coupe candidate en
ré-analysant le morceau isolé et en exigeant `junction_count == 0` (aucune
jonction résiduelle). Avant le correctif, une jonction résiduelle
AUTHENTIQUE dont la trace d'arête échouait silencieusement (même défaut
que ci-dessus) se retrouvait élaguée par `prune_graph` comme nœud orphelin
sans arête vivante — `junction_count` retombait alors À TORT à zéro,
validant des coupes qui n'isolaient PAS réellement une branche propre. Le
correctif expose donc une limitation RÉELLE déjà présente&nbsp;: pour cette
géométrie précise, aucune coupe candidate n'isole en vérité un morceau
sans jonction résiduelle — l'ancienne « réussite » (93,93&nbsp;% de
couverture) était construite sur une vérification cassée, pas sur une
décomposition réellement propre ; le nouveau résultat (`Incomplete`/
`Impossible` honnête, jamais un faux `Complete`) est donc le comportement
CORRECT, même s'il est numériquement moins bon. Non corrigé (§33&nbsp;: pas
de patch opportuniste du générateur/de la vérification de coupe sous la
pression d'une seule fixture) — `junction_with_hole` ajoutée à
`shapes_hitting_known_limitation()` (`test_torture_corpus.cpp`), pour une
troisième raison distincte de `two_holes` (aucune famille de coupe
applicable) et des formes à branches nombreuses (limitation de qualité de
la génération de candidats).

Non-régression&nbsp;: `test_auto_satin` (2235 assertions), `test_satin_
planning` et `test_autodigitize` complets, Debug ET Release.

## Portée de coupe automatique bornée au squelette voisin, pas au rayon local (2026-08-22)

Suite directe du signalement utilisateur ci-dessus (« il reste des bugs sur
le satin, certaines régions restent non satinables ») — mission&nbsp;: pousser
la promesse centrale de `satin_planning::create_satin_plan` (toute région non
dégénérée devrait être satinable, via décomposition récursive) au-delà de la
liste de limitations connues existante, en cherchant activement d'autres
défauts réels plutôt qu'en acceptant cette liste comme définitive (§37).

**Défaut trouvé (`comb`, fixture du corpus de torture)** : `region_split.cpp`
détache une branche à une jonction en découpant `piece` avec
`geometry::cut_path_set(piece, a, b, cut_width)` — une ligne de coupe qui
s'étend délibérément jusqu'à la diagonale de la boîte englobante de TOUTE la
région (+1&nbsp;mm de marge), conçue à l'origine pour l'outil MANUEL de
ligne de coupe (l'utilisateur vise la jonction, pas les bords exacts). Sur
`comb` (un tronc + 6&nbsp;dents parallèles partageant la même plage en Y),
cette ligne « infinie » traverse TOUJOURS les 6&nbsp;dents à la fois, quelle
que soit la distance de coupe testée le long d'une dent — `generate_cut_
candidates` rejetait donc INCONDITIONNELLEMENT chaque candidat (« la coupe
n'a pas produit exactement 2 morceaux »), et `comb` restait bloqué à
`Impossible`/0&nbsp;% de couverture.

**Premier correctif, insuffisant** : nouvelle primitive `geometry::
cut_path_set_bounded(region, a, b, reach_um, cut_width)` (`cut.cpp` factorisé
en une fonction commune `cut_band`, `reach` devenant un paramètre au lieu
d'être calculé en interne), avec `reach_um` déterminé au point de coupe par
le rayon local du squelette (transformée en distance) + une marge fixe.
Corrige bien `comb` (0&nbsp;→&nbsp;6/7&nbsp;branches isolées, 93,64&nbsp;% de
couverture) mais casse silencieusement DEUX autres cas, chacun trouvé en
faisant tourner le corpus complet plutôt qu'en supposant la correction
suffisante (§37) :

- **Lettre réelle avec contre-forme** (fixture `tests/unit/satin_planning/
  test_region_split.cpp`, coordonnées exportées d'une vraie région
  utilisateur) : le rayon local (plus proche bord dans N'IMPORTE quelle
  direction) mesurait la distance jusqu'au TROU plutôt que jusqu'au vrai bord
  EXTÉRIEUR dès que le trou était plus proche — la coupe s'arrêtait donc au
  bord du trou, laissant non coupée la matière qui continue au-delà, et la
  pièce restait connexe malgré la coupe (`1 == 4` régions au lieu de `4`, à
  TOUTES les distances testées).
- **`t`** (le cas le plus simple du corpus — une seule jonction, un seul
  barreau) : la coupe réussissait bien géométriquement, mais laissait un
  sommet reflex parasite sur le morceau « reste » juste au-delà du
  renflement de la confluence (le bras large de la barre, non atteint par
  une portée trop courte) — suffisant pour franchir le seuil de 15° de
  `ConcavityCutParams::min_reflex_turn_deg` et déclencher À TORT une
  redécomposition par `try_concavity_decomposition`, fragmentant le morceau
  « reste » en deux pièces à faible couverture (~70&nbsp;% chacune) au lieu
  d'un seul morceau à 98&nbsp;%. `create_satin_plan(shape("t"))` régressait
  de couverture agrégée &gt;90&nbsp;% avec adjacence peuplée, à 72&nbsp;%
  sans aucune adjacence.

**Root cause commune, isolée en comparant explicitement les deux échecs**
(§37&nbsp;: bissection empirique de la portée plutôt qu'un raisonnement
géométrique non vérifié — un premier raisonnement « la portée en excès est
sans effet, `Clipper2::Difference` ne fait qu'écrêter à la matière réelle »
s'est avéré FAUX, contredit en forçant `reach=100000` sur `t`, qui reproduit
EXACTEMENT le résultat historique (`179,640&nbsp;mm²`) là où `reach=3000`
donnait `179,940&nbsp;mm²` avec le sommet reflex parasite) : un simple rayon
NE PEUT PAS être à la fois assez court pour ne jamais atteindre une branche
SANS RAPPORT (`comb`) et assez long pour toujours atteindre le vrai bord
extérieur au-delà d'un renflement de confluence ou d'un trou (`t`, la
lettre) — ces deux exigences sont directement contradictoires pour une
distance scalaire unique, quelle que soit la formule (rayon local, rayon
vers le bord extérieur seul, marge fixe ou proportionnelle — chacune testée
et chacune cassant l'un des deux cas).

**Correctif retenu** : la portée redevient généreuse PAR DÉFAUT (même calcul
que l'ancien `cut_path_set` non borné — diagonale de la boîte englobante de
la pièce), mais plafonnée par la distance au squelette d'une VRAIE branche
voisine (`distance_to_other_branches`, nouvelle fonction dans
`region_split.cpp`) — en excluant explicitement les arêtes incidentes à LA
MÊME jonction que celle traitée. Cette exclusion est la clé&nbsp;: sur `t`,
les arêtes de la barre partagent la jonction du barreau détaché — jamais des
« voisines » à éviter, seulement la matière naturelle de la confluence —
donc rien ne plafonne, et la portée généreuse s'applique sans risque, EXACTEMENT
comme avant tout ce correctif. Sur `comb`, chaque dent voisine a sa PROPRE
jonction, à quelques milliers de µm — la distance plafonne donc correctement
avant d'atteindre la dent suivante, exactement comme le premier correctif
(rayon local) le faisait, mais sans son défaut de sous-estimation.

Un second plancher reste nécessaire en complément (retrouvé en revalidant le
cas de la lettre avec ce nouveau plafond seul&nbsp;: régression identique à
avant, `siblingDistance` plafonnant à ~3400&nbsp;µm quand ~5500-7000&nbsp;µm
étaient nécessaires pour atteindre le vrai bord extérieur au-delà du trou) —
`ray_boundary_distance(piece, point, direction)`, un rayon simple vers le
bord EXTÉRIEUR de la pièce (delibérément PAS les trous, qui ne représentent
jamais une branche sans rapport). La portée finale combine les trois
signaux&nbsp;: `reach = min(diagonale_généreuse, max(rayon_extérieur,
distance_branche_voisine) + marge)` quand une branche voisine existe,
`diagonale_généreuse` telle quelle sinon. Validé exact (byte-identique aux
valeurs historiques `179,64&nbsp;mm²`/`98,0-99,8&nbsp;%` de couverture sur
`t`, `4/4` régions isolées sur la lettre) tout en conservant (et même
améliorant encore, à 96,17&nbsp;%) le gain sur `comb` (`Incomplete`, jamais
`Complete` — cf. `test_torture_corpus.cpp`, qui vérifie explicitement que ce
statut reste honnête plutôt que de forcer un faux succès).

**État mesuré du reste des limitations connues après ce correctif** (§37 :
revalidé plutôt que supposé stable) — comparaison `git checkout` ciblée entre
avant/après sur les 6 fixtures de `shapes_hitting_known_performance_limit()`,
avec `prod_config()` (les mêmes paramètres que les tests dédiés) :
`star5` (6→9 régions, 92,8&nbsp;%→91,1&nbsp;% — décomposition plus complète,
couverture globale comparable), `asymmetric_star` (4→9 régions,
84,1&nbsp;%→92,0&nbsp;% — amélioration nette), `comb` (0→5 régions,
0&nbsp;%→96,17&nbsp;%, déjà détaillé ci-dessus). `E`/`multi_neck`/
`deep_channel` restent, AVANT et APRÈS ce correctif, à 0 région acceptée/
0&nbsp;% de couverture — confirmé identique par la même comparaison ciblée,
pas seulement supposé : ces trois fixtures ne partagent donc PAS la cause
corrigée ici, cohérent avec leur documentation existante (limitation de
PERFORMANCE — génération de candidats coûteuse par itération — plutôt que de
portée de coupe).

**Propagation** : `CutCandidate::reach_um` (nouveau champ) porte la portée
choisie jusqu'aux TROIS sites consommateurs de `a`/`b` (`generate_cut_
candidates` qui la calcule, `OracleGuidedSelector::operator()` dans
`beam_search.cpp` qui doit ré-évaluer chaque candidat avec la MÊME portée
que celle qui a servi à le construire, et l'application finale de la coupe
choisie dans `split_region`) — une incohérence entre ces trois sites
reproduirait exactement le défaut initial de manière plus subtile (portée
correcte à la génération, mais différente à l'évaluation ou à l'application).

**Limite assumée** : `libs/satin_planning/src/concavity_cuts.cpp` (famille
de coupe ancrée sur les sommets reflex du CONTOUR, sans graphe de squelette)
appelle toujours l'ancien `geometry::cut_path_set` non borné — en principe
exposée au même défaut que `comb` si une forme cumule plusieurs concavités
proches partageant la même plage perpendiculaire. Non corrigé ici&nbsp;:
`star5`/`E`/`multi_neck`/`deep_channel` (`shapes_hitting_known_performance_
limit()`) restent des limitations DOCUMENTÉES de PERFORMANCE (génération de
candidats de décomposition coûteuse par itération, avant épuisement du
budget) plutôt que de correction géométrique — aucune preuve empirique
(bissection, `git stash`) qu'elles partagent la root cause corrigée ici,
et §33 de la mission interdit un patch opportuniste du générateur de
candidats sous la pression d'une fixture non confirmée. À réexaminer si un
signalement réel implique concrètement `concavity_cuts.cpp`.

Non-régression&nbsp;: `test_satin_planning` (90&nbsp;cas de test, 3825
assertions en Release, 3819 en Debug) et `test_geometry` (58&nbsp;cas,
291&nbsp;assertions) complets, Debug ET Release.

## Appariement des nœuds Continuation dans `decompose_into_paths` (2026-08-28)

Suite directe de la mesure ci-dessus&nbsp;: `comb` franchit désormais le
seuil de couverture (96,17&nbsp;%&nbsp;>&nbsp;95&nbsp;%) mais reste
`Incomplete` pour une raison DIFFÉRENTE — le critère « aucun trou local
disproportionné » (`max_gap_radius_mm=0,52&nbsp;mm`, seuil `0,50&nbsp;mm`) —
à cause d'une dent qui reste en permanence fusionnée au tronc. Root cause
isolée en lisant `graph_cleanup.cpp`/`branch_pairing.cpp` plutôt que
supposée&nbsp;: le court renflement de tronc à gauche de cette dent (~4&nbsp;mm,
quasi carré) a un squelette dont la LONGUEUR d'arête est quasi nulle (une
forme carrée n'a pratiquement pas d'axe médian) malgré une aire non
négligeable — `prune_graph` l'élague donc comme « branche terminale courte »
(comportement voulu et documenté, pas un défaut en soi&nbsp;: la longueur de
squelette reste le bon signal pour la vraie parasite). Cet élagage fait
retomber le degré de la jonction voisine à 2, et `prune_graph` la reclasse
alors en `Continuation` (comportement également documenté&nbsp;:
« les jonctions redevenues de degré 2 deviennent des continuations »).

**Défaut réel, distinct de l'élagage lui-même** : `decompose_into_paths`
(`branch_pairing.cpp`) ne traite QUE les nœuds `Junction` — il appelle
`pair_branches_at_junction` pour chacun d'eux et peuple une table `(nœud,
arête) -> arête partenaire` qui permet à la marche de continuer tout droit
à travers ce nœud. Pour un nœud `Continuation` (degré 2 par construction,
puisque c'est la SEULE façon dont ce type existe — `build_skeleton_graph` ne
crée jamais de nœud pour un pixel de simple continuation), cette table
restait vide&nbsp;: la marche s'arrêtait donc À TORT à chaque nœud
`Continuation`, coupant un unique chemin physique continu en DEUX
`SatinPath` non reliés — sans qu'aucune coupe réelle ne sépare jamais la
matière entre eux (seuls les nœuds `Junction` produisent un événement de
détachement dans `region_split.cpp`). `split_region` assignait alors les
DEUX chemins au MÊME morceau non coupé (un seul accepté, l'autre marqué non
isolé), et la dent restait fusionnée en permanence — pas parce que la coupe
échouait, mais parce qu'elle n'était même jamais TENTÉE.

**Corrigé** : `decompose_into_paths` apparie aussi les deux arêtes
incidentes de chaque nœud `Continuation` (appariement trivial — un seul
choix possible, aucun coût à comparer, contrairement à
`pair_branches_at_junction` qui doit choisir entre plusieurs paires
possibles à une vraie jonction) — fidèle au NOM du type `Continuation`,
jamais traité comme un point de coupe. Corrige `comb` sans toucher à
`graph_cleanup.cpp` (l'élagage et sa reclassification par degré restent
inchangés, comportement voulu conservé) — la portée du correctif reste
localisée à la façon dont `decompose_into_paths` INTERPRÈTE un nœud déjà
démoté, pas à la décision de démotion elle-même. Non-régression&nbsp;:
`test_satin_planning` (90&nbsp;cas, 3824&nbsp;assertions Release,
3817&nbsp;Debug), `test_auto_satin` (54&nbsp;cas, 2235&nbsp;assertions,
inchangé — ce module ne dépend pas de `branch_pairing.cpp`) et
`test_autodigitize` (11&nbsp;cas, 87&nbsp;assertions) complets.

## Repli de portée sur le bord extérieur réel (2026-08-28)

Troisième et dernier correctif de cette même mission&nbsp;: `comb` était
désormais `Incomplete` pour une raison RÉSIDUELLE (`max_gap_radius_mm=
0,52&nbsp;mm`, seuil `0,50&nbsp;mm`) après les deux correctifs précédents.
Investigation élargie au reste du corpus de limitations connues
(`E`/`multi_neck`/`deep_channel`) pour comprendre si elles partagent une
cause commune&nbsp;: `E` (lettre à 3 branches du même côté d'un montant)
révèle un TROISIÈME défaut distinct dans la formule de portée.

**Défaut trouvé** : le squelette RÉEL de `E` (vérifié dans le graphe AVANT
tout élagage — pas un artefact de `prune_graph`) n'a qu'UNE seule jonction
à 3 branches&nbsp;: les montants haut et bas se combinent chacun avec leur
portion de tronc adjacente en un seul arc continu de ~32&nbsp;mm, et
rejoignent la barre du milieu au même point. Détacher la barre du milieu
exige une coupe VERTICALE (perpendiculaire à sa tangente horizontale) — or
les deux autres branches, elles, s'étendent PRÉCISÉMENT dans cette même
direction verticale, partageant la MÊME jonction que la barre détachée.
`distance_to_other_branches` (corrigé le 2026-08-22 pour `comb`/`t`) exclut
délibérément les arêtes incidentes à LA MÊME jonction — correct pour `t`
(le renflement à traverser est la matière naturelle de la confluence), mais
FAUX ici&nbsp;: ces deux arêtes sont des branches à part entière, jamais un
simple renflement, et la portée généreuse (utilisée faute de toute AUTRE
jonction dans tout le graphe) les tranchait toutes les deux (« 4 morceaux »
au lieu de 2) à chaque distance testée au-delà du tronc.

`t` et `E` partagent exactement le même signal topologique observable
(une seule jonction dans tout le graphe, donc `distance_to_other_branches`
toujours infinie) tout en exigeant des stratégies de portée OPPOSÉES — un
rayon simple vers le bord extérieur (`ray_boundary_distance`) aurait
suffi ici (le vrai bord extérieur, au-delà de la barre du milieu, se trouve
à quelques millimètres seulement dès qu'on s'éloigne du tronc), mais ce
même rayon est ce qui, à l'inverse, sous-dimensionnait `t` avant le
correctif du 2026-08-22.

**Corrigé** : plutôt que de choisir UNE formule de portée, `try_distance`
tente désormais la portée courante (généreuse/plafonnée par
`distance_to_other_branches`) EN PREMIER, et seulement si elle est REJETÉE
(mauvais nombre de morceaux ou jonction résiduelle) retente, pour la MÊME
distance, avec `ray_boundary_distance` seul (strictement plus court, sinon
la seconde tentative n'a aucune chance de réussir là où la première a déjà
échoué). Ne change RIEN pour `t` (sa portée généreuse réussit dès la
première tentative, jamais de repli déclenché) ni pour `comb` (son plafond
par squelette voisin réussit déjà). Pour `comb`, ce filet de sécurité
supplémentaire résout la dernière dent bloquée&nbsp;: **`comb` atteint
désormais `Complete`** (96,52&nbsp;% brut / 97,16&nbsp;% cœur, cinq régions
acceptées) — retirée de `shapes_hitting_known_performance_limit()`, son
test dédié réécrit en test de succès.

**Limite assumée, partielle sur `E`** : le repli débloque bien la
génération de candidats (7 candidats géométriquement valides trouvés,
contre zéro avant), mais `E` reste `Incomplete`&nbsp;: `OracleGuidedSelector`
rejette encore chacun de ces candidats (`build_succeeded=false`).

Root cause identifiée (2026-08-28, poursuite de la même investigation) :
la pièce isolée à `d=2100`&nbsp;µm (la plus favorable des 7, un rectangle
PROPRE de 10,89&nbsp;×&nbsp;4&nbsp;mm — vérifié nœud par nœud, aucun
artefact de coupe) est classée `Ambiguous` par `evaluate_satinability`
avec le refus « direction ambiguë (forme quasi circulaire) ». Cause&nbsp;:
l'élongation y est mesurée via la longueur du SQUELETTE (l'axe médian, qui
exclut les deux embouts de largeur/2 à chaque extrémité) divisée par la
largeur — soit ≈(10890-4000)/4000&nbsp;=&nbsp;1,72 — plutôt que le ratio
VISUEL longueur/largeur du rectangle lui-même (2,72&nbsp;:&nbsp;1, nettement
au-dessus du seuil de satinabilité de 2,5). Les 6 autres candidats, tous
plus courts (branche décroissante avec `d`), échouent nécessairement au
même critère. Root cause CONFIRMÉE distincte de tout ce qui précède dans
cette section — un défaut de calibration de la métrique d'élongation dans
`evaluate_satinability` (`libs/auto_satin`), pas de la portée de coupe
(`libs/satin_planning`). Non corrigé ici&nbsp;: modifier ce seuil ou cette
métrique reclasse potentiellement CHAQUE forme du corpus (portée bien plus
large qu'un correctif localisé au générateur de candidats de coupe), à
n'entreprendre qu'avec une preuve empirique sur plusieurs fixtures
réelles, jamais sous la pression d'une seule (§33). `E`/`multi_neck`/
`deep_channel` restent donc des limitations connues, désormais confirmées
ne PAS relever de la portée de coupe.

Le test dédié à `comb` reçoit un budget d'oracle explicitement généreux
(`max_oracle_evaluations=1000`) afin de vérifier la qualité atteignable sans
confondre cette vérification avec le plafond de production.

Non-régression&nbsp;: `test_satin_planning` (90&nbsp;cas, 3831&nbsp;assertions
Release, 3813&nbsp;Debug) complet.

## Décomposition topologique : jonctions de première classe, candidats multiples, fonction de coût (2026-08-30)

Refonte demandée explicitement par l'utilisateur&nbsp;: remplacer l'hypothèse
« une branche de squelette = une colonne satin » par un pipeline « forme →
analyse topologique → candidats de décomposition multiples → fonction de
coût explicite → colonnes ». Analyse préalable (exigée avant tout code)&nbsp;:
la majeure partie de cette architecture existe déjà sous le nom **SGSD**
(section « Décomposition guidée par squelette » plus haut, 2026-08-13) — ce
travail est donc une extension ciblée de SGSD, jamais un second moteur de
décomposition parallèle, déployée en 6 étapes incrémentales (degré&nbsp;≤2 →
T → Y → X → trident/multi-jonctions → boucles). Ce qui suit couvre les
étapes 1 à 3.

**Étape 1 — `SatinColumn`/`satin_column_view`** (`libs/auto_satin`)&nbsp;:
façade en LECTURE SEULE sur `SatinColumnGeometry`/`ParametricSatinObject`,
qui élimine la logique dupliquée « `parametric_columns` si non vide sinon
`columns` » déjà présente indépendamment dans `region_oracle.cpp`,
`satin_sections.cpp` et `region_routing.cpp`. `start_width`/`end_width`
dérivés de la longueur du premier/dernier barreau RÉEL (jamais fabriqués).
Vérifié avant implémentation&nbsp;: `stitch_generation::fill_satin_columns`
ne dépend d'aucun type `SatinColumnGeometry`/`ParametricSatinObject` — zéro
changement en aval. `SatinColumn` reste une projection pure, jamais
consommée par `build_satin_columns` lui-même.

**Étape 2 — `topology.hpp`** (`libs/satin_planning`)&nbsp;: `RegionClass`
(Régulier/Singulier), `JunctionType` (T/Y/X/AcuteFork/Merge/LoopConnection/
Complex), `SatinJunction`, et surtout `enumerate_decomposition_candidates`
— généralise `decompose_into_paths` en exposant TOUTES les variantes
dignes d'être construites+mesurées (jusqu'à `max_candidates_per_junction`,
défaut 3&nbsp;: chaque paire de `JunctionPairingReport::candidates`, déjà
calculée mais jusqu'ici jetée sauf l'argmin, plus une variante finale
« aucun tronc, toutes les branches indépendantes », jamais générée avant
cette refonte). `classify_junction` (degré 3&nbsp;: écart dominant entre les
deux meilleurs coûts de continuité → `T`, sinon coûts proches par symétrie
→ `Y`&nbsp;; degré 4&nbsp;: partition en 2 paires disjointes comparée à la
paire naturelle → `X` ou `Complex`) sert de signal STRUCTUREL, réutilisé
comme porte de déclenchement à l'étape 3 (voir plus bas). Non-régression
propre à cette étape&nbsp;: `t`/`cross`/`rectangle` classés correctement,
et le candidat&nbsp;0 d'`enumerate_decomposition_candidates` reproduit
TOUJOURS l'argmin de `decompose_into_paths` (auto-cohérence, jamais un
second calcul divergent pour le même cas).

**Étape 3 — `decomposition_cost.hpp`** (`libs/satin_planning`)&nbsp;: 8
termes de coût nommés (`coverage`/`continuity`/`angle`/`width`/`overlap`/
`density`/`rail_quality`/`routing`, poids explicites dans
`DecompositionCostWeights`), dont seuls `coverage_cost` et
`continuity_cost` sont RÉELLEMENT mesurés dans cette première intégration
— les 6 autres restent à 0,0, documentés comme tels plutôt que simulés.
`evaluate_decomposition_cost` construit RÉELLEMENT chaque candidat
(`split_region` puis `evaluate_decomposition_generation`, mêmes fonctions
que le reste de SGSD) plutôt que d'utiliser un proxy pré-construction seul.

**Défaut trouvé en écrivant cette fonction** : première version calculant
`coverage_cost = 1 - aggregate_coverage_ratio` produisait des valeurs
absurdes (jusqu'à -96,68). Cause&nbsp;: `aggregate_coverage_ratio`
(`region_oracle.cpp`) est un POURCENTAGE 0-100, pas une fraction&nbsp;[0,1].
Corrigé (`/100.0`), avec un commentaire explicite contre la même confusion.

**Preuve que le mécanisme sait faire gagner autre chose que l'argmin** :
la fixture `y` existante (bras à 45°/135°/270°) a déjà un appariement
dominant sous la nouvelle fonction de coût — ne démontre rien de neuf.
Nouvelle fixture `y_symmetric` (`shapes.cpp`, 3 bras strictement identiques
à 120°) construite spécifiquement pour ce test&nbsp;: avec des
`CutCandidateParams` par défaut, les 3 appariements ont un coût de
continuité quasi identique par symétrie, et le candidat runner-up
(continuité 0,433, moins bon que l'argmin à 0,296) gagne réellement sur le
coût total (0,566 contre 0,674) grâce à une meilleure couverture mesurée
(`test_decomposition_cost.cpp`).

**Branchement production (`decompose_and_recurse`, `satin_plan.cpp`,
`SatinPlanConfig::use_topology_multi_candidate`)** : pour une région à UNE
seule jonction de degré EXACTEMENT 3, compare réellement 2-3 décompositions
candidates au lieu de l'argmin seul. Deux défauts réels trouvés en
l'intégrant&nbsp;:

1. **Régression de budget** (`polygonal_cut_fixture`&nbsp;: `Incomplete`/
   53,30&nbsp;% → `Impossible`/38,70&nbsp;%, `SearchBudgetExceeded` à
   14,4&nbsp;s/10&nbsp;s). Premier essai&nbsp;: déclencher la comparaison
   coûteuse via un simple écart numérique entre les deux meilleurs coûts de
   continuité (`< 0,15`) — cet écart se produit aussi INCIDEMMENT sur des
   jonctions degré-3 issues des coupes concavité/polygonales de cette
   fixture, sans rapport avec un vrai Y symétrique, déclenchant la
   comparaison bien plus souvent que nécessaire. Corrigé en remplaçant ce
   seuil par la classification structurelle de l'étape&nbsp;2&nbsp;:
   `classify_junction(...).type == JunctionType::Y` — `polygonal_cut_fixture`
   produit alors un résultat identique avec/sans le nouveau chemin.

2. **`y_symmetric` bout en bout ne gagne PAS de couverture supplémentaire**
   — contrairement à la mesure isolée ci-dessus. Cause&nbsp;: `decompose_
   and_recurse` enrichit TOUJOURS ses `CutCandidateParams` des coupes
   « séparateur de jonction » du moteur Legacy (§14, sommet reflex RÉEL du
   contour, calculées indépendamment du choix topologique) avant même de
   comparer les candidats — avec ces coupes réelles, les deux décompositions
   candidates de `y_symmetric` convergent vers un résultat final identique
   (couverture=0,136/continuité=0,296 pour l'argmin contre
   couverture=0,081/continuité=0,433 pour le runner-up, mais 0,568 contre
   0,595 au total → l'argmin regagne). Le mécanisme est donc vérifié
   correct et sans régression, mais pas encore démontré comme un gain de
   couverture bout en bout sur le corpus actuel&nbsp;: attendu plutôt des
   étapes 4/5 (croix/trident), où le choix topologique influence la
   construction bien au-delà des seules coupes de jonction. `use_topology_
   multi_candidate` reste activé par défaut&nbsp;: infrastructure correcte,
   sans coût de qualité mesuré, posant les bases des étapes suivantes.

**Fausse alerte écartée en validant bout en bout** : une exécution complète
de `test_satin_planning` a montré `y_symmetric` avec une couverture
DIFFÉRENTE selon que le drapeau soit actif ou non (0,904 contre 0,928) —
en apparence une régression réelle. Vérifié AVANT de conclure (§37)&nbsp;:
5&nbsp;appels isolés répétés dans le même process, puis un fort
préchauffage (24&nbsp;plans lourds calculés juste avant, dans le même
process) donnent tous les deux `oracle_evaluations=16` et une couverture
IDENTIQUE à 6 décimales — ni contamination inter-tests ni non-déterminisme
du mécanisme lui-même. La seule exécution déviante coïncidait avec une
compilation Debug lancée en tâche de fond CONCURRENTE sur la même
machine&nbsp;: le filet de sécurité `PlanningBudgetState::max_planning_
wall_clock_ms` (§18, déjà réel — cf. `SearchBudgetExceeded` ci-dessus) a
biaisé la mesure sous contention CPU réelle, un comportement attendu du
budget existant, pas un défaut de cette étape. Retenu comme rappel&nbsp;:
même pattern déjà en place pour `comb`/« réseau en T » (budget wall-clock
explicitement généreux dans les tests dédiés) — un test qui mesure une
couverture bout en bout doit soit tolérer une marge généreuse, soit
préférer une preuve indépendante du temps réel (ex&nbsp;:
`oracle_evaluations`, un compte, jamais soumis à la contention CPU).

Non-régression&nbsp;: `test_satin_planning` (113&nbsp;cas, 3968&nbsp;assertions
Release, 111&nbsp;cas/3956&nbsp;assertions Debug) et `test_auto_satin`
(58&nbsp;cas, 2505&nbsp;assertions Release) complets.

## Étape 4 (croix) : infrastructure topologique posée, limite architecturale réelle trouvée avant tout branchement (2026-08-30)

Suite directe de l'étape 3 ci-dessus&nbsp;: `decompose_into_paths` documente
depuis l'étape 2 que, pour une jonction de degré&nbsp;≥4, « les appariements
multiples (ex&nbsp;: A↔C et B↔D simultanément) sont laissés à une phase
ultérieure&nbsp;: ils peuvent produire des colonnes qui se croisent
géométriquement au centre de la jonction, ce que la phase&nbsp;1 ne vérifie
pas encore ». Cette étape visait à lever cette limitation pour une croix
(4&nbsp;branches, degré&nbsp;4, classée `JunctionType::X`).

**Infrastructure posée** (correcte et testée, sans changement de
comportement historique)&nbsp;: `JunctionPairingReport::secondary_pair` et
`JunctionOverride::forced_secondary_pair` (`branch_pairing.hpp`) —
généralisent le mécanisme d'override de l'étape&nbsp;2 pour représenter DEUX
paires simultanées traversant la même jonction, `secondary_pair` restant
TOUJOURS vide pour tout appelant historique (T/Y, degré&nbsp;3) et pour le
calcul naturel de `pair_branches_at_junction` lui-même (qui ne retient
toujours qu'une seule paire — seul un override explicite peut le renseigner).
`decompose_into_paths` traite `secondary_pair` exactement comme
`selected_pair` dans sa carte de continuation (la marche produit alors 2
`SatinPath` au lieu de 3, un par paire traversante). `enumerate_
decomposition_candidates` génère désormais, pour un nœud de degré EXACTEMENT
4, une variante supplémentaire « deux traversées simultanées » (la meilleure
des 3 partitions possibles en 2 paires disjointes, réutilisant le même calcul
que `classify_junction` — factorisé en `disjoint_pair_partitions`/`best_
dual_through_partition`), en réduisant d'autant le nombre de variantes
« un seul trunk » testées pour rester dans le même budget par défaut (3
candidats&nbsp;: 1&nbsp;trunk simple + 1&nbsp;deux-traversées + 1&nbsp;aucun
trunk). `compute_continuity_cost` (`decomposition_cost.cpp`) compte
`secondary_pair`, quand présent, comme un terme SUPPLÉMENTAIRE dans sa
moyenne, jamais à la place du premier — n'affecte aucune jonction T/Y
existante.

**Défaut réel trouvé en tentant de brancher cette variante en production**
(avant d'écrire le moindre test de non-régression prétendant que « la croix
s'améliore ») : `split_region` (`region_split.cpp`) dérive la TOTALITÉ de ses
événements de coupe de `JunctionPairingReport::detached` — une coupe par
arête détachée, amputée du « reste ». Un candidat « deux traversées
simultanées » ne détache RIEN par construction (les 4&nbsp;arêtes
appartiennent à l'une des deux paires retenues) : `split_region` ne génère
alors AUCUNE coupe, et toute la région est traitée comme UNE seule pièce
indivise que `try_local_satin` construit très mal (un « + » entier comme un
seul rail). Mesuré sur `cross`&nbsp;: le candidat « deux traversées »
obtient couverture=0,094/continuité=0/total=0,189, contre
couverture=0,021/continuité=0/total=0,043 pour le trunk simple — un facteur
4, pas un cas limite. Ce n'est pas un défaut de réglage mais exactement la
limite prédite par le commentaire cité en ouverture&nbsp;: réaliser cette
variante correctement exige que chaque paire devienne sa PROPRE colonne
construite sur la région ENTIÈRE non coupée, avec un recouvrement DÉLIBÉRÉ
au centre (même principe que `overlap.hpp`, mais comme stratégie de
CONSTRUCTION plutôt que de correction a posteriori) — une nouvelle
`RailConstructionMethod`, hors de portée d'une étape purement topologique.

**Décision** (§33&nbsp;: jamais de patch opportuniste sous la pression d'une
seule fixture) : la variante « deux traversées simultanées » N'EST PAS
branchée dans `decompose_and_recurse` — brancher une comparaison qui ne peut
aujourd'hui QUE perdre serait un coût de budget pur sans aucun bénéfice
possible, l'inverse de la discipline « construire puis mesurer » de ce
fichier. `cross` continue de passer par le chemin historique
(`decompose_into_paths`, argmin de continuité), inchangé&nbsp;: toujours
`Complete` en Release, marginal en Debug (déjà documenté, cf. le test
« budget généreux » plus haut). Un test dédié
(`evaluate_decomposition_cost : cross -- deux traversées simultanées perd`,
`test_decomposition_cost.cpp`) fige ce résultat comme garde-fou explicite —
si le trunk simple cessait de gagner nettement sans qu'une vraie méthode de
construction par recouvrement n'ait été ajoutée, ce serait un signal à
examiner, pas une amélioration à accepter telle quelle.

**Reporté** : la réalisation réelle de « deux traversées simultanées »
(construction par recouvrement plutôt que par coupe disjointe) est reportée
aux étapes 5/6 du plan de refonte, qui anticipent déjà ce même besoin de
recouvrement délibéré pour les régions singulières (trident/boucles).

Non-régression&nbsp;: `test_satin_planning` (114&nbsp;cas, 3999&nbsp;assertions
Release, 3989&nbsp;assertions Debug) complet.

## Étape 5 (trident/multi-jonctions) : le « résidu » recouvre en réalité deux problèmes distincts (2026-08-30)

Avant toute implémentation (§21/§22 du brief de refonte&nbsp;: analyser
d'abord), mesure de la géométrie RÉELLE du résidu non couvert
(`SatinPlan::unresolved_residual`, dérivé de la mesure finale de couverture —
jamais une supposition) sur les formes ciblées par cette étape&nbsp;:

| Forme | Statut | Résidu | Répartition |
|---|---|---|---|
| `star5` | Incomplete | 6,5&nbsp;% | 39 éclats, le plus gros 5,3&nbsp;mm² |
| `comb` | Complete | 3,5&nbsp;% | 12 éclats, le plus gros 2,0&nbsp;mm² |
| `trident` | Complete | 4,4&nbsp;% | 9 éclats, le plus gros 4,8&nbsp;mm² |
| `E` | Incomplete | **100&nbsp;%** | 1 pièce — la forme entière, rien construit |
| `multi_neck` | Incomplete | **100&nbsp;%** | idem |
| `two_holes` | Impossible | **100&nbsp;%** | idem |

**Deux problèmes différents, pas un seul.** Sur `star5`/`comb`/`trident`, le
résidu est réel mais MARGINAL (3-6,5&nbsp;% de la surface, jamais une seule
pièce mais des dizaines de petits éclats ANGULAIRES) — chaque jonction est
déjà résolue en plusieurs colonnes qui, individuellement, couvrent bien leur
propre branche ; il ne manque que la matière triangulaire au voisinage
immédiat de la confluence, là où 3 branches ou plus se rejoignent. Sur
`E`/`multi_neck`/`two_holes`, RIEN n'est construit du tout&nbsp;: le
planificateur tente de faire tenir la forme ENTIÈRE (par exemple les 2
montants + la barre du milieu de `E`) sur une seule interprétation d'axe, ce
qui échoue catastrophiquement (13&nbsp;% de couverture brute mesurée sur
`E`, `sgsd-debug --shape E` : aucune coupe de la barre du milieu n'est
acceptée par le sélecteur, malgré des candidats géométriquement valides).
La correspondance de contour (DTW) anticipée par le plan de refonte cible
spécifiquement ce SECOND cas — un travail nettement plus risqué et encore
non résolu par cette étape (voir « Reporté » plus bas).

**Corrigé ici (premier cas — les éclats de jonction)** : `generate_overlaps`
(phase&nbsp;8 SGSD) et sa consommation dans `create_satin_plan`
(`extend_columns_into_known_overlaps`) ne couvraient que les paires de
régions ISSUES D'UNE MÊME COUPE (`RegionSplitReport::merge_candidates`) —
une jonction à 3+&nbsp;branches laisse un résidu triangulaire entre des
« cousins » du même nœud de jonction, jamais adjacents par une seule coupe
binaire (l'arbre de décomposition est binaire, la jonction ne l'est pas).
`extend_toward` (déjà le bloc de construction du recouvrement pairwise —
dilate de `overlap_distance` puis recadre dans `bounds`) est désormais
exposée publiquement et réutilisée avec `bounds` = la FORME SOURCE ENTIÈRE
plutôt que la seule géométrie d'avant-coupe d'UN voisin — strictement plus
généreux (`source` ⊇ `merged_region` d'une paire), jamais une invention de
matière (le recadrage Clipper2 garantit de rester dans le tissu réel).
Appliqué à CHAQUE région feuille, après le recouvrement pairwise existant
(chaque région part de son meilleur état connu), avec la même règle
« jamais de dégradation silencieuse » (repli sur l'original si la
reconstruction échoue ou couvre moins bien).

Gain mesuré, sans régression de statut sur le corpus complet (Debug ET
Release)&nbsp;: `trident` 95,65&nbsp;%→98,08&nbsp;%, `star5`
93,50&nbsp;%→95,79&nbsp;%, `comb` 96,52&nbsp;%→97,33&nbsp;%. `t`/`y`/`cross`/`h`
(déjà `Complete`) s'améliorent aussi marginalement, sans effet sur leur
statut. `polygonal_cut_fixture` (limitation connue, sans rapport avec une
jonction à haut degré) reste inchangée, comme attendu.

**Reporté** : le second problème (`E`/`multi_neck`/`two_holes`, refus total)
reste entier — c'est lui la vraie justification de la correspondance de
contour prévue par le plan de refonte, pas les éclats corrigés ici. Root
cause partielle déjà isolée (`sgsd-debug`)&nbsp;: sur `E`, la coupe qui isole
la barre du milieu est rejetée à toute distance courte (jonction
résiduelle) et, une fois géométriquement valide à distance plus longue,
rejetée quand même par le sélecteur — la pièce « reste » qui en résulterait
(le reste de la lettre, toujours pas une géométrie simple) échoue elle
aussi localement. Nécessite une méthode de construction qui ne suppose
JAMAIS un axe unique sur la région entière — hors périmètre de cette
étape, prototypage isolé requis avant tout branchement (§ risque #1 du plan
de refonte).

Non-régression&nbsp;: `test_satin_planning` (116&nbsp;cas, 4024&nbsp;assertions
Release, 4010&nbsp;assertions Debug) complet.

## Root cause précise du refus total sur « E » : un coude à 90° fait exploser la largeur mesurée, pas une histoire de jonction (2026-08-30)

Poursuite directe de l'investigation ci-dessus. Hypothèse testée
isolément (§37&nbsp;: mesurer, jamais supposer) avant d'aller plus loin&nbsp;:
et si le vrai blocage n'était PAS la coupe de la barre du milieu, mais le
tronc lui-même une fois isolé&nbsp;? Construit directement la forme en
« &nbsp;] » (montant + barre haute + barre basse de `E`, SANS la barre du
milieu) et appelé `build_satin_columns` dessus, indépendamment de toute
coupe ou de tout planificateur.

**Résultat sans appel&nbsp;: refus total, même sans aucune jonction**
(`jonctions_squelette=0` — un simple ruban courbé n'a pas de nœud de
squelette). `compute_column_stations` rapporte&nbsp;: `colonne refusee :
trou de 2471&nbsp;um entre stations axe #23 et #28 (largeur superieure a
max_width)`. Ce n'est donc PAS un problème de jonction, PAS un problème
de topologie à 3+&nbsp;branches — c'est un défaut géométrique dans la
méthode axe→normale→intersection elle-même&nbsp;: `CrossSectionFailure::
TooWide` est déjà un cas nommé et documenté (« normale quasi parallèle au
bord ») exactement pour ce scénario. À chaque coude à 90°, la tangente
locale est calculée par différence centrée
(`axis[i+1] - axis[i-1]`, `satin_column.cpp`), qui devient une direction
DIAGONALE quand la fenêtre de calcul chevauche le coude — la normale
perpendiculaire correspondante balaie alors quasi parallèlement à l'un des
deux bords, parcourant une distance bien plus grande que la largeur RÉELLE
de la branche avant de toucher le bord opposé. Le défaut touche
PLUSIEURS stations consécutives (4 dans le cas mesuré, pas une seule) —
au-delà de la fenêtre de la différence centrée autour du sommet.

**Pourquoi ce n'est pas corrigé ici.** `compute_column_stations` documente
déjà, en commentaire, une décision délibérée et déjà coûteuse à
apprendre&nbsp;: un échec ISOLÉ (une seule station) est comblé par
interpolation (`interpolate_station`), mais un GROUPE d'échecs consécutifs
refuse la colonne ENTIÈRE plutôt que de reconnecter silencieusement deux
stations lointaines — cette reconnexion silencieuse est exactement ce qui
produisait rails discontinus, éventails et morceaux partiels sur les
formes concaves lors d'un audit antérieur (cf. plus haut dans ce
document). Étendre naïvement le pontage à un groupe de plusieurs stations
reviendrait à défaire ce garde-fou pour TOUTE forme du corpus, pas
seulement `E` — cette fonction est partagée par absolument tous les
objets satin, Legacy et Parametric. Le bon correctif ciblé (probablement
une direction de section transversale en biseau/bissectrice au coude,
plutôt que la tangente par différence centrée brute) doit être prototypé
et mesuré isolément contre le corpus complet (`test_columns.cpp`,
28&nbsp;cas, ET le corpus de torture) avant tout branchement — même
discipline que la correspondance de contour elle-même (§ risque #1 du
plan de refonte), pas une correction ponctuelle sous la pression d'une
seule fixture (§33).

**Portée réelle de cette découverte** : distincte du cas `multi_neck`
(vérifié séparément&nbsp;: 0 jonction, 1 seul arc de squelette — un pur
problème de variation de largeur le long d'un ruban simple, 40,69&nbsp;%
de couverture brute mesurée en isolant `sgsd-debug`, causé par les
transitions largeur fine/large des étranglements, PAS par un coude) et de
`two_holes` (aucune famille de coupe applicable à 2+&nbsp;trous, un
problème encore différent). Les trois formes partagent le même symptôme
de surface (100&nbsp;% de résidu) mais relèvent de TROIS causes
distinctes — aucun correctif unique ne les résoudra toutes les trois.

## Deux hypothèses de correctif pour le coude à 90° testées et REJETÉES (2026-09-01)

Prototypage isolé (§21/§22&nbsp;: mesurer avant de brancher) de deux
correctifs plausibles pour la root cause ci-dessus, chacun testé
DIRECTEMENT contre le tronc en «&nbsp;]&nbsp;» isolé de `E` avant tout
branchement dans `build_satin_columns`.

**Hypothèse 1 — tangente à sens unique en repli** : `station_cross_section`
tente la tangente par différence centrée (comportement historique)
puis, uniquement si `TooWide`, retente avec la tangente entrante seule
puis sortante seule. **Résultat : AUCUN changement** — échec identique à
l'octet près (« trou de 2471&nbsp;µm entre stations axe #23 et #28 »).
Les deux tangentes à sens unique échouent elles aussi en `TooWide` à
CHAQUE station du groupe&nbsp;: le problème n'est donc pas la direction de
la tangente au point d'échantillonnage.

**Hypothèse 2 — désactiver le lissage Chaikin de l'axe**
(`axis_smoothing_iterations=0`) : si le lissage étalait le coude sur
plusieurs échantillons avant même le calcul de section, le désactiver
devrait révéler un sommet net et resoudre le probleme. **Résultat :
AUCUN changement non plus** (trou quasi identique, 2468&nbsp;µm). Le
lissage de l'axe n'est donc pas la cause.

**Ce que ces deux rejets apprennent réellement** : le problème n'est ni
la tangente locale ni le lissage de l'axe, mais plus probablement une
propriété structurelle de `cross_section` elle-même près d'une
transition de largeur en T (spine 4&nbsp;mm → barre 18&nbsp;mm) — le rayon
perpendiculaire, quelle que soit sa direction locale, traverse
l'encoche concave interne du coude et ressort loin sur le bord convexe
externe, mesurant une largeur qui n'a plus de rapport avec la largeur
réelle du ruban à cet endroit. Une piste plus prometteuse mais non
testée&nbsp;: plafonner localement `max_width` près d'un coude détecté
(angle de tangente au-delà d'un seuil) par la largeur des stations
voisines déjà valides, plutôt que par le plafond global — mais **cela
reste une hypothèse non vérifiée**, à prototyper isolément comme les
deux précédentes avant tout branchement. Les deux tentatives ci-dessus
ont été retirées intégralement (`git checkout`, aucune trace en
production) — rien n'est resté branché sans preuve de fonctionnement.

Aucune régression possible à signaler (les deux tentatives ont été
testées puis retirées avant tout commit de code de production).

## Troisième hypothèse : elle RÉSOUT « E » mais casse « trident » (2026-09-04)

Troisième prototype isolé, suite directe des deux rejets ci-dessus.
Constat qui a orienté cette hypothèse&nbsp;: dans les deux tentatives
précédentes, la normale reste PERPENDICULAIRE À LA TANGENTE (qu'elle
soit calculée par différence centrée ou à sens unique) — jamais remise en
cause elle-même. Or `cross_section` cherche l'intersection la PLUS
PROCHE de chaque côté sur toute la droite portée par cette normale ; si
cette droite précise traverse l'encoche concave du coude avant de
ressortir sur le bord convexe externe de l'autre bras, AUCUN choix de
tangente ne change la droite qui échoue — il faut changer l'ANGLE de
la normale elle-même.

**`station_cross_section`, v3** : sur un échec `TooWide` de la normale
stricte, teste une série d'angles voisins (±5° à ±40° par pas de 5°,
16&nbsp;candidats) et garde le résultat le plus ÉTROIT parmi tous les
succès (pas le premier) — la mesure la plus proche de la largeur locale
réelle est la plus plausible. `st.tangent` suit la normale réellement
retenue (cohérence railA/railB/barreaux en aval).

**Résultat sur le tronc isolé de « E »&nbsp;: succès complet.** Plus
aucun refus — 1 objet construit. `create_satin_plan("E")` complet passe
de 100&nbsp;% de résidu à **`Complete`, 98,03&nbsp;% de couverture**.
Progression mesurée en resserrant le pas angulaire&nbsp;: à ±10/20/30°
(6 candidats), le trou residuel tombe de 2471&nbsp;µm (rejet total) à
2572&nbsp;µm après nettoyage anti-croisement — juste AU-DESSUS du seuil
`max_station_gap_ratio&nbsp;×&nbsp;station_spacing` (2500&nbsp;µm par
défaut) ; resserrer à ±5° passe sous ce seuil et la colonne entière
passe.

**Mais régression réelle sur `trident`** (`test_auto_satin`, corpus
complet) — 3&nbsp;échecs sur 58&nbsp;cas, tous sur la même forme&nbsp;:
`satin_column_view` (mode Legacy), `test_columns.cpp` (« exactement
3&nbsp;objets independants »), `test_coverage_regression.cpp`. Message
Legacy&nbsp;: `colonne refusee : trou de 5260 um entre stations axe #11
et #22 (largeur inferieure a min_satin_width)` — un refus `TooNarrow`,
PAS `TooWide` (`station_cross_section` ne déclenche sa recherche
d'angles voisins que sur `TooWide`, jamais directement sur `TooNarrow`)&nbsp;:
la régression est donc un effet de bord INDIRECT — choisir un angle
différent à une station donne des rails positionnés différemment, ce qui
change la forme du quadrilatère avec la station suivante et peut
déclencher `TooNarrow` ou le nettoyage anti-croisement plus loin sur
l'axe, sur une branche qui s'effile légitimement vers une pointe
(exactement le cas de `trident`, cf. le commentaire existant sur le
plancher `min_satin_width` : « les stations proches d'un bout OUVERT
rétrécissant légitimement vers zéro… ne sont PAS concernées », sauf que
cette hypothèse-ci les concerne bel et bien indirectement).

**Décision** : retirée intégralement (`git checkout`, aucune trace en
production) — `trident` est un garde-fou explicite du plan de refonte
(« doit rester Complete »), une régression dessus n'est jamais
acceptable même pour résoudre une limitation connue ailleurs. Piste
retenue pour une suite éventuelle&nbsp;: restreindre la recherche
d'angles voisins aux stations dont le VOISINAGE (avant/après) a une
tangente stable (pas de rétrécissement en cours) — distinguerait un
vrai coude à angle droit (E) d'un effilement légitime en pointe
(trident), mais **reste une hypothèse non vérifiée**, à prototyper et
mesurer contre le corpus complet (`test_auto_satin` ET
`test_satin_planning`, Debug ET Release) avant tout nouveau branchement.

Aucune régression committée&nbsp;: la tentative a été testée puis
intégralement retirée avant tout commit de code de production, comme les
deux précédentes.

## Étape 6 (boucles/complexe) : « two_holes » a déjà un repli complet et correct, sans correspondance de contour (2026-09-04)

Avant tout prototypage (§21/§22&nbsp;: analyser d'abord) — investigation de
`two_holes` (rectangle 60×30&nbsp;mm, 2 trous circulaires de 5&nbsp;mm
séparés), la forme ciblée par l'étape 6.

**Root cause du statut `Impossible`** : `sgsd-debug --shape two_holes`
révèle un squelette à 2&nbsp;jonctions, 0&nbsp;extrémité, dont un chemin
qui EST UNE VRAIE BOUCLE (« chemin 1 : arcs&nbsp;[0,&nbsp;1], nœuds&nbsp;
[0,&nbsp;1,&nbsp;0] » — parcourt un nœud puis y revient), topologie
totalement absente des étapes précédentes. Chaque coupe candidate testée
détache une branche de ~1000&nbsp;mm² (essentiellement la moitié du
rectangle autour d'un trou) — jamais une VRAIE fine branche satin — et
`split_region`/le sélecteur rejette chacune (`aucune coupe valide,
branche non isolee`, même symptôme que « E », cf. plus haut). Root cause
RÉELLE, distincte de « E »&nbsp;: cette forme n'a structurellement AUCUNE
branche satin-shaped à extraire — un rectangle large percé de trous est
intrinsèquement un candidat TATAMI (remplissage de surface autour
d'obstacles), pas satin (rubans étroits le long d'un axe). Aucune méthode
de décomposition satin, aussi sophistiquée soit-elle, ne peut produire
de « colonnes satin partielles » significatives sur une géométrie qui
n'en contient tout simplement pas.

**Vérifié séparément** : le repli tatami existant dans l'application
(§23 du plan de refonte satin, `MainWindow::askAboutIncompleteSatinCoverage`
→ `appendTatamiFallbackObjects`) est gated UNIQUEMENT sur
`unresolved_residual`/l'aire de la région — jamais sur `SatinPlanStatus`.
Il se déclenche donc IDENTIQUEMENT que le statut soit `Incomplete` ou
`Impossible`. Mesuré au niveau bibliothèque (`tests/unit/stitch/
test_generate.cpp`, un objet `TatamiParams` directement sur la géométrie
`two_holes`, trous inclus)&nbsp;: `generate_sequence` produit une
séquence complète et correcte — couverture réelle de la forme entière,
**zéro point à l'intérieur de l'un ou l'autre trou** (vérifié
explicitement, jamais supposé). Concrètement, pour l'utilisateur&nbsp;:
créer un satin sur `two_holes` déclenche déjà le dialogue §23
(0&nbsp;% converti en satin, 100&nbsp;% résiduel), et choisir « Utiliser
tatami pour le reliquat » remplit CORRECTEMENT et COMPLÈTEMENT toute la
forme — un résultat pleinement utilisable, déjà disponible aujourd'hui,
sans le moindre changement de code.

**Conclusion** : l'étape 6 telle que formulée dans le plan de refonte
(« `two_holes` doit passer d'`Impossible` à au moins `Incomplete` avec
colonnes partielles ») ne correspond pas à un manque RÉEL côté
utilisateur — c'est une limitation de vocabulaire interne
(`SatinPlanStatus::Impossible` au niveau `satin_planning`) déjà
totalement absorbée par le repli existant au niveau application. La
correspondance de contour dédiée (le travail le plus risqué du plan,
jamais entamé faute de cible réelle qui la justifie clairement — cf.
l'investigation « E » ci-dessus, où le vrai blocage s'est avéré être un
défaut de mesure de largeur aux coudes, pas un besoin de correspondance
de contour non plus) reste donc un investissement à ne déclencher que
lorsqu'une forme réelle et mesurée en a authentiquement besoin, jamais
pour satisfaire un gate formulé avant l'investigation.

Non-régression&nbsp;: `test_stitch` (187&nbsp;cas, 1520&nbsp;assertions)
complet, nouveau test dédié inclus.

### `auto_digitize_vectors` : AutoChoice sans segmentation, pour l'import SVG direct (2026-09-12)

Demande utilisateur, suite à l'import SVG natif (`libs/formats/src/
svg_import.cpp`, § plus haut dans ce document) : pouvoir lancer
« Numérisation automatique » (§24, `AutoChoice`) directement sur les objets
vectoriels d'un SVG importé, sans jamais passer par une segmentation
pixel — « comme si on avait skip la partie segmentation ». Avant ce
correctif, `MainWindow::autoDigitize()` refusait purement et simplement
tant que `project_.segmentation` était absent, message « Segmentez
d'abord l'image » — un message trompeur pour un document sans image du
tout.

**Root cause du couplage** : `autodigitize::auto_digitize(seg, ids,
options)` mélangeait deux responsabilités dans une seule boucle — (1)
itérer les régions d'une `Segmentation`, les vectoriser
(`vectorization::vectorize_region`), et (2) classifier chaque morceau
vectorisé en satin/tatami/contour (§24) puis construire les objets de
broderie correspondants, avec repli tatami sur reliquat satin non
couvert. Seule (1) a réellement besoin d'une `Segmentation` ; (2) ne
prend en entrée qu'un `geometry::PathSet` déjà vectorisé — exactement ce
qu'un `document::VectorObject` importé depuis un SVG fournit déjà.

**Correctif** : extraction de (2) dans une fonction libre
`classify_and_build_embroidery(main, RegionSource, ids, options, result)`
(`libs/autodigitize/src/autodigitize.cpp`, namespace anonyme) — `RegionSource`
porte l'id du vecteur, sa couleur, un libellé pour les noms/avertissements
(« Région 3 » ou le nom de l'objet importé), et un `RegionId` optionnel
(présent seulement côté segmentation, reporté sur un éventuel vecteur de
repli pour que `tests/integration/test_pipeline.cpp` continue de pouvoir
regrouper repli et couverture satin par région d'origine). `auto_digitize`
devient un simple appelant de cette fonction après vectorisation ;
nouvelle fonction publique `auto_digitize_vectors(vectors, ids, options)`
l'appelle directement sur des `VectorObject` déjà existants — **aucun
changement de comportement pour la voie segmentation** (même fonction
partagée, mêmes chemins de code, seule la source du morceau à classifier
change).

**Différence assumée entre les deux entrées** : `auto_digitize` crée
toujours un nouvel objet vectoriel pour la géométrie qu'il vient de
vectoriser (§ comportement historique) ; `auto_digitize_vectors` n'en crée
JAMAIS pour son entrée (elle existe déjà dans le document de l'appelant)
— seul un reliquat satin non couvert peut encore ajouter un vecteur de
repli, avec la même garantie de couverture que la voie segmentation.

**Câblage `apps/desktop`** : `MainWindow::autoDigitize()` détecte l'absence
de `project_.segmentation` et, si `project_.vector_objects` n'est pas vide,
appelle `auto_digitize_vectors` au lieu de refuser. La boîte de dialogue
« fond présumé » (`skip_largest_region`) ne s'affiche que côté
segmentation — un SVG n'a pas de notion de fond de pixels. Le message
d'erreur mis à jour mentionne désormais les deux chemins d'entrée
possibles (« Segmentez d'abord l'image... ou importez un fichier SVG »).

Non-régression&nbsp;: `test_autodigitize` (17&nbsp;cas, 6 nouveaux pour
`auto_digitize_vectors`, dont un test parité forme-par-forme avec les cas
segmentation équivalents), `test_pipeline` (vérifié manuellement que le
regroupement par `source_region` des replis tatami reste correct — les
tests DIAGNOSTIC TEMPORAIRE de ce fichier échouent tous par construction,
`CHECK(false)` délibéré, non liés à ce correctif), nouveau test bout en
bout `autoDigitizeAfterOpenSvgClassifiesVectorObjectsDirectly`
(`tests/unit/desktop/test_main_window.cpp`) : import SVG réel puis
`autoDigitize()` sans dialogue, vérifie une classification satin correcte
sans jamais traverser image/segmentation.
