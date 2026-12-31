#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Paquet Linux autonome de Studio (Qt inclus) : archive .tar.gz, et AppImage si APPIMAGETOOL
# désigne appimagetool (APPIMAGE_RUNTIME : son runtime ; sinon l'outil le télécharge).
# Usage : bash packaging/linux/package-studio.sh DOSSIER_STUDIO_COMPILE DOSSIER_SORTIE QT_ROOT
set -euo pipefail

if [[ $# != 3 ]]; then
    echo "Usage: bash $0 STUDIO_BUILD_DIRECTORY OUTPUT_DIRECTORY QT_ROOT" >&2
    exit 2
fi
build=$1
qt=$(cd -- "$3" && pwd)
mkdir -p -- "$2"
out=$(cd -- "$2" && pwd)
repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
version=$(sed -n 's/.*kAppVersion = "\([^"]*\)".*/\1/p' "$repo/libs/core/include/openstitch/core/app_info.hpp")
test -f "$qt/lib/libQt6Quick.so.6"
stage=$(mktemp -d)
trap 'rm -rf -- "${stage:?}"' EXIT
name="OpenStitchStudio-$version-linux-x86_64"
app="$stage/$name"
mkdir -p -- "$app/qt/lib" "$app/qt/plugins"

cp -- "$build/openstitch" "$app/openstitch"
cp -R -- "$build/themes" "$build/fonts" "$build/tools" "$build/licenses" "$build/python" \
    "$build/mcp" "$app/"
for dir in platforms platforminputcontexts platformthemes imageformats iconengines \
    xcbglintegrations egldeviceintegrations tls networkinformation generic \
    wayland-shell-integration wayland-decoration-client wayland-graphics-integration-client; do
    if [[ -d "$qt/plugins/$dir" ]]; then
        cp -R -- "$qt/plugins/$dir" "$app/qt/plugins/"
    fi
done
cp -R -- "$qt/qml" "$app/qt/qml"
printf '[Paths]\nPrefix = qt\n' > "$app/qt.conf"

# Bibliothèques Qt réellement demandées, plus les auxiliaires XCB / XKB souvent absentes d'un
# bureau (libxcb-cursor0 surtout). Le reste (OpenGL, glibc, X11, fontconfig) vient du système.
wanted="^$qt/lib/|/libxcb-(cursor|icccm|image|keysyms|render-util|util|xinerama|xkb)\.so|/libxkbcommon(-x11)?\.so"
added=1
while [[ $added == 1 ]]; do
    added=0
    while IFS= read -r lib; do
        base=$(basename -- "$lib")
        if [[ ! -e "$app/qt/lib/$base" ]]; then
            cp -L -- "$lib" "$app/qt/lib/$base"
            added=1
        fi
    done < <(find "$app" -type f \( -name '*.so*' -o -name openstitch \) -print0 |
        LD_LIBRARY_PATH="$qt/lib" xargs -0 ldd 2> /dev/null |
        awk '$2 == "=>" && $3 ~ /^\// {print $3}' | sort -u | grep -E "$wanted")
done

# RPATH (et non RUNPATH) : il vaut aussi pour les dépendances des bibliothèques chargées. Pas de
# LD_LIBRARY_PATH : les programmes lancés par Studio (terminal, Python) en hériteraient.
# shellcheck disable=SC2016 # $ORIGIN est lu par l'éditeur de liens dynamique
patchelf --force-rpath --set-rpath '$ORIGIN/qt/lib' "$app/openstitch"
patchelf --remove-rpath "$app/mcp/openstitch-mcp"
cp -- "$repo/packaging/linux/openstitch-studio.desktop" "$repo/packaging/linux/install-desktop-entry.sh" "$app/"
cp -- "$repo/resources/brand/exports/icone-neo-256.png" "$app/openstitch-studio.png"
chmod +x "$app/openstitch" "$app/mcp/openstitch-mcp" "$app/install-desktop-entry.sh"

if ldd "$app/openstitch" "$app/mcp/openstitch-mcp" | grep 'not found'; then
    echo 'Dépendance introuvable : paquet refusé.' >&2
    exit 1
fi

tar -C "$stage" -czf "$out/$name.tar.gz" "$name"
(cd -- "$out" && sha256sum "$name.tar.gz" > "$name.tar.gz.sha256")
echo "Built $out/$name.tar.gz"

if [[ -n ${APPIMAGETOOL:-} ]]; then
    ln -s openstitch "$app/AppRun"
    ln -s openstitch-studio.png "$app/.DirIcon"
    options=(--no-appstream)
    if [[ -n ${APPIMAGE_RUNTIME:-} ]]; then
        options+=(--runtime-file "$APPIMAGE_RUNTIME")
    fi
    ARCH=x86_64 APPIMAGE_EXTRACT_AND_RUN=1 "$APPIMAGETOOL" "${options[@]}" "$app" "$out/$name.AppImage"
    chmod +x "$out/$name.AppImage"
    (cd -- "$out" && sha256sum "$name.AppImage" > "$name.AppImage.sha256")
    echo "Built $out/$name.AppImage"
fi
