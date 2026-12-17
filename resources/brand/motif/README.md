# Motif d’essai OpenStitch

Deux tailles du logo Minimaliste monochrome, numérisées dans Studio à partir des tracés approuvés. Les projets OSP contiennent chacun quatre objets éditables. Les fichiers DST et PNG sont des exports de Studio. L’essai physique reste à réaliser.

| Largeur nominale | Projet éditable | Fichier machine | Aperçu du fil |
| --- | --- | --- | --- |
| 50 mm | [OSP](openstitch-50mm.osp) | [DST](openstitch-50mm.dst) | [PNG](openstitch-50mm.png) |
| 100 mm | [OSP](openstitch-100mm.osp) | [DST](openstitch-100mm.dst) | [PNG](openstitch-100mm.png) |

## Plan de points

- La boucle et la pointe de l’aiguille utilisent du satin. La sélection du parcours compare les stratégies d’auto-satin. L’espacement est de 0,43 et 0,42 mm sur le motif compact, puis de 0,45 et 0,44 mm sur le grand.
- L’aiguille autour du chas utilise du tatami à 75° sur le compact et à 67° sur le grand. La sous-couche parallèle soutient les bords fins du chas. La compensation est de 0,08 et 0,14 mm respectivement.
- Le tentacule est en tatami à 10° avec les quatre ventouses en réserve. La version compacte utilise une sous-couche parallèle et une compensation de 0,10 mm. La version large ajoute la sous-couche de bord et passe à 0,17 mm de compensation.
- L’ordre de couture est boucle, aiguille et chas, pointe, tentacule. Les quatre objets utilisent le même fil bleu nuit `#10132F`. Le fichier DST code un seul passage de couleur. Sélectionner la bobine sur la machine.

## Contrôle numérique

| Format | Emprise du DST | Cadre de recette | Points | Coupes | Fils | Durée estimée |
| --- | --- | --- | ---: | ---: | ---: | ---: |
| 50 mm | 50,2 × 59,1 mm | 100 × 100 mm | 1 697 | 4 | 1 | 2 min 44 s |
| 100 mm | 100,3 × 118,7 mm | 130 × 150 mm | 4 101 | 6 | 1 | 6 min 31 s |

Temps calculés à 650 points/min et 2 s par coupe. Deux générations depuis les contrôleurs Studio ont donné des DST identiques au bit près. La relecture des DST a confirmé les dimensions, le nombre de points et de coupes. Le contrôle qualité OpenStitch relève zéro erreur aux deux tailles et un point inférieur à 0,1 mm sur le tentacule de 50 mm, vers (15,52 mm, 1,90 mm) dans le repère du projet.

## Régénération

Les SVG [50 mm](openstitch-50mm.svg) et [100 mm](openstitch-100mm.svg) dérivent du [tracé Minimaliste](../source/minimal.svg). Leurs dimensions physiques donnent la largeur nominale des contours. Chaque lot applique ses propres paramètres aux quatre objets importés dans un projet vide. La reconstruction CLI ci-dessous a donné les mêmes métriques que l’export Studio.

```powershell
openstitch-cli project new essai-50.osp --width-mm 100 --height-mm 100 --margin-mm 5
openstitch-cli project op essai-50.osp import_svg --arg file=openstitch-50mm.svg --arg stitch_type=tatami
openstitch-cli project apply essai-50.osp openstitch-50mm.json
openstitch-cli project check essai-50.osp
```

Exécuter les commandes depuis ce dossier. Pour la taille de 100 mm, remplacer les fichiers d’entrée par leurs variantes 100 mm et utiliser un cadre de 130 × 150 mm. Ouvrir le projet reconstruit dans Studio pour prévisualiser et exporter le DST.

## Essai machine

Commencer sur une chute de coton tissé stable avec un stabilisateur adapté et un fil polyester à broder 40 wt. Les cadres ci-dessus gardent une marge de 5 mm. Contrôler en priorité le point très court sur le compact, l’ouverture du chas et des quatre ventouses, puis les liaisons visibles autour des réserves et la tenue des pointes. Photographier les deux essais à plat avec une règle et relever le tissu, le stabilisateur, le fil, la vitesse, les dimensions obtenues et les défauts observés. Conserver ces résultats dans la [fiche BRAND-01](https://app.notion.com/p/431bb207e2da8168890af882bc4d66d4).
