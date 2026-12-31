# Licences des dépendances tierces

Ce fichier est mis à jour à **chaque** ajout ou retrait de dépendance.

| Dépendance | Version (baseline vcpkg) | Licence | Rôle | Lien |
|---|---|---|---|---|
| fmt | via vcpkg | MIT | Formatage de chaînes | https://github.com/fmtlib/fmt |
| spdlog | via vcpkg | MIT | Journalisation | https://github.com/gabime/spdlog |
| CLI11 | via vcpkg | BSD-3-Clause | Arguments de la CLI | https://github.com/CLIUtils/CLI11 |
| OpenCV (core, imgproc, imgcodecs) | via vcpkg | Apache-2.0 | Chargement et traitement d'images | https://opencv.org |
| libpng, libjpeg-turbo, libtiff, zlib | transitives (OpenCV) | zlib / IJG / libtiff / zlib | Codecs d'images | — |
| Clipper2 | via vcpkg | BSL-1.0 | Opérations booléennes et offsets de polygones (encapsulée dans libs/geometry) | https://github.com/AngusJohnson/Clipper2 |
| Boost.Polygon (boost-polygon) | via vcpkg | BSL-1.0 | Diagramme de Voronoï de segments pour l'axe médian vectoriel de l'auto-satin (en-têtes seulement, encapsulée dans libs/auto_satin/src/medial_axis.cpp) | https://www.boost.org/doc/libs/latest/libs/polygon/doc/index.htm |
| nlohmann/json | via vcpkg | MIT | Sérialisation du format projet (encapsulée dans libs/project_io) | https://github.com/nlohmann/json |
| minizip-ng | via vcpkg | zlib | Archive ZIP du format projet .osp (encapsulée dans libs/project_io) | https://github.com/zlib-ng/minizip-ng |
| FreeType | via vcpkg (sans fonctionnalités optionnelles) | **FTL** (FreeType License, BSD-like ; l'option GPLv2 n'est pas utilisée) | Lecture des contours de glyphes TrueType/OpenType (encapsulée dans libs/lettering) | https://freetype.org |
| Bitstream Vera Sans (Roman, Gras) | fichiers dans `resources/fonts/` | Licence Bitstream Vera (redistribution libre, incluse : `resources/fonts/bitstream-vera-license.txt`) | Polices intégrées du lettrage | https://www.gnome.org/fonts/ |
| Selawik 1.01 | archive officielle vérifiée par SHA-256 (`cmake/OpenStitchFonts.cmake`) | **OFL-1.1** (`packaging/licenses/selawik-ofl-1.1.txt`) | Police de l'interface sous Linux et macOS, aux mêmes chasses que Segoe UI | https://github.com/microsoft/Selawik |
| Runtime Microsoft Visual C++ (`vcruntime140*.dll`, `msvcp140*.dll`…) | celle du compilateur | Conditions de redistribution de Visual Studio | Exécution sous Windows, copié à côté des exécutables | https://learn.microsoft.com/cpp/windows/redistributing-visual-cpp-files |
| Catch2 v3 | via vcpkg | BSL-1.0 | Tests (dev uniquement) | https://github.com/catchorg/Catch2 |
| Qt 6.8 LTS (Quick, Qml, Gui, Core, Network, OpenGL ; Widgets pour l'ancienne interface) | binaires officiels | **LGPL-3.0** | Interface graphique | https://www.qt.io |

## Note sur Qt (LGPL-3.0)

Qt est utilisé en **liaison dynamique** avec les bibliothèques officielles, conformément à la LGPLv3 (sous macOS,
`macdeployqt` adapte seulement leurs chemins de chargement et leur signature) :

- les bibliothèques Qt distribuées avec l'application sont remplaçables par l'utilisateur ;
- aucune modification n'est apportée aux sources de Qt ;
- seuls des modules Qt sous licence LGPL sont utilisés (pas de module GPL-only ni commercial) ;
- les sources de Qt sont publiées par The Qt Company : https://download.qt.io/archive/qt/6.8/ ;
- les textes des licences LGPL-3.0 et GPL-3.0 sont installés dans `licenses/qt/`.

Les notices des bibliothèques livrées sont copiées dans le dossier `licenses/` de l'application à la
compilation (`cmake/deploy_licenses.cmake`).

## Nuanciers de fils

Aucune carte de couleurs de fabricant n'est distribuée. Le seul nuancier livré,
**Générique** (`libs/thread_palette`), contient des couleurs usuelles nommées et des
valeurs RGB choisies pour ce projet, sous la licence du projet (Apache-2.0).
L'utilisateur charge ses propres cartes (import CSV/JSON).

## Dépendances prévues (non encore intégrées)

_(Toutes les dépendances prévues en Phase 0 sont désormais intégrées.)_

## Tables de fils des formats machine (PES, JEF)

`libs/formats/src/machine_palettes.cpp` : tables de 64 fils PEC (Brother) et de 78 fils JEF
(Janome), valeurs RGB factuelles transcrites depuis **pyembroidery** (EmbThreadPec.py,
EmbThreadJef.py), licence MIT, (c) The Embroidermodder Team / contributeurs pyembroidery.
Aucun code n'est repris : les codecs PES/JEF/EXP sont réécrits d'après la structure des formats.
Voir `docs/source/formats-pes-jef-exp.md`.
