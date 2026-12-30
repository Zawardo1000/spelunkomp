# Face's LINDA board

Face's arcade hardware of 1993: a 68000 at 16 MHz with 64 KB of work RAM, two layers of tiles (each from a 038, the chip
Cave's 68000 boards have too), Face's own sprite chip, which zooms, and a Z80 with a YM2610 for sound. The picture is
320 x 224. What is here is Nostradamus's (LINDA25), whose monitor stands on its side (`rotate = 270`).

`hardware = linda` in `game.cfg`. The build defines `SPELUNK_LINDA` and `SPELUNK_CAVE68K` (what the 68000 boards share), and
`Board` is `Linda` (`machine/board.h`).

## What is where

| Piece | File |
|---|---|
| The board: memory map, controls and switches, the watchdog, the frame and its interrupt, the state | machine/linda.h, linda.cpp |
| The picture: the two layers, the sprites, their priorities, the colours | machine/linda_video.cpp |
| The sound: the Z80, the YM2610 (ymfm), the latches between the two CPUs | machine/linda_sound.h, linda_sound.cpp |
| The 68000 and the Z80, interpreted and translated (as the other 68000 boards') | machine/m68k.*, machine/z80.*, tools/translate68k.sh, tools/translatez80.sh |
| The set: the program's pair of ROMs, tiles, sprites, samples | runtime/romset_linda.cpp |
| What the game program does for this board | port/hw_linda.h |
| No window: runs, screenshots, hashes, RAM dumps, WAV, made-up play | port/headless_linda.cpp |

The memory map, the switches and the chips' formats are MAME's (`src/mame/misc/mcatadv.cpp`, `src/devices/video/tmap038.cpp`,
BSD-3, `THIRD_PARTY_NOTICES.md`).

## The frame

**Nothing of this board's timing has been measured**, and there is no FPGA core of it that we know of to compare with. What
stands here is what MAME has, and where MAME guesses, so does this:

- 60 Hz, 256 lines of which 32 are the blank: 266,666 2/3 of the 68000's cycles a frame. The real rate is not known.
- One interrupt, level 1, as the vertical blank starts. The sprite chip takes its list then, for the picture after the one
  about to be drawn: what a frame's code works out is shown two frames after.
- The watchdog starts both CPUs again after 3 seconds with no word from the game, and leaves the work RAM as it was. The
  game needs one: at power-on it writes a word of its own into work RAM and waits for the watchdog, and only a start that
  finds the word there goes on. The 3 seconds are MAME's guess; on a board the black screen may be shorter or longer.
- The 68000 waits for nothing: whatever waits the chips' RAM has on the board are not known.

So the board's slowdown is not promised here as it is on the boards that were measured (docs/SLOWDOWN.md). The 68000's own
times are those measured on fx68k.

## Nostradamus

`nost`. One button, the shot. `games/nost/src/nost.h` says how each place was found.

- **Free play:** Start puts a coin in and is pressed again for the player until the game has taken it.
- **Board settings:** the DIP switches, as MAME names them (all but the one that turns the picture over for a table).
- **Start at stage** (nine): the byte 0x10004F, put there as the stage is set up (0x006CE2).
- **Straight to the boss:** the stage is run unseen until its tune (0x100192) is one of the three the bosses have.
- **Out of harm:** the flag (bit 1) the game gives a new ship while it blinks.
- **Hit boxes:** caught as each object makes its test, with the ships (0x0065F2) or with their shots (0x006530), for only the
  routine that runs an object says which it does. An enemy that only the shots can touch has the ground's colour.
- **Touch movement 1:1** and **Ships never run out**.
- **The test menu:** the game looks for the test switch, a DIP switch, only as it starts. So F2 and the menu's Test menu start
  the board again with it on for 20 seconds (the menu is there after about 16), and Reset game leaves.
- **Straight to the title:** `title_frame = 2010`, past the watchdog's start and the opening.

### Respawn in place, by Japhei

On the Mods tab, off unless chosen (`games/nost/src/respawn.cpp`): a new ship comes in as far across as the last one was lost,
and the stage goes on under the continue's countdown, where the game holds it still. It is Japhei's, from their own port of
Nostradamus. The attract show's demonstration is as the board has it.

## Adding a game

The other game on Face's boards, Magical Cat Adventure, has another memory map and is not here: `machine/linda.cpp` reads and
writes by Nostradamus's alone. MAME's `mcatadv.cpp` has both.
