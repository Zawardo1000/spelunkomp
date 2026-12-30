# Psikyo's SH-2 boards

The boards of Psikyo's later games (PS3-V1, PS5 and PS5V2, 1997 to 2001): a Hitachi SH-2 (SH7604) at 28.6 MHz with
1 MB of work RAM, Psikyo's PS6406B video chip (four tile layers that scale, and up to 1,024 sprites that scale and
blend, 5,120 colours), and a Yamaha YMF278B (OPL4) for music and samples. The frame is 60 Hz, 320 x 224, on a monitor
on its side.

The toolkit's fifth hardware: `hardware = psikyosh` in game.cfg, with `board = ps5` for the memory map of the PS5 and
PS5V2 and `board = ps3v1` for the PS3-V1's, whose parts are elsewhere (the data ROM at 0x02000000, the video chip at
0x03000000, the sound chip at 0x05000000, the controls and EEPROM at 0x05800000): its addresses are taken to the
PS5's as they arrive (machine/psikyosh.cpp, Ps3ToPs5). The build defines `SPELUNK_SH2` and `SPELUNK_PSIKYOSH`, and `Board` is
`PsikyoSh` (machine/board.h). It is the CV1000's SH-3 core built as an SH-2 (`SPELUNK_SH2`): the instructions, the
translator (tools/translate.py), the block runner and the translated code are the same; the SH-2's exception and
interrupt rules, and its on-chip devices, are its own (machine/sh2_onchip.cpp, from satrecomp).
`SPELUNK_CAVE68K` is not defined, so the game program takes the SH paths through port/main.cpp, with the board's own
parts from port/hw_psikyosh.h.

## What is where

| Piece | File |
|---|---|
| The SH-2: the SH-3 core with `SPELUNK_SH2` (its RAM and ROM areas, RTE, the vectors) | machine/sh3.*, machine/sh3_ops.h |
| The SH-2's on-chip devices: interrupts and vectors, the free-running timer, the divider, DMA, the bus and cache registers | machine/sh2_onchip.cpp |
| What the SH-2's bus and cache cost (the slowdown) | machine/sh2_timing.* |
| The training features the games share | runtime/psikyosh_game.h |
| The board: memory map, inputs, the EEPROM (a 93C56, 8 bits), the region jumpers, the frame and its interrupt, the YMF278B | machine/psikyosh.* |
| The PS6406B: sprites, the four layers (scroll, zoom, alpha and bank per layer or per line), the lines' fill and blend, priorities (the software model) | machine/psikyosh_video.cpp |
| The set: the program's two EPROMs (bytes swapped in each word), the data ROM, the graphics ROMs in pairs, samples, EEPROM | runtime/romset_psikyosh.cpp |
| The picture on the GPU: the software model's, sent each frame, turned and stretched (Toaplan 2's, at this board's size) | port/gpu_toaplan2.*, port/shaders/screen_tp2.frag |
| No window: runs, screenshots, hashes, RAM dumps, recordings for the translator, WAV | port/headless_psikyosh.cpp |

The memory map, the video chip's workings and the sound chip's mix are MAME's (psikyosh.cpp and psikyosh_v.cpp, BSD-3,
THIRD_PARTY_NOTICES.md). The YMF278B is ymfm's.

## The games

| Game | Board | Found |
|---|---|---|
| Strikers 1945 II (`s1945ii`, 1997) | PS3-V1 | credits 0x0600C3BE |
| Sol Divide (`soldivid`, 1997) | PS3-V1 | credits 0x0600B7F2 |
| Space Bomber (`sbomber`, 1998) | PS3-V1 | credits 0x0600C7C6 |
| Gunbird 2 (`gunbird2`, 1998) | PS5 | credits 0x0604C62C |
| Strikers 1945 III (`s1945iii`, 1999) | PS5V2 | credits 0x060678D8 |
| Dragon Blaze (`dragnblz`, 2000) | PS5V2 | credits 0x0606678C |

All six play from boot to their stages with sound, on the interpreter and on translated code (`tools/check.sh`:
6,000 frames, translated == interpreted). All but 0.002% of the blocks, at most, run translated once `tools/explore.sh` has been over a
game ([NATIVE.md](NATIVE.md) has each one's figure). Their attract shows match MAME's where compared: Strikers 1945 III frame for
frame at frames 700, 800, 1600 and 1700, its "GAME OVER" over the opening's clouds included (the game's own);
Strikers 1945 II the same scenes at 1000, 1600, 2200 and 3000, a few frames apart in their animations;
Gunbird 2 the same at 1000, 1500, 2300, 3900 and 4300, a few frames apart too; Sol Divide the same at MAME's 1400,
2200, 2900, 4100 and 5000, about 545 frames later here on a first boot, which shows "EEP-ROM NG!" for as long as it
writes its settings.

Sol Divide is the odd one. Its program runs from the ROM (the others copy theirs to RAM), its graphics files have the
bytes of each word the other way round (`tiles_swap = 1`), its screen is not turned (`rotate = 0`), and its
set has no EEPROM: the game writes its own. Shot and sword together cast the magic; the third button chooses which.

Space Bomber's set is version B (MAME's `sbomber`; its name shows only with the region at Japan). It has no bombs: the
second button catches enemies and throws them back.

