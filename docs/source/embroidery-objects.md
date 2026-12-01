# Objets de broderie

Public : utilisateur avancé, développeur. État : **Implémenté** (quatre types).

## Définition

Un `document::EmbroideryObject` porte l'**intention de couture** : un type de
point et ses paramètres, une couleur de fil, un lien vers l'objet vectoriel
source, un état de visibilité et de verrouillage. Ses **points ne sont pas
stockés** dans l'objet : ils sont régénérés à la demande (séparation
intention/points).

## Le variant `StitchParams`

Le type de point est un `std::variant` à quatre alternatives :

| Objet | Params | Géométrie suivie | Sous-couche |
|---|---|---|---|
| Point de contour | `RunningStitchParams` | contours de l'objet vectoriel | non |
| Remplissage tatami | `TatamiParams` | régions pleines (avec trous) | contour et/ou rangées perpendiculaires (désactivées par défaut ; activées selon l'aire par l'auto-numérisation) |
| Colonne satin | `SatinParams` | deux **rails** portés par l'objet | centrale (point droit) |
| Remplissage directionnel | `DirectionalFillParams` | régions pleines ; points qui suivent des **guides** | contour + perpendiculaire (du tatami) |

Le satin est particulier : il **porte sa propre géométrie** (deux rails
éditables), car une colonne ne se déduit pas d'un simple contour.

## Tableau récapitulatif

| Objet | Générateur | Paramètres clés | Statut recommandé |
|---|---|---|---|
| Running (simple/double/triple) | `run_stitch` + `apply_repeats` | `stitch_length`, `min_length`, `repeats` | Implémenté |
| Tatami | `fill_tatami` | `row_spacing`, `stitch_length`, `angle`, `inset`, `stagger` | Partiel |
| Satin | `fill_satin` | `density`, `pull_compensation`, `center_underlay` | Expérimental |
| Directionnel | `fill_directional` | `guides`, `break_lines`, `row_spacing`, `stitch_length`, `handmade` | Expérimental |

| Point de croix (HP-STI-012) | `fill_cross_stitch` | `cell`, `grid_angle`, `full_cross`, `passes`, `hidden_underpath` | Nouveau |
| Appliqué (HP-SPEC-001) | `generate_applique` | `placement_length`, `tack`, `tack_width`, `tack_spacing`, `cover_width`, `cover_density`, `cut_offset`, `stops` | Nouveau |
| Concentrique (HP-STI-007) | `fill_contour` | `row_spacing`, `stitch_length`, `min_length`, `inset`, `spiral`, `center` (facultatif) | Nouveau |

**Remplissage concentrique** (`ContourFillParams`, HP-STI-007). Des anneaux parallèles au contour
de la région sont cousus de l'extérieur vers l'intérieur (`spiral` vrai : spirale continue ;
faux : anneaux fermés reliés par un court pas). Deux géométries selon `center` :

- **absent** (défaut, comportement historique) : anneaux décalés du bord par `inset_path_set`,
  écart `row_spacing`, un anneau grandit autour de chaque trou ;
- **présent** (FILL-CENTER, 2026-11-28) : l'anneau k est une **copie réduite** du contour
  extérieur vers ce point, homothétie de facteur 1 − k/N avec N = ⌈Rmax / `row_spacing`⌉, Rmax
  étant la plus grande distance du centre aux sommets du contour. Les anneaux sont rognés à la
  région (trous compris) aux points d'intersection exacts. En spirale, l'échelle décroît
  continûment le long de chaque tour : sans saut tant que la région est étoilée par rapport au
  centre, fin au centre. Les portions rognées sont réordonnées comme celles de la spirale
  (`route_parts`). Code : `fill_centered` dans `libs/stitch_generation/src/contour_fill.cpp`.

