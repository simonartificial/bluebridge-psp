#!/bin/sh
# Puts the files of a release in a folder. Used by the build on GitHub.
#
#     ./package.sh <folder with PSP/ and SEPLUGINS/> <bluebridge-picow.uf2> <output folder>
set -e
root="$(cd "$(dirname "$0")" && pwd)"
psp="$(cd "$1" && pwd)"
mkdir -p "$3"
out="$(cd "$3" && pwd)"
cp "$2" "$out/bluebridge-picow.uf2"

{
    echo "BlueBridge"
    echo
    cat "$root/LICENSE"
    echo
    echo "It contains software from others, with these licences:"
    for f in "$root"/licenses/*.txt; do
        printf '\n\n======== %s ========\n\n' "$(basename "$f" .txt)"
        cat "$f"
    done
} > "$out/LICENSES.txt"

rm -f "$out/bluebridge-psp.zip"
(cd "$psp" && zip -qr "$out/bluebridge-psp.zip" PSP SEPLUGINS)
(cd "$out" && zip -q bluebridge-psp.zip LICENSES.txt)
for f in PSP/GAME/BlueBridge/EBOOT.PBP PSP/GAME/BlueBridge/bluebridge.prx \
         SEPLUGINS/bluebridge.prx LICENSES.txt; do
    unzip -tq "$out/bluebridge-psp.zip" "$f" > /dev/null
done
ls -l "$out"
