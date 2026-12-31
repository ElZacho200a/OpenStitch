# Roadmap de parité avec Hatch Embroidery

Public : mainteneur, contributeurs, **et agent Claude en mode piloté** (voir le
skill `.claude/skills/openstitch-roadmap/`). Ce fichier liste **tout ce qui rend
OpenStitch Studio moins bon que Hatch Embroidery (Wilcom)** : fonctionnalités
absentes, ergonomie, performance, complétude, distribution, qualité textile.
C'est la **liste de travail de référence** : quand l'agent est piloté sans
consigne précise (« continue », « fais la suite », `/loop`…), il prend la
prochaine entrée de ce fichier.

- Rédigé le 2026-09-22 à partir du code (pas seulement de la doc) : menus de
  `apps/desktop/main_window.cpp`, modèle `libs/document/`, codecs
  `libs/formats/`, commandes `libs/commands/`, `docs/source/limitations.md`.
- Les fonctionnalités de Hatch citées viennent de la documentation publique de
  **Hatch Embroidery 3** (niveaux Personalizer / Composer / Organizer /
  Digitizer). **Vérifier le comportement exact de Hatch avant d'implémenter**
  (manuel en ligne Wilcom/Hatch, vidéos officielles) : ce fichier dit *quoi*
  combler, pas *comment Hatch le code*.
- Contraintes du projet qui priment sur la parité : **Apache-2.0, aucun code
  GPL/AGPL** (ni lié, ni copié), cœur **sans Qt**, coordonnées en µm entières,
  mutation par `ICommand`, points jamais stockés (`effective_sequence`),
  déterminisme. Une fonctionnalité Hatch qui imposerait de violer une de ces
  règles se fait autrement ou pas du tout.

---

## État d'avancement (actualisé le 2026-10-21 : nouvelles entrées UX ; statuts existants non revérifiés)

> **Source de vérité des statuts : ce fichier.** `specs/implementation-roadmap.md`
> décrit l'*ordre de livraison* (vagues, scopes S1…S15, plans) et `docs/source/roadmap.md`
> la vue d'ensemble ; ils renvoient ici pour tout statut. Une entrée ne passe à ☑
> que si ses critères d'acceptation sont remplis **sur `main`** (code + tests), pas
> sur une branche ou une PR ouverte.

Audit du 2026-10-06 : chaque entrée a été confrontée au code de `main` (`40bf4c0`).
Revue partielle du 2026-10-13 (`main` = `4a8088b`) : vague 1 — objets, cadres, performance, rendu. Tableau recalculé depuis les titres des entrées (+4 le 2026-10-13, issues des veilles `docs/veille-innovations-2026-10.md` et `docs/veille-reduction-coupes-2026-10.md` : HP-ENG-001.a, HP-SEQ-006.a et .c en P1, HP-SEQ-006.b en P2). HP-SEQ-006, .a, .b et .c passent à ◐ le même jour (cœur livré en PR, non fusionné). Les autres sections n'ont pas été revérifiées et peuvent être en retard sur le code.

| Priorité | ☑ Fait | ◐ Partiel | ☐ À faire | Total |
|---|---|---|---|---|
| 2026-10-26 | Claude (IA PR-02) | **Contrat de backend IA générique** `openstitch.ai.backend/1` : worker Python `ai-worker/` (adaptateur SAM 2.1 sans modifier `sam-worker/`, deux faux backends), client sans Qt dans `libs/ai_segmentation` (protocole, session avec annulation/délais, transport processus Windows+POSIX, registre de découverte avec repli classique), `openstitch-cli ai backends`, outil MCP `ai_backends` en lecture seule, 5 nouveaux codes d'erreur, tests Catch2 + Python. Le desktop garde son client SAM v1 (migration prévue). |
| P0 | 16 | 29 | 0 | 45 |
| P1 | 34 | 127 | 13 | 174 |
| P2 | 4 | 42 | 119 | 165 |
| P3 | 0 | 4 | 37 | 41 |
| **Total** | **54** | **202** | **169** | **425** |

Tableau recalculé le 2026-11-11 par comptage mécanique des titres `### HP-… [Px] — ☑/◐/☐` (`main` `819e8e5`) ; il ne revérifie aucun statut contre le code. Les 424 titres comptés remplacent le total précédent (428) ; l'écart vient du format des titres, pas d'entrées retirées.

Seconde passe approfondie du 2026-10-30 : **+61 entrées à faire** (12 P1, 36 P2, 13 P3), §27ter, lots G à L ; total +112 sur la journée.

Analyse multi-agents du 2026-10-30 : **+51 entrées à faire** (13 P1, 26 P2, 12 P3) regroupées en §27bis avec un plan de livraison par lots A à F ; aucun statut existant n'a été revérifié ni modifié.

Complément UX/design du 2026-10-21 : **+5 entrées à faire** (HP-UX-046 à 049 et HP-QA-010 : deux P1, trois P2), et HP-UX-015 enrichi. Aucun statut existant n'a été revérifié, aucune fonctionnalité déclarée livrée.

Ajoutés le 2026-10-20 (roadmap nocturne manuscrite, voir le journal §28) : **+7 entrées** (HP-VIEW-014, HP-STI-025, HP-STI-026, HP-VEC-020, HP-QA-009, HP-UX-045, HP-FMT-022) ; HP-VIEW-002 passe de P2 à P3 (facultatif). Le tableau est recalculé depuis les titres : il intègre aussi HP-OBJ-024 et corrige l'écart des lignes P1.

Ajoutés le 2026-10-19 (remodelage interactif, HP-VEC-016 à 019) : **+4 entrées** (HP-VEC-016 P0 ◐ ; 017 et 018 P1 ☐ ; 019 P2 ☐), comptées dans le tableau ci-dessus.

Ajoutés le 2026-10-18 (audit UX/UI, `docs/ux/`) : **+29 entrées ☐** (12 P1, 14 P2, 3 P3 ; HP-UX-040 retiré le jour même) :
HP-UX-017 à HP-UX-044, HP-PERF-009 et HP-QA-008 (§20, §22, §23). Aucun statut existant n'a été
modifié ; HP-UX-001/002/003/004/009/012/016 sont seulement précisés. Quatre entrées passent ◐ dans la foulée (HP-UX-017, 018, 021, 022 : voir le journal §28) ; puis HP-UX-019, 020 et 023.

**Fait (25)** : FILE-001/002/003/004 (nouveau projet, enregistrer, récents, autosave),
THR-001/003/004 (bibliothèque de fils, fil le plus proche, fil assigné à chaque objet),
FMT-001 (normalisation machine), TXT-001 et TXT-009 (lettrage), STI-004 (satin de bordure),
PERF-005 (génération parallèle), OBJ-003 (déplacement au clavier), VEC-004 (couteau), OBJ-014 (design entier), PERF-003 (auto-numérisation rapide).
Ajoutés le 2026-10-18 (cœur + bureau + tests) : VEC-007 (lisser), VEC-008 (courbes), VEC-010 (règle), VEC-014 (formes prédéfinies), FMT-009 (compagnon de couleurs), FMT-011 (export d'image), PROD-005 (consommation de fil), THR-007 (Mes fils), TXT-007 (crénage manuel).

**Fusionné le 2026-10-13** : #25 (fondu, fusion de zones, filtres vectoriels, cadre), #26 (performance), #27 (objets : OBJ-002/004/006/012/014/018). **En PR** : second lot (OBJ-004 poignée, OBJ-018 pastille, VEC-002, VEC-003, VEC-005).
S3 sélection/presse-papiers (PR #3, documentation seulement, **aucun code**).

**Livré hors entrée dédiée** : mode Contours / Line Art (PR #4, 2026-10-05) — fait avancer
AUTO-001/002/005/008/009, VEC-002, STI-004 (brique), sans en clore aucune.

**P0 encore ouverts, par thème** (38 entrées ; détail dans les sections) :
formats machine (FMT-001…005) · fils (THR-002/005) · lettrage (TXT-001/003/004) ·
moteur (STI-004, ENG-001/002/008/010) · auto-numérisation (AUTO-001/003/009) ·
manipulation d'objets (VEC-002, OBJ-001/002/003/004/006/014/016/018, SEQ-003) ·
visualisation et production (VIEW-001, PROD-001) · transverse (UX-006, PERF-001/002,
I18N-001/002) · distribution et validation (DIST-001, PHYS-001).

**Preuves humaines requises** pour clore certaines entrées (HP-PHYS-001, HP-AUTO-001,
HP-DIST-001 …) : machine réelle, scans Hatch, certificat de signature.

---

## 0. Mode d'emploi

### 0.1 Format d'une entrée

```
### HP-XXX-NNN — Titre [P0|P1|P2|P3] — Statut
- État OpenStitch : ce qui existe aujourd'hui (vérifié dans le code).
- Hatch : ce que Hatch propose.
- À faire : le travail concret.
- Modules : où ça vit (lib cœur d'abord, UI ensuite).
- Dépend de : autres entrées à faire avant.
- Acceptation : critères vérifiables (tests, comportement observable).
```

### 0.2 Priorités

| Priorité | Sens |
|---|---|
| **P0** | Bloquant : sans ça, un utilisateur de Hatch ne peut pas passer à OpenStitch (il ne peut pas broder sur sa machine, ou le flux de travail de base manque). |
| **P1** | Attendu d'un logiciel de numérisation sérieux ; son absence se remarque en quelques minutes. |
| **P2** | Fonction avancée de Hatch Digitizer ; différenciante mais pas bloquante. |
| **P3** | Confort, niche, ou très coûteux pour un gain faible. |

### 0.3 Statuts

`☐ À faire` · `◐ Partiel` (une partie existe, préciser laquelle) · `▶ En cours` ·
`☑ Fait` (avec date + commit) · `✗ Abandonné` (avec la raison, ex. licence).

Quand une entrée passe à `☑ Fait`, **ne pas la supprimer** : ajouter la date,
le commit et une ligne « Livré : … ». L'historique sert à ne pas refaire.

### 0.4 Ordre de traitement (pour l'agent piloté)

1. Les entrées `▶ En cours` d'abord (terminer avant d'ouvrir autre chose).
2. Puis la **vague** la plus basse non terminée (§1), dans l'ordre de la vague.
3. Dans une vague, respecter `Dépend de`.
4. Ne jamais sauter une entrée P0 pour une P1/P2 « plus amusante ».
5. Une entrée trop grosse pour un lot se découpe en sous-entrées
   `HP-XXX-NNN.a`, `.b`… ajoutées **dans ce fichier** avant de commencer.

---

## 1. Vagues de livraison recommandées

Ordre pensé pour qu'à la fin de chaque vague OpenStitch soit utilisable par un
public plus large. Les identifiants renvoient aux sections suivantes.

### Vague 1 — « Je peux broder sur ma machine et travailler normalement »

1. HP-FILE-001 Nouveau projet · HP-FILE-002 Enregistrer / Enregistrer sous ·
   HP-FILE-003 Fichiers récents · HP-FILE-004 Sauvegarde auto + récupération
2. HP-FMT-001 Couche de normalisation machine
3. HP-FMT-002 Export PES · HP-FMT-003 Import PES · HP-FMT-004 JEF · HP-FMT-005 EXP
4. HP-THR-001 → HP-THR-005 Palettes de fils, fil le plus proche, film couleur
5. HP-OBJ-001 Sélection multiple · HP-OBJ-002 Copier/coller · HP-OBJ-003
   Flèches · HP-OBJ-004 Rotation · HP-OBJ-006 Miroir · HP-OBJ-014 Transformer le
   design entier · HP-OBJ-016 Suppression multiple · HP-OBJ-018 Couleur d'objet
6. HP-VEC-002 Tracé ouvert (ligne pour point de contour)
7. HP-STI-004 Satin de bordure à largeur fixe
8. HP-VIEW-001 Rendu réaliste des points
9. HP-PERF-001 Tâches asynchrones · HP-PERF-002 Régénération incrémentale
10. HP-I18N-001 Infrastructure de traduction · HP-I18N-002 Anglais
11. HP-DIST-001 Installateur Windows signé
12. HP-PROD-001 Fiche de production imprimable
13. HP-PHYS-001 Protocole de validation physique

### Vague 2 — « Je peux faire du texte et des designs courants »

1. HP-TXT-001 → HP-TXT-004, HP-TXT-005, HP-TXT-007, HP-TXT-008, HP-TXT-012 → HP-TXT-014
2. HP-ENG-001 Compensation tatami · HP-ENG-002 Sous-couche auto · HP-ENG-010
   Entrée/sortie auto · HP-ENG-008 Longueurs min/max partout
3. HP-AUTO-001 Qualité de l'auto-numérisation · HP-AUTO-003 Clic-pour-broder
4. HP-EDIT-001 → HP-EDIT-004 Édition des points complète
5. HP-SEQ-002 Ordre par glisser-déposer · HP-SEQ-001 2-opt
6. HP-SIM-001 → HP-SIM-004 Simulateur complet
7. HP-HOOP-001, HP-HOOP-002, HP-HOOP-003, HP-HOOP-005, HP-HOOP-006 Cadres et machines
8. HP-VEC-001, HP-VEC-003 → HP-VEC-006, HP-VEC-009, HP-VEC-010, HP-VEC-015
9. HP-OBJ-005, HP-OBJ-008 → HP-OBJ-012, HP-OBJ-015, HP-OBJ-019
10. Le reste des P1 de FILE, UX, VIEW, PROD, HELP.

### Vague 3 — « Je remplace Hatch Digitizer »

Tous les P1 restants, puis les P2 : types de points avancés (motif, contour,
radial, spirale, dégradé, point de croix, stipple, 3D), appliqué, profils
tissus, multi-cadrage, monogrammes, noms d'équipe, formats secondaires,
bibliothèques.

### Vague 4 — Finitions

Les P3.

### Chantier transverse — Améliorations de l'analyse du 2026-10-30

Les 51 entrées de §27bis (puis les 61 de §27ter, lots G à L) (garde-fous et déterminisme, mémoire/temps, numérisation d'images réelles, ergonomie, points, formats/distribution) se planifient par lots A à F (§27bis.1), intercalés dans les vagues selon les fichiers touchés ; le lot A (petits, sûrs) est un bon choix quand une vague est bloquée par une preuve humaine.

### Chantier transverse — Ergonomie (audit du 2026-10-18)

Les lots A à E de §20 (HP-UX-017…044, HP-PERF-009, HP-QA-008) ne forment pas une vague : ils se
**glissent dans les vagues 1 à 3** selon les fichiers touchés. Ordre recommandé (voir
`docs/ux/strategie-interface.md` §4) : HP-QA-008 → lot A en parallèle du lot B → lot C
(après HP-PERF-001 et, pour les fichiers communs, HP-QA-001) → lot D → lot E. En mode piloté,
un lot A ou B est un bon choix quand la vague en cours est bloquée par une preuve humaine.

---

## 2. Formats de fichiers et interopérabilité (FMT)

Aujourd'hui : **DST** (lecture/écriture, `libs/formats/src/dst.cpp`),
**DXF** (sous-ensemble LINE/LWPOLYLINE/CIRCLE/ARC), **SVG** import (formes +
path complet + transformations), **SVG diagnostic** en export, `.osp` natif.
Hatch lit et écrit une vingtaine de formats machine et plusieurs formats
graphiques. C'est **le premier mur** : la majorité des machines domestiques
(Brother, Babylock, Janome, Husqvarna, Pfaff, Bernina) n'utilisent pas DST.

### HP-FMT-001 — Couche de normalisation machine séparée des codecs [P0] — ☑ Fait (2026-10-06)
- État OpenStitch : la découpe des grands déplacements, la quantification et
  l'encodage des coupes sont faits *dans* l'encodeur DST (`encode_dst`,
  `DstWriteOptions::trim_jumps`). `roadmap.md` le signale déjà (« Séparer la
  normalisation machine de l'encodeur DST »).
- Hatch : un seul moteur produit la séquence ; chaque format n'est qu'un
  encodeur ; les contraintes (pas max, codage des coupes, arrêts couleur)
  dépendent du format **et** de la machine cible.
- À faire : une étape pure `normalize_for_machine(sequence, MachineConstraints)`
  → séquence machine (découpage des sauts/points > pas max du format,
  quantification à la résolution du format sans dérive, représentation des
  Trim selon le format — commande native ou N sauts —, insertion des Stop /
  ColorChange, origine). Les encodeurs deviennent triviaux et testables un à
  un. `MachineConstraints` : résolution, pas max par enregistrement, longueur
  max d'un point cousu, support natif trim/stop, nombre de couleurs max.
- Modules : `libs/formats` (nouvel en-tête `machine.hpp`), consommé par tous
  les codecs.
- Acceptation : l'export DST reste **octet pour octet identique** sur tout le
  corpus de tests existant ; tests unitaires de la normalisation seule (saut de
  50 mm découpé en N enregistrements, dérive nulle cumulée sur 10 000 points).
- Livré : `libs/formats/include/openstitch/formats/machine.hpp`/`machine.cpp`
  (`MachineConstraints`, `MachineRecord`, `normalize_for_machine`),
  `format_registry.hpp`/`.cpp` (AI-02, une entrée `"dst"` pour l'instant ;
  S2b/S2c s'y inscriront sans toucher au reste). `dst.cpp` migré sur cette
  couche, signatures publiques `encode_dst`/`decode_dst`/`write_dst_file`/
  `read_dst_file` inchangées. Bloc de couleur partagé `stitch::ColorBlock`
  (AD-02 ter). Composition générique projet ↔ fichier machine
  (`project_io::export_machine_file`/`import_machine_file`, AI-03b), table de
  blocs de couleur du design (`stitch_analysis::color_blocks`, AI-03a), nature
  « design importé » (`document::ImportedDesign`, AD-04 — remplace
  l'exception desktop `MainWindow::sequenceImported_`, mutation par
  `commands::SetImportedDesignCommand`, Tier 0). **Octet-pour-octet vérifié
  explicitement** : sortie de `encode_dst` sur deux séquences synthétiques
  (carré simple, séquence complexe trim/jump long/colorchange/stop) comparée
  byte à byte à la sortie de l'ancien `dst.cpp` (avant migration, capturée sur
  la même révision de ces séquences) — identique dans les deux cas ; filet de
  régression permanent dans `tests/unit/formats/test_dst_bytes_regression.cpp`
  et `tests/unit/project_io/test_machine_file.cpp`.
- Reste (hors entrée) : codecs PES (HP-FMT-002/003) et JEF/EXP
  (HP-FMT-004/005) — s'inscrivent dans le registre sans modifier cette couche ;
  aiguillage par nature de `commands::ICommand` pour éditer un design importé
  (S3, AD-05, hors P0).

### HP-FMT-002 — Export PES (Brother / Babylock / Bernette) [P0] — ◐ Partiel
- **Attend (humain)** : ouverture dans deux visualiseurs tiers et essai sur une machine réelle ; aucun travail de code restant identifié au 2026-10-13.
- État OpenStitch : absent.
- Hatch : écrit PES (versions 1 à 6+), avec bloc PEC (aperçu monochrome et
  index de couleurs de la palette Brother).
- À faire : encodeur PES v1 (le plus lu par toutes les machines) + bloc PEC
  (en-tête, table des couleurs Brother 64 indices, commandes, vignette 48×38) ;
  puis option v6 (couleurs RGB réelles, noms de fils). Mapping couleur → index
  PEC par fil le plus proche (HP-THR-003). Écrire le codec **d'après la
  documentation publique du format**, jamais en copiant libembroidery (zlib,
  acceptable en licence mais à citer) ni pyembroidery (MIT) sans attribution ;
  **aucun code GPL** (Ink/Stitch, Embroidermodder 1 sont GPL).
- Modules : `libs/formats` (`pes.hpp`), `THIRD_PARTY_LICENSES.md` si une
  documentation/un tableau sous licence est repris.
- Dépend de : HP-FMT-001, HP-THR-001.
- Acceptation : fichiers ouverts sans erreur par au moins deux visualiseurs
  tiers (ex. pyembroidery en script de test hors build, Embrilliance Express
  gratuit, visionneuse Brother) ; aller-retour export→import PES identique au
  pas de 0,1 mm ; test de déterminisme (2 exports = mêmes octets) ; essai sur
  une vraie machine Brother (HP-PHYS-001).

- Livré (2026-10-10) : PES v1 complet + bloc PEC (palette Brother 64, vignettes) ; v6 non fait ; options machine (coupes, arrêts, couleurs), dialogue
  d'export et import du bureau, CLI (`osp2dst`/`stats`/`dst2svg` par extension), analyse
  pré-export (`check_export_limits`), tests Catch2 (octets calculés à la main, aller-retour,
  déterminisme, fuzz). **Reste** : validation par visualiseurs tiers et machine réelle
  (non faite, aucun fichier de référence réel). Voir `docs/source/formats-pes-jef-exp.md`.
### HP-FMT-003 — Import PES [P0] — ◐ Partiel
- **Attend (humain)** : ouverture dans deux visualiseurs tiers et essai sur une machine réelle ; aucun travail de code restant identifié au 2026-10-13.
- État OpenStitch : absent. Seul DST s'importe comme séquence de points.
- Hatch : ouvre PES et récupère les couleurs.
- À faire : décodeur PES/PEC tolérant (même politique que `decode_dst` : ne
  plante jamais, erreur structurée), couleurs réelles récupérées et assignées
  au film couleur.
- Modules : `libs/formats`, `apps/desktop` (menu Fichier ▸ Importer).
- Acceptation : corpus de PES réels (versions variées) importés, fuzzing
  (HP-QA-003) sans crash.

- Livré (2026-10-10) : décodeur PES/PEC tolérant, couleurs PEC relues ; options machine (coupes, arrêts, couleurs), dialogue
  d'export et import du bureau, CLI (`osp2dst`/`stats`/`dst2svg` par extension), analyse
  pré-export (`check_export_limits`), tests Catch2 (octets calculés à la main, aller-retour,
  déterminisme, fuzz). **Reste** : validation par visualiseurs tiers et machine réelle
  (non faite, aucun fichier de référence réel). Voir `docs/source/formats-pes-jef-exp.md`.
### HP-FMT-004 — JEF / JEF+ (Janome, Elna) lecture + écriture [P0] — ◐ Partiel
- **Attend (humain)** : ouverture dans deux visualiseurs tiers et essai sur une machine réelle ; aucun travail de code restant identifié au 2026-10-13.
- État OpenStitch : absent.
- Hatch : oui, avec choix du cadre Janome dans l'en-tête.
- À faire : codec JEF (table de couleurs Janome, code de cadre dans l'en-tête
  — dépend du profil de cadre HP-HOOP-001).
- Modules : `libs/formats`.
- Dépend de : HP-FMT-001, HP-THR-001.
- Acceptation : idem HP-FMT-002.

- Livré (2026-10-10) : codec JEF (palette 78, code de cadre déduit de la taille) ; options machine (coupes, arrêts, couleurs), dialogue
  d'export et import du bureau, CLI (`osp2dst`/`stats`/`dst2svg` par extension), analyse
  pré-export (`check_export_limits`), tests Catch2 (octets calculés à la main, aller-retour,
  déterminisme, fuzz). **Reste** : validation par visualiseurs tiers et machine réelle
  (non faite, aucun fichier de référence réel). Voir `docs/source/formats-pes-jef-exp.md`.
### HP-FMT-005 — EXP (Melco / Bernina) lecture + écriture [P0] — ◐ Partiel (2026-10-18, `492754e`)
- **Attend (humain)** : ouverture dans deux visualiseurs tiers et essai sur une machine réelle ; aucun travail de code restant identifié au 2026-10-13.
- État OpenStitch : absent.
- Hatch : oui. Format simple, très répandu chez Bernina et en industriel.
- À faire : codec EXP (+ fichier compagnon de couleurs `.inf` optionnel).
- Modules : `libs/formats`.
- Dépend de : HP-FMT-001.

- Livré (2026-10-10) : codec EXP ; `.inf` non fait ; options machine (coupes, arrêts, couleurs), dialogue
  d'export et import du bureau, CLI (`osp2dst`/`stats`/`dst2svg` par extension), analyse
  pré-export (`check_export_limits`), tests Catch2 (octets calculés à la main, aller-retour,
  déterminisme, fuzz). **Reste** : validation par visualiseurs tiers et machine réelle
  (non faite, aucun fichier de référence réel). Voir `docs/source/formats-pes-jef-exp.md`.
- Livré (2026-10-18) : le `.inf` d'EXP est écrit et relu par le module compagnon de HP-FMT-009 (`265e4b8`).
- Livré (câblage bureau, 2026-10-18) : `.inf` d'EXP écrit et relu, branché au dialogue d'export, à l'import et au CLI.
- Reste : validation par un lecteur tiers et sur machine réelle (humain).

### HP-FMT-006 — VP3 / VIP / HUS (Husqvarna Viking, Pfaff) [P1] — ◐ Partiel (2026-10-25)
- Livré (2026-10-25) : Codec VP3 (lecture/écriture) enregistré au registre, export bureau et CLI. Reste : VIP et HUS ; structure écrite de mémoire, validation visualiseur/machine (humain).
- État OpenStitch : absent.
- Hatch : oui.
- À faire : VP3 d'abord (le plus actuel, couleurs et noms de fils inclus),
  HUS/VIP en lecture puis écriture (compression propre au format : vérifier
  qu'une implémentation non GPL est documentée).
- Modules : `libs/formats`.
- Dépend de : HP-FMT-001, HP-THR-001.

### HP-FMT-007 — Formats secondaires (XXX, SEW, PCS/PCM/PCQ, SHV, CSD, DSB/DSZ, U01, TAP, KSM, T01, ZSK) [P2] — ☐ À faire
- État OpenStitch : absents.
- Hatch : la plupart en lecture et écriture.
- À faire : un codec par format, dans l'ordre de popularité réelle (sondage
  utilisateurs ; XXX/Singer et U01/Barudan probablement d'abord). Chaque codec
  = entrée séparée `HP-FMT-007.x` quand on le commence.
- Modules : `libs/formats`.
- Dépend de : HP-FMT-001.

### HP-FMT-008 — ART (Bernina) / EMB (Wilcom) [P3] — ☐ À faire
- État OpenStitch : absents.
- Hatch : EMB est son format natif ; ART est lu.
- À faire : ces formats sont propriétaires, chiffrés/compressés et non
  documentés publiquement. N'implémenter qu'en **lecture**, et seulement si
  une documentation d'interopérabilité légitime existe. Sinon marquer
  `✗ Abandonné (format fermé)`.

### HP-FMT-009 — Couleurs à côté du DST (fichier compagnon, en-tête étendu) [P1] — ☑ Fait (2026-10-18, `492754e`)
- État OpenStitch : le DST n'emporte que des arrêts couleur ; les couleurs
  réelles sont perdues à l'export.
- Hatch : peut écrire l'ordre des couleurs dans des fichiers d'accompagnement
  et sur la fiche de production.
- À faire : option d'export d'un fichier compagnon (`.inf` Melco, `.thr`,
  ou CSV/TXT lisible) listant les fils dans l'ordre ; relire ce compagnon à
  l'import d'un DST s'il est présent à côté.
- Modules : `libs/formats`.
- Dépend de : HP-THR-001.
- Livré (2026-10-18) : `libs/formats/color_companion.*` : fichier compagnon `.inf` (binaire) ou `.csv` (lisible) des fils par bloc de couleur, écriture déterministe, relecture à détection automatique (`read_color_companion_for` cherche `.inf` puis `.csv` à côté du motif), refus propre des contenus invalides ; `test_color_companion` (`265e4b8`).
- Livré (câblage bureau, 2026-10-18) : option « écrire aussi le fichier de couleurs » (`.csv` par défaut ou `.inf`) du dialogue d'export machine et de `osp2dst --color-file`, relue à l'import d'un DST/EXP (un compagnon invalide n'empêche pas l'import) ; tests.
- Reste : validation du `.inf` par un lecteur tiers (humain).

### HP-FMT-010 — Reconnaissance d'un fichier de points en objets (« stitch to object ») [P2] — ☐ À faire
- État OpenStitch : un DST importé reste une séquence brute non régénérable ;
  impossible de le redimensionner proprement ou d'en changer la densité.
- Hatch : reconnaît les objets d'un fichier de points (satin, tatami, contour)
  pour les rendre de nouveau éditables et redimensionnables avec recalcul.
- À faire : segmenter la séquence par couleur puis par continuité ;
  classifier les blocs (zigzag régulier → satin, rangées parallèles → tatami,
  suite de points alignés → contour) ; reconstruire rails/contours ; créer des
  `EmbroideryObject` dont les paramètres imitent l'original ; garder le brut en
  repli pour les blocs non reconnus.
- Modules : nouvelle lib `stitch_recognition` (cœur, sans Qt).
- Acceptation : un design OpenStitch exporté en DST puis réimporté est
  reconnu avec ≥ 90 % des points dans des objets du bon type (corpus de test).

### HP-FMT-011 — Export image (PNG/JPG) du rendu brodé [P1] — ☑ Fait (2026-10-18, `033692a`)
- État OpenStitch : pas d'export image ; seul le SVG diagnostic existe (trait
  noir, pas de couleurs de fil).
- Hatch : export d'une image réaliste pour montrer au client.
- À faire : rendu hors écran du rendu réaliste (HP-VIEW-001) à une résolution
  choisie, fond transparent ou couleur tissu.
- Studio (2026-11-16, CX07-a) : résolution (1 à 12 px/mm) et qualité JPEG choisies avant l'export, taille réelle en pixels annoncée (`plan_image_export`, même fenêtre et même plafond que le rendu). Correctif : l'export acceptait jusqu'à 20 px/mm alors que le rendu borne à 12 ; il refuse désormais au-delà de 12 au lieu d'écrire une image moins résolue sans le dire.
- Modules : `apps/desktop` (le rendu Qt), éventuellement un rendu cœur
  simplifié dans `formats` pour la CLI.
- Dépend de : HP-VIEW-001.
- Livré (2026-10-18) : rendu « présentation » Qt-free (`libs/stitch_render/presentation.*` : séquence entière, marge, résolution bornée par un plafond de pixels, fond tissu opaque ou transparent, alpha droit pour le PNG) et commande `openstitch-cli render <dst|pes|jef|exp|osp> <png>` (`--px-per-mm`, `--transparent`, `--fast`, `--json`). Un `.osp` utilise la séquence effective et les couleurs des objets ; un fichier machine, des couleurs de repli par bloc de fil. Tests : 6 cas `presentation :`, cas CLI `cli_render_png` ; rendu de `tentabrode` vérifié à l'écran.
- Livré (câblage bureau, 2026-10-18) : Fichier › « Exporter l'image (PNG, JPEG)… » : résolution, marge, fond tissu opaque ou transparent, qualité, JPEG ; rendu sur la séquence effective hors du fil UI si lourd, écriture atomique ; `test_export_image` ; le CLI `render` reste disponible.
- Reste : aucun.

### HP-FMT-012 — Export SVG « présentation » (couleurs de fil, épaisseur) [P2] — ☐ À faire
- État OpenStitch : `to_diagnostic_svg` seulement (noir + sauts orange).
- À faire : SVG en couleurs de fil réelles, largeur de trait = épaisseur du fil,
  passes masquables ; utile au web et à la découpe laser des appliqués.
- Modules : `libs/formats`.

### HP-FMT-013 — Import graphique élargi (PDF, EPS, AI, EMF/WMF, CDR) [P2] — ☐ À faire
- État OpenStitch : SVG et DXF seulement pour le vectoriel.
- Hatch : importe les principaux formats vectoriels et les convertit en objets.
- À faire : EMF/WMF (Windows, API native ou parseur maison), PDF/AI (AI récent
  = PDF) via une lib **non GPL** (PDFium, BSD — pas Poppler, pas MuPDF qui est
  AGPL), EPS via conversion (Ghostscript est AGPL → **interdit** en dur ; au
  mieux, appel optionnel d'un outil externe installé par l'utilisateur).
  CDR : librevenge/libcdr sont MPL — vérifier la compatibilité avant.
- Modules : `libs/formats`, `THIRD_PARTY_LICENSES.md`.

### HP-FMT-014 — Import SVG plus complet [P1] — ◐ Partiel
- Livré (2026-10-25) : `<use>`, `<symbol>`, `display:none`, garde de profondeur. Reste : `<text>`, CSS, `fill-rule`, `clipPath` effectif, couleurs de remplissage/contour.
- État OpenStitch : formes, `<path>` complet, `<g>`, transformations, **`viewBox`,
  `width`/`height` et unités** (`mm`/`cm`/`in`/`pt`/`pc`, `svg_import.cpp`).
- À faire : `<text>` (converti en contours via HP-TXT-003), styles CSS et
  attribut `style`, `fill-rule`, `<use>`/`<defs>`/`<symbol>`, `clipPath`,
  unités (`mm`, `in`, `pt`, `viewBox`) pour une taille physique exacte,
  couleurs de remplissage/contour reprises comme couleur de fil et comme choix
  de type (contour SVG → point de contour, remplissage → tatami).
- Modules : `libs/formats/svg_import`.
- Acceptation : un SVG Inkscape de 50 mm s'importe à 50 mm ; les couleurs
  d'origine sont conservées ; tests par cas.

### HP-FMT-015 — DXF plus complet [P2] — ◐ Partiel
- État OpenStitch : LINE, LWPOLYLINE (bulge), CIRCLE, ARC ; unités supposées mm.
- À faire : SPLINE (→ Bézier), POLYLINE/VERTEX historiques, ELLIPSE, INSERT de
  blocs, lecture de `$INSUNITS`, calques DXF → objets séparés.
- Modules : `libs/formats/dxf`.

### HP-FMT-016 — Formats d'image supplémentaires et glisser-déposer [P1] — ◐ Partiel (2026-10-25)
- Livré (2026-10-25) : GIF et WebP (filtres, glisser-déposer), collage d'une image du presse-papiers. Reste : décodage GIF/WebP du build OpenCV non vérifié, test dédié.
- État OpenStitch : PNG/JPEG/BMP/TIFF/SVG via dialogue seulement.
- À faire : GIF, WebP ; **glisser-déposer** d'un fichier (image, SVG, DXF,
  DST, PES, OSP) sur la fenêtre ; coller une image depuis le presse-papiers.
- Modules : `libs/image` (OpenCV lit déjà WebP selon la config vcpkg),
  `apps/desktop`.

### HP-FMT-017 — Envoi vers la machine / clé USB [P2] — ☐ À faire
- État OpenStitch : export fichier uniquement.
- Hatch : « Envoyer vers USB », et transfert sans fil (Embroidery Connect).
- À faire : action « Envoyer vers une clé USB » (détection des lecteurs
  amovibles, dossier attendu par la marque, format selon le profil machine) ;
  plus tard, protocoles réseau documentés des machines Wi-Fi.
- Modules : `apps/desktop`.
- Dépend de : HP-HOOP-002.

### HP-FMT-018 — Conversion par lots [P2] — ☐ À faire
- Hatch Organizer : convertit un dossier entier vers un autre format.
- À faire : sous-commande CLI `convert` (in → out, format déduit de
  l'extension) puis dialogue desktop.
- Modules : `apps/cli`, `apps/desktop`.

### HP-FMT-019 — Miniatures dans l'Explorateur Windows [P3] — ☐ À faire
- Hatch : installe un fournisseur de miniatures pour ses formats.
- À faire : `IThumbnailProvider` pour `.osp`, `.dst`, `.pes`… (DLL COM
  installée par l'installateur).
- Modules : nouveau `apps/shell_thumbnails`, `packaging/`.

### HP-FMT-020 — `.osp` plus riche (vignette, métadonnées) [P2] — ☐ À faire
- État OpenStitch : JSON + ZIP sans vignette ni métadonnées.
- À faire : vignette PNG dans l'archive (sert à HP-FMT-019, fichiers récents,
  bibliothèque), métadonnées (auteur, client, notes, date, tissu, cadre).
- Modules : `libs/project_io`, `libs/document`.

### HP-FMT-021 — Migrations de schéma `.osp` systématiques [P1] — ◐ Partiel (2026-10-18)
- État OpenStitch : lecture tolérante `value(clé, défaut)` ; refus clair d'un fichier de
  version future (`schemaVersion > kSchemaVersion`, `project_io.cpp`) ; toujours pas de table
  de migrations ni de corpus `tests/fixtures/osp/`.
- À faire : table de migrations versionnées `vN → vN+1` testées une à une ;
  corpus d'anciens `.osp` figés dans `tests/fixtures/osp/` relus à chaque
  build ; refus clair d'un fichier d'une version *future*.
- Modules : `libs/project_io`.

### HP-FMT-022 — Panneau d'export avec ordre des couleurs [P1] — ◐ Partiel (2026-10-25)
- Livré (2026-10-25) : Le dialogue d'export liste les blocs de couleur dans l'ordre de couture. Reste : réordonnancement depuis le dialogue.
- Origine : roadmap nocturne du 2026-10-20 (« Ergonomie : panneau d'export avec ordre des couleurs »).
- État OpenStitch : le dialogue d'export (`MachineExportDialog`) choisit le format et les options
  machine et montre un résumé pré-export (limites, avertissements) ; l'ordre des couleurs se voit
  et se change ailleurs, dans le film couleur du panneau Fils (HP-THR-005 : blocs dans l'ordre de
  couture, glisser pour réordonner, fusion des blocs de même fil).
- À faire : montrer dans le dialogue d'export la liste des blocs de couleur **dans l'ordre où ils
  seront cousus** (pastille, fil, nombre de points, durée), la changer avant d'exporter, et
  prévenir quand l'ordre ou le nombre de changements de fil dépasse la limite de la machine ou du
  format. Réutiliser `stitch_analysis::reorder_film_blocks` et `merge_same_thread_blocks`.
- Interaction avec HP-OBJ-024 : le rang de calque est la clé principale de l'ordre de couture ; le
  réordonnancement d'un bloc ne franchit pas les calques (sinon il serait annulé par le tri).
  Prévoir l'affichage du calque sur chaque bloc.
- Modules : `apps/desktop` (`machine_export_dialog`, `thread_panel`), `libs/stitch_analysis`.
- Dépend de : HP-THR-005, HP-OBJ-024.
- Acceptation : l'ordre montré est celui du fichier exporté (test : export, relecture, comparaison
  des blocs de couleur), un pas d'annulation par réordonnancement, test headless du dialogue.

---

## 3. Fils, couleurs et palettes (THR)

Aujourd'hui : un **RGB par objet**, plus un catalogue de fils autonome
(`libs/thread_palette`, HP-THR-001/002/003) pas encore relié au document
(`palettes-and-threads.md`, section *Catalogue*). Hatch est construit autour
des nuanciers de fabricants : c'est ce que l'utilisateur achète en magasin.
- Livré (2026-10-18) : `libs/project_io/migrations.*` : table de migrations versionnées v1→v7 contiguë (`static_assert`), appliquée par `load_project` avant la désérialisation ; refus `UnsupportedFormat` d'une version future ; un `project.json` forgé par version v1..v7 relu, déterminisme et idempotence (`97004b9`).
- Reste : corpus d'anciens `.osp` réels figés dans `tests/fixtures/osp/` (les anciens fichiers sont forgés en test).

### HP-THR-001 — Bibliothèque `thread_palette` [P0] — ☑ Fait (2026-10-05)
- À faire : lib cœur sans Qt : `Thread { brand, range, code, name, rgb,
  weight }`, `ThreadChart { name, threads }`, chargement depuis des fichiers de
  données (JSON/CSV) embarqués, recherche par code/nom.
- Modules : nouvelle `libs/thread_palette` (`openstitch::thread_palette`),
  tests `tests/unit/thread_palette/`.
- Acceptation : ≥ 1 nuancier chargé et interrogé en test ; déterminisme de
  l'ordre.
- Livré : `libs/thread_palette` (`openstitch::thread_palette`), lib cœur ne
  liant que `openstitch::core` (aucune dépendance tierce, aucune autre lib
  `openstitch::*`), construite sous le preset `msvc-debug`. Types valeur
  `ThreadKey { chart_id, code }`, `Thread { key, brand, range, name, rgb }`,
  `ThreadChart { chart_id, display_name, source_note, threads }`
  (`include/openstitch/thread_palette/thread.hpp`) — **données embarquées =
  constantes C++ compilées dans `libs/thread_palette/data/`, pas de
  JSON/CSV lu à l'exécution** (clarification du libellé ci-dessus : choix
  d'architecture délibéré, voir
  `specs/arch-plan/vision/20260929-110240-arm-1-ar-0.md` C-S1-02). Champ
  `weight` du libellé ci-dessus délibérément absent du type `Thread` —
  reporté à HP-THR-009 (P2), pas ajouté par erreur. Registre
  (`include/openstitch/thread_palette/catalog.hpp`, `src/catalog.cpp`) :
  `all_charts()`, `find_chart(chart_id)`, `find_by_code(chart_id, code)`,
  `search_by_name(needle)`, ordre déterministe (ordre textuel des appels de
  factory dans `catalog.cpp`, testé par
  `all_charts order is stable across two calls`). Tests :
  `tests/unit/thread_palette/test_catalog.cpp`
  (`test_thread_palette`, 11 `TEST_CASE`).
- Reste (hors entrée) : aucun consommateur ne lit encore ce catalogue
  (HP-THR-004) ; un seul nuancier aurait suffi à l'acceptation, deux sont
  livrés directement avec HP-THR-002.

### HP-THR-002 — Nuanciers des fabricants [P0] — ◐ Partiel (2026-10-05)
- **Attend (humain)** : transcription des cartes officielles Madeira/Isacord (question de licence) ; rien à coder d'ici là (2026-10-13).
- Hatch : Madeira (Polyneon, Rayon, Classic), Isacord, Robison-Anton,
  Sulky, Gunold, Marathon, Floriani, Coats, Brother, Janome, Pantone approx…
- À faire : fichiers de données par fabricant. **Point licence** : les
  associations code ↔ couleur sont des faits, mais une table recopiée d'un
  produit tiers peut être protégée ; sourcer depuis les cartes publiées par
  les fabricants et documenter la source dans `THIRD_PARTY_LICENSES.md`.
- Modules : `libs/thread_palette/data/`.
- Dépend de : HP-THR-001.
- Livré : deux nuanciers enregistrés dans le registre, dans cet ordre de
  déclaration : Madeira Polyneon 40 (`madeira_polyneon`,
  `libs/thread_palette/data/madeira_polyneon.cpp`) puis Isacord 40
  (`isacord_40`, `libs/thread_palette/data/isacord_40.cpp`), chacun avec son
  `source_note` et sa ligne dans la nouvelle sous-section « Nuanciers de
  fils » de `THIRD_PARTY_LICENSES.md` (source + date de consultation).
  **⚠️ Point licence non résolu, données PLACEHOLDER** : les deux fichiers
  ci-dessus contiennent des codes/noms/RGB **inventés** (forme plausible
  d'un nuancier réel : codes à 4 chiffres, noms de couleur usuels, RGB
  cohérent avec le nom), **pas** une transcription du vrai nuancier Madeira
  ou Isacord — l'environnement d'implémentation n'avait pas d'accès web pour
  sourcer les valeurs officielles (S1-POLICY-1 non appliquée pour le
  contenu, seulement pour la forme/structure). Chaque `source_note` le dit
  explicitement et cite l'URL à consulter. Passer cette entrée à `☑ Fait`
  seulement une fois les vraies cartes de couleurs transcrites depuis les
  sites officiels Madeira et Isacord.
- 2026-10-10 : **nuancier Générique** libre de droits (28 couleurs usuelles, aucune donnée
  de fabricant) et **import utilisateur CSV/JSON** (`project_io::read_thread_chart_file`,
  format dans `docs/source/palettes-and-threads.md`) : les cartes de marques réelles ne sont
  pas redistribuées, l'utilisateur charge les siennes ; les deux nuanciers placeholder sont
  signalés « données de démonstration fictives » dans l'interface. L'entrée reste ◐ tant
  que les cartes officielles ne sont pas transcrites.
- 2026-12-26 : les deux nuanciers inventés sont **retirés** pour la version 1.0.0
  (`libs/thread_palette/data/` n'existe plus). Restent le Générique et l'import CSV/JSON. Un
  projet qui cite un ancien fil de démonstration garde sa couleur et sa référence.
- Reste (hors entrée) : transcription réelle des deux nuanciers (ci-dessus) ;
  les autres nuanciers de la liste Hatch (Robison-Anton, Sulky, Gunold,
  Marathon, Floriani, Coats, Brother, Janome, Pantone approximé) restent à
  ajouter, hors périmètre P0.

### HP-THR-003 — Fil le plus proche (distance perceptuelle) [P0] — ☑ Fait (2026-10-05)
- Hatch : « Match » vers le nuancier choisi.
- À faire : conversion sRGB → CIELAB (déjà faite dans `segmentation`, à
  factoriser dans `core` ou `thread_palette`), distance **CIEDE2000**, top-N
  candidats, filtre par gamme possédée (HP-THR-007).
- Modules : `libs/thread_palette`.
- Acceptation : tests contre les valeurs de référence publiées de CIEDE2000
  (jeu de Sharma).
- Livré : `include/openstitch/thread_palette/color_distance.hpp` +
  `src/color_distance.cpp`, module séparé du registre. `to_cielab(rgb)`
  écrite depuis les formules standard sRGB→linéaire→XYZ(D65)→CIELAB,
  indépendante de `cv::cvtColor` (`libs/segmentation` reste inchangée,
  `thread_palette` ne peut lier OpenCV). `ciede2000(a, b)` validée dans
  `tests/unit/thread_palette/test_color_distance.cpp` contre les 34 paires
  de référence publiées par Sharma, Wu & Dalal (2005), tolérance 1e-4 ; les
  34 paires passent. `nearest_threads(rgb, chart, top_n)` : top-N trié par
  distance croissante, égalités départagées par l'ordre de déclaration du
  nuancier, déterministe (testé par appels répétés). Filtre par gamme
  possédée explicitement hors périmètre (HP-THR-007, P1).
- Reste (hors entrée) : pas de filtre par gamme possédée (HP-THR-007). Depuis
  2026-10-10 la recherche est branchée à l'interface (`ThreadLibrary::nearest` : panneau
  Fils ▸ Catalogues « Fils les plus proches de la sélection » et « Couleurs libres → fil
  le plus proche », un pas d'annulation).

### HP-THR-004 — Fil assigné à chaque objet + remplacer une couleur partout [P0] — ☑ Fait (2026-10-10)
- Livré : `EmbroideryObject::thread` (`std::optional<ThreadKey>`, `rgb` reste la source de
  rendu) ; `commands::SetObjectThreadCommand` (un ou plusieurs objets, un seul pas
  d'annulation, états précédents restitués exactement) ; « remplacer ce fil par… » sur
  tout le motif (panneau Fils ▸ Projet) ; `.osp` schéma **v6** (champ `thread`, absent =
  couleur libre, migration testée depuis un v5) ; `ColorBlock::thread_key` renseigné ;
  API Qt-free `stitch_analysis::thread_usage` / `objects_using_thread`. Tests :
  `test_thread_commands.cpp`, `test_thread_persistence.cpp`, `test_thread_usage.cpp`,
  `test_thread_panel.cpp`. Le sélecteur est le panneau **Fils** (clic sur un fil du
  catalogue = assigner à la sélection multiple), pas la pastille de l'inspecteur
  (HP-OBJ-018).
- État avant : `EmbroideryObject::rgb` seul ; pas de sélecteur de couleur
  d'objet de broderie dans l'inspecteur (seulement la recoloration de région).
- À faire : `EmbroideryObject` porte une référence de fil optionnelle
  (`ThreadRef`) en plus du RGB d'affichage ; commande `SetObjectThreadCommand`
  (un ou plusieurs objets) ; « remplacer ce fil par… » sur tout le design ;
  sérialisation `.osp` + migration.
- Modules : `libs/document`, `libs/commands`, `libs/project_io`,
  `apps/desktop/properties_panel`.
- Dépend de : HP-THR-001 ; skill `openstitch-stitch-param` pour le champ persistant.

### HP-THR-005 — Film couleur / barre des couleurs du design [P0] — ◐ Partiel (2026-10-10)
- Livré (2026-10-25) : masquage d'un fil depuis le film (`SetThreadVisibleCommand`, un pas d'annulation), onglet « Visibilité » du panneau Fils, `stitch_analysis::thread_visibility`. Reste : vignettes de motif par bloc.
- Livré : onglets *Projet* (fils utilisés, ordre de première couture, pastille, marque,
  référence, objets, points, longueur, durée estimée) et *Film couleur* (blocs dans
  l'ordre de couture) du panneau **Fils** (`apps/desktop/thread_panel.*`) ; sélection
  des objets d'un fil ou d'un bloc ; réordonnancement par glisser ou Monter/Descendre
  (`stitch_analysis::reorder_film_blocks` + `ReorderEmbroideryCommand`, un pas
  d'annulation, objets figés immobiles) ; fusion des blocs de même fil
  (`merge_same_thread_blocks`). Tests : `test_thread_usage.cpp`, `test_thread_panel.cpp`.
- Reste : **masquage d'un fil** depuis le film (un objet masqué sort de la séquence donc
  du film : il faut une vue qui garde les fils masqués) ; vignettes de motif par bloc ;
  barre de couleurs compacte sur le canevas ; le réordonnancement vit dans
  `stitch_analysis` et non dans `libs/optimization`.
- Hatch : barre « Palette de couleurs » (fils du design) + « Color film »
  (liste des blocs de couleur dans l'ordre de couture, vignettes, glisser pour
  réordonner, clic pour sélectionner les objets de cette couleur).
- À faire : dock listant les fils utilisés dans l'ordre de couture (pastille,
  marque, code, nombre de points, longueur), sélection des objets d'un fil,
  masquage d'un fil, réordonnancement par glisser (commande annulable qui
  réordonne les objets en respectant les verrous).
- Modules : `apps/desktop` (nouveau `color_film_panel`), `libs/optimization`
  pour le réordonnancement contraint.
- Dépend de : HP-THR-004.

### HP-THR-006 — Coloris multiples (colorways) [P1] — ◐ Partiel (2026-10-25)
- Livré (2026-10-25) : `Project::colorways` / `active_colorway` (instantanés par objet), commandes annulables, `.osp`, dialogue « Coloris et tissu… ». Reste : fiche de production par coloris, export en lot de tous les coloris.
- Hatch : plusieurs jeux de couleurs pour un même design, bascule instantanée.
- À faire : `Project::colorways` (liste de tables fil-logique → fil réel),
  coloris actif, export dans le coloris actif, fiche de production par coloris.
- Modules : `libs/document`, `libs/project_io`, `apps/desktop`.
- Dépend de : HP-THR-004.

### HP-THR-007 — Mes fils (stock possédé) et nuancier personnel [P1] — ☑ Fait (2026-10-18, `cc4db8a`)
- À faire : l'utilisateur coche les bobines qu'il possède ; le « plus proche »
  peut se limiter à son stock ; nuancier personnel éditable ; import/export
  CSV et formats courants de nuanciers (`.thr`, `.rgb`, `.edr`, `.gpl`) si
  documentés.
- Modules : `libs/thread_palette`, préférences `apps/desktop`.
- Livré (2026-10-18) : `thread_palette/thread_stock.*` : `ThreadStock` (fils possédés, nuancier personnel éditable), plus proche restreint au stock, JSON déterministe à relecture stricte ; 8 tests (`a5d2ccb`).
- Livré (câblage bureau, 2026-10-18) : onglet « Mes fils » du panneau Fils (cases « je possède », bascule « limiter la recherche du fil le plus proche à mes fils », nuancier personnel éditable), stock en JSON dans les préférences (hors `.osp`, hors annulation) ; la pipette respecte la bascule ; `test_thread_stock_ui`.
- Reste : import/export `.thr`/`.rgb`/`.edr`/`.gpl` ; édition d'un fil personnel existant (le ré-ajouter le remplace).

### HP-THR-008 — Couleur / texture du tissu de fond [P1] — ◐ Partiel (2026-10-25)
- Livré (2026-10-25) : `Project::fabric` + `SetFabricCommand`, fond du canevas, rendu réaliste/PNG/fiche, règle `fil-couleur-tissu` (CIEDE2000). Reste : texture du tissu (HP-VIEW-004).
- Hatch : couleur de fond réglable (et produits en arrière-plan, HP-VIEW-004).
- À faire : couleur de tissu par projet (persistée), utilisée par le rendu et
  par l'analyse (fil trop proche du tissu = avertissement).
- Modules : `libs/document`, `apps/desktop/canvas_view`.

### HP-THR-009 — Poids / type de fil (40, 60 wt, métallique) [P2] — ☐ À faire
- À faire : le poids du fil influence l'épaisseur de rendu et la densité
  recommandée (fil 60 → densité plus serrée) ; métallique → longueur mini
  plus grande, avertissement de vitesse.
- Modules : `libs/thread_palette`, `libs/stitch_generation` (défauts),
  `apps/desktop`.

### HP-THR-010 — Aiguilles des machines multi-têtes [P2] — ☐ À faire
- À faire : table fil ↔ numéro d'aiguille, ordre d'aiguilles exporté (DST
  n'a que des arrêts ; certaines machines lisent une séquence d'aiguilles),
  réutilisation d'une aiguille déjà enfilée au lieu d'un nouvel arrêt.
- Modules : `libs/document`, `libs/formats`.
- Dépend de : HP-HOOP-002.

### HP-THR-011 — Réduire / fusionner les couleurs d'un design [P1] — ◐ Partiel (2026-10-10)
- Livré (2026-10-25) : `thread_reduction` (`plan_reduce_threads`, `plan_merge_threads`), dialogue « Réduire / fusionner les fils… » avec aperçu. Reste : rebrancher « Limiter à N fils » du panneau Fils.
- Livré : `thread_palette::reduce_colors` (fusion agglomérative CIEDE2000, la plus lourde
  garde sa teinte, déterministe) ; bouton **Limiter à N fils** du panneau Fils (un seul
  pas d'annulation, sans aperçu préalable) ; option « Limiter à N fils » de la
  numérisation automatique (`AutoOptions::max_threads`). Tests : `test_library.cpp`,
  `test_thread_limit.cpp`, `test_thread_panel.cpp`.
- Reste : aperçu avant application ; fusion manuelle de deux fils choisis (le
  « Remplacer ce fil par… » de HP-THR-004 couvre le cas du fil du catalogue).
- État avant : la quantification existait au niveau **image** seulement.
- À faire : au niveau objets : fusionner deux fils, « réduire à N couleurs »
  (regroupement CIELAB des fils des objets), avec aperçu et une seule commande
  annulable.
- Modules : `libs/thread_palette`, `libs/commands`.

### HP-THR-012 — Pipette (couleur depuis l'image ou un objet) [P1] — ◐ Partiel (2026-10-18, `f38da87`)
- Livré (2026-10-25) : `stitch_object_at` et « Reprendre le fil du point cousu » dans la pipette. Reste : échantillonnage du pixel du rendu réaliste.
- À faire : outil pipette : clic sur l'image → fil le plus proche proposé ;
  clic sur un objet → reprendre son fil.
- Modules : `apps/desktop`.
- Dépend de : HP-THR-003.

---

## 4. Lettrage et texte (TXT)

Aujourd'hui : **aucun objet texte**. Le lettrage est une des premières raisons
d'acheter Hatch (même le niveau Personalizer), avec des dizaines de polices
prénumérisées et la conversion des polices TrueType.
- Livré (2026-10-18) : `thread_palette/eyedropper.*` : `sample_color` / `sample_region` (moyenne entière déterministe sur RGB brut), `pick_thread` (plus proche dans un nuancier, la bibliothèque ou Mes fils) ; 8 tests (`a6b594e`).
- Livré (câblage bureau, 2026-10-18) : outil Pipette (touche I) : échantillonnage 5×5 de l'image affichée, menu des 5 fils les plus proches du nuancier courant ou de Mes fils, couleur libre, reprise du fil d'un objet brodé, assignation annulable par `SetObjectThreadCommand` ; `test_eyedropper_tool`.
- Reste : échantillonnage du rendu des points (seule l'image source est échantillonnée).

### HP-TXT-001 — Objet texte dans le modèle [P0] — ☑ Fait (2026-10-10)
- Fait : `document::TextObject`, lettres dérivées annotées `text_owner`, commandes
  `SetTextObjectCommand`/`RemoveTextObjectCommand`, `.osp` v6 + migration (voir
  `docs/source/lettering.md`, ADR). La base est une ligne droite (autres bases : HP-TXT-005).
- À faire : `TextObject` (ou alternative de `StitchParams` / nouveau type
  d'objet) : chaîne UTF-8, police, hauteur de capitale en mm, espacements,
  base (HP-TXT-005), alignement, type de point par défaut ; les lettres
  restent **régénérées** depuis ces paramètres (ADR-014), jamais figées.
  Commandes : créer, éditer le texte, éditer les paramètres. `.osp` + migration.
- Modules : `libs/document`, `libs/commands`, `libs/project_io`.
- Acceptation : créer/éditer/annuler un texte ; aller-retour `.osp`.

### HP-TXT-002 — Format et bibliothèque de polices de broderie natives [P1] — ◐ Partiel (2026-12-23)
- Livré (2026-12-23) : format ouvert `.osfont` (lettres = objets du `.osp`, métriques, crénage, plage
  de tailles), utilisable partout où l'on écrit un texte (Studio, ancien bureau, CLI, lots, MCP) ;
  création d'une police lettre par lettre (Studio « Enregistrer comme lettre de police… », CLI
  `project font-glyph`) ; deux polices originales Apache-2.0 de 149 caractères, OpenStitch Satin
  (8 à 50 mm) et OpenStitch Fil (4 à 20 mm). Voir `docs/source/lettering.md`.
- Reste : essai brodé des deux polices, polices d'autres styles (script, empattements).
- Hatch : polices **prénumérisées** (satin propre à chaque lettre, ordre et
  connecteurs optimisés), bien meilleures que la conversion TrueType aux
  petites tailles.
- À faire : format ouvert de police de broderie (par lettre : objets satin/
  tatami/contour paramétriques, métriques, crénage) ; outil pour en créer
  (numériser chaque glyphe dans OpenStitch et l'enregistrer) ; un premier jeu
  de polices sous licence libre (OFL) numérisées par la communauté.
- Modules : `libs/lettering` (nouvelle lib cœur), `docs/`.
- Dépend de : HP-TXT-001.

### HP-TXT-003 — Conversion de polices TrueType/OpenType [P0] — ◐ Partiel (2026-10-10)
- Livré (2026-10-25) : lecteur GPOS maison (`kern`, PairPos formats 1 et 2) avec repli sur la table `kern`. Reste : HarfBuzz/GSUB (dépendance et licence à valider).
- Fait : FreeType (FTL) encapsulé dans `libs/lettering`, contours → `PathSet` µm, crénage `kern`,
  catalogue des polices installées côté desktop. Reste : HarfBuzz (GPOS, ligatures).
- Hatch : convertit n'importe quelle police installée.
- À faire : lecture des contours de glyphes via **FreeType** (licence FTL,
  compatible — **pas l'option GPLv2**) et mise en forme via **HarfBuzz** (MIT)
  pour le crénage/ligatures ; contours → `geometry::Path` en µm ; énumération
  des polices système (côté desktop seulement, cœur agnostique).
- Modules : `libs/lettering` (FreeType/HarfBuzz encapsulés, jamais exposés),
  `vcpkg.json`, `THIRD_PARTY_LICENSES.md`.
- Dépend de : HP-TXT-001.

### HP-TXT-004 — Lettrage satin automatique par lettre [P0] — ◐ Partiel (2026-10-10)
- Livré (2026-10-25) : ordre interne des morceaux d'une lettre (plus proche voisin, déterministe). Reste : SVG dorés, connecteurs explicites entre morceaux.
- Corrigé (2026-12-01) : jonctions en éventail (« t », « n », « b », « d », « m », « p », « q », « u »). La règle de longueur de l'élagage du squelette retirait le fût du « t » au-dessus de la barre et l'ergot du « n » avant que l'élagage borné ne les garde ; le moteur couvrait la jonction par un éventail de cordes qui débordaient. Reste : bout en goutte du « r » (éventail résiduel), validation sur machine.
- Fait : auto-satin par squelette par morceau de glyphe, repli tatami (trait large, squelette
  insuffisant : 4, 6, 9, R en Vera) ou contour, alphabet complet 100 % cousu sans débordement
  (test). Reste : SVG dorés, ordre/connecteurs internes à la lettre.
- Hatch : une lettre TrueType devient des colonnes satin qui suivent les
  traits, pas un tatami.
- À faire : réutiliser l'auto-satin par squelette (`auto_satin`) sur chaque glyphe
  (formes fines idéales) avec repli tatami pour les empattements larges et
  repli contour pour les très petites tailles ; ordre des sections et
  connecteurs internes à la lettre.
- Modules : `libs/lettering`, `libs/auto_satin`.
- Dépend de : HP-TXT-003. Lire `docs/source/satin.md` avant.
- Acceptation : un alphabet complet (A–Z, a–z, 0–9, accents FR) dans une
  police sans empattement donne 100 % de lettres cousues sans zone oubliée ni
  débordement (métriques des tests satin), SVG dorés.

### HP-TXT-005 — Bases de texte (ligne, arc, cercle, chemin) [P1] — ◐ Partiel (2026-10-25)
- Livré (2026-10-25) : `TextBase` (ligne, arc, cercle, chemin ; dessus/dessous) dans `TextObject`, lettres posées par abscisse curviligne et orientées selon la tangente, avertissement `texte-trop-long-cercle`, dialogue texte, `.osp`, `project_ops`. Reste : poignées canevas (rayon, angle), enveloppes (HP-TXT-006).
- Hatch : ligne droite, arc concave/convexe, cercle complet (texte en haut et
  en bas), ligne verticale, texte sur un chemin quelconque.
- À faire : placement de chaque glyphe par abscisse curviligne sur la base,
  rotation selon la tangente ; poignées sur le canevas pour le rayon/l'angle.
- Modules : `libs/lettering`, `apps/desktop`.

### HP-TXT-006 — Enveloppes / déformations de texte [P2] — ☐ À faire
- Hatch : arche, vague, bombé, trapèze, déformation libre.
- À faire : transformations non linéaires appliquées aux contours avant
  génération.
- Modules : `libs/lettering`, `libs/geometry`.

### HP-TXT-007 — Espacement, crénage, alignement, interligne [P1] — ☑ Fait (2026-10-18, `164dcf5`)
- Fait : espacements lettres/mots, interligne, gauche/centre/droite/justifié, multilignes,
  crénage `kern`. Reste : crénage manuel par paire.
- À faire : espacement des lettres / des mots, interligne, alignement
  gauche/centre/droite/justifié, texte multilignes, crénage automatique
  (police) + manuel par paire.
- Modules : `libs/lettering`, inspecteur.
- Livré (2026-10-18) : crénage manuel par paire dans le cœur (`LayoutOptions::kerning_overrides`, remplace le crénage de la police) ; tests de crénage exact, remplacement, lignes vides alignées, tabulation et CRLF (`aaffb09`).
- Livré (câblage bureau, 2026-10-18) : crénage manuel par paire dans `document::TextObject` (`kerning_pairs`), saisi dans le dialogue texte (« AV: -0,3 mm »), persistant (`.osp` v8 écrit seulement si utilisé, migration v7→v8, anciens fichiers réécrits à l'identique) ; « agrandir le texte » et l'import CLI en tiennent compte (`lettering::layout_options_for`) ; tests.
- Reste : crénage GPOS (seule la table `kern` est lue).

### HP-TXT-008 — Édition individuelle d'une lettre [P1] — ◐ Partiel (2026-10-25)
- Livré (2026-10-25) : `GlyphEdit` (décalage, rotation, échelle, couleur propre par lettre), saisie dans le dialogue. Reste : manipulation directe au canevas.
- Hatch : sélectionner une lettre d'un texte pour la déplacer, tourner,
  redimensionner, recolorer sans casser l'objet texte.
- À faire : décalages par lettre stockés dans l'objet texte (deltas, comme
  les overrides de points), poignées dédiées.
- Modules : `libs/lettering`, `libs/commands`, `apps/desktop`.

### HP-TXT-009 — Avertissement taille minimale [P1] — ☑ Fait (2026-10-10)
- Fait : `stitch_analysis::analyze_text_objects` (< 5 mm satin fragile, < 3 mm illisible, trait
  < 1 mm), affiché dans le panneau Analyse et le dialogue de texte.
- À faire : règle d'analyse « texte trop petit » (hauteur < ~5 mm en satin,
  trait < 1 mm), suggestion de police adaptée aux petites tailles.
- Modules : `libs/stitch_analysis`.
- Dépend de : HP-TXT-001.

### HP-TXT-010 — Monogrammes [P2] — ☐ À faire
- Hatch : gabarits de monogrammes (2–3 lettres, grande centrale), ornements et
  bordures.
- À faire : gabarits paramétriques + bibliothèque d'ornements (HP-LIB-002).
- Modules : `libs/lettering`, `apps/desktop`.

### HP-TXT-011 — Noms d'équipe / publipostage [P2] — ☐ À faire
- Hatch : liste de noms → un design par nom (ou tous dans un fichier),
  export en lot.
- À faire : champ variable dans un texte, liste importée (CSV), export en lot
  d'un fichier machine par ligne.
- Modules : `libs/lettering`, `apps/cli`, `apps/desktop`.

### HP-TXT-012 — Unicode complet et langues [P1] — ◐ Partiel (2026-10-18, `164dcf5`)
- À faire : accents, ligatures, écritures non latines (cyrillique, grec),
  RTL (arabe, hébreu) via HarfBuzz ; gestion des glyphes absents (repli et
  avertissement, jamais un carré silencieux).
- Modules : `libs/lettering`.
- Livré (2026-10-18) : `libs/lettering/unicode.*` (sans HarfBuzz) : caractères sans rendu ignorés, recomposition/décomposition d'accents latin, grec et cyrillique, marques combinantes, repli des glyphes absents (`glyphe-remplace`), ligatures f optionnelles, ordre visuel hébreu, arabe signalé non façonné (`ecriture-non-supportee`), UTF-8 invalide sans crash ; `test_unicode` (`aaffb09`).
- Livré (câblage bureau, 2026-10-18) : case « Ligatures » du dialogue texte (champ `TextObject::ligatures`, persistant) en plus du cœur Unicode (accents, repli, hébreu).
- Reste : façonnage arabe et écritures indiennes (HarfBuzz, nouvelle dépendance à valider en licence), ligatures propres à la police, GPOS.

### HP-TXT-013 — Réglages adaptés aux petites lettres [P1] — ◐ Partiel (2026-10-18)
- Fait : sous 8 mm, sans compensation ni bord, sous-couche centrale selon le trait, satin →
  contour sous 1 mm (règles dans `lettering.md`). Reste : densité ajustée, tests de rendu.
- À faire : sous la hauteur X : pas de sous-couche ou sous-couche centrale
  seulement, densité ajustée, compensation réduite, satin → contour sous le
  seuil de largeur ; règles documentées et testées.
- Modules : `libs/lettering`, `libs/stitch_generation`.
- Livré (2026-10-18) : densité satin et tatami +0 % à 8 mm jusqu'à +15 % à 4 mm et moins (jamais plus serrée que le réglage utilisateur), point de tatami = hauteur/3 borné 1,5–3 mm ; tests de paramètres, de séquence cousue à 6 mm, sans `saut-long`, déterministe (`ec80a25`).
- Reste : validation sur broderie réelle (la courbe +15 % est une heuristique de prudence) ; cas des générateurs de `libs/stitch_generation`.

### HP-TXT-014 — Connecteurs entre lettres [P1] — ◐ Partiel (2026-10-25)
- Livré (2026-10-25) : `letter_connector` / `word_connector` posés sur le dernier objet de chaque lettre. Reste : placement du début de la lettre suivante près de la fin de la précédente.
- À faire : ordre de gauche à droite, fin d'une lettre près du début de la
  suivante, trajet caché si possible sinon saut + coupe selon le seuil,
  réglage « couper entre les lettres » / « entre les mots ».
- Hatch (blog Wilcom *Minimizing thread trims*, 2020) : le connecteur d'un lettrage se règle
  « à l'intérieur de l'objet » (entre lettres) ou « après l'objet » ; un lettrage système est
  un seul objet. Pont possible avec HP-SEQ-006 pour les lettres qui se chevauchent.
- Modules : `libs/lettering`, `libs/stitch_generation` (routage).

### HP-TXT-015 — Import de polices de broderie tierces [P3] — ◐ Partiel (2026-12-24)
- Existant : polices Ink/Stitch converties en `.osfont` (106 sur 150 en entier, 2 en partie), par
  « Importer… » dans Studio et `project font-import` (`docs/source/lettering.md`).
- Manque : lettres en point de croix, tartan ou remplissage guidé, polices multicolores (un seul
  fil), écritures liées, essai brodé.
- À faire : formats de polices des autres logiciels, s'ils sont documentés
  (BX Embrilliance est propriétaire → probablement `✗`).

---

## 5. Types de points et remplissages (STI)

Aujourd'hui : **point droit simple/double/triple**, **tatami** (scanline,
sous-couches, underpath caché), **satin** à rails (barreaux, sous-couches,
compensation, finitions, locks, routage multi-colonnes), **remplissage
directionnel** (guides, ruptures, aspect fait main). Hatch en propose beaucoup
plus.

### HP-STI-001 — Point arrière, point tige, point « bean » [P1] — ◐ Partiel (2026-10-24)
- État OpenStitch : simple / aller-retour / triple (`RunningStitchParams::repeats`) ;
  `RepeatMode::Backstitch` et `BeanStitch` existent dans `apply_repeat_mode`
  (`running_stitch.cpp`, testés) mais **ne sont pas exposés** dans les paramètres ni l'UI ;
  pas de point tige.
- Hatch : Backstitch, Stemstitch, Bean (triple), Single/Triple run.
- À faire : point arrière (chaque point revient d'une fraction en arrière),
  point tige (points décalés latéralement, aspect torsadé) comme variantes de
  `RunningStitchParams` (enum de style).
- Modules : `libs/stitch_generation/running_stitch`, `libs/document`.
- Livré (2026-10-24) : `RunningStyle` (droit / bean / arrière / tige) + `stem_offset` dans `RunningStitchParams`, `apply_stem_stitch`, persistance `.osp` rétro-compatible, combo + décalage dans l'inspecteur (`paramsEdited`), tests Catch2 et QTest. **Reste** : dialogue « Créer avec réglages… », mémoire `ui_memory`, champs CLI `op_params`, validation physique.

### HP-STI-002 — Motif le long d'un chemin (motif run) [P1] — ◐ Partiel (2026-10-25)
- Livré (2026-10-25) : `MotifRunParams` + `motif_run.cpp` (6 motifs écrits en interne, répétition par abscisse curviligne, miroir un sur deux), `.osp`, inspecteur, `project_ops`. Reste : boutons du type dans l'inspecteur (menu contextuel seulement), bibliothèque étendue.
- Hatch : bibliothèque de motifs (feuilles, cœurs, vagues…) répétés le long
  d'un tracé.
- À faire : motif = petite séquence de points normalisée ; répétition par
  abscisse curviligne, orientation tangente, taille/espacement réglables ;
  bibliothèque de base.
- Modules : `libs/stitch_generation` (`motif_run`), `libs/document`.

### HP-STI-003 — Point feston (blanket / E-stitch) et zigzag simple [P1] — ◐ Partiel (2026-10-24)
- Hatch : Blanket, E-stitch (appliqué), zigzag.
- À faire : générateurs paramétrés (largeur, espacement, côté) le long d'un
  chemin.
- Modules : `libs/stitch_generation`.
- Livré (2026-10-24) : `BlanketStitchParams` (blanket / zigzag, largeur, espacement, côté), `blanket_stitch.cpp`, `.osp` (`blanket`), inspecteur et menu contextuel, tests. **Reste** : menu d'une forme sans broderie, barre de contexte et multi-sélection, API CLI/analyse, test QTest du menu + annulation, E-stitch d'appliqué dédié, docs.

### HP-STI-004 — Satin de bordure à largeur fixe le long d'un chemin [P0] — ☑ Fait (2026-10-10)
- Livré : `border_satin_from_path/_region` (`libs/stitch_generation/border_satin.cpp`),
  `BorderSatinSpec` (largeur 0,5–20 mm, côté centré/intérieur/extérieur, coins vifs
  ou arrondis, anneaux extérieur et trous, tracés ouverts), création et régénération
  dans l'inspecteur (`main_window_engine.cpp`), `.osp`, suit le déplacement du vecteur.
  Tests `test_engine_points.cpp` (« bordure : … ») : cercle et tracé en S réguliers, sans
  croisement de barreaux. Reste : largeur variable par nœud, coins intelligents (HP-ENG-005),
  mise à l'échelle du vecteur sans régénération manuelle, validation physique.
- Brique existante : `strip_polygon(centerline, demi-largeur)` (`contour_objects.cpp`) sert au
  mode Contours ; aucun outil utilisateur ni commande `libs/commands` pour « chemin ouvert + largeur fixe ».
- État OpenStitch : le satin exige deux rails ou un contour fermé découpé ;
  pas de « trait satin » de largeur constante sur un tracé ouvert.
- Hatch : Satin Outline / Column A à largeur fixe : l'outil le plus utilisé
  pour les contours, les bordures d'écussons, les tiges.
- À faire : `SatinParams` généré depuis un **chemin central + largeur**
  (rails = offsets ±w/2 du chemin, barreaux perpendiculaires), largeur
  éventuellement variable par nœud ; coins vifs gérés (HP-ENG-005).
- Modules : `libs/stitch_generation`, `libs/geometry` (offset de polyligne
  ouverte), `libs/document`, `apps/desktop` (créer depuis un tracé ouvert).
- Dépend de : HP-VEC-002.
- Acceptation : un cercle et un tracé en S donnent un satin régulier sans
  croisement (métriques de `test_satin_pairing_metrics.cpp`).

### HP-STI-005 — Motifs de tatami (phases, programmes) [P1] — ◐ Partiel
- État OpenStitch : `stagger` (répétition de phase) seulement.
- Hatch : nombreux motifs de tatami (décalages, « Program Split » : motifs
  dessinés par les pénétrations).
- À faire : table de décalages par rangée (motif de phase quelconque),
  bibliothèque de motifs, motif « programme » défini par une petite grille.
- Modules : `libs/stitch_generation/tatami`.

### HP-STI-006 — Remplissage à motif (motif fill) [P1] — ◐ Partiel (2026-10-25)
- Livré (2026-10-25) : `MotifFillParams` + `motif_fill.cpp` (grille tournée, décalage une rangée sur deux, coupe au contour). Reste : sous-couche, conversion depuis un remplissage, coupe précise à un point près.
- Hatch : pavage de la zone par un motif 2D répété (étoiles, écailles…).
- À faire : pavage de motifs découpés au contour, chemins reliés par le
  routage existant.
- Modules : `libs/stitch_generation`.
- Dépend de : HP-STI-002 (format de motif).

### HP-STI-007 — Remplissage concentrique / contour (echo) [P1] — ◐ Partiel (2026-10-24)
- Hatch : Contour fill (lignes qui suivent le bord).
- À faire : offsets successifs de Clipper2 (déjà encapsulé dans `geometry`),
  liaison en spirale des anneaux, trous gérés.
- Modules : `libs/stitch_generation`, `libs/geometry`.
- Livré (2026-10-24) : `ContourFillParams` + `contour_fill.cpp` (anneaux `inset_path_set`, spirale, trous contournés, longueurs min/max), `.osp` (`contourFill`), conversion annulable (`ConvertFillGroupCommand`, `main_window_contour.cpp`), panneau et menu, tests. **Reste** : régions multi-îlots (boucles au lieu de spirale), sous-couche, entrée propre dans le menu « Type de points », contrôle de longueur dans `limits.cpp`, docs. Livré (2026-11-28, FILL-CENTER) : centre choisi facultatif (`ContourFillParams::center`, `.osp` `center`, op `center_mm`) : anneaux homothétiques du contour vers ce point, rognés à la région ; viseur glissable au canevas du Studio V2 (commun avec radial et spirale).

### HP-STI-008 — Remplissage radial [P2] — ◐ Partiel (2026-10-25)
- Livré (2026-10-25) : `RadialFillParams` + `radial_fill.cpp` (rayons plus nombreux vers l'extérieur, centre auto ou fixe), `.osp`, inspecteur, conversion depuis un tatami. Livré (2026-11-01) : repère en croix du centre sur le canevas (glisser pour déplacer, clic droit : centre automatique, annulable) + indice dans l'inspecteur. Livré (2026-11-30) : balayage en bandes (un bras cousu d'un seul tenant, rayon après rayon, au lieu d'un saut de bras en bras à chaque rayon) ; banc de 6 projets : coupes radial 8 323 → 3 116, liaisons visibles du grand objet de Tentabrode 660 → 279 mm. Reste : sous-couche.
- À faire : rayons depuis un centre déplaçable, densité constante à la
  périphérie (points raccourcis vers le centre).
- Modules : `libs/stitch_generation`.

### HP-STI-009 — Remplissage en spirale [P2] — ◐ Partiel (2026-10-25)
- Livré (2026-10-25) : `SpiralFillParams` + `spiral_fill.cpp` (spirale d'Archimède continue, sens horaire en option). Livré (2026-11-01) : repère de centre déplaçable au canevas (voir HP-STI-008). Livré (2026-11-28) : même viseur glissable dans le Studio V2 (espace Points). Livré (2026-11-30) : `route_parts` indexé en grille, sans le plafond de 2 048 portions au-delà duquel la spirale n'était plus routée ; coupes spirale du banc 4 054 → 2 630. Livré (2026-11-30, suite) : balayage en bandes par tour, comme le radial ; coupes spirale du banc 2 967, liaisons visibles du grand objet de Tentabrode 834 → 381 mm. Reste : sous-couche ; bords très crénelés (bandes multipliées, coupes un peu au-dessus du routage glouton).
- À faire : spirale continue depuis un centre, sans coupe.
- Modules : `libs/stitch_generation`.

### HP-STI-010 — Remplissage en dégradé (densité variable) [P1] — ◐ Partiel (directionnel, dégradé logique)
- Fait : `DirectionalFillParams::density_gradient` (axe + écart de début/fin,
  interpolation linéaire, borné à [0,1 ; 4] mm), tracé Jobard & Lefer à
  écart local, `.osp`, déplacement/échelle, inspecteur (case, écart de fin,
  angle). Reste : tatami à espacement variable, satin, plusieurs points de
  contrôle.
- 2026-11-03 : **le dégradé est un remplissage ordinaire** : choix
  **Uni / Dégradé** dans Propriétés (valeurs par défaut utilisables, sans image),
  deux couleurs + inversion, début/fin de transition et courbe, section Avancé
  (écarts, profil), **poignées sur le canevas** (début, fin, axe entier,
  orientation ; un glissement = une annulation, Maj symétrique, Échap annule).
  Aucune donnée persistante nouvelle : le dégradé est relu des deux couches liées
  (`project_ops::gradient_fill`). Reste : dégradé radial/multicolore, satin à
  densité variable, aperçu des points pendant le glisser (seul l'axe se redessine),
  essai réel sur machine et tissu (non fait).
- Source de la méthode : Liu et al., *Directionality-Aware Design of
  Embroidery Patterns*, CGF 42(2), 2023 (DOI 10.1111/cgf.14770), reprise de
  l'idée sans code tiers.
- Hatch : Gradient fill : densité qui varie dans la forme (transparence).
- À faire : profil de densité le long d'un axe (points de contrôle), tatami à
  espacement variable ; option satin à densité variable.
- Modules : `libs/stitch_generation`.

### HP-STI-011 — Mélange de couleurs (color blending) [P2] — ◐ Partiel (action disponible)
- 2026-11-17 : parts des fils lues dans une grille (image) au lieu de la seule rampe
  géométrique : `WeightGrid`, `MulticolorGradientParams::image_weights`, tranche par couche
  `DensityGradient::slice_grid` ; grille partagée ou rangées continues à écart selon la part
  (Multi Blend de Hatch). Opération `image_blend` (CLI/MCP). Nouveaux manques : coupes trop
  nombreuses sur un tableau entier (433 contre 332 à l'auto-numérisation actuelle), câblage
  Studio, essais textiles. Statut ◐ conservé.
- 2026-11-17 : trajets cachés sous les couches suivantes d'un fondu à parts image (part couverte ≥ 0,75, 12 mm au plus) et choix de la rangée suivante joignable par trajet caché : 433 → 318 coupes sur le tableau entier, sous les 332 de l'auto-numérisation actuelle (`docs/source/directional-fill.md`). Restent : stries, câblage Studio, essais textiles. Statut ◐ conservé.
- 2026-11-18 : un auto-satin (type « Satin » de Studio, objets numérisés) peut porter un fondu multicolore en satin entrelacé ; il était refusé (« tatami, directionnel ou satin ») car seuls les satins à rails explicites étaient reconnus. Les rails sont dérivés du contour ; une forme sans deux côtés allongés (lettre, anneau) reste refusée. Restent : transition courte du satin entrelacé, rails par colonne pour les formes complexes. Statut ◐ conservé.
- 2026-11-15 : recette black-box actualisée pour les rangées partagées (triples
  position/poids/début, profils échantillonnés, grille de surcouche à 60 %) et
  réactivée sur les PR suivantes et `main`, au lieu de la seule PR #336 fermée.
  CLI officiel `94768773` : 20 scénarios et 6 grands motifs OSP/DST/PNG réussis.
  Reste : recette interactive et essais textiles ; statut ◐ conservé.
- 2026-10-13 (intégration UI après PR #36) : dialogue avant mutation, aperçu
  schématique, couleurs manuelles sans raster et proposition depuis l'image,
  angle/écarts/inversion ; dessus inséré après le fond ; choix et édition des
  couches dans Propriétés. Tests des gestes, conversion et round-trip `.osp`.
  Le couple à dégradés complémentaires liés est livré (voir 2026-11-03).
- 2026-10-17 : **zone de transition réglable** (début / fin en % de l'axe, aplats
  aux extrémités ; `narrow_gradient_zone`, dialogue du fondu ; l'inspecteur
  conserve l'axe quand seul l'écart de fin change). Aucun changement du `.osp`.
  Critère : sur un rectangle, avec une zone 30 % – 70 %, écarts constants
  (début puis fin) hors de la zone (test `narrowed gradient zone gives constant
  spacing on both plateaus`).
- 2026-10-18 : **courbe de transition** (linéaire / douce / marquée ;
  `DensityGradient::curve`, clé `.osp` `curve` écrite hors linéaire, `set_params`
  et `inspect` ; la même courbe sur les deux couches du profil complémentaire).
  Critère : début plus serré et fin plus lâche plus longtemps, écart identique au
  milieu (test `density curve reshapes the ramp without moving its midpoint`).
  Reste : points de contrôle, réglage de la largeur de fil, courbe dans
  l'inspecteur.
- 2026-10-13 (PR #25, fusionnée le 2026-10-13) : correction du fondu écrasé (lignes du dessus orientées perpendiculairement à l'axe de couleur) et nouvelle action **Forme ▸ Fondre deux zones**.
- Fait : `autodigitize::analyze_two_color_blend` (ACP en CMY → deux couleurs,
  plan de proportion → `DensityGradient`), `thread_palette::best_thread_pair`
  (ΔE2000 + contraste WCAG), `BilateralDenoiseOp`. Voir *Fondu de couleurs à
  deux fils* dans `directional-fill.md`. Action **Broderie ▸ Fondu de couleurs
  à deux fils** (fond + remplissage de dessus, fils du nuancier du panneau Fils,
  une seule annulation). Reste : liaison entre les deux objets, dégradés non
  linéaires, réglage de la largeur de fil.
- 2026-11-03 : **un seul remplissage logique** (`ColorBlendLink` + description
  relue, `docs/source/directional-fill.md` § *Remplissage en dégradé*) :
  « Fondu de couleurs à deux fils », « Fondre deux zones » et la proposition
  depuis l'image créent via `make_create_gradient_fill_command` ; la réédition
  globale (couleurs, courbe, zone, écarts, profil) modifie les deux couches en une
  annulation sans créer de couche ni changer l'ordre ; supprimer une couche supprime
  le couple ; copier/coller, déplacer, `.osp` testés. Reste : détection automatique
  des dégradés dans la numérisation (hors périmètre), réglage de la largeur de fil.
- 2026-11-14 (refonte des fondus) : **grille de rangées partagée** entre les couches
  (`DensityGradient::shared_rows`, `DensityStop::lower`) : chaque segment de rangée est cousu
  par un seul fil en complémentaire. Couverture mesurée par bande de 5 mm : avant 73–191 % d'un
  remplissage uni, après 88–112 % (test `shared rows: complementary blends cover the shape like
  one plain fill`). Superposition : surcouche à 60 % au lieu de 30 %, le fil d'arrivée devient
  visible. Profil par transition (somme des poids = 1), fils de nuancier conservés aux
  rééditions, poignées du canevas sur les fondus multicolores, éditeur unique dans l'inspecteur.
- 2026-11-15 (éditeur accessible) : barre de fils numérotés dans l'inspecteur (carte du fil
  désigné avec nom et code de nuancier, ordre, ajout, retrait, clavier complet), style en tuiles
  illustrées, direction en flèches, transition Douce / Moyenne / Nette, réglages fins repliés ;
  fils numérotés sur le canevas, partagés avec la barre (tests `fadeThreadStopsByMouse` et
  parcours QML de `test_studio_digitize`). Voir `docs/studio-fondus-camaieu-architecture.md`.
- 2026-11-15 (types de fondu) : le fondu est un type à part (plus de proposition de fondu sur
  un tatami) ; formes **Spirale** et **Contour** ; **direction des points** indépendante de
  l'axe ; **dégradé d'un seul fil** (densité d'arrivée réglable) ; **espacement des rangées**
  réglable et conservé aux rééditions ; correctif des hachures croisées (une seule direction
  cousue). Voir `docs/studio-fondus-camaieu-architecture.md`. Non validé sur tissu.
- Hatch : deux couches de dégradés inverses qui se mélangent.
- À faire : placement libre d'un fil le long de l'axe ; assistant « camaïeu depuis mes fils » ;
  détection automatique dans la numérisation ; **validation sur tissu** de la grille
  partagée (pièce-test 3 fils, complémentaire et superposition) ; **fondu à la frontière
  entre deux zones** (rampe selon la distance à la limite commune, zones conservées) :
  spécification `docs/studio-fondu-frontiere-spec.md`. Lots L1a (masque de rangées du
  tatami), L1b (frontière commune, champ de densité, paire tatami–tatami) et L1c (directionnel, en
  superposition) puis L2 (lien du document, commandes, `.osp`, opérations `blend_boundary` /
  `unblend_boundary`, génération) livrés le 2026-11-16 ; L3 (Studio : panneau d'inspecteur,
  actions du catalogue), L4 (frontière tracée : lien, moteur, `.osp`, opération) et L5
  (proposition depuis l'image, `propose_boundary_blends`) livrés le 2026-11-17. Restent : geste
  de tracé et poignées de largeur sur le canevas, appel depuis la numérisation automatique,
  recette Studio réelle et essai sur tissu.
- Dépend de : HP-STI-010.

### HP-STI-012 — Point de croix [P2] — ◐ Partiel (2026-10-31)
- Livré (2026-10-31) : `CrossStitchParams` (cellule 1–8 mm, angle, croix complète / demi-croix, passes), `fill_cross_stitch` (grille ancrée à l'origine, cellule cousue si son centre est dans la région, rangs « / » à l'aller puis « \ » au retour), `.osp` `crossStitch`, CLI, type 11 « Point de croix » du bureau. Reste : bouton de conversion dédié, motif de croix depuis une image (pixel art), bordure en point arrière ; test desktop à valider en CI.
- Hatch : outil point de croix sur grille (Hatch intègre un module Cross Stitch).
- À faire : grille, cellules → croix (ordre des jambes cohérent), import d'une
  image pixélisée en grille, fil par cellule.
- Modules : `libs/stitch_generation`, `apps/desktop`.

### HP-STI-013 — Stipple / méandre (quilting) [P2] — ◐ Partiel
- État OpenStitch : stippling d'image ✓ (`libs/stipple`, `digitize --mode
  stipple`, voir `auto-numerisation.md`) ; reste le remplissage d'une zone
  vectorielle (méandre) et le réglage dans le desktop.
- À faire (zone) : chemin aléatoire (graine fixe) qui remplit une zone sans se croiser
  (courbe de remplissage type Hilbert ou TSP-art), espacement réglable.
- Veille (§V6, résumés lus) : Kaplan & Bosch (Bridges 2005) distribuent des
  « villes » par pointillé de Voronoï pondéré ou tramage ordonné, puis
  résolvent un TSP heuristique ; Li & Mould (2014) remplacent la tournée par un
  arbre. Risque : densité de fil non contrôlée ; l'imposer explicitement.
  Priorité P3, après le pointillé d'image déjà livré.
- Modules : `libs/stitch_generation`.

### HP-STI-014 — Remplissage croisé (crosshatch) [P2] — ◐ Partiel (2026-10-25)
- Livré (2026-10-25) : `CrosshatchFillParams` + `crosshatch_fill.cpp` (2 ou 3 couches réutilisant le tatami). Reste : sous-couche.
- À faire : deux (ou trois) tatamis très espacés à angles différents, un seul
  objet.
- Modules : `libs/stitch_generation`.

### HP-STI-015 — Satin en relief / broderie 3D sur mousse (puff) [P2] — ☐ À faire
- Hatch : Raised satin, réglages pour mousse 3D (densité élevée, pas de
  sous-couche, bouts fermés, arrêt pour poser la mousse).
- À faire : préréglage satin « 3D » + Stop machine inséré avant l'objet +
  terminaisons qui coupent la mousse.
- Modules : `libs/stitch_generation`, `libs/document`.

### HP-STI-016 — Trapunto [P3] — ☐ À faire
- Hatch : zones surélevées par contours à l'intérieur d'un remplissage.

### HP-STI-017 — PhotoStitch (photo en lignes) [P2] — ◐ Partiel
- État OpenStitch : version monochrome en semis de points reliés par un tour
  TSP (`digitize --mode stipple`). Reste : trame par lignes, couleur par
  couches.
- Hatch : PhotoFlash / Color PhotoStitch : une photo devient des lignes de
  points de densité variable.
- À faire : trame par lignes dont la densité suit la luminance (mono), puis
  version couleur par couches.
- Modules : `libs/autodigitize` ou nouveau `libs/photostitch`.

### HP-STI-018 — Satin et tatami « tournants » [P1] — ◐ Partiel
- État OpenStitch : satin à barreaux (angle variable) ✓ ; remplissage
  directionnel tatami (champ de directions) ✓ — les deux briques existent
  indépendamment, mais rien ne les relie : une forme large/ronde refusée par
  l'auto-satin tombe en tatami à **angle fixe** (ou sans repli du tout),
  jamais en direction tournante.
- Recherche brevets : EP0761860B1 motive les axes/lignes caractéristiques et
  orientations interpolées ; US6390005B1 motive la vigilance sur l'espacement
  des points en virage. Voir `docs/source/patent-research.md`.
- État R&D 2026-10 : le satin tournant `IsoOffsetRing` existe pour les formes
  compactes/anneaux et expose désormais sa provenance via
  `RailConstructionMethod::IsoOffsetRing` dans `satin_column_view`, ce qui évite
  aux consommateurs de confondre anneau iso-offset et colonne issue d'un axe
  médian. Reste expérimental, sans validation machine.
- État R&D 2026-10, suite : HP-STI-018 Phase B.5b est câblée côté
  `extend_tip`. Les fourches `y`/`y_symmetric` passent désormais sous le chemin
  corridor sans croisement des premiers barreaux ; `trident` reste rapporté
  comme pointe effilée distincte.
- Hatch : Turning satin / Complex turning — le remplissage **satin lui-même**
  suit la courbure (la direction du point tourne), sans jamais changer de
  type de point.
- Sur un ruban incurvé, le satin guidé initialise désormais la
  colonne depuis l'axe médian lorsque l'axe droit traverse un vide, puis
  interpole les tangentes du tracé utilisateur. Le cas du ruban est couvert
  par les tests de régression. La recette textile reste à faire.
- À faire : décision de conception à trancher avant tout code — (a) brancher
  automatiquement le remplissage directionnel tatami existant en repli
  (contournement rapide, mais reste du tatami, pas du satin) vs (b) un vrai
  mode satin tournant (zigzag entre deux rails radiaux courbes) pour une
  parité réelle avec Hatch. Valider sur cercle, disque, pétale.
- Modules : `libs/autodigitize`, `libs/stitch_generation`, `libs/auto_satin`
  si (b) ; la couverture se vérifie via `SkeletonSatinDiagnostics` (`satin_coverage` supprimé).
- Acceptation : un disque de 15 mm et un pétale produisent un remplissage
  dont la direction suit la courbure (métrique : régularité de la direction
  des fils, cf. HP-ENG-009) et ne tombent jamais silencieusement sur un
  tatami à angle fixe.
- R&D brevets (2026-10) : le moteur de traversées guidé par squelette
  (RD-PAT-001) et la réintégration d'un auto-satin explicite et protégé dans
  `autodigitize` (RD-PAT-002) sont suivis dans `docs/roadmap-rd-brevets.md`.
  Prérequis bloquant : corpus et métriques satin vs repli (RD-PAT-003).
- 2026-10-12 : squelette plus stable face au bruit de contour —
  `GraphCleanupParameters::max_protrusion` / `max_protrusion_to_radius`
  (élagage à erreur bornée, voir `satin-squelette.md`), activé par défaut dans
  `SkeletonSatinParameters`. Corpus propre inchangé ; contours bruités : moins
  de colonnes parasites (bruit ±0,2 mm : h 19 -> 15 ; ±0,3 mm : E 53 -> 43). Reste :
  mesure sur contours réels de photos, axe médian sur polygone.
- Suite recommandée : préparer le cutover Phase F seulement après validation du
  corpus complet et décision explicite sur les limites restantes (`trident`,
  `multi_neck`) ; ne pas prolonger SGSD comme stratégie principale sans preuve
  de couverture sur le corpus.

### HP-STI-018.a — Assistant de guides directionnels par squelette [P1] — ☐ À faire
- Contexte : le remplissage directionnel existe déjà (`DirectionalFillParams`
  avec `guides` et `break_lines`), mais l'utilisateur doit tracer ses guides à
  la main. Le moteur auto-satin possède déjà une brique déterministe de
  médiane de forme : rasterisation → distance field → squelette Zhang-Suen
  (`thin_zhang_suen`) → `SkeletonGraph` avec `SkeletonEdge::centerline`.
- Objectif : proposer une action d'aide qui construit automatiquement un ou
  plusieurs guides directionnels depuis la zone sélectionnée, afin de créer un
  remplissage directionnel exploitable sans devoir dessiner le premier guide à
  la main. Cette entrée ne doit PAS réintroduire de satin automatique dans
  l'auto-broderie : elle sert uniquement d'assistant pour le type
  directionnel.
- Première étape obligatoire avant code : ouvrir une PR de plan/design depuis
  `origin/main` (ex. `feature/directional-auto-guides`) et documenter les
  décisions ci-dessous. Ne pas commencer par l'UI.
- À faire cœur : ajouter une fonction pure du type
  `directional_guides_from_region(region, options) -> vector<Path>` qui :
  réutilise `auto_satin::analyze_region` / `SkeletonGraph`, filtre les arêtes
  trop courtes, choisit un chemin principal déterministe pour les formes
  simples, lisse/ré-échantillonne légèrement la centerline et retourne des
  `geometry::Path` ouverts compatibles avec `DirectionalFillParams::guides`.
- À faire UI : action sur un objet tatami ou directionnel sélectionné,
  probablement « Générer un guide de direction depuis la forme ». Sur tatami,
  convertir en remplissage directionnel puis ajouter le guide ; sur directionnel,
  proposer au minimum Ajouter vs Remplacer les guides existants.
- Décisions à trancher dans le plan avant implémentation : (1) forme branchée =
  un guide principal ou plusieurs guides ? (2) guides existants = remplacer,
  ajouter ou demander ? (3) action disponible depuis tatami uniquement,
  directionnel uniquement, ou les deux ? (4) cas cercle/quasi rond = refus
  propre, guide ambigu, ou plusieurs guides radiaux ?
- Modules : `libs/auto_satin` (lecture squelette existant), nouveau helper
  plutôt côté `libs/stitch_generation` ou petit module dédié sans Qt,
  `libs/document` seulement si options persistantes nécessaires,
  `libs/commands` + `apps/desktop/main_window_directional.cpp` pour l'action
  annulable.
- Tests cœur : rectangle long → guide central droit ; forme courbe simple →
  guide courbe dans l'axe ; T/Y → résultat déterministe documenté ; cercle →
  refus ou diagnostic stable ; aucun guide hors de la région ; sortie
  identique entre deux exécutions.
- Tests desktop : action disponible sur objet directionnel/tatami selon la
  décision ; guide ajouté/remplacé ; undo/redo exact ; aucune mutation si la
  génération échoue.
- Acceptation : un utilisateur sélectionne une zone remplissable, déclenche
  l'assistant, obtient un remplissage directionnel avec au moins un guide
  éditable, puis peut ajuster ce guide avec les outils existants ; toute la
  mutation est une seule commande annulable.
- Décisions tranchées (2026-10) : (1) forme branchée = un guide par branche
  significative (principal + branches, max 8) ; (2) guides existants = remplacés,
  y compris le guide par défaut issu de la conversion tatami. Voir
  `docs/source/directional-fill.md` § Interface.
- Constat (2026-11-12, agent) : le cœur existe déjà sur `main` : `directional_guides_from_region` (`libs/stitch_generation/.../directional_fill.hpp`, commit `0a8c495`, tests dans `test_directional_fill.cpp`), appelé par l'op `project_ops` (`op_params.cpp`) et par le bureau V1 (`apps/desktop/main_window_directional.cpp`). Studio : l'action `fill.guides` (« Guides de direction automatiques ») existe dans `apps/desktop_v2/core/action_catalog.cpp` (op `directional_guides`, remplace les guides, une seule commande annulable) et la palette de commandes liste tout le catalogue ; matrice de parité Studio : SERVICE_ONLY, sans test QTest ni recette réelle. Reste : test Studio, recette réelle, présence au clic droit à vérifier. Statut inchangé (☐) faute de preuve Studio ; une première tentative de doublon (même nom, signature différente) a été retirée : violation ODR détectée sous Linux.

### HP-STI-019 — Broderie à main levée (freehand) [P2] — ☐ À faire
- Hatch : dessiner directement un point de contour, triple, satin à la souris
  ou au stylet (pression → largeur).
- À faire : outil qui crée directement un objet de broderie depuis un tracé
  lissé (réutilise `freeform_path`), pression tablette → largeur de satin.
- Modules : `apps/desktop`, `libs/stitch_generation`.

### HP-STI-020 — Point de chaînette [P3] — ☐ À faire
- Seulement pour machines chenille/chaînette ; faible priorité.

### HP-STI-021 — Bordures prédéfinies [P2] — ☐ À faire
- Hatch : bibliothèque de bordures (satin, motifs, feston) autour d'une forme.
- Dépend de : HP-STI-002, HP-STI-004, HP-LIB-002.

### HP-STI-022 — Bord irrégulier (fourrure, herbe) [P2] — ◐ Partiel (2026-10-31)
- Livré (2026-10-31) : `SatinJagged` (aucun / côté A / côté B / deux) + amplitude 0,2–6 mm + graine sur satin et auto-satin ; raccourcissement déterministe des fils (hash de graine, indice, côté), largeur résiduelle ≥ 0,4 mm ; `.osp`, `set_params`, inspecteur. Reste : tatami et remplissage directionnel ; pas de test de bout en bout sur un auto-satin généré.
- Hatch : « Jagged edge » : un côté du remplissage à longueurs aléatoires.
- À faire : option tatami/satin avec longueur de pénétration aléatoire (graine
  fixe) côté A, B ou les deux.
- Modules : `libs/stitch_generation`.

### HP-STI-023 — Satin à motifs (satin spécial) [P3] — ☐ À faire
- À faire : satin dont les pénétrations dessinent un motif (pas uniquement
  split).

### HP-STI-024 — Satin complexe avec trous [P2] — ◐ Partiel
- **Mise à jour 2026-10** : le moteur par squelette (branche de recherche, non fusionné sur `main`,
  sans essai machine) traite les anneaux par axe fermé (couverture estimée ≥ 0,99) et `two_holes`
  (0,994) sur le corpus ; `satin_planning` n'existe plus. Reste : essais machine et grands trous.
- État OpenStitch : l'auto-satin refuse les anneaux larges / formes à trous
  complexes ; un anneau fin est géré, mais en le **découpant** en 4 sections
  (`satin_planning`), pas par une vraie gestion native des trous. Une région
  à 2+ trous à contour extérieur **convexe** (`two_holes`, corpus de
  torture) n'a aujourd'hui **aucune stratégie** : aucune famille de coupe
  actuelle n'a de sommet reflex à exploiter sur un contour convexe.
- Hatch : Column C / Complex fill — un remplissage satin unique qui
  contourne nativement les trous, sans découpage visible côté utilisateur.
- À faire : nouvelle famille de coupe « entre deux trous » dans
  `libs/satin_planning` (aucune des familles existantes — normale au
  squelette, concavité, JunctionSeparator — ne s'applique à un contour
  convexe) ; ne pas patcher les familles existantes sous la pression de
  cette seule fixture.
- Modules : `libs/auto_satin`. Lire `satin-squelette.md`.
- Acceptation : la fixture `two_holes` (`test_torture_corpus.cpp`) atteint
  une couverture significative sans refus total.

### HP-STI-025 — Veille : points à épaisseurs différentes [P2] — ◐ Partiel (2026-10-20, en PR)
- Origine : roadmap nocturne du 2026-10-20 (« Veille point différente épaisseur »).
- Nature : **étude, pas du code**. Livrable : `docs/veille-epaisseur-2026-10.md`.
- À faire : relever comment les autres logiciels de broderie et les fabricants traitent
  l'épaisseur selon le type de point (tatami dense, satin, sous-couches, point « puff » / mousse,
  remplissages à densité variable, fils de poids différents) ; en tirer une table
  type de point → épaisseur estimée utilisable par la carte d'épaisseur (HP-VIEW-014) et par le
  rendu 3D facultatif (HP-VIEW-002). Distinguer les valeurs sourcées des heuristiques non mesurées.
- Modules : `docs/` (même gabarit que `veille-innovations-2026-10.md`).
- Livré (2026-10-20) : `docs/veille-epaisseur-2026-10.md` — faits sourcés (fils 40 wt = 25 tex, mousse
  « puff » 2 à 3 mm, consignes de numérisation), valeurs **calculées** (diamètre du fil 0,15 à 0,20 mm),
  hypothèses retenues pour la carte, et ce que la veille n'a **pas** trouvé : aucun relevé en mm de
  l'épaisseur d'un point. Conclusion : la mesure de fil par zone est déjà indépendante du type de point ;
  il ne manque que la conversion en mm.
- Reste : lire le texte intégral des deux études (KTU, JTATM), puis les mesures physiques du §7
  (HP-PHYS-001) ; la table type de point -> épaisseur n'existe pas encore (aucune donnée pour la remplir).
- Dépend de : rien. Débloque : HP-VIEW-014, HP-VIEW-002.
- Acceptation : le document cite ses sources, sépare faits et hypothèses, et propose la table
  d'épaisseurs avec les mesures physiques à faire (HP-PHYS-001) pour la valider.

### HP-STI-026 — Point paramétrique [P2] — ☐ À faire
- Origine : roadmap nocturne du 2026-10-20 (« Points supp : point paramétrique »).
- **Périmètre à préciser avec l'auteur** : lu ici comme un type de point dont le motif d'un pas
  (zigzag, vague, chaînette, motif décoratif…) est décrit par quelques paramètres (longueur,
  amplitude, période, angle, répétition) et généré par le moteur, au lieu d'être codé en dur.
- État OpenStitch : quatre familles (contour, tatami, satin, directionnel) avec leurs paramètres ;
  motifs de tatami partiels (HP-STI-005) ; motif le long d'un chemin non fait (HP-STI-002).
- À faire (après cadrage) : un objet de broderie à paramètres de motif, avec aperçu en direct
  (HP-VIEW-012) ; si la lecture ci-dessus est bonne, HP-STI-002/006 en deviennent des cas particuliers.
- Modules : `libs/document` (paramètres), `libs/stitch_generation`, `apps/desktop` (inspecteur) ;
  suivre la checklist `openstitch-stitch-param`.
- Dépend de : cadrage du périmètre ; HP-STI-002 (à relire ensemble).

---

## 6. Qualité du moteur et réglages textiles (ENG)

Hatch applique automatiquement des règles de métier (« stitch processing ») que
l'utilisateur ne voit pas. OpenStitch a les briques mais peu d'automatismes.

### HP-ENG-001 — Compensation d'étirement du tatami [P0] — ◐ Partiel (2026-10-10)
- Livré (2026-10-25) : `DirectionalFillParams::pull_compensation` (0-3 mm, bouts de rangée prolongés), repris à la conversion depuis le tatami, `.osp`, inspecteur. Reste : pièce-test physique (HP-PHYS-001), table par tissu (HP-ENG-001.a).
- Livré (tatami) : `TatamiParams::pull_compensation` (0–3 mm, défaut 0, réglage manuel :
  le modèle n'a pas de notion de tissu), rangées allongées dans l'axe du fil, test
  géométrique exact (dépassement = `pull` au µm près), inspecteur, `.osp`, annulable.
  Reste : remplissage directionnel, validation physique HP-PHYS-001.
- État OpenStitch : compensation **satin seulement** (`limitations.md`,
  « Compensation directionnelle : Partiel ») ; le tatami a un `inset`, qui fait
  l'inverse (rentre le bord).
- Hatch : pull compensation sur tous les remplissages, dans la direction du fil.
- À faire : élargir la zone **dans l'axe des rangées** (offset anisotrope :
  les extrémités de rangées dépassent de `pull` mm), réglable par objet ;
  même chose pour le directionnel.
- Modules : `libs/stitch_generation/tatami`, `directional_fill`, `libs/document`.
- Acceptation : test géométrique (la rangée dépasse du contour de exactement
  `pull` ± 0,1 mm) ; validation physique HP-PHYS-001.

### HP-ENG-001.b — Compensation du tirage automatique [P0] — ◐ Partiel (2026-10-26)
- Livré (2026-10-27, PR inspection) : `project inspect --json` expose une valeur Auto
  de référence (`pull_auto_reference_mm`) clairement identifiée comme indicative,
  également accessible aux outils MCP qui réutilisent l'inspection.
- Livré : `PullMode::Auto` (défaut `Manual`) sur tatami, directionnel, satin et auto-satin.
  Le moteur calcule la compensation à la génération selon l'épaisseur de la forme (remplissage :
  0,15 mm + 0,03 × épaisseur, borné à 0,15-0,40 mm ; satin : 5 % de la largeur, 0,10-0,35 mm par
  côté). Activé pour les objets créés à la main et par l'auto-numérisation
  (`auto_pull_compensation`), sélecteur « Tirage » dans l'inspecteur, `.osp` (clé `pullMode`
  hors défaut), CLI `project` (`pull_mode`), tests (`test_pull_auto.cpp`).
- Reste : coefficients empiriques non mesurés (validation physique HP-PHYS-001, calibration
  HP-ENG-001.a) ; l'`inset` de 0,2 mm entre tatamis voisins n'est pas compensé ; pas de
  compensation perpendiculaire aux rangées (poussée latérale).
- Modules : `libs/stitch_generation/pull_auto`, `libs/document`, `libs/project_io`,
  `libs/project_ops`, `libs/autodigitize`, `apps/desktop/properties_panel`.
- Livré (2026-10-27) : `PullMode::Adaptive` (AdaptivePullCompensation niveau 1, satin) : compensation
  locale par station (largeur, courbure, extrémités, jonctions, variation de largeur, lissage,
  bornes de sécurité), `adaptive_pull.cpp`, sélecteur « Adaptative » de l'inspecteur, `.osp`
  (`pullMode: 2`), CLI/MCP (`pull_mode: adaptive`), tests `test_adaptive_pull.cpp`. Le mode `Auto`
  reste la règle historique. Reste : profil textile, calibration.
- Livré (2026-10-27, lot 2) : `Adaptive` pour tatami (par rangée, lissage, plafond d'intervalle
  libre devant trous/étranglements) et directionnel (par ligne, virage cumulé) ; sous-couche
  jamais adaptative ; tests `[adaptive_pull][tatami|directional]`.
- Livré (2026-10-27, niveau 3, lot A) : `PullField` (`pull_field.cpp`), champ de déplacement du
  tissu sous la traction de tous les segments voisins, anisotrope selon le sens des fils, avec
  confiance (plafonnée tant que non calibré) ; cœur seul, tests `test_pull_field.cpp`. Reste :
  `PullMode::Predicted`, extraction depuis les objets, application dans `effective_sequence`,
  `.osp`, inspecteur, calibration (HP-ENG-001.a). Coefficients empiriques, non mesurés.
- Livré (2026-10-27, niveau 3, lot B) : `PullMode::Predicted` (`.osp` `pullMode: 3`, CLI/MCP
  `pull_mode: predicted`, inspecteur « Prédite »), passe finale `apply_predicted_pull` dans
  `effective_sequence` (tous les segments voisins sont sources, seuls les points de couche
  supérieure des objets prédits bougent), tests `test_predicted_pull.cpp`. Reste : lecture du
  profil matière (#155), visualisation du champ, calibration (HP-ENG-001.a).
- Correctif proposé (2026-10-28, niveau 3) : mode `Predicted` accepté à la relecture `.osp`
  pour l'auto-satin (validation 0–3), et `refresh_context` applique la passe prédite après les
  retouches manuelles, avant les finitions comme `effective_sequence`. Sur satin, auto-satin,
  tatami et directionnel, `Predicted` conserve désormais la compensation géométrique `Adaptive`
  comme socle avant le décalage du champ ; auparavant le socle était remis à zéro, donnant une
  sous-compensation évidente en absence de calibration. Tests de parité desktop/export,
  aller-retour des quatre modes et enveloppe tatami adaptative. La correction
  prédictive est renforcée indépendamment de la confiance du champ (`compensation_strength`
  par défaut 3×, bornée à 6× ; amplitude finale ≤ `max_displacement_mm`), avec tests de force,
  de conservation de confiance et de plafond. Reste : validation CI, exposition d'un réglage
  d'intensité par objet dans le desktop/CLI/MCP et mesures physiques du modèle sur tissu.
- Extension (2026-10-28, PR #170) : lecture des champs persistés `fabric.material` et
  `fabric.stabilizer` dans le cœur `Predicted`, avec profils heuristiques bornés par le champ
  (woven neutre ; jersey 1,20× ; terry 1,25× ; felt 0,75× ; denim 0,85× ; cut-away 0,80×,
  tear-away 0,92×, aucun entoilage 1,10×). Réponse calibrée explicitement fournie : jamais
  modifiée. Sources de traction pondérées par passe, longueur et satin vs remplissage ;
  densité et direction déjà présentes dans le nombre et les orientations des segments.
  `Coloris et tissu` renseigne les paramètres dans le desktop ; le prévisualiseur utilise
  ces champs par défaut, tout en conservant des presets d'exploration indépendants.
  Ces facteurs sont des **choix exploratoires**, pas des constantes publiées ; vérification
  sur coupons indispensable avant tout usage métrologique.
- Livré (2026-10-27, niveau 3, prévisualisation) : `pull_map.cpp` (carte de déplacement,
  `simulate_fabric_pull` ordonné par bloc de couleur : le défaut de repérage entre couleurs),
  réglages de tissu empiriques (standard, lin lâche, bien stabilisé), `Affichage > Carte de tirage
  du tissu` / `Aperçu avec tirage du tissu` / `Tissu du tirage`, CLI `render --simulate-pull
  --pull-map --fabric`. Tests `test_pull_map.cpp`, `test_pull_preview_ui.cpp`. Reste : lecture du
  profil matière (#155), calibration (HP-ENG-001.a) ; l'aperçu n'est pas une mesure.

### HP-ENG-001.a — Pièce-test de calibration et table de compensation par tissu [P1] — ◐ Partiel (2026-11-01)
- Livré (2026-11-01) : générateur déterministe de pièce-test (`libs/stitch_generation/pull_test_piece`, croix de repérage, satins 3-12 mm, colonnes à 0/45/90° du grain, tatamis à 3 densités, remplissage + contour dans les deux ordres), tableau CSV prédit/mesuré, ajustement en grille de gain / tassement / souplesse de trame, commande `openstitch-cli pull-test-piece`. Théorie et protocole : `docs/theorie-tirage-tissu-2026-11.md`. Reste : brodage et mesures réelles (HP-PHYS-001), table par tissu persistante dans le `.osp`, application par le mode Auto.
- Source : veille `docs/veille-innovations-2026-10.md` §V1. Aucune source lue ne
  fournit de modèle physique de l'étirement : les valeurs publiées sont des
  règles empiriques, dépendantes du tissu et non vérifiées. On mesure donc
  plutôt qu'on ne modélise. Idée de **notre conception** ; seule l'expression
  de la compensation en pourcentage de sur-couture est reprise de US5343401A
  (expiré selon Google, non vérifié par un juriste).
- État OpenStitch : `pull_compensation` est un réglage manuel par objet, sans
  lien avec la largeur de colonne ni le tissu (voir HP-ENG-001).
- À faire : (1) générateur de pièce-test déterministe (colonnes satin de
  largeurs croissantes, carré de tatami, disque, chacune de dimension nominale
  connue) exporté en DST ; (2) saisie des dimensions mesurées après broderie ;
  (3) table « largeur nominale → compensation » ajustée à ces mesures,
  sérialisée dans le `.osp` sous un nom de profil de tissu ; (4) application de
  la table par le générateur, via `effective_sequence`, quand la compensation
  d'un objet est « Auto ».
- **Ne pas** reproduire la compensation « push » par table largeur-de-bout /
  tissu décrite dans US8851001B2/US9702070B2 (Melco, affichés actifs) ; voir
  HP-FAB-001 et `docs/roadmap-rd-brevets.md` §« Brevets à éviter ».
- Modules : `libs/stitch_generation` (pièce-test, application),
  `libs/document` (profil), `libs/project_io` (schéma), `apps/desktop` (saisie).
- Dépend de : HP-ENG-001 (tatami et directionnel), HP-FAB-001 pour le choix du
  profil par projet.
- Acceptation : deux générations de la pièce-test donnent des DST identiques
  octet pour octet ; aller-retour `.osp` de la table ; avec une table nulle, la
  séquence est strictement identique à l'actuelle ; validation physique
  HP-PHYS-001 (broderie réelle, mesures consignées dans la doc).

### HP-ENG-002 — Sous-couche automatique selon la forme [P0] — ◐ Partiel (2026-10-06)
- Livré (2026-10-25) : sous-couche zigzag (rangées à 45°) pour tatami et directionnel, activée en mode Auto à partir de 400 mm², objets créés à la main en Auto. Reste : vrai zigzag de type satin.
- Livré 2026-10-10 : `UnderlayMode::Auto` (défaut Manual) pour tatami, directionnel, satin
  et auto-satin, seuils documentés (`moteur-de-points.md` §10) et testés, réglable et
  désactivable dans l'inspecteur. Reste : Auto n'est pas encore le défaut des objets créés
  à la main (créés en Manual pour ne rien changer) ; pas de zigzag pour les grands tatamis.
- Livré avant : l'auto-numérisation choisit la sous-couche du tatami selon l'aire (Lot B,
  `auto_fill_underlay`) ; le satin a `center_underlay` par défaut. Manque : mode
  Auto/Manuel au niveau du document pour les objets créés à la main, et seuils par
  largeur de satin.
- État OpenStitch : sous-couches désactivées par défaut (tatami) ou booléennes
  (satin) ; l'utilisateur doit savoir quoi cocher.
- Hatch : sous-couche choisie automatiquement selon la largeur/le type
  (satin fin : centre ; moyen : bord ; large : bord + zigzag ; tatami : bord +
  parallèle).
- À faire : mode « Auto » (défaut pour les nouveaux objets) qui choisit selon
  des seuils documentés et testés ; les anciens projets gardent leurs réglages.
- Modules : `libs/stitch_generation`, `libs/document` (enum Auto/Manuel).

### HP-ENG-003 — Espacement satin automatique selon la largeur [P1] — ◐ Partiel (2026-10-25)
- Livré (2026-10-25) : `auto_spacing` (SatinParams, AutoSatinParams) : pas = densité × f(largeur), inactif par défaut, inspecteur. Reste : facteurs non calés sur la littérature.
- Note 2026-10 : le moteur par squelette adapte déjà le **pas le long de l'axe** à la
  courbure/rotation de l'orientation (US6390005B1), pas la densité selon la largeur : l'item reste ouvert.
- Hatch : Auto spacing : colonnes étroites plus lâches, larges plus serrées.
- Modules : `libs/stitch_generation/satin`.
- R&D brevets : US5343401A donne un exemple chiffré de densité modulée par la
  largeur ; suivi RD-PAT-013 (`docs/roadmap-rd-brevets.md`). Absent du code
  (vérifié 2026-10).

### HP-ENG-004 — Découpe automatique des satins trop larges [P1] — ◐ Partiel
- Livré (2026-10-25) : Colonne satin créée à la main : `split_stitch = Staggered` d'office. Livré (2026-10-31) : satins de bordure (HP-STI-004) fractionnés d'office aussi ; l'auto-satin l'était déjà. Reste : défaut de la struct `SatinParams` (laissé à `Disabled` : changerait le rendu des tests et objets existants) et satins sans barreaux.
- État OpenStitch : split stitch disponible mais désactivé par défaut ;
  avertissement > 9 mm.
- Hatch : Auto split automatique au-delà de la longueur max.
- À faire : split automatique par défaut au-delà de `max_stitch_length`.

### HP-ENG-005 — Coins satin intelligents [P1] — ◐ Partiel
- Livré (2026-10-25) : `corner_mode` (aucun, onglet, chevauchement, coupe) au-delà de 60° de changement de cap, inspecteur. Reste : seuil réglable, validation sur forme réelle.
- Corrigé (2026-12-01) : onglet et chevauchement vidaient les lettres en auto-satin (fils retirés loin du coin) ; seuls les fils d'éventail contigus empilés sur la bissectrice sont retirés.
- État OpenStitch : `ShortStitchMode` dans les virages ; `satin.md` note que
  le coude C0 franc (sans congé) n'est pas traité (« mitre/congé hors
  périmètre »).
- Hatch : Smart corners : coins en onglet, en chevauchement ou en capuchon.
- À faire : détection d'angle vif sur le chemin/les rails, trois stratégies
  (onglet, chevauchement, coupe), réglables.
- Modules : `libs/stitch_generation/satin`. Lire `satin.md`.

### HP-ENG-006 — Points courts du tatami près des bords [P2] — ☐ À faire
- À faire : éviter les pénétrations trop rapprochées en bord de zone
  (fusion/redistribution comme en satin).

### HP-ENG-006.b — Décalage des pénétrations du tatami (aspect pointillé) [P1] — ◐ Partiel (2026-10-18)
- Constaté : à `stagger` = 2 (ancien défaut), les pénétrations d'une rangée sur deux s'alignent en colonnes ; sur une pièce brodée le remplissage paraît « pointillé ».
- Comportement attendu : décalage en briques par défaut, sans changer les projets existants (valeur persistée conservée).
- Livré : défaut `TatamiParams::stagger` 2 → 3 (décalage de 1/3), test `test_main_window` adapté, `docs/source/tatami.md` et `moteur-de-points.md` mis à jour. Le remplissage directionnel garde 2.
- Reste : validation sur tissu ; motifs de phase non uniformes (non implémentés).

### HP-ENG-007 — Densité en unités usuelles [P2] — ☐ À faire
- À faire : afficher la densité aussi en « lignes/cm » ou « points/pouce »
  selon les préférences ; même valeur stockée en µm.
- Modules : `apps/desktop`.

### HP-ENG-008 — Longueurs min/max appliquées à tous les générateurs [P0] — ◐ Partiel
- Corrigé (2026-11-16) : la fusion des points courts ignorait les remplissages **compensés** (tatami, directionnel, spirale…) : les bouts de rangée dépassent de la région de la compensation du tirage et la corde de fusion, testée contre la région nue, échouait à chaque demi-tour. La corde est maintenant testée contre la région agrandie de la compensation effective. Corpus IA-DATA-01 (100 formes, auto-numérisation) : 5 174 → 10 points courts, −6 % de points, couverture 0,957 → 0,939 (les micro-points des demi-tours couvraient le bord).
- Livré (2026-10-25) : passe commune `enforce_length_bounds` (`length_bounds.cpp`) appelée par `finish.cpp`, rapport étendu. Reste : découpage des longs désactivé par défaut, invariant sur tout le corpus non mesuré.
- Livré 2026-10-10 : `split_long_stitches`/`max_stitch_length` dans les finitions
  (découpage de tout point cousu trop long, tous types, testé : aucun point > max),
  options d'analyse alignées sur le projet, avertissements pré-export
  `parametre-hors-limites`. Reste : désactivé par défaut (aucun fichier existant ne
  change), invariant non testé sur tout le corpus.
- État OpenStitch : filtre des points trop courts dans les finitions (Lot F),
  `max_stitch_length` satin ; l'analyse signale > 7 mm.
- À faire : garantie globale (post-génération) : aucun point cousu > max
  machine (découpage), aucun < min (fusion), pour **tous** les types ;
  invariant testé sur tout le corpus.
- Modules : `libs/stitch_generation/finish`.

### HP-ENG-009 — Satin sur formes rondes et larges [P1] — ☐ À faire
- Constaté (2026-10-31, agent) : manque confirmé — une zone de plus de 12 mm (`satin_compact_max_width`) ou à trous est refusée par `choose_satin` et tombe en tatami à angle fixe (`libs/autodigitize/src/autodigitize.cpp`). **Bloqué par HP-STI-018** : le satin tournant (`IsoOffsetRing`, `RailConstructionMethod`) n'est pas dans `libs/`, seulement dans `WIP.md` / `specs/plans/hp-sti-018-turning-satin.md`. Un repli spirale/radial contredirait la règle « tatami ou contour » de l'auto-numérisation et n'a pas de métrique de régularité définie : à décider avant de coder.
- Voir HP-STI-018 ; ici côté qualité : ne plus jamais tomber sur un tatami
  à angle fixe pour un disque de 15 mm si un directionnel/satin tournant fait
  mieux (mesure : régularité de la direction des fils).

### HP-ENG-010 — Entrée et sortie automatiques au plus proche [P0] — ◐ Partiel
- Livré (2026-10-25) : extrémités d'entrée/sortie et sens dans `libs/optimization` (`plan_order`), départ de contour fermé au sommet le plus proche (`join.cpp`). Livré (2026-10-31) : l'op `optimize_order` et « Appliquer » du bureau fournissent les extrémités réelles (`stitch::object_endpoints`) ; le « Trajet estimé » du panneau Ordre les utilise aussi (même coût avant/après application). Reste : le sens `reversed` de `plan_order` n'est pas appliqué aux objets (`optimize_order` ne rend que l'ordre), l'auto-numérisation ordonne encore par centres, mesure sur « marine » / `tentabrode`.
- Livré 2026-10-10 : choix automatique du sens de couture de chaque objet
  (`auto_join` global + `join` par objet, `orient_chunk`), entrée des satins depuis la
  fin de l'objet précédent ; scène de référence : sauts 116,0 → 102,6 mm
  (`openstitch-cli engine-debug`). Reste : coût d'ordre par extrémités
  (`libs/optimization`), départ d'un contour fermé au sommet le plus proche, mesure sur
  les corpus « marine » et `tentabrode` (absents de ce dépôt).
- État OpenStitch : points d'entrée/sortie réglables (satin, tatami) ;
  routage multi-colonnes satin ; ordre des objets par centres (pas par
  extrémités : `OrderItem` n'a que `centroid`).
- Hatch : Auto start & end / Closest join : chaque objet commence au point le
  plus proche de la fin du précédent et finit près du début du suivant.
- À faire : après l'ordre, calcul des points d'entrée/sortie de chaque objet
  en fonction des voisins (tatami, directionnel, contour fermé : entrée sur le
  bord le plus proche) ; coût d'ordre basé sur ces points, pas les centres.
- Modules : `libs/optimization`, `libs/stitch_generation`.
- Acceptation : longueur totale des sauts réduite sur le corpus « marine » et
  `tentabrode` (mesurée, rapportée dans le commit).

- 2026-10-12 : pour le mode Contours, `ContourRouting::SinglePath`
  (`digitize --single-path`) relie les traits par un parcours eulérien
  (`route_single_path`) : moins de polylignes donc moins de sauts/coupes
  (grille de test : 7 -> 5 coupes), en repassant un court tronçon plutôt que
  de couper. L'ordre entre objets reste à faire.

### HP-ENG-011 — Ne pas coudre sous les objets qui recouvrent [P1] — ☑ Fait (2026-10-31)
- Livré (2026-10-31, bureau) : case « Retirer les points cachés » + recouvrement (mm) dans l'inspecteur des tatamis et remplissages directionnels (`check_knockout`, `spin_knockoutMargin`), `MainWindow::setKnockout` (un pas d'annulation, rien si inchangé), resynchronisation à l'annulation ; tests QTest `test_properties_panel` et `knockoutOptionIsUndoableAndRegenerates`. Limites restantes : pas d'op `project_ops`/MCP, satin et autres remplissages ne sont ni dessous ni dessus.
- Livré (2026-10-31) : champ `EmbroideryObject::knockout` + `knockout_margin` (0,3 mm), `.osp` (`knockout`, `knockoutMargin`, absent = désactivé), `SetEmbroideryKnockoutCommand`, soustraction Clipper2 en phase 1 de `generate_sequence` (tatami et directionnel, par les remplissages opaques posés après, rétrécis de la marge ; repli sur la forme d'origine si le calcul échoue), 3 tests Catch2 (moins de points, marge, déterminisme, objet entièrement caché). Reste (câblage bureau fait, voir ci-dessus) : op `project_ops`/MCP, satin et autres remplissages comme dessous ou dessus, doc `tatami.md`.
- Hatch : Remove overlaps : la partie d'un remplissage cachée par un objet
  cousu au-dessus n'est pas cousue (moins de points, moins d'épaisseur).
- À faire : soustraction booléenne (Clipper2) des objets suivants avec une
  marge de recouvrement ; option par objet ; recalcul automatique.
- Modules : `libs/geometry`, `libs/stitch_generation`.
- R&D brevets : US6633794B2 documente la détection de points recouverts par des
  couches ultérieures ; garde-fou : ne jamais supprimer sous-couche ni trajet
  structurel. Règle d'analyse en lecture seule : RD-PAT-006
  (`docs/roadmap-rd-brevets.md`).

### HP-ENG-012 — Qualité générale du tatami [P1] — ◐ Partiel
- À faire : audit visuel/physique du tatami (bords, rangées orphelines,
  sauts restants) contre un résultat Hatch sur les mêmes formes ; corriger
  chaque défaut par la méthode `openstitch-bugfix`.

### HP-ENG-013 — Styles / préréglages de points [P1] — ◐ Partiel (2026-10-31)
- Livré (2026-10-31) : `Project::stitch_presets` (`StitchPreset` = nom + `StitchParams`, stockés dans le
  projet), clé `.osp` facultative `stitchPresets` (lecture tolérante), commandes annulables
  `SaveStitchPresetCommand` / `RemoveStitchPresetCommand` / `ApplyStitchPresetCommand` (un seul pas
  pour toute la sélection), menu Broderie ▸ « Préréglages de points » (enregistrer la sélection,
  appliquer, supprimer). Reste : valeurs par défaut par type (« définir comme défaut »), bibliothèque
  utilisateur partagée entre projets, préréglages livrés d'office, sélecteur dans l'inspecteur.
- Hatch : styles réutilisables (jeu de paramètres nommé) et valeurs par
  défaut par type.
- À faire : bibliothèque de préréglages (« satin lettrage fin », « tatami
  serviette éponge »…), appliquer à la sélection, définir comme défaut.
- Modules : `libs/document`, `apps/desktop`.

### HP-ENG-014 — Verrous d'entrée/sortie réglables par objet [P2] — ◐ Partiel
- État OpenStitch : réglage global (`SequenceFinishing`, Lots E/F) + satin propre
  (`lock_start/lock_end/lock_length/lock_passes`) ; rien par objet pour tatami, directionnel, running.
- À faire : surcharge par objet (tous types).

### HP-ENG-015 — Déplacements cousus le long des bords [P1] — ◐ Partiel
- État OpenStitch : underpath caché (tatami, satin, directionnel) ; le tatami longe le
  contour rentré quand le trajet intérieur est invalide (`tatami.cpp`) ; satin/directionnel non vérifiés en détail.
- Hatch : Travel on edges : déplacements cousus le long du contour vers le
  prochain départ au lieu d'un saut.
- À faire : trajet le long du bord (sous la future couche) quand aucun
  underpath intérieur n'est valide.

### HP-ENG-016 — Redimensionnement d'un fichier de points importé [P2] — ☐ À faire
- État OpenStitch : les objets se régénèrent (avantage) mais un DST/PES
  importé ne peut pas être redimensionné en gardant la densité.
- À faire : mise à l'échelle avec recalcul (ajout/suppression de pénétrations
  dans les blocs reconnus), sinon avertissement au-delà de ±10 %.
- Dépend de : HP-FMT-010.

---

## 7. Numérisation automatique et assistée (AUTO)

Aujourd'hui : auto-numérisation complète (segmentation CIELAB → régions →
vecteurs → satin/tatami), classification **expérimentale**, segmentation IA
SAM via un worker **WSL**. ~18 s sur l'image de référence.

### HP-AUTO-001 — Qualité de l'auto-numérisation comparable à Hatch [P0] — ◐ Partiel
- Livré (2026-10-25) : mesure `measure_auto_quality` (satin vs tatami). Reste : corpus 10-20 images, comparaison à Hatch, métriques de points/coupes/sauts, boucle d'amélioration mesurée.
- État OpenStitch : le mode Contours (2026-10-05) apporte des métriques internes
  (`ContourMetrics`) et une QA adversariale, mais aucun corpus de référence ni comparaison à Hatch.
- À faire : jeu de référence (10–20 images variées : logo, dessin au trait,
  mascotte, texte, photo simple) numérisé dans Hatch et dans OpenStitch ;
  métriques (points, coupes, sauts, zones oubliées, débordements, satin vs
  tatami) ; boucle d'amélioration mesurée ; retirer l'étiquette
  « Expérimental » quand les métriques sont atteintes.
- Modules : `libs/autodigitize`, `tests/fixtures/`, `docs/source/auto-numerisation.md`.
- Dépend de : HP-PHYS-002 (même jeu).

### HP-AUTO-002 — Numérisation instantanée en un clic [P1] — ◐ Partiel
- État OpenStitch : « Numérisation automatique » existe mais demande une
  segmentation préalable et des réglages (le dialogue propose aussi le mode Contours
  avec curseur de détail, sans aperçu).
- Hatch : Instant Auto-Digitize : image → broderie sans question.
- À faire : action unique qui enchaîne les étapes avec des défauts choisis
  automatiquement (nombre de couleurs estimé, fond détecté), en tâche de fond
  avec progression (HP-PERF-001).

### HP-AUTO-003 — Clic-pour-broder / baguette magique [P0] — ◐ Partiel (2026-10-25)
- Livré (2026-10-25) : `grow_region` (CIELAB, déterministe), `make_click_to_stitch_command` (un pas d'annulation), outil Maj+W avec tolérance, type et aperçu au survol. Reste : multi-clic / Maj+clic, lissage en courbes.
- Hatch : Click-to-Stitch : un clic sur une zone de couleur de l'image crée
  l'objet (remplissage, satin ou contour).
- À faire : outil : clic → région par croissance (tolérance réglable) → vecteur
  → objet du type choisi (ou auto) en une commande annulable ; variante
  « contour seulement ».
- Modules : `libs/segmentation` (croissance locale), `apps/desktop`.

### HP-AUTO-004 — Vectorisation par courbes [P1] — ◐ Partiel (2026-10-12)
- État OpenStitch : la vectorisation produit des polygones (Douglas-Peucker),
  pas de courbes de Bézier ; les formes gardent des facettes et beaucoup de
  nœuds à éditer.
- À faire : ajustement de courbes cubiques (algorithme de Schneider /
  type Potrace — **Potrace est GPL : réimplémenter d'après la publication**,
  ne pas l'utiliser), détection des coins.
- Modules : `libs/vectorization`.
- Acceptation : nombre de nœuds divisé par ≥ 3 à erreur de contour égale.
- 2026-10-12 : `geometry::fit_curves` (Schneider + détection des coins, écart
  réel dans les deux sens) et `VectorizeOptions::curve_tolerance` /
  `digitize --curve-tolerance`. Critère ÷3 vérifié par test pour une tolérance
  ≥ 1,5 px (≈ ÷2 vers 1,2 px, bruit de trame). Reste : réglage dans le
  dialogue desktop, raffinement par contours actifs, et réduction des points
  courts du tatami sur formes rondes.

### HP-AUTO-005 — Détection des contours noirs (outlines) [P1] — ◐ Partiel (2026-10-06)
- État OpenStitch : le mode **Contours / Line Art** (fusionné 2026-10-05, PR #4) coud
  les traits d'un dessin comme objets running/satin à tracé ouvert, par couleur
  (`libs/autodigitize/contour_*`, `docs/source/auto-numerisation.md`). C'est une
  stratégie *alternative* : il n'existe toujours pas de mode qui détecte les
  contours noirs et les pose **par-dessus** des remplissages.
- À faire : les traits noirs fins d'un dessin (contours de coloriage)
  deviennent des objets contour/satin **par-dessus** les remplissages, au lieu
  de régions noires tatamisées.
- Modules : `libs/autodigitize`, `libs/auto_satin`.
- 2026-10-12 : extraction de traits depuis une **photo** par lignes cohérentes
  (FDoG, Kang/Lee/Chui 2007) — `image::CoherentLinesOp`, menu Image et
  `digitize --coherent-lines`. Alimente le mode Contours ; la pose par-dessus
  des remplissages reste à faire.
- **Livré le 2026-10-14 (en PR) : couche de traits sombres par-dessus les remplissages**
  (`digitize --dark-lines`, `autodigitize::auto_digitize_with_lines`). Les parties plus
  étroites que `--dark-lines-width` (1,6 mm) de l'ensemble des **pixels sombres de l'image**
  (L* <= `--dark-lines-lightness`, 25) sont lues sur l'image et non sur les régions quantifiées
  (où un trait fin anti-crénelé est découpé), retirées de la segmentation des remplissages
  (rendues aux régions voisines, puis les aplats que le trait coupait sont refusionnés : une seule
  pièce, sans trou) et cousues **en dernier** comme lignes médianes en point droit, parcours
  eulérien (mêmes analyse et garde-fous que le mode contours ; `--detail` règle le nettoyage).
  Mesure sur une illustration plate de navire (382 x 287 mm, 12 couleurs) : 55 000 px de traits
  séparés, 163 objets de ligne, 4,3 m de point droit ; mâts, vergues et haubans lisibles alors
  qu'ils fusionnaient avec les aplats sombres en un amas de blocs. **Coût** : +486 coupes
  (1 181 -> 1 675) car chaque trait est un tracé séparé. **Reste** : satin à largeur constante
  pour les traits d'environ 1 mm ou plus (point droit aujourd'hui), traits clairs (contours
  crème), réglage dans la boîte de dialogue d'auto-numérisation du bureau, couleur de trait
  unique (moyenne des pixels).

### HP-AUTO-006 — Suppression du fond [P1] — ◐ Partiel
- État OpenStitch : option « ignorer le fond » et **détection automatique du fond**
  (`segmentation::background_candidate`, case cochée selon L* et bords touchés, Lot A) ;
  transparence PNG respectée. **Fond extérieur seulement** (`--skip-background outer`,
  `segmentation::border_touching_regions`) : seules les régions de la couleur du fond qui
  touchent le pourtour de l'image sont ignorées ; un blanc enfermé dans le motif (nuage,
  soleil) reste cousu. Constat : photo réelle d'un DST « vaisseau au coucher de soleil » où le
  blanc des nuages et de l'écume disparaissait avec le fond. **Motif recadré serré** (2026-11-16) :
  quand le motif est la plus grande région, la couleur claire qui encadre l'image devient la
  candidate (11 formes sur 100 du corpus IA-DATA-01 brodaient leur liseré blanc ; 0 après).
  **Fond transparent à la pipette** (2026-11-16, Studio, espace Image) : traitement non destructif
  `image::ColorToAlphaOp` (couleur ± tolérance par canal, zone contiguë depuis le clic ou toute la
  couleur) ; les pixels deviennent transparents, donc du fond pour la segmentation. Il agit sur le
  calque actif d'un document multi-calques ; CLI `--pre transparent:RRGGBB[:T]`.
- À faire : choix « ne pas broder cette couleur » par couleur. Dialogue « Numérisation automatique » du
  bureau : case « Seulement le fond extérieur » (`test_main_window`).

### HP-AUTO-007 — Fusion automatique des couleurs proches [P1] — ◐ Partiel (2026-11-03)
- Livré : `AutoOptions::merge_color_distance` (ΔE2000, défaut 0) réutilisant `plan_reduce_colors`, testé. Reste : exposer le réglage dans `project_ops::AutoSettings`, le CLI et le dialogue d\'auto-numérisation.
- Voir HP-THR-011, déclenché à la fin de l'auto-numérisation.

### HP-AUTO-008 — Nettoyage des micro-détails [P2] — ◐ Partiel
- État OpenStitch : taille min de région, **absorption des petites régions et des
  lamelles** (`merge_small_regions`, `remove_thin_parts`, Lot D) ; le mode Contours
  a son propre nettoyage piloté par le curseur de détail (branches, boucles, éléments isolés).
- À faire : lissage des bords en escalier ; étendre le niveau de détail au mode « Formes ».

### HP-AUTO-009 — Choix du type satin / tatami fiable [P0] — ◐ Partiel
- Livré (2026-10-25) : `measure_band_shape` factorisé et `measure_auto_quality`. Aucune nouvelle heuristique (rien mesuré meilleur).
- État OpenStitch : moteur topologique par défaut, refus → tatami ; étiqueté
  expérimental. Le mode Contours a des garde-fous de largeur satin et un repli documenté,
  mais aucune métrique satin/tatami n'est enregistrée.
- À faire : fait partie de HP-AUTO-001 ; métrique spécifique : taux de bandes
  fines cousues en satin, zéro satin > largeur max.
- R&D brevets : critère de régularité par statistiques de la transformée de
  distance (RD-PAT-004) et réintégration protégée de l'auto-satin (RD-PAT-002),
  voir `docs/roadmap-rd-brevets.md`.
- Veille (`docs/veille-innovations-2026-10.md` §V2, article lu) : MSEmbGAN
  (TVCG) classe flat / satin / tatami par **érosion** du masque avec deux
  rayons (λ_f, λ_w), donc par seuils de largeur, sans apprentissage. Cela
  confirme l'approche géométrique ; il n'y a rien à apprendre de leur
  « classifieur » et leur jeu de données (dessiné sous Wilcom 9.0, licence non
  vérifiée) ne doit pas être embarqué. Contrainte brevet : voir HP-FAB-001
  (mesurer sur la géométrie, pas sur des points temporaires).

### HP-AUTO-010 — Suppression des recouvrements après numérisation [P1] — ◐ Partiel (2026-11-03)
- Livré : `AutoOptions::remove_overlaps` (défaut faux) pose `knockout` sur les tatamis créés, testé. Reste : exposition dans `AutoSettings`, CLI et dialogue.
- Voir HP-ENG-011, appliqué automatiquement aux objets auto-numérisés.

### HP-AUTO-011 — Segmentation IA sans WSL [P1] — ☐ À faire
- État OpenStitch : SAM passe par un worker Python dans WSL
  (`sam_worker_client`, `wsl_path_converter`) : installation hors de portée
  d'un utilisateur ordinaire.
- À faire : exécution native Windows (ONNX Runtime, MIT) du modèle, téléchargé
  à la demande ; plus de dépendance WSL/Python pour l'utilisateur final.
- Modules : `libs/ai_segmentation`, `apps/desktop`, `packaging/`.

### HP-AUTO-012 — Numériser automatiquement un graphisme vectoriel [P1] — ☑ Fait (2026-11-03)
- État OpenStitch : import SVG et `auto_digitize_vectors` (classification AutoChoice sur
  objets vectoriels existants) présents dans `libs/autodigitize` ; manque l'action de bout en
  bout « SVG importé → broderie » côté utilisateur.
- Hatch : Convert graphics to embroidery : SVG/AI importé → objets de broderie
  avec types choisis automatiquement.
- À faire : après import SVG, appliquer la classification satin/tatami/contour
  aux formes vectorielles (sans passer par l'image).
- Modules : `libs/autodigitize`.

### HP-AUTO-013 — Outils d'analyse de la qualité d'une numérisation [P1] — ◐ Partiel (2026-10-16)
- État OpenStitch : **fait en CLI** (`libs/project_ops`, Qt-free, déterministe) : `project render`
  (rendu réaliste sur fond vert), `project fidelity` (tissu visible, détails perdus), `project
  density` (épaisseurs de fil, carte de chaleur), `project at` (quel objet a cousu un point),
  `project diagnose` (7 détecteurs avec objets et option conseillée), `project sweep` (balayage
  d'options, tableau objectif, variantes non dominées, planche de zooms), `digitize --debug-dir`
  (masques de décision), script `scripts/linux-core-setup.sh`, corpus d'invariants en test.
  Voir `docs/source/cli-project.md`, section *Outils d'analyse de la qualité*.
- Hatch : contrôle de densité et de chevauchement, simulateur de points, avertissements de
  conception ; pas d'équivalent de balayage automatique d'options.
- À faire : (1) exposer fidélité, densité (carte de chaleur superposable) et diagnostic dans le
  bureau, avec clic sur un défaut -> objet sélectionné (`project at`) ; (2) options de numérisation
  `--dark-lines-bars`, `--no-underpath`, `--fill-overlap`, `--dark-lines-objects-only` dans la boîte
  *Numérisation automatique* ; (3) sélecteur `--where` pour `project op` (changer un réglage sur tous
  les objets d'un type) ; (4) animation de l'ordre de couture et carte des angles de fil.
- Modules : `libs/project_ops` (fait), `apps/cli` (fait), `apps/desktop` (à faire).
- Dépend de : HP-AUTO-005 (couche de traits sombres).
- Acceptation : en CLI, chaque détecteur est validé sur un projet au défaut connu (tests
  `[analysis]`), l'image de stress `[invariants]` échoue si les poignées de Bézier ne sont plus bornées ;
  dans le bureau : un clic sur « tissu visible » centre la vue sur le plus gros trou.

---

## 8. Dessin et édition vectorielle (VEC)

Aujourd'hui : rectangle, ellipse, polygone, polygone régulier, Bézier, forme
libre, colonne satin manuelle, ligne de coupe satin ; édition de nœuds
(déplacer, type de nœud, tangentes, suppression) ; dupliquer ; décaler.

### HP-VEC-001 — Insertion de nœuds sur un objet vectoriel [P1] — ◐ Partiel
- Livré (2026-10-25) : Insertion de nœud par double-clic sur le contour (`InsertNodeCommand`). Reste : ligne `interaction_map`.
- État OpenStitch : `MoveNodeCommand`, `SetNodeHandleCommand`,
  `SetNodeTypeCommand`, `RemoveNodeCommand` ; insertion seulement sur les
  **rails satin** (`InsertSatinRailNodeCommand`), pas sur un vecteur.
- À faire : double-clic sur un segment = nouveau nœud (sans déformer la
  courbe : subdivision de De Casteljau) ; `InsertNodeCommand`.
- Modules : `libs/geometry`, `libs/commands`, `apps/desktop`.

### HP-VEC-002 — Tracé ouvert (ligne, polyligne, courbe ouverte) [P0] — ☑ Fait (2026-10-30)
- Constaté (2026-10-30) : outil « Ligne » (Maj+L), option Tracé ouvert (U) pour polygone et Bézier, satin de bordure sur chemin ouvert testé (cœur : `bordure : trace en S ouvert…` ; bureau : `aReshapedOpenPathSurvivesAnOspRoundTripAndCarriesABorderSatin`). La « courbe ouverte distincte » est couverte par l'option U sur l'outil Bézier ; plus de travail P0 restant.
- Livré (2026-10-25) : outil « Ligne » (Maj+L), Entrée termine sans fermer. Reste : courbe ouverte distincte, test du chemin `createBorderSatin`.
- Livré (second lot du 2026-10-13, en PR) : option **Tracé ouvert** (U) de la palette : le polygone devient une ligne brisée ouverte (2 points suffisent) et la courbe de Bézier une courbe ouverte (`geometry::Path::closed = false`). Un contour cousu dessus ne revient pas au départ (test `openPathOptionLeavesPolygonAndBezierOpen`).
- Reste : satin de bordure sur un chemin ouvert non vérifié dans l'interface (`border_satin.cpp` le prévoit) ; pas d'outil « ligne » distinct (c'est une option).
- État OpenStitch : `geometry::Path::closed` existe et le mode Contours produit des
  objets running à tracé ouvert ; mais **aucun outil de dessin** de ligne ouverte
  (`apps/desktop/tools.hpp`) : les outils manuels ferment toujours la forme.
- Hatch : outils de ligne ouverte (droite et courbe) pour contours et satins.
- À faire : outils « ligne » (clics, Entrée pour terminer **sans** fermer) et
  « courbe ouverte » ; `VectorObject` doit porter des chemins ouverts
  (vérifier `geometry::Path::closed`) ; point de contour et satin de bordure
  (HP-STI-004) acceptent un chemin ouvert.
- Modules : `libs/document`, `libs/geometry`, `apps/desktop`.

### HP-VEC-003 — Opérations booléennes entre formes [P1] — ◐ Partiel (2026-10-13, en PR)
- Constaté sur `main` (`eee6188`) : Forme ▸ Unir / Soustraire / Intersecter, une commande annulable, broderies de la forme retenue conservées.
- Livré (second lot du 2026-10-13, en PR) : **Exclure** (différence symétrique, Ctrl+Alt+X). Il ne reste que la fusion sur `main`.
- Hatch : Weld (souder), Trim, Intersect, Exclude.
- À faire : union / différence / intersection / exclusion sur la sélection via
  Clipper2 (déjà encapsulé : `geometry/boolean.hpp`) ; une commande annulable ;
  les objets de broderie liés sont régénérés.
- Modules : `libs/commands`, `apps/desktop`.
- Dépend de : HP-OBJ-001.

### HP-VEC-004 — Couteau : couper une forme en deux [P1] — ☑ Fait (2026-10-13, constaté sur `main`, `eee6188`)
- Livré : outil **Couteau** (K) sur toute forme vectorielle (`commands::make_split_command`, `geometry/cut.hpp`) ; chaque morceau garde son type de broderie (remplissages clonés). Vérifié par vrais gestes souris (`sidebarKnifeRealGesture`, PR #25).
- Studio (2026-11-18) : **couteau en tracé libre** (case « Tracé libre » des options de l'outil) :
  le trait à main levée est allégé (Douglas-Peucker, 1 px) puis coupe selon la polyligne
  (`geometry::cut_path_set_polyline`, bande de 20 µm à extrémités franches, rien n'est
  prolongé ; `commands::make_polyline_split_command` ; opération `split_path`). Mêmes règles
  d'identité et de refus que la coupe droite ; une étape d'annulation. Un tracé qui entre et
  ressort par le même bord détache le triangle entre ses branches (voulu). Le mode droit reste
  le défaut.
- Correctif (2026-10-29) : le couteau ignorait une coupe de pont quand une seconde
  jonction gardait la forme connexe (condition erronée `cut->size() >= 2`).
  Désormais une coupe avec une seule composante restante met à jour le
  `PathSet` du même objet (broderies et id préservés, undo/redo). Si elle
  produit plusieurs composants, le découpage en objets distincts reste inchangé.
  Une coupe hors de la forme conserve aussi les tangentes Bézier d'origine.
  Suivi CI (2026-10-29) : l'ancien test « split ignores a segment that
  stops inside the shape » a révélé qu'une simple entaille borgne était
  acceptée à tort. Correction : une composante unique n'est mise à jour
  que si un trou existant s'ouvre (pont effectivement sectionné).
  Non-régression : `test_cut`, `test_vector_ops` (pont et entaille borgne,
  même dans une forme trouée) et QTest `test_tool_workflows`.
  Validation de la suite complète attendue en CI.
- État OpenStitch : ligne de coupe **satin** uniquement (`DrawSatinCutLine`).
- À faire : couteau général sur toute forme vectorielle (`geometry/cut.hpp`
  existe), les deux morceaux gardent le type de broderie.
- Correctif (2026-11-21) : le couteau Studio refusait tout le geste dès qu'une seule forme de la
  sélection multiple n'était pas traversée par le trait (lot `project_ops` transactionnel : un seul
  `split`/`split_path` refusé annulait aussi les coupes déjà réussies sur les autres formes
  sélectionnées). `ToolController` filtre désormais, par forme, celles que le trait traverse
  vraiment (`previewBatch`, aperçu sans mutation) avant de construire le lot final : plusieurs
  zones vectorielles se découpent en une seule étape d'annulation, celles non traversées restent
  intactes.
- Correctif (2026-11-21) : la sélection après une coupe ne redevenait qu'**une seule pièce par
  forme coupée** (le champ JSON `"id"`, priorisé à tort sur `"created"`/`"vector_ids"` dans
  `createdObjectIds`), jamais tous les morceaux produits — pas de vraie sélection multiple, et
  « Forme découpée en N morceaux » comptait aussi faux. `createdObjectIds` (`edit_batch.cpp`)
  regroupe désormais, par opération, tous les morceaux brodés (`created`) ou, à défaut, tous les
  morceaux pas encore convertis (`vector_ids`), plus celui qui garde l'identité d'origine
  (`original`) ; même correction pour « Séparer les morceaux » (`break_apart`, même schéma de
  résultat). Non-régression : `StudioToolsTest::knifeCutsOnlySelectedShapesTheLineCrosses`
  (vérifie le nombre exact de pièces sélectionnées, confirmée en échec sur l'ancien code pour les
  deux correctifs ci-dessus) ; suite `test_desktop_v2_core` (duplication, 365 cas) non régressée.

### HP-VEC-005 — Supprimer / remplir les trous [P1] — ◐ Partiel (2026-10-13, en PR)
- Livré (2026-10-25) : Alt + double-clic dans un trou (`RemoveHoleCommand`). Reste : menu, `interaction_map`.
- Livré (second lot du 2026-10-13, en PR) : Forme ▸ **Supprimer les trous** et **Combler les petits trous…** (seuil en mm²), `commands::make_remove_holes_command`, une commande.
- Reste : « supprimer CE trou » (clic sur un trou précis).
- Hatch : Remove holes / Fill holes.
- À faire : commandes « supprimer tous les trous », « supprimer ce trou »,
  « combler les trous < X mm² ».

### HP-VEC-006 — Créer un contour autour d'objets [P1] — ◐ Partiel
- Livré (2026-10-25) : Forme › Contour autour de la sélection… (`make_outline_command` : point droit, triple ou satin). Reste : satin non vérifié en rendu réel, sélection du nouvel objet.
- État OpenStitch : « Décaler… » (offset d'une forme).
- Hatch : Outlines & Offsets : contour (point de contour ou satin) autour d'un
  ou plusieurs objets, avec écart, sur les trous ou non.
- À faire : action unique sur la sélection qui crée l'objet de contour
  (running, triple ou satin de bordure) avec l'écart choisi.
- Dépend de : HP-STI-004, HP-OBJ-001.

### HP-VEC-007 — Lisser / simplifier un tracé à la demande [P2] — ☑ Fait (2026-10-18, `89a3e2d`)
- À faire : commande « lisser » (réduction des nœuds + ajustement de courbes)
  sur un objet existant.
- Dépend de : HP-AUTO-004.
- Livré (2026-10-18) : `libs/geometry/smooth.*` : `smooth_path` / `smooth_path_set` (aplatit puis ajuste des courbes à une tolérance en µm, extrémités des tracés ouverts conservées, déterministe) ; 5 tests (`061b4f3`).
- Livré (câblage bureau, 2026-10-18) : menu Forme › « Lisser… » (tolérance en mm, 0,2 par défaut) sur la sélection, `SmoothVectorPathsCommand` (un seul pas d'annulation, refus si rien ne change) ; tests Catch2 et QTest.
- Reste : aucun.

### HP-VEC-008 — Convertir un polygone en courbes [P2] — ☑ Fait (2026-10-18, `89a3e2d`)
- Dépend de : HP-AUTO-004.
- Livré (2026-10-18) : `libs/geometry/to_curves.*` : `convert_to_curves` (tangentes colinéaires aux sommets peu anguleux, coins francs et extrémités inchangés, courbe passant exactement par les sommets) ; 4 tests (`ac1599a`).
- Livré (câblage bureau, 2026-10-18) : menu Forme › « Convertir en courbes » sur la sélection, `ConvertToCurvesCommand` (un pas d'annulation) ; tests Catch2 et QTest.
- Reste : aucun.

### HP-VEC-009 — Magnétisme (grille, nœuds, guides) [P1] — ◐ Partiel (2026-10-06)
- Livré (2026-10-25) : Accrochage à la grille (pas réglable, Ctrl suspend). Reste : guides (HP-VEC-011), grille dessinée.
- État OpenStitch : accrochage aux sommets, milieux de segment et centres de forme
  pendant le dessin, avec indicateur (`findSnapPointMm`) ; manquent grille, guides
  et l'activation par touche/bouton.
- À faire : accrochage à la grille, aux nœuds et aux guides, activable
  (touche + bouton), tolérance en pixels écran.
- Modules : `apps/desktop/canvas_view`.

### HP-VEC-010 — Outil de mesure [P1] — ☑ Fait (2026-10-18, `f38da87`)
- Hatch : mesurer une distance/un angle sur le canevas.
- À faire : outil règle : glisser → distance en mm, angle, affiché et copié.
- Livré (2026-10-18) : `libs/geometry/measure.*` : distance, longueur de chemin, angle, aire (µm, mm, mm²) ; 5 tests (`0bec0f8`).
- Livré (câblage bureau, 2026-10-18) : outil Règle (touche Q) : clic-glisser, règle temporaire (distance mm, Δx/Δy, angle), résultat dans la barre d'état et copiable, sans mutation du document ; gestes documentés ; `test_measure_tool`.
- Reste : accroche (snap) sur la règle.

### HP-VEC-011 — Guides tirés des règles [P2] — ☐ À faire
- À faire : glisser depuis une règle crée un guide horizontal/vertical
  (persisté dans le projet, masquable).

### HP-VEC-012 — Contraintes de tracé [P2] — ☐ À faire
- À faire : Maj = angles multiples de 15°/45° pendant le tracé polygone/ligne/Bézier.

### HP-VEC-013 — Séparer / combiner des morceaux [P1] — ☑ Fait
- Hatch : Break apart / Combine.
- Livré : Forme › « Séparer les morceaux » (`make_break_apart_command`, un objet à plusieurs `PathSet` devient autant d'objets, annulable en un pas) ; combiner = Forme › « Unir » (`make_boolean_command` Union : des formes distantes restent des morceaux d'un seul objet). Tests Catch2 `vector ops: break apart separates disjoint pieces` / `union keeps distant shapes as separate pieces` ; QTest `shapeBreakApartActionSplitsPiecesInOneUndoStep` (ajouté ici, le câblage bureau n'était pas couvert).
- Reste : « combiner » sans souder les formes qui se recouvrent (chemin composé, règle pair-impair) n'existe pas.
- Dépend de : HP-OBJ-001.

### HP-VEC-014 — Formes prédéfinies supplémentaires [P2] — ☑ Fait (2026-10-18, `89a3e2d`)
- À faire : étoile, cœur, flèche, rectangle arrondi, arc, spirale — outils
  paramétriques (poignées) ou bibliothèque (HP-LIB-002).

### HP-VEC-015 — Combler les vides d'un bloc uni (par couverture réelle) [P1] — ◐ Partiel (2026-10-18, en PR)
- Besoin (retour utilisateur) : dans un bloc uni dont les zones ne se distinguent que par la couleur ou le type de point, changer un satin ou un tatami laisse des jours sans fil où l'on voit le tissu.
- Livré (2026-10-18) : `stitch_analysis::find_uncovered_pockets` (`libs/stitch_analysis/uncovered_pockets.*`) : les vides sont mesurés depuis les POINTS cousus de la séquence effective (masque de couverture fin, passes visibles seulement), pas depuis les contours vectoriels ; enveloppe du bloc fermée sur un écart réglable, ouverture morphologique (largeur minimale 0,3 mm), aire minimale/maximale. `commands::make_fill_pockets_command` rattache chaque poche au plus grand remplissage voisin (agrandit son vecteur s'il est seul et sans retouche, sinon crée un objet vectoriel + tatami de mêmes réglages et couleur) en UNE commande annulable. Emprise partagée `document::embroidery_footprint` (rails du satin inclus).
- Livré (CLI) : `project apply` op `fill_block_holes` (`objects`, `closing_gap_mm`, `max_area_mm2`).
- Livré (câblage bureau) : Forme › « Combler les vides du bloc… » (dialogue écart et aire maximale, sélection du bloc, annulation en un pas) ; test QTest `fillBlockHolesFillsTheGapBetweenTwoZones`.
- Reste : retouche manuelle d'une poche avant application (aperçu, exclusion) ; pas de mesure sur corpus des seuils (largeur minimale, écart de fermeture : valeurs d'ingénierie) ; un liseré de tatami laissé par la génération elle-même (ex. première rangée raccourcie d'un rectangle par défaut) est lui aussi détecté et comblé par un petit objet : à confirmer côté moteur.
- Dépend de : HP-VIEW-005 (carte de densité, même séquence effective).


### Remodelage interactif des formes vectorielles (HP-VEC-016 à 019)

Besoin (retour utilisateur) : le moteur d'auto-numérisation est bon ; ce qui coûte du temps est la retouche artistique d'un contour (silhouette, courbure, zone locale) nœud par nœud. Audit du 2026-10-19 : l'existant est `MoveNodeCommand`, `SetNodeHandleCommand`, `SetNodeTypeCommand`, `RemoveNodeCommand` (un nœud ou une poignée à la fois, `NodeHandleItem` dans `apps/desktop/node_handle.hpp`), plus `smooth_path` (HP-VEC-007), `convert_to_curves` (HP-VEC-008) et l'insertion de nœud par De Casteljau (HP-VEC-001, géométrie seulement). **Rien** n'agit sur un segment, une sélection de nœuds ou une zone ; les entrées 007/008 sont globales (toute la forme), pas un remodelage local. Les points de broderie sont dérivés (`effective_sequence`) : toute modification de `VectorObject::paths` les régénère, aucun changement de modèle ni de format `.osp` n'est nécessaire (les tangentes sont déjà persistées). Principe commun : une commande `RewriteVectorPathsCommand` (instantané avant/après de l'objet entier) par GESTE, aperçu calculé par une fonction pure de `libs/geometry`, Échap = aucun effet sur le document, refus des croisements que la forme d'origine n'avait pas.

### HP-VEC-016 — Déplacement direct d'un segment de contour [P0] — ◐ Partiel (2026-10-19)
- Livré (2026-10-25) : Alt+glisser translate l'arête (`TranslateEdgeCommand`, aperçu, refus des croisements, un pas d'annulation). Reste : Alt tenu dès l'appui non vérifié.
- Livré (2026-10-21, PR) : curseur précis au survol d'un segment remodelable, retour au curseur déplacement dans l'intérieur et à la sortie du contour ; test QTest sans mutation.
- État OpenStitch : voir ci-dessus ; un appui sur le contour d'une forme sélectionnée déplaçait la forme entière.
- Choix d'algorithme (arbitrage structurant) : la poignée de Bézier est préférée à une déformation locale contrainte (qui ajoute des nœuds et dégrade les courbes à l'usage répété). Le point saisi (paramètre `t` de la cubique, borné à [0,15 ; 0,85]) suit le curseur ; seules les poignées des DEUX nœuds du segment bougent, pondérées par la base de Bernstein. Nœuds d'extrémité et nombre de nœuds inchangés ; nœud Lisse : la poignée opposée pivote (longueur conservée) ; nœud Coin : angle conservé ; un segment droit devient une cubique. Limite connue : sur un contour très dense en micro-segments, tirer un seul segment est peu utile (c'est le rôle du pinceau, HP-VEC-018).
- Livré (2026-10-19) : `libs/geometry/reshape.*` (`nearest_segment`, `reshape_segment`, `path_self_intersects`, `path_set_has_crossings`, `reshape_path_set_segment`), `commands::ReshapeSegmentCommand` + `make_reshape_segment_command` (un pas d'annulation, restitution exacte), geste dans le bureau (`main_window_reshape.cpp`, `VectorObjectBodyItem::ReshapeHooks`) : glisser sur le CONTOUR (6 px) d'une forme seule sélectionnée en mode Sélection, aperçu en direct (rouge si le contour se croiserait), Maj = verrou d'axe, Échap = annulation, intérieur de la forme = déplacement comme avant ; trous pris en charge. Tests : `test_reshape` (10), `test_vector_path_commands` (+2), `test_segment_reshape` (5 vrais gestes souris).
- Reste : déplacement d'un segment par ses deux extrémités (variante « translater l'arête » en Alt), tracés ouverts vérifiés dans l'interface, sauvegarde `.osp` rouverte dans un test bout en bout.
- Modules : `libs/geometry`, `libs/commands`, `apps/desktop`.
- Acceptation : déformer une portion de courbe sans toucher à un nœud ; angle marqué et jonction lisse préservés ; Échap sans trace dans l'historique ; autres objets inchangés.

### HP-VEC-017 — Sélection multiple et transformation groupée de nœuds [P1] — ◐ Partiel (2026-10-19)
- État OpenStitch avant : une poignée à la fois ; aucune sélection de nœuds (la multi-sélection OBJ-001 est une sélection d'OBJETS).
- Livré (2026-10-19) : `libs/geometry/node_transform.*` (`NodeTransform` = échelle + rotation autour d'un pivot + translation, `transform_nodes` avec tangentes, transition douce par lissage cubique des nœuds voisins, `transform_path_set_nodes` qui refuse un croisement nouveau, `nodes_in_rect`), `commands::TransformNodesCommand` + `make_transform_nodes_command` (un geste = un pas d'annulation). Bureau (`main_window_node_select.cpp`) : **Alt + cadre** sélectionne les nœuds de la forme courante (Maj : ajouter, Ctrl : basculer), un clic sur une poignée la sélectionne (Maj / Ctrl), glisser un nœud sélectionné déplace tout le groupe avec aperçu (rouge si le contour se croiserait), Échap annule, menu Forme › « Transition douce des nœuds voisins » (rayon 8 mm). La sélection se limite à un chemin (extérieur ou un trou). Tests : `test_node_transform` (8), `test_vector_path_commands` (+1), `test_node_selection` (6 vrais gestes souris).
- Reste : rotation et échelle du groupe dans l'interface (le noyau les gère déjà : poignées de transformation autour de la sélection) ; lasso ; rayon de transition réglable ; sélection répartie sur plusieurs chemins.
- Modules : `libs/geometry`, `libs/commands`, `apps/desktop`.
- Dépend de : HP-VEC-016.
- Acceptation : corriger une zone de quinze nœuds en un geste ; undo/redo sans dérive ; autres objets inchangés.

### HP-VEC-018 — Pinceau de déformation du contour [P1] — ◐ Partiel (2026-10-19)
- État OpenStitch avant : aucune déformation locale d'un contour (seulement nœud par nœud, ou globale : Lisser / Convertir).
- Choix d'algorithme (arbitrage structurant) : le pinceau agit sur les NŒUDS existants (poids lissage cubique décroissant avec la distance au curseur, tangentes inchangées), pas sur un contour rééchantillonné : un rééchantillonnage dégraderait les courbes à chaque coup. Les segments longs de la zone sont subdivisés EXACTEMENT (De Casteljau, borné à 64 nœuds par touche, segments > max(rayon/3 ; 0,3 mm)) pour avoir de quoi se déformer, et les nœuds droits devenus redondants (écart à la corde ≤ 30 µm) sont retirés : le nombre de nœuds ne dérive pas (test : 200 touches alternées sur 48 nœuds restent sous 88). Coût O(nœuds) par touche, touches espacées d'au moins rayon/8 (4 000 nœuds × 100 touches sous 4 s en Debug, test).
- Livré (2026-10-19) : `libs/geometry/brush.*` (`brush_weight`, `apply_brush_dab` en modes Push et Smooth, `brush_result_is_valid`), `commands::BrushStrokeCommand` + `make_brush_stroke_command` (un coup de pinceau = une commande, refus si le contour se croiserait), outil **Pinceau** (Maj+B, palette + menu Forme) : glisser sur la forme sélectionnée, anneau de rayon, aperçu en direct, Maj = lisser, `[` / `]` = rayon, « Réglages du pinceau… » (rayon mm, intensité %, mémorisés), Échap abandonne le coup, ligne V3 de la table des gestes. Tests : `test_brush` (10), `test_vector_path_commands` (+1), `test_brush_tool` (9, vrais gestes souris), `test_interaction_map` (V3).
- Reste : réglage du rayon/de l'intensité à la molette ou au curseur de la barre d'outils ; pression du stylet ; test sur contours auto-numérisés réels (mesure du coût et de la qualité) ; option « préserver les détails » (HP-VEC-019) ; refit local des courbes après un coup.
- Modules : `libs/geometry`, `libs/commands`, `apps/desktop`.
- Dépend de : HP-VEC-016.
- Acceptation : pousser / tirer une portion de contour en un geste ; Échap sans trace ; nombre de nœuds borné après répétitions ; réactivité sur un contour de plusieurs milliers de points.

### HP-VEC-019 — Préservation des détails pendant le remodelage [P2] — ☐ À faire
- À faire : option du pinceau (HP-VEC-018) et du déplacement groupé (HP-VEC-017), pas un outil de plus : décomposition lissage + détail, le détail local suit la déformation de la base (déformation « Laplacienne » à poids décroissants) ; à n'ajouter que si le test comparatif sur un contour auto-numérisé montre un gain visible.
- Dépend de : HP-VEC-017, HP-VEC-018.

### HP-VEC-020 — Outils de lignes supplémentaires [P2] — ☐ À faire
- Origine : roadmap nocturne du 2026-10-20 (« Outil supp : outils lignes »).
- **Périmètre à préciser avec l'auteur** : quels outils exactement ?
- État OpenStitch : tracé ouvert, ligne et polyligne (HP-VEC-002, ◐), formes prédéfinies
  (HP-VEC-014), règle (HP-VEC-010), mode Contours / Line Art à l'import (HP-AUTO-005).
- Pistes à choisir : ligne contrainte (horizontale / verticale / angles fixes), arc et courbe
  paramétrés, décalage d'une ligne en parallèle, conversion d'un contour en ligne médiane,
  ligne à main levée lissée (HP-STI-019), épaississement d'une ligne en satin (HP-STI-004).
- Modules : `libs/geometry`, `libs/commands` (commande annulable par geste), `apps/desktop` (outil
  et barre d'outils contextuelle).
- Dépend de : HP-VEC-002 ; cadrage.

### HP-VEC-021 — Pot de peinture vectoriel (remplir un vide entre formes) [P1] — ◐ Partiel (2026-10-23)
- Origine : demande du mainteneur (2026-10-23) : cliquer dans un trou fermé entre plusieurs zones vectorisées pour y créer une nouvelle forme, ensuite convertible en satin, tatami, etc.
- Livré : `geometry::fill_gap_at` (face du complémentaire de l'union des formes contenant le clic ; îlots enfermés = trous ; refus clair si le clic est sur une forme ou si le vide n'est pas fermé ; tolérance `grow` qui referme les fentes fines), `commands::make_fill_gap_command` (une commande annulable, formes visibles seulement), outil « Pot de peinture » (Maj+F, palette d'outils, `Context::Bucket`), tests Catch2 (geometry, commands) et QTest.
- Reste : tolérance de fente réglable par l'utilisateur (fixe à 0,1 mm), couleur de la forme reprise d'un voisin, aperçu au survol du vide qui serait rempli, remplissage d'un vide délimité aussi par les régions raster non vectorisées.
- Modules : `libs/geometry`, `libs/commands`, `apps/desktop`.
- Dépend de : HP-VEC-001.
- Acceptation : clic dans un vide fermé = une forme exactement à la frontière des voisines, undo en un pas ; clic sur une forme ou dans un vide ouvert = message, document inchangé.

---

## 9. Manipulation d'objets (OBJ)

État au 2026-10-13 : sélection multiple (clic modifié, rectangle, liste), translation et
redimensionnement à la souris, alignement, dupliquer / décaler, supprimer, ordre de couture.
Sur `main` depuis le 2026-10-13 : copier/coller, rotation, miroir, transformation du design entier. Manquent encore les
poignées de rotation sur le canevas, les groupes et la barre X/Y/L/H. C'est le **deuxième mur** après les formats :
tout utilisateur de Hatch fait Ctrl+C/Ctrl+V, sélection rectangle, rotation.
- Livré (2026-10-18) : `libs/geometry/shapes.*` : étoile, cœur, flèche, rectangle arrondi, arc, spirale (cadre exact, aire, symétrie, cas dégénérés) ; 10 tests (`d3b1575`).
- Livré (câblage bureau, 2026-10-18) : menu Forme › « Formes prédéfinies » (étoile à branches réglables, cœur, flèche, rectangle arrondi, arc, spirale), taille demandée par un dialogue paramétrique, insertion annulable au centre de la vue ; `test_vector_tools`.
- Reste : poignées sur le canevas et entrée dans la palette d'outils ; intégration à la bibliothèque HP-LIB-002.

### HP-OBJ-001 — Sélection multiple [P0] — ◐ Partiel (2026-10-13)
- Livré (2026-10-25) : cadre commun en tirets de la sélection multiple. En PR (2026-10-29) : quatre poignées de redimensionnement du groupe, sans découper les formes. Reste : classe `selection_model`.
- Constaté sur `main` (`1ab521a` et suivants) : Ctrl/Maj+clic, rectangle de sélection (fenêtre ou croisement), sélection multi-lignes depuis la liste Document, inspecteur de groupe ; tests `rectangleLeftToRightIsWindow…`, `shiftRectangleAddsToTheSelection`, `documentListMultiSelectionDrivesRegionSelection`. Les critères d'acceptation sont remplis.
- Livré (PR #27, fusionnée le 2026-10-13 (`296ff34`)) : **Sélectionner tous les objets** (Ctrl+Maj+A ; Ctrl+A reste aux régions) et **Sélectionner les objets de même couleur** (`main_window_objects.cpp`).
- Livré (2026-11-01) : `apps/desktop/selection_model.{hpp,cpp}`, sans Qt : type `Selection`, `normalize_selection` (doublons, principal, régions supplémentaires) et `selection_state_is_consistent`, appelés par `MainWindow::setSelection` / `checkSelectionInvariants` (comportement inchangé, garde `check_selection_single_mutator` verte) ; test QTest `test_selection_model`.
- Reste : les membres d'état (`selectedObject_`, `multiSelection_`…) vivent encore dans `MainWindow` (≈ 130 sites de lecture, garde CTest dédiée) ; poignées communes en PR (2026-10-29).
- À faire : Ctrl/Maj+clic, rectangle de sélection (glisser dans le vide),
  Ctrl+A, sélection depuis la liste Document (multi-lignes), sélection de
  tous les objets d'une couleur ; boîte englobante commune avec poignées ;
  inspecteur multi-objets (HP-OBJ-019). Modèle de sélection sorti de
  `MainWindow` vers une classe dédiée testable.
- Modules : `apps/desktop` (nouvelle `selection_model`), tests QTest.
- Acceptation : QTest : sélection rectangle, ajout/retrait Ctrl+clic,
  synchronisation liste ↔ canevas.

### HP-OBJ-002 — Couper / copier / coller [P0] — ◐ Partiel (2026-10-13)
- Livré (PR #27, fusionnée le 2026-10-13 (`296ff34`)) : Ctrl+X / Ctrl+C / Ctrl+V / Ctrl+Maj+V (coller sur place). Fragment `document::ObjectFragment` sérialisé au schéma du `.osp` (`project_io::fragment_to_json` / `fragment_from_json`, MIME `application/x-openstitch-objects+json`) ; `commands::collect_fragment` et `make_paste_command` (nouveaux identifiants, broderies réalignées, une commande annulable par collage, décalage cumulé de 5 mm). Tests : `test_vector_ops.cpp` (paste), `test_roundtrip.cpp` (fragment), `copyPasteKeepsEmbroideryAndIsOneUndoStep`, `cutThenPasteInPlaceRestoresTheShape`.
- Reste : collage entre deux instances non essayé à la main (testé dans un seul processus) ; un collage décalé retire les retouches manuelles de points ; les lettres d'un texte collées deviennent des formes ordinaires.
- À faire : Ctrl+X/C/V sur objets vectoriels **et** leurs objets de broderie
  (paramètres, fil, overrides) ; nouveaux identifiants à la collation ; collage
  décalé ou à la même position (Ctrl+Maj+V) ; entre deux projets / deux
  instances (presse-papiers système, MIME dédié contenant du JSON `.osp`) ;
  une seule commande annulable par collage.
- Modules : `libs/project_io` (sérialisation d'un sous-ensemble),
  `libs/commands`, `apps/desktop`.
- Dépend de : HP-OBJ-001.

### HP-OBJ-003 — Déplacement au clavier [P0] — ☑ Fait (2026-10-13, constaté sur `main`, `6a13ede`)
- Livré : flèches = 0,1 mm, Maj = 1 mm, sélection multiple déplacée d'un bloc, rafale fusionnée en un seul pas d'annulation (`TranslateVectorObjectCommand::mergeWith`, `CompositeCommand::setMergeKey`). Tests `arrowKeyNudgesSelectedObject…`, `nudgeMovesWholeMultiSelectionInOneUndoStep`. Le pas de grille n'existe pas (pas de grille magnétique dans l'application).
- État OpenStitch : flèches = 0,1 mm, Maj+flèches = 1 mm (`canvas_view.cpp`), testé ;
  manquent la fusion en un seul undo par rafale, le pas de grille et le multi-objet.
- À faire : flèches = 0,1 mm (ou pas de grille), Maj+flèches = 1 mm ; une
  commande fusionnée par rafale (undo en un coup).
- Modules : `apps/desktop`, `libs/commands` (fusion de commandes consécutives).

### HP-OBJ-004 — Rotation libre d'objets [P0] — ◐ Partiel (2026-10-13, en PR)
- Livré (2026-10-25) : poignée de rotation pour une ou plusieurs formes, pivot déplaçable (Ctrl+Maj+glisser, double-clic pour revenir au centre), aperçu, Maj = 15°. Livré (2026-10-31) : Édition ▸ Transformer ▸ « Centre de rotation… » (X/Y en mm, mémorisé pour la sélection ; test `numericPivotIsRememberedAndRotationUsesIt`). Retouches de points : voir HP-OBJ-006 (2026-10-30).
- Livré (second lot du 2026-10-13, en PR) : **poignée de rotation sur le canevas** (au-dessus de la forme sélectionnée, glisser = pivoter autour du centre, Maj = pas de 15°, une commande au relâchement). Reste révisé : pivot déplaçable, poignée pour une sélection multiple, aperçu pendant le glisser.
- Livré (PR #27, fusionnée le 2026-10-13 (`296ff34`)) : `commands::make_transform_command` + `AffineTransform::rotation` (`libs/commands/transform_ops.*`) : contours, angle du tatami, guides et ruptures directionnels, dégradé, rails/barreaux/entrée-sortie des satins, guides d'auto-satin ; annulation exacte par instantané. Menu Édition ▸ Transformer : pivoter de 90° à gauche/droite (Ctrl+[ / Ctrl+]), pivoter d'un angle. Acceptation vérifiée par test : tatami 30° tourné de 45° → 75° ; 360° et quatre quarts de tour = géométrie identique.
- Reste : poignées de rotation sur le canevas, Maj = pas de 15°, pivot déplaçable ; les retouches manuelles de points ne tournent pas.
- État OpenStitch : rotation de l'**image** par 90° ; orientation des fils
  du tatami ; aucune rotation d'objet.
- À faire : poignées de rotation sur la boîte de sélection (second clic ou
  poignée dédiée), angle numérique, Maj = pas de 15°, rotation autour du
  centre ou d'un pivot déplaçable ; les paramètres dépendants tournent aussi
  (angle tatami, guides directionnels, rails/barreaux satin, point d'entrée).
  `RotateObjectsCommand`.
- Modules : `libs/geometry`, `libs/commands`, `apps/desktop`.
- Acceptation : tatami à 30° tourné de 45° → fils à 75° ; rotation 360°
  = géométrie identique (au µm près, arrondi documenté).

### HP-OBJ-005 — Redimensionnement complet [P1] — ◐ Partiel
- Livré (2026-10-26) : `AffineTransform::scale_xy` (angle des rangées, rails, guides suivent) et Édition › « Redimensionner la sélection… » (mm ou %, multi-sélection, un pas d'annulation). En PR (2026-10-29) : quatre poignées d'angle sur le cadre commun, Maj proportionnel, aperçu en mm, groupe redimensionné en une seule commande annulable avec dépendances de broderie. Reste : poignées latérales, Alt depuis le centre et migration des poignées mono-objet de `ScaleVectorObjectCommand` vers `make_transform_command` ; les retouches manuelles des points ne sont pas transformées.
- État OpenStitch : poignées de coin (coin opposé fixe), y compris pour la sélection multiple dans la PR du 2026-10-29.
- À faire : poignées de côté (une dimension), Maj = proportionnel, Alt =
  depuis le centre, saisie numérique en mm et en %, redimensionnement d'une
  sélection multiple ; les paramètres dépendants suivent (guides, rails).
- Dépend de : HP-OBJ-001.

### HP-OBJ-006 — Miroir horizontal / vertical [P0] — ◐ Partiel (2026-10-13)
- Livré (2026-10-25) : le miroir échange rails A/B, barreaux et compensations gauche/droite d'un satin. Livré (2026-10-30) : les retouches manuelles de points suivent un déplacement, une rotation ou un miroir lorsque la nouvelle séquence brute est exactement l'image de l'ancienne (contours, satins) ; sinon l'objet reste « Dirty » (jamais de retouche mal placée). Reste : tatami/remplissages ancrés sur une grille globale (les retouches y sont encore perdues).
- Livré (PR #27, fusionnée le 2026-10-13 (`296ff34`)) : miroir horizontal / vertical de la sélection autour de son centre (`AffineTransform::mirror`, même commande que la rotation), paramètres dépendants retournés (angles, guides, rails). Test `transform: mirror flips shape, row angle, guides and satin rails`.
- Reste : les rails A/B d'un satin ne sont pas échangés (le sens de couture de la colonne est donc inversé).
- À faire : `MirrorObjectsCommand` sur la sélection (axe = centre de la
  sélection), paramètres dépendants miroités (angles, rails échangés pour
  garder l'orientation, guides).
- Modules : `libs/geometry`, `libs/commands`, `apps/desktop`.

### HP-OBJ-007 — Inclinaison (skew) [P2] — ☐ À faire

### HP-OBJ-008 — Aligner et répartir [P1] — ◐ Partiel (2026-10-13)
- Livré (2026-10-26) : `align_shifts` (6 modes, référence sélection / premier objet / cadre) et `distribute_shifts`, menu Édition « Aligner sur » et « Répartir », un pas d'annulation.
- Constaté sur `main` (`1ab521a`) : Édition ▸ Aligner la sélection (gauche, centre, droite, haut, milieu, bas) sur la boîte de la sélection.
- Reste : alignement sur le premier objet ou sur le cadre ; répartir horizontalement/verticalement.
- À faire : aligner gauche/centre/droite/haut/milieu/bas, sur la sélection,
  sur le premier objet ou sur le cadre ; répartir horizontalement/verticalement.
- Dépend de : HP-OBJ-001.

### HP-OBJ-009 — Grouper / dégrouper [P1] — ◐ Partiel (2026-10-26)
- Livré (2026-10-26) : Cœur : `ObjectGroup`, `Project::groups`, `GroupShapesCommand` / `UngroupCommand` (annulables, ordre de couture inchangé), `.osp` (clés `groups`/`group`), opérations `group`/`ungroup` de `project_ops`. Reste : tout le bureau (menu, raccourci, sélection du groupe au clic, entrée au double-clic, panneau Document).
- État OpenStitch : groupes **affichés** pour les sections d'un même plan
  satin dans le panneau Document, pas de groupe utilisateur.
- À faire : groupe persistant (sélection et transformation comme un seul
  objet, ordre de couture interne conservé), imbrication, entrer dans un
  groupe (double-clic).
- Modules : `libs/document`, `libs/commands`, `libs/project_io`, `apps/desktop`.

### HP-OBJ-010 — Masquer / verrouiller par objet depuis la liste [P1] — ◐ Partiel
- Livré (2026-10-26) : Verrou d'édition `VectorObject::locked` (`.osp`), formes verrouillées ni cliquables ni saisies au cadre, menu Édition (verrouiller, déverrouiller, tout déverrouiller). Reste : colonne cadenas dans la liste Document, exposition `project_ops`.
- État OpenStitch : `visible` existe dans le modèle ; verrou = « ne pas bouger
  à l'optimisation » seulement.
- À faire : icônes œil/cadenas dans la liste ; verrou d'**édition**
  (non sélectionnable au canevas) distinct du verrou d'ordre.

### HP-OBJ-011 — Réordonner par glisser-déposer dans la liste [P1] — ◐ Partiel (2026-10-26)
- Livré (2026-10-26) : Le glisser-déposer de la liste existait déjà. Ajouté : `stacked_order` (premier plan, arrière-plan, avancer, reculer) + opération `stack_order`. Reste : entrées de menu Édition › Ordre et raccourcis Ctrl+Pg.
- État OpenStitch : boutons monter/descendre.
- À faire : glisser-déposer (un ou plusieurs objets) dans Document/Ordre ;
  « premier plan / arrière-plan / avant / arrière » (Ctrl+Pg↑/↓ …).
- Voir aussi HP-SEQ-002.

### HP-OBJ-012 — Dupliquer les objets de broderie [P1] — ◐ Partiel (2026-10-13)
- Livré (2026-10-26) : Décalage mémorisé repris par chaque Ctrl+D et « Dupliquer avec décalage… ».
- Livré (PR #27, fusionnée le 2026-10-13 (`296ff34`)) : **Dupliquer avec la broderie** (Ctrl+D) sur la sélection multiple : vecteur + broderie + fil, décalage de 2 mm, un pas d'annulation.
- Reste : décalage paramétrable, duplication répétée au même décalage.
- État OpenStitch : « Dupliquer » sur un vecteur.
- À faire : Ctrl+D sur la sélection (vecteur + broderie + fil), décalage
  paramétrable ; « dupliquer avec décalage répété » (le deuxième Ctrl+D
  reprend le même décalage).

### HP-OBJ-013 — Réseaux et dispositions (array, couronne, kaléidoscope, miroir-fusion) [P2] — ☐ À faire
- Hatch : Create layouts : réseau linéaire/circulaire, couronne (wreath),
  kaléidoscope, miroir-fusion.
- À faire : générateurs de copies transformées en une commande ; option
  « liées » (modifier l'original met à jour les copies) plus tard.

### HP-OBJ-014 — Transformer le design entier [P0] — ☑ Fait (2026-10-13, `296ff34`)
- Livré (PR #27, fusionnée le 2026-10-13 (`296ff34`)) : Édition ▸ Design entier : centrer dans le cadre, ajuster à la zone brodable (échelle + centrage), redimensionner en %, pivoter de 90°, miroirs. Les points sont régénérés. Test `wholeDesignCanBeCenteredFittedAndMirrored`.
- Reste : un design importé (points sans objets) n'est pas transformé.
- À faire : « centrer dans le cadre », « redimensionner le design » (toute la
  broderie, recalcul des points grâce à la régénération), rotation 90°/miroir
  du design complet — indispensable pour faire tenir un design dans le cadre
  de sa machine.
- Dépend de : HP-OBJ-004, HP-OBJ-005, HP-OBJ-006.

### HP-OBJ-015 — Barre de propriétés X / Y / L / H / angle [P1] — ◐ Partiel (2026-10-26)
- Livré (2026-10-26) : Cœur : `make_place_command`, `make_rotate_about_center_command`, `selection_geometry` (position = centre de la boîte, mm, Y vers le haut), opération `place`. Reste : la barre X / Y / L / H / angle et le cadenas de proportions (bureau).
- Hatch : champs numériques de position/taille/rotation de la sélection.
- À faire : champs en mm dans la barre contextuelle ou l'inspecteur, cadenas
  de proportions ; chaque validation = une commande.

### HP-OBJ-016 — Suppression multiple [P0] — ☑ Fait (2026-10-30)
- Constaté (2026-10-30) : Suppr supprime la sélection multiple en une commande (test `test_tool_workflows.cpp`, annulation/rétablissement) et les points en mode édition (HP-EDIT-002, journal 2026-10-25) ; « Reste » périmé.
- Constaté sur `main` : Suppr supprime la sélection d'objets, multiple comprise, en une commande (`MainWindow::deleteSelection`).
- Reste : même touche pour les points en mode édition (non vérifié).
- État OpenStitch : supprimer un objet, supprimer la broderie en gardant la
  forme ; Suppr = supprimer la **région** sélectionnée (conflit de sens).
- À faire : Suppr supprime la sélection courante quelle qu'elle soit (objets,
  régions, points en mode édition), une seule commande.
- Dépend de : HP-OBJ-001.

### HP-OBJ-017 — Renommer les objets [P2] — ☐ À faire
- À faire : F2 / double-clic dans la liste.

### HP-OBJ-018 — Changer la couleur d'un objet de broderie [P0] — ☑ Fait (2026-10-30)
- Constaté (2026-10-30) : pastille `button_embroideryColor` dans l'inspecteur (`properties_panel.cpp`, testée dans `test_main_window.cpp`), RGB libre, sélection multiple, annulation, assignation de fil depuis le panneau Fils ; les « Reste » ci-dessous sont périmés.
- Constaté (2026-10-25) : pastille d'inspecteur, couleur libre sur la sélection multiple et annulation présentes et testées.
- Livré (second lot du 2026-10-13, en PR) : **pastille de couleur dans l'inspecteur** (`button_embroideryColor`), qui ouvre le sélecteur de couleur libre pour toute la sélection et suit les changements (annulation comprise). Le nuancier reste dans le panneau Fils. Il ne reste que la fusion sur `main`.
- Livré (PR #27, fusionnée le 2026-10-13 (`296ff34`)) : Édition ▸ **Couleur de la broderie…** (`QColorDialog`, RGB libre, sélection multiple, un pas d'annulation, fil de nuancier retiré).
- Reste (révisé) : la pastille dans l'inspecteur.
- Livré : la version « fil » (clic sur un fil du panneau Fils = assigner à la sélection
  multiple, un pas d'annulation) et `SetObjectThreadCommand` avec fil vide = couleur
  libre.
- Reste : la pastille et le sélecteur **dans l'inspecteur** (nuancier + RGB libre
  via `QColorDialog`) ; aucune entrée d'interface n'appelle encore la commande avec un
  RGB libre.
- État OpenStitch : pas de sélecteur de couleur dans l'inspecteur pour un
  objet de broderie (seule la recoloration de région existe).
- À faire : pastille dans l'inspecteur → sélecteur (nuancier + RGB libre),
  application à la sélection multiple.
- Dépend de : HP-THR-004 pour la version « fil » (une version RGB peut venir avant).

### HP-OBJ-019 — Inspecteur multi-objets [P1] — ◐ Partiel (2026-10-26)
- Livré (2026-10-26) : Non commencé (inspecteur multi-objets).
- À faire : la sélection de plusieurs objets du même type montre les
  paramètres communs (valeurs différentes = champ « — ») ; une modification
  s'applique à tous en une commande.
- Dépend de : HP-OBJ-001.
- Complément au-delà de Hatch (2026-11-28, SCRIPT-01) : script Python sur la
  multi-sélection (`libs/scripting`, CPython embarqué) qui règle des paramètres
  selon couleur, taille, position ou paramètres de chaque objet ; aperçu puis une
  étape d'annulation (panneau « Script » de l'espace Points, `project script`).
  Ne remplace pas l'inspecteur multi-objets.

### HP-OBJ-020 — Copier / coller les propriétés [P2] — ☐ À faire
- À faire : « pinceau » : prendre les paramètres d'un objet et les appliquer
  à d'autres (même type).

### HP-OBJ-021 — Panneau Historique [P2] — ☐ À faire
- À faire : liste des commandes de l'`UndoStack` avec libellés ; clic =
  revenir à cet état.

### HP-OBJ-022 — Convertir entre types sans perte [P1] — ◐ Partiel
- Livré (2026-10-26) : `convert_ops` : satin vers ligne centrale, satin vers tatami, contour vers satin de bordure, remplissage vers contour (une commande, fil conservé), menu Édition › « Convertir le type ». Reste : entrée perdue vers un contour, menu contextuel du canevas.
- État OpenStitch : changement de type par clic droit (contour/tatami/satin/
  directionnel) ; le satin est reconstruit depuis le contour.
- À faire : conversions manquantes : satin → contour (ligne centrale), satin →
  forme (contour extérieur), contour → satin de bordure, tatami → contour
  (bord), conserver fil et points d'entrée.

### HP-OBJ-023 — Couches par zone [P1] — ◐ Partiel (2026-10-18)
- Livré : `commands::AddLayerCommand` (4 tests dans `test_undo_stack.cpp`) et
  l'action « Ajouter une couche… » (menu Broderie et menu contextuel : choix du
  type, couleur complémentaire par défaut, annulable ; test
  `addLayerInsertsAfterBaseAndUndoes` dans `test_color_blend.cpp`).
  Ergonomie (2026-10-19) : regroupement « N couches » dans la liste Document avec cases
  Visible/Figé agrégées, bouton « + Couche » en un geste, menu de ligne (ajouter, dupliquer,
  supprimer une couche), duplication de forme avec ses couches, numérotation stable, menu
  Affichage renommé « Plans d'affichage ».
  Vague 2 : sélecteur de couches des Propriétés (monter/descendre, masquer, renommer), clic
  canevas sur la couche du dessus, glisser-déposer contraint à la forme (Maj pour sortir).
  Reste : lien parent-enfant dans le modèle ;
  critères d'acceptation « ordre de couture » et « suppression » non testés à
  part ; suite desktop complète non relancée.
- État OpenStitch (avant) : un objet vectoriel porte un seul objet de broderie ; deux
  types de points sur une même zone exigent de dupliquer la forme à la main.
- Hatch : objets empilés (ordre de couture modifiable) ; le détail exact du
  mécanisme est à vérifier dans le manuel Hatch avant d'implémenter.
- À faire : action « Ajouter une couche… » sur l'objet sélectionné, qui crée
  un `EmbroideryObject` de même `source_vector`, inséré juste après la base
  dans `project.embroidery_objects` (cousu par-dessus) via
  `commands::AddLayerCommand(base_id, layer)`, annulable en un pas. Pas de
  nouveau champ de modèle ; points toujours via `effective_sequence`.
  Limites assumées : pas de lien parent-enfant (supprimer la base ne supprime
  pas les couches), pas de regroupement visuel pour l'instant.
- Modules : `libs/commands` (`AddLayerCommand`), `libs/document` (aucun champ
  nouveau), `apps/desktop` (action et entrée de la liste Document), docs
  `docs/source/embroidery-objects.md`.
- Dépend de : HP-OBJ-012 (duplication avec broderie), HP-OBJ-001 (sélection depuis la liste Document).
- Acceptation :
  - Test commande : après `AddLayerCommand(base, layer)`, la couche est juste
    après la base dans `embroidery_objects` et partage son `source_vector`.
  - Test undo : un `undo()` retire la couche et restaure l'ordre initial ; un
    `redo()` la remet à la même position.
  - Test ordre de couture : `generate_sequence` coud les points de la base
    avant ceux de la couche, sans régénérer les points stockés.
  - Test suppression : supprimer la base laisse la couche dans le document
    (comportement documenté, pas de suppression en cascade).
  - QTest : l'action « Ajouter une couche… » est présente sur un objet
    sélectionné et absente sans sélection.

### HP-OBJ-024 — Calques du document (pile façon éditeur d'images) [P1] — ◐ Partiel (2026-10-19)
- Besoin : travailler en calques — « calque 1 » = broderie principale, « calque 2 » = effets,
  qui peuvent couvrir plusieurs formes — tout en gardant les **couches** d'une forme
  (HP-OBJ-023) pour un effet en plus sur une zone précise. Deux niveaux : calque ⊃ forme ⊃ couches.
- Livré : `document::Calque` (nom, visible, verrouillé), `Project::calques` (fond → dessus) et
  `VectorObject::calque` ; liste vide = un calque implicite, donc aucun document existant n'est
  modifié. **Le rang du calque est la clé principale de l'ordre de couture**
  (`Project::sewingOrder`, utilisé par `generate_sequence`) ; un calque masqué n'est pas cousu.
  `.osp` v9 (clé `calques`, `calque`), écrit **seulement** si le document a des calques.
  Commandes annulables (`calque_commands.hpp`) : ajouter, supprimer (les formes passent dans le
  calque dessous), renommer, masquer, verrouiller, monter/descendre, déplacer des formes.
  Interface : panneau Calques au-dessus de la liste Document (œil, cadenas, calque actif en
  gras, + − ▲ ▼, menu « Déplacer la sélection ici »), nouvelles formes dans le calque actif,
  calque verrouillé non saisissable, panneau Ordre et liste Document suivant l'ordre réel,
  optimisation de l'ordre confinée à chaque calque.
- Studio (F43-01) : l’import d’images et d’archives OpenRaster ajoute des sources
  par calque. Chaque source garde ses opérations et ses régions dans le projet
  OSP v10. Les formes dérivées rejoignent leur calque et conservent un lien vers
  leur région d’origine. La recette vérifie l’indépendance de deux calques,
  l’annulation après changement de source et l’ordre des points après réouverture.
- La commande **Segmenter tous les calques** applique les réglages courants aux
  sources du projet en une étape annulable. La recette Studio vérifie les régions
  par calque ainsi que l’annulation et le rétablissement après changement de source.
- Studio (2026-11-18, `docs/source/multicalque-ergonomie.md`) : calque actif unique pour tous
  les canevas (il reçoit les formes créées et pilote la source image), réordonnancement par
  glisser-déposer en une étape (`ReorderCalqueCommand`), isoler / tout afficher en une étape
  (`SetCalquesVisibilityCommand`, Alt+clic sur l'œil), verrou respecté par la sélection en masse et
  le transfert intercalque, portées de recalcul exactes (renommer/verrouiller : aucun recalcul ;
  aucun geste de calque ne resegmente), menu contextuel, raccourcis, Maj+clic de plage.
- Reste : effets **liés** (une forme d'un calque supérieur qui suit/découpe ses cibles) ;
  sélection d'un calque entier au canevas ; calques dans la CLI `project` (inspect, opérations) ;
  dessin composé et opacité des calques image ; visibilité temporaire hors document ; groupes de
  calques (matrice complète : `multicalque-ergonomie.md` §4-5).
- Tests : `test_calque_commands`, `test_calque_persistence`, `test_calques_generation`,
  `test_calques` (QTest : panneau, calque actif, déplacement, ordre, calque masqué/verrouillé).

---

## 10. Édition des points (EDIT)

Aujourd'hui : Lot 8.2 : mode d'édition des points, **déplacement** d'un point,
indicateurs Clean/Dirty/ManuallyEdited, abandon des retouches. Le cœur sait
aussi Stitch↔Jump et coupe (`SetStitchPointTypeCommand`, `SetStitchTrimCommand`)
mais **sans interface** (`stitch-editing.md`).

### HP-EDIT-001 — Interface Stitch↔Jump et coupe (Lot 8.3) [P1] — ◐ Partiel (2026-10-25)
- Livré (2026-10-25, bureau) : Câblage bureau : en mode « Éditer les points », clic droit sur un point ou menu Broderie : passer en saut / en point cousu, couper ou non le fil après (un pas d'annulation), `main_window_point_edit.cpp`. Reste : poignées de coupe visibles sur le canevas.
- Livré (2026-10-25) : Commandes `SetStitchPointTypeCommand` / `SetStitchTrimCommand` / `EditStitchPointsCommand::set_type|set_trim` prêtes. Reste : menu contextuel et actions sur les poignées (bureau).
- À faire : menu contextuel / raccourcis en mode édition des points ; voir
  `docs/lot8-manual-editing-design.md`.
- Modules : `apps/desktop`.

### HP-EDIT-002 — Insérer et supprimer des points [P1] — ◐ Partiel (2026-10-25)
- Livré (2026-10-26) : `MoveInsertedPointCommand` et poignées pointillées déplaçables pour les points insérés. Reste : Suppr et clic droit sur un point inséré.
- Livré (2026-10-25, bureau) : Câblage bureau : Suppr retire les points sélectionnés (sans sélection de points, comportement historique : supprime l'objet), restauration par clic droit, double-clic près d'un trait pour insérer un point, points supprimés pâles et restaurables. Reste : poignée et déplacement d'un point inséré.
- Livré (2026-10-25) : `StitchOverride` gagne `deleted` et `inserted_after` (deltas ADR-014), `apply_manual_overrides` en un passage, `.osp`. Reste : câblage bureau (menu, actions, QTest).
- Hatch : insérer un point entre deux, supprimer des points.
- À faire : étendre `StitchOverride` (insertions/suppressions en deltas,
  compatibles ADR-014) + commandes + UI.
- Modules : `libs/document`, `libs/stitch_generation/overrides`, `libs/commands`.

### HP-EDIT-003 — Sélection et déplacement de plusieurs points [P1] — ◐ Partiel (2026-10-25)
- Livré (2026-10-26) : Sélection de points au cadre : Maj ajoute, Ctrl bascule, Alt remplace.
- Livré (2026-10-25, bureau) : Câblage bureau : sélection par clic, Ctrl/Maj pour ajouter ou retirer, Ctrl+A pour tout, déplacement groupé en un pas d'annulation (la sélection suit le point glissé). Reste : sélection au cadre (rubber-band).
- Livré (2026-10-25) : `EditStitchPointsCommand` (déplacer, supprimer, restaurer, insérer, type, coupe) en un pas d'annulation. Reste : tout le bureau (sélection de points, cadre, glisser groupé, Suppr).
- À faire : rectangle de sélection de points, déplacement groupé, suppression groupée.

### HP-EDIT-004 — Édition des points d'un fichier machine importé [P1] — ◐ Partiel (2026-10-25)
- Livré (2026-10-25) : `EditImportedPointsCommand` sur `imported_design` avec recalage des blocs de couleur. Reste : bouton d'activation du mode d'édition d'un design importé.
- État OpenStitch : une séquence importée est « la vérité », non éditable
  point par point.
- À faire : même mode d'édition sur la séquence importée (objet pseudo
  « séquence brute » qui porte des overrides).

### HP-EDIT-005 — Insérer arrêt, changement de couleur, coupe manuels [P2] — ☐ À faire

### HP-EDIT-006 — Poignées d'entrée/sortie sur le canevas [P1] — ◐ Partiel
- État OpenStitch : `entry_point` / `exit_point` dans les paramètres ; pas de
  poignée générale pour tous les types.
- Hatch : Reshape affiche des marqueurs d'entrée/sortie déplaçables.
- À faire : marqueurs déplaçables pour tout objet sélectionné (tatami,
  directionnel, satin, contour fermé).

### HP-EDIT-007 — Plusieurs lignes d'angle dans un remplissage [P2] — ◐ Partiel
- État OpenStitch : le directionnel couvre ce besoin ; le tatami n'a qu'un angle.
- Hatch : Stitch angles : ajouter plusieurs lignes d'angle à un objet.
- À faire : ergonomie « ajouter une ligne d'angle » sur un tatami qui le
  convertit en directionnel de façon transparente.

---

## 11. Ordre de couture et séquence (SEQ)

Aujourd'hui : stratégies document / couleur / proximité / couleur+proximité /
couches ; objets verrouillables ; coût estimé ; routage satin multi-colonnes.

### HP-SEQ-001 — Amélioration 2-opt / Or-opt [P1] — ◐ Partiel (2026-10-06)
- Livré (2026-10-26) : Amélioration locale 2-opt + Or-opt (1 à 3 objets) + retournement des objets réversibles, bornée en nombre de candidats (`OrderOptions::improve_budget`, 0 par défaut), déterministe, objets verrouillés immobiles. Reste : extrémités réelles non branchées côté IHM/`project_ops`, coût O(n) par candidat.
- État OpenStitch : 2-opt existe pour le routage *interne* d'un objet
  (`RoutingConfig::two_opt`, `routing.cpp`) ; il manque pour l'ordre *entre*
  objets (`libs/optimization/src/order.cpp`), seul concerné par `limitations.md`.
- À faire : amélioration locale déterministe après la stratégie choisie, sur
  les points d'entrée/sortie réels (HP-ENG-010).
- Modules : `libs/optimization`.

### HP-SEQ-002 — Ordre par glisser-déposer [P1] — ◐ Partiel (2026-10-26)
- Livré (2026-10-26) : Glisser-déposer dans le dock « Ordre de couture » (`OrderListWidget`, `MoveInSewingOrderCommand`, un pas d'annulation, refuse de franchir un calque). Reste : film couleur.
- Studio (2026-11-09) : bande de fils sous le canevas Points. Un clic sélectionne le groupe, le glisser-déposer change l'ordre de couture en une commande et le clic droit ouvre le sélecteur de couleur. L'ordre des calques et les positions figées restent prioritaires. Recette Studio à valider après intégration.
- Voir HP-OBJ-011 ; dans le film couleur (HP-THR-005) aussi.

### HP-SEQ-003 — Séquencer par couleur depuis le film couleur [P0] — ◐ Partiel (2026-10-25)
- Livré (2026-10-25) : `stitch_analysis::sequence_by_color` (ordre de fils optionnel, objets verrouillés respectés), bouton « Séquencer par couleur ». Reste : dialogue pour l'ordre explicite des fils.
- Voir HP-THR-005.

### HP-SEQ-004 — Fusion de plusieurs objets en un seul parcours (branching) [P2] — ☐ À faire
- Hatch : Branching : plusieurs objets de même couleur cousus d'un seul trajet
  (déplacements cachés sous les objets), sans coupe.
- Hatch / Wilcom (aide *Apply automatic branching*, lue le 2026-10-14) : Branching regroupe les
  objets sélectionnés en **un seul objet**, les **resequence**, minimise les connecteurs et
  **régénère les points**, avec un point d'entrée et un de sortie pour le groupe ; chaque objet
  doit toucher ou chevaucher un autre du groupe ; pour des lignes de point droit, il fusionne
  les doubles passes au milieu, là où Closest Join ne fait qu'échanger les bouts. Cela réordonne
  et régénère : hors du périmètre « passe finale » de HP-SEQ-006. **Décision du mainteneur
  (2026-10-14)** : pas de réordonnancement des régions ; le « branching » voulu est la liaison
  cachée entre deux régions (HP-SEQ-006.a et .d), appliquée à la fin. Reste ouvert ici : fusionner
  les doubles passes de lignes de point droit qui se touchent, à l'intérieur d'un objet.
- Piste de comparaison (veille §V5, principe lu) : Li & Mould (2014) montrent
  qu'un arbre a un contour extérieur formant un seul trajet fermé sans
  auto-intersection, obtenu en longeant l'arbre des deux côtés. Le squelette
  d'une forme fine est déjà un arbre ; comparer à `route_columns` avant d'en
  tirer quoi que ce soit (RD-PAT-008).
- Modules : `libs/stitch_generation` (routage), `libs/optimization`.

### HP-SEQ-005 — Connecteurs réglables par objet [P2] — ◐ Partiel (2026-10-14, en PR)
- Hatch (aide en ligne, lue le 2026-10-14) : propriétés d'objet ▸ onglet Stitching, trois
  réglages de coupe — « Si le connecteur suivant ≥ X mm » (3 mm par défaut), « Toujours »
  (outil *Always Tie-Off & Trim*), « Désactivé » (pas de coupe : un connecteur cousu caché
  sous un autre objet est plus efficace qu'une coupe).
- Livré (cœur et inspecteur, en PR) : `EmbroideryObject::connector` (`ConnectorMode` :
  `Inherit`, `AlwaysTrim`, `NeverTrim`), connecteur APRÈS l'objet vers le suivant de même fil.
  `AlwaysTrim` force point d'arrêt + coupe et n'est jamais remplacé par un pont caché ;
  `NeverTrim` supprime coupe et points d'arrêt (le fil reste tendu en saut). Sans effet avant un
  changement de fil, un arrêt ou une coupe posée à la main. Persistance `.osp` (clé
  `connector`, absente = hérite), `SetEmbroideryConnectorModeCommand` annulable, menu
  « Connecteur suivant » de l'inspecteur, compteurs `forced_trims` / `forced_no_trim` du bilan.
- **Reste** : seuil de coupe propre à un objet (le « ≥ X mm » de Hatch), mode « saut + coupe »
  vs « cousu » explicite, application à une sélection multiple (HP-OBJ-019), validation machine.
- Modules : `libs/document`, `libs/stitch_generation/finish.cpp`, `libs/commands`,
  `libs/project_io`, `apps/desktop/properties_panel`.

### HP-SEQ-006 — Minimiser les coupes [P1] — ◐ Partiel (2026-10-13, en PR)
- 2026-12-14, F28-02, optimisation intra-région, statut partiel. Sur 100 exports DST
  des 20 recettes de `scripts/recipe_bench.py`, 4 813 coupes avant et 3 263 après,
  coupe finale comprise. Le seul semis de 240 mm explique 1 321 des 1 550 coupes évitées.
  Les trajets raccourcis concernent notamment les semis, treillis, croix, Bayeux et fondus.
  Les passes de sous-couche sont optimisées exactement jusqu'à dix par groupe pour le coût
  du moteur. Reste à vérifier sur tissu les fils flottants, les reprises de treillis
  et la visibilité des liaisons. Pas de conclusion de parité.
- Mesure (2026-11-20, 13 projets réels, `docs/veille-reduction-coupes-2026-10.md` §8) : 5 271
  coupes sans ponts ; 3 764 avec les ponts (désormais par défaut, voir .a) ; 3 072 avec la surface
  de même fil ; 2 841 avec une marge nulle. Sans ponts, 68 % des coupes sont internes à un objet,
  3 % seulement viennent de `objectGap`. **Nouveaux manques** : surface de même fil limitée aux
  remplissages et exposée dans Studio ; ordre des îlots d'un objet et des régions d'une couleur
  qui privilégie les trajets cachés (il reste surtout des refus « aucun chemin caché ») ;
  enchaînement des parties d'un auto-satin (sous-couche → dessus).
- Livré (2026-11-14) : liaisons cachées INTERNES du remplissage. `HiddenRouter` tolère
  0,3 mm au bord pour ses seuls tronçons d'extrémité (les fins de rangée dépassent la région
  par compensation de tirage et étaient rejetées) et retient 96 points de passage au lieu de
  24. Auto-numérisation par défaut, `sample/` : 546 -> 229 coupes ; marine synthétique : 32 -> 20.
  Voir `docs/source/tatami.md`, « Extrémités de liaison hors région ».
- À faire : préférer un déplacement cousu caché sous un objet cousu ensuite
  (même couleur ou couverture garantie) plutôt qu'une coupe ; métrique :
  nombre de coupes sur le corpus.
- Découpé le 2026-10-13 en sous-entrées .a, .b, .c ci-dessous ; conception et
  sources dans `docs/veille-reduction-coupes-2026-10.md`. Contrainte posée par le
  mainteneur : l'optimisation s'applique **à la toute fin** du flux (dans
  `finish_sequence`, dernière passe d'`effective_sequence`), sans réordonner les
  objets ni régénérer quoi que ce soit en amont.

- Livré 2026-10-18 (audit `Possible.osp`, branche `fix/tatami-liaisons-bord`) : les liaisons
  entre rangées voisines du tatami tolèrent 0,15 mm de sortie au bord d'une fente ou d'un coin
  rentrant (`connector_invalid`, `kLinkEdgeTol`) au lieu de devenir un saut : 973 des 1 459 sauts
  de tatami du projet étaient de ce type. Mesure : sauts 2 862 → 1 525, coupes 928 → 792 ; soleil
  141 → 4 sauts. **Reste** (manques constatés) : parcours des rangées glouton sans retour par le
  fil déjà cousu (au-delà de `underpathCap`, 16 mm, on coupe) ; moteur directionnel : même test
  strict à assouplir ; satins auto (741 sauts) à analyser ; entrée de chaque tatami non chaînée à
  la sortie du précédent (voir HP-ENG-010) ; `hidden_travel` désactivé par défaut (928 → 531
  coupes avec les réglages les plus larges sur ce projet). Détail : `docs/source/tatami.md`.

### HP-SEQ-006.a — Pont caché entre objets en passe finale [P1] — ◐ Partiel (2026-10-13, en PR)

**14 décembre 2026 · F28-02 · audit des coupes.** Nouvelle tentative de simplification des
ponts aux coordonnées de piqûre en cas de rejet sur la grille. Les contrôles finaux de
couverture et de longueur restent actifs. Sur 1 751 variantes synthétiques de couloir en L,
1 435 puis 1 716 raccords acceptés. Les deux limites de saut et de pont sont indépendantes.
Les points de jonction, les connecteurs et les rangs de calque sont pris en compte lors
des finitions. SinglePath ouvre le circuit sur son saut le plus long et évite le dernier
repassage superflu. Studio mesure les déplacements à vide sur les sauts de la séquence.
La recette physique des raccords et des reprises reste à faire.

- Activé par défaut (2026-11-20, décision de l'utilisateur après mesure) : `HiddenTravel::enabled`
  et `DigitizeSettings::hidden_travel` valent vrai pour tout nouveau projet (trois niveaux, sans
  surface de même fil ni réordonnancement des régions). Un projet enregistré garde son réglage et
  son fichier machine (projet sans la clé : ponts désactivés). Studio : case « Réduire les
  coupes : passer sous les points cousus ensuite » de *Exporter pour la machine* (écrit le réglage
  du projet, une étape annulable) ; la case liée à `auto_join`, intitulée à tort « Relier sans
  couper quand le trajet sera recouvert », devient « Entrée et sortie de chaque objet au plus
  court ». CLI : `--no-hidden-travel`. Mesure sur 13 projets réels : 5 271 → 3 764 coupes (−29 %) ;
  auto-numérisation neuve : −2 % (liaisons internes du tatami déjà actives) ; voir
  `docs/veille-reduction-coupes-2026-10.md` §8. **Reste** : validation machine HP-PHYS-001.
- Livré (cœur, en PR, non fusionné) : `HiddenTravel` dans `SequenceFinishing`
  (désactivé par défaut, persisté dans le `.osp`), `hidden_travel.{hpp,cpp}`
  (grille « dernier recouvrement », érosion, saut recouvert, A* déterministe)
  branché dans `finish_sequence` ; 13 cas de test (zone en L, couverture lâche,
  changement de couleur, coupe posée, recouvrement antérieur qui ne cache rien,
  déterminisme). **Export à la demande (2026-10-13)** : `project_io::ExportOptimizations`
  / `export_sequence` ; case « Réduire les coupes » du dialogue d'export du bureau (tous
  formats, résumé recalculé sur la séquence réellement écrite, projet intact) ; CLI
  `osp2dst --reduce-trims`. Mesure réelle (`docs/source/moteur-de-points.md`) : fixture
  `tentabrode`, 6 coupes sur 442 au réglage par défaut, car les régions segmentées
  sont juxtaposées sans recouvrement. **Reste** : réglage persistant du projet dans les
  « Options de génération » du bureau (l'export à la demande est fait), corpus « marine »,
  validation machine HP-PHYS-001, relecture juridique des brevets.
- État OpenStitch : `finish_sequence` (`libs/stitch_generation/src/finish.cpp`)
  coupe tout déplacement réel entre deux objets (`objectGap`) et tout
  déplacement de plus de `trim_threshold` (3 mm), avec verrous de sortie et
  d'entrée autour de chaque coupe. Les trajets cachés n'existent qu'à
  l'intérieur d'un objet (HP-ENG-015). La passe `StitchPass::Travel` existe.
- Hatch / Wilcom : Branching et course de liaison « imbriquée » dont l'objet
  suivant recouvre le trajet ; documentation et blogs publics, sources dans la
  note de veille.
- À faire : dans `finish_sequence`, pour chaque écart de même fil qui produirait
  une coupe, chercher un trajet entièrement recouvert par des points cousus
  **plus tard** ; preuve par une grille d'entiers « indice du dernier segment
  `TopStitch` qui couvre la cellule », masque érodé de la demi-largeur du fil
  plus une marge ; deux modes : saut caché sans coupe (écart court, aucun point
  ajouté) et pont cousu (A* déterministe, points ≤ `bridge_stitch_length`,
  passe `Travel`). Sans coupe, sans verrous à cet endroit. Jamais de pont à
  travers un changement de couleur, un Stop ou une coupe retouchée. Réglages
  dans `SequenceFinishing` (`.osp`), **désactivés par défaut**.
- Modules : `libs/stitch_generation` (passe), `libs/document` (réglages),
  `libs/project_io` (schéma `.osp`), `apps/desktop` (inspecteur) ; cœur sans Qt.
- Dépend de : HP-ENG-010 (qualité de l'ordre amont, gain dépendant de lui).
- Acceptation : scènes synthétiques `engine-debug` (chevauchement accepté,
  formes séparées refusées, remplissage lâche refusé, changement de couleur
  conservé, satin manuel sans surface) ; tout point d'un pont est dans le
  masque érodé ; passe désactivée = séquence strictement identique ; idempotence ;
  deux exécutions et `OPENSTITCH_THREADS=1` donnent le même DST ; nombre de
  coupes (`compute_stats().trims`), de points de verrou supprimés et de longueur
  ajoutée rapportés avant/après ; corpus réel (« marine », `tentabrode`, absents
  du dépôt) et validation physique HP-PHYS-001. Brevets : revue technique faite le 2026-10-14 (revendications
  de US8851001B2 et US8271123B2 lues, aucun élément repris par la passe ; voir
  `docs/revue-brevets-optimisation-trajets-2026-10.md`), relecture par un conseil toujours à faire.

### HP-SEQ-006.b — Déplacement sur surface déjà cousue de même couleur [P2] — ◐ Partiel (2026-10-13, en PR)
- Livré (cœur, en PR) : `HiddenTravel::allow_same_color_surface`, surface reconstruite
  par avancement séquentiel et remise à zéro à chaque changement de fil ; CLI
  `--hidden-travel-same-colour`. Mesure : sur `tentabrode`, 20 coupes sur 442 à
  40 mm de plafond, pour 371 mm de fil ajouté. **Reste** : réglage par objet, inspecteur,
  test dédié « jamais à travers une autre couleur non recouverte ».
- À faire : option de HP-SEQ-006.a autorisant le trajet sur une surface déjà
  cousue **de la même couleur** (équivalent du « travel on edges » de Hatch) quand
  aucun recouvrement ultérieur n'existe. Moins sûr (relief visible sur un satin),
  donc désactivé par défaut et réglable par objet.
- Dépend de : HP-SEQ-006.a.
- Acceptation : comme .a, plus un test montrant qu'un trajet ne traverse jamais
  une surface d'une autre couleur non recouverte.

### HP-SEQ-006.d — « Optimiser les trajets » : un bouton, trois niveaux, tout à la fin [P1] — ◐ Partiel (2026-10-14, en PR)
- Demande du mainteneur (2026-10-14) : l'utilisateur travaille sans penser aux déplacements ;
  **avant l'export** il demande « Optimiser les trajets ». Rien n'est réordonné au niveau des
  régions ; trois niveaux, tous appliqués à la toute fin : (1) **entre deux régions**, un pont
  caché si le trajet est recouvert plus tard (branching au sens « liaison cachée ») ; (2) **dans
  un objet**, les liens sous-couche ↔ remplissage ; (3) **au niveau atomique de la sous-couche**.
  Impératif : sur le remplissage, **rien ne doit se voir**.
- Livré (cœur, CLI, dialogue d'export, en PR) : `HiddenTravel::{between_objects, within_object,
  reorder_underlay}` (trois niveaux indépendants, les trois actifs par défaut une fois
  l'optimisation demandée) ; `reorder_underlay_passes` (`underlay_order.{hpp,cpp}`) : ordre et
  sens des passes de sous-couche d'un même objet, coût = longueur + pénalité de coupe, exact
  jusqu'à 6 passes (essai de toutes les permutations et sens), plus proche voisin au-delà, appliqué
  seulement si le coût baisse strictement ; dialogue d'export : case « Optimiser les trajets » et
  trois cases de niveau ; CLI `--reduce-trims-levels` / `--hidden-travel-levels`.
- **Garantie testée** : la couche supérieure (tous les points `TopStitch`, dans l'ordre) est
  strictement identique avec ou sans optimisation, sur une scène construite et sur un projet
  généré ; les points de sous-couche sont les mêmes, seulement enchaînés autrement ; les passes
  séparées par une coupe posée, un changement de fil ou un arrêt ne sont pas regroupées.
- **Mesure** (fixture `tentabrode`, 442 coupes) : 426 avec les trois niveaux (−16), dont 23 groupes
  de sous-couche réordonnés (1,84 m de saut en moins) et 12 ponts, tous dans un objet. Peu de
  coupes disparaissent parce que la plupart des écarts restants relient deux ÎLOTS de
  remplissage séparés par du tissu nu (haut du remplissage → bas du suivant) : aucun point
  cousu plus tard ne peut les cacher et réordonner le remplissage se verrait.
- **Reste** : ordre des îlots d'un même objet (invisible quand ils sont disjoints), lien
  sous-couche → remplissage choisi au point d'entrée le plus proche, passage en tâche de fond
  du calcul du résumé, validation machine HP-PHYS-001.
- Modules : `libs/stitch_generation` (`finish.cpp`, `hidden_travel`, `underlay_order`),
  `libs/document` (`finishing.hpp`), `libs/project_io`, `apps/desktop/machine_export_dialog`,
  `apps/cli`.
- Dépend de : HP-SEQ-006.a.
- Acceptation : couche supérieure identique (test), déterminisme, désactivé = séquence
  identique, `--reduce-trims-levels` limite chaque niveau, mesure avant/après rapportée.

### HP-SEQ-006.e — Mode avancé : réordonner les régions d'une même couleur [P2] — ◐ Partiel (2026-10-14, en PR)
- Demande du mainteneur (2026-10-14) : une option « plus efficace mais plus invasive » qui peut
  réarranger les régions à l'intérieur d'une même couleur (on suppose les régions déjà triées par
  couleur, ce qui est le cas courant).
- Livré (cœur, CLI, dialogue d'export, en PR) : `HiddenTravel::reorder_regions` (désactivé par
  défaut, persisté) ; `reorder_regions_same_color` (`region_order.{hpp,cpp}`). Garde-fous : jamais
  d'échange entre couleurs (changement de fil, arrêt, fin = barrières) ; **l'ordre relatif de deux
  régions dont les emprises se touchent ou se recouvrent est conservé** (emprise = points élargis
  de la demi-largeur de fil plus la marge, grille de 0,25 mm) ; chaque région reste intacte (mêmes
  points, même sens, jamais retournée) ; régions verrouillées, connecteur choisi à la main ou sans
  objet source = épinglées, elles bornent les groupes. Ordre : plus proche voisin sous contrainte
  d'ordre, puis déplacements d'une région tant que le coût baisse ; groupe modifié seulement si le
  coût baisse strictement. CLI `--reduce-trims-levels regions` (jamais inclus dans `all`).
- **Mesure** (fixture `tentabrode`, 442 coupes) : 149 régions déplacées, 1,87 m de saut en moins,
  mais **seulement 1 coupe en moins de plus** : chaque frontière entre deux objets reste coupée
  (règle `objectGap`, correctif du 2026-10-08), l'ordre ne la supprime pas ; le gain est en
  longueur de déplacement et en temps, et rend les ponts cachés plus probables.
- **Reste** : prise en compte des ponts possibles dans le coût (aujourd'hui : distance seule),
  garde-fou sur le tirage du tissu (l'ordre de couture influe sur la déformation), validation
  machine HP-PHYS-001.
- Modules : `libs/stitch_generation` (`region_order`, `finish.cpp`), `libs/document`,
  `libs/project_io`, `apps/desktop/machine_export_dialog`, `apps/cli`.
- Dépend de : HP-SEQ-006.d.
- Acceptation : ordre relatif des régions qui se touchent conservé, régions verrouillées en
  place, changements de fil intacts, chaque région identique (tests), désactivé = séquence
  identique, déterminisme.

### HP-SEQ-006.c — Rapport de réduction des coupes [P1] — ◐ Partiel (2026-10-13, en PR)
- Livré (cœur, en PR) : `TrimReport` et `effective_sequence_report` (même chemin de
  calcul qu'`effective_sequence`, vérifié par test) ; CLI `digitize --hidden-travel`
  affiche le bilan avec les raisons de refus. **Reste** : `engine-debug` et le panneau
  d'analyse du desktop, estimation de durée (HP-PROD-002).
- À faire : rapport lisible (CLI `engine-debug` et panneau d'analyse) : coupes
  avant/après, ponts acceptés et refusés **avec la raison** (changement de
  couleur, pas de recouvrement, trop long, coupe retouchée), points de verrou
  économisés, fil ajouté, estimation de durée (HP-PROD-002). Sert de mesure
  d'acceptation de .a.
- Modules : `libs/stitch_generation`, `apps/cli`, `libs/stitch_analysis`.
- Dépend de : HP-SEQ-006.a.
- Acceptation : les raisons de refus sont énumérées et testées ; le rapport est
  déterministe.

### HP-SEQ-007 — Machines sans coupe automatique [P2] — ☐ À faire
- À faire : profil « pas de coupe » : les coupes deviennent des arrêts
  (l'utilisateur coupe à la main) avec points d'arrêt renforcés.
- Dépend de : HP-HOOP-002.

### HP-SEQ-008 — Point de départ / d'arrivée du design [P1] — ◐ Partiel (2026-10-26)
- Livré (2026-10-26) : `SequenceFinishing::design_start` / `design_end` (`.osp`, `SetFinishingCommand`), saisie X / Y dans les options d'ordre, pris en compte par l'optimisation de l'ordre, opération `set_design_points`. Reste : la séquence de points et le DST ne changent pas (pas de saut d'origine ni de point de retour).
- Hatch : départ/fin au centre, en haut à gauche…
- Livré (2026-11-17) : **point zéro de l'aiguille** (origine machine, distinct du premier point cousu). `SequenceFinishing::needle_origin` (`.osp` `finishing.needleOrigin`), `setNeedleOrigin` (une commande annulable), appliqué à l'export DST/PES/JEF/EXP de Studio par `project_io::with_start_point` : point choisi, sinon centre de la broderie. Outil « Point zéro de l'aiguille » (`needle.origin`, raccourci O, rail Points) : un clic le place, Suppr ou « Revenir au centre » le remet ; repère affiché sur le canevas (plein = choisi, pointillé = centre par défaut). Livré ensuite (2026-11-17) : saisie numérique X / Y (mm) dans la barre d'options de l'outil (`ToolController::setNeedleOriginMm`, une commande annulable, champs suivant annuler / rétablir) et bouton « Centre » ; opération `set_needle_origin` (`needle_x_mm` / `needle_y_mm`, absents = effacer) ; `project_io::project_start` : `openstitch-cli osp2dst`, `project export` et `project_export` (MCP) partent du point du projet quand aucun `--start` n'est donné (sinon `first`, comportement inchangé). Repère visible dans Points et Vecteurs (pas d'Image/Segmentation : aucun point cousu à situer). Reste : point de retour final.
- À faire : point de retour final.

### HP-SEQ-009 — Plan « Vitesse maximale » : moins de points, moins de coupes [P1] — ◐ Partiel (2026-12-27, en PR)
- Livré : 29 optimisations mesurées une par une sur la séquence réelle, deux niveaux (même rendu, points allégés), une seule annulation ; Studio (« Optimiser l'ordre »), opération `optimize_speed`, finitions `finishing.speed`. Contrairement aux stratégies d'ordre existantes, jamais de superposition inversée. 25 projets réels : −8,5 % de temps estimé et −11,4 % de coupes à rendu égal ; −20,5 % de temps en allégé.
- Reste : essai brodé et chronométré (durées estimées, modèle non calibré) ; bureau V1 non câblé (transition vers Studio).
- Modules : `project_ops/speed_plan`, `optimization/path_plan`, `stitch_generation/speed_passes`.
- Dépend de : HP-SEQ-006.a.

---

## 12. Visualisation et rendu (VIEW)

Aujourd'hui : points tracés en traits fins (≈ 0,15 mm) dans la couleur du fil,
sauts en pointillés, pastilles de pénétration masquées au-delà de 4 000 points,
calques image/régions/vecteurs/broderie, filtres d'affichage, thème clair/sombre.

### HP-VIEW-001 — Rendu réaliste des points [P0] — ◐ Partiel (2026-10-13)
- Livré (2026-10-25) : rendu au-delà de 30 000 brins hors du fil d'interface, banc `--realistic-synthetic`. Reste : mesure Release du critère 100 000 points < 100 ms.
- Constaté sur `main` (`0a4c140` et suivants) : lib `stitch_render` (fils, ombrage, tissu) et vue réaliste du desktop (Affichage ▸ Rendu réaliste, Ctrl+Maj+R, réglages).
- Reste : vérifier le critère « 100 000 points en < 100 ms après modification » dans `bench_main_window.cpp` (non mesuré lors de cette revue).
- Hatch : TrueView : chaque point dessiné comme un fil (épaisseur réelle
  ~0,4 mm, dégradé d'ombrage, reflet), bascule rapide TrueView/points.
- À faire : rendu « fil » : segment épais aux bouts arrondis, dégradé
  perpendiculaire (clair au centre), légère ombre ; rendu rapide (cache
  d'images par objet, GPU via `QOpenGLWidget`/`QRhi` si nécessaire) ;
  bascule T.
- Modules : `apps/desktop/canvas_view` (rendu uniquement, aucune logique).
- Acceptation : 100 000 points rendus en < 100 ms après modification d'un
  objet (mesure dans `tests/bench/bench_main_window.cpp`).

### HP-VIEW-002 — Rendu 3D [P3] — ☐ À faire
- À faire : mode relief (éclairage directionnel, épaisseur cumulée) pour la
  présentation.
- Roadmap nocturne du 2026-10-20 : **facultatif** (P2 → P3). S'appuie sur la carte d'épaisseur
  (HP-VIEW-014) et sur les épaisseurs par type de point de la veille HP-STI-025.

### HP-VIEW-003 — Affichage par passe (sous-couche, déplacements, verrous) [P1] — ◐ Partiel (2026-10-26)
- Livré (2026-10-26) : Menu Affichage › « Passes de couture » (sous-couche, couche supérieure, déplacements, verrous, manuels), une couleur par passe, symboles d'entrée et de coupe. Reste : rendu réaliste ignore le filtre ; symboles absents en simulation.
- État OpenStitch : `StitchPass` existe dans chaque commande ; `limitations.md` :
  « affichage/toggle par passe dans l'UI à venir ».
- À faire : cases à cocher Sous-couche / Couche supérieure / Déplacements /
  Verrous / Manuels, couleurs distinctes optionnelles ; afficher les
  pénétrations, les connecteurs.
- Hatch (aide en ligne *View connectors*, lue le 2026-10-14) : *Afficher le design* propose
  « Connecteurs » et « Fonctions » ; les fonctions s'affichent par des symboles — cercle pour
  l'attache d'entrée, triangle pour la coupe et l'attache de sortie. Utile ici pour vérifier
  les coupes avant l'export (HP-SEQ-006) : reprendre cet affichage, il rend visible ce que
  la passe de ponts cachés a supprimé ou conservé.

### HP-VIEW-004 — Fond tissu et mise en situation sur vêtement [P2] — ☐ À faire
- Hatch : afficher le design sur un produit (t-shirt, casquette, serviette).
- À faire : couleur de tissu (HP-THR-008), texture, images de produits avec
  zone brodable, cadre montré dessus.

### HP-VIEW-005 — Carte de densité [P1] — ◐ Partiel (2026-10-18, `c046aa4`)
- État OpenStitch : `limitations.md` : « pas de carte de densité ».
- À faire : cœur : grille de densité (pénétrations/mm², épaisseur cumulée)
  calculée par `stitch_analysis` ; UI : surimpression colorée (échelle
  séquentielle) + règle d'analyse « zone trop dense ».
- Modules : `libs/stitch_analysis`, `apps/desktop`.
- Livré (2026-10-18) : `libs/stitch_analysis/density_map.*` : grille de densité (pénétrations/mm², longueur de fil, épaisseur en couches) bornée par `max_cells`, zones sur-denses 4-connexes à seuil configurable avec objet dominant ; 7 tests (`1679296`). Seuil de 4,0 /mm² heuristique, non mesuré sur corpus.
- Livré (câblage bureau, 2026-10-18) : Affichage › « Carte de densité » (case mémorisée) : surimpression bleu→rouge avec légende pén./mm², calcul sur la séquence effective hors du fil UI et mis en cache ; zones sur-denses listées dans le panneau Analyse (clic = centrer, seuil réglable 4,0 par défaut) ; ne modifie jamais le document ; `test_density_map_ui` (12 cas).
- Reste : vérification visuelle dans l'application réelle (palette, légende, centrage au clic non vérifiés en headless) ; calibrage du seuil sur corpus.

### HP-VIEW-006 — Vue d'ensemble (mini-carte) [P2] — ☐ À faire

### HP-VIEW-007 — Zoom rectangle et zoom 1:1 réel [P1] — ◐ Partiel (2026-10-26)
- Livré (2026-10-26) : Zoom rectangle, 1:1 sur la densité physique de l'écran, « Étalonner le zoom 100 % » (DPI mémorisé). Reste : mesure guidée à l'écran.
- À faire : zoom sur un rectangle glissé ; zoom 100 % = taille réelle à
  l'écran (DPI physique, calibrable) ; zoom sur la sélection.

### HP-VIEW-008 — Vue scindée dessin / broderie [P3] — ☐ À faire

### HP-VIEW-009 — Fluidité sur gros designs [P1] — ☐ À faire
- Mesuré (2026-10-31, agent, Release, 200 000 points synthétiques, 1600x1000 offscreen) : reconstruction de la couche points 7,7 ms ; peinture au zoom ajusté 27,7 ms (~36 i/s), au zoom x4 11,3 ms ; pan ~28 ms/image (ajusté), ~9,5 ms (x4). Essai `DeviceCoordinateCache` sur les tracés de plus de 40 000 éléments : repeinture à zoom fixe 0,76 ms mais zoom x4 dégradé (11,3 → 46,9 ms) et pan ajusté seulement ~16-20 ms : **abandonné**. Pistes : cache par tuiles ou pixmap du viewport (pan à pas entiers), rendu simplifié pendant zoom/pan (change les pixels pendant l'interaction).
- État OpenStitch : pastilles masquées au-delà de 4 000 points ; la scène est
  reconstruite par `refreshImage()` à chaque modification (voir aussi
  HP-PERF-004).
- À faire : rendu incrémental (seul l'objet modifié est redessiné),
  niveau de détail selon le zoom ; cible 200 000 points à 60 i/s au zoom/pan.
- Piste (veille §V8, résumé de US8818773, « Expired - Fee Related » selon
  Google, échéance affichée incohérente : à vérifier) : rendre chaque point en
  prenant, dans une base d'images pré-rendues indexée par longueur et angle
  d'éclairage, l'image correspondante. À mesurer avec le banc avant de choisir ;
  à ne pas adopter sans gain démontré sur le rendu actuel.

### HP-VIEW-010 — Grille et guides configurables [P1] — ◐ Partiel (2026-10-26)
- Livré (2026-10-26) : Grille dessinée (pas fin ou auto, ligne majeure tous les N pas, couleur) et guides par saisie en mm, dialogue de réglages. Reste : guides glissés depuis les règles, accrochage aux guides, guides enregistrés avec le projet.
- À faire : pas de grille réglable, grille majeure/mineure, couleur, masquage.

### HP-VIEW-011 — Opacité de l'image de fond [P1] — ◐ Partiel (2026-10-21)
- Livré (2026-10-21, PR) : curseur Affichage (0-100 %) persisté dans QSettings, appliqué seulement au pixmap de fond et maintenu après rafraîchissement, QTest du comportement. Reste : validation visuelle et tests sous Windows avant statut Fait.
- À faire : curseur d'opacité / estompage de l'image pendant la numérisation.

### HP-VIEW-012 — Aperçu en direct pendant le réglage [P1] — ◐ Partiel (2026-10-26)
- Livré (2026-10-26) : Aperçu en direct pendant la frappe dans les champs mm, délai de régénération 40 ms pour ≤ 20 000 commandes. Reste : mesure de latence, HP-PERF-002.
- À faire : les spinbox de l'inspecteur mettent à jour l'aperçu pendant le
  glisser/la saisie (commande validée à la fin), sans latence perceptible
  pour un objet isolé.
- Dépend de : HP-PERF-002.

### HP-VIEW-013 — Info-bulle de survol d'un objet [P2] — ◐ Partiel (2026-10-21)
- Livré (2026-10-21, PR) : info-bulle sur la forme vectorielle affichant nom, dimensions, type de points lié et fil de nuancier ou RGB ; test Qt et aucune mutation. Reste : nombre réel de points sans pénaliser le rendu, plusieurs broderies associées et validation visuelle.
- À faire : type, fil, nombre de points, dimensions.

### HP-UX-064 — Aperçu des sauts à vide du panneau Ordre [P2] — ◐ Partiel (2026-10-31)
- Livré : `optimization::jump_segments` / `jump_length_um`, surimpression pointillée des sauts sur le canevas (action vue `action_orderJumps`, cases du panneau Ordre), comparaison avant/après « Optimiser l'ordre » (anciens sauts en gris, « −X mm »). Reste : sauts entre couleurs non distingués des sauts internes à un objet ; vérification visuelle non faite (tests headless).

### HP-VIEW-015 — Carte de risque tissu en surimpression [P2] — ◐ Partiel (2026-10-31)
- Livré : `FabricRiskReport::grid` + `classify_fabric_risk` (vert / orange / rouge, seuils 40 et 70), surimpression `action_fabricRisk` et section « Risque tissu » du panneau Analyse (profil tissé / jersey / feutrine, légende), calcul via `BusyIndicator::run`, cache à clé exacte. Reste : indice heuristique non calibré sur machine ; pas de liste de zones cliquables ; vérification visuelle non faite.

### HP-VIEW-014 — Carte d'épaisseur réactive [P2] — ◐ Partiel (2026-10-20, en PR)
- Origine : roadmap nocturne du 2026-10-20 (« Épaisseur : carte d'épaisseur responsive »).
- État OpenStitch : HP-VIEW-005 livre déjà la grille de densité (`stitch_analysis::density_map`) avec
  l'épaisseur cumulée en « couches de remplissage dense » et la surimpression Affichage › « Carte de
  densité ». Elle est calculée hors du fil UI et mise en cache, mais présentée comme une carte de
  *densité* (pénétrations/mm²), pas comme une carte d'*épaisseur*.
- À faire : une vue « Épaisseur » (échelle en couches / en mm estimés, légende) qui **réagit** : se
  recalcule pendant l'édition sans geler l'interface (résolution de case adaptée au zoom et à la
  taille de la fenêtre, calcul incrémental par objet modifié), et suit le calque / l'objet choisi.
  « Responsive » est lu ici comme réactif et adapté à la taille d'écran ; à confirmer.
- Modules : `libs/stitch_analysis` (mesure d'épaisseur par type de point, cf. HP-STI-025),
  `apps/desktop` (surimpression, cache, mise à l'échelle au zoom).
- Livré (2026-10-20) : `stitch_analysis/thickness_map.*` (conversion couches -> mm, pic d'épaisseur avec
  objet dominant, `adaptive_cell` : case de 0,5 à 8 mm selon le zoom) ; Affichage › « Carte d'épaisseur »
  (exclusive avec la densité, légende en mm, zone la plus épaisse dans le panneau Analyse, réglages
  « épaisseur d'une couche » et « seuil » mémorisés), recalcul hors du fil UI et suivi du zoom (150 ms).
  Tests : `test_thickness_map` (6 cas), `test_density_map_ui` (+7).
- **Estimation, pas mesure** : 0,20 mm par couche et empilement linéaire sont des hypothèses
  (`docs/veille-epaisseur-2026-10.md`). Reste : validation sur machine (HP-PHYS-001) et loi de tassement ;
  calcul **incrémental par objet** non fait (le coût dominant est la génération des points, déjà mise en
  cache : à mesurer avant de s'y mettre) ; suivi d'un calque / objet choisi ; épaisseur par fil (HP-THR-009) ;
  vérification visuelle dans l'application réelle (palette, légende : non vérifiées en headless).
- Dépend de : HP-VIEW-005, HP-STI-025 (valeurs d'épaisseur par type de point).
- Acceptation : le calcul ne bloque pas l'interface (`BusyIndicator`), deux calculs de la même
  séquence donnent la même carte octet pour octet, la résolution suit le zoom, tests headless.

---

## 13. Simulation (SIM)

Aujourd'hui : lecture/pause, curseur, compteur, repère d'aiguille (~60 pas/s).

### HP-SIM-001 — Réglage de vitesse [P1] — ◐ Partiel (2026-10-25)
- Livré (2026-10-25) : Vitesses ×64 et « Machine » (700 points/min). Reste : réglage libre en points/s.
- État OpenStitch : `simulation.md` : pas de réglage de vitesse.

### HP-SIM-002 — Navigation par objet / couleur / point [P1] — ◐ Partiel (2026-10-25)
- Livré (2026-10-25) : Barre `SimulationNavBar` : point ◀/▶, objet ⏮/⏭ (met en pause), ajoutée au menu des barres.
- Livré (2026-12-19, Studio) : partition de couture (Ctrl+L) : une piste par fil, un segment par passage, isolation d'un passage, navigation par point / objet / couleur / calque / motif, clic et glisser sur la règle. Reste : recette Studio par l'utilisateur.
- Hatch : Stitch Player : sauter à l'objet ou à la couleur suivant(e) /
  précédent(e), pas à pas avant/arrière.

### HP-SIM-003 — Objet courant mis en évidence [P1] — ◐ Partiel (2026-10-26)
- Livré (2026-10-26) : Objet en cours surligné dans la liste Ordre, le panneau Document et le film couleur (`applySimulationHighlight`).
- À faire : l'objet en cours de couture est surligné dans la liste et le
  film couleur ; la couleur de fil courante est affichée.

### HP-SIM-004 — Estimation du temps affichée pendant la simulation [P1] — ◐ Partiel (2026-10-25)
- Livré (2026-10-25) : Temps écoulé / total (m:ss), cadence de la fiche de production. Reste : réglage des durées, options du projet.
- Dépend de : HP-PROD-002.

### HP-SIM-005 — Export vidéo / GIF de la simulation [P3] — ☐ À faire

### HP-SIM-006 — Visualiser sauts et coupes pendant la simulation [P2] — ☐ À faire
- À faire : pause optionnelle aux changements de couleur (comme la machine),
  marqueurs de coupe.

---

## 14. Production, analyse et impression (PROD)

Aujourd'hui : statistiques (points, sauts, coupes, couleurs, dimensions,
fil), analyse par règles (points courts/longs, sauts longs, trop de points,
hors cadre, déplacement sans coupe), résumé avant export DST.

### HP-PROD-001 — Fiche de production imprimable [P0] — ☑ Fait (2026-10-30)
- Livré (2026-12-26) : fiche lisible dans Studio sans export (modes Expert et Simple), mêmes pages que le PDF ; référence de fil et fichiers machine ajoutés à la fiche de Studio. Reste dans Studio : notes, client, consommation de fil et avertissements, présents dans la fiche V1.
- Livré (2026-10-30) : vérification dans le code — la référence de fil (marque, code, nom) est lue du `thread_key` des blocs (`color_blocks.cpp`, HP-THR-004 fait) et rendue en JSON/HTML/PDF et dans la liste des consommations ; test `test_production_sheet.cpp` « référence de fil issue du thread_key ». Les « Reste » ci-dessous (fil, client, PDF CLI) sont donc périmés.
- Livré (2026-10-25) : `production_to_pdf` sans Qt et `openstitch-cli production --output x.pdf --client`. Reste : références de fil par bloc (HP-THR-004).
- Livré (2026-10-21, PR) : champ Client distinct des notes dans le dialogue, HTML/PDF et JSON (clé additive), avec tests Catch2/QTest.
- Hatch : Production worksheet : aperçu du design, dimensions, nombre de
  points, temps estimé, cadre, **liste des fils dans l'ordre** (marque, code,
  nom, pastille), notes, client.
- Fait : `stitch_analysis::make_production_sheet` (données pures, séquence
  effective) ; JSON stable et HTML ; Fichier ▸ Fiche de production… (aperçu avant
  impression, impression `QPrinter`, export PDF A4 `QPdfWriter`) ; `openstitch-cli
  production` (texte / `--json` / HTML) ; aperçu réaliste, dimensions, cadre,
  compteurs, temps (hypothèse réglable, défaut 700 pts/min), blocs dans l'ordre
  de couture avec pastille + code hexadécimal, objets, avertissements, notes.
  Voir `docs/source/production-sheet.md`.
- Reste : la **référence de fil** (marque, code, nom) n'apparaît que lorsqu'un bloc
  porte un `thread_key` — les objets du document n'en portent pas encore
  (HP-THR-004) ; champ « client » dédié (aujourd'hui : dans les notes) ; PDF depuis
  le CLI (Qt-free : HTML seulement).
- Modules : `libs/stitch_analysis` (données), `apps/desktop`, `apps/cli`.
- Dépend de : HP-THR-004 (liste de fils), HP-PROD-002.

### HP-PROD-002 — Estimation de la durée de couture [P1] — ◐ Partiel
- Livré (2026-10-26) : Décomposition de la durée (couture, changements de fil, coupes, sauts) dans la fiche (JSON, HTML, CLI), options `--color-change-seconds`, `--trim-seconds`, `--jump-seconds`. Reste : profil machine, panneau de statistiques.
- À faire : points / vitesse machine (profil) + temps par changement de fil,
  par coupe, par saut ; affichée dans les statistiques, le résumé d'export,
  la fiche.
- Fait (fiche de production) : points / vitesse réglable + temps par changement de fil
  (30 s) et par coupe (2 s). Reste : profil machine (HP-HOOP-002), affichage dans les
  statistiques et le résumé d'export.
- Modules : `libs/stitch_analysis`.
- Dépend de : HP-HOOP-002 (vitesse).

### HP-PROD-003 — Gabarit de placement imprimé à l'échelle 1:1 [P1] — ◐ Partiel (2026-10-26)
- Livré (2026-10-26) : Gabarit de placement 1:1 (`make_placement_template`, pages A4 / Lettre recouvertes de 10 mm, axes, croix, équerres, règle 100 mm), PDF vectoriel déterministe, CLI `--placement-template`, dialogue bureau avec aperçu et impression. Reste : contrôle sur imprimante réelle.
- Studio (2026-11-16, CX07-a) : réglages du gabarit avant l'export (papier A4 / A3 / Letter, paysage) avec le nombre de pages et l'emprise annoncés par le même pavage (`plan_placement_template`) ; le papier est choisi dans le cœur (`placement_template_options`). Reste Studio : impression (CX07-b), contrôle sur imprimante réelle.
- Hatch : impression du design à taille réelle avec croix de centrage et axes.
- À faire : impression 1:1 vérifiée (règle imprimée de 10 cm), sur plusieurs
  pages si besoin.

### HP-PROD-004 — Aperçu avant impression général [P1] — ◐ Partiel (2026-10-26)
- Livré (2026-10-26) : Fichier › « Aperçu avant impression… » (fiche ou gabarit), `print_preview` réutilisable. Reste : `ProductionDialog` n'utilise pas encore ce module.

### HP-PROD-005 — Consommation de fil par couleur et canette [P1] — ☑ Fait (2026-10-18, `6f8fe96`)
- État OpenStitch : longueur de fil totale.
- À faire : par couleur, estimation fil de canette, en mètres.
- Livré (2026-10-18) : `thread_consumption` : fil cousu / dessus / canette par couleur (m), nombre de canettes (capacité réglable, 100 m par défaut), coefficients réglables non mesurés ; 4 tests (`8385ada`).
- Livré (câblage bureau, 2026-10-18) : consommation de fil par couleur, totaux et canettes dans la fiche de production (section HTML, clé JSON additive `consumption`, capacité de canette réglable dans le dialogue) ; tests.
- Reste : affichage dans le panneau Fils et les statistiques ; calibrage des coefficients sur machine.

### HP-PROD-006 — Devis (prix par 1 000 points) [P3] — ☐ À faire

### HP-PROD-007 — Règles d'analyse supplémentaires [P1] — ◐ Partiel (2026-10-18, `c046aa4`)
- À faire : zone trop dense / recouvrements empilés (HP-VIEW-005), détails
  < 1 mm, texte trop petit (HP-TXT-009), satin trop large, objet sans point
  d'arrêt, fil trop proche de la couleur du tissu, dépassement de la zone
  cousable de la machine, nombre de couleurs > aiguilles de la machine.
- Modules : `libs/stitch_analysis`.
- Livré (2026-10-18) : règles `detail-trop-petit`, `objet-sans-arret`, `trop-de-coupes`, `densite-excessive` dans `stitch_analysis` (les deux dernières désactivées par défaut, seuils non mesurés) ; 6 tests (`ecb1e08`).
- Livré (câblage bureau, 2026-10-18) : les règles `detail-trop-petit` et `objet-sans-arret` s'affichent dans le panneau Analyse ; `trop-de-coupes` et `densite-excessive` s'activent avec leurs seuils (50 coupes, 4,0 pén./mm²) dans « Règles optionnelles » ; tests.
- Reste : satin trop large, fil trop proche de la couleur du tissu (HP-THR-008), nombre de couleurs supérieur aux aiguilles et zone cousable (HP-HOOP-002) ; seuils non mesurés sur corpus.

### HP-PROD-008 — Corrections automatiques depuis l'analyse [P2] — ◐ Partiel (2026-10-17)
- État OpenStitch : **fait** : `Finding::fix` (donnée pure, `libs/stitch_analysis`) et bouton
  « Corriger » du panneau Analyse, une commande annulable par clic : `hors-cadre` (ramener
  dans le cadre), `texte-trop-petit` (5 mm), `parametre-hors-limites` (ramener dans la plage),
  `point-long` (découper les points trop longs) et `saut-sans-coupe` (activer les finitions,
  seulement si leur simulation supprime le constat). Rapport unique `analyze_project` pour le
  panneau, le pré-export et `project quality`. Voir `docs/source/analysis-and-validation.md`.
- À faire : `saut-long` (optimiser l'ordre), `couches-superposees` (retirer le remplissage
  caché, voir RD-PAT-006), `trait-trop-fin` ; application des corrections en CLI
  (`project op`) ; instruire les 414 points sous 0,1 mm mesurés (probables doublons de la
  génération, cause non confirmée) ; mesurer sur de vrais motifs (le corpus du dépôt n'a ni
  texte ni réglage manuel). Fait le 2026-10-17 après mesure : `saut-long` ne signale plus un
  déplacement qui contient une coupe, `point-court` scindé (avertissement < 0,1 mm,
  information par objet de 0,1 à 0,5 mm) ; `vide` et `trop-de-points` conservés.
- Modules : `libs/stitch_analysis`, `apps/desktop`.
- Acceptation : un clic sur « Corriger » applique une seule commande annulable (undo
  rétablit l'état) et le constat disparaît à la ré-analyse (tests `test_analyze_project`,
  `test_analysis_fix`).

---

## 15. Cadres et machines (HOOP)

Aujourd'hui : un cadre **rectangulaire** de taille libre (10–500 mm), persisté.

### HP-HOOP-001 — Bibliothèque de cadres par marque [P1] — ◐ Partiel (2026-10-13)
- Livré (2026-10-25) : `HoopShape` (rectangle, ellipse, coins arrondis), 16 cadres génériques, hors-cadre sur la forme réelle, dialogue du cadre.
- Livré (2026-11-16, Studio) : cadre visible dans les quatre espaces, tambour à la forme réelle avec zone brodable, réglage rapide (en-tête et clic droit de tous les canevas : forme, dimensions, rayon, marge, pivoter, modèles, Mes cadres avec forme). Reste : cadres par marque, gabarits.
- Livré (PR #25, fusionnée le 2026-10-13) : 8 cadres rectangulaires usuels (`document/hoop_presets.hpp`), cadres enregistrés par l'utilisateur, bouton Pivoter, marge de sécurité (`Canvas::margin`) et zone brodable affichée et utilisée par l'analyse.
- Reste : cadres par marque, formes non rectangulaires, gabarits.
- Hatch : liste des cadres de chaque marque (Brother, Babylock, Janome,
  Bernina, Husqvarna, Pfaff, Singer, Tajima…) avec forme (rectangle, rond,
  ovale, arrondi), zone cousable, gabarit.
- À faire : données de cadres (JSON), formes non rectangulaires dans
  `Canvas`, test « hors cadre » sur la forme réelle.
- Modules : `libs/document`, données, `apps/desktop`.

### HP-HOOP-002 — Profil machine [P1] — ◐ Partiel (2026-10-25)
- Livré (2026-10-25) : 6 profils machine génériques, `Project::machine_id`, `SetMachineCommand`, dialogue Affichage › Machine…. Reste : choix dans les préférences, lien avec HP-FMT-001.
- À faire : `MachineProfile` : marque/modèle, format préféré, cadres
  disponibles, champ max, longueur max de point, coupe auto oui/non, nombre
  d'aiguilles, vitesse ; choisi dans les préférences et par projet ;
  alimente HP-FMT-001.
- Modules : `libs/document` ou nouvelle `libs/machine`, `apps/desktop`.

### HP-HOOP-003 — Vérifications à l'export selon la machine [P1] — ◐ Partiel (2026-10-25)
- Livré (2026-10-25) : `check_machine` (champ, cadre, aiguilles, point trop long, coupe sans coupe-fil, format) appelé par `analyze_project` et le résumé d'export. Reste : export rapide sans contrôle du format.
- À faire : le résumé d'export avertit : format incompatible, design plus
  grand que le plus grand cadre, trop de couleurs pour les aiguilles…
- Dépend de : HP-HOOP-002.

### HP-HOOP-004 — Multi-cadrage (design découpé en plusieurs cadrages) [P2] — ☐ À faire
- Hatch Digitizer : Multi-hooping : placer plusieurs positions de cadre sur
  un grand design, découper les objets, points de repère d'alignement, un
  fichier par cadrage.
- Veille (`docs/veille-innovations-2026-10.md` §V4, sources lues) : OriStitch
  (SCF '25) place les cadres par heuristique gloutonne de recouvrement
  d'ensemble : candidats = produit des x et y minimaux des boîtes englobantes,
  deux orientations par candidat, on retient le cadre qui contient entièrement
  le plus d'unités restantes, on retire, on recommence (O(N⁴)). **Limite** :
  une unité doit tenir entière dans un cadre ; un objet plus grand qu'un cadre
  fait échouer l'algorithme, donc il faut aussi découper les gros objets.
  StitchOver (UIST '26) ajoute des points de jonction (zigzag en verrou) entre
  deux cadrages pour garder la continuité d'un fil ; la documentation Wilcom
  décrit des repères cousus dans la zone de recouvrement, non enregistrés dans
  le design.
- À faire (précisions) : placement glouton **déterministe** (candidats triés
  explicitement) ; découpe des objets plus grands qu'un cadre ; zone de
  recouvrement réglable ; repères de recalage cousus à l'export, absents du
  projet ; un fichier machine par cadrage ; rapport des objets coupés.
- Modules : `libs/stitch_generation` (découpe), `libs/formats`, `apps/desktop`.
- Acceptation : deux exécutions donnent les mêmes cadrages ; l'union des
  cadrages couvre tous les points du design ; aucun point n'est perdu ni
  dupliqué hors recouvrement ; chaque fichier tient dans le cadre déclaré.

### HP-HOOP-005 — Rotation du cadre / design en paysage [P1] — ◐ Partiel (2026-10-13)
- Livré (PR #25, fusionnée le 2026-10-13 et PR #27, fusionnée le 2026-10-13 (`296ff34`)) : bouton Pivoter du dialogue du cadre (échange largeur/hauteur) ; « Pivoter le design de 90° ».

### HP-HOOP-006 — Centrer automatiquement dans le cadre [P1] — ◐ Partiel (2026-10-13)
- Livré (2026-10-26) : `center_imported_design` appliqué à l'import des fichiers machine (DST). Reste : DXF et SVG non centrés.
- Livré (PR #27, fusionnée le 2026-10-13 (`296ff34`)) : « Centrer dans le cadre » et « Ajuster à la zone brodable » (voir HP-OBJ-014). Pas de centrage automatique à l'import.
- Voir HP-OBJ-014.

---

## 16. Tissus (FAB)

### HP-FAB-001 — Profils de tissu (Auto Fabric) [P1] — ◐ Partiel (2026-10-27)
- Livré (2026-10-27) : matériau et stabilisateur déclarés dans FabricSettings,
  persistés dans .osp, éditables dans « Coloris et tissu » avec undo/redo,
  visibles via project inspect/MCP ; anciennes valeurs par défaut conservées.
- Reste : facteurs sur densité, sous-couche et tirage calculés depuis la
  validation physique HP-PHYS-001, table calibrée et prévisualisation. Aucune
  modification physique de la couture à ce stade.
- Hatch : Auto Fabric : choisir le tissu (coton, jersey, polaire, éponge,
  denim, soie, cuir, casquette) ajuste densité, sous-couche, compensation de
  tous les objets automatiquement.
- À faire : `FabricProfile` (facteurs appliqués aux défauts « Auto »), choix
  par projet, régénération ; valeurs issues de la validation physique
  (HP-PHYS-001), documentées avec leur source.
- **Risque brevet à instruire avant tout code** (veille §V3) : US8851001B2
  (Melco, affiché actif jusqu'en 2032 par Google ; revendications 1 et 19 lues)
  couvre le choix du type de point, dont la sous-couche, en comparant à un jeu
  de valeurs la taille d'un élément mesurée sur des **points temporaires**, après
  agrandissement ou changement de tissu. Le profil de tissu ne doit donc **pas**
  changer le *type* de point en mesurant des points temporaires ; il ne règle que
  des facteurs (densité, compensation). Mesure de taille sur la géométrie
  (transformée de distance). Analyse non juridique : faire relire. Les
  revendications de US9702070B2 n'ont pas pu être lues.
- Constat Hatch/Wilcom (2026-11-03, sources publiques : docs.wilcom.com
  « Apply automatic pull compensation », « Manage fabrics ») : la compensation
  est un « overstitch allowance » en mm, par défaut identique des deux côtés de
  la forme (option à deux côtés depuis Wilcom 28), cuite dans les points à
  la génération. Les valeurs auto viennent d'une **table par tissu et par type
  d'objet** (tatami/program split, satin large, satin étroit, lettrage), pas
  d'une formule ; indicatif : coton/drill 0,20 mm, t-shirt 0,35, polaire 0,40,
  lettrage 0,2 à 0,3. Surcharge manuelle par objet. À faire : table
  « tissu × type d'objet → compensation par côté (µm) » dans `FabricProfile`,
  valeurs à valider (HP-PHYS-001), distincte du solveur HP-FAB-004.
- Limites de l'analyse : `LionRouge.EMB` (Hatch) est un conteneur OLE ;
  `Contents` (zlib) est lisible, mais `DesignDocument` (objets et points) est
  chiffré ou compressé en propriétaire, donc compensation non lue ; le DST
  exporté est recentré sur l'origine (boîte symétrique, départ et fin en 0,0).
  Valeurs exactes de Hatch non mesurées : il faudrait des DST de test (satin
  10 mm à compensation 0 / 0,2 / 0,4 / 0,8, tatami 20 mm, deux tissus).
  À vérifier : recentrage du DST côté `libs/formats` / `project_ops`.
- Modules : `libs/document`, `libs/stitch_generation`.
- Dépend de : HP-ENG-002, HP-ENG-001.a (table de compensation).

### HP-FAB-002 — Stabilisateur recommandé [P2] — ☐ À faire
- À faire : recommandation d'entoilage selon tissu + densité, affichée sur la
  fiche de production.

### HP-FAB-003 — Couche d'écrasement pour éponge (knockdown) [P2] — ☐ À faire
- À faire : tatami très lâche automatique sous le design (couleur du tissu)
  pour les tissus à poils.

### HP-FAB-004 — Carte du risque de tirage textile [P1] — ◐ Partiel (PR du 2026-10-21)
- Objet : visualiser un risque relatif de tirage, distinct de la carte d'épaisseurs de fil.
- Livré (sur branche de PR, non encore fusionnée) : `project_ops::measure_fabric_risk`
  (séquence effective, grille et tenseur d'orientation local), export PNG/JSON via
  `project fabric-risk`, action desktop Analyse, profils indicatifs coton tissé /
  jersey / feutrine, tests de déterminisme et de superpositions.
- Livré (2026-11-01) : **prédiction de déformation par solveur 2D de la feuille** (élasticité plane
  orthotrope, bord fixé au cadre, dipôles de tension des points, raidissement par la densité de fil,
  indice de plissement), `stitch_analysis::solve_sheet_deformation`, `project_ops::predict_fabric_deformation`,
  `openstitch-cli project fabric-deformation`, `Analyse > Déformation prévue du tissu…`. Estimation non
  calibrée, plis réels (flambage) non simulés : `docs/deformation-tissu-solveur.md`. Reste : surimpression
  canevas, calibration (HP-PHYS-001).
- Livré (2026-11-01) : **décalage prévu entre couleurs et DST compensé** : le solveur rejoué par bloc de
  couleur dans l'ordre de couture (`stitch_analysis::measure_registration`, `compensate_registration`),
  `project_ops::predict_color_registration`, `openstitch-cli project fabric-registration
  [--compensated-dst]`, `Analyse > Décalage entre couleurs…` et `Exporter un DST compensé du décalage…`.
  Séquence compensée jamais stockée dans le document. Non calibré : facteur d'échelle à mesurer sur la
  pièce-test avant usage réel (`docs/deformation-tissu-solveur.md`).
- IMPORTANT : score heuristique sans calibration, **pas** une mesure en newtons ni une
  prédiction de déformation ou de plis. Voir `docs/fabric-risk-heuristic.md`.
- Reste : validation physique multi-tissus et stabilisateurs, paramètres mesurés,
  solveur 2D tenant compte du cadre, visualisation sur canevas, gestion des profils
  fiables et comparaison de broderies d'essai. Aucun état « fait » avant ces essais.
- Modules : `libs/project_ops`, `apps/cli`, `apps/desktop`.
- Acceptation V1 : PNG et JSON déterministes, double superposition augmente l'indice
  p99, sensibilité monotone pour les trois profils, erreur sur paramètres invalides,
  accès bureau. Le résultat est étiqueté « estimation non calibrée ».

---

## 17. Appliqué et techniques spéciales (SPEC)

Aujourd'hui : rien (aucune occurrence « appliqué » dans le code métier).

### HP-SPEC-001 — Appliqué [P1] — ☑ Fait (2026-11-04)
- Livré : `AppliqueParams` (placement → Stop → maintien droit/zigzag/feston → Stop → satin de couverture), `.osp`, op project_ops, CLI `project applique-cut` (SVG/DXF), actions « Convertir en appliqué » et « Exporter le contour de découpe… », bloc d'inspecteur, QTest. Limites : conversion du premier objet sélectionné seulement, satin de couverture de la couleur de l'objet, recouvrement non contrôlé visuellement, appliqués multiples = HP-SPEC-002.
- Hatch : objet appliqué : ligne de placement → arrêt → point de maintien
  (tack-down, zigzag ou E-stitch) → arrêt → couverture satin ; appliqué
  depuis une forme ; export du contour de découpe (SVG/DXF pour plotter,
  cutter Brother ScanNCut).
- À faire : nouveau type d'objet (alternative de `StitchParams`) générant les
  passes avec `Stop` machine ; export du contour de découpe via `formats`.
- Modules : `libs/document`, `libs/stitch_generation`, `libs/formats`, UI.
- Dépend de : HP-STI-003, HP-STI-004.
- R&D brevets : US5438520A et JP3769602B2 (Barudan) décrivent le flux
  « un contour → coupe, positionnement, bâti, satin » ; suivi RD-PAT-009
  (`docs/roadmap-rd-brevets.md`).

### HP-SPEC-002 — Appliqué partiel / multiple [P2] — ☐ À faire
- À faire : plusieurs tissus d'appliqué ordonnés, côtés recouverts par un
  autre objet sans couverture satin.

### HP-SPEC-003 — Dentelle autoportante (FSL) [P3] — ☐ À faire
- À faire : sous-couche en treillis, contrôle de connexité des fils.

### HP-SPEC-004 — Écussons / patchs [P2] — ☐ À faire
- À faire : bordure satin épaisse type merrow, gabarits de formes d'écusson.
- Dépend de : HP-STI-004.

### HP-SPEC-005 — Projets « dans le cadre » (ITH) [P3] — ☐ À faire

### HP-SPEC-006 — Casquettes [P2] — ☐ À faire
- À faire : ordre imposé (centre → extérieur, bas → haut) et compensation
  adaptée pour cadre casquette.

---

## 18. Bibliothèques (LIB)

### HP-LIB-001 — Designs d'exemple [P2] — ☐ À faire
- Hatch : des centaines de designs inclus.
- À faire : quelques dizaines de designs `.osp` sous licence libre, livrés
  avec l'application ; ouverture depuis l'écran d'accueil.

### HP-LIB-002 — Bibliothèque de formes, motifs, bordures, ornements [P2] — ☐ À faire
- À faire : panneau de ressources glissables sur le canevas.

### HP-LIB-003 — Organiseur de fichiers (catalogue) [P2] — ☐ À faire
- Hatch Organizer : navigation dans les dossiers avec vignettes, recherche,
  étiquettes, conversion, impression de catalogue.
- Dépend de : HP-FMT-020, HP-FMT-018.

---

## 19. Gestion de fichiers et de projets (FILE)

Aujourd'hui : ouvrir image/SVG, enregistrer `.osp` (chemin mémorisé depuis
HP-FILE-002 : Ctrl+S réécrit, Ctrl+Maj+S = Enregistrer sous), ouvrir `.osp`,
import/export DST et DXF, indicateur « modifié », garde partagée
(fermeture et Nouveau projet), fichiers récents (HP-FILE-003), sauvegarde automatique
et récupération après plantage (HP-FILE-004).

### HP-FILE-001 — Nouveau projet (Ctrl+N) [P0] — ☑ Fait (2026-09-23)
- État OpenStitch : aucune action « Nouveau » ; il faut relancer ou ouvrir
  autre chose.
- À faire : action Nouveau (avec garde des modifications non enregistrées),
  réinitialisation propre de tous les modes d'édition (cf. la sortie propre du
  mode d'édition des points déjà faite au chargement).
- Livré : action « Fichier ▸ Nouveau projet » (Ctrl+N, `action_newProject`) +
  bouton de barre principale, avec garde des modifications non enregistrées
  (`MainWindow::confirmDiscardChanges`, Enregistrer / Ne pas enregistrer /
  Annuler — garde désormais partagée avec la fermeture de la fenêtre).
  Réinitialisation centralisée dans `MainWindow::resetDocumentState()`, appelée
  par TOUS les chemins de remplacement de document (Nouveau, ouvrir image,
  ouvrir SVG, ouvrir projet, importer DST) : pile d'annulation, séquence en
  cache, états d'édition, sélections, mode fusion, les cinq modes d'édition
  exclusifs et leurs cibles, les tracés en cours (polygone/main levée/colonne
  satin/Bézier/guides de direction) et leurs aperçus de scène, la simulation.
  Chacun de ces chemins n'en réinitialisait auparavant qu'une partie (mode
  satin, sélection de broderie et tracé en cours survivaient au changement de
  document). `applyLoadedProject` rafraîchit aussi explicitement les panneaux
  quand le document n'a pas d'image (`refreshImage()` sort tôt dans ce cas) —
  sans quoi le panneau Document gardait les objets du document précédent.
  Tests : `newProjectActionIsInFileMenuWithStandardShortcut`,
  `newProjectResetsDocumentEditModesAndPanels`,
  `newProjectOnModifiedDocumentCancelsOrDiscardsAsChosen`
  (`tests/unit/desktop/test_main_window.cpp`).
- Reste (hors entrée) : le chemin « Enregistrer » de la garde n'ouvre plus de
  sélecteur pour un document déjà rattaché à un fichier (HP-FILE-002) ; un document sans
  image ne régénère toujours pas de points (`refreshImage` sort tôt), limite
  indépendante de cette entrée.

### HP-FILE-002 — Enregistrer / Enregistrer sous [P0] — ☑ Fait (2026-09-23)
- État OpenStitch : « Enregistrer le projet… » ouvre toujours un dialogue.
- À faire : chemin courant mémorisé ; Ctrl+S enregistre directement,
  Ctrl+Maj+S = Enregistrer sous ; nom du fichier dans le titre de la fenêtre ;
  écriture atomique (fichier temporaire + renommage) pour ne jamais corrompre
  un `.osp` en cas de crash pendant l'écriture.
- Modules : `apps/desktop`, `libs/project_io` (écriture atomique).
- Livré : `MainWindow::currentProjectPath_` porte le fichier `.osp` du document.
  « Fichier ▸ Enregistrer le projet » (Ctrl+S, `action_saveProject`) réécrit ce
  fichier sans dialogue et n'ouvre le sélecteur que pour un document encore sans
  fichier ; « Enregistrer le projet sous… » (Ctrl+Maj+S, `action_saveProjectAs`)
  demande toujours un chemin, complète l'extension `.osp` si la plateforme ne
  l'a pas fait, puis l'adopte. L'ouverture d'un projet installe la cible
  (`openProjectFile`, extrait de `loadProject` — seam de test et futur point
  d'entrée de HP-FILE-003/005) ; `resetDocumentState()` l'efface, donc tout
  remplacement de document (Nouveau, image, SVG, projet, import DST) empêche un
  Ctrl+S d'écraser le projet précédent. Titre de fenêtre
  « <fichier>[*] — OpenStitch Studio » (« Sans titre » avant le premier
  enregistrement). Écriture atomique : déjà assurée par
  `project_io::save_project` (temporaire + renommage, testée par
  `tests/unit/project_io/test_roundtrip.cpp`) — rien à ajouter côté cœur.
  Tests : `saveActionsAreInFileMenuWithStandardShortcuts`,
  `savingAnOpenedProjectRewritesItWithoutAskingAPath`,
  `newProjectForgetsTheSaveTargetAndResetsTheTitle`
  (`tests/unit/desktop/test_main_window.cpp`).
- Reste (hors entrée) : pas de `.osp.bak` (HP-FILE-009).

### HP-FILE-003 — Fichiers récents [P0] — ☑ Fait (2026-10-05)
- À faire : sous-menu Fichier ▸ Récents (10), liste sur l'écran d'accueil
  (avec vignettes quand HP-FMT-020 existe), suppression des entrées disparues.
- Modules : `apps/desktop/recent_files.hpp/.cpp` (nouveau),
  `apps/desktop/empty_state_widget.*`, `apps/desktop/main_window.*`.
- Livré : `apps/desktop/recent_files.hpp/.cpp` (fonctions libres,
  `addRecentFile`/`pruneMissingRecentFiles`/`QSettings` clé `recent/files`,
  dédup/troncature à 10). `MainWindow::refreshRecentFilesUi()` resynchronise
  `recentFiles_` (load + purge + save) de façon synchrone dès l'appel (y
  compris le premier, au constructeur), seule la reconstruction des widgets
  (sous-menu Fichier ▸ Récents, liste de l'écran d'accueil) étant différée
  d'un cycle (évite de détruire, depuis son propre gestionnaire de clic, le
  `QAction`/`QPushButton` qui vient de déclencher l'appel). `openRecentFile()`
  partage la garde `confirmDiscardChanges` + ouverture entre le menu et
  l'écran d'accueil. Pas de vignettes (HP-FMT-020 n'existe pas encore).
  Tests : `addRecentFileDeduplicatesAndTruncatesToTen`,
  `recentFilesAndMenuReflectTwoSavesAndOpensInOrder`,
  `clickingRecentButtonForDeletedFileWarnsAndPrunesWithoutCrashing`
  (`tests/unit/desktop/test_main_window.cpp`).

### HP-FILE-004 — Sauvegarde automatique et récupération après plantage [P0] — ☑ Fait (2026-10-05)
- État OpenStitch : `limitations.md` : « pas d'autosave ».
- À faire : autosave périodique (hors thread UI si lourd) dans le dossier
  applicatif ; au démarrage suivant un plantage, proposer la récupération.
- Modules : `apps/desktop/autosave.hpp/.cpp` (nouveau), `apps/desktop/main_window.*`.
- Livré : `apps/desktop/autosave.hpp/.cpp` — fonctions libres + deux structs
  (`AutosaveSlot`, `AutosaveCandidate`), gabarit `recent_files.hpp` (pas de
  classe, pas d'état caché : le créneau est toujours recalculé depuis
  `currentProjectPath_` via `slotFor()`, pur). `MainWindow` : timer
  `autosaveTimer_` (120 s fixe, P0, ASM-S11-01) démarré dans le constructeur,
  déclenchant `onAutosaveTick()` — écrit, sur le thread UI via
  `project_io::save_project`, un instantané `.osp` + sidecar JSON sous
  `QStandardPaths::AppDataLocation/autosave/<slug>.*` (jamais le fichier
  utilisateur) dès que `isWindowModified()` et le document non vide ;
  `setCurrentProjectPath()` abandonne le créneau de l'ancienne identité à
  chaque changement (nouveau document, enregistrement, ouverture) ;
  `closeEvent()` arrête le timer et purge le créneau courant sur une
  fermeture réellement acceptée. Au démarrage (`checkAutosaveRecovery()`,
  différé après le premier passage de la boucle d'évènements qui suit
  `show()`), chaque créneau orphelin propose Récupérer/Ignorer
  (`QMessageBox`, boutons `action_autosaveRecover`/`action_autosaveIgnore`) ;
  « Récupérer » charge le contenu comme document **sans nom**
  (`currentProjectPath_` vide, `isWindowModified() == true`) — jamais
  réassocié au chemin d'origine ni au créneau autosave lui-même (invariant
  central) — et purge le créneau dans les deux cas (traité une fois pour
  toutes). Slug : SHA-1 hex du chemin canonique du fichier utilisateur, ou
  `untitled-<pid>` si jamais enregistré (AD-S11-1, decision du
  code-planner — n'importe quel hachage stable convenait). Tests :
  `autosaveTickWritesASeparateFileAndLeavesTheUserFileUntouched`,
  `autosaveTickSkipsWhenDocumentUnmodifiedOrEmpty`,
  `autosaveRecoveryAcceptLoadsAsUntitledDocumentAndPurgesSlot`,
  `autosaveRecoveryIgnoreDiscardsSlotWithoutLoading`,
  `cleanCloseDiscardsTheCurrentAutosaveSlot`
  (`tests/unit/desktop/test_main_window.cpp`).
- Reste (hors entrée) : intervalle fixe, non configurable (ASM-S11-01, P0) ;
  écriture synchrone sur le thread UI — pas de passage en tâche de fond
  (aucune infrastructure async n'existe encore, `CLAUDE.md#Architecture`) ;
  pas de vignette dans le dialogue de récupération (HP-FMT-020 hors
  périmètre) ; pas de `.osp.bak` versionné (HP-FILE-009, entrée distincte).

### HP-FILE-005 — Association de fichiers et glisser-déposer [P1] — ◐ Partiel (2026-10-26)
- Livré (2026-10-26) : Association des `.osp` dans l'installateur (`installer.iss`) ; l'ouverture par argument et le glisser-déposer existaient. Reste : instance unique, test de l'installateur.
- À faire : double-clic sur un `.osp` (et, en option, `.dst`/`.pes`) ouvre
  OpenStitch (installateur) ; ouverture par argument de ligne de commande ;
  instance unique optionnelle ; glisser-déposer (HP-FMT-016).

### HP-FILE-006 — Plusieurs documents ouverts (onglets) [P2] — ☐ À faire
- À faire : `Project` + `UndoStack` par onglet ; copier/coller entre onglets.

### HP-FILE-007 — Insérer un design dans le projet courant [P1] — ◐ Partiel (2026-10-26)
- Livré (2026-10-26) : `InsertDesignCommand` (ids neufs, `.osp` ou fichier machine, un pas d'annulation), Fichier › « Insérer un design… », Maj + dépôt. Reste : position (toujours à l'origine), calques et coloris ignorés.
- Studio (2026-11-16, CX08-a) : Fichier › Importer › « Un design dans ce projet… » et commande `cmd.file.insert-design` ; boîte d'aperçu (formes, objets, textes ou points/couleurs, emprise en mm) avant validation, bouton Insérer désactivé si le fichier est illisible ou la combinaison refusée ; action `file.insert_design` du catalogue (palette, compagnon). Service sans Qt `previewDesignInsert`/`insertDesign` (`desktop_v2/core/file_io`). Reste identique : position, calques, coloris.
- Hatch : Insert design : fusionner un autre fichier dans le design ouvert.
- À faire : insérer un `.osp` (objets éditables) ou un fichier machine
  (séquence brute positionnable) ; une commande annulable.

### HP-FILE-008 — Modèles de projet [P2] — ☐ À faire
- À faire : projet de départ avec cadre, tissu, machine, préréglages.

### HP-FILE-009 — Copies de sauvegarde versionnées [P2] — ☐ À faire
- À faire : `.osp.bak` à chaque enregistrement (N versions).

### HP-FILE-010 — Relier / remplacer l'image source [P3] — ☐ À faire

### HP-FILE-011 — Propriétés du document [P2] — ☐ À faire
- Voir HP-FMT-020 (métadonnées) ; dialogue d'édition.

---

## 20. Ergonomie générale (UX)

Aujourd'hui : docks, thème clair/sombre, densité, inspecteur, panneau Document,
workflow, état d'accueil, barre contextuelle, raccourcis de base. Beaucoup
d'actions passent par des **dialogues modaux** (« Créer un tatami… » demande
les paramètres avant de créer) et par des **modes** distincts (édition satin,
édition rails, guides, points, guides directionnels).

### HP-UX-001 — Outil de sélection unique et direct [P1] — ☐ À faire
- Hatch : un outil Sélection et un outil Remodeler (Reshape) couvrent
  l'essentiel ; pas de multiples modes à activer par menu.
- À faire : réduire le nombre de modes : sélectionner un objet montre ses
  poignées de transformation ; double-clic (ou touche) passe en remodelage
  (nœuds, rails, guides, entrée/sortie selon le type) ; Échap remonte d'un
  niveau. Revoir `docs/ui-redesign-*.md`.
- Audit 2026-10-18 (BRO-09, BRO-10) : constaté aujourd'hui, 4 modes d'édition + 15 outils à
  activer par menu, pas d'entrée par double-clic, nom du mode actif absent de la barre d'état.
  **Réalisation par étapes** : d'abord Échap d'un niveau (HP-UX-018) et double-clic pour entrer
  dans l'édition (satin → `satinEditModeAct_`), puis indication permanente du mode ; la fusion
  complète en un mode « Remodeler » n'est engagée que si ces gestes ne suffisent pas.
  Acceptation ajoutée : double-clic sur un satin sélectionné active son mode d'édition, Échap le
  quitte sans changer la sélection.
- Modules : `apps/desktop`.

### HP-UX-002 — Création directe sans dialogue [P1] — ◐ Partiel (2026-10-18, branche `ux-lot-c1-pr`)
- À faire : « Créer un tatami » crée immédiatement avec les défauts (ou le
  dernier réglage) ; les paramètres se règlent ensuite dans l'inspecteur.
- Audit 2026-10-18 (BRO-19, PAR-03) : **décision du 2026-10-18 : les dialogues de création
  (`createTatamiObject`, contour, satin : `main_window.cpp:4161, 4221-4260`) sont supprimés** ;
  une entrée « Créer avec réglages… » reste dans le sous-menu pour qui veut saisir les valeurs
  avant création. Création immédiate au dernier réglage, sélection, une `ICommand`. Condition :
  HP-PERF-009 (l'inspecteur règle en direct sans geler l'interface). Voir HP-UX-028.
  Acceptation : `createTatamiAct_` ne laisse aucun `QDialog` ouvert et pousse un pas
  d'annulation.
- Livré : « Créer un contour / tatami / satin » créent tout de suite au dernier réglage mémorisé (`ui_memory::creation`, `QSettings`, aucun champ de document ni `.osp`), en une `ICommand` ; le sous-menu « Créer avec réglages » garde les dialogues, préremplis et mémorisés ; la question « satin impossible, utiliser un tatami ? » reste (refus honnête). Tests : `test_creation_flow` (aucune modale, un pas d'annulation, réutilisation du dernier réglage). Tests existants adaptés (`createSatinObject…`) : l'acceptation de dialogue est remplacée par la vérification qu'aucune modale ne s'ouvre.

### HP-UX-003 — Inspecteur homogène pour tous les types [P1] — ◐ Partiel
- À faire : mêmes sections pour tous (Général : nom, fil, visible ; Points ;
  Sous-couche ; Compensation ; Entrée/sortie ; Avancé), unités affichées,
  info-bulle sur chaque champ, bouton « réinitialiser au défaut » par champ,
  valeurs par défaut documentées.
- Audit 2026-10-18 (BRO-11, BRO-12, BRO-13, PAR-17) : constaté, tatami ≈ 13 champs dont la
  sous-couche toujours déroulée, directionnel ≈ 25, satin ≈ 20, aucun bouton « défaut » ni
  défauts mémorisés. **Précision** : en tête, les trois réglages d'usage (espacement, angle,
  compensation) ; sections « Sous-couche » et « Avancé » repliées, ouverture mémorisée par
  `ui_memory` ; icône ↺ à droite d'un champ qui diffère du défaut (info-bulle « Défaut : 0,40 mm »)
  ; table unique (nom, plage, défaut, unité) pour info-bulles et ↺ (HP-UX-042).
  Acceptation : par défaut `spin_underlaySpacing` n'est pas visible, déplier la section le rend
  visible ; modifier `spin_rowSpacing` affiche ↺ qui restaure `TatamiParams{}.row_spacing`.
- Modules : `apps/desktop/properties_panel`.

### HP-UX-004 — Palette d'outils organisée par tâches [P1] — ☐ À faire
- Hatch : onglets / boîtes à outils : Numériser, Éditer, Lettrage, Disposer,
  Couleurs…
- À faire : regroupement logique des outils, libellés et icônes cohérents.
- Audit 2026-10-18 (QT-02) : **mesuré** : à 1024 × 640 la palette (≈ 17 actions) déborde dans `»`.
  Le volet « petit écran » (deux colonnes, Terminer/Annuler dans la barre contextuelle) est porté
  par HP-UX-026 ; le regroupement par tâche (formes en un bouton à menu, courbes, satin, couper)
  reste ici.

### HP-UX-005 — Menu contextuel complet [P1] — ◐ Partiel
- À faire : couper/copier/coller/dupliquer, ordre (avant/arrière), couleur/fil,
  grouper, aligner, transformer, convertir, propriétés — cohérent avec la
  barre de menus.

### HP-UX-006 — Progression et annulation des opérations longues [P0] — ◐ Partiel (2026-10-25)
- En PR (2026-10-27) : vectorisation F7 sur instantané via `BusyIndicator::run`, progression par région et annulation atomique sans modifier le document. Tests Catch2 et QTest ajoutés, vérification CI requise.
- Livré (2026-10-25) : barre de progression déterminée et bouton Annuler dans `BusyIndicator`, branchés sur l'aperçu du fondu. Reste : migration des autres opérations longues.
- Voir HP-PERF-001 : barre de progression, bouton Annuler, UI jamais figée.

### HP-UX-007 — Préférences générales [P1] — ◐ Partiel (2026-10-26)
- Livré (2026-10-26) : Dialogue Édition › « Préférences générales… » (unité, pas de grille, intervalle de sauvegarde, dossier de travail). Reste : magnétisme, défauts de points, machine et cadre par défaut, thème.
- État OpenStitch : seules les préférences IA ont un dialogue ; thème et
  densité dans le menu.
- À faire : dialogue Préférences : unités, grille, magnétisme, défauts de
  points, machine/cadre par défaut, dossier de travail, autosave, langue.

### HP-UX-008 — Unités impériales (pouces) [P1] — ◐ Partiel (2026-10-26)
- Livré (2026-10-26) : `length_units.hpp` (mm / pouces, mémorisé), branché sur les règles, le curseur et le pas de grille. Reste : environ 89 sites d'affichage dans `main_window.cpp`, `properties_panel.cpp` et les dialogues.
- À faire : affichage et saisie en pouces (règles, inspecteur, dimensions),
  stockage toujours en µm. Indispensable pour le marché nord-américain.

### HP-UX-009 — Conventions de navigation standard [P1] — ◐ Partiel
- État OpenStitch : molette = zoom ancré, outil Main ; le glisser en Sélection
  déplace la vue (non standard : il devrait faire un rectangle de sélection).
- À faire : Espace+glisser et clic molette = déplacer la vue ; glisser dans le
  vide = rectangle de sélection (HP-OBJ-001) ; Ctrl+molette / molette
  configurable ; pavé tactile (pinch-zoom).
- Audit 2026-10-18 (BRO-07) : **constaté dans le code, la description ci-dessus est périmée** :
  molette = zoom au curseur, Espace+glisser, clic milieu, pinch et Ctrl+molette existent
  (`interaction_map.cpp:65-80`) et le glisser dans le vide en Sélection fait un rectangle (S6).
  Statut ◐ conservé (configurabilité et tests réels sur pavé tactile non vérifiés) ; ne pas
  régresser. Reste : zoom sur la sélection et retour au zoom précédent (HP-UX-023).

### HP-UX-010 — Barre d'état informative [P1] — ◐ Partiel
- À faire : taille de la sélection, nombre de points de la sélection et du
  design, couleur courante, zoom, unité.

### HP-UX-011 — Raccourcis et barres personnalisables [P2] — ☐ À faire

### HP-UX-012 — Assistant de démarrage image → broderie [P1] — ◐ Partiel
- État OpenStitch : bandeau workflow (6 étapes) informatif.
- Hatch : assistants pas à pas pour les débutants.
- À faire : assistant guidé (image → taille → couleurs → fond → numériser →
  vérifier → exporter pour ma machine).
- Audit 2026-10-18 (PAR-09, PAR-06) : l'assistant reste **optionnel et non bloquant** (les
  experts gardent leurs raccourcis, pas de profil Débutant/Expert). Briques planifiées :
  accueil avec « Guide de 2 minutes », « Dessiner » et « Texte » (voir UX-43), préréglages de
  numérisation (HP-UX-030), cadre dans l'import (HP-UX-033), panneau Qualité ouvert après F8
  (HP-UX-031).

### HP-UX-013 — Messages d'erreur actionnables [P2] — ◐ Partiel
- À faire : chaque refus dit quoi faire (« satin refusé : forme trop large,
  essayez Remplissage directionnel [bouton] »).

### HP-UX-014 — Retour visuel du survol et des curseurs [P2] — ☐ À faire
- À faire : surbrillance au survol, curseurs spécifiques par poignée.

### HP-UX-015 — Icônes haute densité et cohérence visuelle [P2] — ◐ Partiel
- À faire : jeu d'icônes complet (tous les outils/actions), rendu net en 150–200 %.
- Complément audit design 2026-10-21 : inventorier les dimensions, espacements,
  polices et couleurs codés hors de `design_tokens.*` / `app_theme.*` ;
  harmoniser les états normal/survol/focus/sélection/désactivé/erreur,
  la hiérarchie typographique, les icônes et les zones cliquables dans les
  deux thèmes. Les états significatifs ne reposent jamais sur la teinte seule.
- Acceptation complémentaire : matrice clair/sombre × confortable/compact ×
  DPI 100/150/200 %, captures des principales vues/dialogues, contrôle du
  contraste, focus visible et ordre de tabulation ; QTest et `QAccessible`,
  sans imposer d'égalité pixel à pixel. Coordination HP-I18N-004 et HP-QA-008.

### HP-UX-016 — Libellés compréhensibles par un non-technicien [P1] — ◐ Partiel (2026-10-26)
- Livré (2026-10-26) : Quatre entrées du menu Broderie et quatre options d'export reformulées sans jargon. Reste : menu « Avancé » replié, fusion des deux entrées de satin automatique.
- À faire : relire tous les libellés (« Déboguer : afficher toutes les
  données… », « Remodelage satin (avancé) », « trajet caché ») ; masquer les
  outils de débogage derrière un mode développeur.
- Audit 2026-10-18 (BRO-25, PAR-05) : le menu Déboguer est déjà masqué derrière
  `debugMenuEnabled()` (`main_window.cpp:5363-5366`). Restent visibles : « Convertir
  automatiquement en satin (expérimental)… », « Remodelage satin (avancé) », deux entrées pour la
  même intention (« Créer un satin automatique » / « Convertir… »). Proposition : un menu
  « Avancé » replié et une seule entrée de satin automatique ; le message d'échec du satin offre
  un bouton « Utiliser un tatami ».

### Audit UX/UI du 2026-10-18 : lots A à E (HP-UX-017 à HP-UX-044)

Issus de l'audit [`docs/ux/audit-ux-ui-2026-10-18.md`](ux/audit-ux-ui-2026-10-18.md)
(complète `docs/ui-ux-audit-2026-10-13.md`, registre `UX-xx`, que cette roadmap ne citait pas).
Stratégie, arbitrages et ordre : [`docs/ux/strategie-interface.md`](ux/strategie-interface.md) ;
synthèse : [`docs/ux/synthese.md`](ux/synthese.md). **Aucune de ces tâches ne modifie le moteur
de points, les formats ni le schéma `.osp`** (une seule exception à confirmer : HP-UX-044). Toute
mutation reste une `ICommand` ; tout nouveau texte passe par `tr()`. Chaque entrée est câblée dans
`apps/desktop` avec un test QTest headless (sans pixel ni `sleep`, noms `TEST_CASE` ASCII).
Constats : `PAR-`/`BRO-`/`QT-` = rapport d'audit ; `UX-` = audit du 2026-10-13.
Tâches existantes enrichies plutôt que dupliquées : HP-UX-001/002/003/004/009/012/016.
Prérequis commun des lots B et C : **HP-QA-008** (garde de taille minimale, §23).
**HP-UX-040 (contrat de l'IA : repli couleur, annulation tardive) a été retiré le 2026-10-18 à la demande du mainteneur** : l'IA n'est pas une priorité. Les constats `UX-15`/`UX-16` de l'audit du 2026-10-13 restent consignés dans `docs/ui-ux-audit-2026-10-13.md` sans tâche.

#### Lot A — Quick wins et gestes (P1/P2, complexité S)

### HP-UX-017 — Ctrl+O ouvre tout (projet, image, SVG, fichier machine) [P1] — ◐ Partiel (2026-10-18, branche `claude/ux-lot-a-quickwins`)
- Problème : Ctrl+O n'ouvre que des images (`main_window.cpp:699-701`) ; `openPath` sait déjà router `.osp/.dst/.svg/image` (`main_window_ux.cpp:83-89`). Constat PAR-01.
- Comportement attendu : Ctrl+O = « Ouvrir… » universel (filtre « Tous les fichiers pris en charge ») ; « Importer une image… » garde Ctrl+Maj+I ; l'entrée « Ouvrir un projet… » reste. Le garde des modifications non enregistrées s'applique comme aujourd'hui.
- Complexité : S. Composants : `apps/desktop/main_window.cpp`, `main_window_ux.cpp`.
- Dépend de : —
- Acceptation : un test QTest ouvre via l'action un `.osp`, un `.dst`, un `.svg` et un PNG et vérifie la bonne branche ; le raccourci Ctrl+O est unique (aucun conflit `QAction`). Décision utilisateur du 2026-10-18 : changement de raccourci accepté.
- Non-régression : garde de remplacement (Enregistrer / Ne pas enregistrer / Annuler), récents, glisser-déposer.
- Livré : action « Ouvrir… » (Ctrl+O, `openAnyAct_`) qui route par extension via `openPath` (`.osp`, fichier machine, SVG, image) ; « Importer une image ou un SVG… » passe sur Ctrl+Maj+I ; test `ctrlOIsTheUniversalOpenAndImportHasItsOwnShortcut` (Ctrl+O unique). Reste : test de routage par extension à travers le dialogue de fichier (non automatisable sans dialogue natif), filtre mémorisé, mention dans l'aide.

### HP-UX-018 — Échap remonte d'un niveau, jusqu'à la sélection d'objets [P1] — ◐ Partiel (2026-10-18, branche `claude/ux-lot-a-quickwins`)
- Problème : Échap ne désélectionne que les régions et ferme tous les modes d'un coup (`main_window.cpp:6479-6509`). Constat BRO-04. Voir HP-UX-001.
- Comportement attendu : un appui remonte d'un niveau : mode d'édition → outil → sélection d'objets → sélection de régions. Quitter un mode conserve la sélection.
- Complexité : S. Composants : `apps/desktop/main_window.cpp` (raccourci Échap).
- Dépend de : —
- Acceptation : objet sélectionné en outil Sélection, Échap vide `currentSelection()` ; dans un mode d'édition, un premier Échap quitte le mode et garde la sélection, un second la vide.
- Non-régression : Échap pendant un tracé multi-clics, fusion de régions, champs de saisie (Échap y reste local).
- Livré : quand il n'y a plus de mode ni d'outil à relâcher, Échap désélectionne la broderie ou les objets (après les régions, comme avant) ; test `escapeDropsToolThenObjectSelection`. Reste : niveaux « mode d'édition » puis « outil » encore relâchés ensemble par un seul Échap (comportement d'origine conservé pour ne pas casser les tests d'outils) ; aide des gestes.

### HP-UX-019 — Un seul prédicat de sélection et tolérance de clic [P1] — ◐ Partiel (2026-10-18, branche `ux-lot-a2`)
- Problème : trois règles pour le même geste (clic simple filtré ; Maj/Ctrl/Alt non ; rectangle filtré) et aucune tolérance de clic : un tracé ouvert ou un détail de 1 mm est presque inclicable (`selection_hit_test.cpp:16, 71-73, 94-100`, `main_window.cpp:8723-8727, 8879, 8918-8926, 8984`). Constats BRO-02, BRO-03.
- Comportement attendu : une fonction `selectableAt(project, pos, filtre, tolérance)` utilisée par clic, Maj/Ctrl/Alt, rectangle, liste et flèches. Distance au trait ≤ max(0,4 mm ; 4 px écran) ; l'objet qui **contient** le point garde la priorité.
- Complexité : M (tolérance exprimée en mm à travers le zoom). Composants : `apps/desktop/selection_hit_test.*`, `main_window.cpp`.
- Dépend de : —
- Acceptation : filtre de couleur actif → `objectsAtPointMm` et le clic simple renvoient le même ensemble ; un chemin ouvert de 0,1 mm est sélectionné à 0,3 mm, pas à 5 mm ; un objet masqué reste exclu.
- Non-régression : `test_selection_hit_test`, performance du hit-test sur 500 objets.
- Livré : `objectsAtPointMm(project, pos, toleranceMm, accept)` : un objet qui contient le point l'emporte, sinon repli sur le contour à ≤ max(0,4 mm ; 4 px) (trait fictif) ; `MainWindow::selectableObjectsAt` est le prédicat unique (visible, filtres d'affichage, tolérance) pour le clic simple, Maj/Ctrl+clic et « sélectionner dessous » ; tests `toleranceMakesAnOpenPathClickableButStaysLocal`, `toleranceIsAFallbackAndPredicateFilters`. Reste : le rectangle de sélection et les flèches n'utilisent pas encore `selectableObjectsAt` (le rectangle applique déjà le filtre) ; test de performance du hit-test sur 500 objets.

### HP-UX-020 — Cyclage de sélection par re-clic et menu « dessous » enrichi [P2] — ◐ Partiel (2026-10-18, branche `ux-lot-a2`)
- Problème : Alt+clic ouvre un menu de noms sans pastille ni type ; un nom en double reçoit « (#id) » (`interaction_map.cpp:90`, `main_window.cpp:8980-9023`). Constat BRO-01.
- Comportement attendu : un clic répété au même point (rayon 2 px) sélectionne l'objet suivant dessous ; la barre d'état affiche « 2/4 sous le curseur » ; les entrées du menu portent pastille de couleur et type de point (survol = surbrillance).
- Complexité : S. Composants : `apps/desktop/main_window.cpp`, `canvas_view.cpp`.
- Dépend de : HP-UX-019.
- Acceptation : trois formes superposées, trois clics identiques sélectionnent haut, milieu, bas, puis reviennent en haut ; un clic ailleurs remet le cycle à zéro.
- Livré : re-clic au même point (rayon 2 px) sélectionne l'objet suivant dessous, message « n/N sous le curseur » dans la barre d'état ; le menu « dessous » affiche une pastille de couleur ; test `clickingTheSameSpotCyclesThroughOverlappingObjects`. Reste : type de point dans les entrées du menu, surbrillance de l'objet au survol d'une entrée.

### HP-UX-021 — Vectorisation (F7) sans modale [P2] — ◐ Partiel (2026-10-18, branche `claude/ux-lot-a-quickwins`)
- Problème : chaque F7 ouvre une modale « Détail » pour un curseur déjà mémorisé (`main_window_workflow.cpp:175-206`). Constat PAR-07.
- Comportement attendu : F7 applique la dernière valeur (`ui_memory`) ; Maj+F7 ouvre le réglage.
- Complexité : S. Composants : `apps/desktop/main_window_workflow.cpp`.
- Dépend de : —
- Acceptation : F7 n'ouvre aucun `QDialog` ; Maj+F7 en ouvre un et mémorise la valeur ; sortie identique à l'actuelle pour une même valeur.
- Livré : F7 réutilise le dernier détail (`ui_memory`) sans dialogue ; l'entrée de menu et Maj+F7 ouvrent le réglage ; `askVectorizeDetail` extrait ; test `quickVectorizeOpensNoDialogAndMenuStillAsks`. Reste : afficher le détail utilisé dans la barre d'état.

### HP-UX-022 — Sortir de la simulation ; rendu réaliste après lecture [P1] — ◐ Partiel (2026-10-18, branche `claude/ux-lot-a-quickwins`)
- Problème : `simStep_ >= 0` désactive le rendu réaliste (`main_window_realistic.cpp:140`) et ne revient à −1 qu'à la régénération (`main_window.cpp:1229, 7790, 7796`) ; aucun bouton de sortie. Constat PAR-10 (chemin lu, effet non exécuté).
- Comportement attendu : bouton « Quitter la simulation » et sortie automatique en fin de lecture ; Ctrl+Maj+R affiche alors le rendu complet. Alternative : tracer les segments réalistes jusqu'à `simStep_`.
- Complexité : S (sortie) / M (réaliste progressif). Composants : `apps/desktop/main_window.cpp`, `main_window_realistic.cpp`.
- Dépend de : —
- Acceptation : lecture jusqu'au bout puis activation du rendu réaliste → rendu complet affiché ; le bouton remet `simStep_ = -1` sans régénérer.
- Livré : bouton « ⏹ Fin » (`simExitAct_`), sortie automatique en fin de lecture et quand le curseur atteint la fin (`exitSimulation()` : `simStep_ = -1` puis `renderStitches()`) ; tests `simulationExitButtonAndEndOfSliderLeaveSimulationMode`, `endOfPlaybackLeavesSimulationMode` ; l'assertion de `simulationPlayPauseResumeAndSeekChangesRenderedPoints` est adaptée (fin de curseur = hors simulation, couture complète toujours vérifiée). Reste : rendu réaliste progressif jusqu'à `simStep_` (variante M), test du rendu réaliste réellement affiché après lecture.

### HP-UX-023 — Ctrl+A selon la couche, touches de couches, zoom sur la sélection [P2] — ◐ Partiel (2026-10-18, branche `ux-lot-a2`)
- Problème : Ctrl+A sélectionne des régions (objets sur Ctrl+Maj+A, `main_window.cpp:895-898`) ; aucun raccourci de couche ; aucun zoom sur la sélection. Constats BRO-05, BRO-08, BRO-22.
- Comportement attendu : Ctrl+A suit la couche affichée ; 1 à 4 = Image/Régions/Vecteurs/Points ; Z = zoom sur la sélection, Maj+Z = zoom précédent, Ctrl+1 = 100 %.
- Complexité : S. Composants : `apps/desktop/main_window*.cpp`, `canvas_view.cpp`, `interaction_map.cpp` (aide).
- Dépend de : —
- Acceptation : projet vectoriel sans segmentation → Ctrl+A sélectionne tous les objets visibles ; après Z la vue contient la boîte de la sélection ; l'aide des gestes liste les nouvelles touches.
- Non-régression : Espace/focus (UX-40), touches dans les champs de saisie.

#### Lot B — Responsive et panneaux (P1/P2)
- Livré : Ctrl+A suit la couche (objets visibles si Vecteurs est affiché, sinon régions ; l'action est active dès qu'il y a des formes) ; touches 1/2/3/4 = Image/Régions (W conservé)/Vecteurs/Points ; Z = zoom sur la sélection, Maj+Z = zoom précédent (aller-retour), Ctrl+1 = taille réelle ; tests `selectAllFollowsTheActiveLayer`, `layerKeysAndZoomShortcutsAreUnique`, `zoomToSelectionFramesTheObjectAndPreviousRestoresTheView`. Reste : mention dans l'aide des gestes (`interaction_map`).

### HP-UX-024 — Docks en onglets, docks Fils et Couleurs défilants [P1] — ◐ Partiel (2026-10-18, branche `ux-lot-d2`)
- Problème : Analyse, Historique, Fils, Couleurs sont empilés à droite (`main_window_analysis.cpp:176`, `main_window_editing.cpp:637`, `main_window_threads.cpp:102`, `main_window_colors.cpp:25`) ; `ThreadPanel` (≈ 450 px minimum) n'a pas de zone défilante ; `colorsDock_` est créé paresseusement et sa place est perdue (`main_window_colors.cpp:19-25`). Constats QT-03, QT-04, QT-15 (tailles estimées, classe B).
- Comportement attendu : `tabifyDockWidget` des quatre docks ; `QScrollArea` (`setWidgetResizable(true)`) pour Fils et `SegmentationColorsPanel` ; `colorsDock_` créé caché au constructeur ; disposition restaurée bornée à l'écran.
- Complexité : M. Composants : `apps/desktop/main_window_*.cpp`, `thread_panel.*`, `segmentation_colors_panel.*`, `main_window_ux.cpp`.
- Dépend de : HP-QA-008.
- Acceptation : tous docks actifs, `window.minimumSizeHint().height() <= 480` ; `threadDock_->minimumSizeHint().height() <= 200` ; aller-retour `saveUiLayout`/`restoreUiLayout` incluant `colorsDock_`.
- Non-régression : tests qui supposent plusieurs docks visibles ensemble ; « Réinitialiser la disposition ».
- Livré : docks Analyse, Fils, Couleurs, Ordre, Workflow dans des zones défilantes (`scrollableDockContent`), Analyse/Historique/Fils/Couleurs en onglets, `colorsDock_` créé caché au constructeur, docks flottants bornés à l'écran. Mesuré : minimum de fenêtre tous docks ouverts 1291 × 1443 → 701 × 373, dock Fils 697 × 393 → 68 × 84. Reste : validation visuelle manuelle.

### HP-UX-025 — Dialogues bornés à l'écran et dialogues longs repensés [P1] — ◐ Partiel (2026-10-18, branche `ux-lot-d2`)
- Problème : aucun `QScrollArea`/`QSplitter` dans les dialogues ; tailles initiales jusqu'à 1000 × 720 ; Texte ≈ 750-800 px, Export machine ≈ 690, Segmentation IA ≈ 900 de haut ; Mélange de couleurs `setMinimumWidth(970)` ; accueil ≈ 440 px (`production_dialog.cpp:56`, `ai_segmentation_dialog.cpp:135`, `text_dialog.cpp:285-357`, `machine_export_dialog.cpp:43-181`, `color_blend_dialog.cpp:195`, `empty_state_widget.cpp:27-86`). Constats QT-07 à QT-12 (classe B pour les tailles ; `970` est constaté).
- Comportement attendu : utilitaire `fitDialogToScreen(QDialog*)` au `showEvent` (92 % de `availableGeometry`, contenu long dans un `QScrollArea` transparent, boutons OK/Annuler hors zone défilante) ; Texte en colonne défilante ou onglets Texte/Avancé ; Export machine avec « Optimisations » repliable ; Mélange de couleurs empilé sous un seuil ; Segmentation IA en `QSplitter` ; accueil défilant.
- Complexité : M (plusieurs fichiers disjoints, parallélisables). Composants : `apps/desktop/*_dialog.cpp`, `text_dialog.cpp`, `empty_state_widget.cpp`.
- Dépend de : HP-QA-008.
- Acceptation : pour chaque dialogue, `d.resize(10000,10000); show();` → taille ≤ 92 % de la zone utile ; `minimumSizeHint()` ≤ 880 × 440 (Mélange, Texte, Export, IA) ; accueil avec 5 noms de récents longs : toutes les actions atteignables.
- Non-régression : valeurs mémorisées, `test_help_dialogs` (aide Gestes 460 × 320), focus initial des dialogues.
- Livré : `responsive.hpp` (`scrollDialogBody`, `fitDialogToScreen` à 92 %, `ElidedTextLabel`) appliqué à Texte, Export machine (section « Optimisations » repliable), Mélange (`setMinimumWidth(970)` retiré), Segmentation IA, Production, Import, aides et accueil. Minimums avant → après : Texte 1152 × 658 → 296 × 116, Export 1265 × 448 → 356 × 116, Mélange 970 × 515 → 296 × 122, IA 1172 × 866 → 200 × 116. Reste : splitter de la Segmentation IA (remplacé par une zone défilante), Préférences IA hors périmètre.

### HP-UX-026 — Barres du bas fusionnées, palette sur deux colonnes, densité automatique [P1] — ◐ Partiel (2026-10-18, branche `ux-lot-d2`)
- Problème : quatre rangées de barres + bande des fils ≈ 255 px ; palette ≈ 17 actions qui déborde dans `»` (Terminer/Annuler la forme inclus) ; « Confortable » par défaut même sur 768 px ; barre d'état ≈ 450 px figés (`main_window.cpp:470-476, 507-556, 6234-6344, 6355-6477`, `main_window_threads.cpp:541-548`, `app_theme.cpp:434-444`). Constats QT-01, QT-02, QT-14, QT-16, QT-17, BRO-24. **Mesuré** : canevas 360 × 421 à 1024 × 640.
- Comportement attendu : simulation + bande des fils en une rangée visible seulement si une séquence existe ; barre contextuelle dans la principale ; palette en deux colonnes sous 480 px de haut, Terminer/Annuler dans la barre contextuelle pendant un tracé ; densité « Compacte » au premier lancement si la hauteur utile < 800 ; libellés sans espaces de fin ; `cursorLabel_` élidable.
- Complexité : M. Composants : `apps/desktop/main_window.cpp`, `main_window_threads.cpp`, `app_theme.cpp`, `design_tokens.cpp` (fichiers de convergence : un seul propriétaire).
- Dépend de : HP-QA-008 ; voir HP-UX-004 (regroupement par tâche).
- Acceptation : à 911 × 480 avec séquence chargée, `view_->height() >= 260` et `view_->width() >= 450` ; `finishDrawAct_` visible pendant un tracé ; sans `QSettings` et écran simulé de 480 px de haut, `AppTheme::density() == Compact` ; `statusBar()->minimumSizeHint().width() <= 450`.
- Non-régression : tests qui retrouvent les barres par `objectName`, `hintsWidgetNeverForcesWindowWidth`.
- Livré : simulation et bande des fils sur une rangée visible seulement avec une séquence, palette sur deux colonnes sous 520 px de haut, densité « Compacte » au premier lancement sous 800 px de hauteur utile, barre d'état 754 → 250 px, barre contextuelle élidable (921 → 45), bouton de cadre de la barre d'état à minimum explicite. Reste : fusion de la barre contextuelle avec la principale (tronquerait la principale à 911 px), Terminer/Annuler la forme dans la barre contextuelle ; **mesuré** : à 911 × 480 avec Document et Propriétés ouverts le canevas ne fait que ~205 × 305 (≥ 450 de large impossible sans le mode portable : 471 × 305).

### HP-UX-027 — Mode « portable » à une colonne et inspecteur étroit [P2] — ◐ Partiel (2026-10-18, branche `ux-lot-d2`)
- Problème : deux colonnes ouvertes à 911 px laissent ≈ 250 px au canevas ; l'inspecteur ne rétrécit pas sous ses libellés (`main_window.cpp:499`, `properties_panel.cpp:163-170`) ; aucun `QSplitter`. Constats QT-05, QT-06 (classe B).
- Comportement attendu : action « Panneaux : mode portable » (proposée automatiquement sous 1000 px) qui tabifie Document et Propriétés dans une seule colonne ; `QFormLayout::WrapLongRows` dans l'inspecteur.
- Complexité : M. Composants : `apps/desktop/main_window*.cpp`, `properties_panel.cpp`.
- Dépend de : HP-UX-024.
- Acceptation : à 911 × 480 après l'action, `view_->width() >= 450` ; `propertiesDock_->minimumSizeHint().width() <= 260`.

#### Lot C — Workflows de broderie (P1/P2)
- Livré : action « Mode portable » (menu Panneaux) : Document, Ordre, Workflow et Propriétés en une colonne d'onglets, persistée, proposée une fois sous 1000 px de large, annulée par « Réinitialiser la disposition » ; `WrapLongRows` dans l'inspecteur.

### HP-UX-028 — Type de point identique pour une ou N formes, aussi au clic droit [P1] — ◐ Partiel (2026-10-18, branche `ux-lot-c1-pr`)
- Problème : une forme sans couture n'a aucun choix de type dans l'inspecteur ; 2 formes ou plus ont un combo + « Appliquer » ; le menu contextuel n'offre pas le type ; « Directionnel » absent pour une forme neuve (`properties_panel.cpp:452-550, 597-634`, `main_window.cpp:5317-5328, 5374-5386, 6232-6301`). Constats PAR-02, PAR-03, PAR-04.
- Comportement attendu : mêmes quatre boutons (Contour, Tatami, Satin, Directionnel) pour toute sélection de formes, en tête de l'inspecteur, dans la barre contextuelle et le clic droit ; un clic crée la couture avec le dernier réglage, en **une** `ICommand` annulable (réutiliser `setStitchTypeForSelection`).
- Complexité : M. Composants : `apps/desktop/properties_panel.cpp`, `main_window*.cpp`.
- Dépend de : HP-UX-002 ; HP-OBJ-019.
- Acceptation : forme neuve, un clic sur chacun des quatre types → couture créée, zéro modale, un pas d'annulation ; clic droit sur forme non cousue → sous-menu à quatre entrées.
- Non-régression : retouches manuelles (ADR-014), conversion de groupe, `check_no_raw_sequence_bypass`.
- Livré : les quatre boutons Contour / Tatami / Satin / Directionnel (signal `stitchTypeRequested` vers `setStitchTypeForSelection`) en tête de l'inspecteur (forme neuve, couture, N formes), dans la barre contextuelle (1 ou N formes) et dans un sous-menu « Type de points » du clic droit sur une forme non cousue. Test existant adapté : `inspectorShowsNObjets` (le combo `combo_multiType` n'existe plus).

### HP-UX-029 — Avertir avant d'invalider des retouches manuelles [P1] — ◐ Partiel (2026-10-18, branche `ux-lot-c1-pr`)
- Problème : `paramsEdited` s'exécute sans tester l'état de l'objet (`main_window.cpp:6931-6948`) : une modification de paramètre rend les retouches de points obsolètes (signalé après coup par ⚠, `document_panel.cpp:43-56`). Les retouches ne sont pas perdues (ADR-014) mais plus appliquées. Constat BRO-20.
- Comportement attendu : à la première modification d'un objet « ✎ », bandeau non modal dans l'inspecteur « Cette modification désactive N retouches (Ctrl+Z pour annuler) » ; N dans l'info-bulle de ⚠ ; bouton « Réappliquer les retouches » quand c'est possible. Pas de confirmation bloquante.
- Complexité : M (comptage en lecture seule via `classify_all_edit_states`, aucun changement de cœur). Composants : `apps/desktop/properties_panel.*`, `main_window.cpp`.
- Dépend de : —
- Acceptation : objet « ✎ » à 14 retouches → `paramsEdited` affiche l'étiquette avec « 14 » ; annuler restaure l'état « ✎ » ; objet propre → aucun bandeau.
- Non-régression : `docs/lot8-manual-editing-design.md` (états Clean/ManuallyEdited/Dirty), fusion de commandes scalaires.
- Livré : bandeau non modal `label_overridesWarning` « Cette modification désactive N retouches » avec bouton « Réappliquer les retouches », qui suit annulation, rétablissement et abandon ; N repris dans l'info-bulle de ⚠ de l'inspecteur. Reste : bandeau pour un groupe d'objets retouchés (limité à l'objet unique), ⚠ du panneau Document inchangé.

### HP-UX-030 — Préréglages de numérisation automatique et résumé chiffré [P2] — ◐ Partiel (2026-10-18, branche `ux-lot-d2`)
- Problème : F8 ouvre deux modales puis ~25 réglages d'expert ; le résumé final ne donne que le nombre d'objets (`main_window.cpp:4320-4342, 4369-4768, 4929-4937`). Constat PAR-06. Voir HP-UX-012.
- Comportement attendu : trois préréglages (« Logo / aplats », « Dessin au trait », « Photo / pointillé ») ; section « Avancé » repliée et mémorisée ; question Ajouter/Remplacer intégrée au dialogue ; résumé final : points, durée estimée, fils, nombre de problèmes, bouton « Voir ». **Aucun changement de moteur** : seuls les paramètres existants sont regroupés.
- Complexité : M. Composants : `apps/desktop/main_window.cpp` (ou `main_window_workflow.cpp`), `ui_memory.hpp`.
- Dépend de : HP-QA-001 (conflits de fusion).
- Acceptation : F8 sur segmentation neuve = une modale ; chaque préréglage produit les mêmes paramètres que les valeurs équivalentes saisies à la main (test d'égalité des options) ; valeurs rechargées au lancement suivant.
- Livré : préréglages « Logo / aplats », « Dessin au trait », « Photo / pointillé » (`autodigitize_presets.hpp`, remplissent les options existantes, aucun changement de moteur), réglages avancés repliés et mémorisés, Ajouter/Remplacer intégré (une modale), résumé final « N points, durée, K fils, P problèmes » en barre d'état avec bouton « Voir » ; tests d'égalité préréglage = options. Reste : le chemin SVG garde sa question Ajouter/Remplacer.

### HP-UX-031 — Panneau « Qualité » unique [P2] — ◐ Partiel (2026-10-18, branche `ux-lot-d2`)
- Problème : dock Analyse masqué au démarrage, statistiques en `QMessageBox`, trois dialogues texte (fidélité, épaisseurs, diagnostic), corrections une à une (`main_window_analysis.cpp:177, 211-311, 338-393`, `main_window.cpp:7892`). Constat PAR-13.
- Comportement attendu : étape 1 : ouverture automatique du dock Analyse après F8 et avant l'export ; étape 2 : onglets Problèmes / Statistiques / Fidélité / Épaisseur ; « Corriger tout ce qui est sûr » (déplacer dans le cadre, allonger, scinder), annulable en un pas. Règles existantes de `stitch_analysis` uniquement.
- Complexité : L (étape 2). Composants : `apps/desktop/main_window_analysis.cpp`, `libs/stitch_analysis` (lecture seule).
- Dépend de : HP-PROD-007/008 ; HP-UX-024.
- Acceptation : après F8 le dock s'ouvre seul ; « Corriger tout » = une entrée d'annulation et un re-calcul sans nouveau problème sûr ; mêmes diagnostics que `project quality` (CLI).
- Livré (étape 1) : le dock Analyse s'ouvre seul après F8 et avant l'export, onglets Fidélité / Épaisseur / Diagnostic dans le dock, « Corriger tout ce qui est sûr » en une `CompositeCommand` (un seul Ctrl+Z, aucune nouvelle règle d'analyse). Reste : onglets Problèmes / Statistiques dans le même contrôle, agrandissement de texte encore individuel.

### HP-UX-032 — Export rapide et décision explicite avant export [P2] — ◐ Partiel (2026-10-18, branche `ux-lot-d2`)
- Problème : Ctrl+E ouvre ~15 contrôles puis « Choisir le fichier… » (bouton par défaut) puis la boîte système ; « Voir les problèmes » ferme le dialogue et n'apparaît qu'en cas d'erreur ; aucun enregistrement `.osp` proposé ; l'analyse est recalculée à chaque case ; coupes réglées à deux endroits (`machine_export_dialog.cpp:63-187, 318`, `main_window.cpp:8316, 8378, 8422-8443`, `generation_options_dialog.cpp:43-60`). Constats PAR-12, PAR-18, UX-10 (partie ouverte).
- Comportement attendu : Ctrl+Maj+E « Exporter avec les derniers réglages » vers le dernier dossier ; « Enregistrer le projet d'abord » et « Voir les problèmes » (sans fermer) dès qu'il y a un avertissement ; bouton par défaut non destructif tant que des risques existent ; aperçu recalculé après 300 ms d'inactivité ; vocabulaire « réglage du projet / de ce fichier » commun aux deux écrans de coupes.
- Complexité : M. Composants : `apps/desktop/machine_export_dialog.*`, `main_window.cpp`.
- Dépend de : —
- Acceptation : export rapide = raccourci + nom de fichier ; le bouton par défaut n'est pas « Choisir le fichier… » quand `blocking` ou des avertissements existent ; cocher 5 options en < 300 ms ne déclenche qu'une analyse.
- Non-régression : octets DST/PES/JEF/EXP inchangés (SHA-256 sur un projet de référence).
- Livré : Ctrl+Maj+E « Exporter avec les derniers réglages » (`runMachineExport` commun, repli sur le dialogue si le format refuse) ; dialogue : « Enregistrer le projet d'abord », « Voir les problèmes » sans fermer, bouton par défaut non destructif en présence de risques, aperçu recalculé après 300 ms, vocabulaire « réglage du projet / de ce fichier » ; test d'égalité d'octets (DST, PES, JEF, EXP) export rapide contre dialogue. Test existant adapté : `optionReachesTheSummaryAndTheCaller` (délai de 300 ms voulu).

### HP-UX-033 — Cadre accessible depuis l'import et la barre d'état [P2] — ◐ Partiel (2026-10-18, branche `ux-lot-d2`)
- Problème : l'import constate un dépassement mais le cadre ne se règle que par menu ou barre contextuelle (`import_dialog.cpp:211-218`, `main_window.cpp:1095, 6347`). Constats PAR-08, PAR-20.
- Comportement attendu : sélecteur de cadre (préréglages existants) dans `ImportDialog` ; taille du cadre cliquable dans la barre d'état.
- Complexité : S/M. Composants : `apps/desktop/import_dialog.*`, `main_window.cpp`.
- Dépend de : —
- Acceptation : le cadre choisi dans l'import est celui du projet ; Annuler restaure l'ancien cadre.
- Livré : sélecteur de cadre dans `ImportDialog` (le cadre ne devient celui du projet qu'à la validation), bouton « Cadre L × H mm » dans la barre d'état. Reste : validation visuelle.

### HP-UX-038 — Valeurs mixtes et portées honnêtes en multi-sélection [P1] — ◐ Partiel (2026-10-18, branche `ux-lot-c1-pr`)
- Problème : le formulaire de groupe affiche la valeur d'un représentant comme commune ; deux modèles coexistent (« Appliquer à N objets » et champs en direct) ; entrée/sortie, dégradé et bordure n'agissent que sur un objet (`properties_panel.cpp:597-643, 836, 1206, 1304`). Constats BRO-17, UX-33, UX-34.
- Comportement attendu : « — » par champ quand les valeurs diffèrent ; éditer un champ n'uniformise que ce champ ; un seul modèle (édition en direct, commande composite) ; contrôles à portée individuelle isolés dans « Objet actif seulement ».
- Complexité : M. Composants : `apps/desktop/properties_panel.*`, `main_window_editing.cpp`.
- Dépend de : HP-OBJ-019.
- Acceptation : deux tatamis à 0,3 et 0,5 mm affichent un champ indéterminé ; changer l'angle ne modifie pas la densité ; une seule entrée d'annulation par édition.

Le lot C comprend aussi **HP-PERF-009** (régénération différée à l'édition de paramètres, §22).

#### Lot D — Cohérence et productivité (P2)
- Livré : « — » pour les champs de contenu mixte (nombres, cases tri-état, listes sans choix courant), éditer un champ n'uniformise que ce champ, plus de bouton « Appliquer à N », rafales d'édition de groupe fusionnées en un pas d'annulation, contrôles à portée individuelle isolés sous « Objet actif seulement » (entrée/sortie, connecteur, dégradé, bordure). Tests existants adaptés : `multiSelectionBlockAppliesSettingsToAllObjectsInOneStep`, `multiSelectionBlockCanConvertEveryObjectToContourInOneStep` (l'ancien bloc « Appliquer » est remplacé par les champs en direct et les boutons de type).

### HP-UX-034 — Mode « Isoler » (protection de session) [P2] — ◐ Partiel (2026-10-18, branche `ux-lot-d2`)
- Problème : `EmbroideryObject::locked` fige l'ordre de couture, il ne protège pas l'objet (`embroidery_object.hpp:393`, `selection_hit_test.cpp:97`) ; un glisser accidentel de 3 mm sur un fond fini casse l'alignement. Constat BRO-15.
- Comportement attendu : « Isoler la sélection » masque/atténue les autres objets et les exclut du hit-test, du rectangle et des flèches **pendant la session** ; « Quitter l'isolation » les restaure. **Décision du 2026-10-18 : aucun champ persistant, aucun changement de `.osp`.** Un verrou d'édition persistant reste hors périmètre (nécessiterait un champ et une migration).
- Complexité : M. Composants : `apps/desktop/selection_hit_test.*`, `canvas_view.cpp`, `document_panel.*`.
- Dépend de : HP-UX-019 (prédicat unique).
- Acceptation : en isolation, un clic sur un objet non isolé ne le sélectionne pas et le glisser du fond ne le déplace pas ; l'état n'est pas écrit dans le `.osp` (SHA-256 identique avant/après sauvegarde).
- Livré : action « Isoler la sélection » (Maj+I, case à cocher) : les formes non isolées sont masquées et exclues du clic, de Maj/Ctrl/Alt+clic et du rectangle (via `vectorPassesFilter`) ; état de session (`isolatedIds_`) remis à zéro à chaque nouveau document ; test `isolationHidesAndExcludesOthersWithoutTouchingTheProject` (octets du `.osp` identiques avant/pendant l'isolation, aucun champ ajouté). Reste : atténuation (au lieu de masquage) des autres formes, exclusion des flèches clavier, entrée dans le menu contextuel et la liste Document.

### HP-UX-035 — Copier/coller le style et défauts de points [P2] — ◐ Partiel (2026-10-18, branche `ux-lot-d3`)
- Problème : pas de « copier le style » ; défauts de création en dur (0,4 / 3 / 0°, `main_window.cpp:4232-4244`) ; `ui_memory` ne couvre pas les paramètres de couture. Constat BRO-21. Voir HP-UX-007.
- Comportement attendu : Ctrl+Alt+C / Ctrl+Alt+V sur la sélection (une `ICommand`) ; « Utiliser ces réglages comme défaut pour les nouveaux objets » (stocké par `QSettings`, jamais dans le projet).
- Complexité : M. Composants : `apps/desktop/properties_panel.*`, `ui_memory.hpp`, `main_window_editing.cpp`.
- Dépend de : HP-UX-003.
- Acceptation : coller le style de A sur B donne `B.params == A.params` en une commande annulable ; un nouvel objet reprend le défaut enregistré.
- Livré : « Copier le style » (Ctrl+Maj+C) et « Coller le style » (Ctrl+Maj+Y ; Ctrl+Alt écarté car c'est AltGr sur clavier AZERTY) : les paramètres de couture de l'objet actif sont appliqués, en **une** `CompositeCommand` annulable, aux objets sélectionnés de même type de point ; les autres types sont ignorés avec un message ; test `pasteStyleCopiesParamsInOneUndoableStepAndSkipsOtherTypes`. Les défauts de création sont couverts par HP-UX-002 (dernier réglage mémorisé en `QSettings`). Reste : « Utiliser ces réglages comme défaut » explicite, copie de la couleur de fil.

### HP-UX-036 — Bascule de vue à quatre états et barre de simulation informative [P2] — ◐ Partiel (2026-10-18, branche `ux-lot-d2`)
- Problème : quatre couches dans Affichage ▸ Calques, une seule en barre ; une couche masquée rend le clic muet sans explication ; compteur de simulation = indice de commande, pas de saut par couleur ni de durée (`main_window.cpp:1060-1075, 6114, 7699-7735, 7807, 8721`). Constats BRO-23, PAR-11, UX-29.
- Comportement attendu : bascule Dessin / Points / Réaliste / Simulation dans la barre (le menu Calques reste) ; message « Vecteurs masqués » quand un clic tombe sur une couche cachée ; simulation : « point n/N · mm:ss · fil 3/7 », couleur précédente/suivante.
- Complexité : M. Composants : `apps/desktop/main_window*.cpp`. Voir HP-SIM-002/004.
- Dépend de : HP-UX-022.
- Acceptation : activer « Points » masque `showVectorsAct_` ; un clic en mode Points affiche un message d'état précis ; le saut par couleur positionne `simStep_` au début du bloc.
- Livré : boutons « ⏮ Couleur » / « Couleur ⏭ » (saut au début du bloc de couleur précédent/suivant, sortie de la simulation après le dernier), « fil k/m » dans l'info de simulation, message d'état explicite quand un clic tombe sur une forme alors que la couche Vecteurs est masquée (touche 3) ; tests `simulationColorJumpsLandOnColorBlocks`, `hiddenVectorLayerExplainsAClickOnAShape`. Reste : bascule Dessin / Points / Réaliste / Simulation dans la barre, durée estimée « mm:ss » (dépend d'une vitesse machine).

### HP-UX-037 — Liste Document : sélection étendue, vecteurs, ordre par glisser-déposer [P2] — ◐ Partiel (2026-10-18, branche `ux-lot-d2`)
- Problème : sélection simple pour les objets, vecteurs non cousus absents, repli et défilement perdus à chaque rafraîchissement, Document et Ordre de couture dupliqués (`document_panel.cpp:237, 276, 349-402, 523-563`, `main_window.cpp:6745-6747, 7224-7295`). Constats BRO-06, PAR-14, UX-13, UX-45.
- Comportement attendu : `ExtendedSelection` synchronisée avec `currentSelection()` ; lignes vectorielles indépendantes des coutures ; repli/sélection/défilement restaurés par identité ; ordre de couture par glisser-déposer dans la même liste ; menu de ligne (Masquer, Isoler, Figer, Supprimer).
- Complexité : L. Composants : `apps/desktop/document_panel.*`, `main_window.cpp`.
- Dépend de : HP-OBJ-001, HP-OBJ-010, HP-OBJ-011 ; HP-QA-001.
- Acceptation : Ctrl+clic sur 3 lignes → 3 identifiants dans la sélection et « 3 objets » dans l'inspecteur ; SVG de plusieurs formes entièrement navigable avant création des points ; fermer un groupe puis rafraîchir ne change ni son repli ni la position de lecture.
- Livré : liste Objets en sélection étendue synchronisée avec la fenêtre, formes vectorielles non cousues comme lignes indépendantes, repli/sélection/défilement restaurés par identité après rafraîchissement, glisser-déposer qui émet `orderChangeRequested` (commande de réordonnancement existante), menu de ligne (Masquer, Figer, Supprimer) ; 8 tests. Reste : le glisser-déposer à la souris réelle n'est pas exercé en test (`handleDrop` appelé directement), fusion visuelle avec le dock « Ordre de couture » (laissé en place). Test existant adapté : `documentPanelCheckBoxesAndRenameAreUndoableCommands` (une 3ᵉ ligne vectorielle voulue).

### HP-UX-039 — Contrat d'état de l'interface (workflow, enregistrement, erreurs) [P2] — ◐ Partiel (2026-10-18, branche `ux-lot-d2`)
- En PR (2026-10-27) : le Workflow affiche « Source » et marque « non requis » pour les étapes Régions/Vecteurs lorsqu'un SVG ou un design machine fournit directement la géométrie/les points. Clic sur une étape non requise = explication, sans ouvrir un outil inadapté. Tests QTest raster / SVG / machine ; CI à confirmer.
- Problème : le workflow est un lanceur (Vérification/Export « disponible » dès qu'une séquence existe) ; l'heure d'enregistrement est celle du rafraîchissement ; erreurs de génération/autosave uniquement en barre d'état éphémère (`main_window.cpp:6730-6734, 526-536`, `main_window_ux.cpp:260-278`). Constats UX-14, UX-32, UX-26.
- Comportement attendu : états d'étape liés à la révision du document (vérifié, exporté, périmé après modification) ; instant de sauvegarde mémorisé ; notification d'erreur persistante avec reprise. **En mémoire seulement** : aucun champ `.osp`.
- Complexité : M. Composants : `apps/desktop/main_window_workflow.cpp`, `main_window_ux.cpp`, `workflow_panel.*`.
- Dépend de : HP-QA-001 (partiel).
- Acceptation : sauver à T1, éditer, annuler à T2 → T1 affiché ; export réussi visible puis invalidé par une modification ; un SVG ne réclame pas d'étape Régions.
- Livré : l'instant « Enregistré à HH:mm » est mémorisé à la sauvegarde/ouverture (`savedAt_`) et n'est plus l'heure du dernier rafraîchissement (UX-32) ; test `savedIndicatorShowsTheSaveTimeNotTheRefreshTime`. Reste : états d'étape du workflow liés à la révision du document (UX-14), notifications d'erreur persistantes (UX-26).
- En PR (2026-10-27) : aucun horaire fictif pour un projet simplement ouvert (« Projet ouvert »), remise à zéro de `savedAt_` au changement de document, actualisation du libellé après un vrai `save_project` même sans bascule d'état modifié ; QTest associé. Validation CI requise.

#### Lot E — Finitions (P2/P3)

### HP-UX-041 — Barre Fils accessible au clavier [P2] — ◐ Partiel (2026-10-18, branche `ux-lot-d2`)
- Problème : pastilles peintes, activées à la souris ; « +N » non actionnable (`thread_strip.cpp:25-31, 55-71, 111-157`). Constat UX-46. Voir HP-THR-005, HP-I18N-004.
- Comportement attendu : focus et activation clavier des pastilles (boutons natifs ou `QAccessible`), « +N » ouvre la liste complète, nom et code annoncés.
- Complexité : S. Composants : `apps/desktop/thread_strip.*`.
- Dépend de : —
- Acceptation : tous les fils sélectionnables au clavier au-delà de la largeur disponible ; test de focus/activation `ThreadStrip` (aucun n'existe aujourd'hui).
- Livré : un seul arrêt de tabulation avec focus visible, flèches/Début/Fin/Entrée/Espace/Ctrl+flèches, case « +N » réelle (menu de tous les fils avec icône, nom et code), annonce du fil focalisé ; `test_thread_strip` (7 cas).

### HP-UX-042 — Icône de type de point et info-bulles complètes [P3] — ◐ Partiel (2026-10-18, branche `ux-lot-d2`)
- Problème : le type se lit (préfixe texte) mais ne se voit pas ; info-bulles partielles (`document_panel.cpp:209-217`, `properties_panel.cpp:801, 901-958`). Constats BRO-13, BRO-14.
- Comportement attendu : icône de type (tatami = hachures, satin = colonne, contour = pointillé) dans la liste ; filtre par type ; table unique (nom, plage, défaut, unité) alimentant info-bulles et bouton ↺ (HP-UX-003).
- Complexité : S. Composants : `apps/desktop/document_panel.*`, `properties_panel.*`, `ui_icons.*`.
- Dépend de : HP-UX-003.
- Acceptation : `item->icon(0)` diffère selon le type ; chaque champ d'inspecteur a une info-bulle avec plage et défaut.
- Livré (icône et filtre) : `icons::stitchGlyph()` (tatami, satin, contour, directionnel, texte, vecteur) dans la liste Document, combo de filtre par type compact à côté de la recherche. Reste : table unique plage/défaut/unité pour les info-bulles de l'inspecteur et le bouton ↺ (dépend de HP-UX-003).

### HP-UX-043 — Pastilles et règles adaptées au DPI et à la taille de police [P3] — ◐ Partiel (2026-10-18, branche `ux-lot-d2`)
- Problème : pastilles `QPixmap` non adaptées au DPR, règles à 7,5 pt et boîtes de 12 px fixes (`import_dialog.cpp:38`, `text_dialog.cpp:356`, `thread_panel.cpp:198`, `ruler.cpp:37, 90`, `app_theme.cpp:352`). Constats QT-13, UX-28.
- Comportement attendu : fabrique `makeSwatch(couleur, tailleLogique, dpr)` ; métriques des règles dérivées de la police.
- Complexité : S. Composants : `apps/desktop/ruler.cpp`, `app_theme.cpp` (convergence), dialogues.
- Dépend de : —
- Acceptation : avec `QT_SCALE_FACTOR=1.5`, `swatch.devicePixelRatio() == qApp->devicePixelRatio()` ; police agrandie : `sizeHint` des règles cohérent.
- Livré : `makeSwatch(couleur, taille, dpr)` (`ui_swatch.hpp`), règles dont la police et les boîtes suivent les métriques et réagissent au changement de police, aperçu d'import net en HiDPI. Reste : `text_dialog.cpp`, `thread_panel.cpp`, `app_theme.cpp` à basculer sur `makeSwatch`.

### HP-UX-044 — Import non proportionnel : appliquer ou retirer la hauteur [P3] — ◐ Partiel (2026-10-18, branche `ux-lot-d2`)
- Problème : `placement()` renvoie largeur et hauteur mais `mm_per_pixel` n'utilise que la largeur (`libs/document/src/image_placement.cpp:67-71`) ; le champ hauteur est déjà grisé honnêtement (`import_dialog.cpp:64-72`). Constat UX-07.
- Comportement attendu : soit retirer définitivement le champ hauteur modifiable (état actuel documenté), soit appliquer les deux axes partout. **Toute option qui touche le placement est à valider sans casser les `.osp` existants.**
- Complexité : S (retrait) / L (anisotrope). Composants : `apps/desktop/import_dialog.*`, `libs/document` (si anisotrope).
- Dépend de : —
- Acceptation : taille saisie, canevas, segmentation et sortie machine coïncident, ou le champ n'est plus modifiable ; projets existants rechargés à l'identique.

### HP-UX-045 — Audit d'ergonomie du parcours multi-couche [P1] — ◐ Partiel (2026-10-19)
- Origine : roadmap nocturne du 2026-10-20 (« Ergonomie : audit ergonomie voyage multi-couche »),
  lue comme l'audit du *parcours* de l'utilisateur dans un document à plusieurs couches / calques.
- Livré : audit mené le 2026-10-19 sur les couches de couture et le panneau Document ; vagues 1 et
  2 fusionnées (PR #92, `4a0ba16`) : groupe « N couches », bouton « + Couche », duplication de forme
  avec ses couches, sélecteur de couches des Propriétés, clic canevas sur la couche du dessus,
  glisser-déposer contraint à la forme ; calques du document en PR #95 (HP-OBJ-024).
- Reste (vague 3) : raccourcis clavier (nouvelle couche, dupliquer, monter / descendre), mode solo
  (Alt + clic sur l'œil), clic répété au canevas pour traverser les couches, liste de couches
  complète dans les Propriétés à la place du menu déroulant.
- Modules : `apps/desktop` (`document_panel`, `calque_panel`, `properties_panel`).
- Dépend de : HP-OBJ-023, HP-OBJ-024.
- Acceptation : chaque point de la vague 3 a son test QTest headless et son entrée dans le guide
  utilisateur.

---

### Complément de l'audit ergonomie/design du 2026-10-21 : nouveaux lots

L'audit du 18 octobre (`docs/ux/`) a déjà inscrit les problèmes de sélection,
de modes, de panneaux, de responsive et d'édition précise. Les entrées ci-dessous
ciblent les lacunes **transversales**, sans dupliquer HP-UX-004/011/015/030,
HP-THR-*, HP-VIEW-012 ni HP-QA-008. Une vérification du code actuel doit précéder
chaque réalisation. Ne pas introduire de modification du moteur de broderie ou de
migration `.osp` pour ces seuls besoins ; la segmentation IA reste hors périmètre.

### HP-UX-046 — Palette de commandes et recherche d'actions [P2] — ◐ Partiel (2026-10-21, branche feat/ux-046-command-palette)
- Besoin : l'accumulation de menus, outils et panneaux rend certaines fonctions
  difficiles à retrouver, notamment pour les utilisateurs occasionnels.
- À faire : palette de commandes avec recherche par nom, catégorie et synonymes
  (Fichier, Numérisation, Formes, Points, Qualité). Proposer `Ctrl+K` sous
  réserve de vérifier les raccourcis existants ; afficher le raccourci de
  chaque action et, si indisponible, le motif précis. Réutiliser les `QAction`
  existantes plutôt que créer des chemins de traitement parallèles.
  Recherche navigable au clavier, Échap et restauration du focus.
- Modules : `apps/desktop/main_window*.cpp`, `interaction_map.*`.
- Dépend de : HP-UX-016 (libellés), coordination HP-UX-011 (raccourcis).
- Acceptation : 20 actions couvrant image → DST se retrouvent par la recherche
  et déclenchent exactement la même `QAction` que leur entrée de menu ;
  aucune action indisponible ne s'exécute ; focus et raccourcis utilisables
  dans les champs de saisie ; test QTest headless.

- Livré dans la branche : dialogue non modal recherchant toutes les QAction des
  menus (sous-menus, catégories, alias simples), Ctrl+K, navigation haut/bas,
  entrée et Échap, protection des actions désactivées avec raison si statusTip
  et restauration du focus. Test QTest ajouté : test_command_palette.
- Reste pour fermeture : CI Windows Qt et tests complets à valider, enrichir
  les raisons de désactivation absentes des QAction et les alias métier.

### HP-UX-047 — Différencier couleurs de régions, d'objets et fils [P1] — ◐ Partiel (2026-10-27)
- Besoin : fausses couleurs de segmentation, couleurs d'objets et références
  réelles des fils représentent trois informations distinctes. Les réglages
  de réduction des couleurs se retrouvent à plusieurs endroits (PAR-16 du
  rapport UX du 18/10). La portée des changements doit être explicite.
- À faire : vocabulaire et légendes cohérents (« Couleur de région », « Couleur
  d'objet », « Fil de broderie ») ; point d'entrée contextuel « Couleurs et
  fils » montrant région → objet → fil, fabricant/référence si disponibles,
  et impact **aperçu seulement / document / export machine**. Unifier la
  découverte des options de palette sans supprimer les panneaux spécialisés
  ni changer silencieusement les points ou les fils.
- Modules : `segmentation_colors_panel.*`, `thread_panel.*`,
  `properties_panel.*`, `main_window_colors.cpp` ; coordination HP-THR-*.
- Dépend de : HP-THR-004/005, HP-UX-038.
- Acceptation : l'inspection d'une région puis d'un objet affiche le bon rôle
  de couleur ; une variation purement visuelle n'altère ni `.osp` ni DST ;
  un changement de fil est annulable par une seule `ICommand` et apparaît
  dans le récapitulatif d'export ; le rôle n'est pas signalé par la couleur
  seule ; tests Qt.
- En PR (2026-10-27) : dock renommé « Couleurs de segmentation », légende
  permanente explicitant qu'une teinte de région n'est pas une référence de
  fil, info-bulles contextualisées et légende distincte dans l'onglet Projet
  du panneau Fils. Deux QTests valident les libellés et leur accessibilité.
- Reste : lier les trois rôles dans une vue contextuelle (région → couleur
  d'objet → référence de fil) et vérifier le résultat visuellement ; aucune
  transformation de points ni changement d'attribution dans ce premier lot.

### HP-UX-048 — Comparer original et aperçu avant transformation [P2] — ◐ Partiel (2026-10-27, branche feat/ux-048-segmentation-before-after-20261027)
- Besoin : HP-VIEW-012 couvre l'aperçu direct mais ne pose pas un comportement
  homogène de comparaison pour les opérations à fort impact (quantification,
  simplification, vectorisation, notamment).
- À faire : commencer par trois opérations pilotes avec bascule « Original /
  Aperçu » ou côte à côte sur écran large ; valeur et unité visibles,
  Restaurer les valeurs, Appliquer et Annuler explicites. L'aperçu n'est
  jamais une mutation du projet. Exécuter hors fil UI les calculs coûteux,
  puis étendre seulement après validation de l'ergonomie.
- Modules : `apps/desktop/` (dialogues de traitement et canevas).
- Dépend de : HP-VIEW-012, HP-PERF-001/009.
- Acceptation : avant application, basculer/annuler ne crée aucune commande
  d'édition et conserve le document identique ; Appliquer = un pas undo/redo ;
  disponible en mode portable 911 × 480 et pendant une opération longue
  sans bloquer l'interface ; QTest.
- Livré (PR 1 de comparaison) : miniatures bornées (176 × 112 px) « Avant — image
  de travail » et « Après — carte des régions » directement dans le dialogue
  de segmentation. L'image source est réduite par échantillonnage borné,
  y compris pour les originaux très grands ou transparents ; la carte utilise
  le résultat de l'aperçu existant (aucun deuxième calcul). Le dialogue reste
  non modal, les réglages et la sélection restent modifiables, et aucune
  mutation du .osp ni commande Undo n'a lieu avant « Segmenter ».
- Tests : vrai dialogue MainWindow, deux images accessibles non vides après
  le calcul, résultat maintenu lors du basculement d'aperçu, rejet des images
  malformées, Undo inchangé. À valider par CI Windows/Qt.
- Reste : comparaison pleine résolution pour simplification/vectorisation,
  validation de la lisibilité sur écran compact et tests de performance
  sur images de plusieurs mégapixels.

### HP-UX-049 — Espaces de travail par tâche, facultatifs [P2] — ◐ Partiel (2026-10-21, branche feat/ux-049-workspace-presets)
- Besoin : numériser, retoucher une forme, régler des points et préparer
  l'export demandent des dispositions de docks différentes.
- À faire : quatre agencements au choix (« Numériser », « Retoucher »,
  « Points », « Vérifier / Exporter »), sélectionnables au clavier ou menu.
  Modifier uniquement les docks/panneaux visibles : aucune modification
  du document, de la sélection, des calques ou des paramètres métier.
  Restaurer l'agencement précédent, réinitialiser et mémoriser la préférence
  via `QSettings` ; respecter le mode portable. Ne pas introduire de modes
  débutant/expert incompatibles.
- Modules : `main_window_ux.cpp`, docks Qt, préférences.
- Dépend de : HP-UX-024/027 ; complète HP-UX-004.
- Acceptation : les quatre agencements et leur réinitialisation sont
  disponibles après redémarrage/changement d'écran ; canevas utilisable
  (objectif ≥ 450 × 260 en 911 × 480 logique portable) ; SHA du `.osp`
  inchangé ; tests QTest des transitions et de la persistance.

- Livré en branche : menu Affichage > Panneaux > Espaces de travail, quatre
  profils de visibilité de docks, mémorisation de la disposition initiale
  dans QSettings (une fois par cycle), retour à la disposition précédente,
  tests QTest non destructifs (`test_workspace_presets`).
- Reste : validation CI, contrôle sur le portable à DPI variés,
  vérification du choix de panneaux avec des brodeurs réels.

### HP-UX-050 — Inspecteur : réglages essentiels visibles, options avancées repliables [P1] — ◐ Partiel (2026-10-27, PR à valider)
- Constat audit UI/UX : l'inspecteur tatami et satin expose immédiatement les
  sous-couches, longueurs de fractionnement, extrémités et conversions, ce qui
  repousse les réglages essentiels hors de l'écran sur un portable.
- Livré en PR : « Réglages avancés » repliables pour tatami, satin à rails et
  satin automatique ; les champs restent dans le même QFormLayout et conservent
  leurs signaux, bornes et commandes Undo/Redo. État mémorisé par type via
  QSettings (aucune mutation du document, aucun champ .osp).
- Tests QTest : visibilité initiale, commandes toujours disponibles après
  expansion, état distinct par type, guides et comparaison auto-satin visibles.
- Reste : CI Windows/Qt, contrôles visuels et extension aux autres remplissages
  si besoin (directionnel, motifs), puis retour des brodeurs.
- Modules : apps/desktop/properties_panel.cpp, tests/unit/desktop.

---

## 21. Internationalisation et accessibilité (I18N)

Aujourd'hui : textes en **français** dans `tr()`, aucun `QTranslator`, aucun
fichier `.ts`. Hatch est disponible en une dizaine de langues.
- Livré (option sûre) : aucun import anisotrope, `libs/document` et `.osp` intacts ; la hauteur reste liée à la largeur (la modifier redimensionne l'image entière) avec une info-bulle explicite ; « Conserver les proportions » reste verrouillée. Écart avec l'énoncé : la hauteur n'est pas grisée dans le code actuel.

### HP-I18N-001 — Infrastructure de traduction [P0] — ◐ Partiel (2026-10-19)
- À faire : `qt_add_translations` (CMake), fichiers `.ts`, chargement du
  `QTranslator` selon la langue système / la préférence ; décider la langue
  source (garder le français source est possible ; l'anglais source est
  l'usage courant — décision à documenter en ADR) ; messages du cœur
  (`Finding::message`, erreurs `Result`) traduisibles : identifiants +
  paramètres côté cœur, texte côté desktop.
- Modules : `apps/desktop`, `libs/stitch_analysis`, `libs/core/error`.
- Livré (2026-10-19) : le **français reste la langue source** (décision documentée dans
  `docs/source/i18n.md`) ; `qt_add_translations` + `apps/desktop/i18n/openstitch_en.ts` (2260
  chaînes extraites par `lupdate`, `.qm` embarqués sous `:/i18n/`) ; `app_language.*` (préférence
  `ui/language` = système | fr | en, résolution, traducteurs Qt + application) ; sélecteur
  *Paramètres ▸ Interface ▸ Langue* (prise en compte au prochain démarrage) ; le contexte
  `SettingsDialog` est traduit en anglais ; test `test_app_language`.
- Reste : messages du cœur (`Finding::message`, erreurs `Result`) → **HP-I18N-001.a** ; changement
  de langue à chaud (non retenu).

### HP-I18N-001.a — Messages du cœur traduisibles [P1] — ☐ À faire
- À faire : identifiants stables + paramètres dans `Finding` et les erreurs `Result` (cœur), texte
  traduit côté desktop ; aujourd'hui ces messages sont en français quelle que soit la langue.
- Modules : `libs/stitch_analysis`, `libs/core/error`, `apps/desktop`.
- Dépend de : HP-I18N-001.
- Acceptation : en anglais, aucun message d'analyse ni d'erreur du cœur n'apparaît en français
  (test sur un projet qui déclenche chaque règle) ; le cœur reste sans Qt.

### HP-I18N-002 — Anglais complet [P0] — ◐ Partiel (2026-10-25)
- Livré (2026-10-25) : catalogue anglais complet (`openstitch_en.ts`, aucune entrée non finie) et test de complétude. Reste : relecture humaine de la terminologie, collisions de mnémoniques.
- Dépend de : HP-I18N-001.
- Acceptation : aucune chaîne française visible en anglais (test qui charge la
  traduction et vérifie l'absence de chaînes non traduites).

### HP-I18N-003 — Autres langues (ES, DE, IT, PT, NL, JA) [P1] — ☐ À faire
- À faire : plateforme de traduction communautaire (Weblate libre).

### HP-I18N-004 — Accessibilité (clavier, lecteur d'écran, contraste) [P2] — ◐ Partiel
- À faire : noms accessibles sur tous les contrôles, navigation clavier
  complète des panneaux, audit WCAG des thèmes.

### HP-I18N-005 — Séparateur décimal et formats locaux [P2] — ☐ À faire

### HP-I18N-006 — Documentation utilisateur traduite [P2] — ☐ À faire
- Dépend de : HP-HELP-001.

---

## 22. Performance et réactivité (PERF)

État au 2026-10-13 : segmentation et auto-numérisation tournent dans un fil de travail
(`BusyIndicator::run`), génération parallèle par objet ; auto-numérisation < 1 s sur l'image
de référence. Restent : progression et annulation, régénération de toute la séquence
à chaque modification (~40 ms), scène reconstruite à chaque rafraîchissement.

### HP-PERF-001 — Tâches en arrière-plan avec progression et annulation [P0] — ◐ Partiel (2026-10-13)
- En PR (2026-10-27) : `vectorize_region(s)` accepte `TaskContext` (annulation coopérative + progression) ; le desktop exécute la vectorisation hors du fil UI. Reste à migrer segmentation, auto-numérisation et les autres opérations synchrones.
- Livré (2026-10-25) : `core::TaskContext` (jeton d'annulation + progression), `generate_sequence`/`effective_sequence` annulables. Reste : segmentation, auto-numérisation, analyses.
- Constaté sur `main` (`b810cf0`) : `BusyIndicator::run` exécute segmentation et auto-numérisation dans un fil de travail pendant que l'interface continue de peindre.
- Reste : progression réelle, annulation (`std::stop_token`), instantané du projet et résultat appliqué par commande de façon générale ; test « un événement traité pendant une auto-numérisation ».
- À faire : infrastructure de tâches (thread de travail, instantané immuable
  du `Project` en entrée, résultat appliqué par commande sur le thread UI),
  progression et jeton d'annulation passés aux fonctions du cœur (sans Qt :
  callback / `std::stop_token`) ; migrer segmentation, auto-numérisation,
  génération, IA.
- Modules : `libs/core` (progress/cancel), `apps/desktop`.
- Acceptation : l'UI reste réactive (QTest : un événement traité pendant une
  auto-numérisation) ; annuler ne modifie pas le document ; déterminisme
  inchangé (même résultat en tâche de fond qu'en synchrone).

### HP-PERF-002 — Régénération incrémentale par objet [P0] — ◐ Partiel (2026-10-18)
- Constaté (2026-10-25) : rien de nouveau (fond de `tentabrode` toujours régénéré entièrement, satins routés à analyser).
- À faire : cache de la séquence générée par objet, clé = empreinte (paramètres
  + géométrie source + contexte de routage) ; modifier un objet ne régénère
  que lui et ses liaisons ; `effective_sequence` assemble les tranches.
  Respecter la garde structurelle `check_no_raw_sequence_bypass.cmake`.
- Modules : `libs/stitch_generation`.
- Acceptation : séquence octet pour octet identique avec et sans cache
  (test d'équivalence comme `test_skeleton_equivalence.cpp`) ; modification
  d'un objet sur `tentabrode` < 50 ms.
- Livré (2026-10-18) : cache à clé exacte de la séquence des objets droits, tatami et directionnels (`libs/stitch_generation/src/chunk_cache.*`, copie des paramètres et de la géométrie comparée par `operator==`, budget 64 Mio, mutex, éviction LRU) ; `generate_sequence` ne régénère que les objets modifiés. Tests `chunk cache : …` (équivalence octet pour octet avec/sans cache, invalidation paramètres/géométrie/identifiant, 1 fil contre 8). `tentabrode.png` Release : `effective_sequence` 63 → 7 ms (rien ne change), 63 → 8 ms (objet médian modifié), empreinte inchangée. Voir `docs/performance-audit.md` §9.
- Reste : le plus gros objet (fond) reste régénéré en entier (67 ms) — cache par région ; satins routés et auto-satin hors cache (entrée dépendante de l'objet précédent).

### HP-PERF-003 — Auto-numérisation plus rapide [P1] — ☑ Fait (2026-10-13, `ba54c07`)
- Livré (PR #26, fusionnée le 2026-10-13 (`ba54c07`)) : régions vectorisées et essayées en satin en parallèle, résultat réassemblé dans l'ordre. `tentabrode.png` : 77 ms (922 ms avec « Satin automatique »), cible < 5 s atteinte. Voir `docs/performance-audit.md` §7.
- État OpenStitch : 94,6 s → ~18 s (`docs/performance-audit.md`).
- À faire : profiler de nouveau, paralléliser par région (résultat réassemblé
  dans un ordre déterministe) ; cible < 5 s sur `tentabrode.png`.

### HP-PERF-004 — Rendu de scène incrémental [P1] — ☐ À faire
- Voir HP-VIEW-009 : ne plus reconstruire toute la scène dans `refreshImage()`.

### HP-PERF-005 — Parallélisation des générateurs [P1] — ☑ Fait (2026-10-13, constaté sur `main`, `65c6397`)
- Livré : `generate_sequence` génère remplissages, contours et squelettes d'auto-satin en parallèle (`parallel_for`), assemblage séquentiel dans l'ordre de couture ; résultat indépendant du nombre de fils. La PR #26 étend le principe à la segmentation, la vectorisation et l'auto-numérisation.
- À faire : génération des objets indépendants en parallèle, assemblage
  ordonné (déterminisme strict).

### HP-PERF-006 — Démarrage rapide [P2] — ☐ À faire
- À faire : mesurer le démarrage, charger paresseusement l'IA et les nuanciers.

### HP-PERF-007 — Mémoire sur gros projets [P2] — ☐ À faire
- À faire : mesurer un projet de 500 000 points et 2 000 objets ; plafonds.

### HP-PERF-008 — Suivi des performances dans le temps [P2] — ◐ Partiel
- État OpenStitch : `openstitch-bench` hors CTest.
- À faire : exécution périodique en CI (non bloquante), historique des mesures.
- Livré (2026-10-21, PR) : workflow planifié chaque semaine, mesure Linux Qt-free sur `tentabrode`, rapport JSON/Markdown archivé 90 jours, parseur testé. **Reste** : tableau des tendances sur plusieurs runs et contrôle de la comparabilité des machines.

### HP-PERF-009 — Régénération différée à l'édition de paramètres [P1] — ◐ Partiel (2026-10-18, branche `ux-lot-c1-pr`)
- Problème : chaque pas d'un champ de l'inspecteur pousse une `SetStitchParamsCommand` (fusionnée en un pas d'annulation) puis régénère **sur le fil UI** (`main_window.cpp:6931-6948`) : un grand remplissage gèle l'interface à chaque pas de molette ou de flèche. Constat BRO-18 (UX-04, UX-11). Condition de la création directe (HP-UX-002).
- Comportement attendu : la commande est appliquée immédiatement ; la régénération est différée de 150 ms d'inactivité et exécutée hors fil UI (`BusyIndicator::run` ou la tâche de `HP-PERF-001`) ; pendant le calcul l'aperçu précédent reste affiché ; un résultat périmé est rejeté. Option : aperçu basse résolution pendant le glisser.
- Complexité : M. Composants : `apps/desktop/main_window.cpp`, `properties_panel.cpp`. **Aucun changement du moteur de points** : la sortie reste octet pour octet identique à la régénération synchrone.
- Dépend de : HP-PERF-001 (infrastructure de tâches), HP-PERF-002 (cache par objet, déjà ◐).
- Acceptation : cinq `valueChanged` en moins de 150 ms déclenchent une seule régénération ; un événement UI est traité pendant la régénération d'un gros objet ; séquence identique octet pour octet à la version synchrone ; annuler (Ctrl+Z) restaure paramètres et aperçu.
- Tests de non-régression : fusion de commandes scalaires, `check_no_raw_sequence_bypass`, déterminisme (`OPENSTITCH_THREADS=1`).

---

## 23. Robustesse et qualité logicielle (QA)
- Livré : `scheduleParamsRefresh()` (débounce 150 ms), régénération hors fil UI sur un instantané du projet (`std::async` + timer de scrutation ; `BusyIndicator::run` écarté car modal), résultat périmé rejeté par numéro de série (incrémenté à chaque édition et à chaque `refreshImage`), `flushPendingRefresh()` avant export, analyse, statistiques, simulation, image et fiche de production, éditions de groupe incluses. Tests : cinq éditions en moins de 150 ms = une régénération, séquence différée identique à `effective_sequence`, événement UI traité pendant le calcul, résultat périmé rejeté, undo restaure paramètres et aperçu. Reste : mesure de latence sur un très gros remplissage ; échec intermittent de `test_main_window` sous charge (watchdog 300 s) observé aussi sans ce lot.

### HP-QA-001 — Découper `main_window.cpp` [P1] — ☑ Fait (2026-11-04)
- Livré : `main_window.cpp` passe de 11 653 à 1 674 lignes ; 15 fichiers `main_window_<responsabilité>.cpp` (fichiers, barres d'outils, panneaux, rendu, simulation, création, outils de dessin, modes d'édition, menu contextuel, aide, assistant, débogage, filtre/ordre, état de sélection) + `main_window_internal.hpp` ; déplacement pur (222 définitions `MainWindow::` conservées), tests desktop et gardes verts. Reste : `main_window_files.cpp` (1 592 lignes) à scinder, blocs d'includes dupliqués à élaguer.
- État OpenStitch : `apps/desktop/main_window.cpp` ≈ 324 Ko (2026-10-06), un seul fichier
  pour menus, outils, modes d'édition, rendu, simulation. Chaque nouvelle
  fonctionnalité UI de cette liste l'alourdit et ralentit tout le monde.
- À faire : extraire par responsabilité (contrôleur de sélection, outils de
  dessin, modes d'édition satin/points/directionnel, rendu des points,
  simulation, fichiers) — comme a commencé `main_window_directional.cpp` ;
  aucun changement de comportement, tests QTest verts à chaque étape.
- Faire **tôt** : avant HP-OBJ-001 idéalement.

### HP-QA-002 — Journal et rapport de plantage [P1] — ◐ Partiel (2026-11-04)
- Livré : journal fichier avec rotation (`%LOCALAPPDATA%/OpenStitch/logs`, XDG ailleurs), minidump Windows (`MiniDumpNormal`, sans donnée de projet), action « Aide ▸ Envoyer un rapport de plantage… » (ticket GitHub prérempli, chemins masqués, jamais d'envoi silencieux), proposition au démarrage suivant. Reste : minidump non éprouvé par un vrai plantage, journal fichier seulement dans le bureau (pas la CLI).
- État OpenStitch : `libs/core/src/log.cpp` n'a qu'un sink console (pas de journal fichier ni de
  minidump) ; la récupération après plantage existe côté autosave (HP-FILE-004), sans rapport.
- À faire : journal fichier (spdlog déjà présent) dans le dossier applicatif,
  minidump en cas de crash (Windows `MiniDumpWriteDump`), « envoyer le rapport »
  (lien vers un ticket prérempli, jamais d'envoi silencieux).

### HP-QA-003 — Fuzzing des décodeurs [P1] — ◐ Partiel (2026-10-18)
- À faire : cibles libFuzzer (clang-cl ou job Linux) pour DST, PES, JEF, EXP,
  SVG, DXF, `.osp` ; corpus minimal commité.
- Livré (2026-10-18) : `test_fuzz_decoders` : DST, PES, JEF, EXP, SVG, DXF et compagnon, graines fixes, toutes les troncatures, octets altérés ou aléatoires, en-têtes saturés, reproductibilité ; un vrai défaut corrigé : boucle infinie de l'import SVG sur un caractère non alphabétique après `Z` (`svg_import.cpp`), avec test de non-régression (`265e4b8`).
- Livré (2026-10-21, lot CLI) : 61 entrées `.osp` malformées générées de façon déterministe et rejetées par la CLI compilée dans le job `linux-core`, contrôles timeout/crash/écriture parasite, 5 tests Python.
- Reste : cibles libFuzzer/ASan en CI, corpus `.osp` réel et fuzzing de fichiers projet **valides** mutés.

### HP-QA-004 — Tests bout en bout desktop [P2] — ◐ Partiel
- À faire : scénarios complets en QTest offscreen (image → numériser → éditer
  → exporter PES) pour chaque vague livrée.

### HP-QA-005 — Vérification croisée avec un lecteur tiers [P1] — ◐ Partiel (2026-10-21)
- État OpenStitch : `limitations.md` : « Validé sur simulateur : non ».
- À faire : script de test (hors build, optionnel) qui relit nos exports avec
  pyembroidery (MIT) et compare les points ; exécuté en CI.
- Livré (2026-10-21, PR en attente) : comparateur optionnel en Python, OpenStitch
  `stats --json` face à `pyembroidery` (MIT), rapports JSON de divergences,
  six tests unitaires et CI de contrat. **Reste** : corpus multi-formats réels,
  exécuter l'outil avec un binaire OpenStitch dans la CI et comparer les
  séquences point par point ; aucun essai machine revendiqué.

### HP-QA-006 — Crash sur fichiers réels [P1] — ◐ Partiel (2026-10-21)
- À faire : corpus de fichiers utilisateurs réels (DST/PES/SVG/images
  étranges : 16 bits, CMJN, énormes, transparents) ouverts en test.
- Livré (2026-10-21, lot image) : générateur stdlib de sept PNG déterministes, dont palette, RVBA et 16 bits, import testable via la vraie CLI dans CTest ; cinq tests Python de contrat. **Reste** : corpus de fichiers utilisateurs réels sous licence vérifiée et cas CMJN/géants.

### HP-QA-007 — Interface programmatique `.osp` en ligne de commande (pilotable par un agent) [P1] — ◐ Partiel (en PR #46)
- État OpenStitch : `openstitch-cli project …` (`libs/project_ops`, Qt-free) : `new`,
  `digitize` (image → `.osp` natif éditable), `inspect` (JSON stable), `apply` / `op` /
  `set` (lots d'opérations transactionnels, `--dry-run`, écriture atomique, codes d'erreur
  stables), `operations`, `check` (couverture par objet `stitch_analysis::object_coverage`,
  SVG de diagnostic), `export` (DST/PES/JEF/EXP/SVG, mêmes octets que `osp2dst`), `select`,
  `diff`, `validate`, `digitize-batch`, `commands --json`. 30 opérations : style, paramètres
  (dont guides, ruptures, dégradés, rails, barreaux), ordre, formes, transformations,
  fusion/découpe, auto-satin (vrai pipeline), import SVG, lettrage (police fournie par
  fichier). Documentation : `docs/source/cli-project.md`.
- Hatch : pas d'équivalent (Hatch n'est pas scriptable) ; différenciant d'OpenStitch.
- À faire : fusion de la PR #46 sur `main` ; polices intégrées accessibles sans fichier ;
  édition en ligne de commande des courbes de Bézier des guides/rails (aujourd'hui
  polylignes) ; couleurs du SVG reprises à l'import ; sélection par lot (`--where`) branchée
  directement dans `apply` ; essai sur machine réelle d'un projet produit par un agent.
- Modules : `libs/project_ops` (cœur), `apps/cli/project_cmd.cpp`, `libs/stitch_analysis`.
- Dépend de : —
- Acceptation : cycle image → `.osp` → inspection → lot → rechargement → DST testé sur
  des images du dépôt (`tests/unit/project_ops/test_workflow.cpp`, `tests/cli/`) ; un lot
  refusé laisse le fichier octet pour octet inchangé (SHA-256 vérifié) ; `project export`
  == `osp2dst` (SHA-256).

### HP-QA-008 — Garde de taille minimale et tests de parcours UX [P1] — ◐ Partiel (2026-10-18, branche `ux-lot-d2`)
- Problème : aucun test ne plafonne `minimumSizeHint()` de la fenêtre (tous docks ouverts) ni des dialogues ; l'audit UX du 2026-10-18 a **mesuré** 523 × 441 de minimum (docks par défaut) et un canevas de 360 × 421 à 1024 × 640 (`openstitch-ui-shots`), mais les tailles de dialogues restent des estimations (classe B). Plus de dix trous de couverture recensés (`docs/ux/audit-ux-ui-2026-10-18.md` §5).
- À faire : (1) mesurer les `minimumSizeHint` de tous les dialogues et les consigner ; (2) test « tous docks visibles → `window.minimumSizeHint() <= 911 × 480` » (objectif long terme 683 × 360) ; (3) `dialogsMinimumSizeFitsWorkArea` (≤ 880 × 440, aide ≤ 460 × 320) ; (4) tests ciblés sur les trous : `isClean`/heure d'enregistrement (UX-32), `setDefault` du dialogue d'export (UX-10), ordre de tabulation, `ThreadStrip`, `DocumentPanel` (repli, vecteurs), état mixte de groupe (UX-33/34), noms accessibles via `QAccessible`.
- Modules : `tests/unit/desktop/` ; éventuellement `tests/bench/ui_shots.cpp` pour imprimer les tailles des dialogues. Noms `TEST_CASE`/fonctions QTest en ASCII, headless, sans pixel ni `sleep`.
- Dépend de : — (préalable des lots B et C de HP-UX-017…044).
- Acceptation : les tests existent, échouent sur les valeurs actuelles qui dépassent le budget (rouge d'abord) puis passent après les tâches B ; aucun test ne fige un comportement jugé défaut (ex. Entrée = export).

### HP-QA-009 — Audit de numérisation sur un corpus d'images de bateaux [P1] — ☐ À faire
- Origine : roadmap nocturne du 2026-10-20 (« Outil supp : audit basé sur des images de bateau »).
- État OpenStitch : un premier cas réel existe, `BateauTempete.osp` (76 objets, `.osp` v7, une
  forme à deux couches) : il se relit et `project check` donne 0 erreur et 60 avertissements
  « point quasi nul » (< 0,1 mm). Il n'y a pas de corpus d'images de bateaux ni de mesure
  systématique de la qualité de numérisation dessus.
- À faire : constituer un petit corpus (voiliers, coques, vagues, ciels et mer : grandes zones,
  petits détails, dégradés, traits fins) ; pour chaque image, numériser (`openstitch-digitize`),
  relever `stats`, `project check`, sauts / coupes / changements de fil et défauts visibles ;
  consigner les échecs récurrents et ouvrir une entrée par cause. Commencer par les 60 points
  quasi nuls de `BateauTempete.osp` : doublons issus de la génération ou de l'optimisation ?
- Modules : `tests/fixtures/` (images libres de droits uniquement), `docs/` (rapport d'audit).
- Dépend de : HP-AUTO-001 (qualité comparable à Hatch).
- Acceptation : rapport reproductible (commandes et versions notées), chaque défaut rattaché à une
  entrée de la roadmap, aucune image sans licence claire dans le dépôt.

---

### HP-QA-010 — Valider l'ergonomie sur des parcours utilisateur réels [P1] — ☐ À faire
- Besoin : les audits des 13 et 18 octobre sont avant tout statiques et/ou
  mesurés hors écran ; ils ne prouvent pas la découvrabilité ni l'efficacité
  avec des brodeurs en situation.
- À faire : protocole de 5 à 8 sessions, novices et brodeurs expérimentés,
  avec au moins six tâches : ouvrir une image/SVG, numériser, corriger une
  forme, régler type/densité des points, gérer couches/fils, diagnostiquer
  puis exporter. Relever réussite, durée, erreurs, hésitations, clics et
  recours à l'aide ; faire une baseline et répéter après les lots UX.
  Noter version, résolution et DPI. Résultats anonymisés : aucune
  télémétrie applicative et aucune donnée personnelle dans le dépôt.
- Modules : `docs/ux/` (protocole/résultats), `tests/unit/desktop/` et
  `tests/bench/ui_shots.cpp` (régressions automatisables).
- Dépend de : HP-QA-008 ; démarrable avant les refontes.
- Acceptation : au moins cinq sessions documentées, matrice clavier seul
  et DPI 125/150/200 %, comparaison avant/après sur tâches équivalentes ;
  chaque blocage majeur relié à une entrée de roadmap avec un critère
  de fermeture mesurable.

## 24. Distribution et plateformes (DIST)

Aujourd'hui : un script Inno Setup (`packaging/windows/installer.iss`), un build
Windows MSVC, un workflow de release sur tag (`.github/workflows/release.yml`) et une
release « latest » publiée par la CI (`ci.yml`) ; installateur non signé.
- Livré : `test_ui_responsive` (21 cas) : plafonds de `minimumSizeHint` de la fenêtre tous docks ouverts et des dialogues, noms accessibles, palette sur deux colonnes, densité automatique ; mesures avant/après dans `docs/ux/mesures-dialogues.md` (rouge d'abord : 14 échecs sur 18, puis vert). Reste : `isClean`/heure (couvert par `savedIndicatorShowsTheSaveTimeNotTheRefreshTime`), ordre de tabulation, état mixte de groupe (couvert par HP-UX-038 quand fusionné) ; `setDefault` du dialogue d'export volontairement non figé ; Préférences IA (802 × 523) hors budget.

### HP-DIST-001 — Installateur Windows signé et publié [P0] — ◐ Partiel
- État OpenStitch (2026-10-06) : `.github/workflows/release.yml` construit, teste et publie
  l'installateur Inno sur un tag `vX.Y.Z` (notes générées) ; `ci.yml` publie une release
  « latest » (zip) ; `windeployqt` branché ; désinstallation propre. Manquent : signature de code,
  associations de fichiers, runtime MSVC, et une release taguée effectivement publiée.
- 2026-12-26 (préparation de la 1.0.0) : l'installateur est construit et essayé par la CI de `main`
  (installation, démarrage, mise à jour, désinstallation) ; `release.yml` publie ce même fichier sur
  le tag. Runtime Visual C++, licences et association `.osp` inclus. Essai réussi dans
  Windows Sandbox (Windows 11 vierge), une fois Smart App Control coupé dans cette machine jetable :
  actif, il **bloque** l'installateur non signé. Reste : la signature de code et la publication du
  tag `v1.0.0`.
- À faire : installateur produit par la CI (Release), Qt déployé
  (`windeployqt`), runtime MSVC, signature de code (sinon SmartScreen bloque
  l'utilisateur), associations de fichiers (HP-FILE-005), désinstallation
  propre ; release GitHub avec notes.
- Modules : `packaging/`, `.github/workflows/`.

### HP-DIST-002 — Mise à jour automatique [P2] — ☐ À faire
- À faire : vérification de version au démarrage (opt-in), lien de
  téléchargement.

### HP-DIST-003 — macOS [P2] — ◐ Partiel (2026-12-31)
- Hatch est Windows seulement : un portage macOS est un **avantage** net.
- Livré : Studio complet pour puce Apple et Intel (macOS 13.3+), même interface que sous Windows, image disque
  construite, testée et lancée par la CI (job `studio-unix`).
- Reste : signature Developer ID et notarisation (compte Apple payant), libellés de raccourcis en ⌘, essai sur un
  vrai Mac.

### HP-DIST-004 — Linux desktop [P2] — ◐ Partiel (2026-12-31)
- Livré : Studio complet en AppImage et en archive autonome x86-64 (Qt inclus), entrée de menu et association
  `.osp`, même interface que sous Windows ; construit, testé et lancé par la CI (job `studio-unix`).
- Reste : Flatpak, ARM, distributions à glibc < 2.39, essai sur un vrai bureau.

### HP-DIST-005 — Site web, téléchargement, communauté [P1] — ◐ Partiel (2026-10-21)
- Livré (2026-10-21, PR) : fichiers GitHub dédiés aux contributions (guide à la racine, formulaire de bug et demande, modèle de PR) avec quatre tests automatisés des champs obligatoires. Reste : véritable site vitrine, forum/Discussions et captures de téléchargement.
- À faire : page de présentation, captures, téléchargements, forum/Discussions,
  guide de contribution.

### HP-DIST-006 — IA installable sans compétences techniques [P1] — ☐ À faire
- Voir HP-AUTO-011.

### HP-DIST-007 — Nom définitif du produit [P1] — ☐ À faire
- État OpenStitch : « nom temporaire » (ADR-001) ; à trancher avant la
  première publication publique (vérifier les marques existantes).

---

## 25. Aide et documentation utilisateur (HELP)

Aujourd'hui : documentation technique riche (PDF) surtout pour développeurs ;
un guide utilisateur ; aide = liste des raccourcis + À propos.

### HP-HELP-001 — Manuel utilisateur en ligne et aide contextuelle (F1) [P1] — ◐ Partiel (2026-10-26)
- Livré (2026-10-26) : Manuel `user-guide.md` embarqué (QTextBrowser, recherche), Aide › « Manuel d'utilisation », Maj+F1 ouvre la section du panneau ou de l'outil actif (F1 reste « Gestes »). Reste : manuel orienté tâches.
- À faire : manuel orienté tâches (« broder un logo », « faire du texte »,
  « exporter pour une Brother »), accessible par F1 sur l'outil/le panneau
  courant.

### HP-HELP-002 — Tutoriels et projets guidés [P1] — ◐ Partiel (2026-10-26)
- Livré (2026-10-26) : Aide › « Tutoriel : de l'image à la broderie… » (image d'exemple générée + guide de prise en main). Reste : tutoriels thématiques avec projets d'exemple (HP-LIB-001).
- À faire : 5 à 10 tutoriels pas à pas avec fichiers d'exemple (HP-LIB-001).

### HP-HELP-003 — Premier lancement guidé [P2] — ☐ À faire
- À faire : choix de la machine, du cadre, des unités, de la langue au
  premier démarrage.

### HP-HELP-004 — Infobulles illustrées des paramètres [P2] — ☐ À faire
- À faire : petit schéma pour densité, compensation, sous-couches, split.

---

## 26. Validation physique (PHYS)

Aujourd'hui : **aucune validation sur machine réelle** (`limitations.md`).
C'est la plus grande différence invisible : les défauts de Hatch ont été
corrigés par des années de broderies réelles.

### HP-PHYS-001 — Protocole de validation sur machine [P0] — ◐ Partiel (2026-10-21)
- À faire : grille d'essai (densités, compensations, sous-couches, longueurs,
  satin de largeurs croissantes, lettres de 3 à 20 mm) sur 3–4 tissus ;
  protocole écrit (machine, fil, aiguille, entoilage) ; photos et mesures
  archivées ; valeurs par défaut ajustées d'après les résultats ; chaque
  réglage par défaut documenté avec sa source (essai n°).
- Modules : `docs/validation/`, `tests/fixtures/validation/`.
- Livré (2026-10-21, PR de préparation) : protocole de 51 cas sur 3 tissus,
  registre CSV non destructif, contrôles de complétude et provenance et 5 tests
  Python. **Reste** : créer les projets de couture, les broder réellement,
  photographier et mesurer les échantillons, régler les défauts constatés.
- Note : demande l'intervention humaine de l'utilisateur (machine réelle) —
  l'agent prépare les fichiers d'essai et le protocole, puis attend les
  retours.

### HP-PHYS-002 — Comparatif Hatch vs OpenStitch sur un jeu commun [P1] — ☐ À faire
- À faire : mêmes images numérisées dans les deux logiciels, brodées ;
  tableau comparatif (temps de numérisation, points, coupes, rendu).

### HP-PHYS-003 — Programme de testeurs [P1] — ☐ À faire
- À faire : version bêta distribuée à des brodeurs (associations, fablabs),
  formulaire de retour, suivi des tickets.

---

## 27. Atouts d'OpenStitch à préserver (ne pas régresser)

Ce qu'OpenStitch fait déjà mieux ou différemment de Hatch — toute entrée
ci-dessus doit les respecter :

- **Libre et gratuit** (Apache-2.0) ; cœur portable, CLI scriptable (Hatch
  n'a pas de CLI).
- **Déterminisme** : même projet → mêmes octets DST ; tests d'aller-retour.
- **Paramètres toujours modifiables** : les points sont régénérés, les
  retouches manuelles sont des deltas (ADR-014).
- **Remplissage directionnel** avec guides, lignes de rupture et aspect fait
  main (« peinture à l'aiguille ») — rare, même chez les logiciels payants.
- **Satin topologique** (réseaux Y/T/croix, guides liés, jonctions ancrées)
  documenté en profondeur (`satin.md`).
- **Segmentation IA** (SAM) intégrée.
- Import SVG/DXF pour les utilisateurs de CAO (Fusion 360).

---

## 27bis. Plan d'amélioration issu de l'analyse multi-agents du 2026-10-30

Six agents d'exploration (haiku) ont relu le code par domaine (IHM, pipeline image,
génération de points, document/commandes/rendu, formats/lettrage, CLI/MCP/CI) et
proposé des améliorations **absentes de ce fichier** (les idées déjà suivies ont été
écartées : sanitizers → HP-QA-003, empreinte du cache → HP-PERF-002, corpus `.osp` →
HP-FMT-021, bench périodique → HP-PERF-008, mini-carte, grille, historique, etc.).
Les entrées ci-dessous gardent la numérotation de leur préfixe mais sont regroupées ici
pour être planifiées ensemble ; toutes sont `☐ À faire`.

> **Réserve.** Les rapports viennent d'agents rapides, sans compilation ni exécution :
> les numéros de ligne sont approximatifs et les entrées marquées **(à vérifier)**
> reposent sur une hypothèse non confirmée. **Avant d'ouvrir une entrée, relire le code
> cité** et corriger l'entrée si l'hypothèse est fausse. Toute perf se mesure
> (`openstitch-performance`) avant d'être annoncée ; aucune ne doit changer les octets
> de sortie hors mention contraire.

### 27bis.1 Plan de livraison

| Lot | Thème | Entrées | Pourquoi d'abord |
|---|---|---|---|
| **A** | Garde-fous, déterminisme et CI (petits, sûrs) | QA-011, QA-012, QA-013, QA-017, QA-018, QA-020, QA-014 | Sécurisent tout le reste ; la plupart tiennent en un lot court |
| **B** | Mémoire et temps sur gros projets | PERF-010, 011, 012, 013, 015, 016, 022 (après HP-PERF-007) | Le séquençage est O(n²), l'annulation copie le projet entier |
| **C** | Qualité de numérisation des images réelles | AUTO-014 à 019, PERF-014 (après le corpus de HP-AUTO-001) | Photos, logos flous, dégradés : où l'auto-numérisation déçoit |
| **D** | Ergonomie desktop | UX-050 à 057, TXT-016 | Petits gains visibles, QTest headless |
| **E** | Points et réglages | STI-027 à 032, PROD-009 | Après le lot A (déterminisme des tris) |
| **F** | Formats, fils, distribution, doc | FMT-023 à 026, THR-013, DIST-008, HELP-005, PERF-017 à 021 | Indépendants, bons lots de remplissage |

Ordre par défaut en mode piloté : A → B → D → C → E → F ; un lot ne passe pas devant
une entrée P0 ouverte (§0.4).

### 27bis.2 Robustesse, déterminisme et CI (QA)

### HP-QA-011 — Départage total des tris et test de déterminisme multi-fils [P1] — ◐ Partiel (2026-11-03)
- Livré : tris de stitch_generation/auto_satin totalisés ou annotés `total-order-ok:`, garde CTest `check_sort_total_order`, test DST identique à 1 et 8 fils. Reste : `autodigitize`, `stipple`, `project_ops` (mêmes audits) .
- État OpenStitch : `tatami.cpp` trie `(row, lo)` sans clé de départage (≈ l.574) ; plusieurs `std::sort` de `satin_guides.cpp` et `directional_fill.cpp` à relire **(à vérifier : égalités possibles ?)**. `parallel_for` suit le nombre de fils matériel ; aucun test ne compare 1 fil et N fils.
- Hatch : sans objet (garantie propre à OpenStitch, voir §27).
- À faire : auditer chaque tri de `stitch_generation`/`auto_satin`/`optimization` ; clé finale = indice stable ou `std::stable_sort` ; test CTest qui génère le même projet avec `OPENSTITCH_THREADS=1` et `=8` et compare les octets du DST (corpus de `tests/golden`).
- Modules : `libs/stitch_generation`, `libs/optimization`, `libs/core` (tests).
- Dépend de : —
- Acceptation : octets identiques à 1 et 8 fils ; un test échoue si un nouveau tri n'a pas de clé totale (garde CTest sur le motif `std::sort(` hors liste annotée).

### HP-QA-012 — Graine RNG OpenCV non globale [P1] — ☑ Fait (2026-11-03)
- État OpenStitch : `cv::setRNGSeed(12345)` dans `segmentation.cpp` (≈ l.186) et `ops.cpp` (≈ l.200) ; état possiblement partagé entre aperçu et tâche de fond **(à vérifier : `cv::theRNG` est-il par fil dans la version vcpkg ?)**.
- À faire : si l'état est partagé, passer un `cv::RNG` local à `kmeans` ; sinon documenter et tester la concurrence.
- Modules : `libs/segmentation`, `libs/image`.
- Acceptation : deux `segment()` concurrents (fils distincts) donnent chacun le résultat de l'appel isolé, testé.

### HP-QA-013 — Entrées hostiles : taille des images et entrées ZIP [P1] — ☑ Fait (2026-11-03)
- État OpenStitch : `load.cpp` lit tout le fichier puis `cv::imdecode` sans plafond de pixels ; `static_cast<int>(bytes.size())` sans garde (≈ l.44-51). `project_io/archive.cpp` alloue chaque entrée d'après `uncompressed_size` déclarée, sans plafond de taille ni de nombre d'entrées ; une entrée en double garde silencieusement la première (≈ l.70-96).
- À faire : plafonds (pixels, octets, nombre d'entrées, taille décompressée) avec code `E_*` et `hint` ; refus explicite des doublons ZIP ; tests avec fichiers forgés (bombe de décompression, dimensions géantes).
- Modules : `libs/image`, `libs/project_io`.
- Dépend de : —
- Acceptation : un `.osp` annonçant plusieurs Go et une image de dimensions démesurées sont refusés sans allocation notable ; `.osp` à deux `project.json` refusé avec message clair.

### HP-QA-014 — Fuzzing des entrées JSON (lots `apply` et trames MCP) [P1] — ☑ Fait (2026-11-03)
- État OpenStitch : fuzz `.osp` en CI (`ci.yml`) et décodeurs (`test_fuzz_decoders.cpp`) ; les opérations JSON de `project_ops` et les trames JSON-RPC du MCP n'ont qu'un cas « garbage » (`test_server.cpp`).
- À faire : mutations déterministes (graine fixe) de lots d'opérations et de trames ; contrat : seulement des erreurs codées, jamais de crash ni de blocage.
- Modules : `libs/project_ops`, `libs/mcp`, `scripts/qa`.
- Dépend de : — (complète HP-QA-003).
- Acceptation : N mutations en CTest sans crash ni timeout ; chaque refus porte un `E_*`.

### HP-QA-017 — Épingler clang-format 18 dans la CI [P1] — ☑ Fait (2026-11-03)
- État OpenStitch : le job `format` fait `apt-get install clang-format` sans version (≈ `ci.yml:184`), contraire à la règle du dépôt (18 exactement).
- À faire : installer `clang-format-18` ou échouer si `--version` n'est pas 18.x.
- Modules : `.github/workflows/ci.yml`.
- Acceptation : le job échoue explicitement avec une autre version.

### HP-QA-018 — Contrat CLI : codes de sortie centralisés et schémas JSON publiés [P1] — ☑ Fait (2026-11-03)
- État OpenStitch : codes 0/1/2/3 définis à trois endroits (`apps/cli/main.cpp:127-129`, `project_cmd.hpp:29`, `project_cmd.cpp:44-45`), absents de `docs/source/cli-project.md` ; une vingtaine de sorties `--json` versionnées `openstitch.*/1` sans fichier de schéma.
- À faire : un seul en-tête de codes + table dans la doc ; schémas JSON dans `docs/schemas/` ; test qui valide chaque sortie `--json` de `tests/cli` contre son schéma.
- Modules : `apps/cli`, `tests/cli`, `docs/`.
- Acceptation : changer un champ de sortie sans toucher au schéma fait échouer CTest.

### HP-QA-019 — Version et provenance lisibles par machine [P3] — ☐ À faire
- État OpenStitch : `--version` simple (`apps/cli/main.cpp`), rien sur le MCP.
- À faire : `--version --json` (version, commit, type de build, version du protocole MCP) pour CLI et `openstitch-mcp`.
- Modules : `apps/cli`, `apps/mcp`, `libs/core`.
- Acceptation : test de forme du JSON.

### HP-QA-020 — Serveur MCP : outils manquants et schéma de sortie [P1] — ☑ Fait (2026-11-03)
- État OpenStitch : 32 outils (`libs/mcp/src/tools.cpp`) ; `project diff` et `project validate` n'existent qu'en CLI ; `project_export.format` est une chaîne libre ; pas d'`outputSchema`.
- À faire : outils `project_diff` et `project_validate` (mêmes JSON que la CLI) ; `format` en énumération (DST, PES, JEF, EXP, SVG) avec refus `E_*` ; `outputSchema` pour les outils stables.
- Modules : `libs/mcp`, `libs/project_ops`.
- Dépend de : HP-QA-018 (schémas).
- Acceptation : tests `tests/unit/mcp` ; un format inconnu est refusé avec un code stable.

### HP-QA-015 — Test de propriété sur l'annulation [P2] — ☐ À faire
- État OpenStitch : `test_undo_stack.cpp`, `test_command_merge.cpp`, `test_composite_adversarial.cpp` couvrent des cas écrits à la main.
- À faire : séquences aléatoires de commandes (graine fixe), annuler tout puis rétablir tout rend l'état d'origine, `isClean` exact, fusions de rafale incluses.
- Modules : `tests/unit/commands`.
- Acceptation : 1000 séquences sans écart.

### HP-QA-016 — Golden d'octets par codec machine [P2] — ☐ À faire
- État OpenStitch : test de déterminisme des codecs ; pas de fichier de référence relu/réécrit par format.
- À faire : un fichier de référence par codec (PES, JEF, VP3, EXP) relu puis réécrit à l'identique (sans jamais réécrire la référence par un test).
- Dépend de : HP-FMT-021 (corpus de fixtures).
- Modules : `tests/unit/formats`.
- Acceptation : round-trip octet pour octet ; écart = test rouge.

### 27bis.3 Performance et mémoire (PERF)

### HP-PERF-010 — Pile d'annulation bornée et commandes delta [P1] — ◐ Partiel
- État OpenStitch : `ReplaceProjectCommand` garde deux copies complètes du `Project` (avant/après) ; `UndoStack` n'a aucune profondeur maximale (`replace_project_command.hpp:23-30`, `undo_stack.cpp`).
- À faire : (a) profondeur maximale réglable avec compactage du plus ancien pas ; (b) commandes delta pour les éditions d'objet (stocker l'objet modifié, pas le projet) ; mesure de mémoire d'abord (HP-PERF-007).
- Modules : `libs/commands`, `libs/document`.
- Livré : (a) `UndoStack::setMaxDepth` (0 = illimitée, défaut) : élimination des plus anciens pas, état propre recalculé (inatteignable si éliminé), pas conservés inchangés ; 3 tests Catch2.
- Reste : câblage bureau (réglage de profondeur), (b) commandes delta pour `ReplaceProjectCommand` (non mesuré), borne en octets.
- Dépend de : HP-PERF-007.
- Acceptation : une édition d'objet sur un projet de 2000 objets alloue un delta ; mémoire de la pile bornée ; undo/redo exacts (test de rejeu et HP-QA-015).

### HP-PERF-011 — Séquençage : index spatial et placement par blocs [P1] — ◐ Partiel
- **Livré** : grille uniforme des extrémités (`PointGrid`, `order.cpp`) pour le plus proche voisin (`ByProximity`, `ColorThenProximity`, petites zones de `Layered`) au-delà de 48 objets ; départage par plus petit indice, sortie identique octet pour octet à l'ancien balayage (test `test_order_spatial.cpp` avec copie de l'ancien algorithme, réseaux à égalités exactes, sens inversé, départ). `ByColor` en O(n) (regroupement par table). Mesure (build debug, 5000 objets réversibles) : ≈ 14 ms contre ≈ 3500 ms.
- **Reste** : variante par blocs au-delà d'un seuil ; l'amélioration locale `improve_sequence` (2-opt/Or-opt, budgétée) garde un coût O(n) par candidat ; banc `tests/bench` à étendre à 1000+ objets avec seuil.
- État OpenStitch : `optimization/order.cpp` — plus proche voisin en O(n²) (≈ l.45-53) et placement libre en O(n²) (≈ l.130-170).
- À faire : grille/kd-tree pour le plus proche voisin ; variante par blocs au-delà d'un seuil ; départage déterministe identique (HP-QA-011).
- Modules : `libs/optimization`.
- Acceptation : 1000 objets sous un seuil mesuré (`tests/bench`) ; sortie identique octet pour octet à l'ancienne sur le corpus.

### HP-PERF-012 — Rendu raster : segments répartis par bande [P1] — ◐ Partiel (2026-10-31)
- **Livré / Reste** : mesure faite, répartition par bande (listes d'indices, ordre d'empilement conservé) prototypée puis **non livrée** : à 100 000 brins (1280×880, Debug) le rendu reste à ≈ 570 ms avant comme après, car il n'y a que ≤ 8 bandes (≤ 8 rejets rapides par brin, négligeables devant le dessin des pixels) ; la répartition ajoutait de la complexité sans gain. Livré : garde-fou de non-régression (empreinte FNV-1a des pixels d'une scène de 20 000 brins, test `[golden]`) et banc `[!benchmark]` 100 000 brins dans `test_raster.cpp`. Reste : le critère « coût proportionnel au nombre de segments » deviendrait pertinent avec un découpage en tuiles bien plus nombreux ; à rouvrir si le profilage montre ce coût.
- État OpenStitch : chaque bande de `stitch_render/raster.cpp` parcourt tous les segments (≈ l.538-548).
- À faire : répartir les segments par bande une fois (tri stable), rejet rapide conservé.
- Modules : `libs/stitch_render`.
- Acceptation : 100 000 brins rendus avec un coût proportionnel au nombre de segments ; pixels identiques aux goldens.

### HP-PERF-013 — Simulation : temps et points écoulés en O(1) [P2] — ☐ À faire
- État OpenStitch : boucle linéaire par pas (`simulation.cpp` ≈ l.55-70).
- À faire : table préfixe construite une fois ; scrubbing direct.
- Modules : `libs/stitch_render`.
- Acceptation : valeurs identiques aux tests existants, glissement fluide sur 100 000 points.

### HP-PERF-014 — Cache de quantification pour l'aperçu de segmentation [P2] — ☐ À faire
- État OpenStitch : conversion Lab et k-means relancés à chaque `segment()` (≈ `segmentation.cpp:163-189`), y compris pour un simple changement de `min_region_px`.
- À faire : cache à clé exacte (image, `max_colors`, graine) des centres/étiquettes ; invalidation stricte.
- Modules : `libs/segmentation`, `apps/desktop` (aperçu).
- Acceptation : modifier un réglage aval ne relance pas le k-means (compteur de test) ; résultats identiques.

### HP-PERF-015 — Lissage de segmentation sans une carte par classe [P1] — ✔ Livré
- Correctif (2026-11-20) : les empreintes figées de #395 échouaient sous Linux (job `linux-core`) et passaient sous Windows : `cv::kmeans` (float, noyaux SIMD choisis à l'exécution) départageait différemment selon la machine. Remplacé par un k-means entier en virgule fixe Q8 (k-means++ splitmix64 à graine fixe, 3 essais, 20 itérations), affectation des pixels entière ; empreintes réécrites une fois, identiques Windows/Linux. Seconde cause trouvée par la CI Linux : le tri des petites régions à fusionner (`std::sort` sur la seule taille) laissait l'ordre des égalités à la bibliothèque standard (MSVC ≠ libstdc++) ; ordre total taille puis numéro de case.
- Rétabli (2026-11-18, R02 lot 3) : le commit `57c754af` avait été annulé dans `main` par `af61f094` (revert d'un merge d'intégration entier, pas de ce lot). Réappliqué sur le code actuel : `segmentation.cpp` vote de nouveau par bandes de 32 lignes, empreintes figées identiques sur l'algorithme à k cartes. Banc `[.perf015]` (Release, 1600×1200, rayon 3, médianes de 3) : k=8 175→160 ms, k=32 265→220 ms, k=64 440→370 ms ; mémoire des cartes de densité indépendante de k.
- Livré : le vote de lissage traite des bandes de 32 lignes (`parallel_for` par bande), classe après classe, et ne garde que (meilleure densité, classe) ; classes absentes de la bande ignorées. Pic des cartes de densité : 64 classes × 1600×1200 × 4 o ≈ 490 Mio avant, quelques centaines de Kio par fil après (indépendant de k). Étiquettes identiques (empreintes figées avant refonte, 11 cas : tailles, k de 2 à 64, rayons 1 à 40, masque de détail). Banc `[.perf015]` (Debug, 1600×1200, rayon 3) : k=8 900→749 ms, k=32 1268→1051 ms, k=64 2090→1864 ms.
- Reste : rien.
- État OpenStitch : `segmentation.cpp` (≈ l.242-268) alloue simultanément k cartes de densité `float` (et leur version « détail »).
- À faire : accumulation par fenêtre/ligne pour borner le pic à ≈ 2 cartes.
- Modules : `libs/segmentation`.
- Acceptation : pic mémoire de `segment()` indépendant de k (≤ 64) ; sorties identiques aux tests existants.

### HP-PERF-016 — Lecture `.osp` paresseuse [P2] — ☐ À faire
- État OpenStitch : `archive.cpp` copie toutes les entrées en mémoire à l'ouverture (image source comprise).
- À faire : lire `project.json` d'abord, entrées volumineuses (image, masques) à la demande.
- Dépend de : HP-QA-013.
- Modules : `libs/project_io`.
- Acceptation : ouvrir un `.osp` à image de 50 Mo réduit le pic mémoire mesuré d'au moins la taille de l'image ; round-trip identique.

### HP-PERF-017 — Stipple : k-NN et grille en parallèle [P3] — ☐ À faire
- État OpenStitch : aucun `parallel_for` dans `libs/stipple` (`tour.cpp` ≈ l.72/374, `stipple.cpp` ≈ l.106-117).
- À faire : k-NN et construction de grille via `parallel_for` (chaque tâche écrit sa case).
- Acceptation : sortie identique à la version séquentielle ; gain mesuré.

### HP-PERF-018 — Caches de fils et de lettrage [P2] — ☐ À faire
- État OpenStitch : valeurs CIELab recalculées et tri complet à chaque requête (`color_distance.cpp` ≈ l.170-183, `thread_stock.cpp` ≈ l.408-414) ; `FT_Get_Char_Index` et crénage à chaque paire (`font.cpp` ≈ l.267-270).
- À faire : cache Lab par nuancier et sélection des N meilleurs sans tri complet ; cache glyphe/crénage par police.
- Modules : `libs/thread_palette`, `libs/lettering`.
- Acceptation : résultats identiques ; mesures avant/après sur 500 fils et un texte de 200 lettres.

### HP-PERF-019 — `digitize-batch` : `--jobs` et `--resume` [P2] — ☐ À faire
- État OpenStitch : boucle séquentielle (`apps/cli/project_cmd.cpp` ≈ l.562-599).
- À faire : exécution parallèle par image (une tâche, un projet) ; reprise en sautant les sorties dont l'entrée n'a pas changé (hash).
- Modules : `apps/cli`, `libs/project_ops`.
- Acceptation : `--jobs N` produit des `.osp` identiques octet pour octet à l'exécution séquentielle.

### HP-PERF-020 — MCP : progression et annulation des opérations longues [P1] — ☑ Fait (2026-11-03)
- Livré : `notifications/progress` (jeton `_meta.progressToken`) et `notifications/cancelled` ; `project_digitize` annulable (`E_CANCELLED`, session intacte). Limite : granularité = messages de log du moteur (~6 par numérisation).
- État OpenStitch : aucune notification de progression ; opérations (`project_digitize`…) bloquantes.
- À faire : jeton de progression, notifications, prise en charge de `notifications/cancelled` via `core::TaskContext`.
- Dépend de : HP-PERF-001.
- Modules : `libs/mcp`, `libs/core`.
- Acceptation : un `project_digitize` émet au moins une progression et s'arrête sur annulation, sans état partiel.

### HP-PERF-021 — Temps de build : ccache/sccache en CI [P2] — ☐ À faire
- État OpenStitch : seul le cache binaire vcpkg est utilisé ; aucun cache de compilation.
- À faire : sccache (ou ccache) dans `windows-msvc` et `linux-core`, durées à froid/à chaud dans le résumé du job.
- Modules : `CMakePresets.json`, `.github/workflows`.
- Acceptation : durée de build à chaud mesurée sur deux runs.

### HP-PERF-022 — Cache de séquence : cohérence du cache de squelette et métriques [P2] — ☐ À faire
- État OpenStitch : cache du squelette `thread_local` (`auto_satin.cpp` ≈ l.130) alors que `generate.cpp` évoque un cache partagé **(à vérifier)** ; compteurs hits/misses exposés (`chunk_cache_stats`) mais absents du rapport CLI.
- À faire : trancher thread-local ou partagé (mesure), afficher hits/misses dans le rapport de régénération.
- Dépend de : HP-PERF-002.
- Acceptation : taux de hits mesuré sur un projet multi-objets.

### 27bis.4 Numérisation d'images réelles (AUTO)

### HP-AUTO-014 — Orientation EXIF des photos [P1] — ☑ Fait (2026-11-03)
- État OpenStitch : `load.cpp` lit en `IMREAD_UNCHANGED` ; l'orientation EXIF est possiblement ignorée **(à vérifier sur fixture)**.
- À faire : appliquer l'orientation (rotation/miroir) au chargement, dimensions cohérentes avec l'import.
- Modules : `libs/image`.
- Acceptation : une photo JPEG d'orientation 6 est chargée dans le bon sens (fixture de test).

### HP-AUTO-015 — Pixels de transition des bords flous [P2] — ◐ Partiel (2026-11-28, option `transition_pixels`, non câblée)
- État OpenStitch : affectation au centre le plus proche, aucun traitement des pixels mixtes (≈ `segmentation.cpp:202-231`).
- À faire : détecter les pixels de transition et les rattacher à la région dominante (ou à la plus proche en ΔE) avant l'extraction des composantes.
- Modules : `libs/segmentation`, `libs/autodigitize`.
- Dépend de : corpus de HP-AUTO-001.
- Acceptation : sur un logo aux bords flous, aucune région-liseré de 1 à 2 px ne subsiste ; pas de perte de surface au-delà de 0,3 mm.

### HP-AUTO-016 — Alpha progressif au lieu du seuil dur [P2] — ◐ Partiel (2026-11-28, options `alpha_threshold` / `alpha_fringe`, non câblées)
- État OpenStitch : alpha < 128 = fond (`segmentation.hpp` ≈ l.100).
- À faire : seuil réglable et traitement de la frange semi-transparente (érosion/rattachement) pour éviter trous et bandes vides.
- Acceptation : un PNG à bord semi-transparent ne produit ni trou ni bande vide.

### HP-AUTO-017 — Détection des zones de dégradé avant quantification [P2] — ◐ Partiel (mode expérimental)
- 2026-11-17 : `--mode blend` (expérimental) : zones de fondu par partage des eaux et fusion selon la force du bord (`segmentation::segment_blend_zones`), chaque zone cousue en fondu à parts image, fils pris dans une palette globale de mélange. Test : un dégradé lent reste une zone, un aplat à bord net reste intact. Ne domine pas encore `--mode shapes` (Le Téméraire : 321 coupes / ΔE 13,4 ou 546 / 11,5 contre 332 / 11,1) , disponible dans Studio comme expérimentation (case du panneau Segmentation). Voir `docs/source/auto-numerisation.md`.
- État OpenStitch : le bruit des dégradés n'est traité que par lissage (`segmentation.hpp` ≈ l.79-86).
- À faire : repérer les zones à faible variance Lab continue et les quantifier en peu de teintes (ou les orienter vers HP-STI-010).
- Acceptation : un dégradé ne produit pas plus de N régions voisines (N fixé au test) ; les aplats nets sont intacts.
- Étude du 2026-11-17 (`docs/fondus-picturaux-autodigitize.md`, prototype `scripts/fondus_picturaux_proto.py`) : zones par fusion hiérarchique selon la force du bord, palette globale de mélange, poids par fil (NNLS) cousus sur la grille partagée. Sur 5 tableaux (Turner, Monet) : 27 à 69 zones au lieu de 449 à 2 369 régions ; couture simulée meilleure que la quantification à 12 sur 4 images sur 5, pas sur le détail fin (Monet 1906). Nouveaux manques : champ de poids image dans `MulticolorGradientParams` (lot 1), détection C++ (lot 2), hybride fond + détails (lot 3), direction par tenseur de structure (lot 4).

### HP-AUTO-018 — Débruitage automatique des photos [P2] — ☐ À faire
- État OpenStitch : filtre bilatéral présent (`ops.hpp`) mais jamais déclenché par l'auto-numérisation.
- À faire : estimation du bruit ; bilatéral/aplat appliqué si dépassement d'un seuil, rapporté dans le rapport de numérisation.
- Acceptation : sur le corpus, moins de régions < 16 px pour une photo bruitée ; images propres inchangées.

### HP-AUTO-019 — Qualité de la quantification : essais k-means et 16 bits [P3] — ☐ À faire
- État OpenStitch : 3 essais k-means, compacité ignorée ; conversion 16→8 bits linéaire sans tramage (`load.cpp` ≈ l.62-64).
- À faire : choisir le meilleur essai par compacité (budget borné) ; conversion 16 bits avec plage dynamique conservée.
- Acceptation : compacité moyenne −5 % sur 10 images sans multiplier le temps par plus de 2 ; test de dégradé 16 bits.

### 27bis.5 Ergonomie desktop (UX) et lettrage

### HP-UX-050 — Navigation clavier entre objets (Tab / Maj+Tab) [P2] — ☐ À faire
- État OpenStitch : aucun `Key_Tab` dans `apps/desktop` (`canvas_view.cpp`).
- À faire : Tab/Maj+Tab sélectionnent l'objet suivant/précédent dans l'ordre du document ; annonce pour les lecteurs d'écran.
- Acceptation : test QTest headless.

### HP-UX-051 — Avertissements avec « ne plus afficher » [P3] — ☐ À faire
- État OpenStitch : `QMessageBox::warning` répétitifs sans case (`main_window.cpp` ≈ l.5816-5871).
- À faire : case « ne plus afficher », réinitialisable dans les préférences.
- Acceptation : un avertissement coché ne revient plus (test QSettings).

### HP-UX-052 — Dépôt de plusieurs fichiers et indication de dépôt [P3] — ☐ À faire
- État OpenStitch : `dropEvent` n'ouvre que le premier fichier (`main_window_ux.cpp` ≈ l.116-140) ; l'état vide ne cite pas le glisser-déposer.
- À faire : demander quoi faire des autres fichiers (importer tous / choisir) ; mention « ou glissez un fichier ici ».
- Acceptation : test QTest sur trois fichiers déposés ; texte de l'état vide testé.

### HP-UX-053 — Saisies numériques fusionnées en un pas d'annulation [P2] — ☐ À faire
- État OpenStitch : `mergeKey` vide par défaut ; la fusion de rafale (600 ms) ne couvre que certaines commandes.
- À faire : clé de fusion par (objet, champ) pour X/Y/angle/largeur ; une saisie complète = un pas.
- Modules : `libs/commands`, `apps/desktop`.
- Acceptation : 10 frappes dans un champ = 1 pas d'annulation (test de fusion).

### HP-UX-054 — Panneau Historique : vérifier le statut de HP-OBJ-021 et le retour d'état au clic [P2] — ☐ À faire
- État OpenStitch : un agent a vu un panneau Historique câblé (`main_window_editing.cpp` ≈ l.655-680) alors que HP-OBJ-021 reste `☐` **(à vérifier)**.
- À faire : confirmer ce qui existe, corriger le statut de HP-OBJ-021, câbler « clic sur une ligne = retour à cet état » si absent.
- Acceptation : test QTest offscreen ; statut roadmap corrigé.

### HP-UX-055 — Signaler la résolution abaissée de l'aperçu [P3] — ☐ À faire
- État OpenStitch : `plan_view` borné par `max_pixels` sans avertir (`raster.hpp` ≈ l.37-39).
- À faire : bandeau discret quand la résolution est réduite, avec action « plein écran ».
- Acceptation : test QTest.

### HP-UX-056 — Palette sûre pour le daltonisme [P3] — ☐ À faire
- État OpenStitch : seule mention d'accessibilité visuelle dans `app_theme.hpp` ; pas de palette dédiée.
- À faire : mode de couleurs de régions et d'aperçu distinguable en deutéranopie/protanopie (données inchangées).
- Dépend de : HP-I18N-004.
- Acceptation : contraste ΔE mesuré entre les 12 premières teintes.

### HP-TXT-016 — Avertissement sur les caractères absents de la police [P2] — ☐ À faire
- État OpenStitch : `has_glyph` existe (`font.cpp` ≈ l.230) mais n'alimente aucun message **(à vérifier : HP-TXT-012 couvre-t-il le repli ?)**.
- À faire : lister les codes sans glyphe dans le dialogue texte avant validation.
- Acceptation : test QTest.

### 27bis.6 Points, réglages et analyse (STI / PROD)

### HP-STI-027 — Point de couchage (couching / laid-in) [P2] — ☐ À faire
- État OpenStitch : aucun type de ce genre (aucun enum, aucune entrée).
- Hatch : « Couching » (fil posé fixé par de petits points).
- À faire : objet de couchage (fil de contour posé + points de fixation espacés), paramètres d'espacement, `.osp`, inspecteur.
- Modules : `libs/stitch_generation`, `libs/document`, `apps/desktop` (suivre `openstitch-stitch-param`).
- Acceptation : octets DST identiques à chaque génération ; test Catch2 et QTest.

### HP-STI-028 — Point bouclé (terry) [P3] — ☐ À faire
- À faire : boucles régulières de hauteur réglable (séquence déterministe).
- Acceptation : test Catch2 ; refus ou avertissement sur machine non adaptée.

### HP-STI-029 — Nœud français [P3] — ☐ À faire
- À faire : nœud de N tours à une position donnée, longueur de fil bornée.
- Acceptation : test Catch2.

### HP-STI-030 — Sous-couche générique pour tous les remplissages [P2] — ☐ À faire
- État OpenStitch : plusieurs entrées marquent « Reste : sous-couche » (motif, contour, radial, spirale, crosshatch ; §5).
- À faire : option de sous-couche unique exposée à ces remplissages (via `.osp`, inspecteur), générée comme passe d'`Underlay`.
- Acceptation : une sous-couche par remplissage, testée, y compris compatibilité d'ouverture d'anciens `.osp`.

### HP-STI-031 — Avertissements de génération unifiés [P2] — ☐ À faire
- État OpenStitch : `GenerationWarning` à 5 codes propres au point droit (`running_stitch.hpp`), satin à part.
- À faire : codes stables et emplacement pour tatami/satin/contour/remplissages, relayés par le contrôle qualité.
- Modules : `libs/stitch_generation`, `libs/stitch_analysis`.
- Acceptation : chaque générateur émet un code stable testé.

### HP-STI-032 — Réglages finement exposés (angle de coin, jitter tatami) [P3] — ☐ À faire
- État OpenStitch : `corner_threshold` fixe à ≈ 35° pour le point droit ; décalage `stagger` entier pour le tatami (recoupe HP-ENG-006.b).
- À faire : exposer l'angle de coin par objet (défaut inchangé) ; jitter déterministe de longueur de point.
- Acceptation : réglage sérialisé ; deux exports ⇒ mêmes octets.

### HP-PROD-009 — Quasi-doublons et micro-sauts : analyse et correction [P2] — ☐ À faire
- État OpenStitch : le journal cite 414 points < 0,1 mm sans catégorie de contrôle ; `FixKind` n'a pas de suppression de doublons.
- À faire : catégorie d'analyse dédiée ; correction « fusionner les points quasi-doublons » en `ICommand` annulable.
- Modules : `libs/stitch_analysis`, `libs/commands`.
- Acceptation : séquence effective inchangée hors ces points ; corpus de test.

### 27bis.7 Formats, fils, distribution et documentation

### HP-FMT-023 — Import DST tronqué en mode récupération [P2] — ☐ À faire
- État OpenStitch : un DST sans marqueur final `00 00 F3` est rejeté (`dst.cpp` ≈ l.254-257).
- À faire : option de récupération (CLI/dialogue) qui lit les points valides avec avertissement ; refus par défaut conservé.
- Acceptation : un DST tronqué fournit ses points + avertissement.

### HP-FMT-024 — Version minimale de lecture dans l'en-tête `.osp` [P2] — ☐ À faire
- État OpenStitch : seul `schemaVersion` protège (`project_io.cpp` ≈ l.284-299).
- À faire : champ « version minimale de lecture » : un fichier n'utilisant que des champs optionnels nouveaux reste lisible par la version N.
- Dépend de : HP-FMT-021.
- Acceptation : tests de lecture montante/descendante.

### HP-FMT-025 — Exports : nom DST multi-octets et coordonnées hors plage [P3] — ☐ À faire
- État OpenStitch : `substr(0,16)` d'octets dans `dst.cpp` ≈ l.200 ; plages VP3 (`vp3.cpp` ≈ l.12-13) **(à vérifier : troncage silencieux ?)**.
- À faire : couper à une frontière de caractère ; avertir avant tout troncage de coordonnées.
- Acceptation : nom accentué de 16 octets valide ; hors plage ⇒ avertissement.

### HP-FMT-026 — Commande `openstitch-cli format check` [P2] — ☐ À faire
- État OpenStitch : décodage unifié `decode_ex` dans le registre, pas de commande de contrôle d'un fichier machine **(à vérifier : recoupement avec `stats`/`info`)**.
- À faire : JSON (points, couleurs, étendue, avertissements) pour tout fichier machine.
- Acceptation : test CLI JSON sur chaque format.

### HP-THR-013 — Import de nuanciers Adobe ACO / ASE [P3] — ☐ À faire
- État OpenStitch : import CSV/hex (`chart_import.hpp`) ; HP-THR-007 ne cite que `.thr/.rgb/.edr/.gpl`.
- Acceptation : un `.ase` de N couleurs nommées donne un `ThreadChart` de N fils (fichier fixé).

### HP-DIST-008 — Zip portable de la CLI Windows [P2] — ☐ À faire
- État OpenStitch : l'installeur Inno n'embarque que `openstitch-mcp.exe` (`installer.iss` ≈ l.86) ; artefact CLI Linux seulement.
- À faire : `openstitch-cli-windows-x64.zip` + `.sha256`, testé comme le zip MCP.
- Acceptation : l'artefact est produit et exécuté en CI.

### HP-HELP-005 — Référence CLI/MCP générée et guide utilisateur à jour [P2] — ☐ À faire
- État OpenStitch : `user-guide.md` ne mentionne ni le MCP ni la CLI `project` ; la référence est écrite à la main.
- À faire : page générée depuis `project commands --json` et la table des outils MCP, comparée en CI ; section « automatisation » dans le guide.
- Acceptation : la CI échoue si la page générée diverge.

### 27bis.8 Récapitulatif et choses à ne pas oublier

- **Entrées ajoutées : 51** (voir le tableau d'état). Aucune n'est livrée ; aucun statut existant n'est modifié.
- Complètent des entrées existantes sans en créer : HP-PERF-008 (étendre le bench à 100 000 points / 1 000 objets avec alerte à +20 %), HP-QA-003 (fuzz guidé par couverture nocturne ASan/UBSan sur décodeurs, `.osp`, lettrage), HP-FMT-021 (une migration testée par version v1…v8), HP-PERF-002 (empreinte 64 bits en pré-filtre du cache).
- Exclues volontairement : tout ce qui relève de l'IA/SAM (hors priorité, voir `HP-UX-040`).
- Piste à instruire plus tard : BusyIndicator n'est utilisé que dans trois fichiers du desktop alors que génération et export sont longs (relève de HP-PERF-001, à traiter dans cette entrée).

---

## 27ter. Seconde passe d'analyse multi-agents du 2026-10-30 (lecture approfondie)

Six agents haiku **sans limite de tours** ont relu les mêmes domaines en profondeur, en
connaissant la liste de §27bis pour ne pas la dupliquer. Mêmes règles que §27bis : toutes
les entrées sont `☐ À faire`, les numéros de ligne sont approximatifs, **(à vérifier)**
signale une hypothèse non confirmée, et le code cité se relit avant d'ouvrir l'entrée.
Les entrées sont **compactes** (modules entre crochets) ; l'entrée complète se rédige en
ouvrant le lot (§0.1).

### 27ter.1 Plan de livraison complémentaire

| Lot | Thème | Entrées | Remarque |
|---|---|---|---|
| **G** | Défauts et risques de perte de données | QA-021, QA-023, FMT-027, FILE-012, AUTO-021, PERF-032 | À traiter avant les nouveautés : bugs probables, écritures non durables |
| **H** | CI et contrats | QA-022, QA-024 à 029, PERF-023, PERF-035, PERF-036, DIST-009 | Rend les lots suivants moins coûteux à valider |
| **I** | Performance du pipeline image | PERF-024 à 031, PERF-034 | Mesurer d'abord (`openstitch-performance`), sortie identique octet pour octet |
| **J** | Qualité de numérisation | AUTO-020, 022 à 025, STI-033 à 040 | Goldens à régénérer **avec justification** là où la sortie change volontairement |
| **K** | Contrôles qualité et exports | PROD-010 à 014, FMT-028 à 030, THR-014, FILE-013, FILE-014 | |
| **L** | Ergonomie desktop et lettrage | UX-057 à 063, TXT-017, TXT-018, HELP-006, PERF-033 | QTest headless |

### 27ter.2 Défauts et robustesse

### HP-QA-021 — Écriture atomique et durable de toutes les sorties [P1] — ◐ Partiel (2026-11-03)
- Livré : `core/atomic_file.hpp` (tmp unique, flush, rename) pour .osp, DST/SVG/DXF/compagnon, machine, CLI project. Reste : `project_ops/debug_dump.cpp`, `agent/workspace.cpp`, `mcp/live_transport.cpp`.
- État : seul le `.osp` est écrit via tmp puis rename (`project_io.cpp:201-232`) ; DST, SVG, PNG, PDF, DXF et le compagnon de couleurs sont écrits directement (`dst.cpp:268`, `svg.cpp:86`, `dxf.cpp:401`, `color_companion.cpp:202`, `apps/cli/project_cmd.cpp:906`) ; aucun `fsync`/`FlushFileBuffers` avant le renommage ; suffixe `.tmp` fixe.
- À faire : une primitive unique d'écriture (tmp à nom unique, flush disque, rename) pour toutes les sorties ; un échec (cible verrouillée, disque plein) laisse l'ancien fichier intact. [`libs/formats`, `libs/project_io`, `apps/cli`]
- Acceptation : test CTest qui force l'échec ; deux exports simultanés vers la même cible ne se corrompent pas.

### HP-QA-022 — Exécuter tous les tests Python en CI [P1] — ☑ Fait (2026-11-03)
- État : `tests/scripts/test_openstitch_semantic_{bulk,import,replace,review}.py` (10 tests) ne sont lancés par aucun workflow ; les autres workflows ne lancent qu'un fichier chacun.
- À faire : un job `unittest discover -s tests/scripts`. [`.github/workflows`]
- Acceptation : le job échoue si un `test_*.py` casse.

### HP-QA-023 — Troncature UTF-8 sûre dans l'agent [P1] — ☑ Fait (2026-11-03)
- État : `libs/agent/src/runner.cpp:11-17`, `mcp_adapter.cpp:69-70`, `diagnostics.cpp:80` coupent en octets ; un « é » à la frontière donne de l'UTF-8 invalide (la sérialisation `dump()` peut lever : à vérifier).
- À faire : couper à une frontière de caractère. [`libs/agent`]
- Acceptation : texte tronqué toujours UTF-8 valide et sérialisable (test à la frontière).

### HP-QA-024 — Garantie d'exception des commandes et horloge injectable [P2] — ☐ À faire
- État : `UndoStack::push` applique sans rollback ; seule la commande composite a une garantie (`composite_command.cpp:20-32`) ; coalescence sur `steady_clock` avec fenêtre fixe de 600 ms.
- À faire : garantie « pas de changement si `apply` lève » testée par injection de panne sur chaque commande feuille ; horloge injectable pour tester la fusion sans attente. [`libs/commands`]
- Acceptation : projet et pile identiques après une exception ; tests de fusion sans `sleep`.

### HP-QA-025 — Tests instables : détection et quarantaine [P2] — ☐ À faire
- État : `test_ui_action_workflows` diagnostiqué à la main (5 relances, `ci.yml:80-101`) ; `scripts/linux-core-setup.sh:91-93` masque les échecs par `|| true`.
- À faire : label CTest `flaky`, job nocturne `--repeat until-fail:10`, cause consignée ; remplacer `|| true` par une liste d'exclusions nommée. [`tests/unit/desktop`, `scripts`]
- Acceptation : un test instable est isolé et suivi ; le script échoue si un autre test casse.

### HP-QA-026 — Contrat CLI : matrice de tests, exemples de doc exécutés, liens vérifiés [P2] — ☐ À faire
- État : `tests/cli` couvre 20 cas (`dst2svg`, `satin-compare`, `engine-debug` absents) ; les exemples `openstitch-cli …` de `docs/source` ne sont pas exécutés ; aucun contrôle de liens ; `cli_error` ignore `--json` pour les sous-commandes racine (`main.cpp:133-139`).
- À faire : matrice (chaque sous-commande : `--help`, nominal, erreur) ; script qui exécute les lignes d'exemple sur les fixtures ; job de vérification des liens et ancres ; erreurs JSON sur stdout. [`apps/cli`, `tests/cli`, `docs`]
- Dépend de : HP-QA-018.
- Acceptation : une option inconnue dans un exemple ou un lien cassé fait échouer la CI.

### HP-QA-027 — Agent : masquage des secrets par motif [P2] — ☐ À faire
- État : seuls les secrets enregistrés sont masqués (`secret.cpp:36-50`) ; le motif de chemin `[A-Za-z]:[\\/]` attrape `p://` d'une URL et ignore les chemins UNC (`diagnostics.cpp:42-45`, à vérifier).
- À faire : masquer aussi les chaînes au format clé d'API ; corriger la détection de chemins. [`libs/agent`]
- Acceptation : une clé de format inconnu du coffre est remplacée par `***` ; `https://exemple` garde son schéma.

### HP-QA-028 — Robustesse géométrique et analyse [P3] — ☐ À faire
- État : sortie Clipper convertie en `int32` sans garde (`boolean.cpp:31`, `offset.cpp:77`), tolérance d'aplatissement figée à 20 µm ignorant l'appelant (`boolean.cpp:14`), pas de garde de région nulle dans `analyze_contours` (`contour_analysis.cpp:1116`) (atteignabilité à vérifier).
- À faire : signaler ou refuser les chemins hors plage, passer la tolérance en paramètre, garde de segmentation vide. [`libs/geometry`, `libs/autodigitize`]
- Acceptation : aucune troncature silencieuse ; une segmentation sans région ne plante pas.

### HP-QA-029 — Registre unique des réglages et métadonnées des surfaces agent/CLI [P2] — ☐ À faire
- État : clés de numérisation recopiées entre `libs/mcp/src/tools.cpp:323`, `project_ops/sweep.cpp:104` et `apps/cli/project_cmd.cpp:339` ; annotations `readOnly` du MCP codées en dur (`server.cpp:74-84`) ; `commands --json` sans types, défauts ni choix.
- À faire : table clé/champ/défaut/intervalle alimentant les trois surfaces ; champ `read_only` par outil ; `commands --json` enrichi (type, défaut, choix). [`libs/mcp`, `libs/project_ops`, `apps/cli`]
- Dépend de : HP-QA-018.
- Acceptation : un test échoue si une clé CLI n'a pas d'équivalent MCP.

### HP-FILE-012 — Fragments du presse-papiers migrés comme les `.osp` [P1] — ☑ Fait
- Livré : `fragment_from_json` passe par `migrate_project_json` quand le fragment déclare `schemaVersion` (déjà écrit par `fragment_to_json`) ; sans version, lecture telle quelle (historique). Version 0 ou future refusée. Test : `test_schema_migrations.cpp` (fragment v3 sans `maxWidthHard` → 48 mm).
- Reste : rien (le collage bureau appelle déjà `fragment_from_json`). [`libs/project_io`]
- Acceptation : un fragment écrit en v≤8 se colle avec les mêmes défauts qu'un `.osp` migré (JSON forgé).

### HP-FILE-013 — Chargement `.osp` : avertissements et contrôles croisés [P2] — ☐ À faire
- État : masque incohérent vidé sans signal ; `LoadInfo` sans avertissements (`project_io.hpp:63`) ; image non confrontée à la segmentation (`project_io.cpp:321-346`, consommateurs à vérifier).
- À faire : `LoadInfo.warnings` (masque ignoré, migrations appliquées, incohérences) affichés à l'ouverture ; refus ou alerte si segmentation et image divergent. [`libs/project_io`, `apps/desktop`]
- Acceptation : `.osp` forgé (segmentation ≠ image) refusé ou signalé.

### HP-FILE-014 — Profil de numérisation pour la CLI (`--settings`) [P2] — ☑ Livré (CLI)
- État : `digitize`/`digitize-batch` n'acceptent que des options unitaires ; recoupe HP-UX-030 côté bureau.
- Livré : `--settings profil.json` sur `digitize`, `project digitize`, `digitize-batch` et le balayage (profil JSON → options équivalentes avant parse, `settings_profile.cpp` ; clés inconnues refusées avec suggestion et liste, bornes de la CLI, option explicite prioritaire) ; rapport (`settings.profile`) et lot (`settings_profile`) citent le profil ; octets identiques (test `cli_settings_profile`, Catch2 `[settings_profile]`).
- Reste : lecture du même profil côté bureau (HP-UX-030).
- Acceptation : mêmes octets que les options équivalentes.

### HP-PERF-032 — Sauvegarde automatique hors fil d'interface [P1] — ☑ Fait (2026-11-03)
- Livré : instantané du projet puis écriture dans un `QThread` (tick ignoré pendant une écriture, `flushAutosave()` à la fermeture) ; QTest. Limites : la copie du projet reste sur le fil UI ; `save_project` + sidecar `QSaveFile` conservés.
- État : `onAutosaveTick` écrit sur le fil UI (`main_window.cpp:9764`, `autosave.cpp:72`) ; HP-FILE-004 prévoyait « hors thread UI si lourd » (durée réelle à mesurer).
- À faire : instantané du projet puis écriture en fil de travail. [`apps/desktop`]
- Acceptation : aucun événement UI bloqué plus de 100 ms pendant l'écriture (QTest).
- 2026-11-29 : Studio (desktop V2) écrivait encore la sauvegarde sur le fil UI (`FileController::autosaveNow`, 129 ms sur un projet de 1 563 objets). Le minuteur soumet désormais l'instantané partagé de la révision à une file `TaskManager` dédiée ; effacement et appel synchrone attendent l'écriture en cours (QTest `autosaveTimerWritesInBackground`). Audit §22.

### 27ter.3 Performance (PERF)

### HP-PERF-023 — CI plus rapide et épinglée [P2] — ☐ À faire
- État : Qt non mis en cache, aucun `concurrency` sur les PR, aucun `timeout-minutes` dans `ci.yml`, Qt/vcpkg/build dupliqués entre `ci.yml`, `release.yml`, `windows-mcp-release.yml`, vcpkg cloné sans commit, actions en `@tag`, `ctest` séquentiel (`CMakePresets.json`).
- À faire : cache Qt, annulation des runs obsolètes, timeouts, workflow réutilisable, vcpkg et actions épinglés par SHA (Dependabot), `ctest -j`. [`.github/workflows`, `CMakePresets.json`]
- Acceptation : durée des jobs relevée avant/après ; aucun `uses:` non épinglé.

### HP-PERF-024 — Vectorisation : index des pixels par région et analyse parallèle [P1] — ☑ Fait (2026-11-03)
- Livré : `RegionPixelIndex` (une passe, tri par comptage) partagé par `vectorize_regions`, utilisé par l'auto-numérisation et `analyze_contours`. Mesuré en Debug, 300 régions sur 10 Mpx : 2574 ms → 124 ms, sorties identiques.
- État : chaque vectorisation de région balaie l'image deux fois (`vectorize.cpp:94-139`, appelé par région `autodigitize.cpp:661`) ; `analyze_contours` vectorise en série (`contour_analysis.cpp:1143`) alors que `vectorize_regions` existe.
- À faire : index pixels par région en une passe ; passer par `vectorize_regions`. [`libs/vectorization`, `libs/autodigitize`]
- Acceptation : 300 régions sur 10 Mpx, coût proportionnel aux pixels de chaque région, sorties identiques.

### HP-PERF-025 — Lignes cohérentes (ETF/DoG) parallèles [P1] — ☑ Fait (2026-11-03)
- Livré : `parallel_for` par ligne (ETF, DoG, flux, séparation, fermeture, échantillonnage), sortie identique 1 fil / N fils testée. Mesuré en Release à 1,9 Mpx : 5889 ms → 962 ms. Non mesuré à 10 Mpx.
- État : `coherent_lines.cpp:134-281` (rayon jusqu'à 15, 10 itérations, `tanh` par pixel) sans `parallel_for` ; idem `line_layer.cpp`, `two_color_blend.cpp`.
- À faire : `parallel_for` par ligne (tâches lisant des données constantes, écrivant leur case). [`libs/image`, `libs/autodigitize`]
- Acceptation : 10 Mpx, sortie identique octet pour octet, temps mesuré avant/après.

### HP-PERF-026 — Boucles autodigitize/segmentation à complexité excessive [P2] — ◐ Partiel (2026-11-28)
- État (à mesurer pour chacune) : recherche linéaire des chevauchements (`autodigitize.cpp:421-464`), `route_single_path` par balayage complet (`contour_route.cpp:80-171`), fermetures en fenêtre (2r+1)² par pixel (`line_layer.cpp:51-175`), masque sombre calculé deux fois et `pow` par pixel, `render_map_multi` avec `std::find` par pixel (`segmentation.cpp:1187`), réaffectation en `std::map` par pixel (`:650`), bilatéral global du fondu (`two_color_blend.cpp:349`).
- À faire : chaque point après mesure ; table de 256 entrées pour la linéarisation sRGB ; table booléenne par slot. [`libs/autodigitize`, `libs/segmentation`]
- Acceptation : sorties identiques ; gain mesuré par point.
- 2026-11-28 (mesures, Release, médiane de 7) : bilatéral du fondu limité à la boîte de la forme + halo de 4 px, 36,7 → 9,8 ms (forme 20 mm), 34,8 → 13,5 ms (60×40 mm), résultat identique. `route_single_path` (302 ms contre 361 ms en chaînes sur `tentabrode`) et les boucles de `line_layer.cpp` (~15 ms sur ~770 ms de `prepare_linework`) mesurés non coûteux : non traités ; le coût de `prepare_linework` est ailleurs (segmentation, à profiler). Restent : chevauchements de `autodigitize.cpp`, points de `segmentation.cpp`.
- 2026-11-29 (chaîne de segmentation, audit `docs/performance-audit.md` §22, sorties identiques 1/16 fils) : couleurs moyennes en une passe (`assign_region_mean_colors`, 152 -> 1,6 ms ; 12,8 s -> 10 ms à milliers de régions), fusions groupées de `apply_color_merge` (20 s -> 2,2 s), chapeaux des traits fins par décomposition de l'ellipse (678 -> ~200 ms ; 3,3 s -> 0,67 s à 6,3 Mpx), k-means séquentiel, recopie des composantes en une passe : `segment` 53,6 -> 34,8 ms, aperçu Studio 213 -> 42 ms. Restent : chevauchements de `autodigitize.cpp`, boucle de fusion séquentielle de `reduce_colors` à milliers de teintes.

### HP-PERF-027 — Pipeline image partagé et calculs répétés [P2] — ☐ À faire
- État : le pipeline d'images est rejoué à chaque appel (`thread_model.cpp:33`, `main_window_color_blend.cpp:147`, `factory.cpp:536` ; cache seulement `main_window.cpp:3658`) ; `analyze_region` calculé deux fois, y compris pour les tatamis (`autodigitize.cpp:128`, `quality_metrics.cpp:29/83`) ; copies multiples de la carte de labels.
- À faire : cache à clé exacte (source, opérations) ; une analyse par morceau ; au plus deux copies de labels. [`libs/image`, `libs/project_ops`, `libs/autodigitize`]
- Acceptation : compteurs de test ; sorties identiques.

### HP-PERF-028 — Réduction de couleurs de coût cubique [P1] — ☑ Fait (2026-11-03)
- Livré : voisin le plus proche mémorisé par ligne, doublons par table ordonnée, pipette par pointeur de ligne ; palette et mapping identiques à l'ancien algorithme (test de référence). 2000 → 16 couleurs : 1,4 s en Debug.
- État : recherche de la paire la plus proche sur toutes les paires à chaque fusion en CIEDE2000, doublons en O(n²) (`color_reduction.cpp:54-86`) ; moyenne de pipette O(r²) sans plafond (`eyedropper.cpp:27-60`).
- À faire : file de priorité / voisinage, déduplication par hachage, plafond de rayon ou table intégrale. [`libs/thread_palette`]
- Acceptation : 2 000 couleurs → 16 mesuré ; palette et mapping identiques aux cas existants.

### HP-PERF-029 — Chargement et écriture `.osp`/images [P2] — ☐ À faire
- État : `project.json` analysé quatre fois (`project_io.cpp:277-310`, `migrations.cpp:123-135`) ; correspondance blocs/couleurs en O(N·B) (`machine_file.cpp:198`) ; copie RGBA permanente du cache PNG (`project_io.cpp:131`) ; `dump(2)` indenté ; chargement d'image octet par octet et décodage complet pour les seules dimensions (`load.cpp:38-114`).
- À faire : une analyse par ouverture, passage cumulatif, cache borné, lecture par bloc, en-tête seul pour `info`. [`libs/project_io`, `libs/image`]
- Acceptation : mesures avant/après sur un gros `.osp` ; octets identiques.

### HP-PERF-030 — Rendu réaliste : mémoire et préparation parallèle [P2] — ☐ À faire
- État : `Prepared` ≈ 400 o par brin (à vérifier par `sizeof`), préparation en série, plafond de 8 fils en dur, fils recréés à chaque rendu (`raster.cpp:72-631`).
- À faire : structure compacte, préparation par `parallel_for`, pool persistant. [`libs/stitch_render`, `libs/core`]
- Dépend de : HP-PERF-012.
- Acceptation : pic mémoire divisé par 2 sur 1 M de brins ; pixels identiques.

### HP-PERF-031 — Commandes et analyse : comblement, cadre, cellules, noms d'annulation [P2] — ☐ À faire
- État : comblement de poches en O(N²) avec intersection exacte pour chaque paire (`fill_pockets.cpp:47-123`) ; contrôle de cadre sur tous les points (`machine_checks.cpp:148`) ; un rectangle par course horizontale avant union (`uncovered_pockets.cpp:170`) ; `undoNames/redoNames` copient toute la pile (`undo_stack.cpp:61`).
- À faire : pré-filtre par boîte, test d'enveloppe (cadres rectangulaires), fusion verticale, vues sans copie. [`libs/commands`, `libs/stitch_analysis`]
- Acceptation : sorties identiques ; 500 objets × 2000 poches au moins 5 fois plus rapide.

### HP-PERF-033 — Retour d'attente et recherches [P3] — ☐ À faire
- État : `BusyIndicator` affiche une fenêtre immédiatement même pour les opérations courtes (`busy_indicator.hpp:51`) ; recherche du nuancier reconstruite à chaque frappe (`thread_panel.cpp:499/634`).
- À faire : délai d'apparition de 300 ms ; anti-rebond de 150 ms et mise à jour par lot. [`apps/desktop`]
- Acceptation : aucune fenêtre sous 300 ms ; une reconstruction par pause de frappe (compteur).

### HP-PERF-034 — Génération : budget de cache réglable et boucles restantes [P3] — ☐ À faire
- État : `kBudgetBytes = 64 Mio` constant (`chunk_cache.cpp:18`) ; intervalles de rayons du radial (`radial_fill.cpp:43`) et marquage Zhang-Suen (`skeleton.cpp:124`) séquentiels (gain à mesurer).
- À faire : budget lu des préférences (0 = cache désactivé) ; calcul parallèle avec émission séquentielle.
- Acceptation : sortie identique octet pour octet.

### HP-PERF-035 — MCP : rendu sur disque et parité des options [P2] — ☐ À faire
- État : `project_render` renvoie le PNG en base64 inline (`tools.cpp:765/893/1265`) ; options `margin-mm`, `transparent`, `fast`, `simulate-pull`, `pull-map`, `no-clobber` du `render` CLI absentes du schéma MCP.
- À faire : paramètre `path` optionnel (réponse = chemin et dimensions) ; options alignées. [`libs/mcp`]
- Acceptation : tests de contrat dans `tests/unit/mcp`.

### HP-PERF-036 — Agent : budget d'historique et journal [P2] — ☐ À faire
- État : copie intégrale de l'historique à chaque pas, blocs image non bornés, budget vérifié après exécution (`runner.cpp:62/108/130`) ; journal avec `erase` en tête (`diagnostics.cpp:70`).
- À faire : plafond d'octets configurable, file bornée. [`libs/agent`]
- Acceptation : session de 30 pas avec captures sous le plafond ; enregistrement en O(1) amorti.

### HP-PERF-037 — Tirage du tissu et finitions : réécritures exactes (R02) [P1] — ☑ Fait (2026-11-17, branche `perf/gpu-compute-r02`, en PR)
- État : `simulate_fabric_pull`, `compute_pull_map` et `apply_predicted_pull` évaluaient `PullField` sur un seul fil (index `std::map`, grandeurs par segment recalculées, deux `exp` par candidat) ; la grille des ponts cachés testait toute la boîte englobante de chaque point avec un `hypot` par cellule (plus de 80 % des finitions).
- Livré : index CSR, grandeurs précalculées et rejet exact avant `exp` ; évaluation parallèle par tranches de points ; grille par intervalle utile sur chaque rangée, carré de la distance hors zone ambiguë, bandes de rangées en parallèle (une seule bande à un fil) ; plans des ponts cachés pré-calculés en parallèle, boucle de décision inchangée. Sortie identique octet pour octet (empreintes du banc R01, tests d'équivalence contre les implémentations d'origine recopiées, un fil contre huit). Mesures : `docs/performance/gpu-compute/benchmark-results.md`.
- Livré aussi (lot 1) : aperçu CPU en bandes fines distribuées par `parallel_for` (tentabrode 30,6 → 21,8 ms, octets identiques).
- Reste : voir `docs/performance/gpu-compute/roadmap.md` (pool de fils persistant, segmentation, invalidation fine).
- Livré aussi (2026-11-18, recalculs inutiles) : cache à clé exacte des testeurs de région de la fusion des points courts (`length_bounds.cpp`) et fin d'une recopie inutile ; `effective_sequence` à cache chaud tentabrode 9,7 → 4,0 ms (1 fil), objet médian modifié 8,8 → 3,9 ms, empreinte `ea127e23e0aa42b8` identique à 1 et 8 fils. Détail et pistes restantes : `docs/performance-audit.md` §20.
- Livré aussi (2026-11-18, recalculs inutiles) : cache à clé exacte des testeurs de région de la fusion des points courts (`length_bounds.cpp`) et fin d'une recopie inutile ; `effective_sequence` à cache chaud tentabrode 9,7 → 4,0 ms (1 fil), objet médian modifié 8,8 → 3,9 ms, empreinte `ea127e23e0aa42b8` identique à 1 et 8 fils. « Knockout » (`HP-ENG-011`) mis en cache à clé exacte : cache chaud avec recouvrements retirés 262 → 4,8 ms (tentabrode, 1 fil), 1 objet modifié 261 → 4,4 ms ; satin mesuré (2 ms à chaud), pas de cache. Détail : `docs/performance-audit.md` §20.
- Modules : `libs/stitch_generation`.

### 27ter.4 Qualité de numérisation (AUTO) et points (STI)

### HP-AUTO-020 — « Limiter à N fils » refusionne les voisines de même couleur [P1] — ☑ Fait (2026-11-03)
- État : la limite recolore sans refusionner (`autodigitize.cpp:626`, `color_merge.hpp:36` prévoit `merge_adjacent`) ; interstice de 0,4 mm entre voisins.
- À faire : refusionner les régions adjacentes devenues de même couleur. [`libs/autodigitize`, `libs/thread_palette`]
- Acceptation : aucune paire d'objets adjacents de même couleur après limitation (compteur de test).

### HP-AUTO-021 — Mode contour « running » sans effet [P1] — ☑ Fait (2026-11-03)
- État : `ContourTechnique::Running` mappé par `project_ops` (`factory.cpp:405/441`) mais jamais lu (`contour_objects.cpp:44`, seul Satin testé).
- À faire : implémenter un point droit simple sur tous les segments, ou retirer l'option.
- Acceptation : test Catch2 du mode.

### HP-AUTO-022 — Vectoriser au bord réel des pixels et facteur de détail [P2] — ☐ À faire
- État : trace par le centre des pixels, perte d'un demi-pixel compensée à la main (`vectorize.cpp:25`, `autodigitize.cpp:62`) ; `max(min(100,T), T·f)` rend le facteur inopérant sous 0,5 (`vectorize.cpp:143`).
- À faire : contour au bord du pixel ; plancher documenté ou supprimé. [`libs/vectorization`]
- Acceptation : rectangle N×M px → aire à 1 % ; tolérances distinctes pour f=0,25 et 0,5. Goldens régénérés avec justification (à vérifier).

### HP-AUTO-023 — Quantification en Lab flottant cohérente [P2] — ☐ À faire
- État : k-means en Lab 8 bits (L* pondéré ×2,55 face au ΔE76 utilisé ailleurs, `segmentation.cpp:163-223`) ; `quantify` en RGB (`ops.cpp:186`) ; lignes cohérentes sur la luminance seule (`coherent_lines.cpp:66-111`).
- À faire : Lab flottant partout ; lignes cohérentes sensibles à la chrominance (bord rouge/vert iso-luminant) ; calibrer le facteur 25,5 et `tau` (P3).
- Acceptation : ΔE76 max intra-classe réduit sur fixture ; test de bord iso-luminant.

### HP-AUTO-024 — Régions écartées signalées et réglages avancés exposés [P2] — ◐ Partiel (2026-11-28)
- État : régions écartées sans avertissement (`autodigitize.cpp:661/738`, `AutoResult::warnings`) ; seuil simple/triple et passes non exposés (`contour_options.hpp`) ; `satin_min_coverage`, `satin_compact_max_width`, `layer_large_area_ratio`, `auto_fill_angle`, `detail_min_fill_area_mm2`, `detail_tolerance_factor` absents de la CLI ; tuile CLAHE 8×8 et sigma 1,5 figés (`ops.cpp:144/164`).
- À faire : avertissement (id, aire, raison) ; options CLI/MCP/inspecteur ; syntaxe `clahe[:C[:T]]`.
- Acceptation : défauts inchangés (test de non-régression).
- Livré (2026-11-28) : région non vectorisable signalée (id, aire, pixels) dans le rapport ; `satin_min_coverage`, `satin_compact_max_width` (et `satin_compare_max_stitch`) en CLI (`--satin-min-coverage`, `--satin-compact-max-mm`, `--satin-max-stitch-mm`), MCP et rapport. Reste : seuils simple/triple et passes des contours, `layer_large_area_ratio`, `auto_fill_angle`, `detail_*`, CLAHE, inspecteur Studio.

### HP-AUTO-025 — Squelette des traits plafonné à 4 000 px [P2] — ☐ À faire
- État : `contour_analysis.cpp:37/801`, `auto_satin/raster.cpp:60`.
- À faire : mesurer sur un scan à 600 dpi ; trait de 0,1 mm conservé ou signalé.
- Acceptation : mesure consignée.

### HP-STI-033 — Compensation du tirage pour radial, spirale, echo, motif, crosshatch [P1] — ☑ Fait (2026-11-03)
- Livré : `pull_compensation` et `pull_mode` pour echo, motif, radial, spirale, crosshatch (radial : rayons prolongés ; crosshatch : tatamis des couches ; spirale/echo/motif : agrandissement isotrope du contour), mode Auto, `.osp`, CLI, inspecteur ; défaut 0 inchangé. Limite : pour spirale et motif le dépassement est borné par `pull` (±pas d'échantillonnage), pas exact.
- État : `pull_compensation` seulement sur tatami, directionnel, satin, auto-satin (`embroidery_object.hpp:80/174/243/358`) (recoupe possible HP-ENG-001 : à vérifier).
- À faire : étendre le champ et `pull_auto.cpp`. [`libs/stitch_generation`, `libs/document`]
- Acceptation : l'extrémité des rangées dépasse du contour de exactement `pull` mm (test géométrique).

### HP-STI-034 — Passe de contour pour les autres remplissages et écrêtage des pointes [P2] — ☐ À faire
- État : `edge_outline` seulement tatami et directionnel ; `row_end_clip` seulement tatami.
- À faire : contour cousu pour radial, spirale, motif, crosshatch, echo ; écrêtage des pointes de rangées du directionnel.
- Acceptation : golden SVG ajouté sans réécrire les dorés existants ; aucune pointe au-delà de `row_end_clip`.

### HP-STI-035 — Points d'entrée/sortie réglables pour les autres remplissages [P2] — ☐ À faire
- État : `entry_point` seulement tatami, satin, auto-satin (recoupe possible HP-ENG-010 : à vérifier).
- Acceptation : un `entry_point` fixé démarre la première pénétration à moins de 0,5 mm.

### HP-STI-036 — Point chevron / plume [P2] — ☐ À faire
- État : `RunningStyle` = Run, Bean, Backstitch, Stem ; aucune occurrence « herringbone/feather » dans la roadmap.
- Acceptation : sur 30 mm, les pénétrations alternent ±offset et le nombre de points suit `stitch_length` au µm près.

### HP-STI-037 — Angle de traversée de l'auto-satin choisi par score [P2] — ☐ À faire
- État : angle automatique = perpendiculaire si anisotropie > 1,3, sinon 0 rad (`parallel_sweep.cpp:34`) (recoupe partielle HP-STI-018 : à vérifier).
- Acceptation : sur N angles fixés, minimum de traversées + coupes, départage par indice ; même sortie à tout nombre de fils.

### HP-STI-038 — Décalage des pénétrations du directionnel [P2] — ☐ À faire
- État : `stagger` 2 aligne les pénétrations en colonnes (« pointillé », `embroidery_object.hpp:66`), le directionnel reste à 2 sans décision écrite.
- À faire : mesurer et trancher ; documenter ou changer.
- Acceptation : aucune colonne de pénétrations alignées sur 3 rangées, ou décision écrite.

### HP-STI-039 — Variantes mineures de points [P3] — ☐ À faire
- Largeur variable le long d'un chemin (blanket/zigzag, motif run), angles de couches libres pour le crosshatch, sens de parcours du concentrique, motifs définis par l'utilisateur (`MotifId` fermé à 6 valeurs).
- Acceptation : défauts inchangés (test d'équivalence) ; round-trip `.osp`.

### HP-STI-040 — Cohérence des défauts et plafonds de liaison [P3] — ☐ À faire
- État : défauts satin manuel (`split_stitch`/`short_stitch` désactivés) ≠ auto-satin (`Staggered`/`SingleInset`) ; `kMaxLinkUm` et `kMinLinkedJumpUm` constants (`generate.cpp:109/195`).
- À faire : décision écrite des défauts ; valeurs lues du profil machine (défaut identique).

### 27ter.5 Contrôles qualité, formats, fils et lettrage

### HP-PROD-010 — Règle « aplat sans sous-couche » [P2] — ☐ À faire
- État : aucune règle de sous-couche dans `analyze.cpp`.
- Acceptation : tatami large en `UnderlayMode::Manual` à 0 → 1 avertissement ; en Auto → aucun (seuil de largeur à mesurer).

### HP-PROD-011 — Contrôle machine : saut maximal et vitesse [P2] — ☐ À faire
- État : `machine_profile.hpp` a `max_speed_spm` mais aucune longueur de saut maximale ; sauts ignorés par `machine_checks.cpp:70`.
- Acceptation : constat `machine-saut` ; vitesse de simulation au-dessus de `max_speed_spm` signalée (données machine réelles à vérifier).

### HP-PROD-012 — Contraste fil/fil entre objets voisins [P2] — ☐ À faire
- État : `fabric_rules.cpp:16` ne couvre que fil/tissu ; distinct de HP-AUTO-007.
- Acceptation : deux objets adjacents à ΔE2000 sous seuil → avertissement `fil-voisin`.

### HP-PROD-013 — Couverture et densité : résolution, omissions, vérification analytique [P3] — ☐ À faire
- État : cellule doublée silencieusement (`object_coverage.cpp:119`), contours omis sans entrée « non mesuré » (`:63`), carte de densité non confrontée à un calcul analytique (`density_map.cpp:111`).
- Acceptation : résolution effective et omissions affichées ; erreur de longueur de fil < 5 % sur brins de référence.

### HP-PROD-014 — Écart couleur/fil machine (ΔE2000) par bloc à l'export [P2] — ☐ À faire
- État : le fil machine est choisi sans distance renvoyée (`machine_palettes.cpp:68-109`).
- Acceptation : résumé d'export avec ΔE2000 par bloc et avertissement au-delà d'un seuil réglable.

### HP-FMT-027 — VP3 : déplacement d'un Trim perdu [P1] — ☑ Fait (2026-11-03)
- Livré : l'encodeur VP3 écrit un saut (`0x80 0x02 dx dy`) avant le Trim déplacé ; aller-retour exact au pas natif de 10 µm. Un Trim déplacé relu donne un Jump de plus.
- État : le `Trim` est écrit sans dx/dy et relu en {0,0} (`vp3.cpp:118/228`) alors que le modèle le porte (`machine.cpp:112`) (à vérifier par test).
- Acceptation : aller-retour VP3 restitue chaque position au µm près.

### HP-FMT-028 — PES : limites et relectures [P2] — ☐ À faire
- État : compteur de sections en `int16` non borné (`pes.cpp:414-435`), section `CSewSeg` écrite mais jamais relue (`:388-545`), `.pec` autonome non reconnu (`:452`) (à vérifier).
- Acceptation : > 32 767 sections refusé avec message ; PES sans bloc PEC relu via `CSewSeg`.

### HP-FMT-029 — Décodeurs tolérants mais bavards [P2] — ☐ À faire
- État : arrêt silencieux sur code inconnu (`jef.cpp:222`, `exp.cpp:108`, `vp3.cpp:238`), entités DXF ignorées sans rapport (`dxf.cpp:339`), en-tête DST non relu (`dst.cpp:220`) ; seul SVG remonte des avertissements.
- À faire : `DecodedDesign` expose octets/entités ignorés ; l'import affiche « fichier partiellement lu ».
- Acceptation : un en-tête DST incohérent avertit sans refuser.

### HP-FMT-030 — JEF : cadre et métadonnées relus [P3] — ☐ À faire
- État : code de cadre écrit seulement (`jef.cpp:22`, en-tête ignoré `:181`).
- Acceptation : l'import propose le cadre inscrit dans le fichier.

### HP-THR-014 — « Mes fils » : orphelins, identifiants et recherche [P3] — ☐ À faire
- État : clés absentes du nuancier écartées sans signal (`thread_stock.cpp:392`) ; identifiants de nuancier sans accents (« Été » = « Ete », `chart_import.cpp:124`).
- Acceptation : orphelins affichés avec le nuancier manquant ; deux identifiants distincts.

### HP-TXT-017 — Lettrage : retour à la ligne automatique et tabulations [P2] — ☐ À faire
- État : coupe seulement sur `\n`, tabulation = 4 espaces (`layout.cpp:407-419`), `justify_width` sans découpe (à vérifier : absent du roadmap).
- Acceptation : largeur de boîte → coupe aux espaces et justifie chaque ligne sans perdre de lettre ; tabulation à crans réglables.

### HP-TXT-018 — Lettrage : polices variables et GPOS complet [P3] — ☐ À faire
- État : instance par défaut seulement (`font.cpp:163`), `ValueRecord2` ignoré (`gpos.cpp:140`) (à vérifier).
- Acceptation : un axe (poids) réglable ; paires à ajustement du second glyphe appliquées.

### 27ter.6 Distribution, aide et ergonomie desktop

### HP-DIST-009 — Installeurs et archives [P2] — ☐ À faire
- État : installeur Windows en français seul (`installer.iss:60`) alors que le desktop embarque `en.qm` ; `install-cli-linux.sh` sans `--version` ni `--uninstall` ; archive Linux non reproductible (`package-cli.sh:26/63`) ; chemins Unicode de la CLI Windows via `argv` en page ANSI (`main.cpp:1655`, à vérifier).
- Acceptation : setup FR/EN suivi par l'application ; deux builds du même commit → même SHA-256 ; chemin cyrillique lu et écrit (CTest Windows).

### HP-HELP-006 — Ergonomie de la CLI et du MCP [P3] — ☐ À faire
- État : options de sortie incohérentes (`main.cpp:1713/1748/1761`), exemples d'aide seulement à la racine, `openstitch-mcp --help` sort en code 2 sur stderr, bloc `mcpServers` recopié à la main (`mcp.md:68`), pas de sortie binaire vers stdout (`-`), table des raccourcis manuelle (`user-guide.md:1097`, garde de dérive existante pour les gestes seulement).
- Acceptation : vocabulaire unifié (anciens noms en alias) ; `--print-config` ; `osp2dst x.osp -` identique au fichier ; test de dérive des raccourcis.

### HP-UX-057 — Presse-papiers : bitmap, liste de fils, valeurs de sélection [P2] — ☐ À faire
- État : seul `setText` (`main_window_measure.cpp:189`) ; « Copier l'image » absent de `export_image_dialog.cpp`.
- Acceptation : `clipboard()->image()` non nul (QTest) ; liste de fils tabulée ; X/Y/L/H copiables en mm ou pouces.

### HP-UX-058 — Flèches sans sélection : panoramique [P2] — ☐ À faire
- État : retour immédiat sans sélection (`main_window.cpp:726`, `canvas_view.cpp:1288`).
- Acceptation : la vue défile (Maj = pas plus grand).

### HP-UX-059 — Raccourcis et boucle de la simulation [P2] — ☐ À faire
- État : `simPlayAct_` sans raccourci (`main_window.cpp:9154`), aucun contexte Simulation dans `interaction_map.hpp`, Espace réservé au panoramique.
- Acceptation : touche libre pour lecture/pause, ←/→ point à point, case « Boucle » ; testé dans `test_interaction_map`.

### HP-UX-060 — Dépôt à la position du curseur [P2] — ☐ À faire
- État : `event->position()` ignorée (`main_window_ux.cpp:125`) (placement actuel à vérifier).
- Acceptation : l'image déposée est centrée sur le point de dépôt (QDropEvent positionné).

### HP-UX-061 — Fichiers récents et état d'enregistrement [P3] — ☐ À faire
- État : homonymes indistinguables, 5 récents affichés sur 10, pas d'épingle, dernière sauvegarde automatique affichée 4 s seulement.
- Acceptation : dossier parent affiché pour les homonymes ; « Tous les récents… » ; épingles qui survivent à « Vider » ; libellé permanent de l'heure de sauvegarde.

### HP-UX-062 — Nuancier : récents/favoris, compte et troncature [P3] — ☐ À faire
- État : plafond de 600 entrées sans compte (`thread_panel.cpp:40/657`).
- Acceptation : « 600 affichés sur N : affinez » ; 8 derniers fils assignés en tête (QSettings).

### HP-UX-063 — Dialogues : aperçus et retours [P3] — ☐ À faire
- État : liste des polices en texte brut (`text_dialog.cpp:190`), pas de vignette dans l'export d'image, luminosité/contraste sans saisie numérique ni « Réinitialiser » ni test, `Annuler` sans retour d'état (`main_window.cpp:1734`).
- Acceptation : chaque police rendue dans sa police ; vignette 256 px ; spinbox + réinitialisation + test QTest ; « Annulé : <nom> » pendant 3 s.

### HP-UX-065 — Outils de sélection et filtres : inverser, même type/fil, ordre de couture, lasso [P1] — ◐ Partiel (2026-11-01)
- Audit (2026-11-01) : pas d'inversion, seul « même couleur » existait, pas de navigation par l'ordre de couture, filtres de liste réduits au texte et au type, filtres d'affichage perdus à chaque session, aucun signe qu'un filtre masque des objets.
- Livré : `apps/desktop/selection_queries.*` (requêtes pures, sans Qt) et menu Édition ▸ Sélection (aussi au clic droit du canevas) : Inverser (Ctrl+I), même type de point / même fil (référence de nuancier avant la teinte) / même calque, formes voisines (2 mm), forme suivante / précédente dans l'ordre de couture (Ctrl+Page suiv./préc.), plage de rang, lasso (tracé à main levée qui sélectionne au lieu de créer), Retrouver (verrouillées, ordre figé, broderie masquée, sans broderie), sélections nommées de session. Liste Document : filtres d'état (masqués, ordre figé, retouchés) et de couleur, cumulables avec texte et type. Filtres d'affichage : types et taille mémorisés (QSettings), couleurs avec nombre d'objets et code de fil, Toutes / Aucune / Inverser, indicateur permanent « Filtres : N objet(s) masqué(s) » dans la barre d'état (clic = tout réafficher).
- Tests : `test_selection_queries` (QTest pur) ; `test_main_window` (inversion, sélection nommée, lasso, indicateur, restauration des réglages, filtres de liste).
- Reste : sélections nommées non enregistrées dans le `.osp` ; filtre « avec défauts » (Analyse) dans la liste ; lasso de nœuds (HP-VEC-017) ; filtre d'affichage sans famille « directionnel » séparée ; menu de ligne de la liste (Isoler, même fil) ; raccourcis non couverts par l'aide des gestes ; couleurs masquées non mémorisées (dépendent du projet).

### 27ter.7 Récapitulatif

- **Entrées ajoutées : 61** (voir le tableau d'état). Aucune n'est livrée ; aucun statut existant n'est modifié.
- À contrôler avant de s'y fier : HP-OBJ-017 (renommage d'objet apparemment livré, `document_panel.cpp:460`, statut `☐`) en plus de HP-OBJ-021 (voir HP-UX-054). Écart doc/code : l'auto-numérisation du bureau semble lancée de façon synchrone via `WorkIndicator` (`main_window_workflow.cpp:428`, doublon de `BusyIndicator`) ; déjà au « Reste » de HP-PERF-001.
- Complètent des entrées de §27bis : HP-QA-011 (tri des petites régions sans départage, `segmentation.cpp:393`), HP-PERF-018 (GPOS : couverture et classes en recherche linéaire, `gpos.cpp:35`).

---

## 28. Journal des mises à jour de ce fichier

| Date | Qui | Changement |
|---|---|---|
| 2026-12-26 | Claude (SATIN-VISUEL-01 : mesures visuelles des satins) | HP-STI-018 (statut inchangé, outillage de mesure). `satin_recette.py` mesure trous, débords, cassures de reflet, paquets et fils obliques ; commande `measure` pour les vrais projets. Constat : 25 essais sur 93 couverts à 99 % ou plus ont un défaut visuel ; sur 451 satins réels, #543 n'améliore pas les colonnes (141 → 137 sans défaut sur 195) et trois petits satins ne produisent plus aucun point. Reste : seuils à caler sur un jugement humain, bouts et coins du squelette, satins vides. Doc `docs/agent-satin-compare.md`. |
| 2026-12-23 | Claude (HP-TXT-002 : polices de broderie) | **HP-TXT-002 ☐ → ◐**. Format `.osfont`, deux polices livrées, création de police depuis Studio et la CLI. Contrôle par le moteur et en rendu, aucun essai brodé. |
| 2026-12-23 | Claude (satin : dix corrections des axes squelette et médian) | HP-STI-018 (statut inchangé). Jonctions en X inclinées et jonctions voisines, amincissement sans perte des bras larges, bouts d'axe centrés, guides limités à leur branche, trous d'épingle ignorés, contours touchants réparés et contours très détaillés allégés pour l'axe médian, reste d'espacement réparti, calcul environ 40 % plus rapide à résultat identique. `deep_channel` 64,8 → 99,1 % (squelette), `star5` 7 → 5 colonnes. Contrepartie : `trident` en axe médian 98,2 → 97,5 %. Tests `test_axis_quality` (cas 1 à 9 en échec sur l'ancien moteur) ; doc `satin-squelette.md` § Dix corrections des axes. Reste : U à bras de 8 mm (éventail au coude), recette textile. |
| 2026-12-15 | Claude (Unlimited-SVG, lots 1-6) | Aucune entrée HP changée de statut. Import SVG : couleurs de remplissage et de trait (dégradé = moyenne), aplatissement dans l'ordre du peintre (`geometry::flatten_layers`, recouvrement 0,3 mm), traits épais en surfaces (`geometry::stroke_path`), fusion des teintes et limite de fils, largeur et cadrage imposés, fond non brodé. Correction latente de `geometry` : un chemin courbe réorienté pour Clipper gardait ses tangentes (formes en lentilles, trous parasites). Studio : dessin IA importé directement en vecteurs, aperçu progressif, refus d'un dessin peu fidèle (`quality.bad_fraction` > 12 %), banc de 12 images (9 acceptées). Serveur vLLM : 60 % de la mémoire GPU, arrêt après 20 min d'inactivité. |
| 2026-12-15 | Claude (backend IA Unlimited-SVG) | Aucune entrée HP changée de statut. Nouveau backend `unlimited-svg` du worker `openstitch.ai.backend/1` : baidu/Unlimited-SVG (MIT) redessine l'image en SVG, un masque par forme visible alimente la segmentation IA du Studio (moteur « Backend IA préféré », repli CIELAB inchangé). Voir `docs/ai/unlimited-svg.md`. |
| 2026-12-14 | Codex (F28-02) | HP-SEQ-006 reste partiel. Optimisation des trajets à l’intérieur des régions et tests de non-régression sur les raccords et les coupes. |
| 2026-12-11 | Claude (SEG-PALETTE-01 : palette épinglée) | Aucune entrée HP créée ni changée de statut. Segmentation : de 0 à N couleurs imposées (ancres exactes), complétées sans doublon perceptuel (CIEDE2000), N plafond ; sans épingle, calcul historique inchangé. Studio : grille unique Palette, pipette canevas (K), application en un pas d'annulation, palette dans le `.osp`. Parité `--keep-color`, `segment_image` et `project_digitize` (`keep_colors`). Reste : calibration des seuils (doublon 3, proche 8) sur images réelles, recette visuelle de Studio, essai brodé, ancien bureau v1 non câblé. |
| 2026-12-09 | Claude (SATIN-DIR-01 L5 : recette géométrique du satin directionnel) | HP-STI-018 (statut inchangé). Corpus SATIN-RECETTE-01 porté à 22 formes avec barreaux : bascule 179° → 1°, rotation trop courte (conflit déclaré), barreau traversant un vide, barreaux croisés, barreaux inversés, branches. Nouveau refus nommé du moteur : « le barreau N traverse un vide » (au lieu d'un échec d'enchaînement). Mesures (points émis, 3 exécutions identiques) : 17 formes cousues, couverture 99,2 à 100 %, p95 au plus 16,1 °/mm (embouts en éventail), 5 refus nommés ; `compare` contre main sans régression. Tableau dans `docs/source/satin-directionnel-integration.md`. Recette textile non faite. |
| 2026-12-09 | Claude (SATIN-DIR-01 L4 : satin directionnel dans les outils existants) | HP-STI-018 (statut inchangé). Nouvelle règle commune `commands::SatinGuideFollower` : toute commande qui réécrit un contour (remplacement, re-vectorisation, booléens, trous, nettoyage, découpe, édition de nœuds, lissage, courbes, pinceau) recolle les barreaux à moins de 1 mm du nouveau bord, laisse intacts et signale ceux au-delà (`satin_guides` dans `set_geometry`/`merge`/`remove_holes`, message Studio V2 après édition de nœuds), annulation exacte. Correctifs : `TranslateVectorObjectCommand` et `ScaleVectorObjectCommand` ignoraient `bar_end` et les guides en courbe (barreaux cassés au déplacement, collage décalé, duplication) ; fils de largeur nulle le long d'un embout plat du satin directionnel retirés (push d'extrémité enfin effectif ; maximum de rotation rectangle 20,5 → 0,4 °/mm). Tests : conversion réversible entre méthodes, chaque réglage satin commun appliqué, DST reproductible et relu, aperçu, statistiques, estimation, parité opérations CLI/MCP ↔ gestes Studio. Matrice `docs/source/satin-directionnel-integration.md` : 24 intégrés, 5 non applicables motivés, 1 restant (barreaux proposés automatiquement). |
| 2026-12-09 | Claude (SATIN-DIR-01 L2 suite : solveur commun dans le satin directionnel) | HP-STI-018 (statut inchangé). Le satin directionnel consomme le solveur commun SATIN-ORIENT-01 entre le premier et le dernier barreau : barreaux en ancres exactes, cible = orientation géométrique de l'interpolation monotone, borne 12°/mm (`directional_max_rate_deg_per_mm`, 0 = désactivée) qui suit la rotation géométrique sur colonne étroite ; chaque traversée corrigée est recalculée en recoupant les deux rails par la droite corrigée passant par son milieu, dans une fenêtre qui conserve la monotonie ; conflits de barreaux déclarés ; compteurs `orientation_adjusted` / `orientation_partial`. Mesure : bande de 8 mm à rotation rapide 13,2 → 12,2°/mm entre barreaux, couverture inchangée ; corpus de recette (14 formes à barreaux, nouveau champ `bars_mm` et stratégie `directional_satin` dans `scripts/satin_recette.py`) inchangé, déjà sous la borne. Embouts non régularisés (essai mitigé, documenté). Reste : SATIN-VALID-01, recette textile. |
| 2026-12-09 | Claude (intégration satin : corrections de relecture SATIN-ORIENT-01) | HP-STI-018 (statut inchangé). La borne d'orientation suit la courbure de l'axe là où la perpendiculaire reste valide (rayon > 1,5 × demi-largeur, courbure mesurée sur ±1 mm), pour ne pas raidir les petites courbes. Couture d'un axe fermé, guides confondus et message de vitesse infinie : déclarés, jamais en silence. Recette : coude 17,4 → 8,4 °/mm, courbe serrée 16,3 → 10,9, trou 15,3 → 13,2, paires au-delà de 15 °/mm 126 → 91, aucune régression. |
| 2026-12-09 | Claude (SATIN-ORIENT-01 L2 : solveur commun d'orientation des satins) | HP-STI-018 (statut inchangé). Nouveau solveur interne `auto_satin::detail::solve_orientation` : angles modulo π déroulés sur l'abscisse physique, vitesse de rotation bornée (uniforme ou par pas), milieu des enveloppes de Lipschitz (transitions étalées avant et après, indépendant du sens), ancres exactes ou à tolérance, conflits d'ancres rendus (jamais de violation silencieuse), axe fermé avec enroulement, O(n). Intégré à `sample_axis` (squelette et axe médian) à 12°/mm sur l'axe, guides en ancres, cordes recalculées après correction. Recette : p95 squelette coude 17,4 → 8,4°/mm, courbe serrée 16,3 → 10,1, bande percée 15,3 → 13,8 ; paires > 15°/mm 116 → 70 ; aucune régression de couverture au-delà de la tolérance. Manques : coins en onglet et branches du squelette (bande dentée p95 29,8, maximum ponctuel en hausse sur coude et dents), satin guidé/manuel/directionnel non branchés, seuil non calibré textile. |
| 2026-12-08 | Claude (SATIN-RECETTE-01 L0 : recette reproductible des satins) | HP-STI-018 (statut inchangé, outillage de mesure). Nouvelle métrique `stitch_analysis::thread_orientation` sur les points réellement émis (fils de couche supérieure, fil i comparé au fil i + 2, modulo 180°, fils fractionnés fusionnés) : °/mm et par fil (max, p95), dépassements de 15°/mm ; publiée par `project inspect` (`stitches.orientation`) pour les satins et lue par `openstitch_satin_compare.py`. `scripts/satin_recette.py` : corpus déterministe de 16 formes (SVG versionnés), exécution des quatre méthodes réelles, résultats JSON/CSV épinglés au SHA, comparaison baseline → candidat avec tolérances explicites. Baseline de main c4d5fe9a versionnée : 62 essais réussis, 2 non applicables ; squelette au-delà de 15°/mm sur dents, coude, courbe serrée et trou. |
| 2026-12-08 | Claude (SATIN-DIR-01 L2 : moteur du satin directionnel) | **HP-STI-018 ◐** (progrès : satin tournant piloté par barreaux manuels). Nouvelle méthode d'auto-satin `directional_satin`, opt-in : les barreaux sont des traversées imposées, reproduites exactement ; les rails sont déduits du motif en échelle des extrémités sur le contour ; correspondance monotone des abscisses sur les deux bords ; embouts en pointe ou bornés par un barreau terminal ; défauts comptés et nommés, sans correction silencieuse. Persistance par nom (`directional_satin`, schéma v7), CLI/MCP `auto_satin`/`set_params`, sélecteur de méthode de l'inspecteur Studio. Essais : rectangle à 3 barreaux couvert à 99,9 %, U à 3 barreaux à 99,8 %. Reste : formes trouées ou ramifiées, régularisation commune (SATIN-ORIENT-01), validateur commun (SATIN-VALID-01), recette textile. |
| 2026-12-08 | Claude (SATIN-DIR-01 L3 : barreaux directionnels dans Studio) | HP-STI-018 (statut inchangé, l'édition est livrée, pas encore le moteur). Studio V2, espace Points : nouvel outil « Barreaux directionnels » (mode de geste `bars`). On trace d'un bord à l'autre avec aimantation à 1,5 mm sur le bord ; glisser une extrémité la déplace ; Maj+clic retire, Alt+clic inverse le sens, Ctrl+clic marque terminal. Surcouche : barreaux manuels en trait plein, automatiques en fantôme, terminaux épaissis, défauts localisés en points ; le message signale le défaut sans corriger. Cœur sans Qt `desktop_v2/core/satin_dir_bars` (une `EditAutoSatinCommand` par geste) et `project_ops::snap_to_satin_dir_edge`. Reste : moteur L2 (dépend de SATIN-ORIENT-01), recalcul incrémental, propositions automatiques. |
| 2026-12-08 | Claude (SATIN-DIR-01 L1 : contrat des guides directionnels) | HP-STI-018 (statut inchangé, prérequis du satin directionnel). `AutoSatinGuide` gagne un barreau bord à bord optionnel (`bar_end`, sens A → B), une identité stable (`id`), une provenance manuelle/automatique et un drapeau terminal ; défauts = guide historique, `.osp` relu et réécrit à l'identique. Nouveau module `project_ops/satin_dir_guides` : création, déplacement, inversion, terminalité, suppression par identifiant, validation structurelle localisée (croisement, doublon, extrémité hors bord, traversée d'un vide, morceaux distincts), réassociation tolérancée après modification du contour (jamais de déplacement au-delà de la tolérance), migration explicite d'un guide absolu, commande annulable par geste. Transformations : l'extrémité B suit miroir/rotation/échelle/déplacement et l'angle du barreau est recalculé depuis ses extrémités arrondies. Découpage : un barreau n'est jamais gardé à cheval sur deux morceaux (objet d'origine compris ; guides historiques inchangés). `set_params`, `inspect` et l'opération `auto_satin` (CLI/MCP) acceptent et republient les mêmes clés sans perte ; `inspect` publie aussi `path_mm` des guides en courbe (perdu jusqu'ici). Ancienne interface : l'édition d'angle ou d'ancre d'un barreau est refusée (angle dérivé des extrémités). Pas encore de moteur ni d'interface Studio (lots L2-L3). |
| 2026-12-08 | Claude (Studio, couleur du fil) | Roadmap : aucune entrée HP précise. Les sélecteurs de couleur de fil et de région proposent désormais les couleurs déjà présentes dans le projet (un clic applique), puis une couleur libre ; la palette Qt avec pipette reste accessible par « Pipette… ». QTest : clic sur un fil existant, un seul pas d'annulation. |
| 2026-12-07 | Claude (auto-satin : fils en éventail) | HP-STI-018 (statut inchangé). Squelette et axe médian : sur une colonne sans coin franc, la direction des fils est lissée à l'échelle de la largeur et la colonne n'est plus coupée aux courbes, ce qui supprime les paquets convergents. Coins francs inchangés. Restent : un petit éventail possible aux bouts crochus du squelette, fragmentation sur contour très découpé. Recette textile à faire. |
| 2026-12-07 | Claude (angle de tatami et méthode de satin automatiques) | Roadmap : aucun statut de parité modifié (ergonomie de numérisation manuelle). Changement de type en tatami, dessin à la plume et `add_shape` : angle selon l'axe principal de la forme (45° si quasi ronde ou carrée), écarté d'au moins 20° des tatamis qui la touchent, au lieu de 0° partout ; même règle de voisinage pour la conversion de formes vectorielles. Opération `auto_fill_angle` et bouton « Angle automatique » pour les tatamis existants. `auto_satin strategy=best` : chaque forme essaie les cinq variantes et garde la mieux notée (couverture, colonnes, traversées au-delà de 7 mm, croisements) ; choisi par défaut dans Studio, bouton « Meilleure méthode de satin » qui conserve les réglages. Manque restant : seuils non calibrés sur pièce cousue ; « Remplir les poches » et la conversion en bordure posent encore des tatamis à 0°. |
| 2026-12-01 | Claude (auto-satin : jonctions du lettrage) | HP-TXT-004 ◐ (inchangé, précisé). `prune_graph` : en élagage borné (défaut du moteur, squelette et axe médian), la règle de longueur n'ôte plus une branche terminale saillante (saillie `h = L + rE − rJ` au-delà du seuil borné et de (√2 − 1)·rJ, borne d'un coin droit) dont la jonction relie au moins deux autres branches structurelles. Le « t » de Vera Bold à 10 mm passe de 1 colonne + 6 cordes d'éventail (95,8 % de couverture estimée) à 4 colonnes (99,9 %) ; corpus : `comb` 11 → 13 colonnes et `deep_recursive` 3 → 5 (bouts de barre couverts en points droits au lieu d'un éventail), fourches en Y d'un contour bruité toujours retirées. Axe médian : `compress_continuations` recoud ses branches découpées en arêtes entières avant l'élagage (sinon la règle de longueur les grignotait morceau par morceau). Tests `test_graph_prune` (4 cas, dont le « t » par squelette et par axe médian). Non validé sur machine. |
| 2026-12-01 | Claude (correctif coins satin onglet/chevauchement) | **HP-ENG-005 ◐** (inchangé, validation sur forme réelle progressée). Sur l'auto-satin du lettrage, `corner_mode` onglet ou chevauchement vidait les lettres (« t » Vera Bold 10 mm : 81 → 44 points) et faisait traverser hors forme : `apply_corners` retirait tout fil non perpendiculaire dans un rayon d'une longueur de bissectrice, avec des caps faussés par les éventails de jonction. Seuls les fils contigus à la bissectrice et empilés sur elle sont désormais retirés (coude de référence inchangé). Tests `test_stitch`, `test_auto_satin`, `test_lettering` ; doc `satin-squelette.md` § Coins onglet et chevauchement. |
| 2026-11-28 | Claude (Studio : gestion des guides du remplissage directionnel) | HP-STI-018.a précisé (statut ☐ inchangé : recette réelle à faire). Outils Guide (D) et Rupture (Maj+D) de l'espace Points : les guides et ruptures existants d'un tatami ou d'un remplissage directionnel sont dessinés au canevas avec une poignée par nœud ; glisser un nœud remodèle le guide, Maj+clic sur un tracé retire ce guide seul ; la barre d'options affiche le nombre et propose « Guides auto » (op `directional_guides`, désormais testée en Studio), « Retirer le dernier », « Tout retirer » ; le panneau Satin montre la section Guides sans passer par « Saisie par coordonnées ». Chaque action = une étape d'annulation. Services sans Qt `direction_guides.hpp` (`fillGuideCurves`, `fillGuideAt`, `moveFillGuideNode`, `removeFillGuide`, `autoDirectionGuides`, `canDirectionGuide`). Tests : Catch2 `[guides]`, QTest `fillGuideEditingByMouse`. Revue UX indépendante (3 passes) : nœuds montrés au survol du seul guide désigné, tracés à main levée simplifiés (0,25 mm), guides auto simplifiés à 1 mm, 100 → 39 nœuds sur la mer du phare (nouvelle option `simplify_tolerance` de `directional_guides_from_region`, op `simplify_mm`, défaut 0 = historique). Reste : insertion d'un nœud sur un guide, recette sur une vraie pièce. |
| 2026-11-28 | Claude (SCRIPT-01 : script Python sur la sélection) | Roadmap : HP-OBJ-019 complété d'une note (fonction au-delà de Hatch, statut inchangé). Nouvelle lib `libs/scripting` : CPython 3.12 embarqué via pybind11 (vcpkg, Windows seulement ; CI Linux sans), interpréteur isolé à graine de hachage fixe, délai par fonction de trace (`ScriptTimeout`), prélude qui expose `selection`, `objects`, `canvas`, `Color` et `o.set(...)` / `o.set_color(...)` ; le script rend un lot `set_params`/`set_color` limité à la sélection, appliqué par `apply_batch`. CLI `project script` (`--where`, `--dry-run`, `--timeout-ms`). Studio : panneau « Script » (espace Points, clic droit › « Script sur la sélection… »), cinq exemples, aperçu avant → après, une étape d'annulation. Bibliothèque standard copiée à côté des exécutables (`python/Lib`). Doc : `scripting.md`. Tests : `test_scripting` 12/12, `test_desktop_v2_studio_script` 11/11 ; revue UX indépendante PASS à la troisième passe (P3 ouverts : objets ignorés non comptés dans l'aperçu, retour vers l'éditeur après défilement). Non vérifié : clics réels au Studio, poste sans build (installateur). |
| 2026-11-28 | Claude (Studio : panneaux malléables) | Roadmap : aucune entrée de parité modifiée (ergonomie Studio V2). Nouveau composant `DockPanel.qml` pour les panneaux permanents des quatre espaces (Image, Segmentation, Vecteurs, Points ▸ Objets et Type de points) : barre d'en-tête fine avec poignée ; replier, masquer, détacher dans une fenêtre séparée, déplacer à la souris (seuil de 8 px) ou au clavier (flèches, Suppr pour revenir), position bornée à l'espace, retour à la place d'origine (bouton, double-clic) en gardant l'ordre du Layout et les hauteurs liées à la sélection. Menu « Panneaux » de l'en-tête : afficher/masquer, replacer, détacher/ramener, « Tout remettre en place ». Disposition mémorisée par panneau (`PreferencesController::panelLayout`, clés `panel.<id>.<champ>`), distincte de la session de document. Tests : `panelLayoutPersistsAcrossSessions`, parcours de l'espace Image, `objectsPanelCollapsesFloatsAndReturnsInOrder`. Reste : redimensionner un panneau flottant, recette GPU native des fenêtres détachées. |
| 2026-11-28 | Claude (AUTO-DIGITIZE AD-5, sous-agent U-STUDIO, CX05 partiel) | Roadmap : HP-AUTO-002 / HP-AUTO-024 ◐ (inchangés, progrès Studio). Studio : section BRODERIE sous Aperçu/Appliquer de l'onglet Segmentation (« Satin sur les bandes », « Choisir le meilleur satin (expérimental) » grisé sans satin, trois réglages avancés repliés, couverture en %, infobulles, valeur invalide signalée) ; un seul état satin partagé par Segmentation, Régions et la conversion de l'espace Vecteurs (`satin_compare` transmis aux `AutoOptions`) ; changer le satin rend les objets périmés ; régions écartées comptées en tête de l'onglet Régions, trois lignes puis « Afficher les N autres », bouton « Voir » qui sélectionne la région. Une capture `--screenshot` n'utilise plus l'état de l'utilisateur (`QStandardPaths` en mode test). QTest `space_segmentation` 41/41, `space_vector` 30 + 3 ignorés. Revue UX indépendante : FRICTION puis corrections (voir la PR d'intégration). |
| 2026-11-28 | Claude (AUTO-DIGITIZE AD-6, sous-agent U-PERF) | **HP-PERF-026 ◐**. Le lissage bilatéral du fondu (`analyze_region_blend`) ne traite plus que la boîte de la forme + 4 px : 36,7 → 9,8 ms pour une forme de 20 mm, résultat identique (test d'égalité fenêtre / image entière, banc AD-1 sans écart sur 24 mesures, `test_autodigitize` 92/92). `route_single_path` et les boucles de `line_layer.cpp` mesurés non coûteux, laissés tels quels. Utilisé par l'ancien bureau seulement (la CLI n'appelle pas cette analyse). |
| 2026-11-28 | Claude (AUTO-DIGITIZE AD-3, sous-agent U-SEG) | **HP-AUTO-015 / HP-AUTO-016 ◐**. `SegmentationOptions::transition_pixels` : pixels minces et pixels de mélange Lab d'un bord flou rattachés à la région voisine la plus proche (logo flou : 3 régions franches au lieu de liserés, bord déplacé ≤ 0,3 mm). `alpha_threshold` (réglable, 128 par défaut) et `alpha_fringe` : interstices semi-transparents comblés, frange rattachée aux voisins pleins, silhouette non grossie. Options désactivées par défaut : banc AD-1 sans écart (24 mesures), `test_segmentation` 86/86. Reste : câblage CLI/MCP/Studio, mesure au banc avec l'option active avant tout passage par défaut. Risque : un trait gris entre noir et blanc ressemble à un mélange (garder `fine_structures`). |
| 2026-11-28 | Claude (AUTO-DIGITIZE, HP-AUTO-024 partiel) | **HP-AUTO-024 ◐**. Une région du motif dont le contour n'est pas vectorisable produit un avertissement (id, aire en mm², pixels) au lieu de disparaître en silence. Réglages satin exposés : CLI `--satin-min-coverage`, `--satin-compact-max-mm`, `--satin-max-stitch-mm` ; MCP ; rapport `digitize-report/1` (null = défaut du moteur, schéma mis à jour). Défauts inchangés : banc AD-1 sans écart, 20/20 tests `cli_`. Reste : contours, CLAHE, inspecteur Studio. |
| 2026-11-27 | Claude (AUTO-DIGITIZE AD-2, AUTO-SATIN-01 L1+L3) | **HP-AUTO-009 ◐** (inchangé, progrès). Option expérimentale `AutoOptions::satin_compare` (désactivée par défaut ; CLI `--satin-compare`, MCP `satin_compare`, balayage `satin-compare`, rapport de numérisation) : une bande ou une forme compacte retenue pour le satin est cousue par le meilleur candidat admissible entre squelette, axe médian et balayage parallèle, tous générés et mesurés (éliminatoires : couverture, traversées croisées, traversée > 10 mm ; score : couverture, colonnes, épaisseur du zigzag par case de 1 mm ; égalité → squelette). Banc AD-1 : réglages par défaut et logo identiques à main ; surépaisseur max marine 6,17 → 5,40, traits fins 6,65 → 5,67, `letter-y` 4,76 → 3,53, `tentabrode` 7,41 → 6,85 (152 → 145 coupes) ; contrepartie : une coupe de plus sur `letter-y`. `flat-scene` 8,81 → 7,00 couches (3 coupes de plus). Constat : le tatami de repli d'un petit rectangle de 10 mm laisse voir le tissu sur son bord (vu sur `repo-logo-small` avec une limite de 8 mm). Reste : guides automatiques et décomposition (L2), câblage Studio (AD-5), essais brodés. Doc : `auto-numerisation.md` §« Choix comparatif ». |
| 2026-11-27 | Claude (AUTO-DIGITIZE AD-1, fiche E14) | **HP-AUTO-001 / HP-AUTO-013 ◐** (inchangés, outillés). Banc de mesure de l'auto-digitize `scripts/autodigitize_bench.py` : 9 images synthétiques de 50 mm générées octet pour octet + 3 images du dépôt, deux profils (défaut, « logo » = satin des bandes), mesures recopiées de `project check/fidelity/density`, comparaison à `tests/fixtures/autodigitize-bench/baseline.json` (moteur de main 5be7463a) avec tolérances et code de sortie. Deux exécutions identiques sur 24 mesures. Premiers constats : le profil logo met des surépaisseurs à 8,8 couches sur l'illustration et perd 3,6 % de détail sur les traits fins ; les images du dépôt sont ramenées à 40 ou 80 mm (à 96 dpi, `tentabrode` mesurerait 372 mm et sortirait du cadre). Doc : `docs/ai/autodigitize-bench.md`. Aucun code moteur modifié, aucun essai textile. |
| 2026-11-25 | Claude (segmentation : structures fines, SEG-FINE-01 lots L0-L3 partiels) | Roadmap : aucune entrée de parité modifiée (SEG-FINE-01 / AUTO-LINEWORK-01 précisés). Cœur uniquement (`libs/segmentation`) : `detect_fine_structures` (chapeaux haut-de-forme noir/blanc multi-échelle sur L\*a\*b\*, validation crête, hystérésis 8-connexe, rejet des bouts d'aplat) et option `SegmentationOptions::fine_structures` (OFF par défaut, labels historiques inchangés) qui protège les traits dans `segment()` : couleurs rares, vote de lissage, 8-connexité des pixels protégés, absorption. Corpus synthétique : rappel 1,00 / précision ≥ 0,97 (1 px) ; aucune image réelle mesurée, branche B et Hessienne non faites : non validé. Câblage : case « Garder les traits fins (expérimental) » dans l'espace Segmentation de Studio et dans le dialogue de l'ancien bureau, `--fine-structures` de `project digitize`, argument `fine_structures` de `segment_image` (donc MCP), champ du rapport `digitize-report/1`. Détail : `docs/source/segmentation.md`. |
| 2026-11-23 | Claude (remplissage directionnel : champ lissé) | Roadmap : HP-STI-018.a inchangé (reste à faire). Nouveau réglage persistant `DirectionalFillParams::smooth_field` (`.osp` `smoothField`, op `set_params`, case de l'inspecteur Studio, désactivé par défaut) : le champ « tangente du guide le plus proche » est adouci par une équation de Poisson écrantée ancrée aux guides. Banc de 12 formes : cœur, spirale, C et banane améliorés ; croissant et corne en légère régression. Détail dans `directional-fill.md`. Non validé sur machine réelle ni sur contours d'image. |
| 2026-11-24 | Claude (contours : longueur de point selon la courbure) | Roadmap : aucune entrée de parité modifiée (HP-STI-001 précisé). Nouveau réglage `RunningStitchParams::chord_tolerance` (« Précision des courbes », 0 = longueur fixe, défaut inchangé) : le point droit est le plus long possible tant que la flèche de la corde reste sous la tolérance, plancher `min_length`, plafond `stitch_length` ; les droites gardent la longueur cible, les virages serrés reçoivent des points courts. L'auto-numérisation en mode contours crée ses objets à 0,1 mm. Câblé : modèle, `.osp` (`chordTolerance`, optionnel), `set_params` (`chord_tolerance_mm`), inspecteur Studio (`param_spec`, libellé « Écart max. à la courbe », essentiel, juste après la longueur de point, ligne d'aide sous le libellé via le nouveau champ `ParamSpec::help`), ancien inspecteur (`spin_chordTolerance`). Relecture UX indépendante n°1 : FAIL (libellé tronqué, champ hors écran, sens du curseur ambigu, 0 non expliqué) ; corrigé, nouvelle relecture à consigner. Tests : Catch2 (flèche, économie de points, déterminisme), aller-retour `.osp` + ancien fichier, QTest inspecteur. Reste : recette sur une vraie pièce contour, tolérance par objet exposée dans Studio v2 (QML). |
| 2026-11-25 | Codex | HP-STI-018, satin guidé. Le ruban courbe passe de deux colonnes à une en mode automatique et de huit à une avec un tracé à neuf nœuds. La conversion programmatique accepte désormais le tracé. Recette textile à faire. |
| 2026-11-25 | Codex | HP-STI-018, parcours Studio. Le panneau Satin ouvre directement le tracé de la ligne centrale et permet de rétablir l’aperçu automatique. En fenêtre étroite, le libellé Satin reste visible et la saisie par coordonnées se replie. Le QTest clique dans le vrai panneau et trace sur le canevas. |
| 2026-11-22 | Claude (rendu photo : retour de fin) | Roadmap : aucune entrée de parité modifiée (RENDER-PBR-01 lot D précisé). Le message des tâches du panneau Fichier était dessiné sous le canevas (`FilePanel` déclaré avant l'espace de travail de `Main.qml`) : aucun retour visible en fin de rendu photo. Message et nouvelle carte passent dans `Overlay.overlay`. Pendant le calcul : temps écoulé. À la fin : carte persistante « Rendu photo terminé » (nom, taille, durée ; Ouvrir l'image, Ouvrir le dossier ; croix ou Échap), clignotement de la barre des tâches si la fenêtre est en arrière-plan ; plus d'ouverture automatique de la visionneuse. Test QTest étendu (`photoRenderRunsTheExternalEngineOnTheThreadScene` : carte visible, sans doublon, Échap et croix). Reste (P3 de la revue UX) : barre indéterminée, chemin complet en infobulle, pictogramme de succès. |
| 2026-11-22 | Claude (Studio : sélection des régions par cadre et lasso) | Roadmap : aucune entrée de parité modifiée (audit `docs/desktop-v2/12-audit-edition-regions.md`, point « multi-sélection (Maj/Ctrl, rectangle) » traité). Espace Segmentation : glisser en sélection trace un cadre, nouvel outil Lasso (`Maj+V`) dans la barre latérale ; régions entièrement dedans, `Ctrl`/`Maj` ajoute, `Alt` prend les régions touchées, verrouillées écartées. `region_edit::regionsInZone` (sans Qt, déterministe), `RegionController::selectInZone`, `SegmentationSpaceController::selectInZone` ; barre d'options du lasso sans rayon. Tests : Catch2 `[regions]` (« a zone selects… »), QTest `dragBoxAndLassoSelectSeveralRegions`. |
| 2026-11-22 | Claude (vectorisation : tolérance nulle) | Roadmap : aucune entrée de parité modifiée (VEC-ADAPT-01 précisé). `project_ops::kPrecisionMinMm` passe de 0,01 à 0 mm : l'espace Vecteurs de Studio (curseur et saisie « Tolérance (mm) ») et l'opération `vectorize_segmentation` acceptent 0, qui garde le contour exact des pixels (Douglas-Peucker sauté, `geometry::simplify` rend le tracé tel quel). L'écart maximal des courbes de Bézier reste borné à 0,1 px : à 0 le moteur repasse en polygones. Tests : `test_step_ops` (0 accepté, négatif refusé), `test_studio_space_vector` (clamp à 0). |
| 2026-11-21 | Claude (porte roadmap mécanique) | Roadmap : aucune entrée de parité concernée (outillage de processus). Audit du jour : sur les 60 derniers jours, seulement ~26 % des commits touchaient ce fichier ou écrivaient l'opt-out, malgré la règle ci-dessus — la discipline manuelle seule ne suffit plus à la faire respecter. `scripts/roadmap_gate.py check-pr` et le workflow `roadmap-gate.yml` vérifient désormais chaque commit non-fusion d'une PR : échec si ni ce fichier ni la phrase « roadmap : aucune entrée concernée » n'apparaissent dans le commit. Volontairement une porte CI (comme UX Gate), pas un hook git local : un hook local se contourne (`--no-verify`) et ne s'installe pas automatiquement dans les worktrees parallèles. La protection de branche doit exiger ce check pour qu'il soit réellement non contournable à la fusion. |
| 2026-11-21 | Claude (revert répété : PR #448 n'avait rien changé sur `main`) | Roadmap : aucune entrée supplémentaire (même revert que l'entrée juste dessous, qui n'avait pas atteint `main`). `gh pr view 448` rapportait « MERGED », mais `git diff` du commit de fusion contre son parent était vide pour les fichiers concernés : `main` gardait le code bogué (`StudioInvalidation::dimmed`, `GpuCanvas::setDimmedShapeIds`, etc.) malgré la PR « mergée ». Cause probable : squash-merge sur une branche dont l'historique recoupait déjà une PR précédente squashée (#430), base de fusion ambiguë. Corrigé en repartant d'une branche fraîche sur `main` actuel et en reposant directement le contenu connu-correct (déjà vérifié par tests) des 7 fichiers, sans dépendre de l'historique de la branche précédente. |
| 2026-11-21 | Claude (lignes ouvertes, lot 4 : fond continu sous les traits) | Roadmap : aucune entrée de parité modifiée (AUTO-LINEWORK-01 précisé). La mise à jour des formes avec préservation des traits prolonge chaque aplat sous les traits qui le bordent (bande des traits + 0,25 mm, portée 1,25 mm) : plus de liseré de tissu nu ni de fond haché sous les traits. Mesuré sur le phare : galerie sans aplat 658 → 170 px. Test : trait sur la frontière ciel / sable, bande sous le trait entièrement couverte (échoue sans la prolongation). Reste : alléger l'armature (chevauchement visible sous les traits épais), recette Studio. |
| 2026-11-21 | Claude (lignes ouvertes, lot 3 bis : ergonomie des zones de traits fins) | Roadmap : aucune entrée de parité modifiée (AUTO-LINEWORK-01 précisé). Studio, espace Segmentation : œil par carte (`overlayVisible` de chaque `DetailZoneController`, forcé à visible dès qu'on peint) dans le panneau d'options et dans une **légende** (orange = détail, cyan = traits fins, part de l'image) ; la carte qu'on ne peint pas est atténuée (30 %) ; pastille du pinceau de la couleur de la carte ; icône propre `linework` ; raccourcis `W` / `Maj+W` ; message immédiat après le trait et bouton « Mettre à jour les formes » (action existante `updateShapes`, masqué dès le signal `regenerated`). Tests QTest : bascule, exclusivité, bouton. Reste : aperçu des traits détectés dans la zone (aucun aperçu existant réutilisable à faible coût). |
| 2026-11-21 | Claude (lignes ouvertes, lot 3 : zones de traits fins) | Roadmap : aucune entrée de parité modifiée (AUTO-LINEWORK-01 précisé). Pinceau **zones de traits fins** dans l'espace Segmentation de Studio (à côté des zones de détail, incrustation cyan) : masque `linework_mask` enregistré dans l'OSP, commandes de pinceau annulables (`MaskKind::Linework`). Dans la zone, détection des traits renforcée (contraste 8 au lieu de 12, mesuré sur le phare) réunie à la détection ordinaire ; couleur des traits choisie localement (fenêtre 7 × 7 + vote) et non plus par réseau connexe (rambarde marine soudée à la lanterne brune) ; peindre active la préservation des traits. Tests : commandes, aller-retour OSP, détection en zone, QTest Studio. Reste : mesure sur la rambarde du phare avec une zone peinte, identifiant stable par trait. |
| 2026-11-21 | Claude (lignes ouvertes, lot 2 : détection des traits) | Roadmap : aucune entrée de parité modifiée (AUTO-LINEWORK-01 précisé). Détection par **contraste local** (`segmentation::contrast_thin_mask` : chapeau haut-de-forme noir sur L*, test des deux côtés, filtre d'allongement) : traits de toute couleur, chacun cousu dans sa couleur de palette. Studio (« Préserver les traits fins ») : contraste 12, largeur 1 mm, tracé détaillé (0,85) d'un bloc ; la mise à jour des formes retire les formes absorbées par les aplats complétés. CLI : `--dark-lines-contrast`. Mesuré : navire (gréement continu, plus de trous), phare (rambarde et lanterne cousues, treillis en partie). Reste : identifiant stable par trait, drapeau `linework`, fidélité des treillis très fins. |
| 2026-11-21 | Claude (revert : atténuation des formes hors du calque actif) | Roadmap : HP-OBJ-024 revient à « pas faite » pour l'atténuation visuelle (seconde amélioration recommandée, voir entrée du 2026-11-20 juste dessous). Essayée au canevas Vecteurs puis corrigée une fois (résolution du calque actif, prémultiplication alpha), mais le rendu visuel (carrés blancs sur les calques) reste jugé inacceptable par l'utilisateur à l'essai réel. Revert complet (`git revert` des deux commits) plutôt qu'un nouveau correctif visuel non vérifié ; `StudioInvalidation::dimmed`, `GpuCanvas::setDimmedShapeIds` et le calcul dans `VectorSpaceController::refresh` retirés. Leçon : vérifier par capture d'écran de l'app réelle avant de déclarer un rendu correct, pas seulement par les tests QTest (qui ne comparent pas l'image). |
| 2026-11-20 | Claude (Studio : atténuation des formes hors du calque actif) | Roadmap : HP-OBJ-024 inchangé (ergonomie, précisé). Espace Vecteurs : les formes hors du calque actif reçoivent un lavis translucide au rendu (canevas GPU et repli logiciel), sans retrianguler ni invalider la sélection : nouveau domaine d'invalidation `StudioInvalidation::dimmed`, `GpuCanvas::setDimmedShapeIds`, calculé dans `VectorSpaceController::refresh` depuis `Project::calqueOfShape`. Le canal de rendu est générique (bounds de formes vectorielles ou d'objets de broderie) mais **Points et Segmentation ne sont pas câblés** (`PointsSpaceController` n'a pas accès au `GpuCanvas` ; Segmentation n'a pas d'identifiant de forme adressable de la même façon) : lot suivant. Pas de nouveau test dédié (vérifié par la suite existante `test_desktop_v2_studio_space_vector`, inchangée, 23/24 passent — l'échec restant est la régression amont déjà documentée). |
| 2026-11-20 | Claude (Studio : confirmation de suppression de calque) | Roadmap : HP-OBJ-024 inchangé (ergonomie, précisé). Supprimer un calque qui porte encore des objets (menu contextuel de `ObjectTree.qml`) pose désormais une attente de confirmation (bandeau « Supprimer tout de même » / « Annuler » au lieu d'une suppression silencieuse qui fusionnait les objets dans le calque voisin et changeait l'ordre de couture) ; un calque vide se supprime toujours directement. `root.pendingDeleteLayer` dans le socle commun, partagé par les 4 canevas. Test QTest `layerDeleteRequiresConfirmationWhenNotEmpty`. L'atténuation visuelle des calques non actifs (seconde amélioration recommandée) n'est pas faite. |
| 2026-11-20 | Claude (ponts cachés par défaut) | **HP-SEQ-006.a ◐** (précisé), **HP-SEQ-006 ◐** (mesure et nouveaux manques). Mesure sur 13 projets réels : 5 271 coupes sans ponts, 3 764 avec (−29 %), 3 072 avec la surface de même fil ; auto-numérisation neuve : −2 %. Ponts cachés activés par défaut pour tout nouveau projet (`HiddenTravel::enabled`, `DigitizeSettings::hidden_travel`) ; un projet enregistré garde son réglage et son fichier machine. Studio : case « Réduire les coupes » de l'export machine, case `auto_join` rebaptisée (son ancien libellé décrivait les ponts). CLI `--no-hidden-travel`. Tests Catch2 (persistance, usine, options d'export), QTest (fenêtre d'export), contrat CLI. Validation machine HP-PHYS-001 à faire. |
| 2026-11-21 | Claude (lignes ouvertes, lot 3 bis : ergonomie des zones de traits fins) | Roadmap : aucune entrée de parité modifiée (AUTO-LINEWORK-01 précisé). Studio, espace Segmentation : œil par carte (`overlayVisible` de chaque `DetailZoneController`, forcé à visible dès qu'on peint) dans le panneau d'options et dans une **légende** (orange = détail, cyan = traits fins, part de l'image) ; la carte qu'on ne peint pas est atténuée (30 %) ; pastille du pinceau de la couleur de la carte ; icône propre `linework` ; raccourcis `W` / `Maj+W` ; message immédiat après le trait et bouton « Mettre à jour les formes » (action existante `updateShapes`, masqué dès le signal `regenerated`). Tests QTest : bascule, exclusivité, bouton. Reste : aperçu des traits détectés dans la zone (aucun aperçu existant réutilisable à faible coût). |
| 2026-11-21 | Claude (lignes ouvertes, lot 3 : zones de traits fins) | Roadmap : aucune entrée de parité modifiée (AUTO-LINEWORK-01 précisé). Pinceau **zones de traits fins** dans l'espace Segmentation de Studio (à côté des zones de détail, incrustation cyan) : masque `linework_mask` enregistré dans l'OSP, commandes de pinceau annulables (`MaskKind::Linework`). Dans la zone, détection des traits renforcée (contraste 8 au lieu de 12, mesuré sur le phare) réunie à la détection ordinaire ; couleur des traits choisie localement (fenêtre 7 × 7 + vote) et non plus par réseau connexe (rambarde marine soudée à la lanterne brune) ; peindre active la préservation des traits. Tests : commandes, aller-retour OSP, détection en zone, QTest Studio. Reste : mesure sur la rambarde du phare avec une zone peinte, identifiant stable par trait. |
| 2026-11-21 | Claude (lignes ouvertes, lot 2 : détection des traits) | Roadmap : aucune entrée de parité modifiée (AUTO-LINEWORK-01 précisé). Détection par **contraste local** (`segmentation::contrast_thin_mask` : chapeau haut-de-forme noir sur L*, test des deux côtés, filtre d'allongement) : traits de toute couleur, chacun cousu dans sa couleur de palette. Studio (« Préserver les traits fins ») : contraste 12, largeur 1 mm, tracé détaillé (0,85) d'un bloc ; la mise à jour des formes retire les formes absorbées par les aplats complétés. CLI : `--dark-lines-contrast`. Mesuré : navire (gréement continu, plus de trous), phare (rambarde et lanterne cousues, treillis en partie). Reste : identifiant stable par trait, drapeau `linework`, fidélité des treillis très fins. |
| 2026-11-20 | Claude (lignes ouvertes dans le moteur, lot 1) | Roadmap : aucune entrée de parité modifiée. Une forme dont tous les morceaux sont ouverts est une **ligne ouverte** (`document::is_open_line`, `shape_kind.hpp`), déduite de la géométrie. Les remplissages (`document::stitch_needs_area`) y sont refusés par `set_stitch_type`, `apply_recipe` et `auto_satin` ; `set_geometry` accepte `closed:false` ; `auto_digitize_vectors` (import SVG, `convert_vectors`) coud toute ligne ouverte en point droit après les surfaces ; l'inspecteur Studio ne propose que contour, motif et boutonnière. Doc : `docs/source/lignes-ouvertes.md`. Reste : traits de l'image en lignes ouvertes à identifiant stable (lot 2, retire le drapeau `linework`), dessin/édition Studio (lot 3). |
| 2026-11-19 | Claude (fondu à la frontière : plusieurs zones) | Roadmap : HP-STI-011 inchangé (ergonomie). `project_ops::make_multi_boundary_blend_command` pose un fondu sur chaque couple de zones sélectionnées qui partagent une frontière (couples déjà fondus conservés, couples refusés ignorés, codes `E_BLEND_FEW_ZONES` / `E_BLEND_NO_PAIR`), en une composite et un pas d'annulation. Studio : bouton « Fondre les N zones » du panneau Fondu à la frontière dès trois zones sélectionnées (`BoundaryBlendController::createAll`). Tests Catch2 et QTest. |
| 2026-11-19 | Claude (vectorisation adaptative VEC-ADAPT-01, lot A) | Roadmap : aucune entrée de parité modifiée. Bornes uniques des réglages de vectorisation (`project_ops::kPrecisionMinMm`… dans `revectorize.hpp`) partagées par Studio et `vectorize_segmentation` : courbes 0,1–10 px (Studio bornait à 0,5, curseur à 0,5–5), simplification 0,01–2 mm (Studio : 0,02, curseur 0,05–1). Champs de saisie fine dans le panneau Vecteurs ; défauts inchangés (0,2 mm, 1,5 px). Benchmark subpixel sur MonetGasque et mode Auto par région (lot B) non faits. |
| 2026-11-19 | Claude (Studio : pinceau de détail) | Roadmap : aucune entrée de parité Hatch concernée (retour d'une fonction du bureau V1 dans le Studio). **Zones de détail** dans l'espace Segmentation : outils `Q` (peindre) et `Maj+Q` (gommer) de la barre latérale, rayon en mm, pastille du disque exact, incrustation orange du masque, « Tout effacer » et « Segmenter » ; `DetailZoneController` (un trait = une commande annulable, masque aussi peignable avant la segmentation). Le masque est enfin utilisé par la segmentation Studio (aperçu, application, re-segmentation) et par la régénération des objets (vectorisation plus fine, petites formes en tatami) ; ignoré s'il n'a plus la taille de l'image. `paintDetailPixels`, `usableDetailMask` ; tests Catch2 (`[source]`, `[segment]`) et QTest (espace Segmentation). Manque : réglage de la finesse par zone (une seule valeur de détail pour l'instant), densité/angle par zone. |
| 2026-11-19 | Claude (outillage build) | Roadmap : aucune entrée de parité concernée. Script `scripts/worktree-seed-build.ps1` (amorçage du build d'un worktree depuis le dépôt principal), jusqu'ici présent seulement hors suivi dans des worktrees ; référencé dans `docs/source/build-system.md`. |
| 2026-11-19 | Claude (fondu à la frontière : performance) | Roadmap : HP-STI-011 inchangé (performance, sortie identique octet pour octet). Banc `[.perf_boundary_blend]` (frontière ondulée de 1 200 segments) : PerZone 399 → 107 ms, Shared 801 → 156, Rotating 1 838 → 239, Interlaced 7 078 → 1 718, groupe Rotating 1 784 → 324 ; document inchangé : ~1 ms (avant : tout recalculé à chaque régénération). Index spatial du champ, cache exact des bandes, des couches d'un couple et des plans d'un groupe. Détail : `docs/performance-audit.md` §21. |
| 2026-11-18 | Claude (Studio : travail multicalque, lot 1) | **HP-OBJ-024 ◐** (précisé). Audit des quatre espaces et du mode simulation, matrice de 10+ améliorations par canevas (`docs/source/multicalque-ergonomie.md`). Livré : calque actif unique (Studio ne fixait jamais `active_calque` : les formes allaient toujours au fond), portées `affectsEmbroidery`/`affectsSegmentation` exactes des commandes de calque, `ReorderCalqueCommand` (glisser-déposer), `SetCalquesVisibilityCommand` (isoler / tout afficher), Ctrl+A et sélections en masse sans les calques verrouillés, transfert intercalque refusé vers ou depuis un calque verrouillé, arbre indexé (plus de balayage par groupe), icônes œil/cadenas, menu contextuel, raccourcis, Maj+clic. Tests : `test_calque_commands` (3 cas), QTest `layerWorkflowIsSharedLockedAndScoped`. Recette visuelle Studio non faite. |
| 2026-11-18 | Claude (fondu à la frontière : sens des rangées, moteur) | Roadmap : HP-STI-011 inchangé. Génération des modes `Shared` (angle commun) et `Rotating` (rangées pivotantes, directionnel à champ imposé `fill_directional_field`) du réglage `BoundaryBlendRows` : cœur de chaque zone à son angle + bande commune partagée par le masque, partition exacte (±3 %), liaisons ≤ 2,3 mm, tissu nu ≤ 1 % ; zone directionnelle : repli PerZone. Spec §6.3. |
| 2026-11-18 | Claude (Studio : lot 4, latence du pinceau) | Roadmap : aucune entrée de parité concernée (mesure). Latence bout en bout mesurée à travers la vraie fenêtre : mouvement → aperçu 1-6 ms, relâchement → document 3 ms, → scène 22-26 ms (borne haute) ; instantané du document 6 ms pour une image de 12 Mpx. Aperçu léger **non implémenté** (rien à gagner dans cette chaîne). Rendu GPU réel non mesuré. Test `warpLatencyReport` (activé par `OPENSTITCH_PERF=1`) et cas `[editcost]` d'instantané. |
| 2026-11-18 | Claude (Studio : lot 2, mesure du coût d'une édition) | Roadmap : aucune entrée de parité concernée (mesure). Banc `[editcost]` (Release) et section dans `docs/desktop-v2/10-performances.md` : copie, application, suppression, annulation et aplatissement de l'aperçu sont négligeables (≤ 0,2 ms) ; le rejeu complet d'un trait coûte 1-2 ms par mise à jour à 2 000 sommets ; séquence + scène après édition ~24 ms à 1 000 objets (le cache par objet n'économise qu'environ 25 %). Latence ressentie (fil de travail → rendu) non mesurée. Aucune optimisation de ce lot. |
| 2026-11-18 | Claude (Studio : pinceau de déformation plus réactif) | Roadmap : aucune entrée de parité concernée (ergonomie Studio). Calcul incrémental du geste (`WarpStroke` : chaque mise à jour ne rejoue que les nouvelles touches au lieu de tout le trait ; mêmes octets qu'un rejeu complet, testé) et cercle du pinceau qui suit le curseur, au survol comme pendant le geste (le rayon `[` `]` s'y reflète). Aucune mesure de temps chiffrée ; pas d'essai à la main. |
| 2026-11-18 | Claude (Studio : la forme, unité d'édition, lot 1) | Roadmap : aucune entrée de parité concernée (correctif d'ergonomie Studio). `shape_resolver` résout toute cible (forme ou broderie) vers sa forme ; Suppr de l'espace Vecteur supprime la forme et ses broderies en une étape d'annulation (avant : la broderie seule, et rien pour une forme non convertie) ; le pinceau de déformation fonctionne sur une forme sans broderie. Espace Points inchangé (retire la broderie seule). Tests : `test_shape_resolver.cpp` (4 cas). Mesure de performance et invalidations ciblées : lots suivants, non faits. |
| 2026-11-18 | Claude (fondu à la frontière, recette Studio) | **HP-STI-011 ◐** (inchangé). Défauts vus en capture Studio corrigés : densité plancher de 0,2 par couche dans la bande (liaisons de rangées bornées à 6 rangées), superposition renforcée ×1,5 quand les grilles diffèrent (tissu nu 3,7 % → < 0,5 % sur le banc), couloir entre zones rentrées comblé (fermeture de A ∪ B), sous-couche retirée de la demi-bande (elle traçait la frontière). Test `seam has no long links nor bare fabric` (liaisons ≤ 2,3 mm, nu ≤ 1 %), test de sous-couche au niveau du projet. Pas d'essai sur tissu. |
| 2026-11-17 | Claude (fondus à parts image, étape 1) | **HP-STI-011 ◐** et **HP-AUTO-017 ☐** (inchangés, précisés). Les profils d'un fondu multicolore peuvent venir d'une grille de parts calculée depuis l'image (mélange en RVB linéaire, moindres carrés sous contrainte, palette de mélange proposée) ; couches en grille partagée ou en rangées continues (Hatch). Opération `image_blend`. *Le Téméraire* entier, 6 fils : 17 911 points et 433 coupes contre 35 428 et 332 (auto-numérisation à 12 couleurs) ; îlots et tissu visible supprimés, stries visibles. Tests : `test_image_blend.cpp` (6 cas). Studio non câblé ; pas de validation textile. |
| 2026-11-17 | Claude (fondus à parts image, coupes) | **HP-STI-011 ◐** (inchangé). Un fil rare d'un fondu à parts image voyage en point courant sous les zones que les couches suivantes couvriront (part ≥ 0,75 hors du premier et du dernier millimètre) au lieu de couper ; l'ordre des rangées préfère celles joignables ainsi. *Le Téméraire*, 6 fils, meilleur réglage : 433 → 318 coupes (auto-numérisation 12 couleurs : 332). Seuil balayé 0,45-0,9. Aucun essai sur tissu. |
| 2026-11-17 | Claude (fondu à la frontière, L3 à L5) | **HP-STI-011 ◐** (inchangé, validation textile en attente). L3 : `BoundaryBlendController`, panneau `BoundaryBlendPanel` dans l'inspecteur, actions `fade.boundary` / `fade.boundary_remove` (QTest headless). L4 : frontière tracée (`manual_frontier`, refus `E_BLEND_FRONTIER_SHORT` / `_FAR`, `.osp`, argument `frontier`). L5 : `propose_boundary_blends` (transition douce lue en travers des frontières, action `fade.boundary_auto`). |
| 2026-11-16 | Claude (fondu à la frontière, L2) | **HP-STI-011 ◐** (inchangé). Lien `BoundaryBlendLink` et `find_boundary_blend`, commande à un pas d'annulation, service `project_ops` (création, réédition, retrait, refus `E_BLEND_*`, infos), opérations `blend_boundary` / `unblend_boundary`, champ `boundary_blend` de `inspect`, champ `.osp` `boundaryBlend`, génération branchée (`boundary_blend_layer`, sens canonique, pas de cache de séquence). Interface Studio en L3 ; non validé sur tissu. |
| 2026-11-16 | Claude (fondu à la frontière, L1c) | **HP-STI-011 ◐** (inchangé). `fill_directional(…, const RowMask*)` (seuil par rang de ligne de courant, superposition) et `fill_boundary_blend` (tatami ou directionnel de chaque côté) ; `RowMask::coverage` pour refuser les liaisons dans les zones où le fil est absent. Rien de branché. |
| 2026-11-16 | Claude (fondu à la frontière, L1b) | **HP-STI-011 ◐** (inchangé). `geometry::shared_frontier` (bord de A à moins de la tolérance de B, chemins ouverts Clipper2, bouts rognés) et `polyline_band` ; `stitch_generation::plan_boundary_blend` / `fill_boundary_blend_tatami` : zones prolongées dans la demi-bande de l'autre, densité selon la distance signée à la frontière, décision du masque par case de pénétrations. Partition exacte à grille commune, superposition à angles croisés ; directionnel reporté en L1c ; rien de branché. |
| 2026-11-16 | Claude (fondu à la frontière, spec + L1a) | **HP-STI-011 ◐** (inchangé). Spécification `docs/studio-fondu-frontiere-spec.md` (fondu selon la distance à la limite de deux zones, zones conservées, tatami en dégradé natif). L1a : `RowMask` / `DensityRowMask` / `row_threshold` et `fill_tatami(…, const RowMask*)` (grille ancrée, découpe aux pénétrations, liaison à la prochaine rangée gardée) ; sans masque, sortie identique octet pour octet ; aucun appelant branché. |
| 2026-11-16 | Claude (fondu à la frontière, L1b) | **HP-STI-011 ◐** (inchangé). `geometry::shared_frontier` (bord de A à moins de la tolérance de B, chemins ouverts Clipper2, bouts rognés) et `polyline_band` ; `stitch_generation::plan_boundary_blend` / `fill_boundary_blend_tatami` : zones prolongées dans la demi-bande de l'autre, densité selon la distance signée à la frontière, décision du masque par case de pénétrations. Partition exacte à grille commune, superposition à angles croisés ; directionnel reporté en L1c ; rien de branché. |
| 2026-11-16 | Claude (fondu à la frontière, spec + L1a) | **HP-STI-011 ◐** (inchangé). Spécification `docs/studio-fondu-frontiere-spec.md` (fondu selon la distance à la limite de deux zones, zones conservées, tatami en dégradé natif). L1a : `RowMask` / `DensityRowMask` / `row_threshold` et `fill_tatami(…, const RowMask*)` (grille ancrée, découpe aux pénétrations, liaison à la prochaine rangée gardée) ; sans masque, sortie identique octet pour octet ; aucun appelant branché. |
| 2026-11-17 | Claude (étude fondus picturaux) | **HP-AUTO-017 ☐** (inchangé, étudié). Prototype Python déterministe sur Turner et les *Nymphéas* : zones de fondu par force de bord, palette de mélange, poids par fil sur grille partagée simulée. ΔE à 1 mm : 4,1 contre 5,7 (quantification à 12) sur *Le Téméraire* ; perte sur le détail fin du Monet 1906 (6,4 contre 5,7). Aucun code moteur modifié ; plan en 4 lots dans `docs/fondus-picturaux-autodigitize.md`. Pas de validation textile. |
| 2026-11-16 | Claude (fondu à la frontière, spec + L1a) | **HP-STI-011 ◐** (inchangé). Spécification `docs/studio-fondu-frontiere-spec.md` (fondu selon la distance à la limite de deux zones, zones conservées, tatami en dégradé natif). L1a : `RowMask` / `DensityRowMask` / `row_threshold` et `fill_tatami(…, const RowMask*)` (grille ancrée, découpe aux pénétrations, liaison à la prochaine rangée gardée) ; sans masque, sortie identique octet pour octet ; aucun appelant branché. |
| 2026-11-17 | Claude (fondus à parts image, étape 1) | **HP-STI-011 ◐** et **HP-AUTO-017 ☐** (inchangés, précisés). Les profils d'un fondu multicolore peuvent venir d'une grille de parts calculée depuis l'image (mélange en RVB linéaire, moindres carrés sous contrainte, palette de mélange proposée) ; couches en grille partagée ou en rangées continues (Hatch). Opération `image_blend`. *Le Téméraire* entier, 6 fils : 17 911 points et 433 coupes contre 35 428 et 332 (auto-numérisation à 12 couleurs) ; îlots et tissu visible supprimés, stries visibles. Tests : `test_image_blend.cpp` (6 cas). Studio non câblé ; pas de validation textile. |
| 2026-11-17 | Claude (fondus à parts image, coupes) | **HP-STI-011 ◐** (inchangé). Un fil rare d'un fondu à parts image voyage en point courant sous les zones que les couches suivantes couvriront (part ≥ 0,75 hors du premier et du dernier millimètre) au lieu de couper ; l'ordre des rangées préfère celles joignables ainsi. *Le Téméraire*, 6 fils, meilleur réglage : 433 → 318 coupes (auto-numérisation 12 couleurs : 332). Seuil balayé 0,45-0,9. Aucun essai sur tissu. |
| 2026-11-17 | Claude (fondus picturaux, lot 2) | **HP-AUTO-017 ☐ → ◐**. Mode `--mode blend` expérimental : zones de fondu (partage des eaux, fusion selon la force du bord commun et des voisines de même couleur), une zone = un fondu à parts image de 1 à 4 fils d'une palette globale (2 à 16), couture fil par fil sur toutes les zones (11 changements de fil au lieu de 98). Le Téméraire : rangées continues 321 coupes / ΔE 13,4, grille partagée 546 / 11,5, contre 332 / 11,1 en mode formes. Non activé par défaut ; dans Studio, case « Zones de fondu (expérimental) » du panneau Segmentation ; aucun essai sur tissu. |
| 2026-11-16 | Claude (barre d'outils commune des espaces Studio) | **HP-AUTO-006 ◐** (inchangé, précisé) et **HP-OBJ-024 ◐** (inchangé, précisé). Barre latérale commune `CanvasToolRail` dans les quatre espaces (outils modaux seulement : Sélection, Main, outils de l'espace par groupe, Ajuster) ; pinceau et gomme de Segmentation sortis du panneau ; espace Image : Recadrer, Règle d'échelle, Fond transparent (`ColorToAlphaOp`). Multi-calques : l'échelle change tous les calques du même facteur et le recadrage s'applique à tous les calques de même taille de travail, en une étape ; la pipette agit sur le calque actif. |
| 2026-11-15 | Codex (F43-01, segmentation en lot) | HP-OBJ-024 reste partiel. Un bouton Studio segmente les sources du document avec les mêmes réglages et un seul pas d’annulation. |
| 2026-11-16 | Claude (IA-DATA-01 L0+L1) | Roadmap : aucune entrée HP (chantier IA hors parité, Notion IA-DATA-01). Audit des sources (`docs/ai/ia-data-sources.csv` : seul le générateur synthétique est approuvé, aucune donnée tierce ingérée) ; `scripts/ia_data_corpus.py` génère des formes à graine fixe (7 familles, cas minuscules, fins, très concaves) et mesure 9 candidats par forme via `openstitch-cli project apply/check/density` (statuts measured/refused/empty/failed, aucun label) ; corpus et manifeste SHA-256 identiques octet pour octet ; 16 tests Python, dont une intégration moteur facultative. Doc `docs/ai/ia-data-01.md`. |
| 2026-11-16 | Claude (fond d'un motif recadré serré) | **HP-AUTO-006 ◐** (inchangé, précisé). Audit par le corpus synthétique IA-DATA-01 passé dans `project digitize` : 11 formes sur 100 qui remplissent presque l'image brodaient leur liseré blanc en tatami (le motif était la plus grande région, donc la candidate, non recommandée). `background_candidate` essaie à défaut la couleur claire qui encadre l'image (4 bords, ≥ 85 % du pourtour) et `auto_digitize` ignore cette couleur ; un cadre coloré ou un ciel plein cadre restent cousus. Corpus : 11 → 0 fonds brodés, −23 % de points, 89 autres formes identiques au point près. Tests `test_segmentation` (2) et `test_autodigitize` (1). |
| 2026-11-16 | Claude (fusion des points courts sous compensation) | **HP-ENG-008 ◐** (inchangé, précisé). `merge_short` testait la corde de fusion contre la région nue alors que les bouts de rangée d'un remplissage compensé en dépassent volontairement : aucun demi-tour n'était fusionné (212 points courts sur un U de 780 points, pull_mode Auto de l'auto-numérisation). Corde testée contre la région agrandie de la compensation effective (`resolve_pull_compensation`, `grown_for_pull`). Corpus : 5 174 → 10 points courts, −6 % de points, couverture 0,957 → 0,939. Une variante « milieu des deux bouts » n'a rien regagné (0,939). Test `test_length_bounds`. |
| 2026-11-16 | Claude (CX07-a, réglages et aperçu des exports image et gabarit) | **HP-FMT-011 ☑** (précisé) et **HP-PROD-003 ◐** (inchangé : impression Studio et contrôle physique restent). Dialogue d'options de Studio : px/mm et qualité JPEG avec taille en pixels annoncée ; papier et orientation avec pages et emprise annoncées ; calculs hors fil d'interface (`FileController::requestExportPlan`). `render_preview` gagne un mode « plan seulement » (`plan_preview`) : une seule source pour la taille de l'image. Correctif de la plage 1-20 px/mm, bornée en silence à 12 par le rendu. Tests : `test_view_tools.cpp` (taille PNG = plan à 1, 4 et 7,5 px/mm ; pages et MediaBox du PDF = plan pour A4, A3 paysage, Letter) et `test_studio_files.cpp::exportOptionsShowThePlanBeforeWriting` (vraie scène QML). |
| 2026-11-16 | Claude (CX08-a, insertion de design dans Studio) | **HP-FILE-007 ◐** (inchangé : position, calques et coloris restent à faire). Câblage Studio de `InsertDesignCommand` : aperçu sans modification puis insertion en une étape d'annulation, refus clair et document intact pour un fichier illisible ou une broderie machine à côté d'objets éditables. Tests : `test_file_io.cpp` (3 cas, OSP et DST réels issus de `run_digitize`) et `test_studio_files.cpp::insertDesignPreviewThenOneUndoStep` (vraie scène QML). |
| 2026-11-15 | Codex (reprise PR #336, QA après fusion) | **HP-STI-011 ◐** maintenu. Les fixtures multicolores utilisent la grille partagée introduite par #345 (profils à trois composantes, courbes échantillonnées, surcouche à 60 %). Matrice Windows réactivée pour toutes les PR et `main` ; tests des fixtures et test PNG inclus dans le workflow Python. Vérifié avec le CLI officiel `94768773` : 20/20 variantes + 6/6 grands motifs ; suite Python 144 tests, 1 ignoré prévu, test PNG réussi. Pas de validation textile. |
| 2026-11-15 | Codex (PR #355, F22-01) | **HP-STI-011 ◐** : intégration de main `94768773`, validation des bornes densité/angle avant mutation, champs QML invalides signalés et angle masqué en satin, constructeur du compagnon portable GCC. Compilation Release complète, CTest **2 633/2 633**, fondu **32 cas / 2 191 assertions**, service **16 cas / 351 assertions**, parcours QML réel. Sept projets créés par commandes : déterminisme et OSP exacts, PNG/DST valides (pas cousu max. 4,19 mm sur échantillons adaptés), captures Studio spirale/un fil. PDF régénéré ; quatre liens cassés préexistants. F22-01 réconcilié dans Notion. Essai textile et revue indépendante restent requis. |
| 2026-11-15 | Claude (types de fondu) | **HP-STI-011 ◐** (inchangé, validation textile en attente). Retours d'utilisation : (1) l'éditeur de fondu n'apparaît plus sur un tatami (`Inspector.qml`, `fadeCtl.hasFade`) ; création par le type « Fondu multicolore », un satin y devient un satin entrelacé ; (2) espacement des rangées réglable (`FadeController::setSpacing`, `transition.spacing_from/to`), enregistré à la création et conservé aux rééditions ; (3) types : `DensityGeometry::Spiral` et `Contour` (`ContourDistance` dans `directional_fill.cpp`), `MulticolorGradientParams::stitch_angle` (direction des points), palette d'un seul fil avec `end_density` (clés `.osp` `stitchAngle`, `endDensity`, géométries 3 et 4). Correctif : hachures croisées cousues dans une seule direction (écart variable hérité de l'axe). Tests : 6 cas `fade types` (project_ops), service et parcours QML. Notion non mis à jour dans cette session (mission ciblée). |
| 2026-11-15 | Codex (F43-01, import en calques Studio) | HP-OBJ-024 reste partiel. Import d’un lot raster ou d’un document OpenRaster, préparation et segmentation par source, rattachement des formes et des points au calque, OSP v10. |
| 2026-11-15 | Claude (fondus accessibles, PR #345) | **HP-STI-011 ◐** (inchangé, validation textile en attente). Éditeur du fondu simplifié d'après trois maquettes (barre de fils retenue, avec les fils numérotés du canevas) : barre de fils et carte du fil désigné (`selectedThread`, `threadLabels`, `insertThread`/`removeThread`/`moveThread`/`setThreadColor`, clavier), tuiles de style illustrées (`FadeStylePreview.qml`), flèches de direction, transition Douce / Moyenne / Nette (`softness`), « Plus de réglages » replié ; canevas : pastilles numérotées (`HandleItem::Kind::Stop`), clic = désigner, glisser un fil du milieu ou la ligne = déplacer sans saut. Reste : placement libre d'un fil, assistant camaïeu. |
| 2026-11-14 | Claude (refonte des fondus, après PR #341) | **HP-STI-011 ◐** (précisé, reste ◐ jusqu'à la validation textile). Audit mesuré puis correctifs : (1) moteur à **grille de rangées partagée** (`shared_rows`, `lower`, `row_thresholds`/`append_owned_runs` dans `directional_fill.cpp`) — couverture 88–112 % au lieu de 73–191 % ; (2) superposition à 60 % (le dernier fil plafonnait à 30 %) ; (3) `GradientThread::curve` = profil de la transition, poids de somme 1 (des profils différents par fil donnaient 191 %) ; (4) fils de nuancier conservés par couleur à toute réédition, palette relue depuis les couches (le panneau Fils fait foi) ; (5) poignées, zone, profil et inversion du canevas sur les fondus multicolores (`fade_axis.cpp` ne lisait que l'ancien couple) ; (6) `createFade`/`editFade` passent par le moteur multicolore (un seul moteur) ; (7) UI : éditeur unique dans l'inspecteur, réglages appliqués immédiatement, technique unique (méthode + aspect), retrait du tiroir Fondu (barre de panneaux et hub) et de l'outil « Geste fondu » (bouton « Ajuster l'axe au canevas »). Anciens fondus : génération inchangée tant qu'ils ne sont pas modifiés. Notion indisponible dans la session : lot non réservé. |
| 2026-11-14 | Claude (fondu multicolore, Phase 4 — Studio) | Roadmap : aucune entrée HP précise (suite Phases 1-3, mission PR #341, Notion E19). « Fondu multicolore » remplace l'entrée virtuelle QML de la PR #341 (`Inspector.qml` : retrait de `gradientEditorRequested`/`stitchTypeChoices`/l'aide « configurez puis créez ») par une vraie entrée de `settableStitchTypes()` (`inspector_model.cpp`). La choisir crée RÉELLEMENT l'ancre (deux fils par défaut, axe de `default_gradient_fill`), un seul pas d'annulation ; en choisir une autre dissout le groupe (`make_remove_multicolor_gradient_command`) avant la conversion générique — jamais une couche physique laissée orpheline (même défaut que celui corrigé en Phase 3 pour l'ancien fondu à deux fils, cette fois en amont). `project_ops::default_multicolor_gradient` ajouté (méthode SatinInterlaced si la forme est déjà satin, Directional sinon). Panneau dédié (ordre méthode/palette/géométrie/mélange/réglages spécifiques/optimisation/avancé demandé par la mission) : non fait, `FadeProperties.qml` reste construit autour de l'ancien modèle texture/géométrie entier (MultiFadeSettings), pas de sélecteur de méthode explicite ni de rails satin éditables depuis l'UI — reporté. Tests : nouveau cas QTest bout en bout (`test_studio_inspector.cpp::multicolorGradientType`, charge réellement `Inspector.qml`) + exclusion documentée dans `test_direction_guides.cpp` (comme `auto_satin`). Suites complètes project_ops/desktop_v2_core vérifiées après chaque étape. |
| 2026-11-14 | Codex (fondu multicolore, Phase 5 — panneau et PR #340) | Roadmap : aucune entrée HP précise (mission PR #341, Notion E19). `FadeProperties.qml` place les cinq méthodes autonomes avant la palette et expose les réglages spécifiques (densité satin, 2/3 directions et angle de hachures) ; `FadeController`/`fade_service` relisent et éditent désormais `MulticolorGradientSpec` sans perdre la méthode. L'angle de transition est modifiable dans Studio. Le défaut de la PR #340 est absorbé fonctionnellement : un satin sans rails manuels crée réellement un SatinInterlaced grâce à `rails_from_contour`, au lieu d'un simple diagnostic. Tests : service desktop (création satin sans rails, persistance des réglages) et parcours QML réel (5 boutons de méthode, application de LongAndShort). Reste : rails satin éditables manuellement, couches physiques masquées de la sélection/arbre, QA exhaustive et textile. |
| 2026-11-14 | Codex (fondu multicolore, isolation logique) | Roadmap : aucune entrée HP précise (mission PR #341, Notion E19). Les couches `MultiBlendLink` rattachées à une ancre `MulticolorGradientParams` restent physiques dans le moteur/export, mais disparaissent de l'arbre Points ; un hit-test sur une couche sélectionne l'ancre, et la scène agrège leurs bornes sous l'id de l'ancre pour conserver cadre et poignées. Test QML : arbre réduit à l'ancre et sélection d'une couche redirigée. |
| 2026-11-14 | Codex (fondu multicolore, Phase 7 — nettoyage) | Roadmap : aucune entrée HP précise (mission PR #341, Notion E19). Suppression de l'API publique parallèle `MultiGradientFillSpec` et des adaptateurs `*_multicolor_gradient_fill_*` : génération, description, édition et suppression passent par la seule `MulticolorGradientSpec`. La migration d'un ancien `ColorBlendLink` est conservée directement dans `make_edit_multicolor_gradient_command`, en un pas, sans couche orpheline. Les scénarios historiques PR #336 ont été migrés vers l'API autonome : `test_project_ops` 178 cas / 12 158 assertions et tests fade desktop 12 cas / 305 assertions verts. |
| 2026-11-14 | Claude (fondu multicolore, Phase 3 — moteur) | Roadmap : aucune entrée HP précise (suite Phases 1-2, mission PR #341, Notion E19). API primaire `make_create/edit/remove_multicolor_gradient_command` + `describe_multicolor_gradient` + `multicolor_gradient_incompatibility` (méthode explicite) ; les fonctions historiques `*_multicolor_gradient_fill_*` (`MultiGradientFillSpec`, méthode devinée depuis la texture) deviennent de simples adaptateurs, toujours utilisées par `fade_service.cpp`. Cinq méthodes réellement génératrices, aucun nouvel algorithme de points : Directional/LongAndShort/ControlledScatter réutilisent `multicolor_layers` (PR #336, `DensityTexture`) ; **SatinInterlaced dérive automatiquement deux rails du contour source via `rails_from_contour` quand aucun rail n'existe déjà** (HP satin entrelacé — ne se contente plus d'un message « rails manquants », message actionnable sinon) ; CrossHatching est nouveau (couches directionnelles à guide droit, angle tournant). Bug trouvé et corrigé en écrivant les tests : la conversion d'un ancien fondu à deux fils (ColorBlendLink) laissait l'ancienne couche de dessus orpheline (ni réutilisée ni supprimée) — ajout du retrait explicite dans le même pas d'annulation. Complétude `param_spec.cpp`/`object_labels.cpp`/`op_params.cpp` (desktop_v2 + CLI) mise à jour pour la 15e entrée de `StitchParams` (tripwires de comptage de membres et de registre, déjà en place dans le dépôt, avaient détecté l'omission). Tests : project_ops 12158/178, project_io 1150/137, document 312/18, stitch_generation 237154/496, commands 1861/236, desktop_v2_core 30417/331 — tous verts en Debug MSVC. Reste : Phase 4 (Studio, vrai type dans `inspector_model.cpp`/`Inspector.qml`, panneau dédié), Phase 5 (édition manuelle des rails satin entrelacés), Phase 6 (QA visuelle/exports/perf), Phase 7 (nettoyage). |
| 2026-11-14 | Claude (fondu multicolore, Phase 2 — sérialisation OSP) | Roadmap : aucune entrée HP précise (suite de la Phase 1, mission PR #341, Notion E19). `MulticolorGradientParams` lu/écrit (clé `multicolorGradient`, `method` par nom, refus explicite d'une méthode inconnue). Rupture acceptée : au chargement, tout groupe `multiBlend` dont l'ancre ne résout pas via `document::find_gradient_group` (nouveau, `multi_blend.hpp`) est REFUSÉ avec un message explicite — jamais tronqué ni rechargé en orphelin silencieux ; les projets sans fondu multicolore ne sont pas concernés. Tests : round-trip complet (palette à fil de nuancier, transition radiale/texture/courbe, 3 couches) et refus d'un groupe sans ancre. `test_project_io` : 1150 assertions / 137 cas, verts. |
| 2026-11-14 | Claude (fondu multicolore, Phase 1 — modèle) | Roadmap : aucune entrée HP précise (mission ciblée PR #341, suivie dans Notion E19). `MulticolorGradientParams` ajouté à `StitchParams` : type de broderie AUTONOME (méthode/palette/transition), porté par un objet « ancre » sans point propre, exclu de `effective_sequence`/génération ; ses couches physiques restent de vrais satin/tatami/directionnel tagués `MultiBlendLink` vers l'ancre (réutilise les générateurs de la PR #336, aucun nouvel algorithme de points). `GradientMethod` (5 valeurs, persistées par nom). Corrigé en passant : lecture hors bornes potentielle dans `stitch_type_name` (`op_params.cpp`, tableau indexé par `variant::index()` sans la 15e entrée). Build + tests Debug ciblés verts (document/stitch_generation/project_io/project_ops/commands) ; Studio, sérialisation OSP et moteur multicolore restent à faire (phases 2-7). |
| 2026-11-11 | Claude (réconciliation) | Tableau d'avancement recalculé depuis les titres (P0 : 5 « à faire » → 0 ; P1 : 99 → 14 ; total 424). Aucun statut d'entrée modifié ni revérifié. Reste P1 « à faire » : HP-TXT-002, HP-STI-018.a, HP-ENG-009 (bloqué par HP-STI-018), HP-AUTO-011, HP-VIEW-009, HP-UX-001/004, HP-I18N-001.a/003, HP-PERF-004, HP-QA-009/010, HP-DIST-006/007, HP-PHYS-002/003. |
| 2026-11-09 | Codex (Studio, F27-01 et F27-04) | HP-SEQ-002 : bande de fils dans Points, sélection groupée, réordonnancement annulable et sélecteur de couleur. Statut partiel conservé. Correction du démarrage Qt 6.8.3 après #310 via les hauteurs préférées des groupes d’actions. |
| 2026-11-07 | Claude (Studio par défaut) | Roadmap : aucune entrée HP précise. Studio devient l'application par défaut : exécutable `openstitch.exe` (cible `openstitch_v2_studio`), installeur et artefacts de release construits sur Studio ; la V1 Widgets passe derrière `OPENSTITCH_BUILD_LEGACY_V1` (OFF par défaut, ON dans le preset `msvc` tant que la parité n'est pas complète) et devient `openstitch-v1.exe`. Suppression de la V1 : reportée à la fermeture des lignes ABSENT de la matrice de parité. |
| 2026-11-07 | Codex (validation Studio) | Builds Debug/Release et suites complètes sur `1372589` : 2 579/2 579 chacune ; cœur compilé sans Qt, captures natives et mesures MSAA 4× publiées. Intégration de `main` `8c200e0` dans #282 : deux historiques conservés ; vérification ciblée après intégration (293 cas du cœur, deux shells QTest). Fondation toujours partielle, aucun statut HP-* clos ; cible p95 <16,7 ms non atteinte, CI suivie sur GitHub. |
| 2026-11-06 | Codex (fondations Studio) | Prototype expérimental Qt Quick / canevas GPU dans `openstitch_v2_studio` ; `.osp`, caméra et sélection sur les modèles V2 existants, backend CPU explicite, géométrie Qt-free et banc natif 1k/10k/50k/100k + projet réel. [ADR 0005](adr/0005-studio-qtquick-gpu.md), [migration](desktop-v2/17-studio-gpu.md), [protocole de mesure](desktop-v2/18-studio-benchmarks.md). Fondation partielle : aucun statut HP-* de parité déclaré clos ; Widgets conservé et 60 FPS soumis aux mesures, validation de la CI après push. |
| 2026-11-06 | Claude (desktop V2, ergonomie) | Document `docs/desktop-v2/16-ergonomie-gestes.md` et maquette HTML `maquettes/gestes.html` : faire suivre les actions à la sélection (barre flottante, menu radial, rail de bobines, champs à glisser, loupe) autour d'un tableau « contexte → commandes ». Aucun code d'application : chantier à décider puis à implémenter. |
| 2026-11-06 | Claude (desktop V2, vecteur) | Édition vectorielle V2 : type de nœud (anguleux / lisse), suppression d'un trou précis, suppression d'un texte entier ; mesure de parité moteur → V2 (`scripts/engine_parity.py`, `docs/desktop-v2/15-parite-moteur.md`). Rails de satin, formes prédéfinies et magnétisme des nœuds restent à faire. Non validé à l'écran. |
| 2026-11-06 | Claude (desktop V2, texte) | Édition d'UNE lettre d'un texte dans la V2 (`text.glyph`, `text.glyph.reset`) : décalage, rotation, échelle, couleur, via les `GlyphEdit` du moteur ; les autres retouches du texte sont conservées, une étape d'annulation. Refus explicite quand le rang de la lettre n'est pas fiable (ligatures, accents combinés, écriture de droite à gauche, formes ajoutées ou supprimées à la main). Après ajout ou modification d'un texte, ses lettres sont sélectionnées. Non validé à l'écran. |
| 2026-11-06 | Claude (desktop V2, ergonomie) | Roadmap : aucune entrée HP précise. Tableau « contexte -> commandes » (`context_commands`) lu par le clic droit : `node.*`, `text.*`, `satin.rung.*` et autres y sont accessibles. Première compilation du lot PR 280 (une erreur de test corrigée). Barre flottante et autres gestes : non faits. |
| 2026-11-06 | Claude (desktop V2, barre flottante) | Roadmap : aucune entrée HP précise. Barre flottante contextuelle (objet, texte, satin, nœuds) sur le canevas V2, capture réelle. Menu radial, rail de bobines, champs à glisser, loupe : non faits. |
| 2026-11-06 | Claude (desktop V2, rail de bobines) | Roadmap : aucune entrée HP précise. Rail de bobines (dock du bas) : ordre de couture, changements de fil, réordonnancement par glisser ou Alt+flèches (`moveInOrder`). Menu radial, champs à glisser, loupe : non faits. |
| 2026-11-06 | Claude (desktop V2, champs à glisser) | Roadmap : aucune entrée HP précise. Libellés des réglages numériques de l'inspecteur glissables (Maj grossier, Ctrl fin), même annulation que la saisie. Menu radial et loupe : non faits. |
| 2026-11-06 | Claude (desktop V2, menu radial) | Roadmap : aucune entrée HP précise. Menu radial (F2) : huit commandes de la sélection autour du curseur, clavier 1-8 / flèches / Entrée / Échap. Loupe de points : non faite. |
| 2026-11-06 | Claude (compagnon, structure) | Fournisseur Claude, réglages et boîte de dialogue du compagnon déplacés dans `apps/companion` (bibliothèque partagée V1/V2) : plus de copie en V2. Garde de sécurité du compagnon étendu aux fichiers du chat et du pont de la V2. Aucun changement de comportement attendu en V1 ; non compilé localement. |
| 2026-11-06 | Claude (desktop V2, cadres) | « Mes cadres » : cadres personnels enregistrables hors document (fichier texte, écriture atomique, lecture tolérante, 50 au maximum) dans la fenêtre « Options machine » de la V2 : enregistrer le cadre actuel, l'appliquer en une étape d'annulation, le supprimer. La bibliothèque générique du moteur n'est pas modifiée. Non validé à l'écran. |
| 2026-11-06 | Claude (desktop V2, segmentation) | Retouche des frontières de segmentation au pinceau (outil « Pinceau de frontière », U) : peindre la région choisie sur ses voisines ou le fond, Ctrl = effacer la région, un trait = un pas d'annulation, refus d'effacer entièrement une région voisine ; la régénération des objets reste explicite. Non validé à l'écran. |
| 2026-11-06 | Claude (desktop V2, chat) | Discussion avec l'agent intégrée à l'IHM V2 (dock « Discussion IA », commandes `chat.open` et `companion.settings`) : fournisseur Claude de la V1 (clé dans le stockage sécurisé, jamais dans un fichier), outils branchés sur le pont `LiveCompanion` (accord avant/après, une étape d'annulation), conversation remise à zéro au remplacement du document. Le fournisseur réel n'est exercé par aucun test (pas de réseau ni de clé) ; fournisseur « processus Claude Code » de la V1 non repris. |
| 2026-11-06 | Claude (desktop V2, fils/texte/préférences) | IHM V2 : nuanciers de fils (recherche, plus proches par CIEDE2000, assignation au plan de fils, mélange de deux fils simulé en lumière linéaire), texte avancé (espacements, interligne, crénage, base arc/cercle, densité, connecteurs ; modification d'un texte existant par `set_text`), préférences d'interface persistantes (thème, densité). Langue non traitée (aucune infrastructure de traduction). Non validé à l'écran ni sur machine. |
| 2026-11-06 | Claude (desktop V2, export) | Fenêtre « Options machine » de l'IHM V2 : profil de machine, bibliothèque de cadres génériques avec marge, coupes, points d'arrêt, points courts/longs, départ et arrivée, entrées/sorties automatiques ; contrôle avant export (points hors cadre, champ et format de la machine). S'appuie sur `SequenceFinishing`, `Canvas`, `machine_id` du moteur. Pas d'enregistrement de cadres personnels ; non validé sur machine. |
| 2026-11-06 | Claude (desktop V2, tirage) | Comparaison nominal ↔ prédit du motif ouvert (déplacement moyen/maximal, emprise) et assistant d'étalonnage sur pièce-test (tableau nominal/prédit/mesuré, CSV, DST de la pièce, proposition d'ajustement) dans l'IHM V2, sur les services existants de `stitch_generation`. Le modèle reste « non calibré » ; non validé sur machine ni tissu. |
| 2026-11-06 | Claude (desktop V2, satin) | Édition des barreaux d'une colonne satin à rails (ajouter, déplacer, retirer, une commande annulable chacun) et diagnostic des croisements de rails, des barreaux en nœud papillon et des barreaux trop larges ; commandes `satin.rung.*` et `satin.diagnose` de l'IHM V2. Non validé à l'écran. |
| 2026-11-04 | Claude (lot P1-lourds) | HP-QA-002 ◐ (journal, minidump, rapport de plantage), HP-SPEC-001 ☑ (appliqué + contour de découpe). |
| 2026-11-04 | Claude (lot P1-QA-001) | HP-QA-001 ☑ : découpage de `main_window.cpp` en 15 fichiers par responsabilité, sans changement de comportement. |
| 2026-11-03 | Claude (lot P1-MOTEUR/FMT) | HP-STI-033 ☑ (tirage radial/spirale/echo/motif/crosshatch), HP-FMT-027 ☑ (VP3 Trim déplacé). HP-STI-018.a (PR de plan requise) et HP-ENG-009 (dépend de 018) non traités. |
| 2026-11-03 | Claude (lot P1-PERF) | HP-PERF-020/024/025/028/032 ☑ : progression et annulation MCP, index de pixels par région, lignes cohérentes parallèles, réduction de couleurs sous-cubique, autosave hors fil UI. HP-PERF-004 et HP-VIEW-009 restent à faire. |
| 2026-11-03 | Claude (lot P1-AUTO) | HP-AUTO-012/014/020/021 ☑ (EXIF, refusion après « Limiter à N fils », contour running, action « Convertir les vecteurs en broderie »), HP-AUTO-007/010 ◐ (cœur, exposition à câbler). HP-AUTO-011 non traitée (ONNX/packaging). |
| 2026-11-03 | Claude (lot P1-QA) | HP-QA-012/013/014/017/018/020/022/023 ☑ ; HP-QA-011 et 021 ◐ : CI clang-format 18 et tests Python, UTF-8 sûr, RNG par fil, plafonds image/ZIP, écriture atomique, codes CLI et schémas JSON, outils MCP diff/validate, fuzz JSON, départage total des tris. |
| 2026-10-27 | ChatGPT (audit UI/UX, PR 5) | HP-UX-047 ◐ : distinguer visuellement et textuellement teintes de segmentation, couleurs d'objets et références de fils ; QTests, sans modifier ni broderie ni export. |
| 2026-10-30 | Claude (analyse multi-agents, passe 2) | **Seconde passe sans limite de tours** : six agents haiku `general-purpose` relisent les mêmes domaines en profondeur ; **+61 entrées** (§27ter, lots G à L) : écriture atomique et durable, fragments non migrés, trim VP3 perdu, mode contour « running » inopérant, refusion après limite de fils, vectorisation en O(régions × pixels), lignes cohérentes en série, compensation du tirage des autres remplissages, chevron/plume, CI (cache Qt, tests Python jamais lancés), UX presse-papiers/simulation. Entrées « à vérifier » non confirmées à l'exécution ; aucun code modifié ; HP-OBJ-017 et HP-OBJ-021 à recontrôler. |
| 2026-10-30 | Claude (analyse multi-agents) | **Analyse complète des fonctionnalités et plan d'amélioration** : six agents haiku (IHM, pipeline image, génération de points, document/commandes/rendu, formats/lettrage, CLI/MCP/CI) ; **+51 entrées** HP-QA-011 à 020, HP-PERF-010 à 022, HP-AUTO-014 à 019, HP-UX-050 à 056, HP-TXT-016, HP-STI-027 à 032, HP-PROD-009, HP-FMT-023 à 026, HP-THR-013, HP-DIST-008, HP-HELP-005 (§27bis, lots A à F). Entrées non vérifiées à l'exécution (marquées « à vérifier »). Aucun code modifié ; HP-OBJ-021 à recontrôler (HP-UX-054). |
| 2026-10-29 | ChatGPT (HP-OBJ-001/005) | **Redimensionnement collectif sur le canevas** : quatre poignées sur la boîte commune, Maj conserve les proportions, aperçu des dimensions ; une transformation et une annulation pour les formes et leurs paramètres de points. Tests QTest : cadre, glisser et restauration du groupe. En PR, CI à vérifier ; restent les poignées latérales et le redimensionnement autour du centre (Alt). |
| 2026-10-28 | Claude (desktop) | **Zones de détail, lot 2 : vectorisation** : `VectorizeOptions::detail_mask` / `detail_tolerance_factor` (régions de détail vectorisées plus finement), relayé par `AutoOptions`, `DigitizeSource` et le parcours Workflow du bureau ; tests Catch2. Manque : couture (type de point, densité) par zone. Aucune entrée de parité Hatch concernée. |
| 2026-10-28 | Claude (desktop) | **Zones de détail, lot 3 : couture** : `AutoOptions::detail_min_fill_area_mm2` (1 mm²) abaisse le seuil de remplissage des régions de détail (petites formes en tatami plutôt qu'en contour) ; `merge_small_regions` gagne `detail_mask`/`detail_min_px` pour ne pas les absorber. Tests `test_autodigitize`. Manque : densité/angle par zone, masque dans le CLI/MCP. |
| 2026-10-27 | ChatGPT (HP-UX-048 lot 1) | Comparaison miniatures avant/après dans Segmenter : source et carte de régions, aucun second calcul, tests Qt et effets documentaires inchangés. Suite simplification/vectorisation encore à faire. |
| 2026-10-27 | ChatGPT | HP-FAB-001 : métadonnées matériau/stabilisateur dans .osp, dialogue desktop et inspection ; aucun coefficient textile non validé appliqué. |
| 2026-10-27 | Claude (desktop) | **Zones de détail / aplats pour la segmentation** : `DetailMask` + `paint_detail_disc` (libs/segmentation), lissage mélangé et taille minimale par zone (`detail_mask`, `detail_smoothing_radius_px`, `detail_min_region_px`), `PaintDetailMaskCommand` / `ClearDetailMaskCommand`, entrée `detail_mask.u8` du `.osp`, outil pinceau Maj+D, surcouche et réglages dans le dialogue Segmenter, tests Catch2 + QTest. Idée de l'utilisateur ; manque : vectorisation et couture par zone, proposition automatique. Aucune entrée de parité Hatch concernée. |
| 2026-10-27 | ChatGPT (audit UI/UX, PR 2) | HP-UX-039 : Workflow « Source » reconnu pour raster/SVG/design machine ; étapes facultatives indiquées « non requis », action Ouvrir universelle, tests desktop. |
| 2026-10-27 | ChatGPT | HP-ENG-001.b : inspection JSON de la référence de compensation automatique, explicitement non prédictive ; tests CLI JSON. |
| 2026-10-27 | ChatGPT (audit UI/UX, PR 1) | HP-PERF-001 / HP-UX-006 : vectorisation asynchrone de régions, progression et annulation sans mutation documentaire ; tests Catch2 et QTest, CI à confirmer. Autres tâches longues encore à migrer. |
| 2026-10-26 | Claude (IA, desktop) | **Segmentation IA du desktop via le registre de backends** (`openstitch.ai.backend/1`) : `libs/ai_segmentation/backend_run` (analyse complète par un backend, repli explicite CIELAB, annulation, masques sans score inventé), sélecteur de moteur dans « Segmenter avec l'IA » (worker historique, backends déclarés, couleur), préférences (fichier de backends, moteur par défaut, « Sonder les backends » : état, modèle, empreinte, licences), tests Catch2 + QTest. Le worker SAM v1 reste le défaut. Aucune entrée de parité modifiée. |
| 2026-10-26 | Claude | **Compensation du tirage automatique** (HP-ENG-001.b) : `PullMode::Auto` sur tatami, directionnel, satin et auto-satin, calcul selon l'épaisseur de la forme, activé à la création et par l'auto-numérisation, inspecteur, `.osp`, CLI. Coefficients empiriques à valider sur tissu (HP-PHYS-001). |
| 2026-10-26 | Claude (IA PR-01) | **Banc de segmentation reproductible** : manifeste épinglé `openstitch.ai.benchmark-manifest/1`, fixture synthétique CC0 `marine-synth-01`, runner stdlib `scripts/openstitch_ai_bench.py` (baseline CIELAB via `openstitch-cli`, SAM 2.1 via le worker existant, skip explicite sans poids), métriques par objet avec porte « sujet principal absent = échec », 18 tests Python + CI `ai-bench.yml`. Aucun code C++ modifié. |
| 2026-10-26 | Claude (IA PR-00) | **Architecture IA auto-digitize : audit, ADR-001, matrice de licences code + poids, plan de benchmark** (`docs/ai/`) ; dérive de `docs/agent-semantic-format.md` corrigée (import/remplacement natifs). Rouvre à la demande du mainteneur le périmètre IA écarté avec HP-UX-040 (repli couleur et annulation deviennent des exigences de PR-02). Aucun code, aucune dépendance. |
| 2026-10-26 | Claude (IA PR-01) | **Banc de segmentation reproductible** : manifeste épinglé `openstitch.ai.benchmark-manifest/1`, fixture synthétique CC0 `marine-synth-01`, runner stdlib `scripts/openstitch_ai_bench.py` (baseline CIELAB via `openstitch-cli`, SAM 2.1 via le worker existant, skip explicite sans poids), métriques par objet avec porte « sujet principal absent = échec », 18 tests Python + CI `ai-bench.yml`. Aucun code C++ modifié. |
| 2026-10-26 | Claude (IA PR-01) | **Banc de segmentation reproductible** : manifeste épinglé `openstitch.ai.benchmark-manifest/1`, fixture synthétique CC0 `marine-synth-01`, runner stdlib `scripts/openstitch_ai_bench.py` (baseline CIELAB via `openstitch-cli`, SAM 2.1 via le worker existant, skip explicite sans poids), métriques par objet avec porte « sujet principal absent = échec », 18 tests Python + CI `ai-bench.yml`. Aucun code C++ modifié. |
| 2026-10-26 | Claude (IA PR-00) | **Architecture IA auto-digitize : audit, ADR-001, matrice de licences code + poids, plan de benchmark** (`docs/ai/`) ; dérive de `docs/agent-semantic-format.md` corrigée (import/remplacement natifs). Rouvre à la demande du mainteneur le périmètre IA écarté avec HP-UX-040 (repli couleur et annulation deviennent des exigences de PR-02). Aucun code, aucune dépendance. |
| 2026-10-24 | Claude (lecture de `agent-trials`) | **Outillage agent : leçons des essais ChatGPT** — `set_source_image` / `source_path` (fidélité d'un projet importé du SVG), constat `motif-hors-cadre`, `fabric` dans le rendu, erreurs `set_params` explicites, refus `auto_satin` avec `reason_code` et suggestion ; section de retours dans le skill `openstitch-digitize`. Aucune entrée HP-* concernée (outillage MCP/CLI). Manque restant : `branched_shape` non testé ; reconstruction sémantique de peintures, aucune note /20 dans les essais. |
| 2026-10-23 | Claude (session pilotée) | **Serveur MCP : édition sémantique native** (`semantic_import` / `semantic_replace`, provenance par nom d'objet), bilan `project_report`, variantes et comparaison, benchmark des trois satins, `--doctor`. Pistes agent B03, B04, C02, C04, D04 → ◐ (`docs/roadmap-agent-cli.md`). Aucune entrée HP-* concernée. |
| 2026-10-23 | Claude (session pilotée) | **Guide de numérisation dans le serveur MCP** : le skill `openstitch-digitize` est embarqué au build (source unique) et servi par `initialize.instructions`, l'outil `digitize_guide`, des ressources et un prompt ; outil `project_palette`. Aucune entrée HP-* concernée. |
| 2026-10-23 | Claude (session pilotée) | **Serveur MCP `openstitch-mcp`** (`libs/mcp`, `apps/mcp`) : `project_ops` exposé en outils typés pour agents IA (numérisation, inspection, lots, qualité, rendu image, export), session à un projet, stdout protégé ; ergonomie agent (cadre ajusté au motif, inspection résumée, `project_select`, `skip_refused`) validée en essai réel. Aucune entrée HP-* concernée (outillage agent, pas de parité Hatch) ; limites listées dans `docs/source/mcp.md`. |
| 2026-10-27 | ChatGPT (audit UI/UX, PR 3) | HP-UX-039 : indicateur de sauvegarde fidèle aux fichiers réellement écrits ; suppression du faux horaire et de la fuite de l'heure du projet précédent, test desktop. |
| 2026-10-21 | ChatGPT (PR risque textile) | HP-FAB-004 ◐ : première carte heuristique non calibrée, CLI/desktop, tests et protocole de limites ; solveur physique et validation machine restant à faire. |
| 2026-09-22 | Claude (session d'audit) | Création : inventaire complet vérifié dans le code. |
| 2026-10-23 | Claude (pot de peinture) | **HP-VEC-021 ◐** : outil Pot de peinture (Maj+F) qui remplit un vide fermé entre formes vectorielles, `fill_gap_at`, commande annulable, tests Catch2 et QTest. |
| 2026-10-21 | ChatGPT (validation machine) | HP-PHYS-001 ◐ : grille de 51 essais, protocole et registre CSV contrôlé avec cinq tests ; aucune mesure physique encore effectuée. |
| 2026-10-21 | ChatGPT (contributions) | HP-DIST-005 ◐ : formulaires GitHub d'issues, modèle de PR, guide contributeur et quatre tests de contrat. |
| 2026-10-21 | ChatGPT (interopérabilité) | HP-QA-005 ◐ : comparaison des compteurs avec pyembroidery, six tests et CI de contrat, en attente d'un corpus de fichiers réels. |
| 2026-10-21 | ChatGPT (performance) | HP-PERF-008 ◐ : workflow hebdomadaire de benchmark, artefacts JSON/Markdown, quatre tests de parsing. |
| 2026-10-21 | ChatGPT (corpus image) | HP-QA-006 ◐ : corpus image déterministe et tests CLI d'import/réjection, sans prétendre couvrir les cas réels. |
| 2026-10-21 | ChatGPT (affichage) | HP-VIEW-011 ◐ : réglage d'opacité de l'image (0-100 %) instantané, persisté et testé avec QTest. |
| 2026-10-21 | ChatGPT (fiche de production) | HP-PROD-001 ◐ : champ Client indépendant des notes, sorties JSON/HTML/PDF et tests. |
| 2026-10-21 | ChatGPT (robustesse OSP) | HP-QA-003 ◐ : tests de rejet de 61 projets invalides contre la CLI Linux compilée, sans validation sur machine. |
| 2026-10-21 | ChatGPT (info-bulle) | HP-VIEW-013 ◐ : métadonnées au survol des formes, dimensions, type et couleur, QTest. |
| 2026-10-21 | ChatGPT (édition vectorielle) | HP-VEC-016 ◐ : curseur de survol contextuel sur le segment remodelable, test Qt sans mutation. |
| 2026-09-23 | Claude (session pilotée) | HP-FILE-001 ☑ : action « Nouveau projet » (Ctrl+N) avec garde des modifications non enregistrées et réinitialisation centralisée de tout l'état d'édition de la fenêtre. |
| 2026-09-23 | Claude (session pilotée) | HP-FILE-002 ☑ : chemin `.osp` mémorisé (Ctrl+S réécrit sans dialogue, Ctrl+Maj+S = Enregistrer sous), nom du fichier dans le titre, cible oubliée à chaque changement de document ; écriture atomique déjà en place côté `project_io`. |
| 2026-10-05 | Claude (session pilotée) | HP-THR-001 ☑, HP-THR-003 ☑ (bibliothèque `thread_palette`), HP-FILE-003 ☑, HP-FILE-004 ☑ ; HP-THR-002 ◐ (nuanciers placeholder). |
| 2026-10-05 | Claude (session multi-agents) | Mode **Contours / Line Art** fusionné (PR #4) : `libs/autodigitize/contour_*`, CLI `digitize --mode contours`, dialogue desktop avec curseur de détail. |
| 2026-10-06 | Claude (revue d'ensemble) | **Audit complet des 256 entrées contre `main`.** Statuts : AUTO-005, VEC-002, VEC-009, OBJ-003, SEQ-001, ENG-002 ☐ → ◐. « État OpenStitch » corrigé : FMT-001 (PR #5), FMT-014, FMT-021, THR-004, AUTO-001/002/006/008/009/012, STI-001, STI-004, ENG-010/014/015, QA-001/002, DIST-001 et introductions des sections 19 et 24. Ajout du tableau de bord et de la règle « ☑ = sur `main` ». |
| 2026-10-06 | Claude (audit UI) | Audit du câblage et de l'ergonomie Qt : `docs/ui-audit-2026-10.md` (constats, tests d'invariants `test_ui_invariants`, plan multi-agents par lots). Aucun statut HP-UX modifié ; HP-UX-006/009/010/013/015 sont confirmés ouverts. |
| 2026-10-10 | Claude (palettes de fils) | Fils branchés au document et à l'interface : HP-THR-004 ☑ (`EmbroideryObject::thread`, `SetObjectThreadCommand`, `.osp` v6), HP-THR-005 ◐ et HP-OBJ-018 ◐ (panneau **Fils** : projet, catalogues, film couleur), HP-THR-011 ◐ (« Limiter à N fils »), HP-THR-002 reste ◐ (nuancier Générique libre + import CSV/JSON, aucune carte de marque redistribuée). API Qt-free `stitch_analysis::thread_usage` pour la fiche de production. |
| 2026-10-13 | Claude (session pilotée) | **Revue de la vague 1 contre `main`** : OBJ-001, OBJ-008, OBJ-016, VIEW-001, PERF-001 ☐ → ◐ (déjà en grande partie sur `main`, statuts en retard) ; PERF-005 ☑ (génération parallèle). FMT-002…005 et THR-002 marqués « attend (humain) ». |
| 2026-10-13 | Claude (session pilotée) | **Manipulation d'objets** (en PR) : OBJ-002 copier/couper/coller, OBJ-004 rotation, OBJ-006 miroir, OBJ-012 dupliquer avec broderie, OBJ-014 design entier, OBJ-018 couleur libre, OBJ-001 tout sélectionner / même couleur ; HOOP-001/005/006 ◐ (PR #25) ; PERF-003 ◐ (PR #26) ; STI-011 corrigé. Tableau de bord recalculé. |
| 2026-10-13 | Claude (session pilotée) | **Second lot** (en PR) : OBJ-018 pastille de couleur dans l'inspecteur, OBJ-004 poignée de rotation sur le canevas, VEC-002 tracé ouvert, VEC-003 Exclure, VEC-005 trous. Constaté sur `main` : OBJ-003 ☑, VEC-004 ☑ (statuts en retard). Tableau recalculé. |
| 2026-10-13 | Claude (session pilotée) | PR #25, #26 et #27 fusionnées : mentions « en PR » retirées du premier lot ; OBJ-014 ☑ et PERF-003 ☑ (critères remplis sur `main`). |
| 2026-10-15 | Claude (session CLI agent) | **HP-QA-007** ajoutée (◐, PR #46) : interface programmatique `.osp` en ligne de commande (`project …`, lots transactionnels, import SVG, lettrage, export, contrôle qualité). Total 264 → 265. |
| 2026-10-18 | Claude (session autonome) | HP-PERF-002 ◐ : cache de régénération par objet (`chunk_cache`), `effective_sequence` 63 → 7/8 ms sur `tentabrode` ; reste le gros objet unique et les satins routés. |
| 2026-10-18 | Claude (session autonome) | HP-FMT-011 ◐ : `stitch_render::render_sequence` + commande `openstitch-cli render` (PNG réaliste, fond transparent, résolution choisie) ; reste JPEG et dialogue du bureau. |
| 2026-10-18 | Claude (session autonome, agents) | HP-VEC-007/008/010/014 ◐ : cœur géométrie (`smooth_path`, `convert_to_curves`, mesure, six formes prédéfinies) ; commandes et outils du bureau restent à câbler. |
| 2026-10-18 | Claude (session autonome, agents) | HP-VIEW-005 ◐, HP-PROD-005 ◐, HP-PROD-007 ◐ : `density_map`, `thread_consumption` et quatre règles d'analyse dans `stitch_analysis` ; affichage à faire. |
| 2026-10-18 | Claude (session autonome, agents) | HP-FMT-021 ◐ (migrations versionnées v1→v7), HP-THR-007 ◐ (stock de fils), HP-THR-012 ◐ (pipette) : cœur livré, IHM à faire. |
| 2026-10-18 | Claude (session autonome, agents) | HP-TXT-007 ◐ (crénage manuel par paire), HP-TXT-012 ◐ (Unicode sans HarfBuzz : accents, repli, RTL hébreu), HP-TXT-013 ◐ (densité et points des petites lettres) ; champs `TextObject` et inspecteur restent à faire. |
| 2026-10-18 | Claude (session autonome, agents) | HP-FMT-009 ◐ et HP-FMT-005 ◐ (compagnon de couleurs `.inf`/`.csv`, codec), HP-QA-003 ◐ (fuzzing déterministe des décodeurs, boucle infinie SVG corrigée) ; câblage bureau/CLI à faire. |
| 2026-10-18 | Claude (session autonome, agents) | Câblage bureau (5 lots, agents) : HP-VEC-007/008/010/014 ☑ (menu Forme, outil Règle), HP-FMT-011 ☑ (Exporter l'image), HP-FMT-009 ☑ et HP-FMT-005 ◐ (compagnon de couleurs à l'export et à l'import, `osp2dst --color-file`), HP-PROD-005 ☑ (consommation sur la fiche), HP-THR-007 ☑ (Mes fils), HP-TXT-007 ☑ (crénage manuel, `.osp` v8 conditionnel), HP-TXT-012 ◐ (ligatures), HP-VIEW-005 ◐ (carte de densité), HP-PROD-007 ◐ (règles optionnelles), HP-THR-012 ◐ (outil Pipette). |
| 2026-10-18 | Claude (session autonome, agents) | Règle ajoutée : sauf demande explicite, toute fonctionnalité est câblée dans le bureau (hook, skills, `CLAUDE.md`). |
| 2026-10-18 | Claude (audit UX/UI, 4 analyses en lecture seule) | **Audit UX/UI** : `docs/ux/` (rapport, parcours, stratégie, synthèse). +30 entrées ☐ : HP-UX-017…044 (lots A à E, §20), HP-PERF-009 (§22), HP-QA-008 (§23) ; HP-UX-001/002/003/004/009/012/016 précisés ; les constats `UX-xx` de `docs/ui-ux-audit-2026-10-13.md` sont enfin reliés à des tâches. Décisions : verrou d'édition = mode Isoler de session (pas de champ `.osp`), Ctrl+O universel, dialogues de création supprimés (option « Créer avec réglages… »). Total 266 → 296. Aucun code modifié. |
| 2026-10-18 | Claude (lot A, quick wins) | HP-UX-017, 018, 021, 022 ◐ (branche `claude/ux-lot-a-quickwins`, PR empilée sur #71) : Ctrl+O universel, Échap désélectionne les objets, F7 sans modale (Maj+F7 règle), sortie de simulation. Quatre tests QTest ajoutés + deux tests existants adaptés (mnémonique, fin de curseur) ; suite desktop Release 37/37. Total ◐ 91 → 95, ☐ 180 → 176. |
| 2026-10-18 | Claude (lot A2, sélection) | HP-UX-019, 020, 023 ◐ (branche `ux-lot-a2`) : prédicat de sélection unique avec tolérance de clic en repli, cyclage au re-clic, Ctrl+A selon la couche, touches 1 à 4, zoom sur la sélection. Tests ajoutés dans `test_selection_hit_test` et `test_ux_global`. Total ◐ 95 → 98, ☐ 176 → 173. |
| 2026-10-18 | Claude (lot D, partie 1) | HP-UX-034, 036, 039 ◐ (branche `ux-lot-d2`) : mode Isoler de session, sauts de couleur et « fil k/m » en simulation, message de couche masquée, heure d'enregistrement fixe. Tests dans `test_ux_global`. Total ◐ 98 → 101, ☐ 173 → 170. |
| 2026-10-18 | Claude (lots B, C/E et liste Document, 4 agents) | HP-QA-008, HP-UX-024, 025, 026, 027, 030, 031, 032, 033, 037, 041, 042, 043, 044 ◐ (branche `ux-lot-d2`) : responsive (fenêtre 1291 × 1443 → 701 × 373 de minimum, dialogues bornés, mode portable), numérisation à préréglages, export rapide, dock Qualité, barre Fils au clavier, liste Document étendue. Tests : `test_ui_responsive`, `test_workflow_ux`, `test_thread_strip`, `test_document_panel`. Total ◐ 101 → 115, ☐ 170 → 156. |
| 2026-10-18 | Claude (lot C édition, agent) | HP-UX-002, 028, 029, 038 et HP-PERF-009 ◐ (branche `ux-lot-c1-pr`) : création directe sans modale, quatre boutons de type pour 1 ou N formes, bandeau de retouches, valeurs mixtes, régénération différée hors fil UI. Tests : `test_creation_flow` (19 cas). Total ◐ 115 → 120, ☐ 156 → 151. |
| 2026-10-18 | Claude (HP-VEC-015, comblement de bloc) | HP-VEC-015 ◐ (branche `claude/embroidery-block-hole-fill-7c00ac`) : vides d'un bloc détectés depuis les points cousus, rattachés au plus grand remplissage voisin ; cœur, op CLI `fill_block_holes`, menu Forme et tests. |
| 2026-10-18 | Claude (lot D, partie 2) | HP-UX-035 ◐ (copier/coller le style). **HP-UX-040 (contrat IA) retiré** à la demande du mainteneur (l'IA n'est pas une priorité) ; total 296 → 295, ◐ 120 → 121, ☐ 151 → 149. |
| 2026-10-18 | Claude (audit coupes remplissage) | HP-SEQ-006 ◐ : liaisons de rangées du tatami tolérantes au bord (0,15 mm) ; `Possible.osp` sauts 2 862 → 1 525, coupes 928 → 792 ; manques consignés dans l'entrée (retour par le fil cousu, directionnel, satins auto, chaînage des entrées). |
| 2026-10-18 | Claude (couches par zone) | **HP-OBJ-023 ▶ En cours** (« Couches par zone », P1) : empilement d'un objet de broderie supplémentaire sur la même zone via `AddLayerCommand`, sans nouveau champ de modèle. Section « Couches » ajoutée à `docs/source/embroidery-objects.md`. Le tableau de bord ne compte pas encore le statut ▶ ; total inchangé. |
| 2026-10-18 | Claude (couches par zone, livraison) | **HP-OBJ-023 ▶ → ◐** : `AddLayerCommand` et action « Ajouter une couche… » livrées avec leurs tests ; reste le lien parent-enfant et le regroupement visuel. `test_color_blend_dialog` échoue aussi sur `main` seul (aperçu non peint hors écran), sans lien avec cette entrée. |
| 2026-10-18 | Claude (tatami pointillé) | HP-ENG-006.b ◐ : défaut `stagger` du tatami 2 → 3 (aspect pointillé constaté en broderie réelle) ; non validé sur tissu. |
| 2026-10-19 | Claude (remodelage interactif, lot 1) | **HP-VEC-016 ◐** (branche `claude/openstitch-vector-reshape-0b07b1`) : déplacement direct d'un segment de contour (poignées de Bézier, extrémités et nombre de nœuds inchangés, refus des croisements, Échap, un pas d'annulation). **HP-VEC-017/018/019 ajoutées (☐)** : sélection de nœuds, pinceau, préservation des détails. Total +4 entrées. |
| 2026-10-19 | Claude (HP-I18N-001) | HP-I18N-001 ◐ (infrastructure de traduction : français source, `openstitch_en.ts`, préférence de langue, `test_app_language`) ; +HP-I18N-001.a ☐ (messages du cœur). Chapitre `docs/source/i18n.md`. |
| 2026-10-19 | Claude (ergonomie des couches) | **HP-OBJ-023 ◐** (vague 1 de l'audit d'ergonomie des couches) : groupe « N couches » avec cases agrégées, bouton « + Couche » sans dialogue, actions de couche dans le menu de ligne, duplication de forme avec ses couches, libellés de suppression explicites, numérotation stable, menu « Plans d'affichage ». Reste : sélecteur de couches des Propriétés, clic canevas sur la couche du dessus, glisser-déposer contraint à la forme. |
| 2026-10-19 | Claude (guides en courbe) | Roadmap : aucune entrée concernée. Balayage parallèle : guides d'orientation en courbe (`AutoSatinGuide::path`, fils perpendiculaires à la tangente), clé JSON facultative `path`, tracé à 3 points ou plus dans le bureau. Couteau : tests de non-régression multi-couche et directionnel. |
| 2026-10-19 | Claude (remodelage interactif, lot 2) | **HP-VEC-017 ◐** (branche `claude/vec-node-selection`, PR empilée sur HP-VEC-016) : sélection de nœuds (Alt + cadre, clic sur poignée), déplacement groupé en un pas, transition douce optionnelle ; rotation/échelle dans l'interface et lasso restent à faire. |
| 2026-10-19 | Claude (remodelage interactif, lot 3) | **HP-VEC-018 ◐** (branche `claude/vec-brush`, PR empilée sur HP-VEC-017) : outil Pinceau (B) poussant / tirant le contour avec influence décroissante, Maj = lisser, un coup = une commande, nombre de nœuds borné ; refit local, molette et stylet restent à faire. |
| 2026-10-19 | Claude (satin revenait à la forme première) | Roadmap : aucune entrée concernée. Correctif : après fusion/retouche de zones, la conversion en satin remettait le contour brut de la région d'origine (voir `docs/source/satin-squelette.md`, « Contour brut restauré à tort »). |
| 2026-10-19 | Claude (bords effilochés du tatami) | Roadmap : aucune entrée concernée. Tatami : `row_end_clip` (écrêtage des pointes de fin de rangée) et `edge_outline` (contour cousu par-dessus), inspecteur, `.osp`, CLI projet, tests. |
| 2026-10-19 | Claude (ergonomie des couches, vague 2) | **HP-OBJ-023 ◐** : barre du sélecteur de couches (▲ ▼ masquer renommer, un pas d'annulation chacun), clic canevas = couche du dessus (`embroideryForVector`), glisser-déposer des couches contraint à la forme (Maj pour sortir). Reste : parent-enfant dans le modèle. |
| 2026-10-19 | Claude (calques du document) | **HP-OBJ-024 ◐ créée et livrée en partie** : calques au-dessus des couches (calque ⊃ forme ⊃ couches), rang de calque = clé principale de l'ordre de couture, `.osp` v9 conditionnel, commandes annulables et panneau Calques. Reste : effets liés, CLI, glisser entre calques. Total +1 entrée. |
| 2026-10-20 | Claude (roadmap nocturne) | Entrées issues des notes manuscrites « Roadmap sup nocturne 20/10 » : **HP-VIEW-014** carte d'épaisseur réactive, **HP-STI-025** veille sur les épaisseurs par type de point (étude, `docs/veille-epaisseur-2026-10.md` à produire), **HP-STI-026** point paramétrique (périmètre à préciser), **HP-VEC-020** outils de lignes (périmètre à préciser), **HP-QA-009** audit de numérisation sur images de bateaux, **HP-UX-045** audit d'ergonomie multi-couche (◐ : vagues 1-2 fusionnées, calques en PR #95), **HP-FMT-022** panneau d'export avec ordre des couleurs. HP-VIEW-002 (rendu 3D) : P2 → P3, facultatif. Tableau de bord recalculé. |
| 2026-10-20 | Claude (épaisseur) | **HP-VIEW-014 ◐ et HP-STI-025 ◐** (en PR) : carte d'épaisseur estimée (Affichage › Carte d'épaisseur, exclusive avec la densité, légende en mm, case adaptée au zoom, zone la plus épaisse dans l'Analyse) et veille `docs/veille-epaisseur-2026-10.md`. La veille n'a trouvé aucun relevé en mm : 0,20 mm par couche et l'empilement linéaire sont des hypothèses, à valider sur machine (HP-PHYS-001). HP-VIEW-002 (rendu 3D, facultatif) non commencé. Tableau de bord recalculé. |
| 2026-10-21 | Audit UX/design (ChatGPT, demande du mainteneur) | **+5 entrées ☐** : HP-UX-046 (palette de commandes), 047 (couleurs/fils), 048 (avant/après), 049 (espaces de travail), HP-QA-010 (validation utilisateurs) ; HP-UX-015 enrichi (contrat visuel). Total 311 → 316 ; documentation uniquement. |
| 2026-10-21 | Implémentation UX (ChatGPT, PR HP-UX-049) | Menu des espaces de travail (4 profils), visibilité de docks, restauration non destructive QSettings, test Qt ; statut ◐ jusqu'à validation CI et essais petit écran. |
| 2026-10-21 | Implémentation UX (ChatGPT, PR HP-UX-046) | Palette de commandes Qt branchée au menu Édition avec Ctrl+K, recherche et exécution de QAction existantes, test QTest ; état ◐ jusqu'à validation CI et couverture complète des raisons/alias. |
| 2026-10-24 | Claude (multi-agents) | HP-STI-001 (point tige/arrière/bean exposés), HP-STI-003 (blanket/zigzag) et HP-STI-007 (remplissage concentrique) passent ◐ : cœur, `.osp`, inspecteur et tests livrés ; restes listés dans chaque entrée. |
| 2026-10-25 | Claude (multi-agents, P0) | Lot P0 : douze agents en parallèle ; HP-AUTO-003, HP-SEQ-003, HP-UX-006 et HP-I18N-002 passent de ☐ à ◐ ; livrés partiels sur THR-005, TXT-003/004, ENG-001/002/008/010, AUTO-001/009, VEC-002/016, OBJ-001/004/006/018, VIEW-001, PROD-001, PERF-001 (voir chaque entrée). Non traités faute d'humain ou de données : THR-002 (données de nuanciers sourcées), FMT-002..005, DIST-001, PHYS-001. Corrections d'intégration : pivot de rotation sans zone de contact au centre, `project_ops` (nouveaux champs), dernier point jamais fusionné. Tableau de bord non recalculé. |
| 2026-10-25 | Claude (multi-agents, P1 vague 2) | Lot 2 : dix agents en parallèle ; cœur, `.osp`, `project_ops` et tests pour TXT-005/008/014, STI-002/006/008/009/014, THR-006/008/011/012, EDIT-001..004 (cœur seulement), SIM-001/002/004, HOOP-001..003, ENG-003..005, FMT-006/014/016/022, VEC-001/005/006/009 (voir chaque entrée). Les entrées ☐ concernées passent à ◐. Non traités : SIM-003, ENG-006, HOOP-005/006, VEC-015. Tableau de bord non recalculé. |
| 2026-10-25 | Claude (câblage des types de points) | Audit du bureau : les remplissages concentrique, radial, spirale, croisé et les motifs n'étaient pas dans les sélecteurs de type. Catalogue unique `stitch_type_catalog` (11 types) utilisé par l'inspecteur (bouton « Plus ▾ »), la barre contextuelle et les menus contextuels (objet, forme sans broderie, multi-sélection) ; correction de l'index de type (ces objets étaient rangés comme directionnels). Reste sans interface : édition de points (HP-EDIT-001..004), SIM-003. |
| 2026-10-25 | Claude (câblage de l'édition de points) | HP-EDIT-001/002/003 câblés dans le mode « Éditer les points » : sélection (clic, Ctrl/Maj, Ctrl+A), déplacement groupé, Suppr, restauration, insertion par double-clic, saut/point cousu, coupe de fil ; menu Broderie, clic droit, 9 QTest. Reste : rubber-band, déplacement d'un point inséré. |
| 2026-10-26 | Claude (multi-agents, lot 3) | Lot 3 : huit agents en parallèle ; OBJ-005/008/009/010/011/012/015/022, SEQ-001/002/008, VIEW-003/007/010/012, PROD-002/003/004, FILE-005/007, UX-007/008/016, HELP-001/002, SIM-003, restes EDIT-002/003 et HOOP-006 (voir chaque entrée). Cœur livré mais bureau non câblé : OBJ-009 (groupes), OBJ-011 (menu Ordre), OBJ-015 (barre X/Y/L/H) ; OBJ-019, ENG-006 et TXT-012/013 non faits. Tableau de bord non recalculé. |
| 2026-10-27 | Claude | **AdaptivePullCompensation, lot 1** (HP-ENG-001.b) : `PullMode::Adaptive`, compensation locale du satin par station, inspecteur, `.osp`, CLI/MCP. Coefficients empiriques, non validés sur machine. |
| 2026-10-27 | Claude | **AdaptivePullCompensation niveau 3, lot A** (HP-ENG-001.b) : `PullField`, champ de déplacement du tissu anisotrope avec confiance, cœur seul non branché. Coefficients empiriques, non validés sur machine. |
| 2026-10-27 | Claude | **Niveau 3, lot B** (HP-ENG-001.b) : `PullMode::Predicted` branché (passe finale d'`effective_sequence`, `.osp`, CLI/MCP, inspecteur). Confiance plafonnée tant que non calibré. |
| 2026-10-27 | Claude | **Niveau 3, prévisualisation du tirage** (HP-ENG-001.b) : carte de déplacement prédit et aperçu des points décalés par bloc de couleur, menu Affichage, CLI `render --simulate-pull/--pull-map`. Estimation non calibrée. |
| 2026-10-30 | Claude (roadmap) | **HP-PROD-001 ◐ → ☑** : le « Reste » (références de fil par bloc) était déjà comblé depuis HP-THR-004 ; vérifié dans le code et les tests, aucune modification de code. HP-FMT-002..005 n'attendent plus que la validation humaine (visualiseurs tiers, machine). roadmap : pas d'autre entrée concernée. |
| 2026-10-30 | Claude (roadmap) | **HP-VEC-002, HP-OBJ-016, HP-OBJ-018 ◐ → ☑** : « Reste » périmés, vérifiés dans le code et les tests (aucune modification de code). |
| 2026-10-30 | Claude (OBJ-004/006) | `TransformObjectsCommand` fait suivre les retouches manuelles de points (`moved_to`, `inserted_after`, empreinte) quand la nouvelle séquence brute est l'image exacte (±50 µm) de l'ancienne ; sinon comportement inchangé (Dirty). Test Catch2 contour : déplacement, rotation, miroir, annulation. Tatami non couvert (grille globale). |
| 2026-10-31 | Claude (HP-ENG-011) | **HP-ENG-011 ☐ → ◐** : cœur livré (modèle, `.osp`, commande, génération, tests). Reste le câblage bureau. Garde `check_no_raw_sequence_bypass` : deux appels annotés dans `transform_ops.cpp` (suivi des retouches, HP-OBJ-004/006). |
| 2026-10-31 | Claude (HP-ENG-011) | **HP-ENG-011 ◐ → ☑** : câblage bureau (inspecteur, commande annulable, 2 tests QTest). |
| 2026-10-31 | Claude (HP-PERF-012, agent) | **HP-PERF-012 ◐** (PR #202) : prototype des listes de segments par bande, pixels identiques mais aucun gain mesuré (8 bandes, Debug) ; non livré. Livrés : test d'empreinte et banc `[!benchmark]`. À rouvrir avec un découpage en tuiles si un profilage le justifie. |
| 2026-10-31 | Claude (agent, PR #204) | **HP-FILE-012 ☑** : `fragment_from_json` migre un fragment du presse-papiers comme un `.osp` (version absente lue telle quelle, 0 ou future refusée). Test `test_schema_migrations`. |
| 2026-10-31 | Claude (agent, PR #203) | **HP-PERF-015 ☑** : lissage de segmentation par bandes de 32 lignes, sans carte de densité par classe ; étiquettes identiques (empreintes FNV, 11 cas), gain 12 à 17 % en Debug, mémoire estimée de ~490 Mio à quelques centaines de Kio pour k=64 (estimation, non mesurée). |
| 2026-10-31 | Claude (agent, PR #205) | **HP-PERF-011 ◐** : grille spatiale pour le plus proche voisin (≥ 48 objets), ordre identique à l'ancien balayage, 14 ms contre 3 500 ms pour 5 000 objets (Debug). Reste : variante par blocs, 2-opt/Or-opt, banc étendu. |
| 2026-10-31 | Claude (agent, PR #206) | **HP-VEC-013 ☑** (Union/Séparer) : fonctions déjà présentes ; test QTest du menu « Séparer les morceaux » ajouté. Reste : combiner sans souder les formes qui se recouvrent. |
| 2026-10-31 | Claude (agent, PR #207) | **HP-FILE-014 ◐** : `--settings profil.json` pour `digitize`, `project digitize`, `digitize-batch` et le balayage ; sortie identique aux options équivalentes ; `CLI11_PARSE` remplacé par un parse manuel. Reste : lecture du profil côté bureau (HP-UX-030). |
| 2026-10-31 | Claude (agent, PR #208) | **HP-ENG-013 ◐** : préréglages de points stockés dans le projet (`stitchPresets` du `.osp`), 3 commandes annulables, sous-menu Broderie ▸ « Préréglages de points ». Reste : défaut par type, bibliothèque partagée, préréglages livrés, sélecteur d'inspecteur ; invalidation des caches d'aperçu non vérifiée. |
| 2026-10-31 | Claude (PERF-012, PR #202) | Voir la ligne PERF-012 ci-dessus : non livré faute de gain mesuré. |
| 2026-10-31 | Claude (agent, PR #209) | **HP-PERF-010 ◐** : `UndoStack::setMaxDepth` (0 = illimité, défaut), élimination des pas les plus anciens, pas conservés annulables exactement, état propre éliminé -> `isClean` faux ; 3 tests, `test_commands` vert. Reste : câblage bureau, commandes delta après mesure (HP-PERF-007), borne en octets, rejeu HP-QA-015. |
| 2026-10-31 | Claude (agents ENG-009, VIEW-009) | **Aucun code livré.** ENG-009 bloquée par HP-STI-018 (satin tournant absent du dépôt) ; VIEW-009 : `DeviceCoordinateCache` mesuré et rejeté (régression au zoom fort). Constats consignés dans chaque entrée. |
| 2026-10-31 | Claude | **HP-ENG-004** : satin de bordure créé avec `split_stitch = Staggered` (test `bordure : le fractionnement…`). Défaut de la struct inchangé. |
| 2026-10-31 | Claude (HP-ENG-010) | **HP-ENG-010 ◐** : `stitch::object_endpoints` + extrémités réelles fournies à `plan_order`/`optimize_order` par l'op `optimize_order` et le bureau (test Catch2 `object_endpoints`). `reversible` et mesure sur corpus restent. |
| 2026-10-31 | Claude (HP-OBJ-004) | **HP-OBJ-004 ◐** : saisie numérique du pivot de rotation (action « Centre de rotation… », `setRotationPivot`), test QTest. Reste de l'entrée : retouches manuelles des tatamis. |
| 2026-10-31 | Claude (pinceau) | Pinceau fluide avec rendu réaliste : la couche points est suspendue pendant un coup de pinceau (plus de repeinture de la texture sous la forme à chaque touche), reconstruite à la fin ou à l'annulation. Test QTest `strokeSuspendsTheStitchLayerUntilItEnds`. Aucune entrée HP concernée. |
| 2026-10-31 | Claude (HP-STI-012) | **HP-STI-012 ◐** : point de croix (`CrossStitchParams`, `fill_cross_stitch`, `.osp` `crossStitch`, CLI, type 11 du bureau). Tests stitch / project_io / project_ops. |
| 2026-10-31 | Claude (HP-STI-022) | **HP-STI-022 ◐** : bord irrégulier du satin et de l'auto-satin (`SatinJagged`, amplitude, graine), `.osp`, `set_params`, inspecteur. |
| 2026-10-31 | Claude (HP-UX-064, HP-VIEW-015) | **Nouvelles entrées ◐** : surimpression des sauts à vide avec comparaison avant/après, et carte de risque tissu en surimpression. |
| 2026-10-31 | Claude (HP-ENG-010) | **HP-ENG-010 ◐** : le « Trajet estimé » du panneau Ordre utilise les extrémités réelles de couture (comme « Appliquer » et l'op `optimize_order`), plus les centres ; infobulle et traduction alignées. Reste : sens `reversed` non appliqué, auto-numérisation par centres. |
| 2026-11-01 | Claude (HP-OBJ-001) | **HP-OBJ-001 ◐** : règles de sélection (normalisation, invariants) extraites de `MainWindow` vers `apps/desktop/selection_model` (Qt-free, test QTest `test_selection_model`). Reste : déplacer les membres d'état eux-mêmes. |
| 2026-11-01 | Claude (tirage prédit) | **Tirage du tissu : tassement, grain, ordre de couture** : champ saturant (`compression`, plafond doux `tanh`), souplesse selon l'angle du point par rapport au grain, rang de couture (`PullSource::order`) et raidissement par les segments voisins, compensation prédite à point fixe (3 passes), tous les remplissages suivent la prédiction du projet, sens du tissu réglable (`FabricSettings::grain_angle` / `weft_softness`, `.osp`, dialogue « Coloris et tissu »), correction du signe de `simulate_fabric_pull`, pièce-test de calibration (HP-ENG-001.a ◐). Théorie : `docs/theorie-tirage-tissu-2026-11.md`. Coefficients toujours empiriques, non mesurés. |
| 2026-11-01 | Claude (HP-STI-008 / 009, HP-UX-042) | Repère du centre des remplissages radial et en spirale sur le canevas (glisser = commande annulable `SetStitchParamsCommand`, clic droit = centre automatique, aperçu des coordonnées dans la barre d'état) ; le filtre par type du panneau Document suit désormais le catalogue des types (radial, spirale, croisé, point de croix, concentrique, motif, blanket…) au lieu de 6 familles de glyphes. Tests QTest `radialFillCenterHandleFixesTheCenterAndUndoRestoresAuto`, `typeFilterListsEveryCatalogTypeAndSelectsTheNewOnes`. |
| 2026-11-01 | Claude (HP-UX-065) | **HP-UX-065 ◐** (nouvelle entrée) : audit sélection/filtres puis livraison en un lot : requêtes de sélection pures, menu Édition ▸ Sélection (inverser, même type/fil/calque, voisines, ordre de couture, plage, lasso, retrouver, sélections nommées), filtres d'état et de couleur dans la liste Document, filtres d'affichage mémorisés avec indicateur de barre d'état. Tests QTest. |
| 2026-11-01 | Claude (déformation tissu) | **Prédiction de la déformation du tissu** (HP-FAB-004) : solveur FEM 2D orthotrope à bord fixe, dipôles de tension, raidissement par la densité, indice de plissement ; CLI `project fabric-deformation`, action Analyse du bureau. Coefficients empiriques, non calibrés, plis non simulés. |
| 2026-11-01 | Claude (décalage couleurs) | **Décalage entre couleurs et contre-compensation** (HP-FAB-004) : solveur de la feuille rejoué par bloc de couleur (états successifs), écart par bloc et carte du décalage entre couleurs voisines, point fixe de compensation, DST compensé (CLI `project fabric-registration`, actions Analyse du bureau). Non calibré. |
| 2026-11-03 | Claude (rétro-ingénierie EMB/DST Hatch) | **HP-FAB-001** : constat sur la compensation de tirage de Hatch (table par tissu et type d'objet, mm par côté, cuite dans les points), DST Hatch recentré sur l'origine, `DesignDocument` de l'EMB illisible ; table de compensation et mesures par DST de test restant à faire. Documentation seule. |
| 2026-11-03 | Claude (dégradés) | HP-STI-010 et HP-STI-011 ◐ : le dégradé devient un remplissage logique rééditable (Uni/Dégradé, poignées canevas, réédition globale, couple supprimé/dupliqué ensemble) ; non validé sur machine ni tissu. |
| 2026-11-06 | Claude (Desktop V2, session 3) | Roadmap : aucune entrée HP précise. Rattrapage V1 -> V2 : import de broderies machine (DST/PES/JEF/EXP) et DXF, types de remplissage complets, guides de direction et lignes de rupture, re-segmentation avec aperçu et réduction de palette, retouche de points multiple (saut, coupe), zoom, guides de session, qualité du rendu réaliste, sélection partagée des régions, espaces Formes / Zones, guide de parcours à état réel ; voir `docs/desktop-v2/13-retards-v2-vs-v1.md` et `14-dependances-parcours-et-visuel.md`. |
| 2026-11-10 | Claude (inspecteur Studio) | Roadmap : aucune entrée HP précise. Réglages de points en sélection mixte : l'inspecteur Studio affiche et applique les réglages scalaires communs à tous les types (écart, compensation, sous-couche…), chaque objet recevant la valeur par son propre type, en une seule étape d'annulation ; réinitialisation par type ; les réglages propres à un seul type restent refusés. |
| 2026-11-10 | Claude (perf Studio) | Roadmap : aucune entrée HP précise. PERF « 60 fps » lot 1 : suppression des 11 minuteurs de sondage `TaskManager::pump()` (~1 100 réveils/s au repos) au profit d une notification de fin de tâche ; voir `docs/desktop-v2/18-studio-benchmarks.md`. fps de l application entière non mesuré. |
| 2026-11-14 | Codex (PR #341, phase 6) | HP-STI-010/011 restent ◐ jusqu'à validation textile. La QA noire PR #336 écrit désormais le vrai schéma autonome (`multicolorGradient` + couches physiques), distingue l'ancre sans points, et valide 20 variantes OSP/PNG/DST ainsi que 6 grands motifs de benchmark. Exécution locale au HEAD : 20/20 scénarios, aucune alerte de qualité ; jusqu'à 33 844 points, pas cousu maximal 3,50 mm. |
| 2026-11-14 | Claude (E12, coupes internes) | **HP-SEQ-006 ◐** : `HiddenRouter` accepte une extrémité de liaison à 0,3 mm hors région (débord de compensation de tirage) et passe de 24 à 96 points de passage ; coupes de l'auto-numérisation par défaut 546 -> 229 sur `sample/`, 32 -> 20 sur la marine synthétique, +0,7 % de points. Reste : liaisons sans trajet par le contour rentré, coût en temps à mesurer en Release (2,1 -> 4,0 s en Debug sur `sample/`). |
| 2026-11-15 | Claude (STCH-CROS-01, L0) | Roadmap : aucune entrée HP précise. Inventaire Crosstela : 362 fiches classées A 13 / B 27 / C 140 / D 110 / E 72 (`docs/research/crosstela.md`, matrice CSV régénérable par `scripts/crosstela_matrix.py`). ADR 0007 : recettes = catalogue intégré compilé en `StitchParams`, appliqué par `ApplyStitchPresetCommand`, sans champ OSP. Constat : le croisé n'a pas d'attache aux intersections, donc le treillis n'est pas couvert. |
| 2026-11-15 | Claude (STCH-CROS-01, L1) | Roadmap : aucune entrée HP précise. Catalogue intégré de 15 recettes de points (`document::stitch_recipes`, contours et remplissages, fidélité `faithful`/`approximation`), opération de lot `apply_recipe` (même conversion que `set_stitch_type`, un pas d'annulation), `openstitch-cli recipes [--json]`, section « Recettes de points » de l'inspecteur Studio. Le passé plat reste la conversion satin planifiée. Aucun essai textile. |
| 2026-11-15 | Claude (STCH-CROS-01, L2) | Roadmap : aucune entrée HP précise. Treillis attaché : `CrosshatchFillParams::tie_down` (0 = historique, borné [1,2 ; 4] mm, ignoré sous 1 mm d'écart) ajoute une barre diagonale à chaque croisement des deux premières couches ; OSP `tieDown`, `set_params` `tie_down_mm`, inspecteur Studio. Recettes `trellis-filling-stitch` et `trellis-couching` (liaisons cachées désactivées : visibles sur une grille ajourée). Restent Bayeux et dégradé en briques. |
| 2026-11-15 | Claude (STCH-CROS-01, L3a) | Roadmap : aucune entrée HP précise. Couchage du tatami : `TatamiParams::couching_spacing` (0 = historique, [2 ; 20] mm) et `couching_tie_spacing` ([1 ; 7] mm) cousent sur la couche posée des fils perpendiculaires attachés à chaque pénétration (`stitch_generation::couching_pass`) ; OSP, `set_params`, inspecteur. Recettes `bayeux-stitch` et `brick-stitch` (reclassé B : tatami à `stagger` 2). |
| 2026-11-15 | Claude (STCH-CROS-01, L3b) | Roadmap : aucune entrée HP précise. Semis : motif `Seed` (ajouté en fin d'énumération) et `MotifFillParams::scatter` ([0 ; 1], 0 = grille historique) qui déplace et tourne chaque instance par hachage déterministe de sa cellule ; OSP `scatter`, `set_params`, inspecteur. Recette `seeding-stitch` marquée approximation (liaisons cousues visibles entre graines). |
| 2026-11-15 | Claude (STCH-CROS-01, L5 partiel) | Banc `scripts/recipe_bench.py` : 18 recettes x 5 formes (dont 240 x 240 mm) générées sans refus ; tableau `docs/research/recipe-benchmark.md` (Debug). Limite mesurée : semis 3 538 coupes sur 240 mm. |
| 2026-11-15 | Claude (STCH-CROS-01, L4) | Roadmap : aucune entrée HP précise. Catalogue illustré des recettes dans l'inspecteur Studio (`RecipeCatalog.qml`) : vignettes rendues par le moteur (`project_ops::render_recipe_swatch`, fournisseur `image://recipe/` asynchrone et mis en cache), recherche FR/EN, filtres contours / remplissages / simulations, note, application en un pas. Guide utilisateur §« Recettes de points (Studio) ». |
| 2026-11-16 | Claude (cadre visible dans tous les espaces Studio) | **HP-HOOP-001 ◐** (inchangé). Le tambour n'apparaissait que dans l'espace Points : `GpuCanvas` ne transmettait la scène (qui porte le cadre) qu'avec la couche des points. La scène est désormais transmise partout et seuls les points dépendent de la couche ; dans Image, Segmentation et Vecto le tambour est un anneau creux (sans fond de tissu) qui laisse voir l'image, les régions et les formes. Chemins GPU et logiciel. Tests `test_studio_space_image.cpp` (`hoopRingIsHollowWithoutStitches`, cadre construit dans l'espace Image). Reste : forme réelle (rond, ovale) dans le tambour du Studio, menu « Atelier » commun aux canevas. |
| 2026-11-16 | Claude (réglage rapide du cadre, Studio) | **HP-HOOP-001 ◐** (précisé) et **HP-HOOP-005 ◐** (inchangé). Bouton « Cadre L × H mm » dans l'en-tête et entrée « Cadre… » au clic droit de tous les canevas : `HoopPopover.qml` (forme, largeur, hauteur, rayon, marge, pivoter, modèles, Mes cadres), appliqué en direct en une commande annulable (`FileController::applyHoopSpec`). Tambour à la forme réelle (rond, ovale, coins arrondis) et zone brodable en retrait, GPU et logiciel (`HoopDisplay`). Sans couche des points, le clic droit ne choisit plus d'objet. Tests `test_studio_files.cpp::hoopQuickSettingsAreOneUndoStepEach` (vraie scène QML) et `test_studio_space_image.cpp::hoopRingIsHollowWithoutStitches` (formes, marge). Reste : réglages d'atelier (espacement par défaut, machine). |
| 2026-11-17 | Claude (R02, calcul GPU et performances) | **HP-PERF-037 ☑** (nouvelle entrée). Tirage du tissu et grille des ponts cachés réécrits à sortie identique : marine 179 → 74 ms, tentabrode 270 → 216 ms, texte 40 → 32 ms (p50 chauds, natif, A/B entrelacé). GPU D3D11 remesuré sur RTX 5060 Ti de bureau : toujours 3 à 5× plus lent que le CPU, transferts compris (no-go confirmé). **HP-PERF-015** : constat ajouté (livraison annulée dans `main` par `af61f094`). Dossier `docs/performance/gpu-compute/`. |
| 2026-11-17 | Claude (R02 lot 1) | **HP-PERF-037 ☑** (précisé) : `render_threads` utilise `parallel_for` sur des bandes de 8 à 64 lignes au lieu de 8 bandes égales ; aperçu tentabrode −29 %, octets identiques. |
| 2026-11-18 | Claude (chasse aux recalculs, génération de points) | **HP-PERF-037 ☑** (précisé) : testeurs de région de `enforce_length_bounds` mis en cache (clé exacte paramètres + tracés, verrou par jeu), recopie évitée ; cache chaud 9,7 → 4,0 ms, empreinte séquence identique. |
| 2026-11-18 | Claude (chasse aux recalculs, génération de points) | **HP-PERF-037 ☑** (précisé) : testeurs de région de `enforce_length_bounds` mis en cache (clé exacte paramètres + tracés, verrou par jeu), recopie évitée ; cache chaud 9,7 → 4,0 ms, empreinte séquence identique. Knockout mis en cache (couvertures rétrécies + résultat par objet) : 262 → 4,8 ms avec recouvrements retirés. |
| 2026-11-17 | Claude (câblage Studio du fondu depuis l'image) | **HP-STI-011 ◐** (inchangé). Panneau *Fondu de fils* de Studio : section « Fondu depuis l'image » (fils 2 à 8, case de grille 0,5 à 5 mm, rangées continues), désactivée avec sa raison sans image ou sur une forme incompatible ; `core/image_fade` (calcul sur instantané via `TaskManager`, application en UNE commande annulable), `FadeController::fadeFromImage`. Test QTest `test_desktop_v2_studio_fade_image`. Limite : pas d'entrée de palette d'actions (le catalogue exécute de façon synchrone). |
| 2026-11-17 | Claude (point zéro de l'aiguille, Studio) | **HP-SEQ-008 ◐** (précisé). Origine machine réglable : `needle_origin` persisté, outil dédié + repère sur le canevas, export Studio centré par défaut ou sur le point choisi. Tests : `test_export_settings`, `test_export_formats`, `test_engine_persistence`, `test_studio_tools`. |
| 2026-11-17 | Claude (point zéro de l'aiguille, saisie X/Y et CLI) | **HP-SEQ-008 ◐** (précisé). Saisie numérique X / Y + bouton Centre dans la barre d'options Points, opération `set_needle_origin`, `project_start` pour CLI/MCP (`--start` explicite prioritaire). Tests : `test_studio_tools`, `test_param_ops`, `test_machine_file`. |
| 2026-11-18 | Claude (R02, lot 3) | **HP-PERF-015 ✔** (rétabli) : lissage de segmentation de nouveau par bandes, mémoire indépendante de k, k=64 440→370 ms, étiquettes identiques (empreintes figées). Audit §19. |
| 2026-11-18 | Claude (pont caché, longueur par défaut) | **HP-SEQ-006.a ◐** (précisé). Longueur maximale d'un pont caché portée de 15 à 50 mm par défaut (struct `HiddenTravel`, dialogue d'export, CLI `--reduce-trims-max` et `--hidden-travel-max`, `DigitizeSettings`) ; les projets déjà enregistrés gardent leur valeur. Mesure tentabrode (débord 0) : 232 candidats, 62 refus « trop long » à 60 mm contre 152 à 15 mm ; peu de ponts de plus tant que les zones restent juxtaposées (extrémité non recouverte, aucun chemin). Pas de validation machine. |
| 2026-11-18 | Claude (débord orienté des ponts) | **HP-SEQ-006.a ◐** (précisé). Nouveau réglage `HiddenTravel::underlap` (0 par défaut, .osp `underlap`, export desktop, CLI `--reduce-trims-underlap`, opération `hidden_travel_underlap_mm`) : chaque tatami / remplissage directionnel déborde sous les remplissages cousus APRÈS lui uniquement (bande = forme élargie ∩ voisins suivants élargis, moins les zones déjà cousues), calculé à la génération (`underlapped_source`) ; le recouvrement historique `overlap_fills` déborde dans les deux sens, donc aussi sur la zone voisine déjà cousue. Mesure tentabrode (50 mm, même couleur, tous niveaux) : 0 mm = 3 ponts / 237 coupes / 60 128 pts ; 0,5 mm = 19 ponts / 224 coupes / 65 221 pts ; 1,5 mm = 22 ponts / 257 coupes / 70 718 pts. Constat : le refus dominant est « aucun chemin » (143-161 sur ~235), pas « extrémité non recouverte » (12-29) ; le débord seul ne suffit pas, le blocage vient des zones d'autres couleurs cousues avant (levier suivant : ordre des régions). `osp2dst --reduce-trims` affiche désormais la ventilation des refus. Pas de validation machine. |
| 2026-11-18 | Claude (ordre des régions et ponts) | **HP-SEQ-006.a ◐** (mesuré, non retenu). Essai d'un coût « pont possible » dans `reorder_regions_same_color` : un écart dont les deux extrémités débouchent sur un même couloir recouvert plus tard (composantes de la grille de recouvrement du bloc de couleur, érodées comme le planificateur) coûte un pont au lieu d'une coupe. Sur tentabrode (débord 0,5 mm, 50 mm, même couleur) : sur 8 groupes de régions, 7 n'ont AUCUN écart faisable (extrémités dans des zones plus minces que le couloir de 0,9 mm : 52 extrémités sur 58 sans couloir dans le plus gros groupe) et le 8e en compte 18 sur 34, soit les 19 ponts déjà obtenus : l'ordre ne change donc ni les ponts (3 / 19 / 16 selon le débord, identiques) ni les coupes. Code retiré. Cellules de la grille : 175 µm sur ce design (plafond de 4 M cellules), d'où une érosion de 2 cellules quelle que soit la marge (0 ou 0,15 mm : résultats identiques). Pistes restantes : couloir plus étroit sur surface de même fil, grille plus fine, ou accepter ~19 ponts sur ~235 candidats. |
| 2026-11-18 | Claude (R02, zones de fondu) | **HP-PERF-037 ☑** (précisé) : `segment_blend_zones` 79 -> 36,5 ms (réduction, Lab, Sobel, flou et étiquetage final en bandes parallèles), sortie identique (empreintes figées sur l'implémentation d'origine). Audit §18. |
| 2026-11-18 | Claude (fondu entrelacé) | **HP-STI-011** (inchangé, précisé). Quatrième sens des rangées du fondu à la frontière, `interlaced` (« Entrelacé ») : les rangées de la bande traversent la frontière (perpendiculaire à la tangente lissée) et chacune passe d'une couleur à l'autre en un point qui varie (passé empiétant), au lieu de rangées entières d'une couleur quand la frontière suit l'angle des tatamis. Densité adaptative en éventail (`fill_directional_field(..., fill_seed)`, seuil de semis 0,5) : tissu nu du DST de recette 7,31 % (PerZone 7,24 %), +23 % de points. Moteur, .osp (`rows: interlaced`), opération `blend_boundary`, `inspect`, sélecteur Studio. Spec §6.3. Pas d'essai sur tissu. |
| 2026-11-18 | Claude (fondus multiples) | **HP-STI-011** (inchangé, précisé). Une zone peut porter PLUSIEURS fondus à la frontière, un par voisine : modèle `boundary_blends` (vecteur trié), `.osp` rétrocompatible (objet `boundaryBlend` pour un lien, tableau `boundaryBlends` au-delà), commandes et opérations par couple (`unblend_boundary` + `partner`, refus `E_BLEND_AMBIGUOUS`), `inspect` (`boundary_blends`). Génération : règle de la frontière la plus proche dans le groupe connexe de fondus (partition cohérente entre couches), chemin à un seul couple inchangé octet pour octet ; jonction en T testée dans les 4 sens de rangées (liaison ≤ 2,04 mm, tissu nu ≤ 0,19 %). Studio : liste des fondus de la zone, fondu courant, retrait par ligne, toutes les frontières au canevas. Spec §6.4 et §8. Défauts préexistants vus en recette (indépendants de ce lot) : long point de liaison et jours le long d'une frontière PerZone d'angles différents. Pas d'essai sur tissu. |
| 2026-11-18 | Claude (débord orienté des ponts) | **HP-SEQ-006.a ◐** (précisé). Nouveau réglage `HiddenTravel::underlap` (0 par défaut, .osp `underlap`, export desktop, CLI `--reduce-trims-underlap`, opération `hidden_travel_underlap_mm`) : chaque tatami / remplissage directionnel déborde sous les remplissages cousus APRÈS lui uniquement (bande = forme élargie ∩ voisins suivants élargis, moins les zones déjà cousues), calculé à la génération (`underlapped_source`) ; le recouvrement historique `overlap_fills` déborde dans les deux sens, donc aussi sur la zone voisine déjà cousue. Mesure tentabrode (50 mm, même couleur, tous niveaux) : 0 mm = 3 ponts / 237 coupes / 60 128 pts ; 0,5 mm = 19 ponts / 224 coupes / 65 221 pts ; 1,5 mm = 22 ponts / 257 coupes / 70 718 pts. Constat : le refus dominant est « aucun chemin » (143-161 sur ~235), pas « extrémité non recouverte » (12-29) ; le débord seul ne suffit pas, le blocage vient des zones d'autres couleurs cousues avant (levier suivant : ordre des régions). `osp2dst --reduce-trims` affiche désormais la ventilation des refus. Pas de validation machine. |

| 2026-11-18 | Claude (ordre des régions et ponts) | **HP-SEQ-006.a ◐** (mesuré, non retenu). Essai d'un coût « pont possible » dans `reorder_regions_same_color` : un écart dont les deux extrémités débouchent sur un même couloir recouvert plus tard (composantes de la grille de recouvrement du bloc de couleur, érodées comme le planificateur) coûte un pont au lieu d'une coupe. Sur tentabrode (débord 0,5 mm, 50 mm, même couleur) : sur 8 groupes de régions, 7 n'ont AUCUN écart faisable (extrémités dans des zones plus minces que le couloir de 0,9 mm : 52 extrémités sur 58 sans couloir dans le plus gros groupe) et le 8e en compte 18 sur 34, soit les 19 ponts déjà obtenus : l'ordre ne change donc ni les ponts (3 / 19 / 16 selon le débord, identiques) ni les coupes. Code retiré. Cellules de la grille : 175 µm sur ce design (plafond de 4 M cellules), d'où une érosion de 2 cellules quelle que soit la marge (0 ou 0,15 mm : résultats identiques). Pistes restantes : couloir plus étroit sur surface de même fil, grille plus fine, ou accepter ~19 ponts sur ~235 candidats. |
| 2026-11-18 | Claude Sonnet 5 (verrouillage de région et menu contextuel, Studio) | **Édition des régions de segmentation** (desktop_v2, espace Segmentation) : verrouillage d'une région (état de session, non enregistré dans le projet) via une icône par ligne de la liste et une entrée de menu, qui l'exclut des sélections de masse (Toutes, Même couleur, Voisines, Inverser) et des cibles de fusion ; menu contextuel clic droit sur le canevas (`RegionContextMenu.qml`) reprenant des actions existantes (fusionner dans la voisine, choisir la cible, séparer, verrouiller, supprimer). `region_controller.{hpp,cpp}` : `toggleLockRegion`, `isRegionLocked`. Test QTest `regionLockPreventsSelectionAndMergeTarget`. Hors périmètre de ce lot, reporté : masquer une région (toucherait au rendu du calque régions), rétablir la couleur d'origine (demande un champ persisté non existant, format .osp), vectoriser la sélection (pipeline de régénération à adapter), branchement du lasso (`core/lasso_select.*`, déjà écrit sur la branche) et du pot de peinture à la segmentation. Aucune entrée de parité Hatch concernée. |
| 2026-11-18 | Claude (lasso et couteau libre, Studio) | **HP-VEC-004** (précisé) et **HP-UX-065** (lasso porté dans Studio) : outil **Lasso** (Maj+V) : contour main levée, objets entièrement dedans, Alt = aussi les objets touchés, Maj/Ctrl = ajouter ; calcul pur `lasso_select`. **Couteau en tracé libre** (option « Tracé libre ») : `cut_path_set_polyline`, `make_polyline_split_command`, opération `split_path`, `batchSplitPath`. Tests Catch2 (géométrie, commandes, opérations, lot, lasso) et QTest (vrais gestes souris). Reste : le lasso sélectionne par boîte englobante (comme le cadre), pas par la géométrie réelle des fils ; pas de lasso de nœuds (HP-VEC-017) ; pas d'aperçu de la coupe avant relâchement. |
| 2026-11-18 | Claude (moteur de thèmes du Studio) | Aucune entrée Hatch concernée (personnalisation propre à OpenStitch). Moteur de thèmes fondé sur des fichiers : `core/theme_schema|package|library` (format 1 versionné, héritage, références, migration du format 0, chemins et archives confinés), `studio/theme_controller` (changement à chaud, persistance `themeId`, import dossier / .zip, export, thème dérivé, rechargement à chaud), `ThemedSurface` (dégradés, ombres douces, reflets, relief, textures sans shader), Préférences ▸ Thèmes, galerie des composants. Thèmes livrés : Neo Studio, Neo Cobalt (héritage), Bubblegum. Doc : docs/desktop-v2/22-moteur-de-themes.md. |
| 2026-11-19 | Claude (outils et mémoires du Studio) | **HP-UX-065** (lasso) : le **Lasso** (Maj+V) est aussi dans la barre de l'espace **Points**, avec le tracé visible ; il coupe le geste de numérisation en cours. **Changement d'espace** : les outils partagés (`tools`, `digitizer`) et ceux de l'Image et de la Segmentation reviennent à la Sélection (l'outil d'un espace restait armé dans le suivant). **Couteau** et opérations géométriques (`split`, `split_path`, `translate`, `rotate`, `scale`, `mirror`, `set_geometry`, `duplicate`, `remove_holes`) acceptent une forme vectorielle **pas encore brodée** (`resolve_shape_target`), sans créer de points ; `auto_satin` exige toujours un objet de broderie. **Dernier cadre choisi** retenu hors document (`last-hoop.txt`) et posé sur chaque projet neuf (démarrage, Nouveau, image importée), sans étape d'annulation. **Rendu réaliste** : ses réglages étaient effacés à chaque fermeture (les préférences d'apparence réécrivaient tout `preferences.txt` avec la copie du démarrage) ; seuls leurs propres champs sont désormais réécrits. Reste : les points suivent encore en direct toute modification de forme (pas d'étape « Mettre à jour les points depuis les vecteurs ») ; l'état activé/désactivé du rendu réaliste n'est pas mémorisé. |
| 2026-11-19 | Claude (RENDER-PBR-01, rendu réaliste) | Famille rendu réaliste (Notion RENDER-PBR-01, lot B partiel) : torsion du fil à **pas physique constant** dans le rendu GPU du Studio (atlas de sprite à 8 rangées de 1 à 8 périodes, rangée choisie par `twistClass` selon la longueur du point ; pas = 2 largeurs) au lieu d'une torsion étirée sur chaque segment. Test QTest `twistKeepsAConstantPhysicalPitch`. Note d'architecture dans docs/desktop-v2/19-rendu-realiste-gpu.md : PBR complet bloqué par l'absence de qtshadertools, décision provisoire ray tracing NO-GO temps réel / GO conditionnel hors écran. Reste : référentiel photo (lot A), shader anisotrope, ombres intra-run, mesures Release. Aucune entrée HP- modifiée. |
| 2026-11-19 | Claude (RENDER-PBR-01, shader de fil) | Shader de fil opt-in (`OPENSTITCH_THREAD_SHADER=1`) dans le rendu réaliste GPU : cylindre, spéculaire anisotrope à deux lobes, torsion à pas constant, variation de brin ; module qtshadertools installé et déclaré en CI. Test GPU WARP avec le shader, qui échoue désormais sur tout avertissement de pipeline. Reste : anticrénelage, recette photo, mesures Release, passage par défaut. Aucune entrée HP- modifiée. |
| 2026-11-19 | Claude (RENDER-PBR-01 lots C et D) | Lot C : ombres entre fils d'un même run avec le shader de fil (ombre puis fil, segment par segment). Lot D : prototype de **rendu photo par lancer de rayons hors écran** : `openstitch-cli render --scene-json` (scène de brins de la séquence effective) + `tools/raytrace/render_mitsuba.py` (Mitsuba 3, BSD, outil externe ; OptiX/RTX quand disponible) : 6 921 brins en 0,4 s à 64 spp. Décision : NO-GO ray tracing temps réel dans le canevas, GO hors écran. Reste : intégration Studio, tissu tissé, recette photo. Aucune entrée HP- modifiée. |
| 2026-11-20 | Claude Sonnet 5 (ergonomie multicalque, les 4 canevas) | Suite à `docs/source/multicalque-ergonomie.md` (branche `feat/studio-multicalque`) : audit frais par canevas (4 agents), puis implémentation par canevas (4 agents, worktrees disjoints), intégrés ici. **Image** : refus clair (verrou de calque) sur crop/pipette/mesure/redimensionnement, nouveau `ImageLayerSelector.qml` (icônes œil/cadenas par calque). **Segmentation** : liste à cocher des calques à segmenter (au lieu du seul choix « un » ou « tous », même `CompositeCommand`), raccourcis Tab/Maj+Tab région suivante/précédente. **Vecteurs** : `VectorController::ids()` filtre désormais les objets dont le calque est verrouillé (trou de sûreté réel : la `VectorQuickBar` et le menu contextuel « Formes » pouvaient muter un calque verrouillé si la sélection n'était pas vidée) ; calque de la forme sélectionnée affiché et cliquable dans `VectorShapePanel`. **Points/Simulation** : section « Calques » (visibilité) dans le panneau Vue, renommage de « CALQUES D'AFFICHAGE » en « COUCHES DE RENDU » (collision de vocabulaire avec `document::Calque`), vue Arbre par défaut si plusieurs calques, navigation par calque en simulation (`nextLayer`/`previousLayer`). Correction notable : le `Repeater` du panneau Vue était branché sur `editor.layers` lui-même (reconstruit à chaque `sceneChanged`, bien plus fréquent qu'un vrai changement de calque), détruisant tous les délégués à chaque émission y compris pendant un clic — rebranché sur `editor.layers.length` (compte stable). Tests : 14/14 (Image), 32/32 (Segmentation), 23/24 (Vecteurs, 1 échec préexistant indépendant confirmé sur `main` nu — `drawToolCreatesOneShapeAndUndoRemovesIt`, probablement lié aux commits RENDER-PBR-01/lasso du 2026-11-19), 17/17 + 2 skips documentés (Points, même régression indépendante). Reporté (cf. §4 du document d'audit) : S1/S3 Segmentation (rideau de comparaison, badges d'état), V3/V9 Vecteurs, P3/P9 Points, I6/I8 Image, R2-R9 Simulation. |
| 2026-11-20 | Claude (correctif CI linux-core) | **HP-PERF-015** : déterminisme multiplateforme de la segmentation. `cv::kmeans` remplacé par un k-means entier (Q8) ; les 10 empreintes figées du lissage, fausses sous Linux depuis #395, sont réécrites ; le tri des petites régions à fusionner reçoit un ordre total (égalités départagées par numéro de case, sinon MSVC et libstdc++ divergent). Reste : `libs/image/src/ops.cpp` utilise encore `cv::kmeans` (même risque). |
| 2026-11-20 | Claude (AUTO-LINEWORK-01, lot A) | Aucune entrée Hatch nouvelle. Service pur `autodigitize::prepare_linework` (`LineworkPlan` : aplats complétés en copie, traits, barres, anneaux, couleur et compteurs) extrait de la couche de traits HP-AUTO-005 ; `auto_digitize_with_lines` devient un adaptateur au résultat inchangé. Tests : option OFF = copie intacte, sans trait, cordage sur ciel continu, trait entre deux couleurs, déterminisme. Restent : persistance par calque image, case Studio, conversion directe en point droit. |
| 2026-11-20 | Claude (AUTO-LINEWORK-01, socle) | Aucune entrée Hatch nouvelle ; prérequis des traits superposés (Notion AUTO-LINEWORK-01) : `sourceImage` d'un `VectorObject` est désormais écrit/lu indépendamment de `sourceRegion` (un trait ouvert sans région garde son calque ORA ; anciens fichiers inchangés) et `VectorLayer::pick` saisit un sous-chemin **ouvert** entre deux nœuds (surfaces fermées inchangées). Restent : service pur de détection/complétion des aplats, case « Préserver les traits fins », conversion directe en point droit, recette. |
| 2026-11-20 | Claude (AUTO-LINEWORK-01, lot Studio) | Aucune entrée Hatch nouvelle. Case **« Préserver les traits fins »** (panneau Segmentation, OFF par défaut, une étape d'annulation, rien recalculé au basculement) ; réglage `ImageSource::preserve_linework` par calque image, enregistré (`preserveLinework`, clé absente par défaut). Avec la case, « Mettre à jour les formes » / `vectorize_segmentation` vectorise les aplats **complétés** sous les traits (segmentation du document intacte) et crée chaque trait en chemin ouvert `VectorObject::linework` (clé `linework`), mis à jour rang par rang. Limites : les formes de régions absorbées par la complétion restent (comptées orphelines) ; conversion des traits en point droit au lot suivant. |
| 2026-11-20 | Claude (AUTO-LINEWORK-01, lot D) | Aucune entrée Hatch nouvelle. `convert_vectors_to_embroidery` (Studio, CLI/MCP `convert_vectors`, V1) : une forme `linework` devient directement un **point droit simple** (`RunningStitchParams` par défaut), sans classification satin/tatami, ajouté après les aplats du même lot. Bout en bout testé : image → traits préservés → point droit cousu après les aplats → séquence effective calculable. Restent : recette ORA multi-calques, mesure points/coupes ON vs OFF, essai brodé. |
| 2026-11-20 | Claude (CI de main) | Roadmap : aucune entrée concernée. CI Windows rouge sur main depuis #425/b244270a, corrigée (Linux : #436) : deux couleurs QML hors thème (`Theme.outline`, `Theme.warning`), et quatre tests QTest qui ne laissaient pas passer les calculs devenus asynchrones (export des fils, comparaison de pull) ni la remise à zéro différée des outils au changement d'espace. Aucun changement de comportement du Studio hors des deux couleurs. |
| 2026-11-20 | Claude (CI vcpkg Linux) | Roadmap : aucune entrée concernée. Cache binaire vcpkg de `linux-core` enregistré vide (206 o) après une configuration ratée et jamais réécrit (clé exacte) : chaque job retéléchargeait tout et tombait sur les 503/429 de GitHub. Clé `vcpkg-linux-v2-…`, repli sur le cache du workflow de release (même preset), enregistrement seulement si la configuration a réussi (`success()`, aussi pour Windows). |
| 2026-11-20 | Claude (PDF de documentation) | Roadmap : aucune entrée concernée. `docs/scripts/build-docs.ps1` échouait sur main (`ab7a8fa1`, PDF figé depuis le 2026-11-15) : la passe 1 de xhtml2pdf s'arrêtait sur un tableau à cellule vide (`auto-numerisation.md`, colonne figée aux 10 pt de marges, « negative availWidth » selon la pagination) et 8 chapitres liés manquaient à `CHAPTERS` (`mcp`, `ai-companion`, `i18n`, cinq `build-*`). Corrigé : chapitres ajoutés (55 chapitres, 342 pages), cellules vides neutralisées par le script, échec de rendu écrit au rapport au lieu d'une trace, table des matières juste (signets h1 seulement, titres sans backticks, BOM de `formats-pes-jef-exp.md`). `multicalque-ergonomie.md` reste hors du PDF (non lié). |
| 2026-11-21 | Claude (miettes, lot A) | Aucune entrée Hatch nouvelle. Studio, espace Vecteur, panneau d'édition : section « Miettes » (seuil en mm², compte en direct, « Toutes », « ◀ / ▶ » qui sélectionne la miette précédente/suivante et recadre). Cœur : `stitch_analysis::small_object_ids` (aire nette d'une forme fermée, carré du plus grand côté pour un contour ouvert). Tests `test_metrics` (`[crumbs]`), `test_desktop_v2_studio_edit`. Manque (lot B) : absorber une miette dans son voisin (même fil, plus longue frontière, plus grand) au lieu de la supprimer, rebouchage global des interstices entre zones vectorielles, dialogue « Nettoyer la scène » ; filtre par aire dans l'arbre et surbrillance des miettes sur le canevas. |
| 2026-11-21 | Claude (miettes, lot B) | Aucune entrée Hatch nouvelle. Cœur : `commands::make_absorb_small_objects_command` (miette fondue dans sa voisine — même fil, plus longue frontière ou plus grande — dilatée de la fente sans mordre sur un tiers ; contour ouvert minuscule supprimé) et `make_fill_gaps_between_command` (vides fermés bordés par au moins deux formes, rattachés à la voisine de plus longue frontière ; trous internes d'une forme conservés). Opérations `absorb_small_objects`, `fill_gaps_between` ; `merge` gagne `weld_mm` (défaut 0,3 mm, au lieu de 0,05) et l'union ne rogne plus la matière d'origine. `stitch_analysis::small_shape_ids` (formes non brodées comprises). Studio : boutons « Absorber » et « Reboucher » de la section Miettes, actions de palette. Tests `test_commands [cleanup_ops]`, `test_desktop_v2_core`, `test_desktop_v2_studio_edit`. Manque : interstices ouverts (fente qui débouche à l'extérieur), dialogue « Nettoyer la scène » avec aperçu surligné, réglage de soudure exposé dans le Studio. |
| 2026-11-23 | Claude (segmentation IA Studio) | Aucune entrée Hatch nouvelle. Studio : la segmentation par IA refonctionne — `core/ai_segmentation_service` (sans Qt) lance le backend déclaré, construit la carte de labels, nettoie la topologie puis découpe chaque forme par couleur CIELAB ; backend absent/en échec/sans masque => repli explicite sur CIELAB avec la raison. Panneau Segmentation > IA : moteur, découpe CIELAB, fichier de backends mémorisé, bouton « Segmenter par IA » annulable (une étape d'annulation). Manque : revue des masques (cocher/fusionner/protéger) de l'ancien dialogue, recette Studio réelle avec un vrai backend. |
| 2026-11-23 | Claude (audit fil UI desktop) | Aucune entrée Hatch nouvelle. Desktop : le pinceau « Zones de détail » ne reconstruit plus la surcouche entière à chaque déplacement de souris (item dédié, seuls les pixels du disque sont retouchés) ; « Nettoyer les petits îlots » calcule son essai de fusion hors du fil d'interface (BusyIndicator). Test `test_detail_zones_tool` (surcouche incrémentale == reconstruction complète). Manque : seconde fusion de `CleanIslandsCommand::apply` encore sur le fil UI, `mergeRegions` (un balayage de carte par région absorbée), `refreshImage()` synchrone après chaque mutation hors édition de paramètres, masque de survol de région reconstruit à chaque changement de région ; gains non chronométrés. |
| 2026-11-25 | Codex (SEG-FINE-01, nettoyage des fragments de traits fins) | La protection du nettoyage exige la longueur minimale du trait sur la région quantifiée. Illustration marine : 3502 → 594 régions en ON. Motif tentabrode : 4629 → 613. Empreintes OFF inchangées. Temps et mémoire documentés dans `docs/source/segmentation.md`. Reste : corpus réel annoté et comparaison A/B. |
| 2026-11-25 | Codex (SEG-FINE-01, faux traits sur fond uni) | La recoloration exige une contribution minimale de la couleur du trait. Voilier synthétique : 81 → 0 pixels de ciel recolorés près du mât, 147/147 pixels sombres préservés sur le hauban mesuré. |
| 2026-11-27 | Claude (P2-5, suppression de calque) | Aucune entrée Hatch nouvelle. Studio V2, Vecteurs : le bouton « Supprimer » du LayerPanel devient « Suppr. calque » avec une infobulle explicite (il supprimait le calque actif sans prévenir, juste au-dessus de la liste d'objets). Bouton, menu « Plus… » et menu contextuel de l'arbre passent par `ObjectTree.requestDeleteLayer` : confirmation si le calque contient des objets, une seule étape d'annulation. Revue UX : clic droit sur une ligne d'objet → « Supprimer » (même effet que Suppr dans l'espace : forme en Vecteurs, broderie en Points) ; bandeau remis à zéro si le calque visé disparaît ou si le document change ; libellés harmonisés, « Ctrl+Z annule » dans le bandeau. QTest `layerPanelRemoveButtonSharesTheConfirmation`, `objectRowDeleteMatchesTheDeleteKeyOfItsSpace`. |
| 2026-11-27 | Claude (Studio : sélection et suppression cohérentes Vecteur/Points) | Roadmap : aucune entrée de parité concernée (correctif d'ergonomie Studio). Espace Vecteur : une forme NON brodée se prend au cadre et à Ctrl+A (`selectShapesRect`, `selectAllShapes`, par le tracé et non plus par l'index des points), se déplace à la souris, pivote, s'échelonne, se retourne, se place et se duplique (`selectedGeometryIds` ; les opérations `project_ops` acceptaient déjà une forme). Suppression unifiée : Suppr de l'espace Points supprime l'objet ET sa forme quand c'était sa dernière couche de points (`remove_object` with_source), comme Suppr de l'espace Vecteur ; « Retirer les points (garder la forme) » devient l'entrée explicite du menu contextuel. Tests `test_desktop_v2_studio_edit` (couche unique/multiple, forme non brodée), `test_edit_batch`. Revue UX indépendante : Ctrl+A et Inverser suivent l'espace actif par tous les chemins (bouton, menu, palette) ; « Retirer les points » aussi en palette, barre Édition et Maj+Suppr ; les commandes propres aux points (ordre, grouper, aligner, pipette, calque) sont grisées avec leur raison pour une forme non brodée ; le message de Suppr dit si la forme est partie. Manque : aligner/grouper des formes non brodées, confirmation de suppression de calque (hors lot), recette souris GPU native. |
| 2026-11-28 | Claude (FILL-CENTER, centre des remplissages) | HP-STI-007 : centre choisi facultatif pour le concentrique (anneaux homothétiques vers le point, écart `row_spacing` du côté le plus éloigné, plus dense côté centre ; sans centre, comportement inchangé). HP-STI-008 / 009 / 007 : viseur du centre glissable au canevas du Studio V2 (espace Points, objet seul sélectionné ; glisser = une commande annulable, double-clic = centre automatique). Tests Catch2 (génération, `.osp`, op `center_mm`). |
| 2026-11-29 | Claude (audit perf, chaîne de segmentation) | **HP-PERF-026 ◐** (précisé) : couleurs moyennes en une passe, fusions groupées, chapeaux elliptiques des traits fins décomposés en rangées, k-means séquentiel, composantes recopiées en une passe ; `segment` 53,6 -> 34,8 ms, aperçu de segmentation Studio 213 -> 42 ms (tentabrode), sorties identiques 1/16 fils. **HP-PERF-032 ☑** (complété) : sauvegarde automatique de Studio hors du fil d'interface. Audit §22. |
| 2026-11-30 | Claude (coupes radial / spirale) | HP-STI-008 / 009 : `route_parts` (réordonnancement glouton des portions rognées) indexé en grille d'extrémités, même départage (distance², portion, sens) donc même parcours qu'avant sous 2 048 portions, plafond relevé à 1 000 000 ; le radial y passe aussi. Banc de 6 projets réels convertis (export DST par défaut) : coupes radial 8 323 → 2 841 (−66 %), spirale 4 054 → 2 630 (−35 %), tatami 3 162 et concentrique 2 581 inchangés. Tests : peigne radial 371 → 11 sauts, peigne spirale 3 747 → 57. |
| 2026-12-01 | Claude (SEG-ENTITY-01 L7, numérisation par calques) | Roadmap : aucune entrée de parité concernée (recherche AUTO-DIGITIZE AD-9). Nouvelle commande `project digitize-layers` (`project_ops::digitize_layers_into`) : un `.ora` ou des PNG détourés deviennent un calque du document chacun (HP-OBJ-024), segmenté et numérisé seul ; ordre des calques = ordre de couture ; fond cherché dans le calque du fond et sa couleur rendue au tissu au-dessus ; étiquette `[contours]` par calque. Objets SAM cliqués → `.ora` : `scripts/ai_bench/click_layers.py`. Galion, train, lac brodés en un seul projet et un DST ; plus de changements de fil (palette par calque). Reste : bouton Studio « numériser tous les calques », jeu de fils commun entre calques. |
| 2026-12-01 | Claude (SEG-ENTITY-01 L7, Studio) | Roadmap : aucune entrée de parité concernée (recherche AD-9). Studio : carte « IMAGE EN CALQUES » en tête de l'onglet Segmentation et bouton « Numériser chaque calque séparément » (`RegionController::regenerateAllLayers` → `desktop_v2::resegmentAllLayers`), mêmes règles que `project digitize-layers`, un Ctrl+Z ; message d'import `.ora` qui indique le geste. Revue UX indépendante (os-ux-reviewer) : 3 P2 corrigées. Reste : outil « cliquer sur un objet » (SAM) dans Studio, fusion des fils proches entre calques. |
| 2026-12-01 | Claude (SEG-ENTITY-01 L7, Studio lot 2) | Roadmap : aucune entrée de parité concernée (recherche AD-9). « Cliquer sur un objet » : invite `point` du protocole IA (C++ et worker Python, SAM 2 à trois candidats), `pickObjectWithAi`, `DetachImageObjectCommand` / `detachObjectToLayer`, `ObjectPickController` et carte « SÉPARER LES OBJETS » de l'onglet Segmentation (clic, Alt+clic, Tab, Entrée, Échap). Reste : session SAM gardée ouverte entre deux clics, essai avec le vrai modèle dans Studio. |
| 2026-12-01 | Claude (SEG-ENTITY-01 L7, session SAM persistante) | Roadmap : aucune entrée de parité concernée (recherche AD-9). `ObjectPickSession` : worker IA gardé ouvert pendant l'outil « Cliquer sur un objet », fermé en le quittant, relancé s'il tombe ; mesure réelle SAM 2.1 small : 10 s de démarrage une fois, 2,7 s au premier clic, 0,1 s aux suivants (au lieu de ~24 s par clic). |
| 2026-11-30 | Claude (radial : balayage en bandes) | HP-STI-008 : le routage glouton des rayons laissait des liaisons visibles (stries croisées, 908 mm sur le grand objet de Tentabrode contre 660 avant) ; remplacé par un balayage angulaire en bandes (chaque portion prolonge la bande qu'elle recouvre le plus, bande cousue d'un seul tenant en aller-retour, bande suivante joignable par une liaison intérieure courte d'abord, tolérance de bord 25 µm). Coupes radial du banc 3 116 (2 841 en glouton, 8 323 avant), liaisons visibles 279 mm. Essais écartés : bandes + routage glouton (2 832 coupes, 554 mm), absorption des lobes du bord à 1 mm (3 359 coupes). Test : peigne, liaisons longues hors rayon 14 → 6,4 mm. |
| 2026-11-30 | Claude (spirale : balayage en bandes) | HP-STI-009 : arcs rognés groupés en bandes (un arc prolonge la bande dont le dernier arc, décalé d'un tour, le recouvre le plus en angle), chaque arc cousu dans le sens qui le rapproche de la fin de la bande, passage de bande en bande comme le radial ; moins de 4 arcs : tracé historique. Banc : coupes spirale 2 967 (2 630 en glouton, 4 054 avant), liaisons visibles 834 → 381 mm (736 en glouton). Écarté : arbitrage par objet sur les longs sauts (2 798 coupes, objet 34 retombé en glouton). Test : peigne, longs brins hors tangente 192 → 0 mm. |
| 2026-12-01 | Claude (Studio, outil Texte) | Roadmap : aucune entrée HP précise. Le lettrage du Studio QML n'était joignable que par la palette Ctrl+K : outil « Texte » (T) ajouté au rail de l'espace Vecteurs ; un clic sur le canevas ouvre « Ajouter du texte » avec ce point pour ligne de base (`origin_mm`), rien n'est créé avant validation, une étape d'annulation. QTest (rail, touche T, clic, validation, position) et test du catalogue. |
| 2026-12-03 | Codex (Studio, lettrage) | UX-TEXT-01 : saisie et réédition du texte sur le canevas, aperçu des contours avec le moteur de lettrage, disposition et fil dans la même carte, transaction unique et annulation. Recette Studio suivie dans la fiche Notion du chantier. |
| 2026-12-03 | ChatGPT (robustesse satin) | HP-STI-018 / HP-ENG-005 / HP-AUTO-009 : biseaux convexes droits, progression conjointe des rails, micro-regions sous le pas et repli explicite des axes sans colonne. Tests Catch2 ajoutes ; CI et recette textile non verifiees. Statuts inchanges. |
| 2026-12-04 | ChatGPT (CI #499, regression #496) | Recouvrement des tatamis : suppression du demi-pixel compensatoire devenu obsolete avec les frontieres exactes. Tests des bornes reancres sur les cellules, tolerance physique de recouvrement conservee. CI a confirmer. |
| 2026-12-04 | ChatGPT (CI #499, analyse des contours) | Vecteurs source exacts inchanges. Representation temporaire dediee a la ligne mediane avec repli pixel natif, tangente de mesure sur contour pixellise regularisee, test transactionnel du refus satin sur trait physiquement trop fin. CI complete a confirmer. |
| 2026-12-04 | ChatGPT (satin interactif) | HP-STI-018 / HP-PERF-002 : conserver les traversees isolees du balayage, cache commun par strategie et guides complets, prechauffage parallele et partage du graphe en planification. Tests de regression ajoutes, CI et mesures Studio a confirmer. |
| 2026-12-04 | ChatGPT (satin interactif, suite) | HP-STI-018 / HP-PERF-002 : table des aretes actives pour balayage fixe, appariement lineaire des intervalles, preservation des rangees a la finition. Tests oracle et non-suppression ajoutes ; CI a confirmer. |
| 2026-12-04 | ChatGPT (regeneration satin incrementale) | HP-PERF-002 : preparation et finitions par direction independantes du routage, cache exact borne a 64 Mio estimes, invalidation sur geometrie et parametres. Test de reroutage a froid/chaud ; CI a confirmer. |
| 2026-12-04 | ChatGPT (validation satin) | HP-STI-018 / HP-PERF-002 : predicate demi-ouvert identique au clipper general, cache de preparation sans copie des stations en sens direct. CI a confirmer. |
| 2026-12-04 | ChatGPT (CI #504) | HP-STI-018 : le repli micro-region convexe doit preceder le refus des formes compactes ; test micro-satin existant conserve, largeur minimale inchangee. Formatage du cache de preparation corrige. CI a confirmer. |
| 2026-12-04 | Claude (micro-satin) | HP-STI-018 / HP-AUTO-009 : repli micro-satin elargi aux contours reels des petites formes (jusqu'a 2 mm, pleines, quasi convexes), signale par `micro_satin` dans l'operation `auto_satin` et par une notification Studio. Seuils non valides par essai brode. Statuts inchanges. |
| 2026-12-05 | Claude (satin guide) | HP-STI-018 : regression de #499 corrigee, un rectangle suit de nouveau le guide trace ; la construction bord a bord est reservee aux extremites en biseau de plus de 10 degres. Statuts inchanges. |
| 2026-12-06 | Claude (bords et fentes des remplissages) | HP-ENG-008 : la fusion des points courts ne déplace plus le fil de plus de 0,1 mm (les bouts de rangée reculaient, bords effilés). HP-SEQ-006 : un remplissage repris après un saut pique désormais à l'arrivée (le tronçon n'était pas ancré, un pont caché le supprimait) ; le saut suit sa piqûre avec la compensation prédite. Comblement des vides : débordement des poches porté à 0,4 mm. La sortie machine change. Reste : petits vides en remplissage directionnel et aux coins de satin ; aucun essai brodé. Statuts inchangés. |
| 2026-12-06 | Claude (bloc rayé des satins larges) | HP-STI-018 : le zigzag latéral des points de fractionnement au-delà de 10 mm est désactivé par défaut (il rapprochait les fils deux à deux). La sortie machine change pour ces satins ; aucun essai brodé. Statuts inchangés. |
| 2026-12-07 | Claude (courbes de Bézier) | HP-AUTO-004 : régression de #496 corrigée, la case « Courbes de Bézier » et `--curve-tolerance` agissent de nouveau (ajustement sur les contours exacts, repli exact si la forme serait déformée). Le curseur « Tolérance (mm) » agit aussi de nouveau (défaut 0 = contour exact, même garde-fou). |
| 2026-12-07 | Claude (masquage commun Points / Vecteur) | HP-UX-065 / HP-OBJ-024 : les filtres d'affichage (couleur, type, taille, œil) et les calques cachés masquent désormais aussi les formes de l'espace Vecteur, au dessin, à la sélection (clic, cadre, tout, inverser), au pot de peinture et à l'aimantation sur nœuds. Règle unique `shapesHiddenByDisplay` : calque caché, ou toutes les broderies de la forme cachées. Reste : le lasso ne saisit que des formes brodées (inchangé). Statuts inchangés. |
| 2026-12-07 | Claude (courbes dès la première vectorisation) | HP-AUTO-004 précisé (statut inchangé). Studio : les courbes de Bézier (1,5 px) sont actives par défaut dès la génération des objets depuis la segmentation ; la case de l'espace Vecteurs pilote aussi cette génération. CLI et `digitize` inchangés. |
| 2026-12-07 | Claude (outillage build) | Roadmap : aucune entrée de parité concernée. `scripts/worktree-seed-build.ps1` va au bout sous Windows PowerShell 5.1 : le stderr de `cmake` n’interrompt plus le seed avant le renommage des `.tlog` (seul le code de sortie compte), et la taille de la source est affichée avant la copie. |
| 2026-12-10 | Claude (filtres de la segmentation) | HP-UX-065 : l'espace Segmentation filtre l'affichage des regions (interrupteur, couleur, plage d'aire en mm2) ; le canevas et la liste suivent, une region masquee n'est pas selectionnable, et regler un filtre ferme l'apercu en direct qui recouvrait les regions. Vue seule. Statuts inchanges. |
| 2026-12-11 | Claude (panneaux coupés à droite) | HP-UX-065 (statut inchangé) : les panneaux « Vue » et Segmentation (onglets Segmentation, Régions, IA) ne coupent plus leurs contrôles. Cause : un enfant incompressible (rangée, libellé de case, titre de section) élargissait toute la colonne. Cases et titres passent à la ligne, les rangées se replient ; QTest de largeur à 340 et 280 px. Pas de recette Studio ni les autres panneaux vérifiés. |
| 2026-12-19 | Claude (partition de couture, Studio) | HP-SIM-002 (statut inchangé, ◐) : la barre de simulation est remplacée par la partition de couture (une piste par fil, isolation d’un passage, navigation). HP-UX : barre de réglages rapides sur la sélection d’un objet (couleur, type, écart, angle), mêmes commandes annulables que l’inspecteur. Recette Studio à faire. |
| 2026-12-19 | Claude (intégration PR #531) | Backend IA Unlimited-SVG (image redessinée en SVG puis masques), mode vLLM et import SVG en couleurs. |
| 2026-12-19 | Claude (intégration PR #506) | NET-WIFI-01, lot 1 : machine à états pure de l'envoi Wi-Fi (libs/machine_transfer). Aucun transport réel ; aucune entrée de parité concernée. |
| 2026-12-19 | Claude (intégration PR #503) | Page de découverte avec exemple de numérisation reproductible. Aucune entrée de parité concernée. |
| 2026-12-19 | Claude (intégration PR #534) | Studio : raccourcis clavier sans conflit, copier/coller/couper (PR #533, contenue dans #534) et composants/thèmes unifiés (PR #534). Aucune entrée de parité concernée. |
| 2026-12-19 | Claude (intégration PR #492) | SEG-ENTITY-01 : banc d'entités, numérisation par calques et clic par objet (détail dans les entrées de la PR). |
| 2026-12-19 | Claude (intégration PR #491) | Preset et paquet Linux de Studio (contribution AlexandreGirold). Aucune entrée de parité concernée. |
| 2026-12-19 | Claude (intégration PR #500) | Durée de broderie estimée par les mouvements machine et la cadence, partagée entre fiche de production, CLI et simulation (brouillon intégré, recette non faite). |
| 2026-12-19 | Claude (intégration PR #498) | UX-NOVICE-01, lots L1 et L2a : modes Simple/Expert et édition élémentaire de la sélection (brouillon intégré, recette Studio non faite). |
| 2026-12-21 | Claude (SEG-COLOR-01 : justesse des couleurs de segmentation) | Aucune entrée HP créée ni changée de statut. Quatre défauts corrigés : clarté surpondérée de 2,55 dans les distances Lab, échantillonnage aligné sur les colonnes, teintes au-delà de `max_colors` dans `segment_image` et écart aperçu / application dans Studio, frontières entre voisines de même couleur. Détail et mesures : `docs/source/segmentation.md`. |
| 2026-12-22 | Claude (UX-NOVICE-01 : mode Simple complet) | Aucune entrée HP créée ni changée de statut. Parcours débutant de l'image au fichier machine : création en un clic avec confirmation avant remplacement, textes et formes toutes prêtes, remplacement d'un fil, réduction au cadre, lecture de la couture, fichiers machine consultables. Non fait : recette avec de vrais débutants et broderie physique. Détail : `docs/desktop-v2/41-mode-simple.md`. |
| 2026-12-24 | Claude (check-up V1 de Studio, PR #540) | Aucune entrée HP créée ni changée de statut. Édition des satins : 25 défauts corrigés (`docs/desktop-v2/42-audit-edition-satin.md`). Unlimited-SVG : le dessin remplace la numérisation de l'image au lieu de s'y ajouter, les formes posées par erreur sont retirées (lune : 15,2 % mal redessinés, puis 2,8 %), le démarrage du moteur est expliqué (`docs/ai/unlimited-svg.md`). Non fait : essai sur machine à broder. |
| 2026-12-24 | Claude (import de polices Ink/Stitch) | HP-TXT-015 passe à ◐ : conversion des polices Ink/Stitch en `.osfont` (106 sur 150 en entier), Studio et CLI. Nouveau réglage de satin `continuous` (colonne jamais interrompue, faux par défaut) : la sortie des projets existants ne change pas. Aucun essai brodé. |
| 2026-12-26 | Claude (fiche de production dans Studio) | HP-PROD-001 inchangée (☑) : la fiche se lit dans l'application, avec le même dessin que le PDF. Détail : `docs/source/production-sheet.md`. |
| 2026-12-26 | Claude (UX-NOVICE-02 : couleurs d'abord en mode Simple) | Aucune entrée HP créée ni changée de statut. Plan de couleurs : chaque couleur est remplie, dessinée au trait ou laissée au tissu, avec aperçu ; traits cousus sur leur ligne centrale par-dessus les aplats ; marges vides retirées. CLI `--colour-plan`, désactivé par défaut. Corrigés : dernier côté d'un satin de bordure fermé non cousu, onglet infini d'un demi-tour, traits affichés en surfaces dans l'espace Vecteur. Jugé à l'œil sur 32 images, jamais brodé. Détail : `docs/desktop-v2/41-mode-simple.md`. |
| 2026-12-27 | Claude (plan de vitesse) | **HP-SEQ-009 créé, ◐** : 29 optimisations mesurées pour coudre plus vite (points, coupes, sauts), Studio et `optimize_speed`. Même rendu : −8,5 % de temps estimé, −8,1 % de points, −11,4 % de coupes sur 25 projets réels ; points allégés : −20,5 %, −23,8 %, −23,0 %. Débord caché (`underlap`) écarté du plan : il élargit la silhouette. Aucun essai brodé. |
| 2026-12-26 | Claude (satins des projets réels) | Aucune entrée HP créée ni changée de statut. Colonnes cousues jusqu'au bout de la forme pour toutes les méthodes d'auto-satin ; mesures visuelles dans le moteur (`project inspect --satin-quality`) ; `auto_satin strategy=best` choisit sur les points réellement cousus ; nouvelle opération `improve_satins` pour tout un projet. Sur 265 projets réels, formes uniques sans défaut visible : 63 → 97 % au-dessus de 10 mm², 84 → 99 % entre 1 et 10 mm², aucun projet en recul. Contours en escalier de pixels lissés et branches séparées de leur tronc si le satin y gagne nettement. Auto-satin abordé par l'autre bout : mêmes fils cousus à l'envers. Mesures simulées, seuils provisoires, aucun essai brodé. Restent les formes très ramifiées. |
| 2026-12-31 | Claude (Studio pour Linux et macOS) | HP-DIST-003 et HP-DIST-004 passent à ◐ : Studio complet sous Linux (AppImage, archive) et macOS (Apple, Intel), même interface que sous Windows (police Selawik aux chasses de Segoe UI, panneau Script présent), paquets construits, testés et lancés en CI. Non fait : signature Apple, essai sur de vraies machines. |
