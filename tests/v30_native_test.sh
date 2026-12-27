#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
# Every form of the V30's instructions, translated (tools/v30) and interpreted, must do the same on the same clocks
# (tests/v30_native_test.cpp). Needs no game.
#   tests/v30_native_test.sh [FOLDER]   (FOLDER: where it is built; a temporary one by default)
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
out = sys.argv[1]
random.seed(30)
mem = bytearray(b"\xC3" * (1 << 20))  # (RET: where a jump goes)
places, at = [], 0x40000
segment = {0x26, 0x2E, 0x36, 0x3E}
prefixes = segment | {0xF0, 0xF2, 0xF3, 0x64, 0x65}
def put(*code):
    global at
    # (each with two more after it that go nowhere; at an odd place or an even one)
    tail = [random.choice([0x90, 0x40, 0x4B, 0xF8, 0x98]) for _ in range(2)]
    here = at + random.randrange(2)
    whole = list(code) + [random.randrange(256) for _ in range(6)] if len(code) < 8 else list(code)
    mem[here:here + len(whole) + 2] = bytes(whole + tail)
    ps = (here >> 4) - random.randrange(0x400)
    places.append((ps, here - ps * 16))
    at += 32
modrm = {o for o in range(0x40) if o & 7 < 4} | set(range(0x80, 0x90)) | {0x62, 0x69, 0x6B, 0xC0, 0xC1, 0xC4, 0xC5, 0xC6, 0xC7,
         0xD0, 0xD1, 0xD2, 0xD3, 0xF6, 0xF7, 0xFE, 0xFF}
for op in range(256):
    if op in prefixes or op == 0x0F:
        continue
    if op in modrm:
        for mod in range(4):
            for reg in range(8):
                for rm in ([6] if mod == 0 else []) + [random.randrange(8)]:
                    put(op, mod << 6 | reg << 3 | rm)
        for _ in range(4):
            put(random.choice(sorted(segment)), op, random.randrange(192))
    else:
        for _ in range(4):
            put(op)
        put(random.choice(sorted(segment)), op)
for op in range(0x100):
    if 0x10 <= op < 0x20 or op in (0x28, 0x2A):
        for mod in range(4):
            for _ in range(5):
                put(0x0F, op, mod << 6 | random.randrange(64))
for op in (0x6C, 0x6D, 0x6E, 0x6F, 0xA4, 0xA5, 0xA6, 0xA7, 0xAA, 0xAB, 0xAC, 0xAD, 0xAE, 0xAF):
    for rep in (0xF2, 0xF3, 0x64, 0x65):
        put(rep, op)
        put(random.choice(sorted(segment)), rep, op)
        put(0xB1, random.randrange(4), 0xB5, 0, rep, op)
for count in (0, 1, 7, 8, 9, 31, 200):
    for reg in range(8):
        put(0xC0, 0xC0 | reg << 3 | 1, count)
        put(0xC1, reg << 3 | 7, count)
for level in (0, 0, 1, 3):
    put(0xC8, 0x10, 0x00, level)
for base in (0, 1, 10, 255):
    put(0xD4, base)
open(out + "/program.bin", "wb").write(mem)
with open(out + "/entries.txt", "w") as f:
    for ps, ip in places:
        f.write("0 0:%04X:%04X\n" % (ps, ip))
PY
python3 tools/v30/recompv30.py --board flat --program "$OUT/program.bin" --entries "$OUT/entries.txt" --out "$OUT/gen" --list "$OUT/v30.lst"
CXX=${CXX:-c++}
flags="-std=c++20 -Imachine -Iruntime -Wno-unused-variable" # (not optimised: quicker altogether)
ls "$OUT"/gen/*.cpp machine/v30.cpp runtime/recomp_v30.cpp tests/v30_native_test.cpp |
    xargs -P "${JOBS:-4}" -I{} sh -c 'set -e; o="$2/$(basename "$1" .cpp).o"; $3 -c "$1" -o "$o"' sh {} "$OUT" "$CXX $flags"
$CXX -o "$OUT/v30-native-test" "$OUT"/*.o -lz
# (in four parts at once)
printf '%s\n' 0 1 2 3 | xargs -P 4 -I{} "$OUT/v30-native-test" "$OUT/program.bin" "$OUT/entries.txt" {}/4
