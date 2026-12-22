# Taito's F2 system

Taito's F2 (1989 to 1993): a 68000 at 12 MHz with 64 KB of work RAM, two layers of 8 x 8 tiles and one of text, sprites
that zoom, and a Z80 with a YM2610 for sound. The picture is 320 x 224 at 60.06 Hz. Boards of the family differ in their
chips; what is here is Gun Frontier's (1990), whose monitor stands on its side (`rotate = 270`).

`hardware = taitof2` in `game.cfg`. The build defines `SPELUNK_TAITOF2` and `SPELUNK_CAVE68K` (what the 68000 boards
share), and `Board` is `TaitoF2` (`machine/board.h`).

## What is where

| Piece | File |
|---|---|
| The board: memory map, the TC0510NIO (controls and switches), the frame and its interrupts, the chips' waits on the CPU, the state | machine/taitof2.h, taitof2.cpp |
| The picture: the TC0100SCN's layers, the TC0200OBJ's sprites, the TC0360PRI's priorities and blending, the TC0260DAR's colours | machine/taitof2_video.cpp |
| The sound: the Z80, the YM2610 (ymfm), the TC0140SYT between the two CPUs | machine/taitof2_sound.h, taitof2_sound.cpp |
| The 68000 and the Z80, interpreted and translated (as the other 68000 boards') | machine/m68k.*, machine/z80.*, tools/translate68k.sh, tools/translatez80.sh |
| The set: the program's pairs of ROMs, tiles, sprites, samples | runtime/romset_taitof2.cpp |
| What the game program does for this board | port/hw_taitof2.h |
| No window: runs, screenshots, hashes, RAM dumps, WAV, made-up play | port/headless_taitof2.cpp |

The memory map, the switches and the layers' places are MAME's (`src/mame/taito/taito_f2.cpp`, BSD-3,
`THIRD_PARTY_NOTICES.md`).

## The frame, and the board's slowdown

When things happen is taken from [MiSTer-devel's F2 core](https://github.com/MiSTer-devel/Arcade-TaitoF2_MiSTer) (Martin
Donlon; read for its facts, no code copied), not from MAME:

- The frame is 262 lines of 424 pixels at 6.6715 MHz: 60.056 Hz, 199,813.5 of the 68000's cycles.
- As the vertical blank starts, the 68000 has its level 5 interrupt and the sprite chip takes the bus of its RAM to work
  out where each sprite goes. It is done 614 microseconds on (about 7,370 cycles; MAME gives the second interrupt 500
  cycles after the first), and the 68000 has its level 6. A touch of the sprites' RAM before then waits for it.
- The sprite chip then reads its list, an entry every 19 microseconds, and the sprites it read are shown in the next
  frame. A game that writes its list late in the frame has some of it shown a frame later than the rest, as on the board.
- The layers are drawn as the beam passes, from what their RAM and registers hold then.
- The 68000 waits for the layers' RAM (one turn every 8 pixels), the sprites' (a turn every 256 ticks of the video clock)
  and the palette's; its work RAM and its program do not make it wait.

COMPARED

The sound chip's own timing (its busy time, its FM channels' levels) is ymfm's and has not been compared with a board.
Not done: turning the picture over (the cabinet switch for a table), and the service mode's screens have not been looked at.

## Gun Frontier

`gunfront` (Gun & Frontier, World). `games/gunfront/src/gunfront.h` says how each place was found.

- **Free play:** the credits are 0x100093; Start puts one in.
- **Board settings:** the DIP switches, as MAME names them.
- **Start at stage** (six): the word 0x107B24, put there as the take-off that begins every game ends (0x0145BA), with the
  least rank the game gives that stage. The take-off is the same for every stage.
- **Straight to the boss:** bit 1 of 0x107B3D, set as a boss comes on. The third stage's battleship is part of the ground
  and sets nothing: it is on from distance 0x14A0 (0x10AEDC). The last stage is a boss from its beginning.
- **Out of harm:** what the hit test left on the ship is forgotten as the game goes to look at it, in the stages (0x01A884)
  and in the last stage's duel, which has its own code (0x01B60A). The ship does not blink.
- **Bombs never run out** keeps one whole bomb (a game begins with only parts of one); **Ships never run out** the ship
  after the one flown.
- **Hit boxes:** the hit test's own records (0x10833E on, 16 bytes each: a place, and how far it reaches each way). The
  ship is one point.

## Adding a game

Other F2 games need what their boards have besides this one's: the TC0280GRD or TC0430GRW (a turning layer), the
TC0480SCP (four layers), a second TC0100SCN, sprites whose codes are extended or banked, and their own memory maps.
`machine/taitof2.cpp` has one map today; the core named above has every board's.
