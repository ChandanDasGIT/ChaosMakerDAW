#!/bin/bash
# Downloads Chaos Maker's sample kits (the acoustic drum kit, the grand piano, the steel- and nylon-string
# guitars and the strings: a 900 MB download, 1.7 GB unpacked)
# into ~/.local/share/ChaosMaker/sample-kits, where the app finds them. install-app.sh runs it;
# with the AppImage, run it once yourself.
# The kits are in the repository's "sample-kits" release with their SHA-256 next to them; the download is
# checked against it before anything is unpacked. The installed kits keep that checksum, so running this
# again downloads only when the release holds newer kits.
#   KITS_URL / KITS_SHA256 replace the address and checksum (tests).
set -euo pipefail

url="${KITS_URL:-https://github.com/ChandanDasGIT/ChaosMakerDAW/releases/download/sample-kits/ChaosMaker-sample-kits.tar.xz}"
target="${XDG_DATA_HOME:-$HOME/.local/share}/ChaosMaker/sample-kits"
installed=""
[ -f "$target/.release" ] && installed="$(cat "$target/.release")"

if command -v curl >/dev/null 2>&1; then
    fetch() { curl -fsSL --retry 3 -o "$2" "$1"; }
    download() { curl -fL --retry 3 --progress-bar -o "$2" "$1"; }
elif command -v wget >/dev/null 2>&1; then
    fetch() { wget -q -O "$2" "$1"; }
    download() { wget -q --show-progress -O "$2" "$1"; }
else
    echo "Neither curl nor wget is installed: install one and run this again." >&2
    exit 1
fi

work="$(mktemp -d "${TMPDIR:-/tmp}/chaosmaker-kits-XXXXXX")"
trap 'rm -rf "$work"' EXIT

sha256="${KITS_SHA256:-}"
if [ -z "$sha256" ]; then
    if fetch "$url.sha256" "$work/kits.sha256" 2>/dev/null; then
        sha256="$(cut -d' ' -f1 < "$work/kits.sha256")"
    elif [ -n "$installed" ]; then
        echo "The sample kits are in $target (newer ones could not be looked for)."
        exit 0
    else
        echo "Could not reach the sample kits: nothing downloaded. Check the internet connection and try again." >&2
        exit 1
    fi
fi
if ! [[ "$sha256" =~ ^[0-9a-f]{64}$ ]]; then
    echo "The sample kits' checksum is not readable: nothing downloaded." >&2
    exit 1
fi
if [ "$installed" = "$sha256" ]; then
    echo "The sample kits are already in $target."
    exit 0
fi

echo "Downloading the sample kits (about 900 MB; 1.7 GB once unpacked)..."
download "$url" "$work/kits.tar.xz"
echo "$sha256  $work/kits.tar.xz" | sha256sum -c --quiet - \
    || { echo "The download is damaged or not the expected file: nothing unpacked." >&2; exit 1; }

mkdir -p "$work/unpacked"
tar -xJf "$work/kits.tar.xz" -C "$work/unpacked"
[ -d "$work/unpacked/sample-kits" ] || { echo "The archive holds no sample-kits folder." >&2; exit 1; }
echo "$sha256" > "$work/unpacked/sample-kits/.release"

# The new kits replace the old only once they are complete.
mkdir -p "$(dirname "$target")"
rm -rf "$target.old"
[ -e "$target" ] && mv "$target" "$target.old"
mv "$work/unpacked/sample-kits" "$target"
rm -rf "$target.old"
echo "The sample kits are in $target."
