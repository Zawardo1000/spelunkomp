# Seta's SSV board

The board Seta made for itself and for other companies (1993 to 2001: Visco, Sammy, Takumi, Jaleco and others): an NEC
V60 at 16 MHz, Seta's own video chips (sprites and tile layers drawn from one sprite list, 8 bits a pixel), an Ensoniq
ES5506 for sound, and, on some boards, a Seta ST010 (an NEC uPD96050) as a co-processor. The picture is 352 x 240 at
60.19 Hz (Storm Blade's; Twin Eagle II's is 336 across: both on a monitor on its side).

SSV is a hardware family of its own: `hardware = ssv` in game.cfg, with `board = ssv`. The build defines `SPELUNK_SSV`,
and `Board` is `Ssv` (machine/board.h). The V60's program and the ST010's are both **translated** to C++ from the
player's own set (`GAME=stmblade tools/translatev60.sh ROMS`, below); without that the interpreters run them (third_party/).
The games are Storm Blade (`stmblade`, the US set) and Twin Eagle II (`twineag2`).

This board, its V60, ES5506 and ST010 cores and its picture are from **Japhei**'s Storm Blade and Twin Eagle II PC ports,
which ported MAME's to stand alone; the board is his reference runner's, in spelunkomp's form, and gives the same work RAM
as his at frames 600, 3,000 and 6,000 of each game's attract show.

## What is where

| Piece | File |
|---|---|
| The V60 (MAME's interpreter, Japhei's port of it) | third_party/v60/ |
| Its translated code: the translator, how the code is run | tools/v60/, runtime/native_v60.h, recomp_v60.cpp |
| The ST010's translated code: the same | tools/upd96050/, runtime/native_dsp.h, recomp_dsp.cpp |
| The ES5506 and the ST010 (the same) | third_party/es5506.*, third_party/upd96050.* |
| The board: memory map, inputs and DIP switches, interrupts, the frame and its lines, the sound's timing, the state | machine/ssv.h, ssv.cpp |
| The picture: the tiles decoded, the sprite list's sprites and tile-layer rows, the palette | machine/ssv_video.cpp |
| The set: the program's ROMs, the nine graphics ROMs, the samples, the ST010's file | runtime/romset_ssv.cpp |
| What the game program does for this board (picture on the GPU, the DIP switches as the board's settings, the training tools' memory) | port/hw_ssv.h |
| No window: runs, screenshots, hashes, RAM dumps, WAV, made-up play, breakpoints | port/headless_ssv.cpp |

The memory map, the interrupts and the video registers' meanings are MAME's (`src/mame/seta/ssv.cpp`, `ssv_v.cpp`,
BSD-3, THIRD_PARTY_NOTICES.md), as Japhei's port has them. The random-number ports (0x510000, 0x520000) give a number
kept with the board (Japhei's port used the C library's), so that a run is the same each time and online play agrees.

## The translated code

How it works and how it is checked: [NATIVE.md](NATIVE.md). The board gives every V60 instruction 8 cycles, as MAME does, so
the translated code counts the same 8 after each and leaves at the same instruction the interpreter would. The ST010 runs 634
instructions a line. `tools/checkv60.sh` (GAME=, the sets' folder) plays each game both ways and prints the shares.

Translated, over 3,000 frames each of the attract show and made-up play on coins, and 30,000 of made-up play out of harm (every frame's hash,
the sound and the state at the end the same as the interpreters'):

| Game | The V60's instructions | The ST010's | Speed against the interpreters |
|---|---|---|---|
| Storm Blade | 99.99 to 100% | 100% | about 2 times |
| Twin Eagle II | 99.94 to 99.99% | 100% | about 2 times |

What is left is mostly the code around a feature's hooks, which the interpreter runs while the feature is on.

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
- **Continue in the final stage** (the Mods tab, Japhei's): a one-player continue in the sixth stage carries on where the
  ship was lost, as in the other five, where the board restarts the stage from its beginning (the branch at 0xF3DE6D).

## Twin Eagle II

`games/twineag2/src/game.cpp`, from the facts in `games/twineag2/src/twineag2.h`. The board's differences are game.cfg's:
256 KB of work RAM, the program at 0xE00000, the picture 336 across (`ssv_width`, and `screen_width` for the program's
picture size), an interrupt at line 0 as well as the frame's, and a second bank of samples.

- **Free play:** the board's own switch (DSW2's fourth), turned on as the game reads it (`Ssv::dipsOn`), the board's
  settings left as they are.
- **Board settings:** difficulty (eight levels) and lives, as MAME names them.
- **Start at stage** (three stages, each of three areas played in the order the player picks on the stage's map) and
  **Straight to the boss:** a hook at the map's routine (0xE37A0C) puts a new game's stage (0xE441) at the one chosen;
  its map is that stage's. The boss is its tune asked for (0xE21E: 3 for each area's boss, 0x11 for the final one).
- **Out of harm:** the four ship tests of the game's two collision routines let things through as while a new ship's
  safe timer runs (they test it at 0xE19B2B, 0xE19BEF, 0xE19CEA and 0xE19DAE), so that the ship does not blink.
- **Bombs and ships never run out:** the player record's bombs (0xE33E, kept at 3) and ships (0xE2FB, kept at 1: the
  ships besides the one flown).
- **Hit boxes:** each harmful thing as the collision test is given it (its centre and size: 8 across for a bullet, more
  for an aircraft), and the ship's box (7 each side of its place). The game's places are up the picture and across a
  field wider than it, which follows the ship: the picture is 18 lines into the field's height and at its camera
  (0xE463) across.

Its buttons are the shot, the weapon picked on the map, and the bomb (MAME's third button, which the game reads for it).

## Adding a game

A game needs its set's files in game.cfg (`program`, `program2`, `sprites`, `sound`, `sound2`, `data`), the board's
differences (`ssv_ram`, `ssv_rom`, `ssv_width` and `screen_width`, `ssv_line0_irq`), its DIP switches' defaults
(`dips`) and its facts.
