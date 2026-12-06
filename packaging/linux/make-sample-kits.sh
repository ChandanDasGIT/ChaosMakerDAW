#!/bin/bash
# Makes ChaosMaker-sample-kits.tar.xz (a sample-kits folder: the acoustic drum kit, the grand
# piano, the steel- and nylon-string guitars and the strings, each with its own licence file) and
# ChaosMaker-sample-kits.tar.xz.sha256 next to it. Both go in the repository's "sample-kits"
# release, replacing what is there; get-sample-kits.sh reads the checksum from it. Of each guitar
# only the samples the app plays go in: every note on the string a hand in first position plays
# it on, all three strengths. Of the strings, the sets the app plays (not the bass's sustain
# without vibrato).
# Usage: packaging/linux/make-sample-kits.sh <output folder>
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
project="$(cd "$here/../.." && pwd)"
mkdir -p "$1"
out="$(cd "$1" && pwd)"
kits="$project/resources/sample-kits"
guitars="AcousticGuitar/MetaSteelGuitar AcousticGuitar/MetaNylonGuitar"

strings="Strings/VSCO2CE"
for folder in "AccousticDrums/Gogodze_Phu_vol_II" "GrandPiano/SplendidGrandPiano" $guitars "$strings"; do
    [ -d "$kits/$folder" ] || { echo "Missing: $kits/$folder" >&2; exit 1; }
done
[ -f "$kits/AccousticDrums/Gogodze_Phu_vol_II/LICENSE" ] || { echo "The drum kit's licence file is missing." >&2; exit 1; }
[ -f "$kits/GrandPiano/SplendidGrandPiano/README.md" ] || { echo "The piano's README (its licence note) is missing." >&2; exit 1; }
for folder in $guitars "$strings"; do
    [ -f "$kits/$folder/LICENSE" ] || { echo "The licence file of $folder is missing." >&2; exit 1; }
done

# File names: <prefix>_String<LowE|A|D|G|B|HighE>_<strength>_<note><octave>_01.wav, "s" for sharp.
# The same choice as the app's: open strings E2 A2 D3 G3 B3 E4, frets 0-4, the high E above.
first_position() {
    awk 'BEGIN { split("C Cs D Ds E F Fs G Gs A As B", n, " "); for (i = 1; i <= 12; i++) semi[n[i]] = i - 1
                 split("LowE A D G B HighE", s, " "); split("40 45 50 55 59 64", o, " ")
                 for (i = 1; i <= 6; i++) { idx[s[i]] = i; open[i] = o[i] } }
         {
             f = $0; sub(/.*\//, "", f)
             if (!match(f, /_String[A-Za-z]+_/)) next
             str = substr(f, RSTART + 7, RLENGTH - 8)
             k = split(f, part, "_"); note = part[k - 1]
             if (!match(note, /[0-9]+$/)) next
             key = (substr(note, RSTART) + 1) * 12 + semi[substr(note, 1, RSTART - 1)]
             want = 0
             if (key >= 64) want = 6
             else for (i = 1; i <= 5; i++) if (key >= open[i] && key <= open[i] + 4) { want = i; break }
             if (want && idx[str] == want) print $0
         }'
}

list="$(mktemp)"
trap 'rm -f "$list"' EXIT
cd "$project/resources"
find sample-kits -type f ! -path 'sample-kits/AcousticGuitar/*' ! -path 'sample-kits/Strings/*' ! -path '*/.git/*' ! -name '.git*' | sort > "$list"
for folder in $guitars; do
    echo "sample-kits/$folder/LICENSE" >> "$list"
    picked="$(find "sample-kits/$folder" -maxdepth 1 -name '*.wav' | first_position | sort)"
    [ "$(printf '%s\n' "$picked" | grep -c .)" -ge 100 ] || { echo "Too few samples picked in $folder." >&2; exit 1; }
    printf '%s\n' "$picked" >> "$list"
done

# The strings: the folders backend/instruments/strings/stringslibrary.cpp reads.
echo "sample-kits/$strings/LICENSE" >> "$list"
for set in "Violin Section/susVib" "Violin Section/Spic" "Violin Section/Pizz" "Violin Section/Trem" \
           "Viola Section/susvib" "Viola Section/spic" "Viola Section/pizz" "Viola Section/trem" \
           "Cello Section/susvib" "Cello Section/spic" "Cello Section/pizzT" "Cello Section/trem" \
           "Solo Contrabass/SusVib" "Solo Contrabass/Spic" "Solo Contrabass/Pizz" "Solo Contrabass/Trem" \
           "Solo Violin/Arco Vib" "Solo Violin/spic" "Solo Violin/Pizz" "Solo Violin/Trem"; do
    picked="$(find "sample-kits/$strings/Strings/$set" -maxdepth 1 -name '*.wav' | sort)"
    [ "$(printf '%s\n' "$picked" | grep -c .)" -ge 10 ] || { echo "Too few samples in $strings/Strings/$set." >&2; exit 1; }
    printf '%s\n' "$picked" >> "$list"
done

archive="$out/ChaosMaker-sample-kits.tar.xz"
XZ_OPT=-T0 tar -cJf "$archive" -T "$list"
(cd "$out" && sha256sum ChaosMaker-sample-kits.tar.xz > ChaosMaker-sample-kits.tar.xz.sha256)
echo "Made $archive"
cat "$out/ChaosMaker-sample-kits.tar.xz.sha256"
