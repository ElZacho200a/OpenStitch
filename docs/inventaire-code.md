# Inventaire du code (2026-12-23)

Compté sur les 2 580 fichiers suivis par git de la branche `chore/v1-checkup` (lignes brutes,
commentaires compris). Les dépendances viennent des `#include`, les appels d'une recherche de noms.

## Vue d'ensemble

| Langage | Fichiers | Lignes |
|---|---|---|
| C++ | 1 473 | 388 943 |
| Markdown | 281 | 59 425 |
| QML | 110 | 24 357 |
| Python | 131 | 21 579 |
| Traduction Qt (`.ts`) | 1 | 15 214 |
| CMake | 74 | 3 806 |
| PowerShell, shell, YAML, GLSL | 62 | 5 012 |

## Applications

| Dossier | Lignes | Rôle |
|---|---|---|
| `apps/desktop` | 59 860 | Application V1 (Qt Widgets), historique |
| `apps/desktop_v2/studio` | 57 300 | OpenStitch Studio : contrôleurs et QML |
| `apps/desktop_v2/core` | 21 845 | Logique de Studio sans interface |
| `apps/cli` | 4 626 | `openstitch-cli` |
| `apps/companion` | 1 556 | Compagnon IA partagé par V1 et Studio |
| `apps/mcp`, `apps/desktop_v2/live` | 418 | Serveur MCP et liaison avec Studio ouvert |

## Bibliothèques (`libs/`)

| Bibliothèque | Lignes | Rôle | Dépend de |
|---|---|---|---|
| `core` | 877 | Unités, erreurs, parallélisme | |
| `geometry` | 4 345 | Tracés, booléens, décalages, calques | core |
| `image` | 1 405 | Chargement et filtres | core |
| `thread_palette` | 2 303 | Nuanciers, CIEDE2000, réduction | core |
| `stitch` | 376 | Commandes de points, durée | core, thread_palette |
| `segmentation` | 5 057 | Image vers régions de couleur | core, image, thread_palette |
| `vectorization` | 664 | Régions vers contours | core, geometry, segmentation |
| `stipple` | 851 | Pointillés | core, image |
| `auto_satin` | 9 061 | Colonnes satin automatiques | core, geometry |
| `document` | 3 136 | Modèle du projet | core, geometry, image, segmentation, stitch, thread_palette |
| `stitch_generation` | 21 969 | Objets vers points | auto_satin, core, document, geometry, stitch |
| `optimization` | 755 | Ordre de couture | core |
| `autodigitize` | 7 280 | Image vers objets | auto_satin, document, image, optimization, segmentation, stipple, vectorization, ... |
| `stitch_analysis` | 6 823 | Densité, diagnostics, fidélité | document, geometry, stitch, stitch_generation, ... |
| `stitch_render` | 1 674 | Rendu et simulation | core, stitch |
| `formats` | 5 285 | DST, PES, JEF, EXP, ... | core, geometry, stitch, thread_palette |
| `project_io` | 4 464 | Fichier `.osp`, migrations, export | document, formats, stitch_generation, ... |
| `commands` | 9 358 | Commandes annulables | autodigitize, document, segmentation, stitch_generation, ... |
| `lettering` | 2 215 | Texte brodé | auto_satin, core, document, geometry |
| `project_ops` | 20 761 | Opérations communes au CLI, au MCP et à Studio | presque toutes |
| `scripting` | 782 | Scripts Python | core, document, project_ops |
| `ai_segmentation` | 2 834 | Protocole des moteurs IA | core, image, segmentation |
| `mcp` | 5 130 | Outils MCP | project_ops, project_io, ... |
| `agent` | 1 514 | Agent IA du compagnon : boucle, outils, fournisseur | |
| `machine_transfer` | 158 | États d'envoi vers la machine | core |

Aucun cycle entre bibliothèques.

## Constats

- **La V1 pèse environ un quart du C++** : 59 860 lignes d'application et 39 295 de tests, à côté de
  Studio. C'est le premier levier de réduction, une fois la parité prononcée.
- **Fichiers les plus gros** : `test_main_window.cpp` (8 878), `directional_fill.cpp` (3 665),
  `properties_panel.cpp` (2 971), `json_serialize.cpp` (2 864), `project_commands.hpp` (2 681),
  `op_params.cpp` (2 661), `segmentation.cpp` (2 641). `project_commands.hpp` est un en-tête : le
  modifier recompile tout ce qui l'inclut.
- **Fonctions publiques sans aucun appelant** (vérifiées une par une) : `serialize_unload_request`
  (`ai_segmentation`), `find_multi_blend` (`document`), `set_python_home` (`scripting`). Laissées en
  place, à confirmer avant suppression.
- **Une cinquantaine de fonctions publiques ne semblent appelées que par les tests** (recherche de
  noms, non vérifiées une par une) ; plusieurs sont voulues, comme les statistiques de cache.
- **Aucun `TODO` ni `FIXME`** dans le C++ hors tests.
- **Parallélisme** : `parallel_for` est utilisé par 21 fichiers source, surtout la segmentation.

## Où part le temps

Voir `docs/performance-audit.md` §23. Après cet audit, sur `tentabrode.png` : génération complète des
points 327 ms, segmentation 32 à 152 ms, lecture ou écriture du projet 70 ms, réduction de teintes
1 à 63 ms.
