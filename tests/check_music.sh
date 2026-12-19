#!/bin/sh
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
# SPDX-License-Identifier: GPL-3.0-only
# Run from the repository root with a C++20 compiler, SDL 3, Python and ffmpeg.
set -eu
setfile=${1:-../cv1k-roms/mushisam.zip}
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
mkdir "$scratch/music"
cxx=${CXX:-c++}
python3 - "$setfile" "$scratch/sound.bin" <<'PY'
import sys
import zipfile

with zipfile.ZipFile(sys.argv[1]) as archive:
    files = {item.CRC: item for item in archive.infolist()}
    data = archive.read(files[0x138e2050]) + archive.read(files[0xe3d05c9f])
# U23 and U24, in chip byte order (runtime/romset.cpp).
rom = bytearray(data)
rom[0::2], rom[1::2] = data[1::2], data[0::2]
with open(sys.argv[2], "wb") as sound:
    sound.write(rom)
PY
ffmpeg -loglevel error -f lavfi -i 'sine=frequency=440:duration=0.54' -ac 2 -ar 44100 "$scratch/music/tune-1.mp3"
ffmpeg -loglevel error -f lavfi -i 'sine=frequency=660:duration=1.02' -ac 1 -ar 48000 "$scratch/music/tune-1-stage-2.mp3"
echo invalid > "$scratch/music/tune-2.mp3"
"$cxx" -std=c++20 tests/soundtrack_test.cpp port/soundtrack.cpp machine/ymz770.cpp machine/amm_decoder.cpp \
    $(pkg-config --cflags --libs sdl3) -o "$scratch/music-test"
"$scratch/music-test" "$scratch/music" "$scratch/sound.bin"
echo "CV1000 music passed"
