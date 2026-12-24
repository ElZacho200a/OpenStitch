# Lettrage (texte brodé)

Le lettrage transforme un texte tapé par l'utilisateur en objets vectoriels (contours des
glyphes) et en objets de broderie **éditables**, régénérés comme les autres objets. Il couvre
les fiches HP-TXT-001, 002 (en partie), 003, 004 (en partie), 007 (cœur), 009, 012 (cœur, partiel) et 013
(en partie) de la feuille de route (`docs/roadmap-parite-hatch.md`).

## Architecture et justification (ADR lettrage)

**Décision : un objet « texte » dans le document + des lettres dérivées matérialisées.**

- `document::TextObject` (`Project::text_objects`) porte l'**intention** : texte UTF-8, police
  (référence), hauteur de capitale, espacements, interligne, alignement, crénage, origine,
  rotation, couleur, type de remplissage, largeur maximale de satin, densité.
- Les **lettres** sont des objets ordinaires : un `VectorObject` annoté `text_owner` (id du
  texte) par type de point nécessaire à la lettre, et un `EmbroideryObject` qui le suit. Elles
  passent donc par toute la chaîne existante (aperçu, sélection, ordre de couture, analyse,
  export DST) sans cas particulier.
- Les **points ne sont jamais stockés** (ADR-014) : ils sont dérivés par `effective_sequence`
  comme pour tout objet.
- Éditer le texte **remplace atomiquement** le texte et ses lettres
  (`commands::SetTextObjectCommand`) : un seul pas d'annulation, les nouvelles lettres reprennent
  la place d'ordre de couture des anciennes, l'annulation restitue exactement l'état précédent
  (retouches comprises). `RemoveTextObjectCommand` supprime le texte et toutes ses lettres.

Pourquoi matérialiser les lettres plutôt que les régénérer à chaque ouverture ?
(1) Le projet reste affichable et exportable **sans la police** (autre machine, police
désinstallée) : seule l'édition du texte est bloquée, avec un message explicite.
(2) Aucune nouvelle voie de génération parallèle : zéro risque de contourner
`effective_sequence` ou les retouches. (3) Le coût est un contour vectoriel par lettre, déjà le
régime des objets issus de l'auto-numérisation.

Contrepartie assumée : modifier le texte **ré-génère** ses lettres ; les retouches faites à la
main sur une lettre (nœuds, retouches de points) sont remplacées. Déplacer le texte entier au
canevas puis l'éditer conserve la position visible (`lettering::text_displacement`).

## Format `.osp` (schéma v6)

