#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
# Builds the V25 test driver and runs it.
#   tools/v25test/run.sh v25                       the V25's own parts
#   tools/v25test/run.sh suite DIR [-v N] [-s] ... the SingleStepTests V20 suite (DIR = its v1_native folder)
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${V25TEST_OUT:-${TMPDIR:-/tmp}/v25test}
clang++ -O2 -std=c++20 -Wall -Wextra -Wno-unused-parameter -o "$out" "$here/v25test.cpp" "$root/machine/v25.cpp" "$root/runtime/recomp_v25.cpp" "$root/runtime/no_v25_blocks.cpp"
exec "$out" "$@"
