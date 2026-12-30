#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
# Translates a game of Seibu's V30 boards (Raiden, Raiden II, Raiden DX): its V30s' code and its sound Z80's become C++ in
# work/<game>/gen (tools/v30/recompv30.py, tools/z80/recompz80.py), and the game is built with it. Code that nothing fixed leads
# to (computed jumps, the interrupts' vectors) is found by running the game: the places the interpreter still had to run are
# noted in work/<game>/entries_v30.txt and entries_z80.txt.
#   tools/translatev30.sh ROMS [ROUNDS [FRAMES]]   (GAME=raiden, B=build/$GAME; ROUNDS 3 at most, fewer once one finds
#   nothing; 0: only translate from the places there. FRAMES 12000 each run; JOBS=4: runs side by side, and compilers; SEED=N: other made-up play)
# The runs of a round: the attract show, made-up play on coins, with ships lost and the game over, out of
# harm, and from each stage on.
set -e
cd "$(dirname "$0")/.."
ROMS=${1:?usage: tools/translatev30.sh ROMS [ROUNDS [FRAMES]]}
ROUNDS=${2:-3}
FRAMES=${3:-12000}
GAME=${GAME:-raiden}
B=${B:-build/$GAME}
JOBS=${JOBS:-4}
SEED=${SEED:-0}
W=work/$GAME
CFG=games/$GAME/game.cfg
BOARD=$(sed -n 's/^hardware = //p' "$CFG" | head -1)
grep -q '^seibucop_dx = 1' "$CFG" && BOARD=seibucop_dx
mkdir -p "$W"
build() {
    cmake -S . -B "$B" -G Ninja -DGAME="$GAME" -DCMAKE_BUILD_TYPE=Release > /dev/null
    ninja -j "$JOBS" -C "$B" spelunk-headless > "$W/build.log" || { tail -30 "$W/build.log" >&2; exit 1; }
}
translate() {
    python3 tools/v30/recompv30.py --board "$BOARD" --program "$W/program.bin" --entries "$W/entries_v30.txt" --out "$W/gen" --list "$W/v30.lst"
    python3 tools/z80/recompz80.py --program "$W/z80.bin" --opcodes "$W/z80.bin.opcodes" --entries "$W/entries_z80.txt" --out "$W/gen" \
        --limit 2000 --every --list "$W/z80.lst"
}
runs() {
    s=$((SEED * 100 + round * 10))
    echo "attract"
    echo "coins --auto $((s + 2))"
    echo "lose --auto $((s + 3)):700 --features free_play"
    echo "two --auto $((s + 4)) --features free_play,out_of_harm --system 900:5:0x20 --press 1000:9999:0x19:2"
    echo "play --auto $((s + 5)) --features free_play,out_of_harm"
    n=2
    while [ $n -le 15 ]; do
        echo "stage-$n --auto $((s + 5 + n)) --features free_play,out_of_harm,start_stage=$n"
        n=$((n + 1))
    done
}
count() { cat "$W/entries_v30.txt" "$W/entries_z80.txt" | wc -l | tr -d ' '; }
build
"$B/spelunk-headless" --game "$CFG" --roms "$ROMS" --frames 1 --dump-program "$W/program.bin" --dump-z80 "$W/z80.bin" 2> /dev/null
touch "$W/entries_v30.txt" "$W/entries_z80.txt"
round=0
while [ "$round" -lt "$ROUNDS" ]; do
    translate
    build
    before=$(count)
    # (a stage the game does not have: that run ends at once)
    runs | xargs -P "$JOBS" -L 1 sh -c 'name=$0; '"$B/spelunk-headless --game $CFG --roms '$ROMS' --frames $FRAMES"' \
        --record-v30-entries '"$W"'/new-$name.v30 --record-z80-entries '"$W"'/new-$name.z80 "$@" 2>&1 |
        grep -E "^(v30|z80) code" | sed "s/^/  $name: /"'
    sort -u "$W"/entries_v30.txt "$W"/new-*.v30 > "$W/entries.new" && mv "$W/entries.new" "$W/entries_v30.txt"
    sort -u "$W"/entries_z80.txt "$W"/new-*.z80 > "$W/entries.new" && mv "$W/entries.new" "$W/entries_z80.txt"
    rm -f "$W"/new-*.v30 "$W"/new-*.z80
    round=$((round + 1))
    echo "round $round: $before -> $(count) places"
    [ "$before" != "$(count)" ] || break
done
translate
build
ninja -j "$JOBS" -C "$B" > "$W/build.log" 2>&1 || true
