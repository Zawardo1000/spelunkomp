#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
# Every form of the V25's instructions, translated (tools/v25) and interpreted, must do the same on the same clocks
# (tests/v25_native_test.cpp). Needs no game.
#   tests/v25_native_test.sh [FOLDER]   (FOLDER: where it is built; a temporary one by default. JOBS=4 at once)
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
random.seed(25)
mem = bytearray(b"\xC3" * (1 << 19))  # (RET: where a jump goes; the memory from 80000 up)
places, at = [], 0x100
def rnd(n):
    return [random.randrange(256) for _ in range(n)]
def put(*code):
    global at
    if at & 0xFFFF > 0xFF00:
        at = (at & ~0xFFFF) + 0x10100
    here = at + random.randrange(4)
    mem[here:here + len(code)] = bytes(code)
    places.append((0x8000 + (here >> 16 << 12), here & 0xFFFF))
    at += 24
def modrms(regs=range(8), registers=True):
    """Every way of naming an operand, for each of `regs`"""
    for reg in regs:
        for mod in range(4 if registers else 3):
            for rm in range(8):
                yield [mod << 6 | reg << 3 | rm] + rnd(2 if mod == 2 or (mod == 0 and rm == 6) else 1 if mod == 1 else 0)
some = lambda: (random.randrange(8), random.randrange(8))
SEG = (0x26, 0x2E, 0x36, 0x3E)
STRINGS = (0x6C, 0x6D, 0x6E, 0x6F, 0xA4, 0xA5, 0xA6, 0xA7, 0xAA, 0xAB, 0xAC, 0xAD, 0xAE, 0xAF)
for op in range(0x40):
    if op & 7 < 4:
        for m in modrms(some()):
            put(op, *m)
        put(random.choice(SEG), op, *next(modrms([op >> 3])))
    elif op & 7 == 4:
        for _ in range(3): put(op, *rnd(1))
    elif op & 7 == 5:
        for _ in range(3): put(op, *rnd(2))
    elif op not in SEG and op != 0x0F:
        for _ in range(3): put(op)
for op in list(range(0x40, 0x62)) + list(range(0x90, 0x9A)) + list(range(0x9B, 0xA0)) + [0xC3, 0xCB, 0xCC, 0xCE, 0xCF, 0xD7, 0xF4, 0xF5, 0xF8, 0xF9, 0xFA, 0xFB, 0xFC, 0xFD] + list(range(0xEC, 0xF0)):
    for _ in range(3): put(op)
for op in list(range(0x70, 0x80)) + list(range(0xE0, 0xE8)) + list(range(0xB0, 0xB8)) + [0x6A, 0xA8, 0xCD, 0xD4, 0xD5, 0xEB]:
    for _ in range(3): put(op, *rnd(1))
for op in list(range(0xB8, 0xC0)) + list(range(0xA0, 0xA4)) + [0x68, 0xA9, 0xC2, 0xCA, 0xE8, 0xE9]:
    for _ in range(3): put(op, *rnd(2))
for seg in SEG:
    for op in range(0xA0, 0xA4): put(seg, op, *rnd(2))
    put(seg, 0xD7)
for op in (0x9A, 0xEA):
    for _ in range(4): put(op, *rnd(4))
for level in (0, 0, 1, 3):
    put(0xC8, 0x10, 0x00, level)
for op in list(range(0x84, 0x8C)) + [0x8D, 0x62, 0xC4, 0xC5, 0x66, 0xD8, 0xDC, 0xD0, 0xD1, 0xD2, 0xD3]:
    for m in modrms(registers=op not in (0x8D, 0x62, 0xC4, 0xC5)): put(op, *m)
for op in (0x8C, 0x8E):
    for m in modrms(range(4)): put(op, *m)
for op, n, regs in ((0x69, 2, some()), (0x6B, 1, some()), (0x80, 1, range(8)), (0x81, 2, range(8)), (0x82, 1, range(8)), (0x83, 1, range(8)), (0xC6, 1, (0,)), (0xC7, 2, (0,))):
    for m in modrms(regs): put(op, *m, *rnd(n))
for op in (0xC0, 0xC1):
    for m in modrms(): put(op, *m, random.choice((0, 1, 7, 8, 9, 15, 16, 17, 31, 200)))
for op in (0xF6, 0xF7):
    for m in modrms(): put(op, *m, *(rnd(op - 0xF5) if m[0] >> 3 & 7 < 2 else []))
for m in modrms((0, 1)): put(0xFE, *m)
for m in modrms(range(7)): put(0xFF, *m)
for op in range(0x10, 0x20):
    for m in modrms((0,)): put(0x0F, op, *m, *(rnd(1) if op & 8 else []))
for op in (0x28, 0x2A):
    for m in modrms((0,)): put(0x0F, op, *m)
for op in (0x20, 0x22, 0x26, 0x25, 0x91, 0x92, 0x9E):
    for _ in range(4): put(0x0F, op)
for op in (0x20, 0x22, 0x26):
    for seg in SEG: put(seg, 0x0F, op)
for op in (0x31, 0x33, 0x2D, 0x94, 0x95):
    for _ in range(12): put(0x0F, op, 0xC0 | random.randrange(64))
for op in (0x39, 0x3B):
    for _ in range(12): put(0x0F, op, 0xC0 | random.randrange(8), random.randrange(16))
for _ in range(24): put(0x0F, 0x9C, random.choice((0x00, 0x08, 0x10, 0x4C, 0x9C, 0xEB)), random.randrange(8), *rnd(1))
for op in STRINGS:
    for _ in range(2): put(op)
    for seg in SEG: put(seg, op)
    for rep in (0xF2, 0xF3, 0x64, 0x65):
        put(rep, op)
        put(random.choice(SEG), rep, op)
        put(rep, random.choice(SEG), op)
        put(0xB1, random.randrange(4), 0xB5, 0, rep, op)
assert at < len(mem)
open(out + "/program.bin", "wb").write(mem)
with open(out + "/entries.txt", "w") as f:
    f.write("".join("%04X:%04X\n" % p for p in places))
PY
python3 tools/v25/recompv25.py --program "$OUT/program.bin" --entries "$OUT/entries.txt" --out "$OUT/gen" --list "$OUT/v25.lst"
CXX=${CXX:-c++}
flags="-std=c++20 -Imachine -Iruntime -Wno-unused-variable" # (not optimised: quicker altogether)
ls "$OUT"/gen/*.cpp machine/v25.cpp runtime/recomp_v25.cpp tests/v25_native_test.cpp |
    xargs -P "${JOBS:-4}" -I{} sh -c 'set -e; o="$2/$(basename "$1" .cpp).o"; $3 -c "$1" -o "$o"' sh {} "$OUT" "$CXX $flags"
$CXX -o "$OUT/v25-native-test" "$OUT"/*.o -lz
# (in four parts at once)
printf '%s\n' 0 1 2 3 | xargs -P 4 -I{} "$OUT/v25-native-test" "$OUT/program.bin" "$OUT/entries.txt" {}/4
