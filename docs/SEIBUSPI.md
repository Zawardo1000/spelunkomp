# Seibu's SPI board

The board of Seibu Kaihatsu's later games (1995 to 1999: Viper Phase 1, Raiden
Fighters and its sequels and others): an Intel 386DX at 25 MHz with 256 KB of work RAM, a tile and sprite system on Seibu's own chips (three 16 x 16
tile layers, one 8 x 8 text layer and 16 x 16 sprites, with its tiles and sprites encrypted in the ROMs), a Z80 with a
Yamaha YMF271 (OPX) at 16.9344 MHz for sound, and a DS2404 for the clock and the settings. The picture is 320 x 240 at
53.99 Hz, on a monitor on its side.

Seibu SPI is a hardware family of its own: `hardware = seibuspi` in game.cfg, with `board = spi`. The build
defines `SPELUNK_SEIBUSPI`, and `Board` is `SeibuSpi` (machine/board.h). The 386's program and the sound
Z80's are both translated to C++ from the player's own set (`GAME=rdft tools/translatei386.sh ROMS`, [NATIVE.md](NATIVE.md)); without
that the interpreters run them. The games are Raiden Fighters (`rdft`), Raiden Fighters 2 (`rdft2`) and Raiden Fighters Jet (`rfjet`), each from
its Germany set, and Viper Phase 1 in its first version (`viprp1o`, the set MAME calls viprp1ot, Germany) and its New Version
(`viprp1`, World). Each plays every region (below).

## What is where

| Piece | File |
|---|---|
| The 386 (its interpreter) | machine/i386.h, i386_core.h, i386.cpp, i386_ops.cpp, i386_0f.cpp |
| Its translator, and what runs its code | tools/i386; runtime/native_i386.h, recomp_i386.cpp |
| The translated code against the interpreter | tests/i386_native_test.sh (no game), tools/checki386.sh |
| The board: memory map, inputs, the DS2404 (clock and 512 bytes of battery RAM), the CRTC and DMA registers, the frame and the vblank interrupt | machine/seibuspi.* |
| The picture: decrypting the tiles, text and sprites; the layers, scroll, the sprite chip's priority and the alpha blends (software model) | machine/seibuspi_video.cpp |
| The sound side: the Z80 (its program is sent by the 386), the two FIFOs, the coin lines, the two flash memories the chip reads its samples from, the YMF271 | machine/seibuspi_sound.* |
| The YMF271 | machine/ymf271.* |
| The set: the program's four EPROMs, the three graphics sets, the cartridge's sample ROM, the sound flash | runtime/romset_seibuspi.cpp |
| What the game program does for this board (picture on the GPU, the battery RAM and the flash kept in the saves folder, the training tools' memory) | port/hw_seibuspi.h |
| No window: runs, screenshots, hashes, RAM dumps, WAV, the first start's flash | port/headless_seibuspi.cpp |

The memory map, the register meanings, the video chip's workings and the decryptions are MAME's (seibuspi.cpp,
seibuspi_v.cpp, seibuspi_m.cpp, sei25x_rise1x_spr.cpp and others, BSD-3, THIRD_PARTY_NOTICES.md); the two decryption
tables are MAME's data, copied.

## The cartridges' differences

The board is the same for each game; the cartridge brings its own sprite chip and scrambling, named in game.cfg:

- `tile_keys`: the three words the tiles and the text are scrambled by (none: Raiden Fighters' and Viper Phase 1's).
- `sprite_chip`: `sei252` (none given: Raiden Fighters and Viper Phase 1), `rise10` (Raiden Fighters 2) or `rise11` (Raiden Fighters Jet). Each scrambles its
  sprites in its own way. The two RISE chips' sprite list is copied by a write to 0x562 (the SEI252's by one to 0x50E), and
  register 0x54C is not theirs.
- Sets of more than 65,536 sprites use bit 12 of a sprite's third word as its number's top bit; a set of more than 0x600000 bytes of
  tiles has its fore layer's from 0x8000. A number past what the set has wraps round.
- `flash_list`: the program's list of the samples it writes to the flash (Raiden Fighters 2 and Jet keep them in the ROMs a pair of bytes
  apart, and write them in the list's order).
- Viper Phase 1's cartridge is the earliest: its text layer has two ROMs (`chars`: one of 16-bit words, one of bytes), and it has
  one sound ROM, a byte of each 32-bit word (`sound_lie = bytes`), no small one. Its flash list has another form: the third word is
  the step from a byte to the next, all the parts are packed, and one is in the program itself.
