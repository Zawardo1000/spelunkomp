# Toaplan's second board

The board of Toaplan's later games (from Truxton II, 1992), which Raizing (Eighting) built its own shooting games on
too, from Mahou Daisakusen in 1993: a 68000 at 16 MHz with 64 KB of work RAM, the GP9001 video chip (three tile
layers of 16 x 16 tiles and up to 256 sprites, 2,048 colours), and on Raizing's boards a text layer of 8 x 8 tiles
and a Z80 for sound with a YM2151 and an OKI MSM6295. Its frame is 262 lines of 64 microseconds: 59.64 Hz.

The toolkit's fourth hardware, and its first not from Cave: `hardware = toaplan2` in game.cfg, with `board =` for the
game's memory map (`bgaregga`, `sstriker`, `kingdmgp`). The build defines `SPELUNK_CAVE68K` (everything that is the 68000's is
shared) and `SPELUNK_TOAPLAN2`, and `Board` is `Toaplan2` (machine/board.h). The game program's loop
(port/main.cpp) gets what is the board's own from port/hw_toaplan2.h. Issue #240 is the plan: Battle Garegga first,
then Armed Police Batrider and Battle Bakraid, then Mahou Daisakusen, Shippu Mahou Daisakusen and Truxton II, the
games whose sound is on a V25 (Batsugun, Dogyuun, V-Five, Fix Eight) after them.

## What is where

| Piece | File |
|---|---|
| The board: memory map, inputs and DIP switches, interrupts, the frame, the line counter | machine/toaplan2.* |
| The GP9001: its memory and registers through the indirect port, sprites, layers, priorities, the text layer, the picture (the software model) | machine/gp9001.* |
| The sound side: the Z80, its latch from the 68000, the YM2151, the OKI paged as an NMK112 pages it (Sorcer Striker's and Kingdom Grandprix's: no latch, the YM2151 at 3.375 MHz, the OKI at 1 MHz) | machine/cave_z80.* (`Kind::Garegga`, `Kind::Mahoudai`), machine/okim6295.*, third_party/ymfm* |
| The set: program halves, tiles (four planes from four ROMs), text, sound | runtime/romset_toaplan2.cpp |
| The picture on the GPU: the software model's, sent each frame, turned and stretched | port/gpu_toaplan2.*, port/shaders/screen_tp2.frag |
| No window: runs, screenshots, hashes, entries, DIP switches (`--dips A:B:C`) | port/headless_toaplan2.cpp |

## Battle Garegga

- **The 68000's code** translates as every 68000 game's does (tools/translate68k.sh, then tools/check68k.sh: the
  check passes over 7,000 frames of the recipe's play). Garegga calls through line 1010 and line 1111 exceptions
  (vectors 10 and 11): their handlers are places to start from, and the translator takes the exceptions directly.
- **The Z80's code** below 8000 is translated (tools/translatez80.sh); its bank, above, is interpreted (about 9% of
  its cycles). Hashes and sound are the same as with the Z80 interpreted.
- **Free play** puts a coin in for the player at Start (arcade::CoinAtStart): a credit written to its memory alone
  leaves the title at "insert coin".
- **The board's settings** are its DIP switches (`dip B:low-high` in game.cfg's board options: bank 0 is SW1, 1 SW2,
  2 SW3 and the region jumper). A new board's region is Japan.

## Sorcer Striker and Kingdom Grandprix

Raizing's first two games on the board (`board = sstriker`, `board = kingdmgp`; MAME's Mahou Daisakusen and Shippu
Mahou Daisakusen), as the Raizing FPGA core runs them, where it differs from Battle Garegga's:

- **Sound**: no latch from the 68000; the two talk through the Z80's RAM alone. The Z80's interrupt is the YM2151's
  timers. The YM2151 runs at 3.375 MHz (27 / 32 of the Z80's clock: the sound side counts time in 27ths of a Z80 cycle)
  and the Z80 waits while it is busy, 64 of its clocks after each value written. The OKI runs at 1 MHz and sees its
  ROM whole; Kingdom Grandprix's is 512 KB, a 256 KB half picked by bit 4 of the coin counters' byte (21C01D).
- **The interrupt** is down as soon as the 68000 takes it (Garegga's waits for its register 0E or 0F write).
- **The video chip's status** at 30000C answers with the last word read from the chip's memory (the core's own status
  line, 1 while the interrupt waits, is behind it and never seen); the game waits on its bit 0.
- **Sorcer Striker's sprites** are drawn a priority higher, as the core draws them (15 wraps to 0).
- **The program** of Sorcer Striker is one 16-bit ROM, each word's low byte first; Kingdom Grandprix's is two halves.
- **The regions**: Sorcer Striker's jumpers start at Japan with the FBI logo off; Kingdom Grandprix's at Europe, as
  its text ROM is the English one (Japan's is Shippu Mahou Daisakusen's set).
- **The code**: both translate as Garegga's does (tools/check68k.sh passes over 7,000 frames; the Z80's below 8000).

## Still to do

- The GP9001 drawn by the GPU itself, and the scene export and side art's layers, as the other boards have.
- The board's timing checked against a real board. Against MAME 0.289 it is the same: over 40,000 frames of play
  from one input script, both drop 366 frames, 361 of them the same frames and the other 5 within 8 frames, with RAM
  byte-for-byte alike before and after (2026-12-15, PR #260). But neither MAME nor the Raizing FPGA core models the
  board's wait states, and the FPGA core has 263 lines a frame to MAME's 262, so MAME is not yet proven right either.
- Batrider and Bakraid: their text layer in RAM, the sprite banks, Bakraid's YMZ280B and EEPROM.
