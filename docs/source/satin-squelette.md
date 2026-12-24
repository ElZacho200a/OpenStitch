# Satin par squelette et traversées orientées

Public : développeur, mainteneur. État : **moteur de référence de l'auto-satin**,
**non validé sur machine**. Ce chapitre décrit l'implémentation réelle
(`libs/auto_satin/src/skeleton_satin.cpp` et fichiers voisins) ; la spécification
de conception et le registre complet des problèmes sont dans
`specs/plans/satin-squelette-traversees.md`.

## Pourquoi l'ancien auto-satin a été remplacé

L'ancien moteur construisait **deux rails** le long du squelette, les appariait
(`ladder_correspondence`), posait des barreaux, réparait les jonctions, puis
validait la couverture. Il a été retiré de l'auto-numérisation (commit `18de427`)
parce que ses résultats polluaient le dessin : éligibilité trop permissive
(`2A/P ≤ largeur max`), couverture partielle acceptée, mosaïque de sections satin
et de pièces de tatami de repli.

Limites concrètes de cette architecture, toutes documentées dans `satin.md`
(archive) : rails inversés ou croisés, barreaux non triés, ajustement paramétrique,
décomposition récursive coûteuse (SGSD, 16 à 44 s sur une image réelle), formes
branchées jamais complètes (`multi_neck`, `star5`, `comb`, `E`).

Un fait structurant : les « rails » étaient déjà les extrémités de cordes
perpendiculaires au squelette. Le nouveau moteur garde cette primitive de mesure
mais supprime la construction de rails, l'appariement et la décomposition. Les
problèmes de **géométrie** (jonctions, coudes, pointes, bruit du squelette) ne
disparaissent pas avec elle : ils sont traités explicitement (ci-dessous).

## Principe

Pour une région Ω et son squelette (Zhang-Suen, `SkeletonGraph` élagué) :

1. Chaque chaîne d'arêtes du squelette (les nœuds de degré 2 ne sont pas des
   coupures) donne un **axe** lissé, paramétré par sa longueur d'arc.
2. On échantillonne l'axe. À chaque échantillon `P(s)`, une **orientation** `g(s)`
   définit la droite `P + t·(cos g, sin g)`.
3. La droite est intersectée avec la région ; la **corde** est l'intervalle
   intérieur qui contient `P`. Ses extrémités `A` et `B` sont les points de la
   traversée, sans rail ni appariement.
4. Les traversées d'une colonne passent par les finitions communes du satin
   (`finish_satin_stations` : terminaisons, points courts, sous-couches,
   compensation, fractionnement, sauts, verrous).

Trois grandeurs distinctes, jamais confondues : l'abscisse `s` sur l'axe,
l'espacement `ρ` entre traversées, la longueur `L` d'un point de broderie.

## Orientation `g(s)`

- **Défaut, par branche** : `g = α(s) + π/2` (perpendiculaire à la tangente).
  La spécification initiale prévoyait un angle absolu de 0° pour les squelettes
  « complexes » ; cette règle a été **écartée** : sur une branche parallèle à `g`,
  l'espacement perpendiculaire `h·|sin(g − α)|` tend vers 0 et la couverture
  latérale est nulle (échec sur les traits horizontaux de E, T, H, L). La
  distinction simple/complexe disparaît : chaque branche reçoit sa perpendiculaire.
- **Plancher** : `|sin(g − α)| ≥ 0,17` (≈ 10°). Une orientation plus proche de la
  tangente est ramenée au plancher et comptée (`clamped_angle`).
- **Guides** : un guide est un **point du repère du modèle** et un angle modulo π,
  relatif (écart à la perpendiculaire) ou absolu. Il est projeté sur l'axe à la
  génération ; aucun identifiant de branche n'est persisté (ils changent à chaque
  édition du contour). Entre deux guides l'angle est interpolé linéairement sur
  l'arc le plus court modulo π ; un écart d'exactement 90° tourne dans le sens
  positif (règle déterministe). Avant le premier guide et après le dernier : la
  valeur du guide le plus proche. Deux guides absolus égaux donnent un angle
  absolu constant. Un guide à plus de `max(2 r, 1,5 mm)` de l'axe est **orphelin** :
  signalé, ignoré.

Un trait tracé sur le canevas fixe un guide **absolu** (ancre = début du trait,
angle = direction du trait).

## Cordes et cellules

- La droite est intersectée avec tous les polygones (extérieur et trous, règle
  pair-impair) ; règle **demi-ouverte** aux sommets pour que la parité reste
  correcte quand la droite passe exactement par un sommet.