Clé `textObjects` (absente si le projet n'a pas de texte) et `textOwner` sur les objets
vectoriels. Tous les champs sont lus avec une valeur par défaut ; les énumérations hors plage
sont bornées. Un lecteur v5 refuse un fichier v6 (message « version plus récente ») ; un fichier
v1..v5 se charge, marqué migré (`LoadInfo::migrated`). Voir `project-format.md`.

## Bibliothèque `libs/lettering` (sans Qt)

- `Font` : police TrueType/OpenType via **FreeType** (licence FTL ; l'option GPLv2 n'est pas
  utilisée), encapsulée, jamais exposée. Contours aplatis (Béziers, tolérance 15 µm), hauteur de
  capitale mesurée sur « H », crénage de la table `kern`, `inspect_font_file` pour le catalogue.
- `layout_text` : positionnement (crénage, espacement des lettres et des mots, interligne,
  alignement gauche/centre/droite/justifié, lignes multiples, rotation). Les contours sont
  unis par la règle non nulle (`geometry::union_nonzero`) : trous des glyphes (A, O, e…) et
  composants qui se chevauchent (accents composés) sont corrects. Caractère absent de la police :
  omis et signalé (`glyphe-absent`, un seul avertissement groupé), jamais un carré silencieux.
  UTF-8 invalide : U+FFFD.
- `LayoutOptions` (HP-TXT-007 / 012) : réglages de mise en page qui ne sont pas (encore) dans
  `document::TextObject`, passés à `layout_text` et `BuildOptions::layout` :
  `kerning_overrides` (crénage manuel par paire : l'écart en µm **remplace** celui de la police
  pour la paire, même si le crénage automatique est coupé), `compose_marks`, `ligatures`
  (désactivées par défaut), `bidi`, `fallback_glyphs`.
- Unicode (HP-TXT-012, `unicode.hpp`, sans HarfBuzz) :
  - UTF-8 : séquences invalides, surcodées, substituts, tronquées ou hors plage donnent U+FFFD ;
    caractères sans rendu (largeur nulle, sélecteurs de variante, contrôles, U+FEFF) ignorés sans
    avertissement ; plans supplémentaires acceptés.
  - Accents : base + marque combinante (U+0300…) est **composée** en un glyphe précomposé quand la
    police l'a (table latine, grecque tonos, cyrillique й/ё) ; un précomposé absent est
    **décomposé** en base + marque si la police a les deux ; une marque libre se superpose à la
    lettre précédente sans chasse propre.
  - Repli : guillemets typographiques, tirets, espaces fines, « … » remplacés par un équivalent
    ASCII quand la police n'a pas le glyphe, avec l'avertissement `glyphe-remplace`.
  - Ligatures f (ff, fi, fl, ffi, ffl) sur demande, seulement si la police porte U+FB00…FB04.
  - Droite à gauche : `visual_order` (UAX #9 réduit : niveau de paragraphe, neutres, nombres qui
    gardent leur sens, parenthèses miroirées, marques attachées) réordonne hébreu et arabe ligne
    par ligne. L'arabe n'est **pas façonné** (formes isolées) : avertissement
    `ecriture-non-supportee`.
- `build_text_objects` : choix du point **par morceau de glyphe** (un « ä » = corps satin +
  deux points tatami) :

| Cas | Point | Avertissement |
|---|---|---|
| Petite forme pleine sans trou (point, tréma) | tatami | non |
| Trait moyen < 1 mm | contour | `trait-trop-fin` |
| Trait moyen > largeur max satin (6 mm par défaut) | tatami | `lettre-trop-large` (si satin demandé) |
| Sinon | **auto-satin par squelette**, vérifié : couverture mesurée ≥ 92 % | — |
| Squelette insuffisant (boucles, jonctions complexes) | tatami | `satin-impossible` |

  Épaisseur moyenne de trait = 2 × aire / périmètre. Tatami / contour forcés par l'utilisateur
  sont appliqués tels quels.
- Petites lettres (HP-TXT-013, partiel) : sous 8 mm de hauteur, pas de compensation de tirage,
  pas de retrait de bord ni de sous-couche de bord en tatami ; sous-couche centrale du satin
  seulement si le trait fait au moins 1,6 mm ; contour avec des points de 1,5 mm.
  **Densité** : sous 8 mm l'écart des traversées satin et des rangées tatami grandit
  linéairement jusqu'à +15 % à 4 mm de capitale (plafonné en dessous), arrondi à 10 µm et jamais
  plus serré que le réglage de l'utilisateur ; le point de tatami raccourcit à un tiers de la
  hauteur (entre 1,5 et 3 mm). Heuristique de prudence (moins de fil et de perforations dans des
  colonnes de 1 à 2 mm), à ajuster après essais de broderie réels. Tests de rendu :
  `test_build.cpp` (paramètres par hauteur, séquence cousue, bornes, déterminisme).
- Taille minimale (HP-TXT-009) : `check_text_size` et la règle d'analyse
  `stitch_analysis::analyze_text_objects` (< 5 mm : satin fragile ; < 3 mm : illisible ;
  lettres de trait < 1 mm cousues en contour), affichée dans le panneau Analyse.

## Polices de broderie (HP-TXT-002)

Une police TrueType ne décrit que des contours : l'application doit deviner où passent les
colonnes. Une **police de broderie** contient des lettres **déjà numérisées** : chaque lettre est
une suite d'objets de broderie (satin, tatami, point droit, tout type de point du projet) dans leur
ordre de couture, avec leurs réglages.

### Utiliser

- Studio : outil Texte, liste des polices, catégorie « Polices de broderie » (la liste indique la
  plage de tailles prévue), ou « Importer… » pour un fichier `.osfont` ou une police Ink/Stitch
  (voir plus bas).
- CLI, lots et MCP : `font_file` accepte un `.osfont` comme un `.ttf` (`add_text`, `set_text`).
- Tout le reste du lettrage s'applique : base courbe, rotation, alignement, crénage, retouche d'une
  lettre, couleur par lettre, connecteurs, édition du texte.

| Police livrée | Lettres | Hauteur de capitale |
|---|---|---|
| OpenStitch Satin (`resources/fonts/OpenStitchSatin.osfont`) | colonnes satin, passages cachés sous les colonnes | 8 à 50 mm |
| OpenStitch Fil (`resources/fonts/OpenStitchFil.osfont`) | un seul trait en point triple | 4 à 20 mm |

Les deux couvrent les capitales, minuscules et chiffres, les accents français et la ponctuation
courante (149 caractères), avec crénage. Dessin original du projet, licence Apache-2.0, produit par
`scripts/fonts/build_osfont.py` (`--check` signale un fichier qui n'est plus à jour). Contrôlées par
le moteur et en rendu ; **aucun essai brodé à ce jour**.

### Règles propres à ces polices

- La **taille** met à l'échelle les formes et les rails, pas la densité ni la longueur de point.
  Hors de la plage de l'auteur : avertissement `taille-hors-police`, pas de refus.
- La **densité** du texte agit en proportion : 0,4 mm (le défaut) rend la police telle quelle,
  0,6 mm espace les traversées de moitié.
- Le **type de point** et la largeur maximale de satin sont sans effet ; Tatami et Contour
  donnent l'avertissement `remplissage-police`.
- Une lettre absente dans une casse prend l'autre casse ; sinon `glyphe-absent`.
- Une lettre produit une forme et un objet par morceau, nommés « Lettre X », « Lettre X (2) »…

### Créer sa police

1. Numériser la lettre sur le canevas avec les outils habituels, dans l'ordre de couture voulu.
2. Sélectionner ses objets, puis lancer **Enregistrer comme lettre de police…** depuis la
   palette d'actions (Ctrl+K) : nom de la police, caractère, hauteur que ferait une capitale à cette échelle, dépassement sous la ligne de
   base (g, p, q…), blanc de chaque côté.
3. Recommencer pour chaque lettre. Une lettre existante est remplacée ; les lettres dessinées à
   une autre échelle sont ramenées à celle de la police. Le projet n'est pas modifié.

La police est rangée dans `%APPDATA%/OpenStitch/polices` (Linux :
`~/.local/share/openstitch/polices` ; `OPENSTITCH_USER_FONTS_DIR` change le dossier) et paraît
aussitôt dans la liste. Partir d'une police livrée est possible : écrire une lettre, la retoucher,
l'enregistrer (les champs sont alors préremplis). En ligne de commande : `project font-glyph` et
`project font-info` (voir *CLI projet*). Un fondu de couleurs est refusé (un seul fil), et les
retouches de points d'un objet ne sont pas reprises (le compte est indiqué par la CLI).

### Importer une police Ink/Stitch (HP-TXT-015)

[Ink/Stitch](https://inkstitch.org) publie plus d'une centaine de polices numérisées à la main. Une
police est un dossier contenant `font.json` et un ou plusieurs SVG. OpenStitch la convertit en
`.osfont` : les lettres restent des objets modifiables, à toutes les tailles prévues par l'auteur.

- Studio : outil Texte, liste des polices, « Importer… », choisir le fichier `font.json` du dossier.
  Le compte rendu (lettres prêtes, tailles, lettres écartées, licence) s'affiche sous le texte.
- CLI : `project font-import <dossier>` ; un dossier qui contient plusieurs polices les convertit
  toutes (voir *CLI projet*).

La police rejoint le dossier des polices de l'utilisateur. Une police déjà importée n'est pas
remplacée, sauf avec `--replace` : des lettres ont pu y être retouchées.

| Repris | Non repris |
|---|---|
| satin (rails, barreaux, densité, sous-couches, compensation, sens) | point de croix, tartan, méandres, ondulations, remplissage guidé ou découpé |
| point droit, point multiple, tatami, contour | changements de fil d'une police multicolore : un seul fil, à recolorer par lettre |
| ordre de couture, coupes, points d'entrée et de sortie | formes contextuelles et ligatures ; écritures liées comme l'arabe : police refusée |
| chasses, crénage, plage de tailles, licence, description | texte de droite à gauche ou vertical : seul le dessin de gauche à droite est lu |

Une lettre dont **un seul** tracé n'est pas reproductible est écartée en entier et nommée dans le
compte rendu : elle n'est jamais cousue à moitié. Une police dont moins d'un quart des lettres passe
est refusée.

Mesuré sur les 150 polices du dépôt Ink/Stitch (révision `c3de16e5`) : 106 converties en entier, 2 en
partie, 42 refusées (surtout le point de croix). Le rendu d'une vingtaine a été regardé ;
**aucune n'a été brodée** depuis OpenStitch.

**Licences** : chaque police garde la sienne, recopiée dans le `.osfont` avec son auteur. La plupart
sont sous SIL Open Font License ; une dizaine interdisent l'usage commercial et une interdit les
modifications, ce que l'import signale. Aucune n'est livrée avec OpenStitch.

Code : `formats::decode_inkstitch_glyphs` (lecture des calques), `project_ops::import_inkstitch_font`
(conversion). Les colonnes importées portent le réglage `continuous` (voir *Moteur de points*, §6.4).

### Format `.osfont` (version 1)

JSON UTF-8, longueurs en µm, Y vers le haut, origine au début de la chasse sur la ligne de base.

```json
{ "format": "openstitch-font", "version": 1, "name": "Ma police", "author": "", "license": "",
  "description": "", "capHeight": 10000, "minCapHeight": 8000, "maxCapHeight": 50000,
  "spaceAdvance": 3500, "kerning": { "AV": -900 },
  "glyphs": { "A": { "advance": 9000, "schemaVersion": 6,
                     "vectorObjects": [], "embroideryObjects": [] } } }
```

`vectorObjects` et `embroideryObjects` ont exactement le schéma du `.osp`, relu avec les mêmes
migrations (voir *Format de projet*) : tout type de point qu'un projet sait enregistrer peut servir
dans une lettre. Une lettre sans point à coudre, hors dimensions ou illisible fait refuser la
police avec le nom de la lettre. OpenStitch écrit `kerning` puis `glyphs` en dernier : le menu
des polices ne lit alors que la fiche ; un autre ordre reste valable, mais plus lent à lister.
Le projet garde les lettres matérialisées : il s'ouvre et s'exporte
sans la police, qui n'est nécessaire que pour modifier le texte. Code :
`lettering::EmbroideryFont`, `project_ops::save_font_glyph`.

## Interface

Outil **Texte (T)** : un clic sur le canevas pose l'origine et ouvre le dialogue. Menu
**Texte** : Nouveau texte, Modifier le texte (F2), Supprimer le texte. Double-clic sur une
lettre, ou bouton « Modifier le texte… » de l'inspecteur : même dialogue. Le dialogue
(police, hauteur, couleur, type de point, alignement, espacements, interligne, crénage,
position, rotation) montre un aperçu des contours et les avertissements ; la création vérifie le
satin lettre par lettre. Polices : deux intégrées (Bitstream Vera Sans Gras et Roman,
`resources/fonts/`, licence permissive du même dossier) et les polices installées (dossiers de
polices du système, énumérés par Qt, fichier passé à la bibliothèque).

### Crénage manuel et ligatures (HP-TXT-007, HP-TXT-012)

Le dialogue porte une liste **Crénage manuel** (une paire par ligne, `AV: -0,3 mm` ; deux
lettres, deux-points, valeur en millimètres, signe et « mm » facultatifs, virgule décimale
acceptée, limite ±20 mm) et une case **Ligatures**. Une ligne illisible est **ignorée avec un
avertissement** (« Ligne N ignorée… »), jamais en silence ; une paire répétée garde la dernière
valeur. `TextObject::kerning_pairs` / `ligatures` sont convertis en `LayoutOptions`
(`layoutOptionsFor`, `text_dialog.hpp`) pour l'aperçu, la création, l'édition et le calcul du
déplacement des lettres ; tout passe par la commande de texte existante (un seul pas
d'annulation). Persistance : schéma `.osp` v8, **conditionnel** (voir *Format de projet*) ;
champs vides = comportement et points d'avant. Les appelants hors interface qui reconstruisent
un texte (`project_ops`, correctif d'analyse « agrandir le texte ») doivent passer les mêmes
options pour un texte qui porte un crénage manuel.

## Limites connues

- Texte sur ligne droite seulement (bases arc/cercle/chemin : HP-TXT-005, enveloppes : 006).
- Pas de HarfBuzz : crénage `kern` et GPOS `kern` (paires, formats 1 et 2), pas de façonnage contextuel (arabe,
  écritures indiennes), pas de ligatures de la police autres que f. Les glyphes absents sont
  signalés. Le crénage manuel par paire et les ligatures sont stockés dans `TextObject`
  (`kerning_pairs`, `ligatures`) et saisis dans le dialogue (voir *Crénage manuel et ligatures*) ;
  seules les ligatures f sont gérées, et seulement si la police porte les glyphes U+FB00…FB04.
- Pas d'édition d'une lettre isolée conservée à la régénération (HP-TXT-008), pas de connecteurs
  optimisés entre lettres (HP-TXT-014) : l'ordre est celui de la lecture, le routage est celui des objets ordinaires.
- Polices de broderie : pas d'import des formats d'autres logiciels (HP-TXT-015) ; aperçu de la
  liste des polices dans la police de l'interface (l'aperçu exact est celui du canevas).
- Auto-satin : les lettres à boucle fermée avec jonction (4, 6, 9, R en Vera) retombent en
  tatami avec avertissement.
- Les polices à variations (variable fonts) sont lues à leur instance par défaut.

## Tests

`tests/unit/lettering/` (police, mise en page, Unicode, construction, commandes, alphabet complet A–Z,
a–z, 0–9, accents français : 100 % des lettres cousues, points dans la boîte du glyphe,
déterminisme), `tests/unit/project_io/test_text_persistence.cpp` (v5 → v6),
`tests/unit/stitch_analysis/test_text_rules.cpp`, `tests/unit/desktop/test_lettering_ui.cpp`
(catalogue, dialogue, outil, annulation). Polices de broderie :
`tests/unit/lettering/test_embroidery_font.cpp` (format, mise à l'échelle, bases courbes, alphabet
complet des deux polices aux deux bouts de leur plage),
`tests/unit/project_ops/test_embroidery_fonts.cpp` (enregistrement d'une lettre), parcours
`embroideryFontJourney` de `test_studio_digitize.cpp`.
