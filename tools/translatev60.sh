#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
# Translates a game of Seta's SSV board (Storm Blade, Twin Eagle II): its V60's code and its ST010's become C++ in
# work/<game>/gen (tools/v60/recompv60.py, tools/upd96050/recompdsp.py), and the game is built with it. Code that nothing fixed leads to (tables of routines, the interrupts)
# is found by running the game: the places the interpreter still had to run are noted in
# work/<game>/entries_v60.txt and entries_dsp.txt.
#   tools/translatev60.sh ROMS [ROUNDS [FRAMES]]   (GAME=stmblade, B=build/$GAME; ROUNDS 4 at most, fewer once one finds
#   nothing; 0: only translate from the places there. FRAMES 12000 each run; JOBS=4: runs side by side, and compilers;
#   SEED=N: other made-up play)
# The runs of a round: the attract show, made-up play on coins, with ships lost and the game over, two players, out of harm, and
# from each stage on.
set -e
cd "$(dirname "$0")/.."
ROMS=${1:?usage: tools/translatev60.sh ROMS [ROUNDS [FRAMES]]}
ROUNDS=${2:-4}
FRAMES=${3:-12000}
GAME=${GAME:-stmblade}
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
translate() {
    base=$(sed -n 's/^ssv_rom = //p' "$CFG")
    python3 tools/v60/recompv60.py --program "$W/program.bin" --base "$base" --entries "$W/entries_v60.txt" --out "$W/gen" --list "$W/v60.lst"
    python3 tools/upd96050/recompdsp.py --program "$W/dsp.bin" --entries "$W/entries_dsp.txt" --out "$W/gen" --list "$W/dsp.lst"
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
count() { cat "$W/entries_v60.txt" "$W/entries_dsp.txt" | wc -l | tr -d ' '; }
build
"$B/spelunk-headless" --game "$CFG" --roms "$ROMS" --frames 1 --dump-program "$W/program.bin" --dump-dsp "$W/dsp.bin" 2> /dev/null
touch "$W/entries_v60.txt" "$W/entries_dsp.txt"
round=0
while [ "$round" -lt "$ROUNDS" ]; do
    translate
    build
    before=$(count)
    # (a stage the game does not have: that run ends at once)
    runs | xargs -P "$JOBS" -L 1 sh -c 'name=$0; '"$B/spelunk-headless --game $CFG --roms '$ROMS' --frames $FRAMES"' \
        --record-v60-entries '"$W"'/new-$name.v60 --record-dsp-entries '"$W"'/new-$name.dsp "$@" 2>&1 |
        grep -E "^(v60|dsp) code" | sed "s/^/  $name: /"'
    sort -u "$W"/entries_v60.txt "$W"/new-*.v60 > "$W/entries.new" && mv "$W/entries.new" "$W/entries_v60.txt"
    sort -u "$W"/entries_dsp.txt "$W"/new-*.dsp > "$W/entries.new" && mv "$W/entries.new" "$W/entries_dsp.txt"
    rm -f "$W"/new-*.v60 "$W"/new-*.dsp
    round=$((round + 1))
    echo "round $round: $before -> $(count) places"
    [ "$before" != "$(count)" ] || break
done
translate
build
ninja -j "$JOBS" -C "$B" > "$W/build.log" 2>&1 || true
