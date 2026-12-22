# Seta's SSV board

The board Seta made for itself and for other companies (1993 to 2001: Visco, Sammy, Takumi, Jaleco and others): an NEC
V60 at 16 MHz, Seta's own video chips (sprites and tile layers drawn from one sprite list, 8 bits a pixel), an Ensoniq
ES5506 for sound, and, on some boards, a Seta ST010 (an NEC uPD96050) as a co-processor. The picture is 352 x 240 at
60.19 Hz (Storm Blade's: on a monitor on its side).

SSV is a hardware family of its own: `hardware = ssv` in game.cfg, with `board = ssv`. The build defines `SPELUNK_SSV`,
and `Board` is `Ssv` (machine/board.h). **There is no translated code**: the V60 is interpreted (third_party/v60/), so a
game here has no work/ folder and no translator step, as Seibu's SPI games. The first game is Storm Blade (`stmblade`,
the US set).

This board, its V60, ES5506 and ST010 cores and its picture are from **Japhei**'s Storm Blade and Twin Eagle II PC ports,
which ported MAME's to stand alone; the board is his reference runner's, in spelunkomp's form, and gives the same work RAM
as his at frames 600, 3,000 and 6,000 of the attract show.

## What is where

| Piece | File |
|---|---|
| The V60 (MAME's interpreter, Japhei's port of it) | third_party/v60/ |
| The ES5506 and the ST010 (the same) | third_party/es5506.*, third_party/upd96050.* |
| The board: memory map, inputs and DIP switches, interrupts, the frame and its lines, the sound's timing, the state | machine/ssv.h, ssv.cpp |
| The picture: the tiles decoded, the sprite list's sprites and tile-layer rows, the palette | machine/ssv_video.cpp |
| The set: the program's ROMs, the nine graphics ROMs, the samples, the ST010's file | runtime/romset_ssv.cpp |
| What the game program does for this board (picture on the GPU, the DIP switches as the board's settings, the training tools' memory) | port/hw_ssv.h |
| No window: runs, screenshots, hashes, RAM dumps, WAV, made-up play, breakpoints | port/headless_ssv.cpp |

The memory map, the interrupts and the video registers' meanings are MAME's (`src/mame/seta/ssv.cpp`, `ssv_v.cpp`,
BSD-3, THIRD_PARTY_NOTICES.md), as Japhei's port has them. The random-number ports (0x510000, 0x520000) give a number
kept with the board (Japhei's port used the C library's), so that a run is the same each time and online play agrees.

## Storm Blade

`games/stmblade/src/game.cpp` gives Storm Blade what the other shooting games have, from the facts in
`games/stmblade/src/stmblade.h` (each address there says how it was found), through `runtime/shmup.cpp`:

- **Free play** (the Game page): the board has no free-play switch; the credits (0x1C) are kept at 1, and Start begins a
  game or continues one.
- **Board settings:** the DIP switches (difficulty, lives, the extra life's score, demo sound, rapid fire), as MAME
  names them.
- **Start at stage** (the six stages, by their place in the game: the first three are played in one of six orders, a
  new game the next) and **Straight to the boss**: a hook at 0xF0DBEE, where a stage begins, puts a new game's first
  place (0xCE) at the place chosen, and the game takes the stage from its order there. The boss is the game's boss tune
  playing (the sequencer's tune at 0xFE68: tunes 6, 7 and 8), or in the fourth stage, whose carrier has the stage's own
  tune, the stage's time (0x122) at 4,000 frames.
- **Out of harm:** the game's two collision tests with the ship (enemies at 0xF39847, bullets at 0xF39AC2) let through as
  for a ship just come in, so that the ship does not blink; pick-ups are still taken.
- **Bombs and ships never run out:** the player record's bombs (0x188, kept at 2) and ships (0x176, kept at 2: the count
  has the ship flown in it, and the game ends at 0).
- **Hit boxes:** the ship's box for bullets, the bullets' and the enemies' bodies', as the collisions (0xF397B1) see them,
  40 lines below where the picture draws them.
- **Continue in the final stage** (the Game page, Japhei's): a one-player continue in the sixth stage carries on where the
  ship was lost, as in the other five, where the board restarts the stage from its beginning (the branch at 0xF3DE6D).

## Adding a game

Twin Eagle II's source is in Japhei's port too (its own RAM and ROM base, and an interrupt at line 0: `ssv_ram`,
`ssv_rom`, `ssv_line0_irq` in game.cfg). A game needs its set's files in game.cfg (`program`, `program2`, `sprites`,
`sound`, `sound2`, `data`), its DIP switches' defaults (`dips`) and its facts.