- `chars_region`, `chars_region_tiles`: tiles of the text layer taken from the parent set's ROMs. Only Viper Phase 1's first
  version has them (see The region).

## The region

A set's region is one byte, the program's fourth from the end (0x3FFFFC to the 386), and the first byte of the sound flash, which the game
compares with it. Every program has every region's licensee and warning: the sets MAME lists as rfjetu and rfjeta differ from
rfjet, and rdft2j, rdft2a and rdft2s from rdft2, in nothing else in the program (compared 2026-12-26). So **Region** on the Board page
(runtime/seibuspi_region.h) puts the byte in, in both places, as the board starts, and one set plays all 22. MAME's other clones (rdftj,
rdft2us and more) are other revisions of the programs and are not played here. Viper Phase
1's New Version is the same (viprp1s, viprp1h, viprp1t and viprp1pt differ from each other in the byte alone; the World, Japan and
USA sets by some 60 bytes). The German set of its first version has every region's texts in its program, but numbered blanks in its text ROMs
for the banners of Japan, the USA, Taiwan and Hong Kong and two licensees' marks. The Hong Kong set of that version has the same
tiles there as the New Version's ROMs, so they are taken from those (the parent set, needed in any case). In Japan the program would
write NEW VERSION under the title: the port leaves that out of the first version (games/viprp1o/src/game.cpp). Some regions show a warning first, so that `title_frame`,
found with the set's own region, can come up a little before the title there.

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

The three games are one engine, built again for each, so the same things are at other addresses. `runtime/raiden_fighters.h` gives them
what the other shooting games have, through `runtime/shmup.cpp`, from each game's places (`games/<id>/src/<id>.h`, where each address
says how it was found) and its own way to a stage (`games/<id>/src/game.cpp`). The addresses here are Raiden Fighters':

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
- **Raiden Fighters 2's stages** go as the first game's do. **Jet's are levels on three courses** that part after Level 05, by how the
  player does: Start at stage lists all twelve (Level 01 to 50 and the Real Battle's two phases) for each loop, and puts the game on
  the first course that has the level chosen, from where it goes on as from its own. Its bosses' music is 8.
- **Out of harm:** the ship's object put in the game's group 1 (the safe one, as a ship just born) while it flies: only
  pick-ups touch it; put back in group 2 when the feature is off.
- **Bombs and ships never run out:** the player record's bombs (0x29A84, kept at 2) and ships (0x29A81, kept at 2: the game
  counts the ship flown, and ends at 0), only while the record says a game is played.
- **Hit boxes:** read in a hook at the start of the frame's collision tests (0x20C48C), from the game's nine lists of what
  is tested (the player's ship, the ship's shots and the bomb, bullets, bodies in the air, targets on the ground; not the
  pick-ups): the boxes the game tests against, with what a test takes away (a bullet that hit) still there. Drawn as
  the board's raw 320 x 240 picture, which shows its sprites a frame behind the game's objects, so a fast shot's box leads
  its picture. The two later games have two more groups: 10, shots that also reach the ships of group 11, and 11, the ships that can
  be reached so (they are put back in it, not 2, when Out of harm ends).

The 386 interpreter has hooks (`I386::SetHook(eip, fn, context)`: called before the instruction at that address, with the
registers to read and change; none set, none run), as the other boards' translated code has `HookAt` and `SetNativeCall`. The stretch of
translated code around a hook is left to the interpreter while the hook is set, so a new hook needs no new translation.
The headless runner takes `--features NAME[=VALUE],...`, `--boxes` and `--peek ADDR:BYTES,...` as the Psikyo ones do.

## Viper Phase 1

