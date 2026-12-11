# Identité visuelle OpenStitch

Kit BRAND-01.1 approuvé le 9 décembre 2026. La [fiche Notion](https://app.notion.com/p/431bb207e2da8168890af882bc4d66d4) conserve la planche de référence qui fixe les silhouettes et les déclinaisons. Les tracés de `source/` ont été redessinés en Bézier depuis cette planche. La filiation avec Tentabrode est graphique. Le fichier `tests/fixtures/tentabrode.png` du dépôt sert aux essais de numérisation.

Les sources vectorielles et les exports OpenStitch relèvent de la licence Apache-2.0 du dépôt. Le mot-symbole utilise Nunito, graisse 850, converti en contours lors de l’export. La police du dépôt et sa [licence SIL OFL 1.1](../themes/bubblegum/assets/fonts/OFL.txt) restent à leur emplacement d’origine.

## Choisir une variante

| Usage | Exports | Taille minimale à l’écran |
| --- | --- | --- |
| Signature de marque sur une surface large | `signature-horizontale-{clair,sombre}.svg` | 240 px de large |
| Présentation centrée, couverture | `signature-verticale-{clair,sombre}.svg` | 160 px de large |
| Emblème Héritage sans mot-symbole | `heritage.svg` | 120 px de large |
| Emblème compact ou favicon | `minimal.svg`, `minimal-sombre.svg`, `icone-neo.svg` | 24 px sans fond, 16 px avec fond |
| Icône système | `openstitch.ico` | 16 px |
| Projet OpenStitch dans Windows | `openstitch-projet.ico` | 16 px |
| Impression et préparation textile | `mono-plein.svg`, `mono-contour.svg` et leurs versions sombres | selon le support |

Conserver le rapport largeur/hauteur du fichier. Garder autour de la signature une marge libre d’au moins un huitième de la hauteur de l’emblème. Placer les variantes claires sur fond blanc ou crème et les variantes sombres sur fond graphite, bleu nuit ou violet profond. Sur une photo ou un fond contrasté, utiliser le fond intégré de l’icône ou une zone unie. Les zones vides à l’intérieur des ventouses et du chas doivent laisser apparaître le support.

## Couleurs

Couleurs de base sur fond clair : Nuit `#10132F`, Violet `#7118E8`, Orchidée `#B52DD7`, Rose `#F52D78`, Blanc `#F7F5F9`. Les valeurs ci-dessous décrivent les icônes de marque. Studio conserve ses jetons applicatifs.

| Variante | Fond | Aiguille | Fil, du départ à la pointe |
| --- | --- | --- | --- |
| Neo | `#21183D` | `#F7F5F9` | `#A967FF`, `#D14CEA`, `#FF578D` |
| Abysse | `#062536` | `#F7F5F9` | `#208AFF`, `#20C2EF`, `#54F1E0` |
| Marin | `#102748` | `#E9F7FF` | `#4FAFFF`, `#8ED8FF`, `#E1F7FF` |
| Clair | `#F6E8CB` | `#10132F` | `#22284E`, `#303A65`, `#4B5483` |

Les versions monochromes servent de point de départ à la numérisation. Les [motifs d’essai de 50 et 100 mm](motif/README.md) comprennent les OSP éditables, les DST, les aperçus et les réglages. L’essai sur tissu permettra d’ajuster la compensation et les réserves.

## Communication

Utiliser la signature horizontale comme bannière, l’icône Neo à 512 px comme avatar et l’ICO comme favicon multi-résolutions. La [variante textile en couleurs](communication/embleme-textile.png) est un rendu du moteur OpenStitch destiné à l’illustration. Elle utilise une copie du projet 100 mm et un [lot de réglages visuels](communication/palette-illustration.json). Ajouter la marge de protection autour du rendu dans le support final.

Pour la régénérer depuis ce dossier :

```powershell
openstitch-cli project apply motif/openstitch-100mm.osp communication/palette-illustration.json -o illustration-textile.osp
openstitch-cli project render illustration-textile.osp -o communication/embleme-textile.png --px-per-mm 7 --fabric '#F7F5F9' --thread-mm 0.35
```

## Démarrage de Studio

Quand Studio ouvre ou restaure un fichier au démarrage et que le chargement dépasse 120 ms, le fil se dessine pendant que le document se charge. L’aiguille et les ventouses apparaissent à la fin de l’animation. Le panneau disparaît dès que l’ouverture est terminée. Le réglage de réduction des mouvements utilise directement l’emblème statique.

## Régénérer les exports

Depuis la racine du dépôt, dans un environnement Python isolé :

```powershell
python -m pip install -r scripts/brand/requirements.txt
python scripts/brand/export.py
python scripts/brand/export.py --check
```

Modifier les tracés dans `source/`. Les fichiers dans `exports/` sont générés. Les SVG sont autonomes, les PNG ont un fond transparent en dehors du dessin, et l’ICO contient les tailles 16, 24, 32, 48, 64, 128 et 256 px. La [planche de recette](exports/planche-recette.png) montre les signatures, les quatre thèmes et les tailles d’icône à l’échelle réelle.
