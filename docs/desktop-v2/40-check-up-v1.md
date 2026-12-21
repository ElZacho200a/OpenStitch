# Check-up avant la V1 de Studio : rendu visuel et fréquence d'usage des outils

Décembre 2026. Branche `chore/v1-checkup`, partie de `main` (326d6858).

Ce check-up a deux volets :

1. **Rendu.** Captures d'écran de Studio en boucle, à plusieurs tailles de fenêtre, lues image
   par image et confrontées aux fichiers QML. Chaque défaut est corrigé, puis l'écran est capturé
   de nouveau.
2. **Ergonomie.** Chaque outil reçoit une note de 1 à 5 : à quelle fréquence sert-il
   normalement ? La note croise le journal d'usage local (KPI front) avec une estimation
   argumentée. L'emplacement de chaque outil dans l'interface est ensuite confronté à sa note.

## 1. Boucle de captures

Les captures utilisent le mode intégré de Studio
(`openstitch.exe <projet> --open-space … --open-panels … --select-object <id> --screenshot <png>
--window-size LxH`) sur le projet `phare.osp` : 1 563 objets, 256 673 points, 16 fils, motif plus
grand que son cadre. Le journal d'usage est coupé pendant les captures (`OPENSTITCH_USAGE_LOG=0`).

Matrice finale : 19 vues, l'écran vide, les quatre espaces, les panneaux Vue, Fils, Analyse,
Satin guidé, Retouche, Tirage, Corriger, Appliqué et Script, la sélection d'un objet (Points) et
d'une forme (Vecteurs), l'onglet IA, les Préférences et la galerie des composants. Chacune est
capturée à 1000 × 640, 1366 × 768, 1440 × 900 et 1920 × 1080, soit 76 captures, plus 5 vues dans
le thème `abysse` (`build/v1/final`, `build/v1/final-abysse`). L'en-tête a été vérifié en plus à
1560 × 900. Les 81 captures finales n'émettent aucun avertissement QML.

Attention : Studio est une application fenêtrée. Sans `QT_FORCE_STDERR_LOGGING=1`, ses
avertissements QML partent au débogueur et non sur la sortie d'erreur. Les premières passes de ce
check-up comptaient donc zéro avertissement sans pouvoir en voir aucun. Le compteur a été validé
sur une vraie erreur (`ReferenceError` introduite puis corrigée pendant le lot : quatre
avertissements détectés), et c'est la suite de tests Studio qui l'avait d'abord signalée.

### Défauts trouvés et corrigés

