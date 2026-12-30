#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
# Every form of the 386's instructions, translated (tools/i386) and interpreted, must do the same on the same clocks
# (tests/i386_native_test.cpp). Needs no game.
#   tests/i386_native_test.sh [FOLDER]   (FOLDER: where it is built; a temporary one by default. JOBS=4 at once)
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
random.seed(386)
mem = bytearray(b"\xC3" * (1 << 20))  # (RET: where a jump goes)
places, at = [], 0x40000
segment = [0x26, 0x2E, 0x36, 0x3E]
def put(*code):
    """The instruction at a made-up place, bytes for what it may still want, and two more after it that go nowhere"""
    global at
    here = at + random.randrange(4)
    fill = [random.randrange(256) for _ in range(10)]
    # (a displacement or a jump that stays near)
    whole = list(code) + fill
    mem[here:here + len(whole)] = bytes(whole)
    places.append(here)
    at += 40
def forms(*code):
    for _ in range(2):
        put(*code)
    put(0x66, *code)
    put(0x67, *code)
    put(0x66, 0x67, *code)
    put(random.choice(segment), *code)
def operands(*code, few=False):
    for mod in range(4):
        for reg in range(8):
            m = mod << 6 | reg << 3
            put(*code, m | random.randrange(8))
            put(0x66, *code, m | random.randrange(8))
            if not few:
                put(*code, m | 4, random.randrange(256))
                put(random.choice(segment + [0x67, 0x67, 0x64]), *code, m | random.randrange(8))
modrm = {o for o in range(0x40) if o & 7 < 4} | set(range(0x80, 0x90)) | {0x62, 0x63, 0x69, 0x6B, 0xC0, 0xC1, 0xC4, 0xC5, 0xC6, 0xC7,
         0xD0, 0xD1, 0xD2, 0xD3, 0xF6, 0xF7, 0xFE, 0xFF}
for op in range(256):
    if op in (0x26, 0x2E, 0x36, 0x3E, 0x64, 0x65, 0x66, 0x67, 0xF0, 0xF2, 0xF3, 0x0F):
        continue
    if op in modrm:
        operands(op)
    else:
        forms(op)
for op in range(256):
    if op in (0xA3, 0xAB, 0xB3, 0xBB, 0xBA, 0xA4, 0xA5, 0xAC, 0xAD, 0xAF, 0xB6, 0xB7, 0xBE, 0xBF, 0xBC, 0xBD):
        operands(0x0F, op)
    elif 0x90 <= op < 0xA0:
        operands(0x0F, op, few=True)
    elif 0x80 <= op < 0x90 or op in (0xA0, 0xA1, 0xA8, 0xA9):
        forms(0x0F, op)
for op in (0x6C, 0x6D, 0x6E, 0x6F, 0xA4, 0xA5, 0xA6, 0xA7, 0xAA, 0xAB, 0xAC, 0xAD, 0xAE, 0xAF):
    for rep in (0xF2, 0xF3):
        forms(rep, op)
for count in (0, 1, 7, 8, 9, 16, 17, 31, 32, 200):
    for reg in range(8):
        for op in (0xC0, 0xC1):
            put(op, 0xC0 | reg << 3 | 1, count)
            put(0x66, op, reg << 3 | 7, count)
for level in (0, 0, 1, 3):
    put(0xC8, 0x10, 0x00, level)
for base in (0, 1, 10, 255):
    put(0xD4, base)
# Code copied to RAM and run there (at 0x210000): run as it is, with a byte of it changed, and put back
def le(v):
    return (v & 0xFFFFFFFF).to_bytes(4, "little")
ram, routine = 0x90000, bytes([0x05]) + le(0x11) + bytes([0x31, 0xC3, 0xC3])  # (add eax,11 / xor ebx,eax / ret)
code = bytearray(b"\xFC\xB8" + le(1) + b"\xBB" + le(0))  # (cld / mov eax,1 / mov ebx,0)
code += b"\xBE" + le(0x210100) + b"\xB9" + le(0x210100 + len(routine)) + b"\xBF" + le(ram) + b"\x2B\xCE\xF3\xA4"
def call():
    global code
    code += b"\xE8" + le(ram - (0x210000 + len(code) + 5))
call()
for value in (0x22, 0x11):
    code += b"\xC6\x05" + le(ram + 1) + bytes([value])  # (mov byte [ram+1],value)
    call()
code += b"\xEB\xFE"  # (round and round)
mem[0x10000:0x10000 + len(code)] = code
mem[0x10100:0x10100 + len(routine)] = routine
open(out + "/program.bin", "wb").write(mem)
with open(out + "/entries.txt", "w") as f:
    f.write("".join("%X\n" % (0x200000 + p) for p in places))
with open(out + "/start.txt", "w") as f:
    f.write("".join("%X\n" % (0x200000 + p) for p in places + [0x10000]))
PY
python3 tools/i386/recompi386.py --program "$OUT/program.bin" --base 200000 --entries "$OUT/start.txt" --out "$OUT/gen" --list "$OUT/i386.lst"
CXX=${CXX:-c++}
flags="-std=c++20 -Imachine -Iruntime -Wno-unused-variable" # (not optimised: quicker altogether)
ls "$OUT"/gen/*.cpp machine/i386.cpp machine/i386_ops.cpp machine/i386_0f.cpp runtime/recomp_i386.cpp tests/i386_native_test.cpp |
    xargs -P "${JOBS:-4}" -I{} sh -c 'set -e; o="$2/$(basename "$1" .cpp).o"; $3 -c "$1" -o "$o"' sh {} "$OUT" "$CXX $flags"
$CXX -o "$OUT/i386-native-test" "$OUT"/*.o -lz
# (in four parts)
printf '%s\n' 0 1 2 3 | xargs -P "${JOBS:-4}" -I{} "$OUT/i386-native-test" "$OUT/program.bin" "$OUT/entries.txt" {}/4
