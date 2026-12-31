#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Assemble « OpenStitch Studio.app » (Qt inclus) et son image disque.
# Usage : bash packaging/macos/package-studio.sh DOSSIER_STUDIO_COMPILE DOSSIER_SORTIE QT_ROOT
# MACOS_SIGN_IDENTITY : identité « Developer ID Application ». Sans elle, signature ad hoc :
# l'application fonctionne, mais Gatekeeper demande une autorisation au premier lancement.
set -euo pipefail

if [[ $# != 3 ]]; then
    echo "Usage: bash $0 STUDIO_BUILD_DIRECTORY OUTPUT_DIRECTORY QT_ROOT" >&2
    exit 2
fi
build=$1
qt=$3
mkdir -p "$2"
out=$(cd "$2" && pwd)
repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
version=$(sed -n 's/.*kAppVersion = "\([^"]*\)".*/\1/p' "$repo/libs/core/include/openstitch/core/app_info.hpp")
arch=$(lipo -archs "$build/openstitch")
work=$(mktemp -d)
trap 'rm -rf "${work:?}"' EXIT
image="$work/image" # contenu de l'image disque
app="$image/OpenStitch Studio.app"
code="$app/Contents/MacOS"
resources="$app/Contents/Resources"
mkdir -p "$code" "$resources"

# Contents/MacOS : code seulement. Tout le reste dans Resources (install_paths.hpp).
cp "$build/openstitch" "$code/openstitch"
cp "$build/mcp/openstitch-mcp" "$code/openstitch-mcp"
for item in themes fonts tools licenses python; do
    cp -R "$build/$item" "$resources/$item"
done
sed "s/@VERSION@/$version/g" "$repo/packaging/macos/Info.plist.in" > "$app/Contents/Info.plist"
plutil -lint "$app/Contents/Info.plist"

make_icon() { # source 512 px, nom
    local set="$work/$2.iconset" size
    mkdir -p "$set"
    for size in 16 32 128 256; do
        sips -z $size $size "$1" --out "$set/icon_${size}x${size}.png" > /dev/null
        sips -z $((size * 2)) $((size * 2)) "$1" --out "$set/icon_${size}x${size}@2x.png" > /dev/null
    done
    cp "$1" "$set/icon_512x512.png"
    iconutil -c icns "$set" -o "$resources/$2.icns"
}
make_icon "$repo/resources/brand/exports/icone-neo-512.png" openstitch
make_icon "$repo/resources/brand/exports/icone-projet-512.png" openstitch-projet

"$qt/bin/macdeployqt" "$app" "-qmldir=$repo/apps/desktop_v2/studio/qml" \
    "-executable=$code/openstitch-mcp" -verbose=1

# Aucun chemin de la machine de construction ne doit rester.
while IFS= read -r -d '' file; do
    if file -b "$file" | grep -q 'Mach-O' &&
        otool -L "$file" | tail -n +2 | grep -E "^[[:space:]]+(/Users|/opt|/usr/local|$qt)"; then
        echo "Bibliothèque hors du paquet, demandée par $file" >&2
        exit 1
    fi
done < <(find "$app" -type f -print0)

identity=${MACOS_SIGN_IDENTITY:--}
options=(--force --sign "$identity")
if [[ $identity != - ]]; then
    options+=(--options runtime --timestamp)
fi
# De l'intérieur vers l'extérieur : modules Python et QML, bibliothèques, puis l'application.
while IFS= read -r -d '' file; do
    codesign "${options[@]}" "$file"
done < <(find "$resources" "$app/Contents/PlugIns" -type f \( -name '*.so' -o -name '*.dylib' \) -print0)
while IFS= read -r -d '' file; do
    codesign "${options[@]}" "$file"
done < <(find "$app/Contents/Frameworks" -mindepth 1 -maxdepth 1 -print0)
codesign "${options[@]}" "$code/openstitch-mcp"
codesign "${options[@]}" "$app"
codesign --verify --deep --strict --verbose=2 "$app"

ln -s /Applications "$image/Applications"
name="OpenStitchStudio-$version-macos-$arch.dmg"
# hdiutil échoue parfois (« Resource busy ») sur les machines de CI.
for attempt in 1 2 3; do
    if hdiutil create -volname "OpenStitch Studio" -srcfolder "$image" -format UDZO -ov "$out/$name"; then
        break
    fi
    [[ $attempt -lt 3 ]] || exit 1
    sleep 10
done
(cd "$out" && shasum -a 256 "$name" > "$name.sha256")
echo "Built $out/$name"
