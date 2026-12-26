#!/bin/bash
# Builds tools/host/build/a2test: the Apple ][+ and //e
# (rp/src/apple2/a2machine.c with Reload's 6502, never edited, and the
# 65C02 tools/gen_65c02.py generates from it) and the picture converter
# (a2screen.c) for the PC. Also the CPU tests: cputest6502, and
# cputest65c02 on the 65C02 that tools/gen_65c02.py generates, here with the
# Rockwell bit instructions, which Klaus Dormann's prebuilt
# 65C02_extended_opcodes_test.bin needs.
set -Eeo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
OUT=$HERE/build
mkdir -p "$OUT"
mkdir -p "$OUT/gen/chips" "$OUT/rockwell/chips"
python3 "$ROOT/tools/gen_65c02.py" \
    "$ROOT/third_party/reload-emulator/src/chips/mos6502cpu.h" \
    "$OUT/gen/chips/mos65c02cpu.h"
gcc -std=c11 -O2 -Wall -Wextra -DA2_HOST_TEST -I"$ROOT/rp/src/apple2" \
    -I"$ROOT/third_party/reload-emulator/src" -I"$OUT/gen" \
    "$HERE/a2test.c" "$ROOT/rp/src/apple2/a2machine.c" \
    "$ROOT/rp/src/apple2/a2screen.c" "$ROOT/rp/src/apple2/a2disk.c" "$ROOT/rp/src/apple2/a2woz.c" \
    "$ROOT/rp/src/apple2/a2sound.c" -o "$OUT/a2test"
python3 "$ROOT/tools/gen_65c02.py" --rockwell \
    "$ROOT/third_party/reload-emulator/src/chips/mos6502cpu.h" \
    "$OUT/rockwell/chips/mos65c02cpu.h"
gcc -std=c11 -O2 -Wall -Wextra -I"$ROOT/third_party/reload-emulator/src" \
    "$HERE/cputest.c" -o "$OUT/cputest6502"
gcc -std=c11 -O2 -Wall -Wextra -DCPU65C02 -I"$OUT/rockwell" \
    "$HERE/cputest.c" -o "$OUT/cputest65c02"
echo "built $OUT/a2test, $OUT/cputest6502, $OUT/cputest65c02"
