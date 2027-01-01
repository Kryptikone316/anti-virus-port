#!/bin/sh
# Runs the port under qemu-mipsel with a stand-in driver and a scripted pad:
#   tests/run_qemu_test.sh <pad script> <work dir> <frames> [frames to save, comma separated]
# <work dir>/gamedata must hold the game files; save.txt, log and frame-N.ppm are written there.
set -eu
here=$(cd "$(dirname "$0")/.." && pwd)
script=$(realpath "$1"); work=$(realpath "$2"); frames=$3; dump=${4:-}
TC=${SF3500_TC:-$HOME/handhelds/sf3000-work/buildroot/output/host}
QEMU=${QEMU:-qemu-mipsel-static}
SYSROOT=$TC/mipsel-buildroot-linux-gnu/sysroot

cd "$here"
"$TC/bin/mips-mti-linux-gnu-gcc" -mips32r2 -mhard-float -std=gnu99 -O2 -shared -fPIC tests/fake_driver.c -o build/fake_driver.so -lm
"$TC/bin/mips-mti-linux-gnu-gcc" -mips32r2 -mhard-float -std=gnu99 -O2 -w -Isrc -Iupstream -c tests/force_win.c -o build/force_win.o
OUT=build/test JOYKEY_SRC=tests/joykey_script.c LDEXTRA="$here/build/force_win.o -Wl,--wrap=do_game" ./build.sh >/dev/null

cd "$work"
TF_DRIVER="$here/build/fake_driver.so" PAD_SCRIPT="$script" FAKE_OUT="$work" FAKE_FRAMES="$frames" FAKE_DUMP="$dump" \
    FAKE_AUDIO_LOG="$work/audio.txt" "$QEMU" -L "$SYSROOT" "$here/build/test/antivirus.mipsel" > log.txt 2>&1 || echo "exit code $?"
cat log.txt
