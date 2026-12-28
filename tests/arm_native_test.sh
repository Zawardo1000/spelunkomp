#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
# Every form of the ARM7's instructions, ARM and Thumb, translated (tools/arm) and interpreted, must do the same on the same clocks
# (tests/arm_native_test.cpp). Needs no game.
#   tests/arm_native_test.sh [FOLDER]   (FOLDER: where it is built; a temporary one by default. JOBS=4 at once)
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
random.seed(7)
low = bytearray((0xE12FFF1E).to_bytes(4, "little") * 256)  # (the vectors: BX LR)
arm, places = [], []
def put(*ops):
    places.append((0x08000000 + 4 * len(arm), False))
    arm.extend(list(ops) + [0xE12FFF1E])
for high in range(256):
    for middle in range(16):
        for _ in range(2):
            cond = 14 if random.random() < 0.7 else random.randrange(16)
            op = cond << 28 | high << 20 | random.randrange(1 << 20) & ~0xF0 | middle << 4
            if random.random() < 0.3:
                op |= 0xF000  # (the PC as the destination)
            if random.random() < 0.2:
                op |= 0xF0000
            if high >> 5 & 7 == 5:  # (a branch: near)
                op = op & 0xFF000000 | random.choice((random.randrange(64), 0x1000000 - random.randrange(1, 64)))
            put(op)
for cond in range(15):  # BX, MRS, MSR
    put(cond << 28 | 0x012FFF10 | random.randrange(16))
    for spsr in (0, 1 << 22):
        put(cond << 28 | 0x010F0000 | spsr | random.randrange(15) << 12)
        put(cond << 28 | 0x0120F000 | spsr | random.randrange(16) << 16 | random.randrange(16))
        put(cond << 28 | 0x0320F000 | spsr | random.randrange(16) << 16 | random.randrange(4096))
for n in range(40):  # (loops that only wait, and ones that do not)
    put(0xE3500000 | n, 0x1AFFFFFD)                 # cmp r0,#n / bne back
    put(0xE5910000 | n << 2, 0xE3100001, 0xEAFFFFFC)  # ldr r0,[r1,#] / tst r0,#1 / b back
    put(0xE2811001, 0xEAFFFFFD)                     # add r1,r1,#1 / b back
put(0xEAFFFFFE)
thumb = []
def putt(*ops):
    places.append((0x08100000 + 2 * len(thumb), True))
    thumb.extend(list(ops) + [0x4770])
for high in range(1024):
    for _ in range(4):
        putt(high << 6 | random.randrange(64))
for n in range(200):
    putt(0xF000 | random.randrange(2), 0xF800 | random.randrange(2048))
    putt(0xF000 if n & 1 else 0xF7FF, 0xF800 | random.randrange(2048))
for n in range(30):
    putt(0x2800 | n, 0xD1FD)
    putt(0x6808 | n << 6, 0x4208, 0xE7FC)
code = bytearray((0xE12FFF1E).to_bytes(4, "little") * (0x100000 // 4) + (0x4770).to_bytes(2, "little") * (0x100000 // 2))
code[:4 * len(arm)] = b"".join(op.to_bytes(4, "little") for op in arm)
code[0x100000:0x100000 + 2 * len(thumb)] = b"".join(op.to_bytes(2, "little") for op in thumb)
open(out + "/rom.bin", "wb").write(low)
open(out + "/code.bin", "wb").write(code)
with open(out + "/entries.txt", "w") as f:
    f.write("".join("%08X%s\n" % (at, " T" if t else "") for at, t in places))
PY
python3 tools/arm/recomparm.py --rom "0:$OUT/rom.bin" --rom "8000000:$OUT/code.bin" --entries "$OUT/entries.txt" --out "$OUT/gen" --list "$OUT/arm.lst"
CXX=${CXX:-c++}
flags="-std=c++20 -Imachine -Iruntime -Wno-unused-variable" # (not optimised: quicker altogether)
ls "$OUT"/gen/*.cpp machine/arm7.cpp runtime/recomp_arm.cpp tests/arm_native_test.cpp |
    xargs -P "${JOBS:-4}" -I{} sh -c 'set -e; o="$2/$(basename "$1" .cpp).o"; $3 -c "$1" -o "$o"' sh {} "$OUT" "$CXX $flags"
$CXX -o "$OUT/arm-native-test" "$OUT"/*.o -lz
# (in four parts at once)
printf '%s\n' 0 1 2 3 | xargs -P 4 -I{} "$OUT/arm-native-test" "$OUT" {}/4
