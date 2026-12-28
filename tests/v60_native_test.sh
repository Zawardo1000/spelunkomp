#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
# Every form of the V60's instructions, translated (tools/v60) and interpreted, must do the same on the same clocks
# (tests/v60_native_test.cpp). Needs no game.
#   tests/v60_native_test.sh [FOLDER]   (FOLDER: where it is built; a temporary one by default. JOBS=4 at once)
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
random.seed(60)
BASE = 0xE00000
mem = bytearray(b"\xCA" * (1 << 21))  # (RSR: where a jump goes)
places, at = [], 0x1000
def rnd(n):
    v = random.randrange(256 ** n)
    if random.random() < 0.5:  # (a small one, either sign)
        v = random.randrange(-64, 64) % 256 ** n
    return list(v.to_bytes(n, "little"))
def reg():
    return random.randrange(31)
KINDS = [(0, m) for m in range(7)] + [(0, 0xE0), (0, 0xF4)] + [(0, 0xE0 | n) for n in (16, 17, 18, 19, 24, 25, 26, 27, 28, 29, 30)] + \
        [(1, m) for m in range(6)] + [(1, 0x60 | m) for m in range(7)] + [(1, 0x100 | m) for m in (0, 1, 2, 3, 8, 9, 10, 11)]
WIDE = {0: 1, 1: 2, 2: 4, 3: 4}
def operand(kind, dim):
    """The bytes of an operand, and its m bit"""
    m, mode = kind
    if m == 0:
        if mode < 7:
            return m, [mode << 5 | reg()] + (rnd(WIDE[mode & 3]) if mode != 3 else [])
        if mode == 0xE0:
            return m, [0xE0 | random.randrange(16)]
        if mode == 0xF4:
            return m, [0xF4] + rnd([1, 2, 4, 4][dim])
        n = mode & 31
        return m, [mode] + (rnd(4) if n in (19, 27) else rnd(WIDE[n & 3]) * (2 if n >= 28 else 1))
    if mode < 3:
        return m, [mode << 5 | reg()] + rnd(WIDE[mode]) + rnd(WIDE[mode])
    if mode < 6:
        return m, [mode << 5 | reg()]
    if mode < 0x100:
        mode &= 7
        return m, [0xC0 | reg(), mode << 5 | reg()] + (rnd(WIDE[mode & 3]) if mode != 3 else [])
    mode &= 15
    return m, [0xC0 | reg(), 0xF0 | mode] + rnd(4 if mode & 3 == 3 else WIDE[mode & 3])
def put(*code):
    global at
    here = at + random.randrange(4)
    whole = list(code) + [0xCD, 0xCD]
    mem[here:here + len(whole)] = bytes(whole)
    places.append(here)
    at += 40
def two(op, d1, d2, only=None):
    for n, kind in enumerate(KINDS):
        for one, other in ((kind, random.choice(KINDS)), (random.choice(KINDS), kind)):
            m1, x = operand(one, d1)
            m2, y = operand(other, d2)
            put(op, 0x80 | m1 << 6 | m2 << 5 | random.randrange(32), *x, *y)
        m, x = operand(kind, d2)
        put(op, m << 6 | reg(), *x)
        m, x = operand(kind, d1)
        put(op, m << 6 | 0x20 | reg(), *x)
dims = {}
for base in (0x80, 0x88, 0x90, 0x98, 0xA0, 0xA8, 0xB0, 0xB8, 0x81, 0x91, 0xA1, 0xB1, 0x50, 0x51, 0x38, 0x39, 0x41):
    for d in range(3):
        dims[base + 2 * d] = (d, d)
for base in (0x89, 0x99, 0xA9, 0xB9):
    for d in range(3):
        dims[base + 2 * d] = (0, d)
for op in (0x87, 0x97, 0xA7, 0xB7, 0x2C, 0x2D, 0x13, 0x4A, 0x12, 0x02):
    dims[op] = (2, 2)
dims.update({0x08: (0, 0), 0x09: (0, 0), 0x0A: (0, 1), 0x0B: (0, 1), 0x0C: (0, 2), 0x0D: (0, 2), 0x19: (1, 0), 0x1B: (1, 1), 0x1C: (1, 2), 0x1D: (1, 2),
             0x29: (2, 0), 0x2B: (2, 1), 0x47: (0, 0), 0x40: (0, 2), 0x42: (1, 2), 0x44: (2, 2), 0x3F: (3, 3), 0x86: (2, 3), 0x96: (2, 3), 0xA6: (2, 3), 0xB6: (2, 3),
             0x49: (0, 2)})
