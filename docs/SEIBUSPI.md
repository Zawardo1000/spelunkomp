# Seibu's SPI board

The board of Seibu Kaihatsu's later games (1995 to 1999: Raiden Fighters and its sequels and
others): an Intel 386DX at 25 MHz with 256 KB of work RAM, a tile and sprite system on Seibu's own chips (three 16 x 16
tile layers, one 8 x 8 text layer and 16 x 16 sprites, with its tiles and sprites encrypted in the ROMs), a Z80 with a
Yamaha YMF271 (OPX) at 16.9344 MHz for sound, and a DS2404 for the clock and the settings. The picture is 320 x 240 at
53.99 Hz, on a monitor on its side.

Seibu SPI is a hardware family of its own: `hardware = seibuspi` in game.cfg, with `board = spi`. The build
defines `SPELUNK_SEIBUSPI`, and `Board` is `SeibuSpi` (machine/board.h). **There is no translated code**: the 386 is
interpreted (machine/i386.*), so a game here has no work/ folder and no translator step (the "interpreted build" of
CMakeLists.txt). The first game is Raiden Fighters (`rdft`, the Germany set).

## What is where

| Piece | File |
|---|---|
| The 386 (an interpreter) | machine/i386.h, i386.cpp, i386_ops.cpp, i386_0f.cpp |
| The board: memory map, inputs, the DS2404 (clock and 512 bytes of battery RAM), the CRTC and DMA registers, the frame and the vblank interrupt | machine/seibuspi.* |
| The picture: decrypting the tiles, text and sprites; the layers, scroll, the sprite chip's priority and the alpha blends (software model) | machine/seibuspi_video.cpp |
| The sound side: the Z80 (its program is sent by the 386), the two FIFOs, the coin lines, the two flash memories the chip reads its samples from, the YMF271 | machine/seibuspi_sound.* |
| The YMF271 | machine/ymf271.* |
| The set: the program's four EPROMs, the three graphics sets, the cartridge's sample ROM, the sound flash | runtime/romset_seibuspi.cpp |
| What the game program does for this board (picture on the GPU, the battery RAM and the flash kept in the saves folder, the training tools' memory) | port/hw_seibuspi.h |
| No window: runs, screenshots, hashes, RAM dumps, WAV, the first start's flash | port/headless_seibuspi.cpp |

The memory map, the register meanings, the video chip's workings and both decryptions are MAME's (seibuspi.cpp,
seibuspi_v.cpp, seibuspi_m.cpp, sei25x_rise1x_spr.cpp and others, BSD-3, THIRD_PARTY_NOTICES.md); the two decryption
tables are MAME's data, copied.

## The first start: the sound flash

The board's samples are in two flash memories that the game writes itself, through the sound chip, when JP1 is set to
"update" ("NOW UPDATING. PLEASE WAIT A MOMENT.", then "UPDATE COMPLETED"); a board that was never updated has no samples.
That takes some 17,000 frames of the board's time, and what it writes depends on the ROM set alone: the program's last four
bytes, the PCM ROM up to its unused end, then the small ROM. So `runtime/romset_seibuspi.cpp` makes the same 2 MB as the set
is loaded, and nothing waits. It is used only when it has the checksum in game.cfg (`flash_filled`), taken from a flash the
game's own update wrote. For a set without one, `SeibuSpi::EnsureFlash` runs the update unseen (about 45 s); to get the
checksum of a new game, leave `flash_filled` out and run the headless runner with `--flash-out FILE`. The program keeps the
flash as `flash.bin` in the saves folder (`Hw::kFlashFile`).

## Free play, straight to the title and the training features

`games/rdft/src/game.cpp` gives Raiden Fighters what the other shooting games have, from the facts in `games/rdft/src/rdft.h`
(each address there says how it was found), through `runtime/shmup.cpp`:

- **Free play** (the Game page): the game's own FREE PLAY setting, bit 4 of the settings byte at 0x29C92 (the test menu's
  FREE PLAY), put on in RAM from the 10th frame; Start alone begins a game and the screens say FREE PLAY. Off: the byte
  is the battery RAM's again.
- **Straight to the title:** `title_frame = 480` in game.cfg: the boot, logos and the first part of the opening run unseen to
  the title card.
- **Start at stage** (14: the 7 stages of each of the game's two loops) and **Straight to the boss**: a hook in the 386
  at 0x205004, where a real game's first stage is chosen (not an attract demonstration or a continue), puts the stage's
  place (0x29B91), the loop (0x298AC) and the stage's number (0x29B90, from the game's own order table at 0x204040 for the
  ship's choice) as the game itself would have them. The boss is the game's boss music (0x29BBB: 0x0D or 0x0E); the ship
  is run unseen, firing, and out of harm, until it plays.
- **Out of harm:** the ship's object put in the game's group 1 (the safe one, as a ship just born) while it flies: only
  pick-ups touch it; put back in group 2 when the feature is off.
- **Bombs and ships never run out:** the player record's bombs (0x29A84, kept at 2) and ships (0x29A81, kept at 2: the game
  counts the ship flown, and ends at 0), only while the record says a game is played.
- **Hit boxes:** read in a hook at the start of the frame's collision tests (0x20C48C), from the game's nine lists of what
  is tested (the player's ship, the ship's shots and the bomb, bullets, bodies in the air, targets on the ground; not the
  pick-ups): the boxes the game tests against, with what a test takes away (a bullet that hit) still there. Drawn as
  the board's raw 320 x 240 picture, which shows its sprites a frame behind the game's objects, so a fast shot's box leads
  its picture.

The 386 interpreter has hooks (`I386::SetHook(eip, fn, context)`: called before the instruction at that address, with the
registers to read and change; none set, none run), as the other boards' translated code has `HookAt` and `SetNativeCall`.
The headless runner takes `--features NAME[=VALUE],...`, `--boxes` and `--peek ADDR:BYTES,...` as the Psikyo ones do.

## What the board does not do yet

- The board's own settings (the test menu's difficulty, ships and the rest) are not offered as options on the Board
  page: the game keeps them in the DS2404 with a checksum (two bytes after the 30), and one changed without it is thrown
  away for the factory's. The board has no DIP switches (MAME: only the JP1 jumper, service, test and the coins).
- Sound is the chip's stereo mixed to mono (the program's audio path is mono). The YMF271 is checked against its data
  sheet, not against a recording of a board.
- The flash is not in save states or rewind (2 MB); a state made before the first start's update cannot be loaded after.
- One game. The other SPI games need their own keys (the tile, text and sprite decryption words in game.cfg), set
  files and, for some, the other region/jumper bytes.
- The alpha blends are the 127/129 pair MAME has; the layers' blending in the title and in the explosions looked right in
  the pictures taken; a row-scroll game was not available to test the row-scroll path.

## Checks

    ./build/rdft/spelunk-headless --game games/rdft/game.cfg --roms ../cv1k-roms --frames 6000 --shot 1800:a.png
    ... --system 1200:6:4 --system 1400:6:0x10     (a coin, then Start 1)
    ... --press 1600:2000:0x10                     (player 1's button 1 held)
    ... --hash-log FILE                            (two runs' logs must match)
    ... --layers-off 1f --sprite-sheet FILE:0:20   (a layer left out, a sheet of the sprite tiles)

`--layers-off` takes the layer enable register's bits (1 back, 2 middle, 4 fore, 8 text, 0x10 sprites).
Headless speed, interpreted, on a MacBook Air: 460 to 510 frames a second in attract and play (the board's 54).
