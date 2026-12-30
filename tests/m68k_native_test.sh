#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
# Every form of the 68000's instructions, translated by itself (machine/m68k_execute.h) and interpreted, must do the same on
# the same clocks (tests/m68k_native_test.cpp). Needs no game.
#   tests/m68k_native_test.sh [FOLDER]   (FOLDER: where it is built; a temporary one by default. JOBS=4 at once)
set -e
cd "$(dirname "$0")/.."
OUT=${1:-}
if [ -z "$OUT" ]; then
    OUT=$(mktemp -d)
    trap 'rm -rf "$OUT"' EXIT
fi
mkdir -p "$OUT"
python3 - "$OUT" <<'PY'
import random, sys
sys.path.insert(0, "tools/m68k")
import m68k
random.seed(7)
# Each of the first words' 1,024 families (their upper ten bits) with every addressing mode, one of its registers
forms = {}
for high in range(1024):
    for mode in range(8):
        for reg in (range(5) if mode == 7 else [random.randrange(8)]):
            # (bits 9-11 mostly say which register: a part of those is enough, but in the groups where they say what to do)
            if (high >> 6) not in (0, 4, 14) and random.random() < 0.8:
                continue
            op = high << 6 | mode << 3 | reg
            words = [op] + [random.randrange(65536) for _ in range(4)]
            mem = bytearray(0x400) + b"".join(w.to_bytes(2, "big") for w in words) + bytes(16)
            insn = m68k.decode(mem, 0x400)
            if insn.text != "?":
                forms[op] = words[:insn.length // 2]
forms = sorted(forms.items())
files = 8
for n in range(files):
    with open("%s/known_%d.cpp" % (sys.argv[1], n), "w") as f:
        f.write('#include "m68k_execute.h"\nusing namespace spelunk;\n')
        for op, words in forms[n::files]:
            f.write("void one_%04X(M68K &c) { M68K::OneKnown<0x20000, %s>(c); }\n" % (op, ", ".join("0x%04X" % w for w in words)))
with open(sys.argv[1] + "/known.cpp", "w") as f:
    f.write('#include "native68k.h"\nusing namespace spelunk;\n')
    f.write("struct KnownOne { uint32_t address; NativeFn fn; std::vector<uint16_t> words; };\n")
    f.write("".join("void one_%04X(M68K &c);\n" % op for op, _ in forms))
    f.write("extern const KnownOne kKnown[];\nextern const size_t kKnownCount;\nconst KnownOne kKnown[] = {\n")
    f.write("".join("    {0x20000, one_%04X, {%s}},\n" % (op, ", ".join("0x%04X" % w for w in words)) for op, words in forms))
    f.write("};\nconst size_t kKnownCount = %d;\n" % len(forms))
print("%d forms" % len(forms))
PY
CXX=${CXX:-c++}
flags="-std=c++20 -O1 -Imachine -Iruntime"
ls "$OUT"/known*.cpp machine/m68k.cpp machine/m68k_020.cpp runtime/no_blocks68k.cpp runtime/recomp68k.cpp tests/m68k_native_test.cpp |
    xargs -P "${JOBS:-4}" -I{} sh -c 'set -e; o="$2/$(basename "$1" .cpp).o"; $3 -c "$1" -o "$o"' sh {} "$OUT" "$CXX $flags"
$CXX -o "$OUT/m68k-native-test" "$OUT"/*.o
"$OUT/m68k-native-test"