The engine is an earlier state of the same one, so its two versions have a header of their own, `runtime/viper_phase1.h`, which uses
the other's readers of the board's memory. What is different (addresses: the New Version's):

- **Free play** is a byte of the settings (0x1E703), not a bit.
- **Start at stage**: 8 stages in each of two loops, on nine maps (stage 4 is two of them). The hook is at 0x20387C, a new game's
  first map about to be loaded: the map (0x1E5D8), the loop (0x1E2BD) and the map's own first rank are put in, and the three layers
  are emptied, as stage 1's floor covers what the opening leaves in them and the other stages' skies do not. The bosses have one tune, 9.
- **Out of harm**: the group a ship has while it comes in, 11 for player 1 and 12 for player 2.
- **Hit boxes**: the game fills its groups on one frame and tests them on the next, so they are read where every frame passes
  (0x216CF9), and hold still for two frames.
- **Touch movement 1:1**: the stick is read before the ship takes its step, so the step is taken back from a ship just put where
  the finger is; the camera, which goes a pixel a frame the way the ship went, is put along with it.

## Accuracy: what is known

No game here has been compared with a real board: the accuracy is unproven, with nothing known to be wrong but what the table says.

| Part | Status | What it rests on |
|---|---|---|
| The 386's instructions | Tested | SingleStepTests' recordings of a real 386 |
| The 386's speed | From documents | Intel's clock tables at 25 MHz; the cartridge ROM's wait states are not known and not counted |
| Frame rate, 53.99 Hz | From documents | the pixel clock over the screen's 448 x 296; not measured on a board |
| Slowdown | Not compared | no frame missed in the runs below; a board that does slow down in the heaviest scenes would not be matched |
| Picture | Not compared | MAME's reading of the chips, whose mistakes would be here too (MAME marks Viper Phase 1's graphics imperfect) |
| Sound | Not compared | MAME's YMF271 and the chip's data sheet; the stereo is mixed to mono |
| Input lag | Not compared | 2 frames in Viper Phase 1 without run-ahead (tools/lag.sh); no board's figure to set it against |

What would settle more: direct footage of a board in heavy scenes (Raiden Fighters 2's first), and the benchmark below run on a real
cartridge. What there is to compare with (looked at 2026-12-26):

- **An FPGA core**, zakk4223's Arcade-SeibuSPI_MiSTer, plays Viper Phase 1 and the Raiden Fighters games. It is written from MAME, as this
  machine is, so the two agreeing would say little of the board. Its 386 (z386, with caches the board does not have) is no measure of
  slowdown: by its author's own benchmark it does about twice the work a clock that Intel's tables give a 386DX.
- **That benchmark** is a program for a real cartridge too, but its author has not run it on one (its "hardware" column is
  the MiSTer). Such a run would give what nobody has: the cartridge ROM's wait states.

**Slowdown.** The 386 here takes the clocks of Intel's tables, with no wait states. How much that can matter was measured: the share of each
frame (463,072 clocks) that the game does not spend in its own wait for the next one. 24 runs, made-up play that holds the shot, out of harm:
12 of one player in the first loop, 12 of two players in the second with bombs; 127,152 frames.

| Game | Median, by run | Busiest frame | The CPU could be slower by |
|---|---|---|---|
| Viper Phase 1 (New Version) | 11 to 12% | 37% | 2.7 times |
| Raiden Fighters | 13 to 22% | 48% | 2.1 times |
| Raiden Fighters 2 | 14 to 27% | 68% | 1.5 times |
| Raiden Fighters Jet | 18 to 30% | 59% | 1.7 times |

No frame was missed in any run, and by this none of these scenes would slow down on a board whose memory is a little slower than
the tables' ideal. Raiden Fighters 2 has the least to spare, so its heaviest moments are where wait states would show first.
Not every stage and boss was run, and Viper Phase 1's first version was not measured.

## What the board does not do yet

- The board's own settings (the test menu's difficulty, ships and the rest) are not offered as options on the Board
  page: the game keeps them in the DS2404 with a checksum (two bytes after the 30), and one changed without it is thrown
  away for the factory's. The board has no DIP switches (MAME: only the JP1 jumper, service, test and the coins).
- Sound is the chip's stereo mixed to mono (the program's audio path is mono). The YMF271 is checked against its data
  sheet, not against a recording of a board.
- The flash is not in save states or rewind (2 MB); a state made before the first start's update cannot be loaded after.
- The board's other games (Senkyu, the mahjong games) are not here, nor are the later single-board versions, which need other loading.
- The special ship and level choices the games keep hidden are not offered as features.
- The alpha blends are the 127/129 pair MAME has; the layers' blending in the title and in the explosions looked right in
  the pictures taken; a row-scroll game was not available to test the row-scroll path.

## Checks

    ./build/rdft/spelunk-headless --game games/rdft/game.cfg --roms ../cv1k-roms --frames 6000 --shot 1800:a.png
    ... --system 1200:6:4 --system 1400:6:0x10     (a coin, then Start 1)
    ... --press 1600:2000:0x10                     (player 1's button 1 held)
    ... --hash-log FILE                            (two runs' logs must match)
    ... --layers-off 1f --sprite-sheet FILE:0:20   (a layer left out, a sheet of the sprite tiles)

`--layers-off` takes the layer enable register's bits (1 back, 2 middle, 4 fore, 8 text, 0x10 sprites).
Headless speed on a MacBook Air: 460 to 510 frames a second interpreted in attract and play (the board's 54); translated, about twice
the interpreter's in the same runs.
