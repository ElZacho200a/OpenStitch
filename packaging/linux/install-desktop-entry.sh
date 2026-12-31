#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Ajoute OpenStitch Studio au menu des applications et lui associe les projets .osp, pour
# l'utilisateur courant (sans sudo). À lancer depuis le dossier extrait, à sa place définitive.
# « --remove » annule.
set -euo pipefail

here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
data=${XDG_DATA_HOME:-$HOME/.local/share}
entry="$data/applications/openstitch-studio.desktop"
icon="$data/icons/hicolor/256x256/apps/openstitch-studio.png"
mime="$data/mime/packages/openstitch-studio.xml"

refresh() {
    update-mime-database "$data/mime" 2> /dev/null || true
    update-desktop-database "$data/applications" 2> /dev/null || true
}

if [[ ${1:-} == --remove ]]; then
    rm -f -- "$entry" "$icon" "$mime"
    refresh
    echo 'OpenStitch Studio retiré du menu.'
    exit 0
fi

mkdir -p -- "$(dirname -- "$entry")" "$(dirname -- "$icon")" "$(dirname -- "$mime")"
while IFS= read -r line; do
    if [[ $line == Exec=* ]]; then
        printf 'Exec="%s/openstitch" %%f\n' "$here"
    else
        printf '%s\n' "$line"
    fi
done < "$here/openstitch-studio.desktop" > "$entry"
cp -- "$here/openstitch-studio.png" "$icon"
cat > "$mime" <<'XML'
<?xml version="1.0" encoding="UTF-8"?>
<mime-info xmlns="http://www.freedesktop.org/standards/shared-mime-info">
  <mime-type type="application/x-openstitch-project">
    <comment>OpenStitch project</comment>
    <comment xml:lang="fr">Projet OpenStitch</comment>
    <glob pattern="*.osp"/>
  </mime-type>
</mime-info>
XML
refresh
echo 'OpenStitch Studio ajouté au menu des applications.'
