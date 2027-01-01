#!/bin/sh
# Host tests of the mixer and save file: tests/run_unit_tests.sh <folder holding the two soundtrack .ogg files>
set -eu
here=$(cd "$(dirname "$0")/.." && pwd)
data=$(realpath "$1")
mkdir -p "$here/build"
gcc -std=gnu99 -O1 -g -w -fsanitize=address,undefined -I"$here/src" -I"$here/third_party" "$here/tests/unit_test.c" "$here/src/store.c" "$here/third_party/stb_vorbis.c" \
    -o "$here/build/unit_test" -lm -lpthread
cd "$here/build" && ./unit_test "$data"
