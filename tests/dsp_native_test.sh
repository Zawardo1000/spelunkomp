#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
# Made-up instructions of the ST010 (a uPD96050 DSP), translated (tools/upd96050) and interpreted, must do the same
# (tests/dsp_native_test.cpp). Needs no game.
#   tests/dsp_native_test.sh [FOLDER]   (FOLDER: where it is built; a temporary one by default. JOBS=4 at once)
set -e
cd "$(dirname "$0")/.."
OUT=${1:-}
if [ -z "$OUT" ]; then
    OUT=$(mktemp -d)
    trap 'rm -rf "$OUT"' EXIT
fi
mkdir -p "$OUT/gen"
python3 - "$OUT" <<'PY'
import random, sys
random.seed(96050)
JUMPS = [0] + list(range(0x80, 0xB4)) + [0xB4, 0xB6, 0xB8, 0xBA, 0xBC, 0xBE, 0x100, 0x101, 0x140, 0x141, 0x1C0]
mem = bytearray()
for n in range(0x4000):
    kind = random.choice((0, 0, 0, 1, 2, 3))
    op = kind << 22 | random.randrange(1 << 22)
    if kind == 2:
        op = 2 << 22 | JUMPS[n % len(JUMPS)] << 13 | random.randrange(1 << 13)
    mem += op.to_bytes(3, "big") + b"\0"
open(sys.argv[1] + "/program.bin", "wb").write(mem)
open(sys.argv[1] + "/entries.txt", "w").write("".join("%X\n" % n for n in range(0x4000)))
PY
python3 tools/upd96050/recompdsp.py --program "$OUT/program.bin" --entries "$OUT/entries.txt" --out "$OUT/gen"
# (the interpreter reads and writes past the end of its RAM and its stack when a program tells it to: made to stay inside here)
cp third_party/upd96050.h "$OUT/"
sed -e 's/dataRAM\[regs\.dp/dataRAM[0x7ff \& regs.dp/g' -e 's/regs\.stack\[--regs\.sp\]/regs.stack[--regs.sp \& 0xf]/' third_party/upd96050.cpp > "$OUT/upd96050.cpp"
CXX=${CXX:-c++}
flags="-std=c++20 -Iruntime -Wno-unused-variable -Wno-unused-label" # (not optimised: quicker altogether)
ls "$OUT"/gen/*.cpp "$OUT/upd96050.cpp" runtime/recomp_dsp.cpp tests/dsp_native_test.cpp |
    xargs -P "${JOBS:-4}" -I{} sh -c 'set -e; o="$2/$(basename "$1" .cpp).o"; case $1 in */upd96050.cpp) w=-w;; *) w=;; esac; $3 $w -c "$1" -o "$o"' sh {} "$OUT" "$CXX $flags"
$CXX -o "$OUT/dsp-native-test" "$OUT"/*.o -lz
"$OUT/dsp-native-test" "$OUT/program.bin"
