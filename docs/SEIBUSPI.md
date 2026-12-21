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
That takes some 17,000 frames of the board's time. `SeibuSpi::EnsureFlash` runs it unseen and unheard when a board has no
flash image (a process does it once), and then starts the board again as normal. The program keeps the result as
`flash.bin` in the saves folder (2 MB, `Hw::kFlashFile`), so it is a first-start cost only (about 45 s on a MacBook Air:
the program's window opens after it). The headless runner does the same unless `--jumper N` or `--flash-in FILE` is given.

## What the board does not do yet

- Free play, the straight-to-title start, training features, hit boxes and the other options: none (the game has an
  empty `Game`). Coins and Start go in as the board's: coins to the Z80 by its coin lines, Start as the SYSTEM port's bits.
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
