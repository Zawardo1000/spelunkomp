# Psikyo's SH-2 boards

The boards of Psikyo's later games (PS3-V1, PS5 and PS5V2, 1997 to 2001): a Hitachi SH-2 (SH7604) at 28.6 MHz with
1 MB of work RAM, Psikyo's PS6406B video chip (four tile layers that scale, and up to 1,024 sprites that scale and
blend, 5,120 colours), and a Yamaha YMF278B (OPL4) for music and samples. The frame is 60 Hz, 320 x 224, on a monitor
on its side.

The toolkit's fifth hardware: `hardware = psikyosh` in game.cfg, with `board = ps5` for the memory map of the PS5 and
PS5V2 (the PS3-V1's is not done yet). The build defines `SPELUNK_SH2` and `SPELUNK_PSIKYOSH`, and `Board` is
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
| Strikers 1945 III (`s1945iii`, 1999) | PS5V2 | credits 0x060678D8 |
| Dragon Blaze (`dragnblz`, 2000) | PS5V2 | credits 0x0606678C |

Both play from boot to their stages with sound, on the interpreter and on translated code (`tools/check.sh`: 6,000
frames, translated == interpreted). Their attract shows match MAME's frame for frame where compared (Strikers 1945
III at frames 700, 800, 1600 and 1700, its "GAME OVER" over the opening's clouds included: the game's own).

Each needs its EEPROM from the set: the game's settings and first scores. Dragon Blaze's is stored with the bytes of
each word swapped (`eeprom_swap = 1`). The region is the board's jumpers (`jumpers =`, JP4): Dragon Blaze's
01000000 is MAME's International Ver B., 00000000 Japan.

## Not done yet

- **Slowdown.** The SH-2 counts its instructions' own cycles and no memory waits, so busy scenes probably slow down
  less than on a board; there is no FPGA core of this board to measure against. The Slowdown row is hidden here
  until there is a model (runtime/features.cpp).
- The training features beyond free play (stage select, hit boxes, the ship's facts), the Board page's settings (the
  EEPROM's places for difficulty and lives, and the region), and the GPU drawing the picture itself.
- The other games on these boards: Gunbird 2 and Gunbarich (PS5), Strikers 1945 II, Sol Divide and Daraku Tenshi
  (PS3-V1).
