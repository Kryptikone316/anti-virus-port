#!/bin/sh
# Anti-Virus's game logic is Todd Cope's code and is not part of this repository. This script unpacks it, into upstream/, from
# the original Linux release: ./fetch_source.sh [anti-virus-1.0-linux.zip]   (without an argument it downloads the zip first)
set -eu
cd "$(dirname "$0")"

URL='https://www.t3-i.com/scripts/pages/download.php?id=35'
SHA256=c09cfb143e90a243b61f28752c69ccdd31bea5a04ea23e7645c01ca40f3d41f0
FILES='animate.c animate.h board.c board.h control.c control.h game.c game.h pill.c pill.h theme.h types.h'

ZIP=${1:-}
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
if [ -z "$ZIP" ]; then
    ZIP=$TMP/anti-virus-1.0-linux.zip
    curl -fsSL -o "$ZIP" "$URL"
fi
if ! echo "$SHA256  $ZIP" | sha256sum -c --status; then
    echo "fetch_source: $ZIP is not the anti-virus-1.0-linux.zip this port was built from (SHA-256 differs)" >&2
    exit 1
fi
mkdir -p upstream
for f in $FILES; do
    unzip -p "$ZIP" "antivirus/src/$f" > "upstream/$f"
done
echo "fetch_source: game source unpacked into upstream/"
