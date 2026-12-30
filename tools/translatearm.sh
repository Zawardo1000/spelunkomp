#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
# Translates the ARM's programs of a PGM game that runs one (DoDonPachi II's IGS027A: the chip's own ROM and the cartridge's): they
# become C++ in work/<game>/gen (tools/arm/recomparm.py), beside the 68000's (tools/translate68k.sh), and the game is built with it.
# Code that nothing fixed leads to (tables of routines, returns) is found by running the game: the places the interpreter still had
# to run are noted in work/<game>/entries_arm.txt.
#   tools/translatearm.sh ROMS [ROUNDS [FRAMES]]   (GAME=ddp2, B=build/$GAME; ROUNDS 4 at most, fewer once one finds
#   nothing; 0: only translate from the places there. FRAMES 12000 each run; JOBS=4: runs side by side, and compilers;
#   SEED=N: other made-up play)
# The runs of a round: the attract show, made-up play on coins, with ships lost and the game over, two players, out of harm, and
# from each stage on.
set -e
cd "$(dirname "$0")/.."
ROMS=${1:?usage: tools/translatearm.sh ROMS [ROUNDS [FRAMES]]}
ROUNDS=${2:-4}
FRAMES=${3:-12000}
GAME=${GAME:-ddp2}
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
    python3 tools/arm/recomparm.py --rom "0:$W/arm_rom.bin" --rom "8000000:$W/arm_code.bin" --entries "$W/entries_arm.txt" --out "$W/gen" --list "$W/arm.lst"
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
count() { wc -l < "$W/entries_arm.txt" | tr -d ' '; }
build
"$B/spelunk-headless" --game "$CFG" --roms "$ROMS" --frames 1500 --dump-arm-program "$W/arm" 2> /dev/null
touch "$W/entries_arm.txt"
round=0
while [ "$round" -lt "$ROUNDS" ]; do
    translate
    build
    before=$(count)
    # (a stage the game does not have: that run ends at once)
    runs | xargs -P "$JOBS" -L 1 sh -c 'name=$0; '"$B/spelunk-headless --game $CFG --roms '$ROMS' --frames $FRAMES"' \
        --record-arm-entries '"$W"'/new-$name.arm "$@" 2>&1 |
        grep "^arm code" | sed "s/^/  $name: /"'
    sort -u "$W"/entries_arm.txt "$W"/new-*.arm > "$W/entries.new" && mv "$W/entries.new" "$W/entries_arm.txt"
    rm -f "$W"/new-*.arm
    round=$((round + 1))
    echo "round $round: $before -> $(count) places"
    [ "$before" != "$(count)" ] || break
done
translate
build
ninja -j "$JOBS" -C "$B" > "$W/build.log" 2>&1 || true