**Précaution de brodabilité** : avec un centre, l'écart vaut `row_spacing` seulement du côté le
plus éloigné du centre ; il se resserre du côté proche, où la densité augmente (fortement si le
centre est près d'un bord). Contrôler la carte de densité, voire augmenter `row_spacing`.
Exposé au CLI/MCP (`set_params` : `center_mm` = `[x, y]` en mm, `null` pour revenir au centre
automatique) et dans Studio (viseur de centre au canevas, champ « Centre des anneaux » de
l'inspecteur ; voir le guide utilisateur, *Viseur de centre*).

**Remplissages radial et en spirale** (`RadialFillParams`, HP-STI-008 ; `SpiralFillParams`,
HP-STI-009 ; code `radial_fill.cpp`, `spiral_fill.cpp`). Le radial coud des rayons depuis le centre
(plus nombreux vers l'extérieur, densité constante à la périphérie), en aller-retour ; la spirale
suit une spirale d'Archimède de pas `row_spacing`. Sur une forme non étoilée par rapport au
centre (bras, tentacules, trous), un rayon ou un tour traverse plusieurs fois la région : cousu
dans l'ordre brut, le tracé saute d'un bras à l'autre à chaque rayon (aller et retour) ou à chaque
tour, d'où des coupes en masse.

- **Radial : balayage en bandes.** Les rayons sont parcourus dans l'ordre angulaire ; chaque
  portion de rayon prolonge la *bande* ouverte qu'elle recouvre le plus radialement ; une bande
  que le rayon traverse sans la prolonger est close, une portion orpheline en ouvre une. Une
  bande (un bras) est cousue d'un seul tenant en aller-retour, puis l'aiguille passe à la bande
  dont un départ (sens de parcours, sens du premier rayon) est joignable par une liaison
  intérieure courte, sinon à la plus proche. Les liaisons d'au plus `min(5 mm, 2 ×
  stitch_length)` sont cousues avec une tolérance de bord de 25 µm (une corde de bord concave
  entre deux rayons voisins n'est pas un saut). Forme étoilée : une seule bande, l'ordre
  historique.
- **Spirale : même balayage, par tour.** Les arcs rognés sont pris dans l'ordre de θ ; un arc
  prolonge la bande dont le dernier arc, décalé d'un tour (2π, un `row_spacing` plus loin), le
  recouvre le plus en angle, sinon il ouvre une bande. Chaque arc est cousu dans le sens qui le
  rapproche de la fin de la bande (aller-retour d'un bord du bras à l'autre). Mêmes règles de
  passage d'une bande à l'autre que le radial ; au-delà de la liaison courte, liaison
  strictement intérieure (cousue) sinon saut. Moins de 4 arcs (spirale continue ou presque) :
  tracé historique, portions réordonnées par `route_parts` (`fill_geometry.hpp`), qui sert
  aussi aux anneaux centrés du concentrique. `route_parts` est indexé en grille (extrémités par
  cellule, anneaux de cellules par distance croissante, départage (distance², rang, sens)),
  sans l'ancien plafond de 2 048 portions au-delà duquel rien n'était routé.

Mesure (2026-11-30, 6 projets réels dont tous les remplissages sont convertis dans chaque type,
export DST par défaut) : coupes radial 8 323 → 3 116, spirale 4 054 → 2 967 (tatami 3 162,
concentrique 2 581, inchangés). Liaisons visibles (brins cousus hors de la direction attendue que
rien ne recouvre ensuite) sur le grand objet de Tentabrode : radial 660 → 279 mm, spirale
834 → 381 mm. Le routage glouton seul donnait un peu moins de coupes (radial 2 841, spirale
2 630) mais bien plus de liaisons visibles (908 et 736 mm, stries croisées au rendu) : écarté,
de même qu'un arbitrage par objet sur le nombre de longs sauts, qui prédit mal les coupes
finales (le linker en cache une partie). L'écart de coupes vient surtout des petits objets aux
bords très crénelés (PhareExam), où le bord fait clignoter les portions et multiplie les bandes.

Le remplissage directionnel est détaillé dans son chapitre (*Remplissage
directionnel*) ; il se crée par conversion d'un tatami (inspecteur) ou via
*Type de points*.

**Point de croix** (`CrossStitchParams`, dernière alternative du variant). La région
vectorielle source est pavée par une grille de cellules carrées de côté `cell` (1 à 8 mm,
2,5 mm par défaut), ancrée à l'origine du projet et tournée de `grid_angle` ; une cellule est
cousue si son **centre** est dans la région (trous respectés). Chaque rangée est cousue en
tronçons de cellules contiguës, comme se brode une croix en rangs : toutes les jambes « / » à
l'aller, les « \ » au retour (`full_cross`) ; en demi-croix seules les « / » sont cousues, une
rangée sur deux en sens inverse. `passes` (1 à 3) répète chaque tronçon. Tous les points sont des
coins de cellule ; entre deux tronçons (trou, rangée non contiguë) la liaison est un saut, relié
par un trajet caché si `hidden_underpath`. Les points de fixation (entrée/sortie) sont ceux du
traitement de séquence commun (`SequenceFinishing`). Exposé dans le bureau (« Point de croix » du
menu *Type de points*, inspecteur : taille de cellule, angle, passes, croix complète) et au CLI
(`set_stitch_type` avec `cross_stitch`, `set_params` avec `cell_mm`, `grid_angle_deg`,
`full_cross`, `passes`, `hidden_underpath`).

**Appliqué** (`AppliqueParams`, HP-SPEC-001, dernière alternative du variant). L'objet suit le
contour de sa forme source (extérieur et trous) et coud, dans cet ordre : (1) la **ligne de
placement** en points droits (`placement_length`), (2) un **arrêt machine** (`Stop`) pour poser le
tissu, (3) le **point de maintien** (`tack` : droit, zigzag ou feston centré sur le contour,
`tack_width`, `tack_spacing`), (4) un second `Stop` pour couper l'excédent, (5) le **satin de
couverture** (`cover_width`, `cover_density`), un satin de bordure centré sur le contour qui passe
par le moteur satin. `stops = false` supprime les deux arrêts. Les `Stop` sont de vraies commandes
de la séquence : ils survivent aux codecs DST, PES, JEF et EXP (selon les options machine, un arrêt
peut être fondu en changement de couleur). Le **contour de découpe** du tissu est le contour source
décalé de `cut_offset` ; il s'exporte en SVG (mm) ou DXF. Bureau : menu *Broderie* (« Convertir en
appliqué », « Exporter le contour de découpe… »), type « Appliqué » du menu *Type de points* et
inspecteur. CLI : `set_stitch_type` avec `applique`, `set_params` (`placement_length_mm`, `tack`,
`tack_width_mm`, `tack_spacing_mm`, `cover_width_mm`, `cover_density_mm`, `cut_offset_mm`, `stops`)
et `openstitch-cli project applique-cut <osp> -o fichier.svg|dxf`. Reste : plusieurs tissus
(HP-SPEC-002), couleur de fil propre à chaque étape.

**Fondu multicolore** (`MulticolorGradientParams`, mission 2026-11-14, PR #341, dernière
alternative du variant). Type de broderie **autonome** : contrairement aux autres alternatives,
l'objet qui le porte (l'**ancre**) ne génère aucun point lui-même (`is_multicolor_gradient()`
exclu de `effective_sequence`) — il porte la palette (1 à 8 fils ; un seul fil = dégradé de densité jusqu'à
`end_density`), la transition (axe, courbe, géométrie droite/radiale/courbe/spirale/contour,
texture, écart des rangées), la direction des points facultative (`stitch_angle`) et la méthode (`GradientMethod` : `Directional`, `SatinInterlaced`,
`LongAndShort`, `ControlledScatter`, `CrossHatching`, persistées par nom). Les points réels sont
produits par des `EmbroideryObject` **physiques** distincts (satin/tatami/directionnel selon la
méthode), tagués vers l'ancre par `MultiBlendLink` (`document::find_gradient_group` résout le
groupe depuis l'ancre ou n'importe quelle couche). Directional/LongAndShort/ControlledScatter
réutilisent le remplissage directionnel, sur une **grille de rangées partagée** (2026-11-14,
voir `directional-fill.md` § « Grille partagée ») : toutes les couches tracent les mêmes rangées
et chacune coud sa tranche, ce qui garantit une couverture égale à celle d'un remplissage uni ;
la texture (`None`/`Feathered`/`LongShort`/`Stippled`) ne fait que déformer les frontières ; SatinInterlaced réutilise le satin à
rails, dérivés automatiquement du contour source (`stitch_generation::rails_from_contour`) quand
aucun n'existe déjà ; CrossHatching superpose des remplissages directionnels à guide droit, un
angle par groupe de couches. API : `project_ops::make_create/edit/remove_multicolor_gradient_
command` (méthode explicite) ; `make_create/edit/remove_multicolor_gradient_fill_command` restent
pour la compatibilité (méthode devinée depuis la texture). Rupture de compatibilité acceptée :
un groupe `multiBlend` d'un projet antérieur à cette refonte (sans ancre) est refusé explicitement
au chargement. Bureau : vraie entrée « Fondu multicolore » du sélecteur de type et **éditeur
unique** dans l'inspecteur (fils, technique, répartition, transition, profil de chaque transition ;
chaque réglage appliqué immédiatement en un pas d'annulation ; axe réglable au canevas). Les
anciens couples à deux fils restent lisibles et sont convertis à leur première modification.
Reste : édition manuelle des rails satin entrelacés, isolement des couches physiques hors
sélection/arbre d'objets.

Le tableau reflète la **qualité métier**, pas seulement la présence de code : le
running stitch est solide ; le tatami est fonctionnel, sa sous-couche et son
underpath caché existent mais sont désactivés par défaut (l'auto-numérisation
active la sous-couche) ; le satin est une génération simple à deux rails (voir les
chapitres dédiés). Aucun n'est validé sur machine réelle.

## Création

Depuis l'interface (menu Broderie) sur un objet vectoriel sélectionné, ou en lot
par la **classification automatique expérimentale des régions** (voir
*Limitations*) qui choisit le type selon la forme :

- bande fine compatible → une ou plusieurs sections de **satin topologique** ;
- autre zone **remplissable** → **tatami**, orienté selon l'axe principal de
  la région et avec une sous-couche selon son aire (voir *Numérisation
  automatique*) ;
- petite forme → **contour** cousu (point triple) ;
- satin **automatique** naïf : désactivé par défaut car il débordait sur les
  formes concaves/branchues (`AutoOptions::use_naive_satin` pour le réactiver).

Le **type se change ensuite** à tout moment (clic droit sur la forme ▸ *Type de
points* ▸ contour / tatami / satin / directionnel) via `SetStitchTypeCommand` (annulable) ;
l'action **Convertir les satins auto en tatami** répare en lot un projet importé.

Limitation : cette classification est une heuristique simple (largeur moyenne
= 2·aire/périmètre total) autour d'un moteur géométrique ; ce n'est pas encore
un moteur d'auto-numérisation robuste
comparable à un logiciel commercial. Elle produit des objets **éditables** qu'il
faut vérifier et retoucher.

## Régénération

`generate_sequence(project)` parcourt les objets **visibles** dans l'ordre,
insère un changement de couleur entre deux objets de couleurs différentes, et
appelle le générateur adapté à chaque type via `std::visit`. Le résultat est une
`StitchSequence`. Chaque commande porte l'`ObjectId` de sa source : l'interface
s'en sert pour afficher la broderie **dans la couleur de chaque fil** et pour
**filtrer** l'affichage (par type, couleur ou taille de zone).

## Couches (empilement d'objets sur une même zone)

État : **en cours de développement** (roadmap HP-OBJ-023). Une couche permet
de coudre plusieurs objets de types différents sur une même zone vectorielle,
à la manière des calques : par exemple un tatami puis un contour par-dessus.

- **Principe.** Il n'y a pas de nouveau champ dans le modèle : une couche est
  un `EmbroideryObject` ordinaire dont `source_vector` désigne le même objet
  vectoriel que l'objet de base. Elle est insérée juste après la base dans
  `project.embroidery_objects`.
- **Ordre de couture.** Comme `generate_sequence` parcourt les objets dans
  l'ordre du document, la couche est cousue **après** la base, donc par-dessus.
  Les points restent dérivés à la demande (`effective_sequence`), jamais
  stockés.
- **Création.** Le bouton **+ Couche** sous la liste Document (ou « Ajouter une couche » dans
  le menu de la ligne) empile en un geste une couche de la même famille de points que la
  ligne choisie, avec un fil complémentaire, sans dialogue. Maj + clic sur le bouton, ou
  « Ajouter une couche… » (menus de ligne, de canevas et Broderie), demande le type et la
  couleur. Sur une ligne de groupe, la couche est ajoutée au-dessus de la couche du dessus.
  Chaque ajout pousse `commands::AddLayerCommand(base_id, layer)`.
- **Liste Document.** Les couches d'une forme sont regroupées sous une ligne « Forme (N
  couches) » (« N sections » pour un plan satin) qui porte la pastille du fil de la couche du
  dessus et des cases Visible / Figé agrégées (partiellement cochées si les couches
  divergent) ; cocher la ligne agit sur toutes les couches, en un pas d'annulation. Le menu de
  ligne propose Ajouter une couche, Dupliquer la couche et « Supprimer cette couche ».
- **Nommage.** `<forme> – couche N`, N étant le premier numéro libre parmi les couches de la
  forme ; ajouter une couche depuis une couche n'empile pas les suffixes.
- **Duplication.** Dupliquer une forme (menu contextuel, Alt + glisser) copie aussi toutes ses
  couches, en un pas d'annulation.
- **Suppression.** « Supprimer la forme et ses N couches » (canevas) supprime tout ;
  « Supprimer cette couche » ne retire que la couche visée.
- **Annulation.** `AddLayerCommand` est un `ICommand` : un seul pas d'undo
  retire la couche et rétablit l'ordre précédent, redo compris.
- **Sélecteur de couches (Propriétés).** Dès qu'une forme a deux couches, un sélecteur apparaît
  dans l'inspecteur (fond puis dessus) avec une barre : ▲ Monter / ▼ Descendre (échange le rang
  de couture avec la voisine de la même forme, `ReorderEmbroideryCommand`), Masquer/Afficher
  (`SetEmbroideryVisibleCommand`) et Renommer… (`RenameEmbroideryCommand`), chacun en un pas
  d'annulation.
- **Clic au canevas.** Choisir une forme visée au canevas sélectionne sa couche du **dessus**
  (la dernière cousue) ; le menu contextuel du canevas agit donc sur elle et « Ajouter une
  couche… » empile par-dessus. Les autres couches se choisissent dans la liste Document ou le
  sélecteur.
- **Glisser-déposer.** Déplacer une couche dans la liste Document réordonne la pile **dans sa
  forme** : un dépôt hors de la forme est ramené au bord le plus proche de la pile. Maj enfoncé
  pendant le dépôt libère la contrainte (coudre une couche à un autre rang du dessin). Une forme
  à couche unique se déplace librement.
- **Limites.**
  - Pas de lien parent-enfant dans le modèle : supprimer la base **ne supprime pas** ses
    couches, qui restent sur la zone et deviennent des objets indépendants.

## Calques du document

État : **en cours de développement** (roadmap HP-OBJ-024). Les calques classent les **formes** au
niveau du document, au-dessus des couches d'une forme : *calque ⊃ forme ⊃ couches*. Un calque
« Broderie principale » peut recevoir la broderie, un calque « Effets » des formes posées par-dessus
qui couvrent plusieurs zones ; un effet propre à une seule zone reste une couche de cette forme.

- **Modèle.** `Project::calques` est ordonné du fond (cousu en premier) vers le dessus ; chaque
  `VectorObject` porte `calque` (invalide = calque du fond). Une liste vide est un calque implicite :
  les documents existants ne changent pas.
- **Ordre de couture.** Le rang du calque est la clé principale ; l'ordre de
  `embroidery_objects` ne départage que les objets d'un même calque (`Project::sewingOrder`).
  Un calque masqué n'est ni dessiné ni cousu. L'optimisation de l'ordre ne franchit pas les calques.
- **Panneau Calques** (au-dessus de la liste Document) : pile du dessus vers le fond, œil, cadenas
  (un calque verrouillé n'est plus saisissable au canevas), calque actif en gras — il reçoit les
  formes créées. Boutons + − ▲ ▼ ; double-clic pour renommer ; menu de ligne « Déplacer la sélection
  ici ». Chaque geste est une commande annulable (`commands/calque_commands.hpp`).
- **Suppression.** Supprimer un calque replie ses formes dans le calque en dessous.
- **Persistance.** `.osp` v9 (clés `calques` et `calque`), écrit uniquement si le document a des
  calques : un document sans calque garde sa version et reste lisible par les versions antérieures.
- **Limites actuelles.** Pas d'effet lié à ses cibles (une forme d'un calque supérieur est
  indépendante), calques absents de la CLI `project`, pas de glisser-déposer entre calques.

## Implémentation associée

- `libs/document/include/openstitch/document/embroidery_object.hpp` —
  `EmbroideryObject`, `StitchParams`, `RunningStitchParams`, `TatamiParams`,
  `SatinParams`.
- `libs/stitch_generation/src/generate.cpp` — `generate_sequence`, dispatch.
- `libs/autodigitize/src/autodigitize.cpp` — choix automatique du type.
- Tests : `tests/unit/stitch/test_generate.cpp`.
