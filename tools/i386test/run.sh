#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
# Builds the 80386 test driver and runs it.
#   tools/i386test/run.sh suite DIR [-v N] [-q] [OPCODE...]   the SingleStepTests 80386 real mode suite
#                                                              (DIR holds v1_ex_real_mode's *.MOO.gz and 80386.csv)
#   tools/i386test/run.sh pm                                   the hand-made protected mode tests
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${I386TEST_OUT:-${TMPDIR:-/tmp}/i386test}
clang++ -O2 -std=c++20 -Wall -Wextra -Wno-unused-parameter -o "$out" "$here/i386test.cpp" \
    "$root/machine/i386.cpp" "$root/machine/i386_ops.cpp" "$root/machine/i386_0f.cpp" -lz
exec "$out" "$@"
