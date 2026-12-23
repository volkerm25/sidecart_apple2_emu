#!/bin/bash
# Builds tools/host/build/a2test: the Apple ][+ (rp/src/apple2/a2machine.c
# with Reload's 6502, never edited) and the picture converter (a2screen.c)
# for the PC.
set -Eeo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
OUT=$HERE/build
mkdir -p "$OUT"
gcc -std=c11 -O2 -Wall -Wextra -DA2_HOST_TEST -I"$ROOT/rp/src/apple2" \
    -I"$ROOT/third_party/reload-emulator/src" \
    "$HERE/a2test.c" "$ROOT/rp/src/apple2/a2machine.c" \
    "$ROOT/rp/src/apple2/a2screen.c" "$ROOT/rp/src/apple2/a2disk.c" \
    "$ROOT/rp/src/apple2/a2sound.c" -o "$OUT/a2test"
echo "built $OUT/a2test"