The others need their EEPROMs from their sets: the game's settings and first scores. Dragon Blaze's is stored with the bytes of
each word swapped (`eeprom_swap = 1`). The region is the board's jumpers (`jumpers =`, JP4): Dragon Blaze's
01000000 is MAME's International Ver B., 00000000 Japan. Gunbird 2's two International versions are the other way
round (02000000 is Ver B.).

## The board's slowdown

The Slowdown row (Arcade perfect by default) works here: the SH-2's time is worked out from what its bus and cache do
(machine/sh2_timing.*), so a busy scene overruns its frame and the game shows the last picture again, as on a board.

- **Instructions** take the SH-2's own cycles, with its taken branches and the load that is used too soon.
- **The cache** (4 KB, four ways of 16-byte lines) is followed line by line, for code and data.
- **The bus** is what the games themselves ask for in the chip's bus registers as they start. Work RAM is fast-page
  DRAM (not SDRAM): 6 states for one access, 5 each when they follow on, 15 for a cache line, and a refresh every 452
  cycles. The program ROM is 32 bits wide at 7 states; the data ROM, the video chip and the sound chip have the widths
  and waits set for their areas.
- **Interrupts** cost their entry. Two things are not timed: waits a chip asks for itself past the programmed ones, and
  DMA (no game here uses it).

The bus and cache are from Hitachi's SH7604 hardware manual and the registers' values, the pipeline's rules from the
author's other SH-2 ports, where they were fitted to jotego's SH7604 model: no board has been measured, and there is
no FPGA core of this one to compare with, so how close it is to a real board is not known. In the first two stages it
makes a handful of frames late that run on time without it (frames 1900 to 9000: 7 and 1 in Dragon Blaze, 5 and 1 in
Strikers 1945 II, 6 and 1 in Strikers 1945 III). A frame counts as late when the game has not said its sprite list is
ready (bit 0 of the video register at 0x5FFDD) by the next vertical blank.

Gunbird 2 makes no frame late in the scenes tried (five runs of 9,000 to 11,000 frames, two in the second loop). It
counts its own idle turns each frame (0x0604000C), which tells how full a frame is: its busiest took about 73% of the
time with the memory counted, and 30% without. Sol Divide makes one frame late or none in six runs of 3,500 frames, each
from another stage.

Translated and interpreted code charge the same time at the same places (`TIMING=1 tools/check.sh`).

## The training features

Four of the games share an engine, so they share their features (runtime/psikyosh_game.h); each game's header has its
places and how they were found. Sol Divide and Space Bomber have their own (games/soldivid/src, games/sbomber/src),
described after them.

- **Start at stage**: any stage of both loops (7 each in Dragon Blaze and Gunbird 2, 8 in the Strikers). The engine keeps a stage
  number and, beside it, the order it shuffled the first stages into, so "Stage 1-3" is the third place, whichever
  stage the game puts there.
- **Straight to the boss**: the trip ends at the bosses' tunes (the Strikers, Gunbird 2) or a word that is 1 while a boss is on
  (Dragon Blaze).
- **Out of harm, Bombs and Ships never run out**: the ship's own count of safe frames (it blinks as the game has it),
  its bombs and its ships.
- **Hit boxes**: the engine's own lists, with no guess in them. Gunbird 2, Dragon Blaze and Strikers 1945 III keep groups
  of boxes by what they can touch, Strikers 1945 II one table. Checked by playing 18 games of 5,000 frames with made-up
  controls, from four stages or more of each: each time the ship was hit, a bullet's or an enemy beam's box met the ship's in
  that frame. An enemy whose touch only costs the ship power is shown as a body too.

Sol Divide:

- **Start at stage**: the first stage, then each part of the others by the map's names. The game goes by the map as after
  a first stage. Mattium and Pandione are the two the players choose between, and the other still comes next.
- **Straight to the boss**: the trip ends as the boss's life bar appears. The first stage has no boss, so from there it
  goes on to the next stage's.
- **Out of harm**: the game's second count of safe frames, the one without the blinking.
- **Life and Magic never run out**: the two bars, kept full.
- **Hit boxes**: the one table its hit test goes through. Six games of 4,100 frames from six stages: each of the 247 hits
  had an enemy's shot or blade on the player's box in that frame. An enemy's body only pushes, so it is not shown as one
  that hurts; a blade hurts once, and its box stays while the player reels.

Space Bomber (the engine of Strikers 1945 II):

- **Start at stage**: any of the four parts of its six worlds, "World 1-1" to "World 6-4". A boss is the second and the
  fourth part of each, so there is no Straight to the boss.
- **Out of harm, Ships never run out**: as the others'.
- **Hit boxes**: the engine's lists and its bullets. 23 games of 2,700 frames with made-up controls, one from each part
  after the first: in each of the 150 hits, a bullet's or an enemy's box met the ship's. An item's box is not shown.

`spelunk-headless` takes `--features NAME=VALUE,...`, `--boxes` (drawn on the shots) and `--peek ADDRESS:BYTES,...`
(values of RAM after each frame, and the boxes) for this.

## Not done yet

- The Board page's settings (the EEPROM's places for difficulty and lives, and the region), and the GPU drawing the
  picture itself.
- The other games on these boards, Gunbarich (PS5) and Daraku Tenshi (PS3-V1), are not shooting games.
