---
name: openstitch-vectorcraft
description: Broder une image en passant par un tracé vectoriel VectorCraft avant OpenStitch (image → SVG propre → .osp et .dst), avec contours continus, dessin à la plume et fondus de fils. À utiliser pour un logo, un dessin au trait, un aplat, une affiche, une peinture ou un ciel dégradé à broder, quand la numérisation directe donne des contours hachés, des trous ou une mosaïque, ou quand l'utilisateur parle de VectorCraft, de SVG à broder, de dégradé ou de fondu.
---

# Image → VectorCraft → OpenStitch

VectorCraft trace et dessine ; OpenStitch coud. Le script `scripts/vc2os.py` enchaîne les deux et produit une
planche source / rendu. Mise au point sur 12 images (chat minimaliste → *Téméraire* de Turner) le 2026-12-22.
Rien n'a été cousu en machine : les épaisseurs et le rendu sont simulés.

Il faut `vectorcraft-cli` et `openstitch-cli` (sinon variables `VECTORCRAFT_CLI`, `OPENSTITCH_CLI`), numpy et Pillow.

## Méthode

1. **Regarder l'image** et choisir la recette dans le tableau. C'est la décision qui compte le plus.
2. **Choisir les fils à l'œil**, en lisant leur couleur dans l'image :
   `vc2os.py teintes IMAGE --n 9`, puis `--at x,y x,y` sur les petits accents que la liste oublie (œil, truffe, toit).
