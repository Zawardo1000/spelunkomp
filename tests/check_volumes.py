#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
"""Music volume and Effects volume on the 68000 boards and the PGM (game.cfg's music_voices): the music alone and the
effects alone add up to the whole sound, neither is silent, and the game runs the same at any setting.

    tests/check_volumes.py HEADLESS GAME [ROMS] [FRAMES]     (a build's spelunk-headless of that game's hardware)
"""
import array
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

headless, game = sys.argv[1:3]
roms = sys.argv[3] if len(sys.argv) > 3 else "../cv1k-roms"
frames = sys.argv[4] if len(sys.argv) > 4 else "5000"
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

with tempfile.TemporaryDirectory() as scratch:
    def run(volumes):
        wav, log = (os.path.join(scratch, volumes.replace(":", "-") + end) for end in (".wav", ".log"))
        subprocess.run([headless, "--game", f"{root}/games/{game}/game.cfg", "--roms", roms, "--cpu", "interpreter", "--z80",
                        "interpreter", "--auto", "1", "--frames", frames, "--volumes", volumes, "--wav", wav, "--hash-log", log],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        with open(wav, "rb") as f:
            samples = array.array("h", f.read()[44:])
        with open(log, "rb") as f:
            return samples, f.read()

    with ThreadPoolExecutor(3) as pool:
        (whole, h0), (music, h1), (effects, h2) = pool.map(run, ("100:100", "100:0", "0:100"))

bad = []
if not h0 or h0 != h1 or h0 != h2:
    bad.append("the game ran differently")
if not len(whole) == len(music) == len(effects):
    bad.append("the lengths differ")
clipped = off = 0
for w, m, e in zip(whole, music, effects):
    if max(abs(w), abs(m), abs(e)) >= 32767:
        clipped += 1
    elif abs(w - m - e) > 4: # (each half is rounded by itself)
        off += 1
if off:
    bad.append(f"{off} samples are not the sum of the two")
loud = {name: max(map(abs, s), default=0) for name, s in (("music", music), ("effects", effects))}
bad += [f"no {name} heard" for name, peak in loud.items() if peak < 500]
print(f"{game}: music to {loud['music']}, effects to {loud['effects']}, {clipped} clipped of {len(whole)}: {'; '.join(bad) or 'passed'}")
sys.exit(1 if bad else 0)
