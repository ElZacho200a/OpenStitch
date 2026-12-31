# OpenStitch Studio

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="resources/brand/exports/signature-horizontale-sombre-512.png">
  <img src="resources/brand/exports/signature-horizontale-clair-512.png" alt="" width="420">
</picture>

Logiciel de bureau **libre et gratuit** de numérisation pour broderie machine : de l'image matricielle au fichier de broderie (DST en premier), avec contrôle manuel à chaque étape.

- **Langage** : C++ moderne (C++23, minimum requis C++20 pour les contributeurs)
- **Plateformes** : Windows 10/11, Linux x86-64 et macOS 13.3+ (Apple et Intel), avec la même interface
- **Licence** : [Apache-2.0](LICENSE) — voir [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md)
- **Interface** : Qt 6 Quick (LGPL, liaison dynamique) — le cœur ne dépend jamais de Qt
- **Fonctionnement** : local, sans compte ni télémétrie ; le compagnon IA, facultatif, est le seul à utiliser le réseau

Les variantes du logo et leurs règles d’usage figurent dans le [guide de marque](resources/brand/README.md).

## Installer sans compiler

Les binaires Windows sont sur la page [Releases](https://github.com/ElZacho200a/OpenStitch/releases) :
installeur `OpenStitchStudio-Setup-X.Y.Z.exe` pour chaque version `vX.Y.Z`, et release « Dernier build (main) »
(ZIP). Windows SmartScreen peut avertir (binaires non signés) : *Informations complémentaires → Exécuter quand même*.
Détails, emplacement des préférences et de la sauvegarde automatique, désinstallation :
[docs/source/installation.md](docs/source/installation.md).

**Builds bêta** : dès que la compilation Windows réussit, les workflows CI et Release déposent un ZIP
`openstitch-beta-windows-x64` dans **Actions → exécution concernée → Artifacts** (conservé 30 jours, même si les
tests échouent ensuite). Décompressez **tout** le ZIP et lancez `desktop_v2/studio/Release/openstitch.exe` (Studio, l'application par défaut ; l'ancienne V1 Widgets est `openstitch-v1.exe`, compilée avec `-DOPENSTITCH_BUILD_LEGACY_V1=ON`) (les DLL et plugins
voisins sont nécessaires). Ces builds ne sont pas forcément validés par les tests.

**Studio sous Linux et macOS** : la même application, avec la même interface, est publiée dans la release
« Dernier build (main) », puis avec chaque version à partir de la prochaine :

| Fichier | Système |
|---|---|
| `OpenStitchStudio-X.Y.Z-linux-x86_64.AppImage` | Linux x86-64, glibc ≥ 2.39 (Ubuntu 24.04, Mint 22, Fedora 40…) : rendre exécutable et lancer |
| `OpenStitchStudio-X.Y.Z-linux-x86_64.tar.gz` | idem, à extraire ; `install-desktop-entry.sh` l'ajoute au menu |
| `OpenStitchStudio-X.Y.Z-macos-arm64.dmg` | macOS ≥ 13.3, puce Apple |
| `OpenStitchStudio-X.Y.Z-macos-x86_64.dmg` | macOS ≥ 13.3, processeur Intel |

L'application macOS n'est pas signée par un compte développeur Apple : au premier lancement, autorisez-la dans
*Réglages Système ▸ Confidentialité et sécurité ▸ Ouvrir quand même*. Détails :
[docs/source/installation.md](docs/source/installation.md).

**Compiler Studio sous Linux ou macOS** : CMake ≥ 3.27, Ninja ou Make, compilateur C++23, vcpkg (`VCPKG_ROOT`) et
Qt 6.8.3 avec Qt Shader Tools (`QT_ROOT`). Paquets système : voir le job `studio-unix` de `.github/workflows/ci.yml`.

```bash
cmake --preset linux-studio            # ou macos-studio
cmake --build --preset linux-studio --parallel
./build/linux-studio/apps/desktop_v2/studio/openstitch
# Paquet (patchelf requis sous Linux) :
bash packaging/linux/package-studio.sh build/linux-studio/apps/desktop_v2/studio dist "$QT_ROOT"
bash packaging/macos/package-studio.sh build/macos-studio/apps/desktop_v2/studio dist "$QT_ROOT"
```

**CLI Linux x86-64 sans compilation** : pour installer automatiquement la version publiée,
téléchargez puis lancez
[`scripts/install-cli-linux.sh`](scripts/install-cli-linux.sh) (`~/.local/bin` par défaut,
SHA-256 et démarrage vérifiés). La release [Dernier build (main)](https://github.com/ElZacho200a/OpenStitch/releases/tag/latest)
fournit `openstitch-cli-linux-x86_64.tar.gz` et son `.sha256` après une publication Linux
réussie (via CI ou via le workflow indépendant « Publish Linux CLI », quotidien ou manuel).
En secours, l'installateur peut récupérer un artefact **main/push** avec un `gh` authentifié.
Le même tarball est aussi disponible dans **Actions → CI → Artifacts**
(`openstitch-cli-linux-x86_64`, conservé 30 jours après un run réussi).
Il contient l'exécutable `openstitch-cli`, ses dépendances dynamiques listées dans
`dependencies.txt`, les licences et les instructions. C'est la **CLI seule**, pas
l'application graphique ; construit sur Ubuntu 24.04, il nécessite un Linux x86-64
compatible (la compatibilité exacte, notamment glibc, se vérifie avec `ldd`).
Voir [Installer le client Linux](docs/source/installation.md#client-cli-linux-x86-64).

## État du projet

**Chaîne complète fonctionnelle, de l'image au fichier DST**, avec contrôle manuel à chaque étape :

1. import PNG/JPEG/BMP/TIFF/SVG, taille physique en millimètres ;
2. prétraitement non destructif (recadrage, symétries, rotations, luminosité/contraste, débruitage, quantification) ;
3. segmentation perceptuelle (CIELAB) en régions éditables (fusion, suppression, recoloration), segmentation par IA facultative ;
4. vectorisation (contours, trous, simplification, édition de nœuds) et outils de dessin (rectangle, ellipse, polygone, Bézier, main levée) ;
5. objets de broderie : **point droit/triple, remplissage tatami (dont directionnel), colonne satin** ;
6. **numérisation automatique** (image → objets éditables), en *formes pleines* ou en mode **Contours / Line Art** (dessins au trait) ;
7. **auto-satin par squelette** (« Créer un satin automatique ») — **expérimental, non validé sur machine** : il refuse
   les formes qui ne s'y prêtent pas et propose un tatami ;
8. **édition par groupes** : sélection multiple d'objets et de régions (Maj/Ctrl, rectangle), fusion, recoloration, déplacement, duplication et suppression d'un bloc ; **opérations sur les formes** (unir, soustraire, intersecter, couteau) ;
9. ordre de couture manuel et optimisé (par couleur / proximité, verrous) ;
10. **coupes DST** visibles par la machine (seuil réglable, coupe avant changement de fil, points d'arrêt, coupe finale) —
    **à tester sur votre machine** ;
11. analyse pré-export (points trop courts/longs, sauts, hors cadre) et simulation de couture animée ;
12. export/import **DST, PES, JEF, VP3 et EXP**, export SVG de diagnostic, échange DXF ;
13. format de projet **`.osp`** (sauvegarde/chargement complet), projets récents, sauvegarde automatique et récupération.

Undo/redo sur toutes les opérations. Un outil en ligne de commande, `openstitch-cli`, expose le même moteur sans
interface ([docs/source/cli.md](docs/source/cli.md)).

Le nombre de tests évolue à chaque commit : le chiffre à jour est celui de `ctest --preset msvc-release` (ou du dernier run CI).

Voir la [feuille de route de parité avec Hatch](docs/roadmap-parite-hatch.md) (état de chaque fonctionnalité), le [plan de livraison](specs/implementation-roadmap.md), la [roadmap d'origine](docs/phase0/08-roadmap-adr.md) (historique) et l'[étude de cadrage](docs/phase0/README.md).

> **Note honnête** : ce socle est complet et testé, mais n'a pas encore été validé sur une machine à broder réelle. Les heuristiques de compensation (tirage, densité), l'auto-satin par squelette et les conventions DST de certaines machines (coupes) demandent des essais terrain avant un usage en production.

## Compilation (développeurs)

Seul le chapitre [docs/source/installation.md](docs/source/installation.md) décrit la compilation (le fichier
[docs/build-windows.md](docs/build-windows.md) y renvoie). Deux voies :

**Voie rapide — `scripts\build.ps1` installe tout ce qui manque.** Le script liste les outils absents (CMake, Visual Studio
Build Tools + workload C++ ≈ 5 Go, vcpkg, Qt 6.8.3 via aqtinstall), **demande confirmation**, les installe — il écrit les variables
utilisateur `VCPKG_ROOT` et `QT_ROOT` — puis configure et compile Debug **et** Release :

```powershell
.\scripts\build.ps1                       # confirmer, installer l'outillage manquant, tout compiler
.\scripts\build.ps1 -Test                 # ... puis lancer les tests
.\scripts\build.ps1 -Yes                  # confirme d'avance (aucune invite)
.\scripts\build.ps1 -SkipBootstrap -Configuration Debug -Test   # poste déjà configuré : n'installe rien
.\scripts\build.ps1 -SkipBootstrap -Configuration Release -Jobs 4  # limite la compilation à 4 tâches parallèles
```

La compilation utilise par défaut tous les processeurs logiques disponibles,
entre projets et entre fichiers C++ d'un même projet. `-Jobs N` règle le nombre
maximal de tâches de compilation simultanées ; `-Jobs 1` permet de compiler en série.
Les workflows Windows CI et Release utilisent le même script ; le build Linux
utilise déjà `-j "$(nproc)"`.

**Voie manuelle** (vous installez vous-même l'outillage) :

```powershell
# Prérequis : Visual Studio 2022+ (C++), CMake ≥ 3.27, Git, vcpkg, Qt 6 (binaires officiels)
$env:VCPKG_ROOT = "C:\chemin\vers\vcpkg"
$env:QT_ROOT    = "C:\chemin\vers\Qt\6.8.3\msvc2022_64"

cmake --preset msvc
cmake --build --preset msvc-debug
ctest --preset msvc-debug
```

## Structure

```
apps/desktop   Application Qt (seule cible dépendant de Qt)
apps/cli       openstitch-cli : info / stats / digitize / dst2svg / osp2dst + diagnostics (sans interface graphique)
libs/
  core            unités fortes (µm/mm/px), ids, Result, logging
  geometry        chemins, simplification (Douglas-Peucker), booléens/offsets (Clipper2)
  image           chargement + prétraitement non destructif (OpenCV encapsulé)
  segmentation    quantification CIELAB, régions connexes à ids stables
  ai_segmentation catalogue de modèles et protocole du worker de segmentation par IA
  vectorization   régions → contours vectoriels propres
  document        modèle métier (projet, objets vectoriels et de broderie)
  stitch          commandes machine, statistiques
  stitch_generation  point droit/triple, tatami, satin, routage, retouches manuelles
  auto_satin      squelette, satinabilité, auto-satin par traversées orientées
  stitch_analysis    moteur de règles de validation, mesures de qualité
  thread_palette  catalogue de fils (pas encore relié à l'interface)
  optimization    ordre de couture (coût, stratégies)
  autodigitize    image → objets éditables automatiquement
  commands        undo/redo (Command pattern)
  formats         codec DST maison, SVG de diagnostic, DXF
  project_io      format projet .osp (JSON + ZIP)
tests/         tests unitaires par bibliothèque, intégration, CLI (ctest -R cli_) et gardes structurelles
docs/          Documentation (source/*.md compilée en PDF par docs/scripts/build-docs.ps1)
```

Le cœur (tout sauf `apps/desktop`) ne dépend jamais de Qt — vérifiable en compilant la CLI et via le job Linux de la CI.

## Contribuer

Le projet est conçu pour être contribuable : dépendances via vcpkg (manifeste versionné), presets CMake, CI. Voir [docs/source/contributing.md](docs/source/contributing.md) (prérequis, dont Python pour régénérer la documentation). Règle absolue : **aucun code copié d'un logiciel propriétaire ni d'une source incompatible Apache-2.0**.
