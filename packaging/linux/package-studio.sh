#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
set -euo pipefail

if [[ $# != 2 && $# != 4 ]]; then
    echo "Usage: bash $0 STUDIO_BUILD_DIRECTORY OUTPUT_DIRECTORY [QT_ROOT QT_REDISTRIBUTION_NOTICES_DIR]" >&2
    exit 2
fi

repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT
name=openstitch-studio-linux-x86_64
app="$stage/$name"
mkdir -p -- "$app" "$2"
cp -- "$1/openstitch" "$app/openstitch.bin"
cp -R -- "$1/themes" "$1/tools" "$1/mcp" "$app/"
cp -- "$repo/LICENSE" "$repo/THIRD_PARTY_LICENSES.md" "$app/"
patchelf --remove-rpath "$app/openstitch.bin"
patchelf --remove-rpath "$app/mcp/openstitch-mcp"
if [[ $# == 4 ]]; then
    test -f "$3/lib/libQt6Quick.so.6"
    test -n "$(find "$4" -type f -print -quit)"
    mkdir -p "$app/qt/lib"
    cp -P -- "$3"/lib/libQt6*.so.6* "$3"/lib/libicu*.so.* "$app/qt/lib/"
    cp -R -- "$3/plugins" "$3/qml" "$app/qt/"
    cp -R -- "$4" "$app/qt/redistribution-notices"
fi
cat > "$app/openstitch" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
if [[ -d "$here/qt" ]]; then
    QT_ROOT="$here/qt"
fi
if [[ ! -f "${QT_ROOT:-}/lib/libQt6Quick.so.6" || ! -d "${QT_ROOT:-}/qml/QtQuick" ]]; then
    echo 'Set QT_ROOT to a Qt 6.8.3 Linux desktop installation with Qt Quick.' >&2
    exit 1
fi
export LD_LIBRARY_PATH="$QT_ROOT/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export QT_PLUGIN_PATH="$QT_ROOT/plugins"
export QML_IMPORT_PATH="$QT_ROOT/qml"
exec "$here/openstitch.bin" "$@"
EOF
chmod +x "$app/openstitch"
tar -C "$stage" -czf "$2/$name.tar.gz" "$name"
(cd -- "$2" && sha256sum "$name.tar.gz" > "$name.tar.gz.sha256")
