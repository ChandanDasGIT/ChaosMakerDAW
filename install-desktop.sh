#!/bin/bash
# Adds the app built in this project to your app launcher as "Chaos Maker (dev build)", for your
# user only, next to an installed Chaos Maker without replacing it. It starts build-release/appChaosMaker
# or build/appChaosMaker, whichever was built last; run it again if you move the project or switch
# builds. Undo with uninstall-desktop.sh.
set -euo pipefail

id=io.github.chandandasgit.ChaosMaker.Dev
project="$(cd "$(dirname "$0")" && pwd)"
binary="$project/build/appChaosMaker"
release="$project/build-release/appChaosMaker"
if [ -x "$release" ] && { [ ! -x "$binary" ] || [ "$release" -nt "$binary" ]; }; then
    binary="$release"
fi
data="${XDG_DATA_HOME:-$HOME/.local/share}"
apps="$data/applications"
icons="$data/icons/hicolor/scalable/apps"

if [ ! -x "$binary" ]; then
    echo "Build the app first: $binary is missing." >&2
    exit 1
fi

# Desktop files quote arguments with "…"; inside them \, ", ` and $ are escaped.
quoted="\"$(printf '%s' "$binary" | sed -e 's/[\\"`$]/\\&/g')\""
# (escaped for sed's replacement text: \ & and the | delimiter)
sedEscape() { printf '%s' "$1" | sed -e 's/[\\&|]/\\&/g'; }

mkdir -p "$apps" "$icons"
install -m 644 "$project/resources/icons/icon.svg" "$icons/$id.svg"
sed -e "s|^Name=.*|Name=Chaos Maker (dev build)|" \
    -e "s|^Icon=.*|Icon=$id|" \
    -e "s|^Exec=.*|Exec=$(sedEscape "$quoted")|" -e "/^Exec=/a TryExec=$(sedEscape "$binary")" \
    "$project/packaging/linux/io.github.chandandasgit.ChaosMaker.desktop" > "$apps/$id.desktop"
chmod 644 "$apps/$id.desktop"

# Let launchers notice. (No icon cache: the user's icon folder has no theme index, so launchers
# read it directly.)
command -v update-desktop-database >/dev/null && update-desktop-database -q "$apps" || true

echo "Installed:"
echo "  $apps/$id.desktop"
echo "  $icons/$id.svg"
