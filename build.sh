#!/bin/sh
# Cross build for the Datafrog SF3500 (MIPS32r2, little endian, hard float): ./fetch_source.sh && ./build.sh
# -> build/antivirus.mipsel. SF3500_TC is the buildroot host directory of the Codescape toolchain.
set -eu
cd "$(dirname "$0")"

TC=${SF3500_TC:-$HOME/handhelds/sf3000-work/buildroot/output/host}
CC=$TC/bin/mips-mti-linux-gnu-gcc
OUT=${OUT:-build}
[ -f upstream/game.c ] || { echo "build: run ./fetch_source.sh first" >&2; exit 1; }
mkdir -p "$OUT"

FLAGS="-mips32r2 -mtune=74kc -mhard-float -std=gnu99 -O2 -Wall -Isrc -Iupstream -Ithird_party"
OBJS=
for f in upstream/animate.c upstream/board.c upstream/control.c upstream/game.c upstream/pill.c \
         src/main.c src/mini_allegro.c src/datafile.c src/mixer.c src/store.c src/notice.c src/font5x7.c third_party/stb_vorbis.c \
         src/sf3500/hwdisp.c src/sf3500/hwaudio.c ${JOYKEY_SRC:-src/sf3500/joykey.c}; do
    o=$OUT/$(basename "${f%.c}").o
    # The original sources and stb_vorbis are old code; their warnings are not ours to fix.
    case $f in upstream/*|third_party/*) quiet=-w ;; *) quiet= ;; esac
    "$CC" $FLAGS $quiet -c "$f" -o "$o"
    OBJS="$OBJS $o"
done
"$CC" $FLAGS $OBJS -o "$OUT/antivirus.mipsel" -lpthread -ldl -lm ${LDEXTRA:-}
"$TC/bin/mips-mti-linux-gnu-strip" "$OUT/antivirus.mipsel"
ls -l "$OUT/antivirus.mipsel"
