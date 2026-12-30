#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
# Translates the V25's program of a game on one of Toaplan's boards with one (Batsugun, V-Five, FixEight, Dogyuun): it becomes C++ in
# work/<game>/gen (tools/v25/recompv25.py), beside the 68000's (tools/translate68k.sh), and the game is built with it. The program
# is what the 68000 copies into the RAM they share. Code that nothing fixed leads to (tables of routines, the interrupts) is found
# by running the game: the places the interpreter still had to run are noted in work/<game>/entries_v25.txt.
#   tools/translatev25.sh ROMS [ROUNDS [FRAMES]]   (GAME=batsugun, B=build/$GAME; ROUNDS 4 at most, fewer once one finds
#   nothing; 0: only translate from the places there. FRAMES 12000 each run; JOBS=4: runs side by side, and compilers;
#   SEED=N: other made-up play)
# The runs of a round: the attract show, made-up play on coins, with ships lost and the game over, two players, out of harm, and
# from each stage on.
set -e
cd "$(dirname "$0")/.."
ROMS=${1:?usage: tools/translatev25.sh ROMS [ROUNDS [FRAMES]]}
ROUNDS=${2:-4}
FRAMES=${3:-12000}
GAME=${GAME:-batsugun}
B=${B:-build/$GAME}
JOBS=${JOBS:-4}
SEED=${SEED:-0}
W=work/$GAME
CFG=games/$GAME/game.cfg
mkdir -p "$W"
build() {
    cmake -S . -B "$B" -G Ninja -DGAME="$GAME" -DCMAKE_BUILD_TYPE=Release > /dev/null
    ninja -j "$JOBS" -C "$B" spelunk-headless > "$W/build.log" || { tail -30 "$W/build.log" >&2; exit 1; }
}
# (the chips with their opcodes scrambled: machine/toaplan_v25.h)
case $(sed -n 's/^board = //p' "$CFG") in vfive|dogyuun) TABLE="--opcodes nitro";; fixeight) TABLE="--opcodes ts001turbo";; *) TABLE=;; esac
translate() {
    python3 tools/v25/recompv25.py --program "$W/v25.bin" $TABLE --entries "$W/entries_v25.txt" --out "$W/gen" --list "$W/v25.lst"
}
runs() {
    s=$((SEED * 100 + round * 10))
    echo "attract"
    echo "coins --auto $((s + 2))"
    echo "lose --auto $((s + 3)):700 --features free_play"
    echo "two --auto $((s + 4)) --features free_play,out_of_harm --system 900:5:0x20 --press 1000:9999:0x19:2"
    echo "play --auto $((s + 5)) --features free_play,out_of_harm"
    n=2
    while [ $n -le 28 ]; do
        echo "stage-$n --auto $((s + 5 + n)) --features free_play,out_of_harm,start_stage=$n"
        n=$((n + 1))
    done
}
count() { wc -l < "$W/entries_v25.txt" | tr -d ' '; }
build
"$B/spelunk-headless" --game "$CFG" --roms "$ROMS" --frames 1500 --dump-z80 "1500:$W/v25.bin" 2> /dev/null
touch "$W/entries_v25.txt"
round=0
while [ "$round" -lt "$ROUNDS" ]; do
    translate
    build
    before=$(count)
    # (a stage the game does not have: that run ends at once)
    runs | xargs -P "$JOBS" -L 1 sh -c 'name=$0; '"$B/spelunk-headless --game $CFG --roms '$ROMS' --frames $FRAMES"' \
        --record-v25-entries '"$W"'/new-$name.v25 "$@" 2>&1 |
        grep "^v25 code" | sed "s/^/  $name: /"'
    sort -u "$W"/entries_v25.txt "$W"/new-*.v25 > "$W/entries.new" && mv "$W/entries.new" "$W/entries_v25.txt"
    rm -f "$W"/new-*.v25
    round=$((round + 1))
    echo "round $round: $before -> $(count) places"
    [ "$before" != "$(count)" ] || break
done
translate
build
ninja -j "$JOBS" -C "$B" > "$W/build.log" 2>&1 || true
