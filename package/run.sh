#!/bin/sh
set -u
cd "$(dirname "$0")" || exit 1
mkdir -p gamedata

# Output goes to log.txt, ending with an exit code line; the previous run's log is kept as log.prev.txt.
[ -f log.txt ] && cp log.txt log.prev.txt
rc=0
./antivirus.mipsel > log.txt 2>&1 || rc=$?
echo "EXIT CODE: $rc" >> log.txt
exit "$rc"