3. **Broder** : `vc2os.py broder IMAGE --width-mm L --palette "#..,#.." --out DOSSIER …`
   (`--width-mm` = largeur de l'image entière, marges comprises).
4. **Ouvrir `comparaison.png`, puis zoomer dans `rendu.png`** sur les yeux, les pointes et les traits fins. Les mesures ne
   voient pas un iris creux ni un contour recouvert : elles ne remplacent jamais ce regard.
5. Corriger **un** réglage et relancer (quelques secondes), ou retoucher `aplats.vectorcraft` / `traits.vectorcraft`
   dans VectorCraft puis relancer avec `--reuse`.

| Image | Recette | Options |
|---|---|---|
| Aplats sans contour, affiche | aplats seuls | `--background COULEUR` |
| Dessin avec contours, BD, logo cerné | aplats, puis traits par-dessus | `--lines --line-color COULEUR` (hors palette) |
| Motif sur fond sombre dont le sombre dessine aussi | le tissu fait le sombre | `--background-everywhere --fabric COULEUR` |
| Peinture, brume, ciel | fondu lu dans l'image + sujet dessiné | `--paint --blend-colors … --over dessin.svg` |
| Création avec dégradés | dégradés VectorCraft cousus en fondus | `--over dessin.svg` sans `--palette` |

## Réglages utiles

- `--background` n'enlève que le fond relié au bord : un blanc intérieur reste brodé. `--background-everywhere` laisse le
  tissu visible partout où cette couleur apparaît.
- Photo d'un dessin sur papier : prendre pour `--background` la teinte moyenne du papier, `--background-tol` 20 à 25 pour
  absorber l'éclairage inégal, `--line-tol` 20 pour des contours réguliers.
- `--line-tol` (30) : écart au trait. Le baisser (10 à 18) quand une couleur du motif en est proche, comme un bleu
  nuit à côté d'un contour noir.
- `--noise-mm2` (4) : 1,5 pour un dessin net, 0,4 à 1 pour des yeux ou un gréement. `--smooth-mm` (0,75) : 0,4 pour
  garder les petites formes. `--line-noise-mm2` (0,15) : 0,5 sur un dessin piqueté, chaque point coûte une coupe.
- `--satin` essaie le satin sur les formes étroites et ne garde que les propres. Le passer en masse triple les
  surépaisseurs, d'où le filtre.

## Fondus

**Peinture (`--paint`).** Une surface dont la part de chaque fil est lue dans l'image.

- Prendre 6 à 8 fils **proches des teintes mesurées**, avec les tons intermédiaires. Des fils vifs et éloignés se
  mélangent en rayures.
- Les donner du plus rare au plus fréquent : le dernier cousu cache les trajets des autres.
- Garder la grille partagée du script. L'option `continuous` d'`image_blend` laisse des jours de tissu.
- Un fondu efface tout ce qui est petit : dessiner le sujet (mâts, voile, soleil) dans `--over`.

**Dégradé VectorCraft.** L'import SVG d'OpenStitch le réduit à sa couleur moyenne, sans le dire. Le script sort ces
formes, les coud en fondu avec les couleurs du dégradé et des rangées perpendiculaires : presque aucune coupe. Elles sont
cousues sous le reste du dessin. Faire se chevaucher deux dégradés voisins de 1 mm, sinon un filet de tissu apparaît.
Pour un dégradé radial, contrôler le rendu : ce cas n'a pas été essayé.

**Entre deux aplats (`--blend MM`).** Seulement si leur limite est vraiment douce dans l'image. Sur un dessin à bords
nets, cela fabrique des hachures (essayé sur le galion).

`object.blend` de VectorCraft crée des bandes de couleurs : utile pour un effet de paliers, un fil par palier.

## Dessiner dans VectorCraft

Coordonnées = pixels de l'image source, ordre du fichier = ordre de couture. Écrire les étapes en JSON :

```json
[{"command": "select.all", "params": {}}, {"command": "edit.clear", "params": {}},
 {"command": "select.none", "params": {}},
 {"command": "paint.setFill", "params": {"color": "#2c211c", "defaultsOnly": true}},
 {"command": "paint.setStroke", "params": {"none": true, "defaultsOnly": true}},
 {"command": "path.create", "params": {"d": "M462 556 L478 556 L480 694 L462 694 Z", "closed": true, "anchors": []}},
 {"command": "select.none", "params": {}},
 {"command": "paint.setFill", "params": {"none": true, "defaultsOnly": true}},
 {"command": "paint.setStroke", "params": {"color": "#e2d6bc", "defaultsOnly": true}},
 {"command": "stroke.set", "params": {"weight": 5, "defaultsOnly": true}},
 {"command": "path.create", "params": {"d": "M276 200 L284 576", "anchors": []}}]
```

```
vectorcraft-cli run --in blanc.png --commands etapes.json --export dessin.vectorcraft --export dessin.svg
```

`blanc.png` est une image vide aux dimensions de la source : elle fixe le cadre. Un tracé ouvert avec contour devient un
point droit, un tracé fermé avec fond devient un remplissage. Pour un dégradé, juste après `path.create` :
`paint.setFill {"gradient": {"kind": "linear", "angle": -90, "stops": [{"offset": 0, "color": "#2b3f78"}, …]}}`.
Regrouper les formes par fil tant que cela ne change pas ce qui recouvre quoi : chaque retour à un fil est un changement.

## Pièges déjà payés

- Tracé `abutting` : ajoute des traits de jointure qu'OpenStitch coud. Le script utilise `overlapping`.
- Palette automatique de VectorCraft : perd les petites couleurs distinctes. Toujours imposer les fils.
- `optimize_order` regroupe par fil sans regarder les superpositions : des aplats passent sur les contours. Le script
  remet les traits au premier plan ; faire de même après tout réordonnancement manuel.
- Petites formes pleines : importées en contour creux. Le script les passe en satin.
- Gros contour satin sur aplat : 4 à 8 épaisseurs. Le script évide l'aplat dessous et garde 0,5 mm de recouvrement.
- Anneaux d'une mauvaise couleur autour des trous : `openstitch-cli` antérieur au 2026-12-22, qui cousait le bord des
  formes cachées. Le recompiler ou le mettre à jour.
- SVG réécrit par un outil XML : OpenStitch refuse les balises préfixées `ns0:svg`.
- `tissu-visible` est normal quand le fond n'est pas brodé.

## Livrer

`broderie.osp` (éditable, source de vérité), `broderie.dst`, `aplats.vectorcraft` / `traits.vectorcraft`,
`comparaison.png`. Donner points, coupes, fils, taille et surface à 4 épaisseurs ou plus, et dire que la couture n'a pas
été essayée. Pour les choix textiles objet par objet, continuer avec
[openstitch-digitize](../openstitch-digitize/SKILL.md).
