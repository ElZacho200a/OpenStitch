# Installation et premier démarrage

Public : utilisateur débutant (sections 1 à 4), développeur (section 5).

OpenStitch Studio se **télécharge sans rien compiler** depuis la page *Releases*
du dépôt GitHub (<https://github.com/ElZacho200a/OpenStitch/releases>). La
compilation depuis les sources ne concerne que les développeurs
(section « 5. Compiler depuis les sources » plus bas et [Compilation et développement](build-system.md)).

## Systèmes supportés

| Système | Statut |
|---|---|
| Windows 10 / 11 (x64) | Cible principale (application complète) |
| Linux x86-64 (glibc ≥ 2.39 : Ubuntu 24.04, Mint 22, Fedora 40…) | Application complète, compilée, testée et lancée en CI ; pas encore essayée sur une machine d'utilisateur |
| macOS 13.3 ou plus récent (puce Apple ou Intel) | Application complète, compilée, testée et lancée en CI ; pas encore essayée sur une machine d'utilisateur |

L'interface est la même partout : mêmes écrans, mêmes panneaux, mêmes thèmes. Trois différences viennent du système :

- la police est *Segoe UI* sous Windows et *Selawik* ailleurs (Segoe UI n'est pas redistribuable ; Selawik
  a été dessinée par Microsoft avec les mêmes largeurs de lettres) ;
- sur Mac, les raccourcis notés *Ctrl* se font avec la touche **⌘** ;
- les boîtes *Ouvrir* et *Enregistrer* sont celles du système.

## 1. Installer sans compiler

Sur la page *Releases* du dépôt, trois sortes de téléchargements existent :

| Pièce jointe | Quand | Pour qui |
|---|---|---|
| `OpenStitchStudio-Setup-X.Y.Z.exe` (installeur) | publiée sur chaque version `vX.Y.Z` | **recommandé** : installation par utilisateur (sans droits administrateur), raccourci Bureau en option, désinstallation dans « Applications installées » |
| `openstitch-windows-x64.zip` | release « Dernier build (main) », remplacée à chaque validation de `main` | essayer la version la plus récente sans installer |
| ZIP `openstitch-beta-windows-x64` | onglet *Actions* → exécution concernée → *Artifacts* (30 jours) | builds bêta, **pas forcément validés par les tests** |
| `OpenStitchStudio-X.Y.Z-linux-x86_64.AppImage` ou `.tar.gz` | release « Dernier build (main) », puis chaque version après la 1.0.0 | Linux, application complète |
| `OpenStitchStudio-X.Y.Z-macos-arm64.dmg` / `-macos-x86_64.dmg` | idem | Mac à puce Apple / Mac Intel |
| `openstitch-cli-linux-x86_64.tar.gz` | release « Dernier build (main) » et artefacts CI après tests verts | client en ligne de commande Linux, sans interface graphique |

**Avec l'installeur** : lancez-le, choisissez la langue et le dossier, puis
démarrez *OpenStitch Studio* depuis le menu Démarrer. Pour mettre à jour, lancez
l'installeur de la nouvelle version par-dessus l'ancienne : vos projets et vos réglages
sont conservés. Chaque installeur est accompagné d'un fichier `.sha256` pour vérifier le
téléchargement (`Get-FileHash OpenStitchStudio-Setup-X.Y.Z.exe`).

**Avec un ZIP** : **décompressez tout le ZIP** (clic droit → *Extraire tout* ; ne
lancez pas l'exécutable depuis l'aperçu de l'archive), puis lancez
`desktop_v2\studio\Release\openstitch.exe`. Le dossier contient les DLL et les plugins Qt
dont l'application a besoin : **ne déplacez pas `openstitch.exe` seul**. L'outil
en ligne de commande `openstitch-cli.exe` est dans `cli\Release\` (voir
[Ligne de commande](cli.md)).

### Linux

**AppImage** : un seul fichier, rien à installer.

```bash
chmod +x OpenStitchStudio-*-linux-x86_64.AppImage
./OpenStitchStudio-*-linux-x86_64.AppImage
```

S'il refuse de démarrer faute de FUSE, ajoutez `--appimage-extract-and-run`.

**Archive** : extrayez-la à sa place définitive et lancez `./openstitch`. `./install-desktop-entry.sh`
ajoute Studio au menu des applications et lui associe les projets `.osp`, pour votre compte seulement et
sans `sudo` ; `./install-desktop-entry.sh --remove` annule.

Qt est inclus. Le système doit fournir OpenGL et X11 ou Wayland, présents sur tout bureau courant.
Avec l'AppImage, le serveur MCP du compagnon IA n'existe que pendant que Studio est ouvert : préférez
l'archive si vous l'utilisez depuis un autre logiciel.

### macOS

Ouvrez l'image disque et glissez **OpenStitch Studio** dans *Applications*. L'application n'est pas signée
par un compte développeur Apple : au premier lancement, macOS la bloque. Ouvrez alors *Réglages Système ▸
Confidentialité et sécurité*, puis **Ouvrir quand même**. Cette autorisation n'est demandée qu'une fois par
version. Un double-clic sur un projet `.osp` ouvre ensuite Studio.

### Vignettes dans l'Explorateur Windows

Après l'installation avec l'installeur, l'Explorateur et les boîtes *Ouvrir* de Windows montrent le
dessin brodé à la place de l'icône pour les projets `.osp` et les fichiers `.dst`, `.pes`, `.jef`,
`.vp3` et `.exp`. Choisissez un affichage en icônes moyennes ou plus grandes.

- Si un autre logiciel (Hatch, par exemple) affiche déjà les vignettes d'un de ces formats, les
  siennes sont conservées. Le logiciel qui ouvre vos fichiers machine ne change jamais.
- Un `.dst` ou un `.exp` ne contient pas les couleurs de fil : la vignette donne une couleur
  différente à chaque bloc, pas celle de vos bobines.
- La première vignette d'un gros projet `.osp` peut demander plusieurs secondes ; Windows la garde
  ensuite en mémoire. Un fichier illisible, ou un projet sans broderie, garde son icône.
- Si aucune vignette n'apparaît, décochez *Toujours afficher des icônes, jamais des miniatures* dans
  les options de l'Explorateur. Le ZIP n'installe pas les vignettes.
- Si le contrôle de compte d'utilisateur (UAC) de Windows est désactivé, comme dans Windows Sandbox,
  Windows ignore les vignettes installées pour un seul utilisateur : les fichiers gardent leur icône.

### Client CLI Linux x86-64

**Installation automatique sans compilation** (Linux x86-64 compatible glibc) :

```bash
curl -fL --retry 2 -o install-cli-linux.sh \
  https://raw.githubusercontent.com/ElZacho200a/OpenStitch/main/scripts/install-cli-linux.sh
bash install-cli-linux.sh
~/.local/bin/openstitch-cli --version
```

L'installateur refuse les archives dont l'empreinte SHA-256 ne correspond pas,
vérifie les dépendances et exécute `--version` / `--help` avant l'installation.
Il n'exige pas `sudo` et accepte `--install-dir /chemin/choisi`.
Si `~/.local/bin` n'est pas dans votre PATH, utilisez le chemin absolu ou
ajoutez ce dossier à votre PATH.

**Sources utilisées, dans cet ordre** : l'archive durable de la release
`latest`, puis, si `gh` est installé et authentifié, un artefact d'un run
CI **réussi sur `main` déclenché par push** (jamais un artefact de PR
non fiable). Un workflow GitHub Actions distinct publie/répare quotidiennement
la release Linux, indépendamment d'un nouveau push sur `main`; il accepte aussi
un déclenchement manuel dans Actions → Publish Linux CLI.
Sans release ni artefact main accessible, l'installateur échoue explicitement :
il faut compiler depuis les sources ou attendre la publication, et ne pas
faire passer un fichier synthétique pour un vrai binaire OpenStitch.

Sur [la release `latest`](https://github.com/ElZacho200a/OpenStitch/releases/tag/latest),
téléchargez `openstitch-cli-linux-x86_64.tar.gz` ainsi que
`openstitch-cli-linux-x86_64.tar.gz.sha256`. Ces fichiers ne sont publiés
qu'après le passage de la CI sur `main` ; en attendant, un build réussi sur
une PR est disponible dans *Actions → CI → Artifacts* (30 jours).

Dans un terminal Linux :

```bash
sha256sum -c openstitch-cli-linux-x86_64.tar.gz.sha256
tar -xzf openstitch-cli-linux-x86_64.tar.gz
cd openstitch-cli-linux-x86_64
./openstitch-cli --version
./openstitch-cli --help
# Image → projet .osp éditable :
./openstitch-cli project digitize image.png -o projet.osp --dpi 96
```

Le dossier extrait contient aussi `README.txt`, `dependencies.txt` et les
licences. Le binaire est compilé en Release sur Ubuntu 24.04, pour Linux x86-64.
Il dépend des bibliothèques système : `ldd ./openstitch-cli` permet de détecter
des dépendances absentes. Un Linux plus ancien ou une distribution sans glibc
peut ne pas le lancer. **Cette archive ne contient pas l'interface graphique** (voir *Linux* plus haut).
La documentation du CLI : [Ligne de commande](cli.md) et
[Projets .osp en ligne de commande](cli-project.md).

### Windows SmartScreen et « éditeur inconnu »

Les binaires ne sont **pas signés** (aucun certificat d'éditeur). Au premier
lancement, Windows SmartScreen peut afficher « Windows a protégé votre PC » ou
« Éditeur inconnu » : cliquez sur **Informations complémentaires**, puis
**Exécuter quand même**. Si vous préférez ne pas faire confiance au binaire,
compilez depuis les sources (section 5) : le code est entièrement public. Un
antivirus peut aussi mettre en quarantaine un ZIP téléchargé. L'application n'envoie rien
sur Internet, sauf si vous activez vous-même le [compagnon IA](ai-companion.md) avec votre
clé.

### Smart App Control bloque l'installation

Sur certains Windows 11 récemment installés, **Smart App Control** refuse tout programme non signé,
sans bouton pour continuer (« Une stratégie de contrôle d'application a bloqué ce fichier »). Le
réglage est dans *Sécurité Windows ▸ Contrôle des applications et du navigateur ▸ Smart App
Control*. Le désactiver réduit la protection de tout l'ordinateur, et Windows peut ne pas permettre
de le réactiver sans réinstallation. Nous ne conseillons pas de le faire seulement pour OpenStitch :
utilisez plutôt un autre ordinateur, ou attendez une version signée.

### Si une DLL est introuvable

« Le programme ne peut pas démarrer car `Qt6Core.dll` (ou `opencv_*.dll`,
`VCRUNTIME140.dll`…) est introuvable » signifie en général que l'exécutable a été
copié **sans ses voisins** ou lancé depuis l'archive non extraite. Extrayez le
ZIP en entier, ou réinstallez avec l'installeur. Le runtime Visual C++
(`VCRUNTIME140*.dll`, `MSVCP140*.dll`) est livré avec l'application depuis la version 1.0.0.

## 2. Premier démarrage

Lancez *OpenStitch Studio*. L'écran d'accueil propose de partir d'une image, d'un texte, d'un
fichier ou d'une forme. Continuez avec le [Guide de prise en main](getting-started.md).

## 3. Où l'application range ses données

| Quoi | Où (Windows) | Contenu |
|---|---|---|
| Vos fichiers | là où vous les enregistrez | projets `.osp` et fichiers machine exportés |
| Réglages | `%APPDATA%\OpenStitch Studio\` | préférences, projets récents, disposition, cadres, thèmes et nuanciers importés |
| Sauvegarde automatique | `%APPDATA%\OpenStitch Studio\autosave\` | une copie du document modifié, écrite chaque minute |
| Journal d'usage | `%LOCALAPPDATA%\OpenStitch\usage\` | outils et commandes utilisés, **sur votre ordinateur seulement** ; se désactive dans *Préférences ▸ Usage* (voir [Journal d'usage](usage-log.md)) |
| Clé du compagnon IA | Gestionnaire d'identifiants Windows, trousseau de macOS ou trousseau du bureau Linux | seulement si vous en enregistrez une |

Sous Linux et macOS, `%APPDATA%\OpenStitch Studio\` devient `~/.local/share/OpenStitch Studio/` et
`~/Library/Application Support/OpenStitch Studio/`.

Après un arrêt anormal, Studio propose au démarrage suivant de **récupérer** le travail interrompu.

**Réinitialiser les réglages** : fermez l'application et renommez le dossier
`%APPDATA%\OpenStitch Studio`.

## 4. Désinstaller

- **Installeur** : *Paramètres → Applications → Applications installées* →
  OpenStitch Studio → Désinstaller.
- **ZIP** : supprimez le dossier extrait.
- **Linux** : `./install-desktop-entry.sh --remove` si vous l'avez utilisé, puis supprimez le dossier ou l'AppImage.
- **macOS** : mettez *OpenStitch Studio* à la corbeille.
- La désinstallation retire aussi la clé du compagnon IA. Elle conserve vos réglages : supprimez si
  vous le souhaitez les dossiers `%APPDATA%\OpenStitch Studio`, `%APPDATA%\OpenStitch` et
  `%LOCALAPPDATA%\OpenStitch`. Vos projets `.osp` ne sont jamais supprimés.

## 5. Compiler depuis les sources (développeurs)

À réserver aux contributeurs, ou pour ne pas utiliser de binaire non signé. Deux
voies :

**Voie rapide : `scripts\build.ps1`.** Elle **installe tout ce qui manque** : le
script liste d'abord les outils absents (CMake, Visual Studio Build Tools et son
workload C++ — environ 5 Go —, vcpkg, Qt 6.8.3 via `aqtinstall`), **demande
confirmation**, puis les installe et écrit les variables utilisateur
`VCPKG_ROOT` et `QT_ROOT` de façon permanente avant de compiler Debug et Release.

```powershell
.\scripts\build.ps1 -Test            # confirmer l'installation, tout compiler, lancer les tests
.\scripts\build.ps1 -Yes             # confirme d'avance (aucune invite)
.\scripts\build.ps1 -SkipBootstrap   # poste déjà configuré : n'installe rien
```

**Voie manuelle** (équivalent détaillé de ce que fait le script) :

| Outil | Version | Rôle |
|---|---|---|
| Visual Studio 2022 ou plus récent (charge « Développement Desktop C++ ») | MSVC v143+ | Compilateur |
| CMake | ≥ 3.27 | Configuration du build |
| Git | récent | Récupération du code et de vcpkg |
| vcpkg | bootstrappé | Dépendances (OpenCV, Clipper2, …) |
| Qt | 6.8 LTS, binaires `msvc2022_64` | Interface graphique |
| Espace disque | ~10 Go | vcpkg compile OpenCV au premier configure |

1. Installer vcpkg et définir `VCPKG_ROOT` :

```powershell
git clone https://github.com/microsoft/vcpkg.git C:\dev\vcpkg
C:\dev\vcpkg\bootstrap-vcpkg.bat -disableMetrics
setx VCPKG_ROOT C:\dev\vcpkg
```

2. Installer Qt 6.8 (sans compte, via `aqtinstall`) et définir `QT_ROOT` :

```powershell
python -m pip install --user aqtinstall
python -m aqt install-qt windows desktop 6.8.3 win64_msvc2022_64 -O C:\Qt -m qtimageformats
setx QT_ROOT C:\Qt\6.8.3\msvc2022_64
```

3. Configurer, compiler, tester (nouveau terminal pour prendre les variables) :

```powershell
cmake --preset msvc
cmake --build --preset msvc-debug
ctest --preset msvc-debug
```

Les exécutables produits :

- `build\msvc\apps\desktop_v2\studio\Debug\openstitch.exe` — application graphique ;
- `build\msvc\apps\cli\Debug\openstitch-cli.exe` — outil en ligne de commande.

Avertissement : au **premier** `cmake --preset msvc`, vcpkg compile OpenCV et
d'autres dépendances, ce qui peut prendre 10 à 30 minutes. Les compilations
suivantes réutilisent le cache binaire de vcpkg. Les problèmes de compilation
sont traités dans [Dépannage](troubleshooting.md) ; l'organisation du build dans
[Compilation et développement](build-system.md).

**Vérification** : `ctest --preset msvc-debug` doit rapporter **100 % de tests
réussis** ; `openstitch-cli.exe --version` affiche la version ;
`openstitch-cli.exe info une-image.png` affiche les métadonnées d'une image.

## Implémentation associée

- `.github/workflows/ci.yml`, `.github/workflows/release.yml` — builds bêta,
  release « latest » et installeur.
- `packaging/windows/installer.iss` — installeur Inno Setup (par utilisateur) ;
  `build-installer.ps1` le construit, `test-installer.ps1` l'essaie sur une machine jetable.
- `apps/shell_thumbnails/` — vignettes de l'Explorateur : dessin (`thumbnail.cpp`, sans API Windows)
  et enveloppe COM (`dll.cpp`).
- `cmake/OpenStitchRuntime.cmake` — runtime Visual C++ et licences livrés avec l'application.
- `apps/desktop_v2/studio/main.cpp` — nom d'application et dossier des réglages.
- `apps/desktop_v2/core/workspace_state.cpp` — sauvegarde automatique et projets récents.
- `scripts/build.ps1` — voie rapide ; `CMakePresets.json` — presets `msvc` et
  `linux-core` ; `vcpkg.json` — dépendances verrouillées par baseline.
