#!/bin/bash
# Removes what install-desktop.sh added. An installed Chaos Maker, your settings, projects and
# sample kits are kept.
set -euo pipefail

id=io.github.chandandasgit.ChaosMaker.Dev
data="${XDG_DATA_HOME:-$HOME/.local/share}"
apps="$data/applications"
icons="$data/icons/hicolor/scalable/apps"

for file in "$apps/$id.desktop" "$icons/$id.svg"; do
    if [ -e "$file" ]; then
        rm -f -- "$file"
        echo "Removed $file"
    fi
done

command -v update-desktop-database >/dev/null && update-desktop-database -q "$apps" || true