for op, (d1, d2) in sorted(dims.items()):
    two(op, d1, d2)
for n in range(29):  # (the privileged registers)
    put(0x02, 0x80 | 0x20, 0xE0 | n % 16, 0x60 | reg())
    put(0x12, 0x80 | 0x40, 0x60 | reg(), 0xE0 | n % 16)
    put(0x12, 0x80, 0xF4, *rnd(4), 0xF4, n, 0, 0, 0)
for op in list(range(0x60, 0x70)) + list(range(0x70, 0x80)) + [0x48]:
    if op & 15 != 11:
        for _ in range(6):
            put(op, *rnd(1 if op < 0x70 and op != 0x48 else 2))
for op in (0xC6, 0xC7):
    for kind in range(8):
        for _ in range(8):
            put(op, kind << 5 | reg(), *rnd(2))
for op in (0x00, 0x10, 0xC8, 0xCD, 0xCA, 0xCC):
    put(op)
single = {0xD0: 0, 0xD2: 1, 0xD4: 2, 0xD6: 0, 0xD8: 0, 0xDA: 1, 0xDC: 2, 0xDE: 2, 0xE0: 0, 0xE2: 2, 0xE4: 2, 0xE6: 2, 0xE8: 0, 0xEA: 1, 0xEC: 2, 0xEE: 2,
          0xF0: 0, 0xF2: 1, 0xF4: 2, 0xF6: 2, 0xFA: 1}
for op, d in single.items():
    for kind in KINDS:
        for _ in range(3):
            m, x = operand(kind, d)
            put(op | m, *x)
open(out + "/program.bin", "wb").write(mem)
with open(out + "/entries.txt", "w") as f:
    f.write("".join("%X\n" % (BASE + p) for p in places))
PY
python3 tools/v60/recompv60.py --program "$OUT/program.bin" --base E00000 --entries "$OUT/entries.txt" --out "$OUT/gen" --list "$OUT/v60.lst"
# (the interpreter, with its refusals told to the test: tests/v60_native_test.cpp)
mkdir -p "$OUT/v60"
cp third_party/v60/* "$OUT/v60/"
{ echo '[[noreturn]] void v60_test_refused();'; sed -E 's/fprintf\(stderr, "V60 fatal: " __VA_ARGS__\); abort\(\);/v60_test_refused();/' third_party/v60/v60_core.cpp; } > "$OUT/v60/v60_core.cpp"
# (a few of its instructions, none of them translated, use what the one before left in its working variables: cleared before each
# here, so that both sides have the same)
sed -i.old -E 's/^int v60_core::exec1\(\) \{/& m_op1 = m_op2 = m_lenop1 = m_lenop2 = m_bamoffset = m_bamoffset1 = m_bamoffset2 = m_amout = m_modwritevalw = 0; m_flag1 = m_flag2 = m_amflag = m_instflags = m_subop = m_modwritevalb = 0; m_modwritevalh = 0;/' "$OUT/v60/v60_core.cpp"
grep -q 'exec1() { m_op1 = ' "$OUT/v60/v60_core.cpp"
sed -i.old 's/assert(0);/v60_test_refused();/' "$OUT/v60/am1.hxx"
grep -q 'v60_test_refused' "$OUT/v60/am1.hxx"
grep -q 'do { v60_test_refused' "$OUT/v60/v60_core.cpp"
CXX=${CXX:-c++}
flags="-std=c++20 -Imachine -Iruntime -Wno-unused-variable -Wno-unused-label -DNDEBUG" # (not optimised: quicker altogether)
ls "$OUT"/gen/*.cpp "$OUT/v60/v60_core.cpp" runtime/recomp_v60.cpp tests/v60_native_test.cpp |
    xargs -P "${JOBS:-4}" -I{} sh -c 'set -e; o="$2/$(basename "$1" .cpp).o"; case $1 in */v60_core.cpp) w=-w;; *) w=;; esac; $3 $w -c "$1" -o "$o"' sh {} "$OUT" "$CXX $flags"
$CXX -o "$OUT/v60-native-test" "$OUT"/*.o -lz
# (in four parts)
printf '%s\n' 0 1 2 3 | xargs -P "${JOBS:-4}" -I{} "$OUT/v60-native-test" "$OUT/program.bin" E00000 "$OUT/entries.txt" {}/4