- **Cellules** : la région est partagée en cellules, une par morceau de colonne
  (une chaîne coupée aux coudes), selon le site le plus proche. Chaque corde est
  **écrêtée à sa cellule**, avec un recouvrement `ε` (0,2 mm) qui supprime les
  interstices. Aux jonctions, cela revient à des lignes de division
  bissectrices (idée d'EP0761860B1, rev. 3 à 5) et, aux coudes, à une coupe en
  onglet. Sans cet écrêtage, une corde au droit d'un nœud ou d'un coude traverse
  la branche voisine (jusqu'à 36 mm mesurés sur le tronc en « ] »).
- **Coudes** : changement de cap mesuré sur une fenêtre `±W` au-dessus de 35° ;
  on coupe au **centre du plateau** de la mesure (couper à son premier point
  démarrait le morceau suivant dans la partie droite du bras, avec une tangente
  fausse).
- **Garde de rayon** : une corde plus longue que `2,5 r + 60 µm` (r = rayon
  inscrit sur l'axe) est écrêtée à cette borne et comptée (`radius_guard_hits`).
- **Bouts libres** : le squelette de Zhang-Suen s'arrête environ un rayon avant le
  bord. L'axe est prolongé en ligne droite tant que le point reste intérieur
  (marge de 1 µm), au plus `3 r + 1 mm`. Aucun refus des cordes étroites aux
  pointes ; longueur minimale de fil 0,3 mm.
- **Anneau** (squelette sans nœud) : axe **fermé**, périodique, point de départ
  canonique (plus petit `x`, puis `y`). La dernière traversée répète la première
  pour fermer la couture. Les cycles et boucles perdus par `build_skeleton_graph`
  (qui exclut le retour au pixel d'origine) sont récupérés depuis le squelette brut
  uniquement s'ils sont fermés ou si leurs **deux** bouts touchent le graphe ; une
  épine à bout libre est une branche élaguée à juste titre et ne revient pas.

### Contours exacts de cellules raster (CI-MAIN-20261204)

Les escaliers des cellules peuvent laisser quelques rameaux sur un disque. Sans
`compact_axis`, le moteur refuse une région sans trou quand le rapport conclut à
une direction ambiguë **et** que les moments principaux sont quasi isotropes
(rapport < 1,3). Une bande diagonale épaisse conserve son axe malgré un squelette
court. Le test d'import sémantique vérifie toujours le refus et le repli demandé.

Le mode Contours conserve la surface exacte mais simplifie une copie pour son
analyse, à 200 µm maximum et au quart de la largeur moyenne pour préserver les
traits fins. La récupération des cycles ouvre un voisinage 3×3 : retirer un seul
pixel ne rompt pas toujours une boucle en connexité 8. Des pixels résiduels sans
ligne médiane après extraction des anneaux n'annulent plus le reste du motif.
Les régions de 1–2 cellules empruntent la voie pixel avant la fusion par proximité :
les diagonales en connexité 8 sont conservées, les grains de bruit isolés ne
créent plus de ramifications artificielles au contact d'un trait.

## Densité adaptative

Pour une traversée de demi-longueurs `a` (côté −u) et `b` (côté +u), avec
`σ = sin(α − g)` et `g' = dg/ds`, l'espacement perpendiculaire à distance `t` de
l'axe vaut `h·|σ + t·g'|` (dérivé). Le pas sur l'axe est

```
h(s) = ρ / max( |σ − a·g'| , |σ + b·g'| ),   h ∈ [50 µm, 3ρ]
```

c'est-à-dire que l'espacement au bord le **plus écarté** vaut `ρ` : aucun trou
du côté extérieur d'un virage. Le côté intérieur, plus dense, est traité par les
points courts existants. Les traversées voisines ne se croisent pas tant que
`|g'|·d_côté < |sin(g − α)|` (pour une perpendiculaire : `κ·d_intérieur < 1`).
Sur un demi-anneau de rayons 3 à 7 mm, l'espacement du bord extérieur est `ρ` à
8 % près (test).

## Fractionnement `Lmax` / `y`

`SatinConfig::max_stitch_length` est le seuil `Lmax` ; `split_length` est la
longueur de segment `y` (0 = `Lmax`, comportement historique). Si `L > Lmax`, la
traversée est découpée en `⌈L / y⌉` segments égaux, avec décalage déterministe
des pénétrations intermédiaires (décalé, ou jitter à graine fixe).
`split_connecting_throws` fractionne **aussi** le trajet retour `B_i → A_{i+1}` du
zigzag : le satin à rails ne fractionnait que les traversées `A → B`, laissant la
moitié des points de fil à pleine largeur. Exemple testé : 20 mm, `Lmax` 7 mm,
`y` 4 mm → points de 4 mm maximum.

## Structures de données

`document::AutoSatinParams` (5ᵉ alternative de `StitchParams`, ajoutée en fin :
les index historiques sont inchangés) :

| Champ | Rôle |
|---|---|
| `guides` | `AutoSatinGuide { anchor (µm), angle, absolute }` |
| `spacing` | `ρ`, espacement cible au bord le plus écarté |
| `split_stitch`, `split_threshold`, `split_length` | fractionnement (`Lmax`, `y`) |
| `short_stitch`, `cap_start/end`, `lock_*`, `pull_*`, `push_*` | finitions communes |
| `center_underlay`, `underlay_edge`, `underlay_zigzag` | sous-couches |
| `entry_point`, `exit_point` | sens de couture |

L'objet **suit la région de son vecteur source** : les traversées sont
recalculées à la demande (ADR-014), jamais stockées. Translation et mise à
l'échelle du vecteur déplacent aussi les ancres de guides et les points
d'entrée/sortie, avec annulation exacte. Contrairement au satin à rails, il ne
porte aucune géométrie propre.

## Format `.osp`

Type JSON `autoSatin`. Toutes les clés sauf `type` sont optionnelles (défauts du
modèle). `kSchemaVersion` passe de 4 à 5 : un ancien exécutable refuse proprement
un fichier plus récent au lieu d'échouer sur un type de point inconnu. Les anciens
projets se chargent inchangés. **Les objets satin à deux rails (`satin`) se
chargent et génèrent leurs points comme avant** (ils restent le satin manuel).
Il n'existe pas de migration automatique d'un satin à rails vers un auto-satin :
les rails édités à la main ne sont pas déduits du squelette.

## Diagnostics (non bloquants)

`SkeletonSatinResult::diagnostics` : échantillons hors région, traversées trop
courtes, orientations ramenées au plancher, gardes de rayon, guides orphelins,
morceaux, messages de refus nommés (région compacte, squelette vide), et, sur
demande (`measure_coverage`), couverture estimée, recouvrement moyen et aire non
couverte. L'estimation rasterise les triangles balayés par deux traversées
consécutives sur un masque de 100 µm érodé d'un pixel ; elle concorde avec une
mesure indépendante par grille à 2 points près. `skeleton_satin_to_svg` et la
commande `satin-auto-debug` du CLI produisent un SVG (contour, axes, traversées,
zigzag). Aucun seuil de qualité textile n'est imposé avant essai machine.

## Résultats sur le corpus de formes

Mesures du 2026-10 (couverture / recouvrement, `make_shape`), planchers gelés dans
`tests/unit/auto_satin/test_skeleton_satin.cpp` :

| Forme | Couverture | Recouvrement | Ancien moteur (source : `satin.md`) |
|---|---|---|---|
| rectangle | 1,000 | 1,00 | plancher 0,96 à 1,00 |
| capsule, ruban, S | 0,997 à 0,999 | 1,00 à 1,07 | n/d |
| Y, T, croix, H | 0,996 à 1,000 | 1,00 à 1,06 | plancher 0,858 à 0,887 |
| E, tronc en ] | 0,993 | 1,00 à 1,01 | refus (coude à 90°) |
| trident | 0,991 | 1,03 | refus à 0,05 mm de pixel |
| star5, comb, multi_neck, dumbbell | 0,979 à 0,997 | 0,98 à 1,03 | non « Complete » avant correctifs |
| deux trous | 0,994 | 1,06 | n/d |
| anneau, anneau + branche | 0,9998 | 1,00 | 0 région en SGSD |

## Formes compactes : axe synthétique (`compact_axis`)

Le squelette d'un disque se réduit à un point : sans axe, pas de traversée. Avec
`SkeletonSatinParameters::compact_axis` (`AutoSatinParams::compact_axis`, faux par
défaut, clé `.osp` optionnelle `compactAxis`), si aucune chaîne n'existe, le moteur
construit un **axe droit synthétique** :

1. centroïde de la région (extérieur moins trous) ;
2. direction = axe principal d'inertie (`geometry::principal_axis`) ; forme quasi
   isotrope (anisotropie <= 1,3) : horizontal par convention, déterministe ;
3. corde intérieure qui contient le centroïde, raccourcie de 5 % à chaque bout
   (bouts libres, prolongés par le sampler) ; le rayon en chaque point est la
   demi-corde perpendiculaire.

Les traversées sont perpendiculaires à l'axe : des cordes **parallèles** de
longueur variable (0 -> diamètre -> 0), comme un rond cousu à la main. Elles
valent au plus le diamètre : au-delà de `split_threshold` (7 mm) elles sont
fractionnées (décalé). Mesure : `disc_15mm`, `circle`, `petal` >= 90 % de
couverture (test). Le message « région compacte » est remplacé par un message
d'information. Sans l'option, le refus et ses tests sont inchangés.

**Limites** : pas de satin « en éventail » ou concentrique (le fil passe toujours
en ligne droite d'un bord à l'autre) ; un grand disque donne de longs points
fractionnés, d'où la borne `satin_compact_max_width` (12 mm) côté
auto-numérisation ; non validé sur machine.

## Limites restantes

- **Aucune validation sur machine.** La couverture géométrique n'est pas la
  qualité textile.
- `deep_channel` (U dont les bras font 16 mm de large) : couvert à 99 % depuis le
  2026-12-23 (65 % avant). La cause n'était pas l'élagage, comme écrit ici jusque-là, mais
  l'amincissement (voir « Dix corrections des axes »). Des fils de 16 mm restent à
  fractionner ou à refuser par l'éligibilité.
- Disques, pétales et formes compactes : refus explicite (« région compacte »)
  par défaut. Option `compact_axis` (voir ci-dessous) pour les coudre en cordes
  parallèles. Le satin tournant par anneaux de l'ancien code a disparu.
- Anneau avec plusieurs trous et cycles sans nœud : cas non couverts.
- Le squelette raster garde un bruit de pixel (tangentes lissées sur 600 µm) ; l'axe
  médian vectoriel (plus bas) n'en a pas.
- Le fil peut se croiser du côté intérieur d'un virage très serré
  (`κ·d_intérieur ≥ 1`) : les points courts atténuent, ne garantissent pas.

## Élagage à erreur bornée (2026-10-12)

Le squelette de Zhang-Suen d'un contour de pixels (ou d'un contour vectorisé)
porte des rameaux parasites. L'ancienne règle de `prune_graph` retire une branche
terminale si elle est courte en absolu (1,5 mm) *et* faible devant son rayon moyen ;
elle ignore combien la branche dépasse réellement de la forme.

`GraphCleanupParameters::max_protrusion` / `max_protrusion_to_radius` ajoutent un
critère à **erreur bornée**, dans l'esprit de l'élagage par résidu de frontière
(Ogniewicz) et des mesures de stabilité du squelette (λ-axe médian, *scale axis
transform*) : une branche terminale de longueur `L`, d'extrémité de rayon `r_E`,
issue d'une jonction de rayon `r_J`, ne dépasse du disque de la jonction que de
`h = L + r_E − r_J`. Tout disque `(c(s), r(s))` de la branche est contenu dans le
disque `(J, r_J + h)` parce que `s + r(s)` ne décroît pas (le rayon varie au plus
comme l'abscisse, propriété 1-lipschitzienne de la distance au bord). Retirer la
branche déplace donc la forme reconstruite de **au plus `h`** : on la retire si
`h <= max(max_protrusion, max_protrusion_to_radius · r_J)`. Une branche courte mais
saillante est conservée ; une branche longue mais noyée dans un gros disque est
retirée. Les candidates sont traitées par `h` croissant (égalité : indice
d'arête), jamais jusqu'à vider le graphe, et chaque retrait est diagnostiqué
(« branche terminale non significative »).

Valeurs par défaut du moteur (`stable_skeleton_analysis()`) : 0,4 mm et 15 % du rayon.
`AutoSatinParameters` seul, et donc le mode Contours, gardent 0 / 0 (inchangés).
Les clés de cache du squelette incluent ces champs. Mesures : corpus de formes
propres, mêmes colonnes et même couverture ; contours bruités (densifiés tous les
0,4 mm, bruit ±0,2 mm) : colonnes en moins (h 19 → 15, comb 23 → 21, cross
14 → 12, E inchangé) et couverture égale ou meilleure ; ±0,3 mm : E 53 → 43. Le bruit blanc
non corrélé de ces mesures est plus sévère que celui d'une photo : à confirmer sur
des contours réels. Ne traite pas les boucles parasites ni les ponts de bruit
(non terminaux).

## Jonctions en éventail du lettrage : bouts de trait élagués par la longueur (2026-12-01)

**Symptôme** (signalé le 2026-12-01 sur une série de quotes en Vera Bold, 10 mm de
capitale). Au haut du « t », au haut-gauche du « n » et du « m », au bas du « b » et du « d »,
les points de satin partent en éventail depuis la jonction et débordent du contour. Les deux
stratégies (squelette, axe médian) sont touchées ; `parallel_sweep` et `guided_satin` sans guide
ne sont pas des remplaçants (fils presque horizontaux, lettres découpées).

**Cause racine.** `prune_graph` applique deux règles dans l'ordre : la règle historique de
longueur (branche terminale plus courte que `max(1,5 mm, 1,5 · rayon moyen)`), puis l'élagage à
erreur bornée. Le second était censé garder « une branche courte mais saillante », mais la première
l'avait déjà retirée : le cas « un rameau qui porte un vrai détail est gardé » n'était testé que
règle de longueur coupée. Sur le « t », le fût au-dessus de la barre (L = 1,80 mm, saillie
h = 1,43 mm = 0,91 rJ) et le bras gauche (L = 1,55 mm, h = 0,84 mm) disparaissaient ; le squelette
devenait une seule chaîne bras droit → fût avec un coude de 90° à la jonction, et `junction_fan`
remplissait le côté extérieur du coude, c'est-à-dire les deux branches retirées, par des cordes
rayonnantes. Même mécanisme sur l'ergot du « n » (h = 0,67 à 0,71 rJ) et les fûts de b, d, p, q, u
(0,46 à 1,5 rJ selon la graisse et la taille).

**Correctif.** En élagage borné seulement (défaut du moteur, `stable_skeleton_analysis()`), la règle
de longueur épargne une branche terminale *saillante* : sa jonction relie au moins deux autres
branches **structurelles** (ni terminales courtes, ni candidates à la longueur) et sa saillie
`h = L + rE − rJ` dépasse le seuil borné ET `(√2 − 1)·rJ`. Cette borne est la saillie maximale
d'un coin droit ou obtus hors du disque inscrit qui touche ses deux côtés (le coin est à
`rJ / sin 45°` du centre). Mesures sur toutes les lettres de Vera et Vera Bold à 10 et 25 mm : les
rameaux de coin (w, z, 2, N, 7) restent sous 0,42 rJ, les bouts de trait sont au-dessus de 0,46 rJ.
`AutoSatinParameters` seul (mode Contours) est inchangé.

**Jumeau sur l'axe médian.** `build_medial_axis_graph` découpe chaque branche en arêtes courtes
reliées par des nœuds de continuité (degré 2) : le fût du « t » y fait deux arêtes de 0,86 et
0,93 mm. La règle de longueur jugeait chaque morceau seul, retirait le bout (rattaché à une
continuation, donc jamais saillant) puis le morceau suivant au tour d'après, et grignotait même
le crochet du bas du fût. `compress_continuations` recoud ces chaînes en arêtes entières (centerline
et rayons concaténés) avant `prune_graph`, comme le graphe du squelette raster où une arête est une
branche ; la règle de saillie s'applique alors à la branche entière.

**Résultats.** « t » de Vera Bold à 10 mm : 1 colonne, 6 cordes d'éventail, 95,8 % de couverture
estimée → 4 colonnes, 1 corde, 99,9 %. « n » : 96,0 → 97,8 %. Corpus : `comb` 11 → 13 colonnes
(le bout de barre avant la première dent était un éventail), `deep_recursive` 3 → 5 (haut du fût,
éventail de 18 → 9 cordes, couverture 99,5 → 99,8 %) ; autres formes inchangées. Tests :
`test_graph_prune` (« elagage du moteur : … », « satin du moteur : le t de Vera Bold … »), qui
échouent sans le correctif.

**Hypothèses écartées.**
- *Seuil sur la saillie seule (sans la condition structurelle).* Résout le « t », mais garde les
  fourches en Y d'un bout arrondi bruité : capsule bruitée 5 → 7 colonnes (test « contour
  bruite »). Une fourche n'a qu'une branche structurelle ; retirer ses deux rameaux et prolonger
  l'axe du tronc jusqu'au bord est la bonne couverture.
- *`corner_mode` (miter, overlap, cut) sur les lettres.* `cut` ne change rien ; `miter` et
  `overlap` cassent les lettres (traversées en zigzag hors de la forme) : défaut distinct, non traité.
- *Changer de stratégie.* L'axe médian réduit l'éventail du « n » mais pas celui du « t » : il
  utilise le même `prune_graph`.
- *Jonction dédoublée* (deux nœuds de degré 3 reliés par une arête plus courte que la somme de
  leurs rayons, comptés comme une seule jonction). Supposée pour l'axe médian : le graphe n'en a
  pas sur le « t » ; la vraie cause était le découpage en continuations.
- *Juger les branches par chaînes de continuations dans `prune_graph` même.* Le squelette raster
  d'un contour bruité a parfois des nœuds de degré 2 : le retrait par chaîne gardait des chaînes de
  bruit (`h`, `cross` bruités : 11 → 13 colonnes), et la protection par chaîne aussi (`cross`). La
  compression est donc réservée à l'axe médian, dont les continuations sont structurelles.

**Limite restante.** Le bout en goutte du bras du « r » garde un petit éventail (coude réel, pas une
branche élaguée). Non validé sur machine.

## Façade des stratégies et comparaison (lot A, 2026-10-15)

`libs/auto_satin/include/openstitch/auto_satin/satin_strategy.hpp` introduit
`generate_satin(region, params)`, qui aiguille selon `SkeletonSatinParameters::strategy`
(`SatinStrategy` est défini dans `skeleton_satin.hpp`). `Skeleton` appelle
`generate_skeleton_satin` sans rien changer (test d'égalité octet pour octet sur neuf
formes) ; c'est le défaut. Toute génération de satin automatique doit passer par la façade,
pas par `generate_skeleton_satin`, pour respecter le choix de l'utilisateur. Une stratégie n'est ajoutée à
l'énumération que lorsqu'elle est réellement livrée ; aucun réglage n'est encore
persisté dans `AutoSatinParams` ni dans le `.osp` (lot C).

`SatinMetrics` (`measure_satin` / `measure_result`) fixe les mesures **géométriques**
communes aux stratégies, avant finitions : colonnes, traversées, paires de traversées
qui se coupent, longueur minimale / moyenne / maximale d'une traversée, plus long retour
`B_i -> A_{i+1}` du zigzag, couverture, recouvrement, pic de densité (`overlap_peak`,
triangles de fil sur un pixel de 100 µm), aire non couverte et **boîte englobante des
manques** (`uncovered_min` / `uncovered_max`). Elles ne disent rien des sauts, des coupes
ni du nombre de points exportés : ces mesures dépendent de `stitch_generation` et
viendront avec la comparaison sur séquence. Temps et mémoire ne sont pas dans la
bibliothèque (non déterministes).

Commande CLI :

```powershell
openstitch-cli satin-compare                           # tout le corpus, tableau markdown
openstitch-cli satin-compare --shape E --shape comb --format csv
openstitch-cli satin-compare --svg-dir out/satin --timing
```

Sans `--timing`, la sortie est déterministe : on peut la diffuser avant/après un
changement du moteur. Elle sert de **référence chiffrée** du moteur actuel avant d'y
comparer un axe médian vectoriel (lot B).

## Balayage parallèle (lot D, 2026-10-15)

`SatinStrategy::ParallelSweep` (`parallel_sweep.hpp`, `parallel_sweep.cpp`) ne passe pas par
le squelette. Des droites à angle constant, espacées de `spacing` (ajusté pour tomber juste
sur l'étendue de la forme, donc un peu inférieur), sont intersectées avec la région par la
même primitive de corde que le moteur de squelette (`line_intervals`, règle demi-ouverte,
trous inclus). Chaque intervalle intérieur est une traversée.

- **Bandes** : les intervalles de deux droites consécutives qui se recouvrent **un à un**
  prolongent la même colonne. Une division (un intervalle en recouvre deux) ou une fusion
  ferme les colonnes concernées et en ouvre de nouvelles : le fil ne traverse jamais le
  vide d'une concavité ou d'un trou (testé : tous les points intérieurs de toutes les
  traversées sont dans la région, sur dix formes dont `E`, `comb`, `star5`, `two_holes`).
- **Angle global** : par défaut perpendiculaire à l'axe principal d'inertie quand la forme
  est allongée (anisotropie > 1,3), horizontal sinon ; ou `sweep_angle_rad` si
  `sweep_auto_angle` est faux. C'est l'angle de référence α₀ et le chemin **sans guide** :
  droites parallèles, sortie inchangée par rapport à avant les guides.
- **Guides (2026-10-17)** : un guide fixe l'orientation des fils *à sa position le long de
  l'axe de balayage* (projection de son ancre sur la direction du balayage). Un guide relatif
  donne un écart à α₀ (0 = α₀), un guide absolu un angle du dessin (ramené en écart à α₀,
  modulo π, ±90° exact dans le sens positif). L'écart est interpolé linéairement entre guides
  (valeur du guide le plus proche au-delà). Les droites ne sont plus parallèles : chacune
  passe par l'axe de balayage (centre du contour extérieur) et pivote de l'écart local. Trois
  garde-fous, chacun compté dans `clamped_angle` :
  1. écart borné à ±60° (au-delà les fils ne progressent plus le long de la forme) ;
  2. pas le long de l'axe agrandi de 1/cos(écart) pour garder l'espacement perpendiculaire
     (les droites sont réparties à égalité sur l'intégrale de cos(écart)/`spacing`) ;
  3. taux de rotation d'une droite à la suivante limité à `0,25·spacing / demi-étendue des
     fils` (aller-retour), de sorte que deux droites voisines ne se coupent pas dans la forme.
  Un guide peut donc n'être atteint qu'en partie si deux guides contrastés sont rapprochés.
  Les bandes se raccordent par recouvrement dans la coordonnée commune α₀ (le paramètre `t`
  de deux droites d'angles différents n'est pas comparable). Un guide dont l'ancre sort de
  l'étendue de la forme (± `spacing`) est orphelin : compté dans `orphan_guides` et signalé.
- **Pas de cache** : coût linéaire, aucun raster (le raster de la couverture reste à la
  demande).
- Les colonnes d'un seul fil sont ignorées (pas de zigzag possible) et comptées.

Mesures du 2026-10-15 (`openstitch-cli satin-compare`, espacement 0,4 mm) : le balayage
couvre sans refus les formes compactes que le squelette refuse (`circle`, `petal` :
couverture 99,5 à 99,7 %), et la forme `deep_channel`, limite connue du squelette
(65 % → 99 %). Il est moins bon sur les formes branchées : une seule grande colonne
pour `cross`, `E`, `comb` (couverture 97,5 à 98,1 %, fils de 15 à 40 mm que le
fractionnement `Lmax` devra couper) ; `ring` donne 4 bandes à 96 %. Ce n'est pas un
« meilleur » moteur : c'est un autre compromis, choisi par l'utilisateur. Non validé sur
machine.

**Mesure de couverture corrigée** : les triangles de fil étaient échantillonnés aux coins
des pixels de 100 µm ; des traversées parallèles à un axe, espacées d'un multiple du pixel,
passaient exactement par les échantillons et étaient comptées deux fois (faux recouvrement
de 1,2 sur un rectangle) ou plus du tout. L'échantillon est désormais décalé d'un sous-pixel
fixe et irrégulier. Les planchers du corpus et leurs tests sont inchangés.

## Axe médian vectoriel (lot B, 2026-10-15)

`SatinStrategy::MedialAxis` (`medial_axis_satin.hpp`, `medial_axis.cpp`) change seulement
l'**axe** : le squelette de pixels de Zhang-Suen est remplacé par l'axe médian du polygone,
lu dans le diagramme de Voronoï de ses segments (Boost.Polygon, BSL-1.0, encapsulé). Tout
l'aval est commun (`finish_from_chains` dans `skeleton_satin.cpp`) : coupe aux coudes,
guides, cellules, éventails, croisements, couverture. Les guides s'appliquent donc comme
pour le squelette.

- **Axe** : on garde les arêtes primaires finies dont le milieu est dans la région (pas dans
  un trou), moins celles dont une extrémité est sur le contour (rayon inscrit < 0,75 µm) :
  ce sont les rayons vers les coins convexes. Exception (2026-12-23) : le rayon d'un coin de
  moins de 53° environ est gardé, c'est une pointe, donc une branche. Les arcs paraboliques (sommet réflexe contre
  segment) sont échantillonnés à 8 µm de flèche (128 points au plus). Les sommets confondus
  au micromètre sont fusionnés.
- **Graphe** : jonctions, extrémités, continuations, comme le graphe du squelette raster ;
  mêmes règles de chaîne. Un cycle sans noeud (anneau) devient une **colonne fermée**.
- **Élagage** : le même élagage à erreur bornée que le squelette (`prune_graph` avec
  `analysis.cleanup`). L'axe médian est exact mais sensible au bruit du contour : chaque
  sommet convexe y porte un rameau.
- **Refus nommés, sans repli silencieux** : contour qui se croise franchement (le diagramme de
  segments exige des segments qui ne se coupent qu'à leurs extrémités) ; plus de 6000
  segments après allègement du contour. Contacts et boucles minuscules sont réparés
  (2026-12-23).
- Pas de cache (comparable au squelette en temps : 1 à 480 ms sur le corpus).

Mesures du 2026-10-15 (`satin-compare`, 0,4 mm) : couverture égale à celle du squelette à
1 point près sur la plupart du corpus, **sans croisement**, et les formes compactes que le
squelette refuse sont couvertes (`circle`, `disc_15mm`, `petal` : 99,8 à 99,9 %).
`deep_channel` passe de 65 à 93 %. Moins bon sur `comb` (97,1 contre 99,5 %, 9 colonnes
contre 11) et `trident` (1 colonne contre 3, 98,3 contre 99 %). Non validé sur machine.

## Choix de la méthode par l'utilisateur (lot C) et comparaison (lot E)

Une région auto-satin porte sa méthode : `document::AutoSatinParams::strategy`
(`Skeleton`, `ParallelSweep`, `MedialAxis`, `Guided`) et, pour le balayage, `sweep_angle` facultatif.
**Depuis le 2026-10-17, le balayage parallèle est la méthode proposée aux nouveaux
auto-satins créés par l'utilisateur** (bureau, CLI, API : `document::kDefaultAutoSatinStrategy`).
`AutoSatinParams{}` garde le squelette : un `.osp` sans la clé `strategy`, le lettrage et
l'auto-numérisation ne changent donc pas de méthode (voir `project-format.md` pour la
persistance par nom et la version v7 conditionnelle).

- **Une seule correspondance réglages → moteur** : `stitch_generation::auto_satin_engine`,
  utilisée par la génération de points, l'aperçu, l'inspecteur, l'API programmatique et
  l'export ; tous appellent `auto_satin::generate_satin` (jamais `generate_skeleton_satin`).
  Le préchauffage du cache de squelette est ignoré pour les autres méthodes (sans cache).
- **Inspecteur** : section « Méthode » (liste déroulante avec infobulle par méthode, angle des
  fils automatique ou fixe pour le balayage, les guides faisant tourner les fils localement)
  et bouton **« Comparer les méthodes… »**. Changer de méthode
  est une modification annulable comme les autres réglages.
- **Création** (« Convertir en satin ») : si le squelette ne produit aucune colonne, les autres
  méthodes sont essayées **avant** le refus (disque, pétale, bloc large). La première qui
  fonctionne est *proposée* et nommée dans le dialogue ou la question ; rien n'est appliqué à
  l'insu de l'utilisateur. Le dialogue permet de changer de méthode (résumé recalculé) et
  de comparer. Sélection multiple : une méthode par forme, la préférée de l'utilisateur d'abord.
  Conversion par le type de points : même repli, nommé dans l'historique.
- **Comparer les méthodes** : tableau (colonnes, couverture, fil en double, aire non couverte,
  croisements, plus long fil, remarques) calculé **hors du fil d'interface** sur un instantané
  des contours, sans toucher au document ; fermer ne change rien ; « Utiliser cette méthode »
  ne crée **qu'une seule commande annulable**. *(Dépassé dans Studio : « Optimiser ce satin »
  choisit la méthode, voir la section du 2026-12-22 sur les bords appariés.)* **Aucun « meilleur
  automatique »** : le choix
  esthétique et textile revient à l'utilisateur ; une recommandation ne viendra qu'après
  mesures et essais sur machine.
- **API programmatique** : argument `strategy` (et `sweep_angle_deg`) de l'opération
  `auto_satin` ; champs `strategy` et `sweep_angle_deg` de `set_params` ; relus par `inspect`.
  Un nom inconnu est une erreur d'usage, document intact.
- **Clés de cache** : le résumé de l'inspecteur inclut désormais la méthode, l'angle et
  `compact_axis` (ce dernier en était absent).

**Guides en courbe (balayage parallèle, 2026-10-19).** Un guide d'orientation tracé avec **3 points
ou plus** (outil « Guide de direction » sur un auto-satin) est conservé comme polyligne
(`AutoSatinGuide::path`, clé JSON facultative `path` : un `.osp` sans courbe est inchangé octet
pour octet, pas de nouvelle version de schéma). Contrairement au trait droit (2 points = direction
des fils), la courbe est une **courbe de référence** : les fils lui sont *perpendiculaires* (comme
sur une colonne satin). Le balayage en tire un arrêt par sommet (angle absolu = perpendiculaire à
la tangente moyenne des deux segments voisins, modulo π), puis applique les mêmes bornes que pour les
guides droits (±60°, taux de rotation limité). Un sommet hors de l'étendue de la forme est ignoré ;
une courbe sans aucun sommet dans la forme compte pour un guide orphelin. Le squelette et l'axe
médian ignorent la courbe (ils n'utilisent que l'ancre et l'angle premier→dernier point).
Limite : l'angle reste fonction de la seule position le long de l'axe de balayage (champ 1D) ; une
courbe qui revient sur elle-même selon cet axe n'est pas suivie fidèlement. Tests :
`test_parallel_sweep` (courbe, orphelin, déterminisme), `test_auto_satin_strategy_persistence`
(aller-retour), `test_main_window` (un pas d'annulation).

**Satin guidé (`guided_satin`).** Sans tracé, la colonne démarre sur l'axe principal.
Si cet axe rencontre plusieurs intervalles du contour, comme sur un ruban courbe ou un
anneau, la construction par axe médian fournit l'aperçu initial. Dans Studio, sélectionnez
une forme dans **Points**, puis choisissez **Satin › Créer un satin guidé** et glissez
au centre de la bande. Pour retoucher le tracé, choisissez **Modifier la ligne centrale**
ou appuyez sur **D** avec le satin sélectionné, puis déplacez ses nœuds. **Revenir à
l’aperçu automatique** retire le tracé et permet d’en dessiner un autre. L'API accepte ce même tracé
dès la conversion `auto_satin`, dans `guides: [{"path_mm": [[x, y], ...]}]`.

Les traversées suivent la normale à la tangente interpolée entre les nœuds du guide.
Cette interpolation conserve la position du guide et évite le changement brutal de
direction qui découpait un ruban courbe en huit colonnes avec un guide à neuf nœuds.
Le moteur coupe toujours la colonne si le guide quitte la région ou si deux traversées
se croisent. Un virage trop serré ou des guides qui se recouvrent peuvent demander
une retouche. Les cas `[guided_satin]` vérifient la continuité et la couverture du
ruban, et le test Studio vérifie que déplacer un nœud recalcule les points et s'annule.

Limites : l'auto-numérisation (`autodigitize::choose_satin`) et le lettrage continuent
d'utiliser le squelette ; non validé sur machine.

## Fichiers

| Fichier | Contenu |
|---|---|
| `libs/auto_satin/src/chord.*` | cordes multi-intervalles, règle demi-ouverte |
| `libs/auto_satin/src/orientation.hpp` | `g(s)`, modulo π, clés relatives et absolues |
| `libs/auto_satin/src/axis.*` | axe lissé, ouvert ou fermé |
| `libs/auto_satin/src/axis_sampler.*` | pas adaptatif, bouts, garde de rayon |
| `libs/auto_satin/src/skeleton_satin.cpp` | chaînes, coudes, cellules, guides, anneaux |
| `libs/stitch_generation/src/generate.cpp` | `generate_auto_satin` |
| `libs/auto_satin/src/satin_strategy.cpp` | façade des stratégies, mesures comparables |
| `libs/auto_satin/src/parallel_sweep.cpp` | balayage parallèle |
| `libs/auto_satin/src/medial_axis.cpp` | axe médian vectoriel (Voronoï de segments) |
| `libs/auto_satin/src/directional_satin.cpp` | satin à barreaux |
| `libs/auto_satin/src/edge_pairing.cpp` | barreaux automatiques par appariement des bords |
| `libs/auto_satin/src/contour_ring.hpp` | contour paramétré partagé par les deux précédents |
| `libs/auto_satin/src/coverage.cpp` | mesure de couverture partagée par les stratégies |
| `apps/desktop/main_window_satin_auto.cpp` | création, guides, aperçu, squelette |

## Coudes serrés : croisements et éventail (2026-10)

Sur des bandes courbes à coude serré (rayon du coude inférieur à la largeur), trois défauts
ont été observés puis corrigés dans `libs/auto_satin` :

- **Nœud de fils côté intérieur** : les traversées d'un coude se coupent au centre
  instantané de rotation de l'orientation (`t* = −σ/g'`). Chaque traversée est bornée du
  côté convergent (`converge_keep`), puis une passe `trim_crossings` raccourcit, à chaque
  croisement résiduel, la traversée qui s'étend le plus loin de son point d'axe (l'autre
  reste entière). Les traversées quasi confondues (recouvrement de cellules) sont
  dédoublonnées, la plus courte étant retirée.
- **Secteur extérieur vide** : couper un coude en deux pièces perdait la rotation située
  juste à la coupe. `junction_fan` ajoute, côté extérieur uniquement, des cordes autour du
  point de coupe dont l'angle suit la rotation de la tangente (pas angulaire `ρ/portée`).
- **Saut après échec d'échantillon** : après une corde non émise, le pas retombe à `ρ/4`
  au lieu de `ρ`, pour ne pas enjamber un coude.

Garantie testée : sur tout le corpus, aucune paire de traversées d'une même colonne ne se
coupe (`crossing_pairs == 0`). Coût mesuré : `s` passe de 0,99 à 0,975 et `two_holes` de
0,985 à 0,980 de couverture estimée (planchers abaissés en conséquence). Non validé sur
machine.

## Contour brut restauré à tort après fusion ou retouche (2026-10-19)

**Symptôme.** Après avoir fusionné ou retouché des zones, convertir la zone en satin la
ramenait à sa forme d'origine, comme si la fusion n'avait pas eu lieu.

**Cause racine.** Avant de construire un satin, le bureau (`MainWindow::pristineSatinContour`)
et la CLI (`pristine_contour`, `auto_satin_service.cpp`) remplacent le contour de l'objet par le
contour brut de sa `source_region`, afin d'annuler le recouvrement ajouté par les tatamis voisins.
Le critère était « aire courante > 103 % de l'aire brute ». Une fusion, une union ou un
agrandissement le satisfont aussi, et `source_region` survit à ces opérations : la forme voulue
par l'utilisateur était donc écrasée par celle de la région première.

**Correctif.** `vectorization::is_overlap_grown_contour` ne rend le contour brut que si l'écart
avec le contour courant tient dans une bande fine (périmètre × 1,25 mm), dans les deux sens.
Le recouvrement reste restauré ; une fusion, une retouche ou un agrandissement sont conservés.
Tests : `is_overlap_grown_contour : bande fine oui, fusion ou retouche non` et
`auto_satin keeps an edited contour instead of restoring the raw region one`.

**Hypothèse écartée.** Un défaut de `ConvertFillGroupCommand` (sections soeurs) : il ne change
que le type de points, pas le contour.

## Coins onglet et chevauchement qui vidaient les lettres (2026-12-01)

**Symptôme.** Sur un auto-satin (`skeleton` ou `medial_axis`), régler `corner_mode` à `miter`
ou `overlap` (HP-ENG-005) « cassait » les lettres : sur « ntrh » en Vera Bold de 10 mm, le fût
du « t » perdait la moitié de ses fils (81 → 44 points du dessus en onglet), l'épaule du « r »
et les arches du « n » et du « h » étaient trouées, et la liaison restante traversait hors de la
lettre (0,46 mm de sortie en chevauchement). `none` et `cut` restaient propres.

**Cause racine.** `apply_corners` (`libs/stitch_generation/src/satin.cpp`, partagé avec le
satin manuel via `finish_satin_stations`) retirait, autour d'un coin `c`, **tout** fil non
perpendiculaire (à 10° près) au cap de sa branche situé à moins d'une longueur de fil `c`
(abscisse des milieux). Sur un satin à rails, le coin est un coude net entre deux branches
droites : la règle tient. Sur l'auto-satin, les coins détectés sont surtout les éventails de
jonction : le fil `c` choisi y est une longue traversée oblique (3,3 mm dans le « t »), et les
caps `h1`/`h2`, mesurés sur les milieux de l'éventail, ne sont pas ceux des branches. Le rayon de
retrait couvrait alors plusieurs millimètres de fût dont les fils, bien droits, paraissaient
« non perpendiculaires » à un cap faussé. Le même effet vidait les virages lisses (« s » :
350 → 286 points, « y » : 320 → 252).

**Correctif.** Un fil n'est retiré que s'il est un vrai fil d'éventail de ce coin : non
perpendiculaire à sa branche **et** empilé sur la bissectrice (il la croise ou l'approche à
moins d'un demi-pas de densité), et seulement en **contiguïté** avec `c` (on s'arrête au premier
fil gardé, à un barreau ou à un saut). Le cas de référence (coude à 90°, éventail de 4 fils)
garde exactement le même résultat (104 points en onglet, 102 en chevauchement).

**Tests.** `satin coins vifs : seuls les fils contigus empiles sur la bissectrice sont retires`
(`test_stitch`), `generation: coins onglet et chevauchement restent dans la forme`
(`test_auto_satin`, 7 formes de référence) et `text auto-satin corners: miter and overlap keep
threads inside the letters` (`test_lettering`, « ntrh » Vera Bold : aucune sortie supérieure au
réglage `none`, au moins 80 % des points conservés). Les trois échouaient avant le correctif.
Après : « t » 81 → 72 points en onglet, 66 en chevauchement ; aucune sortie de la lettre.

**Hypothèses écartées.** Désactiver les coins sur l'auto-satin : HP-ENG-005 y est un réglage
voulu. Borner seulement le rayon de retrait : les caps faussés retiraient encore des fils de
fût dans le rayon restant. Exiger seulement le croisement avec la bissectrice : dans le cas de
référence, le fil vertical et le premier fil de la branche suivante la croisent aussi et
seraient retirés à tort. **Limite restante** : l'éventail de jonction lui-même (fils en désordre
au haut du « t » et à l'épaule du « r », présents aussi en `none`) relève de l'élagage du
squelette (PR #493), pas des coins.

## Micro-satin des petites formes (2026-12-04)

Les stratégies squelette et axe médian cousent en **micro-satin** (satin court par
balayage parallèle, angle automatique) une petite forme qu'elles refusaient ou ne
couvraient que d'un seul fil. Conditions, toutes requises :

- aucune colonne d'au moins deux traversées avec la stratégie demandée ;
- aucun guide posé par l'utilisateur, aucun trou ;
- diagonale de boîte englobante d'au plus 2 mm ;
- contour (courbes aplaties, simplifié à 0,1 mm) couvrant au moins 85 % de son
  enveloppe convexe : disques, carrés, triangles oui ; croix, L, étoiles non ;
- le balayage produit une seule colonne d'au moins deux traversées plus longues que la
  longueur minimale de point (0,3 mm par défaut, non relâchée).

Le premier repli (#499) exigeait un polygone de 3 ou 4 sommets : les régions issues d'une
image (escalier de pixels, 16 à plus de 100 sommets) ne le déclenchaient jamais.

L'opération `auto_satin` renvoie alors `micro_satin: true` et le message
`kMicroSatinMessage` ; Studio affiche une notification. Les seuils (2 mm, 85 %) ne sont
pas validés par un essai brodé.

## Satin guidé : le raccourci bord à bord réservé aux biseaux (2026-12-05)

#499 construisait le satin guidé d'un quadrilatère convexe « bord à bord » dès que le
guide était droit. Un rectangle y passait aussi : incliner ou déplacer le guide ne
changeait plus les points. La construction n'est désormais utilisée que si au moins une
extrémité s'écarte de plus de 10 degrés de la perpendiculaire aux rails ; sinon le guide
oriente les fils comme avant. Sur un vrai biseau, le guide continue de ne servir qu'à
choisir les deux rails.
## Fils en éventail sur les colonnes larges (2026-12-07)

*État : corrigé, testé ; non validé sur machine.*

**Symptôme.** En squelette comme en axe médian, les fils d'une colonne large et courbe partaient
en paquets convergeant vers un point, avec des changements brusques de direction.

**Cause racine.** Les fils sont perpendiculaires à la tangente de l'axe, mesurée sur 0,6 mm quelle
que soit la largeur. Une ondulation du bord de quelques dixièmes de millimètre suffisait à faire
pivoter des fils de 5 mm. S'y ajoutait la coupe aux coudes (virage ≥ 35°), qui découpait aussi les
courbes régulières et raccordait les morceaux par un éventail pivotant autour d'un point.

**Correctif.** Dans `finish_from_chains`, une chaîne sans coin franc a sa direction lissée sur
± 2 rayons moyens (`Axis::smooth_direction`) et n'est plus coupée. Les positions de l'axe ne
changent pas. Un coin franc (virage ≥ 70° concentré sur une demi-largeur) garde le comportement
précédent : coupe en onglet et éventail.

**Mesure** (bande courbe de 5 mm au bord ondulé, squelette) : écart maximal entre deux fils
voisins de 14° à 6°, cordes raccourcies de 46 à 0, couverture estimée de 98,5 à 99,7 %. Test :
`generation: bord ondule d'une bande large, fils sans eventail`.

**Rejeté.** Lisser aussi les chaînes à coin franc : l'éventail du « E » passait de 18 à 42 cordes.
Remplacer la direction sur deux demi-largeurs à chaque bout : jusqu'à 4 % de couverture perdue.

**Limites.** Un petit éventail peut rester à un bout où le squelette crochète vers un coin. Sur un
contour très découpé, le squelette reste fragmenté en branches et la couverture estimée peut
baisser de quelques points (96,1 à 92,8 % sur la bande crantée de repro) ; l'axe médian y est
préférable.

## Satin directionnel à barreaux imposés (SATIN-DIR-01 L2, 2026-12-08)

Cinquième méthode, `directional_satin` (`SatinStrategy::Directional`), opt-in : elle ne
figure ni dans `best` ni dans `available_strategies()` (banc `satin-compare`), car elle exige
des **barreaux** (`AutoSatinGuide::bar_end`, tracés dans Studio ou passés par `guides` avec
`bar_end_mm`). Chaque barreau est une traversée **imposée** et cousue telle quelle.

1. **Topologie admissible** : une pièce sans trou, au moins un barreau, chaque extrémité à
   moins de 0,5 mm du contour. Sinon : refus nommé, aucune colonne.
2. **Rails déduits** : autour du contour (sens trigonométrique), les extrémités doivent se
   lire a₁…aₙ bₙ…b₁ (échelle sans croisement) ; ce motif fixe l'ordre des barreaux et les
   deux bords. Le sens donné par l'utilisateur ne change pas la géométrie ; le bord A est
   celui qui porte la majorité des extrémités `a`. Sinon : « barreaux croisés ou dans un
   ordre incompatible avec une seule colonne ».
3. **Embouts** : au-delà d'un barreau d'extrémité non terminal, les rails se rejoignent au
   milieu de l'arc d'embout ; les fils qui longent le contour (embout plat) sont écartés
   comme trop courts. Un barreau **terminal** borne la colonne et la zone au-delà est
   annoncée non cousue.
4. **Correspondance monotone** : entre deux contraintes, les abscisses curvilignes avancent
   linéairement sur les deux rails ; pas = `spacing` sur le bord le plus long de
   l'intervalle. Pas d'interpolation d'angle indépendante de la géométrie ni de lissage
   propre : la régularisation est celle du solveur commun SATIN-ORIENT-01, branchée le
   2026-12-09 (section « Satin directionnel : solveur commun d'orientation » plus bas).
5. **Contrôle** : traversées voisines qui se croisent et traversées hors de la forme sont
   comptées et nommées dans les messages ; jamais de correction silencieuse.

Finitions, sous-couches, compensation, fractionnement et arrêts sont ceux de tous les
auto-satins (en aval). Essais réels (CLI) : rectangle 30 × 4 mm à trois barreaux
(oblique, droit, oblique) couvert à 99,9 % ; U de 4 mm à trois barreaux (deux jambages, le
sommet) en satin tournant couvert à 99,8 %, sans message. Restes : validateur commun
(SATIN-VALID-01), anticipation des virages (SATIN-ORIENT-01), formes trouées ou ramifiées.

## Vitesse de rotation des fils bornée : solveur commun d'orientation (SATIN-ORIENT-01 L2, 2026-12-09)

*État : livré en PR, testé ; non validé sur machine. Seuil non calibré textile.*

**Constat** (recette SATIN-RECETTE-01, baseline c4d5fe9a) : en squelette, l'angle des fils
réellement émis tournait au-delà de 15°/mm (p95) sur le coude (17,4), la courbe serrée (16,3), la
bande percée (15,3) et la bande dentée (29,6). Le lissage du 2026-12-07 ôte le bruit de l'axe mais
ne borne rien : un bout crochu, une courbe resserrée ou deux guides proches font encore pivoter les
fils d'un coup.

**Solveur** (`libs/auto_satin/src/orientation_solver.{hpp,cpp}`, interne). Stations triées par
abscisse physique (pas quelconque), orientation souhaitée modulo π, ancres facultatives :

- déroulement modulo π (179° puis 1° = 2°, jamais 178°) ;
- borne `|Δθ| ≤ ω·Δs`, ω uniforme ou propre à chaque pas (`step_rate_rad_per_um`, prévu pour une
  borne plus stricte sur colonne large) ;
- solution = milieu des deux enveloppes de Lipschitz de la cible (McShane-Whitney) : écart maximal
  minimal ; une cible déjà assez lente est rendue telle quelle, un bruit rapide revient à sa
  moyenne (plateau), une rupture est étalée symétriquement avant et après (transition anticipée),
  résultat indépendant du sens de parcours ;
- ancres (guides) exactes ou à tolérance, appliquées par écrêtage dans leur enveloppe, ce qui
  conserve la borne. Deux ancres incompatibles : la borne est relevée au minimum, entre elles
  seulement, et le conflit est rendu (paire, vitesse requise) ; jamais de violation silencieuse ;
- axe fermé : enroulement (multiple de π) conservé, couture continue (trois périodes déroulées) ;
  enroulement plus rapide que la borne signalé (`winding_exceeds_rate`) ;
- O(n) : environ 30 ns par station (Release, conteneur Linux, 400 à 400 000 stations), déterministe.

**Intégration** : `sample_axis` (squelette et axe médian, via `finish_from_chains`) calcule
l'orientation souhaitée sur une grille de 0,1 mm couvrant les bouts prolongés, y insère les
abscisses des guides comme ancres exactes, régularise, puis **recalcule chaque corde** depuis
l'orientation régularisée (pas de correction d'angle sans réintersection ; plancher `min_sin`,
garde de rayon et limite de convergence inchangés). Le lissage de la direction (`smooth_direction`)
reste l'étape de débruitage ; le solveur ne s'y empile pas, il borne ce qui reste. Guides
incompatibles : message « guides d'orientation incompatibles avec la vitesse de rotation
maximale » dans le diagnostic. Le balayage parallèle garde son limiteur propre (déjà < 5°/mm).

**Réglage** : 12°/mm sur l'axe (`kOrientationMaxRateDegPerMm`), borne κ/r désactivée. La métrique
mesure la rotation par mm entre milieux de fils, distance plus courte que l'avance sur l'axe du
côté intérieur et aux bouts écrêtés ; 15°/mm sur l'axe ne faisait presque rien (coude 17,4 → 10,5,
courbe serrée inchangée). Essais (squelette + axe médian, 32 formes) : 10°/mm perd 0,7 point de
couverture sur le coude ; κ = 0,5 à 1 n'apporte rien de plus à 12-15°/mm.

**Mesure** (`scripts/satin_recette.py`, baseline → candidat, p95 °/mm, squelette) : coude
17,4 → 8,4 ; courbe serrée 16,3 → 10,1 ; bande percée 15,3 → 13,8 ; largeur variable 11,1 → 9,6 ;
axe médian coude 10,5 → 8,8. Paires au-delà de 15°/mm : 116 → 70 (squelette + axe médian).
Couverture : aucune perte au-delà de la tolérance (bande dentée 98,6 → 98,4 %, S 98,96 → 98,92 %,
autres égales ou meilleures). `compare` : aucune régression.

**Limites.** Le maximum ponctuel monte sur le coude (38 → 68°/mm) et la bande dentée (44 → 66°/mm) :
une paire de fils dans le remplissage du coin en onglet et au pied d'une dent, deux défauts de
topologie (coin, branches du squelette) hors de portée d'un solveur le long d'un axe (lots L5 et
SATIN-VALID-01). Bande dentée : p95 inchangé (29,8) pour la même raison. Le satin guidé et le satin
manuel ne consomment pas encore le solveur ; le satin directionnel le consomme depuis le
2026-12-09 (section suivante).

### Satin directionnel : solveur commun d'orientation (SATIN-DIR-01 L2 suite, 2026-12-09)

*État : livré en PR #521, testé (Catch2, recette géométrique) ; non validé sur machine.*

`generate_directional_satin` consomme désormais `detail::solve_orientation` entre le premier et
le dernier barreau :

- **Stations** : chaque traversée candidate de l'interpolation monotone (et chaque barreau) ;
  abscisse physique = longueur cumulée entre milieux ; cible = orientation géométrique de la
  traversée (modulo π, déroulée). Les traversées plus courtes que `min_thread_length` restent
  géométriques (pointes, non émises de toute façon).
- **Barreaux** = ancres exactes (tolérance 0) : jamais déplacés, toujours cousus tels quels.
- **Borne** : `SkeletonSatinParameters::directional_max_rate_deg_per_mm` (12°/mm, même référence
  que l'axe en squelette ; 0 = désactivée, comportement antérieur). Comme pour l'axe, la borne
  suit la rotation géométrique là où le rayon qu'elle implique dépasse 1,5 fois la demi-largeur
  (les fils voisins ne s'y croisent pas avant le bord).
- **Réintersection** : chaque traversée dont l'orientation corrigée s'écarte de plus de 0,05° de la
  cible est recalculée comme la droite de direction corrigée passant par son milieu, recoupée avec
  chaque rail (racine la plus proche de l'abscisse géométrique). Jamais un angle sans géométrie.
- **Monotonie** : fenêtre de recherche sur chaque rail = de la traversée précédente (déjà
  recalculée) au prochain barreau. Une traversée non corrigée dépassée par la précédente est
  recoupée à sa propre orientation dans la même fenêtre. Sans racine dans la fenêtre, l'extrémité
  est bornée (correction partielle, comptée dans `diagnostics.orientation_partial`) ; les traversées
  réorientées sont comptées dans `diagnostics.orientation_adjusted`.
- **Conflits** : deux barreaux trop proches pour leur écart d'angle → borne relevée entre eux
  seulement, message « paire(s) de barreaux imposent une rotation plus rapide que la borne ».
- **Embouts** exclus : au-delà du premier et du dernier barreau, l'éventail vers la pointe est
  imposé par la forme. Essai (régularisation des embouts aussi, corpus de recette) : résultats
  mitigés (bande dentée p95 13,6 → 9,5°/mm, courbe serrée 16,1 → 11,6, mais S 9,9 → 12,3 et
  maximum de la courbe serrée 21 → 29°/mm) ; non retenu.

**Mesures** (2026-12-09). Tests analytiques (`test_directional_satin.cpp`) : bande de 8 mm à deux
barreaux (116,6° puis 45° en 6,5 mm) : rotation maximale entre barreaux 13,2 → 12,2°/mm, 27
traversées réorientées (8 partielles), couverture inchangée (99,97 %), aucune traversée voisine
croisée, extrémités monotones sur les deux bords, barreaux exacts. Barreaux à 45° puis 135° à
4 mm : conflit déclaré, barreaux exacts. Corpus de recette (14 formes à barreaux, 0,4 mm) :
aucune différence avant/après entre barreaux, car l'interpolation géométrique y reste sous la borne
(colonnes de 4 mm : la borne suit la rotation géométrique). Le solveur agit donc sur les colonnes
larges et les barreaux rapprochés, pas sur les cas courants. Déterminisme vérifié (deux exécutions
identiques).

### Satin directionnel dans les outils existants (SATIN-DIR-01 L4, 2026-12-09)

Matrice complète : [satin-directionnel-integration.md](satin-directionnel-integration.md).
Deux corrections du moteur et des commandes en sont issues :

- **Fils posés le long d'un embout plat** : entre la pointe d'embout et les coins, les traversées
  interpolées longent le bord droit de l'embout (largeur nulle). Le filtre qui devait les écarter
  testait « milieu sur le bord ET hors de la forme », mais un point posé sur le bord est ambigu
  pour un test pair-impair. Ces fils restaient donc en tête de colonne, et le push d'extrémité
  était sans effet (deux fils de même milieu). Nouveau critère : le quart, le milieu et les trois
  quarts du fil sont tous à moins de 0,1 mm du bord. Recette (14 formes à barreaux) :
  - maximum de rotation : rectangle 20,5 → 0,4 °/mm, biseau 20,5 → 2,5, U 20,5 → 4,4 ;
  - débordement : par exemple 11,9 → 11,1 % sur le rectangle ;
  - 4 à 20 points de moins par forme ;
  - couverture mesurée : jusqu'à −0,8 point (bande bruitée 100 → 99,2 %, U 99,6 %, courbe
    large 99,8 %). C'est la trace de 0,5 mm que ces fils de largeur nulle laissaient le long du
    bord, pas une matière réellement couverte.
- **Barreaux cassés par un déplacement** : `TranslateVectorObjectCommand` (déplacement, collage
  décalé, duplication) et `ScaleVectorObjectCommand` ne transformaient que l'ancre ; l'extrémité B
  et les guides en courbe suivent désormais.

### Corrections de relecture (PR d'intégration satin, 2026-12-09)

- **Courbes valides suivies** : la borne de 12°/mm ne s'applique plus là où la perpendiculaire à
  l'axe reste valide. Si le rayon de courbure de l'axe (mesuré sur ±1 mm, bruit moyenné) dépasse
  1,5 fois la demi-largeur locale (`SamplerParams::follow_curve_radius_ratio`), la borne locale
  vaut 1,1 fois la courbure de l'axe. Les arcs serrés des petites lettres et des micro-régions
  gardent ainsi des fils perpendiculaires (arc de rayon 2 mm sur une colonne de 1,5 mm : écart à
  la perpendiculaire < 8°). Les coins, dont le rayon est plus petit que la largeur, et le bruit
  restent bornés.
- **Axe fermé avec ancres incompatibles** : un dépassement de la borne à la couture est rendu
  comme conflit, jamais en silence.
- **Deux guides à la même abscisse** : déclarés en conflit (vitesse requise infinie), au lieu
  d'abandonner le second sans le dire.
- **Message de conflit** : la vitesse est affichée « plus de 1000 deg/mm » au-delà de cette
  valeur ou si elle est infinie (plus de conversion indéfinie).

Recette après corrections (baseline c4d5fe9a, p95 en °/mm) :

| Forme | Méthode | Avant | Après |
|---|---|---|---|
| coude | squelette | 17,4 | 8,4 |
| courbe serrée | squelette | 16,3 | 10,9 |
| trou | squelette | 15,3 | 13,2 |
| coude | axe médian | 10,5 | 9,7 |

Paires de fils au-delà de 15°/mm : 126 → 91. `compare` : aucune régression.

Limites connues :
- le solveur s'exécute morceau par morceau de squelette ; à une jonction, la borne n'est pas
  garantie (rattrapage par `junction_fan`) ;
- un saut de cible d'exactement ±90° dépend du sens de parcours ;
- le plancher `min_sin` s'applique après le solveur.

## « Satin peu convaincant » : écart perdu, méthode mal choisie, teinte fausse (2026-12-22)

Signalé sur un motif réel (60 formes converties de tatami en satin). Trois causes distinctes :

1. **Réglages perdus à la conversion.** Un tatami réglé à 0,25 mm avec compensation automatique
   devenait un satin à 0,40 mm sans compensation, sur 60 formes sur 60. L'écart et la compensation
   suivent maintenant l'objet quand le type change, s'ils diffèrent du défaut de leur type
   (`carry_settings.hpp`, opérations `auto_satin` et `set_stitch_type`). Un `spacing_mm` explicite
   l'emporte ; le croisé est exclu (son écart est celui d'une couche volontairement aérée).
2. **Note de « Meilleur satin » aveugle à l'allure.** Elle comptait la couverture et les colonnes,
   pas les éventails ni les fils couchés le long de la forme. `SatinMetrics` mesure maintenant
   `pinched_ratio` (part du fil dont un bout avance de moins de 40 % de l'avance du milieu) et
   `slant_ratio` (|cos| moyen entre le fil et la ligne médiane). La note retire 10 x pincement et
   10 x (inclinaison - 0,25). Une méthode qui couvre 10 points de moins que la plus couvrante est
   écartée. Sur le motif, l'effet est limité à quelques formes : le nombre de paires au-delà de
   15°/mm passe de 481 à 465.
3. **Teinte dépendante du sens de couture** : défaut d'AFFICHAGE, voir
   `docs/desktop-v2/19-rendu-realiste-gpu.md`.

Studio prévient aussi quand une forme est découpée en 6 morceaux ou plus : un tatami y serait plus
régulier. Le satin n'est pas refusé.

**Piste rejetée : lisser le contour rétabli.** La conversion rétablit le contour exact de la région
(marches de pixels) alors que Studio numérise en courbes. Le remplacer par un contour lissé
(`fit_pixel_curves`, 1,5 px) n'améliore pas les fils : hors une forme très découpée, 384 paires au
lieu de 352 au-delà de 15°/mm, et des éventails nouveaux sur des formes courtes. Ne pas retenter
sans une autre mesure.

Limites :
- le satin pose deux fils par écart : 0,25 mm fait environ 3,2 couches de fil. Non essayé sur
  machine, peut être trop dense ;
- la couverture affichée suppose l'espace entre deux fils consécutifs rempli : elle ne descend pas
  quand l'écart augmente ;
- l'ancien bureau (`MainWindow::stitchParamsForType`) repart toujours des réglages par défaut.

## Bords appariés : une forme hachée cousue d'un seul tenant (2026-12-22)

Une forme courbe et dentée (dessous de chapeau de champignon) sortait en 15 colonnes et 27 sauts :
le squelette ouvre une branche par dent. `auto_satin::pair_edges` relie directement les deux bords.

1. **Bouts** : parmi 96 points du contour, les 6 meilleurs couples (somme des largeurs sondées).
2. **Correspondance** : appariement monotone des deux côtés par programmation dynamique, au coût de
   la longueur du fil, plus 6 mm si le fil sort de la forme.
3. **Lissage** : un bord qui attend l'autre fait un éventail. L'attente est étalée sur 0 à 3,5 mm ;
   les cinq dosages sont cousus et le mieux noté est gardé.
4. **Barreaux** aux changements d'allure (Douglas-Peucker, 0,35 mm), puis un barreau de plus là où
   un défaut reste, s'il réduit les défauts.

Le résultat est un satin **directionnel à barreaux automatiques**, donc modifiable à la main. Ce n'est
**ni un type de point ni une méthode de plus** : `plan_best_auto_satin` l'essaie seul, si la forme
est d'un seul morceau sans trou, si toutes les autres méthodes la découpent en 4 colonnes ou plus et
si aucun guide n'a été posé à la main. Relancer le calcul remplace les barreaux automatiques, jamais
les manuels.

Le satin directionnel gagne au passage deux règles, valables aussi pour des barreaux manuels : un fil
interpolé qui survole un creux s'arrête à son bord, et un fil qui en croise un autre en se confondant
avec lui (moins de 0,4 mm) est écarté. Les deux sont annoncés ; un barreau n'est jamais touché.

**Mesures.** Sur les 60 formes du motif, une seule change : 15 colonnes → 1, sauts 27 → 2, couverture
98,4 → 97,9 %, paires au-delà de 15°/mm sur le motif 465 → 393. Sur 27 arches dentées de synthèse, 23
passent de 7 à 17 colonnes (squelette) à une seule, couverture de 97,4 à 99,4 % ; les 4 autres étaient
déjà cousues d'une pièce par l'axe médian. Une bande dentée DROITE l'est déjà par le balayage.

**Interface.** « Méthode de calcul » passe au niveau Expert et le dialogue de conversion ne demande
plus de stratégie (la valeur reste acceptée par `satin.auto`). La liste des types montre Contour,
Tatami et Satin d'abord, les autres sous « Effets et points spéciaux ».

Limites :
- une forme à trous reste découpée (le grand chapeau du motif : 15 colonnes, 2 trous) ;
- sur le flanc d'une dent presque parallèle aux fils, le fil passe d'un coup du fond du creux au haut
  de la dent : un pli reste visible ;
- jamais essayé sur machine.

## Dix corrections des axes : squelette et axe médian (2026-12-23)

Chaque défaut a été mesuré sur `main` avant correction. Les cas 1 à 9 ont un test qui échoue sur
l'ancien moteur (`tests/unit/auto_satin/test_axis_quality.cpp`). Mesures à 0,4 mm ; S = squelette,
M = axe médian.

| # | Défaut | Correction | Avant | Après |
|---|---|---|---|---|
| 1 | Une croix inclinée perd sa jonction : quatre branches se rejoignent sur un bloc de 2 x 2 pixels dont aucun n'a trois voisins séparés | Nombre de croisement mesuré aussi sur la couronne du bloc (`build_skeleton_graph`) | S, croix à 17° : 2 colonnes, 21 fils écourtés | 4 colonnes, 0 |
| 2 | Deux jonctions distantes de moins d'un demi-rayon donnent une colonne d'un à trois fils | `merge_close_junctions` : arête contractée en son milieu | S, `star5` : 7 colonnes dont 2 minuscules | 5, 0 |
| 3 | Zhang-Suen ronge par le bout les diagonales de deux pixels : un bras large disparaît | `RasterizationParameters::keep_diagonal_tips` (Lü et Wang : 3 voisins au moins), marches en trop retirées ensuite | S, `deep_channel` : 64,8 % couverts | 99,1 % |
| 4 | Le bout de l'axe se couche vers un coin carré | Rayons de coin élagués (`corner_ray_slope`), crochets coupés (`trim_corner_hooks`) ; le bout droit est prolongé | S, rectangle de 2 mm à 7° : 750 µm hors axe | 30 µm |
| 5 | Un guide tourne toutes les branches à portée | Il n'agit que sur la plus proche (égalité à 50 µm : toutes) | S et M, T guidé sur le fût : barre à 118,6° | 90° |
| 6 | Un trou d'épingle dédouble la colonne | Trous de diagonale <= 0,4 mm ignorés par l'axe, comptés dans `ignored_pinholes` ; couverture mesurée sur la forme d'origine | S et M : 4 colonnes | 1 |
| 7 | Un contact ou une boucle de 20 µm fait refuser tout le contour | Réparation par union (puis retrait de 2 µm), acceptée si l'aire change de 1 % au plus | M : refus | brodé |
| 8 | Un contour très détaillé donne un rameau par ondulation | Axe calculé sur un contour allégé (1/50 de la largeur, 5 à 50 µm) ; les fils restent mesurés sur le contour exact | M, 5000 points : 63 colonnes, 93,6 % ; 7000 points : refus | 1 colonne, 98,8 % ; accepté |
| 9 | Le reste de fin de colonne tombe sur un seul intervalle | Réparti sur les douze derniers, couture des anneaux comprise | S et M : 150 à 510 µm pour 400 | 383 à 413 µm |
| 10 | Le rognage aux cellules teste un point tous les 40 µm ; la recherche de conflits compare toutes les paires | Marche à longueur sûre (l'avance d'une cellule varie d'au plus 2 par unité de longueur) ; balayage en x | 1 410 ms sur les 76 essais de mesure | 832 ms, traversées identiques |

Le nettoyage borné ne vide plus un morceau connexe du graphe : une forme étranglée jusqu'au contact
garde un axe de chaque côté.

**Recette sur points émis** (`scripts/satin_recette.py`, 110 essais, `libs/auto_satin` seul changé) :
mêmes statuts, 12 mesures en mieux, 15 en moins bien selon ses tolérances, dont 8 sont un nombre de
points. Bande dentée au squelette : 17 colonnes → 1, 33 sauts → 2, couverture 98,4 → 99,95 %, rotation p95
30,1 → 15,2 °/mm. Pire p95 du corpus : 35,0 → 16,1 °/mm.

**Contreparties mesurées.** Axe médian : `biseau` et `rail_partiel` couvrent maintenant leur pointe
(98,9 → 100 %, 96,0 → 99,9 %) mais les fils y tournent (p95 0 → 6,7 et 1,7 → 8,0 °/mm) ;
`courbe_serree` perd 0,6 point de couverture. Débordement : au plus +1,2 point. `trident` en axe médian : l'aiguille, laissée sans fil auparavant, est
brodée, mais un petit coin reste vide à la jonction (98,2 → 97,5 % de couverture). Bande ondulée :
le squelette gagne ou perd 0,1 point selon le nombre de points. Un coin de 53° à 90° n'est plus une
branche.

**Reste.** U à bras de 8 mm : environ 70 fils écourtés au coude et un écart de 3,5 à 6,7 mm entre deux
fils, inchangé. Ces chiffres sont géométriques : **rien n'a été cousu.**