| Défaut constaté sur capture | Cause | Correction |
|---|---|---|
| « Enregistrer » coupé au bord droit de l'en-tête (1440 px avec l'avertissement de cadre, 1000 px en Segmentation) ; nom du projet réduit à « ph…sp » | Paliers de largeur trop bas : à 1280 px, l'en-tête dépassait de 55 px ; au palier « large » (1560 px), de 450 px | Palier compact relevé à 1400 px. La marque « OpenStitch » n'apparaît plus qu'en grand écran (le logo reste). Commandes, Préférences, Aide, Panneaux et Historique passent en icônes, avec infobulle. La pastille « ● » remplace la phrase « Modifications non enregistrées ». Ouvrir reste toujours visible. Nouveau test `headerButtonsStayInsideTheHeaderAtEveryWidth` sur 12 largeurs, de 1000 à 1920 px |
| Barre de défilement rose pleine hauteur sur le panneau Image et sur les bobines de l'espace Points | `StudioScrollBar` dessinait piste et poignée même sans rien à faire défiler, en couleur d'accent | Rien n'est dessiné tant que tout le contenu est visible (`size >= 1`). Au repos, la poignée prend une teinte neutre ; l'accent ne revient qu'au survol |
| À 1000 × 640, « Ajuster » de la barre d'outils déborde sur la barre d'état (Points) ou hors de sa carte (Segmentation) | Seul l'espace Vecteurs faisait défiler sa barre d'outils | Nouvelle carte commune `ToolRailCard.qml`, qui fait défiler la barre dans les quatre espaces |
| Espace Vecteurs : bandeau « FORMES VECTORIELLES · n forme(s) » de 34 px, qui passe à la ligne et décale la barre d'outils par rapport aux autres espaces | Bandeau redondant avec l'onglet actif et le panneau | Bandeau retiré. Les actions de calque (au plus 12 clics dans le journal) passent sous « Plus… » |
| Barre Points : Vue, Fils et Analyse réduites à des icônes alors que Satin ou Tirage gardaient leur libellé ; Corriger avec l'icône d'Analyse | Priorité des libellés inversée | Les réglages rares cèdent leur libellé en premier. Corriger reçoit sa propre icône (clé) |
| « Affine r » coupé en deux dans l'Analyse | `StudioCheckBox` coupait les libellés en plein mot (`Text.Wrap`) | Coupure entre les mots seulement (`Text.WordWrap`), et « Affiner » sur une ligne |
| Barre flottante des espaces : « Réaliste Ctrl+Shift+T », « Partition Ctrl+L » | Raccourcis affichés dans le bouton | Raccourcis déplacés dans l'infobulle |
| Liste des objets : « running · forme « Région 872 » » | Identifiant technique affiché tel quel | Nom français du type (« Contour », « Tatami »…) via `stitchTypeLabel`, commun à la liste et à l'inspecteur |
| Barre d'état : « 256673 segments de fil · coordonnées en mm » et « RHI · Direct3D 11 / Qt RHI » | Jargon de rendu affiché à la brodeuse | « 256 673 points · 421,4 × 263,9 mm », au format local. Le moteur de rendu ne s'affiche plus qu'en infobulle |
| Panneau Analyse : « Fil cousu estimé : 0,53 m » pour 256 673 points | Division par 1e9 au lieu de 1e6 (µm → m) | Corrigé : 531,7 m. Le test compare désormais la valeur exacte à `compute_stats` (l'ancien ne vérifiait que `> 0`) |
| Panneau Analyse : « Points : 256673 », « 421.4 × 263.9 mm », alors que la barre d'état affiche « 256 673 » et « 421,4 » | Statistiques non formatées selon la langue | Format local (`QLocale`) pour tous les nombres des statistiques |
| L'affichage des régions couvre la moitié de l'image à 1000 × 640, et un bon quart en 1366 × 768 et 1440 × 900 (Segmentation, onglet IA) | Carte toujours dépliée, pour un usage seulement régulier (`seg.affichage`, note 3) | Carte repliable (chevron), repliée d'office sous 900 px de hauteur utile : dépliée seulement en 1920 × 1080 |
| Tiroirs Corriger, Retouche, Satin guidé, Tirage et Appliqué : carte pleine hauteur, moitié vide, posée sur l'image | `DigitizeHub` ancrait le tiroir en haut et en bas | Le tiroir prend la hauteur de son contenu (`preferredHeight` de chaque panneau), plafonnée à l'espace libre. Le Script garde toute la hauteur |
| Retouche : champs « 0.5 » et « 0 » sans étiquette, point décimal anglais | Exemple en `placeholderText`, masqué dès qu'une valeur est saisie | Étiquettes X et Y visibles, valeur par défaut « 0,5 » (la virgule était déjà acceptée) |
| Tirage : tissu affiché « default » ; « 0 mesure(s), erreur quadratique 0.000 mm » | Identifiants moteur montrés tels quels | « Tissu standard », « Lin », « Tissu stable (toile, jean) » (l'identifiant envoyé au moteur ne change pas) ; « Aucune mesure saisie… », puis « n mesures, écart quadratique moyen x,xxx mm » |
| Barre rapide de sélection (Points) : « ✕ » entre le type et « 0.4 », valeurs sans étiquette | Bouton de fermeture placé dans la première ligne | Fermeture au bord droit ; étiquettes « Écart » et « Angle » |
| Barre rapide Vecteurs : recouvre la barre Réaliste/Vue/Fils (masquée entièrement à 1000 × 640) — VEC-031 | Centrée en haut du canevas, comme la barre de vue ancrée à droite | Se décale à gauche de la barre de vue ; sans place, elle passe dessous. `ViewPanel` publie la taille de sa barre (`toolbarWidth`, `toolbarHeight`) |
| Bande des bobines à 1000 × 640 : barre de défilement horizontale en travers des pastilles | Barre attachée au bas de la liste | Placée sous la liste, dans la marge |
| Analyse : stratégie tronquée « Regrouper les coule… » | Liste déroulante partagée avec « Affiner » et « Calculer » | Liste sur sa propre ligne |
| Préférences : texte des cartes de thème collé au bord ; la bordure du thème actif mord sur « Livré avec le Studio » | Aucune marge intérieure | Marge de 8 px |
| Inspecteur : « RÉGLAGES DE / POINTS » sur deux lignes, « 1 objet(s) » | Titre et compteur se partageaient la largeur | Titre sur une ligne, le compteur s'abrège ; « 1 objet », « n objets » |
| Palette de Segmentation : la couleur n'est qu'un trait de 5 px sous le code hexadécimal | — | Pastille ronde de la couleur avant le code |
| « Cliquez une forme pour voir son origi… » tronqué ; bouton « Origine » sans objet | Phrase trop longue pour la ligne compacte | « Aucune forme sélectionnée ». Le bouton n'apparaît qu'avec une forme sélectionnée |
| Pluriels « (s) » visibles : « 1563 forme(s) vectorielle(s) », « 0 sélectionnée(s) », « 1563 objet(s), 1563 relié(s) », « nœud(s) · morceau(x) », palette, régions masquées ; puis barre d'édition, menu Supprimer, arbre des calques, Corriger, Vue, bobines, barre rapide Vecteurs, thèmes, et messages de Tout sélectionner, Copier, Coller, Dupliquer, Supprimer, Lasso, sélection par fil | — | Vrais accords (0 et 1 au singulier). « Supprimer 0 objet(s) », grisé, devient « Supprimer ». Il reste 103 occurrences de « (s) » ou « (x) » dans `apps/desktop_v2` (dont 14 dans `inspector_controller.cpp` et 7 dans `region_controller.cpp`), dans des messages plus rares |
| Une capture « analyse » prise juste après une capture de Segmentation n'ouvrait pas le panneau | La recette `--open-panels` prenait le premier `viewHub` trouvé ; chaque espace a le sien | Elle prend celui de l'espace actif (`main.cpp`) |
| Écran vide : « Exporter pour la machine… » proposé sans aucun projet | Le bouton ne dépendait que de l'étape | Masqué tant que le document n'a aucun objet brodé ; `lastStepOffersTheMachineExport` le vérifie (le test échoue si l'on retire la condition) |

Chaque défaut a été recapturé après correction. Résultat : en-tête complet, Enregistrer visible,
barres d'outils accessibles, tiroirs à la hauteur de leur contenu, plus aucune barre flottante qui
en recouvre une autre.

### Tests (Release, MSVC, 21 décembre 2026)

- Suite complète (`ctest --preset msvc-release`) : 3 199 tests réussis sur 3 203. Les 4 échecs
  (`cli_errors_prefix`, `cli_info_json`, `cli_digitize_json`, `cli_render_png`) viennent de
  l'encodage de la console : la CLI écrit « écrite » dans la page de code OEM, alors que
  `tests/cli/check_cli.cmake` compare en UTF-8. Ils existent sans ce lot. Avec
  `ENCODING UTF-8` dans l'`execute_process` de ce script (modification en cours, hors de ce
  lot), les 20 tests CLI passent.
- Tests ajoutés : `headerButtonsStayInsideTheHeaderAtEveryWidth`,
  `lastStepOffersTheMachineExport`, longueur de fil exacte dans
  `statisticsAndFidelityOfTheEmbroidery`, et 8 tests Python dans
  `tests/scripts/test_usage_score.py`.
- Deux tests adaptés :
  - `test_studio_warp_bucket` visait le canevas de l'espace Points (`studioCanvas`) pour un
    geste dans l'espace Vecteurs. Il ne fonctionnait que par coïncidence de géométrie, et cette
    coïncidence a disparu avec le retrait du bandeau. Il vise désormais `vectorCanvas`.
  - `test_studio_digitize2` exigeait le libellé « Satin », qui dépend maintenant de la largeur
    de la barre. Il vérifie l'icône et le nom accessible.
- Le test `usageLogRecordsToolsAndActions` échoue si `OPENSTITCH_USAGE_LOG=0` est défini dans
  l'environnement : c'est voulu. Pour les captures, ne couper le journal que dans le processus
  de capture.

### À trancher par l'équipe (non modifié)

- `main.cpp` annonce la version `0.1 experimental` et la description « Prototype Qt Quick /
  canevas GPU OpenStitch ». Ces textes, visibles avec `--version` et `--help`, relèvent de la
  décision de publication.

## 2. Note de fréquence d'usage de chaque outil

### Données

Le journal local (`%LOCALAPPDATA%\OpenStitch\usage`, voir `docs/source/usage-log.md`) couvre du
13 novembre au 19 décembre 2026. Il compte 26 551 événements et 350 séances, dont 230 actives
(au moins 3 gestes). Le rythme est humain. Deux artefacts ont été neutralisés :

- un curseur qu'on fait glisser écrit des dizaines de lignes ;
- un clic sur un outil s'écrit deux fois (clic puis changement d'outil).

Les événements d'un même outil espacés de moins de 2 s comptent donc pour **un geste**.

Limite : le journal ne reflète qu'**un** utilisateur, très orienté segmentation et peu porté sur
l'export. La note observée est donc toujours tempérée par une note attendue, argumentée outil par
outil dans `qa/tool-usage-inventory.csv`.

### Méthode (`scripts/usage_score.py`)

- **Inventaire** (`qa/tool-usage-inventory.csv`) : 118 outils. Pour chacun : ses identifiants dans
  le journal (motifs `type:identifiant`), son emplacement actuel et sa note attendue, avec sa
  justification. 94 % des gestes du journal y sont rattachés. Le reste se compose d'onglets de
  navigation et de dialogues (voir plus bas).
- **Note observée** : part des séances actives où l'outil sert. 25 % ou plus : 5 ; 10 % : 4 ;
  3 % : 3 ; au moins deux séances : 2 ; une seule : 1.
- **Note finale** : moyenne de la note observée et de la note attendue, arrondie au supérieur. Un
  outil absent du journal reçoit sa note attendue.
- **Échelle** : 5 Constant (presque chaque séance), 4 Fréquent, 3 Régulier, 2 Occasionnel,
  1 Rare.
- **Conseil** : « à remonter » pour un outil noté 4 ou 5 mais caché (menu, onglet, sous-menu) ;
  « à reléguer » pour un outil noté 1 mais toujours affiché ; « usage observé ≠ attendu » quand
  les deux notes divergent d'au moins 2 points.

Pour régénérer le tableau : `python scripts/usage_score.py` (ou `--csv`, ou `--unmatched 30` pour
les identifiants orphelins).

### Ce que les notes ont changé dans l'interface

- **Exporter pour la machine** (note 4, attendue 5, rangé dans Fichier ▸ Pour la machine…) :
  c'est l'aboutissement de chaque broderie. À la dernière étape du parcours, la barre d'état
  propose désormais « Exporter pour la machine… › » à la place de « Étape suivante », qui n'y
  menait nulle part. Test : `lastStepOffersTheMachineExport`.
- **Ouvrir** (note 5, 91 % des séances) : toujours visible dans l'en-tête, en icône sous 1560 px.
  Il était masqué sous 1560 px (hors mode Simple).
- **Commandes, Préférences, Aide** (notes 3, 2 et 2) : icônes à toutes les largeurs.
- **Vue, Fils, Analyse** (notes 5, 4 et 4) : gardent leur libellé dans la barre Points plus
  longtemps que Satin, Tirage, Corriger, Appliqué et Script (notes 1 à 2).
- **Actions de calque des Vecteurs** (note 3) : sous « Plus… », pour laisser la hauteur à la liste.

### Pistes restantes (non réalisées, à arbitrer)

- **Rail « à reléguer »** : *Polygone régulier* et *Gomme de traits fins* (note 1) occupent chacun
  une place fixe dans la barre d'outils. Le polygone régulier pourrait devenir une variante du
  polygone. Les gommes de détail et de traits fins pourraient devenir un mode de leur pinceau
  (Alt pour gommer).
- **Mode Simple/Expert** (note 1, toujours dans la barre d'état) : un réglage de préférence
  suffirait.
- **Dialogue « abandonner les modifications ? »** : 202 clics sur « Abandonner » dans 173
  séances. C'est le premier geste non outil du journal. Ouvrir un autre fichier demande presque
  toujours de jeter le travail en cours, signe que l'enregistrement automatique ou un « Ouvrir
  dans une nouvelle fenêtre » manquent.
- **Onglets du panneau Segmentation** (Segmentation 116, Régions 214, IA 47) : on passe sans cesse
  d'un onglet à l'autre. Les actions de régions les plus fréquentes (fusion, îlots, réduction de
  palette, notes 4) gagneraient à figurer près du bouton Segmenter.
- **Écarts à vérifier** (« usage observé ≠ attendu ») : *Fondu de frontière*, *Segmentation IA*,
  *Pinceau de déformation* et *Régénérer* servent bien plus que prévu chez cet utilisateur. Si
  d'autres utilisateurs confirment, il faut relever leur note attendue.

### Tableau des notes

Le tableau ci-dessous est la sortie de `python scripts/usage_score.py` (journal du 13 novembre au
19 décembre 2026).

Séances actives : 230 sur 280 ; gestes : 13927, dont 13057 rattachés à un outil (94 %).

| Note | Fréquence | Outil | Espace | Accès | Gestes | Séances | Observée | Attendue | Conseil |
|---:|---|---|---|---|---:|---:|---:|---:|---|
| 5 | Constant | Espace Vecteurs | Global | entete | 1089 | 174 (76 %) | 5 | 5 |  |
| 5 | Constant | Réglages du type de points | Points | panneau | 995 | 100 (44 %) | 5 | 4 |  |
| 5 | Constant | Espace Points | Global | entete | 846 | 155 (67 %) | 5 | 5 |  |
| 5 | Constant | Segmenter (couleurs et tailles) | Segmentation | panneau | 778 | 150 (65 %) | 5 | 5 |  |
| 5 | Constant | Espace Segmentation | Global | entete | 635 | 183 (80 %) | 5 | 5 |  |
| 5 | Constant | Type de points | Points | panneau | 555 | 97 (42 %) | 5 | 5 |  |
| 5 | Constant | Sélection | Tous | rail | 483 | 81 (35 %) | 5 | 5 |  |
| 5 | Constant | Tout sélectionner | Global | raccourci | 461 | 106 (46 %) | 5 | 4 |  |
| 5 | Constant | Espace Image | Global | entete | 420 | 185 (80 %) | 5 | 5 |  |
| 5 | Constant | Supprimer | Global | raccourci | 396 | 96 (42 %) | 5 | 5 |  |
| 5 | Constant | Mettre à jour les formes | Vecteurs | panneau | 378 | 131 (57 %) | 5 | 5 |  |
| 5 | Constant | Panneau Vue (filtres calques) | Points | barre | 316 | 87 (38 %) | 5 | 4 |  |
| 5 | Constant | Ouvrir | Global | entete | 292 | 210 (91 %) | 5 | 5 |  |
| 5 | Constant | Convertir en broderie | Vecteurs | panneau | 291 | 112 (49 %) | 5 | 5 |  |
| 5 | Constant | Annuler | Global | entete | 244 | 79 (34 %) | 5 | 5 |  |
| 5 | Constant | Préparer l'image (débruiter réduire) | Image | panneau | 189 | 58 (25 %) | 5 | 4 |  |
| 5 | Constant | Menu Fichier | Global | entete | 107 | 61 (26 %) | 5 | 4 |  |
| 5 | Constant | Enregistrer | Global | entete | 57 | 38 (16 %) | 4 | 5 |  |
| 4 | Fréquent | Analyse et optimisation | Points | barre | 361 | 64 (28 %) | 5 | 3 | usage observé ≠ attendu |
| 4 | Fréquent | Réduire la palette | Segmentation | panneau | 251 | 81 (35 %) | 5 | 3 | usage observé ≠ attendu |
| 4 | Fréquent | Fusionner des régions | Segmentation | panneau | 198 | 38 (16 %) | 4 | 4 |  |
| 4 | Fréquent | Rendu réaliste | Points | barre | 192 | 54 (24 %) | 4 | 4 |  |
| 4 | Fréquent | Couteau | Vecteurs | rail | 183 | 36 (16 %) | 4 | 3 |  |
| 4 | Fréquent | Précision des formes | Vecteurs | panneau | 153 | 103 (45 %) | 5 | 3 | usage observé ≠ attendu |
| 4 | Fréquent | Union soustraction intersection | Vecteurs | panneau | 150 | 40 (17 %) | 4 | 4 |  |
| 4 | Fréquent | Fils et couleurs | Points | barre | 127 | 55 (24 %) | 4 | 4 |  |
| 4 | Fréquent | Nettoyer les îlots | Segmentation | panneau | 123 | 46 (20 %) | 4 | 4 |  |
| 4 | Fréquent | Réduire le nombre de fils | Points | panneau | 105 | 36 (16 %) | 4 | 3 |  |
| 4 | Fréquent | Absorber les miettes | Vecteurs | panneau | 102 | 37 (16 %) | 4 | 3 |  |
| 4 | Fréquent | Cadre (choix et réglage) | Global | entete | 98 | 47 (20 %) | 4 | 4 |  |
| 4 | Fréquent | Sélectionner même couleur | Segmentation | panneau | 91 | 42 (18 %) | 4 | 3 |  |
| 4 | Fréquent | Taille de l'image | Image | panneau | 80 | 52 (23 %) | 4 | 3 |  |
| 4 | Fréquent | Boucher les trous de forme | Vecteurs | panneau | 43 | 24 (10 %) | 4 | 3 |  |
| 4 | Fréquent | Exporter pour la machine | Global | menu | 42 | 16 (7 %) | 3 | 5 | à remonter (fréquent mais caché) ; usage observé ≠ attendu |
| 4 | Fréquent | Simplifier | Vecteurs | panneau | 38 | 23 (10 %) | 4 | 3 |  |
| 4 | Fréquent | Ajuster et zoom | Global | canevas | 30 | 12 (5 %) | 3 | 4 |  |
| 4 | Fréquent | Importer une image | Global | menu | 10 | 8 (4 %) | 3 | 4 | à remonter (fréquent mais caché) |
| 3 | Régulier | Fondu multicolore | Points | panneau | 225 | 18 (8 %) | 3 | 2 |  |
| 3 | Régulier | Fondu de frontière | Segmentation | panneau | 219 | 26 (11 %) | 4 | 2 | usage observé ≠ attendu |
| 3 | Régulier | Calques d'image | Image | panneau | 159 | 27 (12 %) | 4 | 1 | usage observé ≠ attendu |
| 3 | Régulier | Pinceau de déformation | Vecteurs | rail | 124 | 31 (14 %) | 4 | 2 | usage observé ≠ attendu |
| 3 | Régulier | Segmentation IA | Segmentation | onglet | 123 | 35 (15 %) | 4 | 2 | usage observé ≠ attendu |
| 3 | Régulier | Pipette de palette | Segmentation | panneau | 103 | 14 (6 %) | 3 | 3 |  |
| 3 | Régulier | Compagnon IA | Global | entete | 100 | 20 (9 %) | 3 | 2 |  |
| 3 | Régulier | Régénérer ou resegmenter | Segmentation | panneau | 83 | 45 (20 %) | 4 | 2 | usage observé ≠ attendu |
| 3 | Régulier | Exporter une photo réaliste | Global | menu | 66 | 20 (9 %) | 3 | 2 |  |
| 3 | Régulier | Simulation de couture | Points | panneau | 55 | 16 (7 %) | 3 | 3 |  |
| 3 | Régulier | Menu Panneaux | Global | entete | 54 | 27 (12 %) | 4 | 1 | usage observé ≠ attendu |
| 3 | Régulier | Épingler les couleurs | Segmentation | panneau | 53 | 12 (5 %) | 3 | 3 |  |
| 3 | Régulier | Bascule Réglages avancés ou Expert | Points | panneau | 49 | 25 (11 %) | 4 | 2 | usage observé ≠ attendu |
| 3 | Régulier | Lisser | Vecteurs | panneau | 48 | 22 (10 %) | 3 | 3 |  |
| 3 | Régulier | Propositions automatiques | Points | panneau | 43 | 19 (8 %) | 3 | 2 |  |
| 3 | Régulier | Lasso | Tous | rail | 41 | 21 (9 %) | 3 | 3 |  |
| 3 | Régulier | Affichage des régions (filtres) | Segmentation | canevas | 38 | 24 (10 %) | 4 | 2 | usage observé ≠ attendu |
| 3 | Régulier | Calques de formes | Vecteurs | sous-menu | 37 | 17 (7 %) | 3 | 2 |  |
| 3 | Régulier | Boucher les trous | Segmentation | panneau | 36 | 16 (7 %) | 3 | 3 |  |
| 3 | Régulier | Pinceau de frontière | Segmentation | rail | 29 | 10 (4 %) | 3 | 2 |  |
| 3 | Régulier | Combler les interstices | Vecteurs | panneau | 27 | 13 (6 %) | 3 | 3 |  |
| 3 | Régulier | Masquer ou retirer les petites formes | Vecteurs | panneau | 24 | 12 (5 %) | 3 | 2 |  |
| 3 | Régulier | Guide de direction | Points | rail | 23 | 11 (5 %) | 3 | 3 |  |
| 3 | Régulier | Convertir en courbes | Vecteurs | panneau | 22 | 15 (6 %) | 3 | 2 |  |
| 3 | Régulier | Palette de commandes | Global | entete | 22 | 16 (7 %) | 3 | 2 |  |
| 3 | Régulier | Colonne satin | Points | rail | 21 | 6 (3 %) | 2 | 3 |  |
| 3 | Régulier | Recolorer une région | Segmentation | panneau | 21 | 8 (4 %) | 3 | 2 |  |
| 3 | Régulier | Couleur de l'objet | Points | panneau | 20 | 12 (5 %) | 3 | 3 |  |
| 3 | Régulier | Scinder ou supprimer une région | Segmentation | panneau | 18 | 12 (5 %) | 3 | 2 |  |
| 3 | Régulier | Liste ou arbre des objets | Points | panneau | 17 | 12 (5 %) | 3 | 2 |  |
| 3 | Régulier | Ligne de rupture | Points | rail | 14 | 12 (5 %) | 3 | 2 |  |
| 3 | Régulier | Zones de détail | Segmentation | rail | 12 | 10 (4 %) | 3 | 3 |  |
| 3 | Régulier | Pot de peinture | Vecteurs | rail | 10 | 9 (4 %) | 3 | 2 |  |
| 3 | Régulier | Ordre de couture (monter descendre) | Global | panneau | 9 | 5 (2 %) | 2 | 3 |  |
| 3 | Régulier | Nœuds du contour | Vecteurs | rail | 6 | 5 (2 %) | 2 | 3 |  |
| 3 | Régulier | Plume (courbes) | Vecteurs | rail | 3 | 3 (1 %) | 2 | 3 |  |
| 3 | Régulier | Déplacer la vue | Tous | rail | 2 | 2 (1 %) | 2 | 3 |  |
| 3 | Régulier | Régions (sélection) | Segmentation | rail | 2 | 2 (1 %) | 2 | 3 |  |
| 3 | Régulier | Copier coller dupliquer | Global | raccourci | 0 | 0 | – | 3 | jamais vu dans le journal |
| 3 | Régulier | Rétablir | Global | entete | 0 | 0 | – | 3 | jamais vu dans le journal |
| 3 | Régulier | Étape suivante | Global | barre-etat | 0 | 0 | – | 3 | jamais vu dans le journal |
| 2 | Occasionnel | Préférences et thèmes | Global | entete | 36 | 16 (7 %) | 3 | 1 | usage observé ≠ attendu |
| 2 | Occasionnel | Historique du document | Global | entete | 17 | 6 (3 %) | 2 | 2 |  |
| 2 | Occasionnel | Importer SVG ou DXF | Global | menu | 17 | 4 (2 %) | 2 | 2 |  |
| 2 | Occasionnel | Partition de couture | Points | barre | 15 | 4 (2 %) | 2 | 2 |  |
| 2 | Occasionnel | Axe du fondu | Points | rail | 12 | 7 (3 %) | 3 | 1 | usage observé ≠ attendu |
| 2 | Occasionnel | Panneau Script | Points | barre | 9 | 5 (2 %) | 2 | 1 |  |
| 2 | Occasionnel | Crayon (main levée) | Vecteurs | rail | 8 | 6 (3 %) | 2 | 2 |  |
| 2 | Occasionnel | Lasso de régions | Segmentation | rail | 8 | 4 (2 %) | 2 | 2 |  |
| 2 | Occasionnel | Préréglages | Points | panneau | 6 | 3 (1 %) | 2 | 2 |  |
| 2 | Occasionnel | Comparer à l'image | Points | panneau | 5 | 5 (2 %) | 2 | 2 |  |
| 2 | Occasionnel | Guides et magnétisme | Tous | panneau | 5 | 5 (2 %) | 2 | 1 |  |
| 2 | Occasionnel | Recadrer | Image | rail | 5 | 3 (1 %) | 2 | 2 |  |
| 2 | Occasionnel | Éclater une forme | Vecteurs | panneau | 5 | 3 (1 %) | 2 | 2 |  |
| 2 | Occasionnel | Point zéro de l'aiguille | Points | rail | 4 | 2 (1 %) | 2 | 1 |  |
| 2 | Occasionnel | Rectangle | Vecteurs | rail | 4 | 3 (1 %) | 2 | 2 |  |
| 2 | Occasionnel | Gomme de détail | Segmentation | rail | 3 | 3 (1 %) | 2 | 2 |  |
| 2 | Occasionnel | Nouveau projet | Global | menu | 3 | 3 (1 %) | 2 | 2 |  |
| 2 | Occasionnel | Panneau Appliqué | Points | barre | 3 | 2 (1 %) | 2 | 1 |  |
| 2 | Occasionnel | Règle | Tous | rail | 3 | 2 (1 %) | 2 | 1 |  |
| 2 | Occasionnel | Texte | Vecteurs | rail | 3 | 1 (0 %) | 1 | 3 | usage observé ≠ attendu |
| 2 | Occasionnel | Aide et raccourcis | Global | entete | 2 | 2 (1 %) | 2 | 1 |  |
| 2 | Occasionnel | Ellipse | Vecteurs | rail | 2 | 2 (1 %) | 2 | 2 |  |
| 2 | Occasionnel | Fiche de production PDF | Global | menu | 2 | 2 (1 %) | 2 | 2 |  |
| 2 | Occasionnel | Fond transparent | Image | rail | 2 | 2 (1 %) | 2 | 2 |  |
| 2 | Occasionnel | Grouper et dégrouper | Global | panneau | 2 | 1 (0 %) | 1 | 2 |  |
| 2 | Occasionnel | Panneau Satin | Points | barre | 2 | 2 (1 %) | 2 | 2 |  |
| 2 | Occasionnel | Zones de traits fins | Segmentation | rail | 2 | 2 (1 %) | 2 | 2 |  |
| 2 | Occasionnel | Retouche de points | Points | barre | 1 | 1 (0 %) | 1 | 2 |  |
| 2 | Occasionnel | Clic-pour-broder | Points | rail | 0 | 0 | – | 2 |  |
| 2 | Occasionnel | Miroir et rotation | Global | palette | 0 | 0 | – | 2 |  |
| 2 | Occasionnel | Panneau Corriger | Points | barre | 0 | 0 | – | 2 |  |
| 2 | Occasionnel | Panneau Tirage | Points | barre | 0 | 0 | – | 2 |  |
| 2 | Occasionnel | Pipette | Tous | rail | 0 | 0 | – | 2 |  |
| 2 | Occasionnel | Polygone | Vecteurs | rail | 0 | 0 | – | 2 |  |
| 1 | Rare | Aller à la région d'origine | Vecteurs | panneau | 1 | 1 (0 %) | 1 | 1 |  |
| 1 | Rare | Décaler le contour | Vecteurs | panneau | 1 | 1 (0 %) | 1 | 1 |  |
| 1 | Rare | Gomme de traits fins | Segmentation | rail | 1 | 1 (0 %) | 1 | 1 | à reléguer (rare mais toujours visible) |
| 1 | Rare | Polygone régulier | Vecteurs | rail | 1 | 1 (0 %) | 1 | 1 | à reléguer (rare mais toujours visible) |
| 1 | Rare | Insérer une broderie | Global | menu | 0 | 0 | – | 1 |  |
| 1 | Rare | Mode Simple ou Expert | Global | barre-etat | 0 | 0 | – | 1 | à reléguer (rare mais toujours visible) |
