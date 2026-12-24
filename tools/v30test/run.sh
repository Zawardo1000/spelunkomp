#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
# Builds the V30's test and runs it.
#   tools/v30test/run.sh FOLDER [-v N] [-t] [-p] [FORM...]
#       FOLDER: nuV30's tests/v30/v0.1 (github.com/wickerwaka/nuV30). -v N: N misses of each form; -t: tries the bus's constants. -p: repeats are
#       stopped at every word (two CPUs in step)
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${V30TEST_OUT:-${TMPDIR:-/tmp}/v30test}
${CXX:-c++} -O2 -std=c++17 -pthread -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -o "$out" "$here/v30test.cpp"
exec "$out" "$@"
