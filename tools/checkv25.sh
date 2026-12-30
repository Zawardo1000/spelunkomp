#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
# A game on one of Toaplan's boards with a V25, on the V25's translated code against the interpreter: the same run must give the same
# hash of the board (its RAM, the RAM shared with the V25, the V25's clocks) after every frame, the same sound sample for sample and the same
# state at the end (all of the V25's is in it), and two translated runs must repeat each other. Then the share of
# the V25's clocks that ran translated, which must be FLOOR % or more (99.5). The 68000 runs as it is built, the same each way.
#   tools/checkv25.sh ROMS [FRAMES [RUN OPTIONS...]]   (GAME=batsugun, B=build/$GAME, built; FRAMES 6000; by default three runs: the
#   attract show, made-up play on coins, and out of harm, with controls no translation was made from)
set -e
cd "$(dirname "$0")/.."
ROMS=${1:?usage: tools/checkv25.sh ROMS [FRAMES [RUN OPTIONS...]]}
FRAMES=${2:-6000}
shift; [ $# -gt 0 ] && shift
GAME=${GAME:-batsugun}
B=${B:-build/$GAME}
FLOOR=${FLOOR:-99.5}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
if [ $# -gt 0 ]; then
    echo "given $*" > "$T/runs"
else
    printf '%s\n' "attract" "coins --auto 990001" "play --auto 990003:300 --features free_play,out_of_harm" > "$T/runs"
fi
# (each run three ways: interpreted, translated, translated again; four at a time)
while read -r name options; do
    for way in interpreter native again; do
        echo "$name $way${options:+ $options}" # (no blank at the end: xargs would join the next line)
    done
done < "$T/runs" | xargs -P "${JOBS:-4}" -L 1 sh -c 'out='"$T"'/$0-$1; way=$1; shift; [ $way = interpreter ] || way=native
    '"$B/spelunk-headless --game games/$GAME/game.cfg --roms '$ROMS' --frames $FRAMES"' --v25 $way \
        --hash-log $out.hash --wav $out.wav --save-state '"$FRAMES"':$out.state "$@" 2> $out.log'
fail=0
while read -r name options; do
    for what in hash wav state; do
        cmp -s "$T/$name-interpreter.$what" "$T/$name-native.$what" || { echo "FAIL: $GAME, $name: translated and interpreted differ ($what) $(cmp "$T/$name-interpreter.$what" "$T/$name-native.$what" 2>&1 | sed 's/.*, //')"; fail=1; }
        cmp -s "$T/$name-native.$what" "$T/$name-again.$what" || { echo "FAIL: $GAME, $name: two translated runs differ ($what)"; fail=1; }
    done
    python3 - "$T/$name" "$GAME, $name" "$FLOOR" <<'PY' || fail=1
import re, sys
base, title, floor = sys.argv[1], sys.argv[2], float(sys.argv[3])
def read(way):
    text = open("%s-%s.log" % (base, way)).read()
    return [int(n) for n in re.search(r"v25 code: .*?; (\d+) cycles run translated, (\d+) interpreted", text).groups()], text
_, slow = read("interpreter")
(ran, left), fast = read("native")
shares = [("V25", 100 * ran / max(1, ran + left), "of %d clocks" % (ran + left))]
speed = [re.search(r"\(([\d.]+) fps\)", t)[1] for t in (slow, fast)]
print("%s: translated: %s; %s frames a second, interpreted %s" % (title, ", ".join("%s %.3f%% %s" % s for s in shares), speed[1], speed[0]))
low = [s[0] for s in shares if s[1] < floor]
if low:
    print("FAIL: under %g%%: %s" % (floor, ", ".join(low)))
sys.exit(bool(low))
PY
done < "$T/runs"
[ $fail = 0 ] && echo "checkv25: $GAME, $FRAMES frames a run: translated == interpreted (every frame, the sound, the state at the end), and repeatable"
exit $fail
