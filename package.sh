#!/bin/sh
# Lays out the SD card files in dist/: copy the contents of dist/ to the card's roms/ports/ folder. Run ./build.sh first.
set -eu
cd "$(dirname "$0")"
[ -f build/antivirus.mipsel ] || { echo "package: run ./build.sh first" >&2; exit 1; }
D=dist/antivirus
mkdir -p "$D/gamedata" "$D/licenses"
cp build/antivirus.mipsel package/run.sh package/config.json "$D/"
cp package/PUT-GAME-FILES-HERE.txt "$D/gamedata/"
cp LICENSE "$D/licenses/port-MIT.txt"
sed -n '/^This software is available under 2 licenses/,$p' third_party/stb_vorbis.c > "$D/licenses/stb_vorbis.txt"
cp package/Anti-Virus.sh dist/
chmod +x "$D/run.sh" dist/Anti-Virus.sh
echo "package: dist/ is ready"
