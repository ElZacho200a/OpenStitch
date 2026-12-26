# Mode Simple de Studio (UX-NOVICE-01)

Décembre 2026. Branche `chore/v1-checkup`. Suite des lots L1 et L2a (PR #498) : ce lot termine le
parcours d'un débutant, de l'image au fichier machine, sans passer par le mode Expert.

## Parcours

| Étape | Écran | Ce qu'on y fait |
|---|---|---|
| Rien d'ouvert | `SimpleStartCard` | Partir d'une image, d'un texte, d'un fichier, d'une forme toute prête ou d'un fichier récent |
| Vue Image | `SimpleCreatePanel`, `SimpleCreateAction` | Taille finale, cadre, niveau de détail, « Choisir les couleurs » ou « Créer la broderie » tout de suite, annulation pendant le calcul |
| Couleurs | `SimpleColourPanel` | L'image réduite à ses fils ; chaque couleur est remplie, dessinée au trait ou laissée au tissu ; changer un fil, réunir deux couleurs, en garder plus ou moins |
| Vue Broderie | `SimpleDesignPanel` | Taille, points, durée, cadre, « Réduire au cadre », remplacer un fil partout, ajouter un texte ou une forme |
| Zone sélectionnée | `SimpleSelectionPanel` | Couleur, type de points, découper, fusionner, taille, tourner, dupliquer, supprimer, modifier le texte |
| Découpe en cours | `SimpleCutPanel` | Tracer une ligne à travers la zone, ou annuler |
| Lecture | `SimplePlayer` | Voir la couture en 40 secondes au plus pour un motif courant ; vitesse choisie automatiquement, plafonnée à ×256 (un très grand motif dure donc plus longtemps) |
| Export | dialogue d'export commun | Même dialogue et mêmes contrôles qu'en Expert |

Les fichiers sont dans `apps/desktop_v2/studio/qml/spaces/simple/`. `SimpleSpace.qml` porte la
logique d'enchaînement ; les calculs restent dans les contrôleurs de l'Expert.

## Couleurs d'abord (UX-NOVICE-02, 26 décembre 2026)

Retour d'essai : les résultats du mode Simple étaient mauvais, surtout sur les dessins au trait et
les fleurs. Le moteur traçait chaque région comme une surface : un contour devenait un remplissage
étroit, une tige une suite de miettes. Le déroulé suit maintenant celui des logiciels de broderie :
réduire les couleurs, dire ce que chacune devient, créer.

- **Rôles proposés** : le papier n'est pas brodé, une couleur surtout dessinée en lignes est un
  trait, le reste est rempli. Le fond qui touche le bord de l'image et le même fond enfermé dans le
  motif se règlent séparément.
- **Traits** : satin à la largeur mesurée à partir de 0,95 mm, point triple à partir de 0,35 mm,
  point droit en dessous. Les parties larges de la même couleur restent remplies.
- **Ordre** : tous les remplissages, puis les traits, du plus clair au plus foncé. Un remplissage
  passe sous le trait voisin, jusqu'à son milieu : pas de tissu visible entre les deux.
- **Nettoyage** : teintes qu'un même fil rendrait réunies, liserés d'adoucissement de l'image
  retirés, couleurs de moins de 1 mm² écartées.
- **Marges vides** : retirées à la première étape des couleurs, pour que la taille demandée soit
  celle du motif. L'image d'origine est conservée et l'étape s'annule. Rien n'est recadré si une
  broderie existe déjà ou si l'image est en calques.
- Une image en calques est cousue calque par calque, avec les rôles proposés, sans cette étape.

Code : `segmentation/stroke_split`, `autodigitize/colour_plan`, `core/colour_plan_draft`,
`ColourPlanController`. Le même moteur est disponible en ligne de commande :

```powershell
openstitch-cli project digitize image.png -o motif.osp --colour-plan --colour-role "#FFFFFF=omit"
```

`--colour-role` se répète ; les rôles sont `fill`, `detail` et `omit`. Sans `--colour-plan`, la
numérisation est inchangée.

## Garanties

- **Un geste, une étape d'annulation** : retirer les marges, créer, réduire au cadre, remplacer un fil, ajouter une forme
  ou un texte.
- **Rien n'est écrasé sans accord** : recréer depuis l'image demande confirmation dès qu'une broderie
  existe. Les textes et les formes ajoutés à la main sont conservés ; les retouches des zones issues
  de l'image sont refaites, et la confirmation le dit.
- **Les réglages d'affichage Expert ne fuient pas** : `ViewController::plainDisplay` masque grille,
  repères, sauts, densité et calques, sans modifier les préférences. La vitesse de lecture choisie en
  Expert est rendue à la fin de la lecture.
- **Clavier** : Suppr, flèches, Ctrl+A et Ctrl+D agissent seulement quand le panneau propose le geste.
  Dans la vue Image, Suppr ne fait rien. Maj+Suppr et Ctrl+1 à 4 restent réservés à l'Expert.
- **Points, découpe et fusion** (26 décembre 2026, retour d'essai de la V1) : six types de points
  nommés simplement (remplissage, satin, contour, croisé, point de croix, motif) ; la liste vient du
  moteur, qui écarte les remplissages pour une ligne ouverte. Le couteau de l'Expert sert en ligne
  droite, revient à la sélection après une coupe réussie, et son réglage « tracé libre » est rendu.
  La fusion garde la couleur et les points de la dernière zone choisie. Une étape d'annulation chacun.
- **Lettres** : ni découpe, ni fusion, ni changement de points, car modifier le texte les reconstruit.
- **Fichiers machine (DST, PES…)** : le moteur ne coud que leurs points. Le mode Simple permet de les
  regarder, de les lire et de les exporter ; il ne propose aucune retouche et explique pourquoi.

## Défauts trouvés en chemin

| Défaut | Correction |
|---|---|
| Un fichier machine ouvert en Simple affichait l'écran d'accueil vide | Propriété `StudioController::machineDesign`, prise en compte par le mode Simple |
| L'avertissement « dépasse le cadre » ignorait les fichiers machine, en Expert aussi | `designHoopWarning` mesure les points importés |
| Un rendu réaliste périmé cachait l'image source après un changement de vue | `ViewController::attachCanvas` vide les calques de l'ancien canevas |
| L'espace Vecteur refermait et remplissait les traits : de grands triangles couvraient le motif | `VectorLayer` peint un trait comme une bande, à sa largeur cousue |
| Un satin de bordure fermé ne cousait jamais son dernier côté | `border_satin` ajoute le barreau de fermeture |
| Un tracé qui fait demi-tour envoyait un point très loin du motif | Longueur d'onglet bornée dans `border_satin` |
| Boucle de liaison sur `simulating` à la fermeture du lecteur | Vitesse Expert rendue en différé |

## Vérifier

```powershell
cmake --build --preset msvc-release --target openstitch_v2_studio test_desktop_v2_studio_simple
ctest --test-dir build/msvc -C Release -R desktop_v2_studio_simple --output-on-failure
```

Captures : `--open-panels simple`, `simple-couleurs`, `simple-creer`, `simple-image`, `simple-confirmer`,
`simple-lecture`, `simple-texte`, `simple-prenom`, `simple-forme`, `simple-reduire`, `simple-tout`,
`simple-couper` (après `simple-forme`),
avec `--screenshot` et `--window-size`. Les recettes d'une même liste s'exécutent dans l'ordre.

Résultats du 22 décembre 2026 (Release, MSVC) :

- `test_studio_simple` : 16 scénarios dans la vraie fenêtre avec les vrais contrôleurs, tous verts ;
- `desktop_v2` : 30 tests sur 30 ;
- suite complète : 3 200 sur 3 204. Les quatre échecs (`cli_errors_prefix`, `cli_info_json`,
  `cli_digitize_json`, `cli_render_png`) existaient avant ce lot et ne touchent pas Studio ;
- captures à 1000 × 640, 1366 × 768, 1440 × 900 et 1920 × 1080, plus le thème `abysse` : aucun
  avertissement QML.

## Limites

- Aucun essai avec de vrais débutants, ni broderie physique, n'a été fait pour ce lot.
- Une photo donne un résultat chargé : elle demande d'abord d'être simplifiée. Un texte de moins de
  4 mm de haut n'est pas lisible une fois cousu.
- Une forme ajoutée sur une broderie existante arrive au centre du cadre, par-dessus le motif : il
  faut la glisser à sa place.
- Les pointes très fines (étoile) ne reçoivent pas de points : la broderie est un peu plus petite que
  la forme demandée.
