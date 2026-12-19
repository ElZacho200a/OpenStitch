# OpenStitch Studio

OpenStitch transforme un dessin en instructions pour une machine à broder. Dans Studio, on peut isoler les couleurs d’une image, retoucher les contours et choisir comment le fil remplira chaque forme. Le projet éditable se conserve au format `.osp`. Le fichier `.dst` contient la séquence destinée à la brodeuse.

![Fenêtre de Studio affichant le motif Tentabrode de 300 mm](desktop-v2/captures/studio-tentabrode-300mm-d3d11.png)

*Le motif Tentabrode dans Studio sous Windows. [Conditions de capture](desktop-v2/captures/studio-captures.json).*

## Du dessin aux points

| Image source | Trajet du fil relu depuis le DST |
| --- | --- |
| ![Un voilier et un phare dessinés en aplats](../tests/fixtures/ai-benchmark/marine-synth-01/source.png) | <img src="assets/demo-marine.svg" width="320" alt="Tracés de remplissage et de contour décodés depuis le DST"> |

Sur cet exemple de 320 × 240 pixels, le moteur a produit onze objets de broderie. Neuf utilisent un remplissage tatami pour couvrir une surface, deux un point droit pour suivre un tracé. À la relecture du fichier machine, on compte **952 points**, **5 changements de fil** et un motif de **27,4 × 19,6 mm**. L’aperçu montre les déplacements cousus. Le rendu sur tissu dépend aussi du fil, du support et de la tension de la machine.

### Reproduire le résultat

Avec `openstitch-cli` dans le PATH, exécuter ces commandes depuis la racine du dépôt. La première écrit le DST, les deux suivantes relisent ce fichier pour en mesurer le contenu et dessiner le trajet du fil.

```sh
openstitch-cli digitize tests/fixtures/ai-benchmark/marine-synth-01/source.png motif.dst --dpi 300
openstitch-cli stats motif.dst
openstitch-cli dst2svg motif.dst apercu.svg
```

[Versions téléchargeables pour Windows et CLI Linux](https://github.com/ElZacho200a/OpenStitch/releases/tag/latest) · [Installation](source/installation.md) · [Commandes et paramètres](source/cli.md)

## Sous le capot

L’interface Qt Quick affiche la géométrie et les points. Studio et la CLI partagent un moteur C++ qui travaille en micromètres entiers. Le moteur régénère les points à partir des objets éditables. Une retouche du contour ou de la densité peut ainsi se répercuter jusqu’à l’export machine.

[Architecture de Studio et rendu GPU](desktop-v2/17-studio-gpu.md) · [Modules du moteur](source/module-reference.md) · [Contribuer](source/contributing.md) · [Licence Apache 2.0](../LICENSE)
