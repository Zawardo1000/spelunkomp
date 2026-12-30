# Kaneko Super Nova (SKNS)

Kaneko's Super Kaneko Nova System (1996 to 2002): a Hitachi SH-2 (SH7604) at 28.636 MHz with 1 MB of work RAM,
512 KB of regional motherboard BIOS, 8 KB of battery-backed NVRAM, Kaneko's VIEWIII-A tilemap chip (two 64 x 64
tile layers with 4bpp/8bpp modes, rotation/zoom and line/column scroll, plus 256 KB of RAM-based tiles on plane B),
SPCII-A/B RLE-compressed scaling sprites, a HIT collision/region-protection chip, an OKI MSM6242 real-time clock,
and a Yamaha YMZ280B for music and sound effects. The frame is 59.5971 Hz (measured by Guru in MAME), 320 x 240,
on a monitor on its side (`rotate = 90`).

The toolkit's sixth hardware: `hardware = skns` in `game.cfg`. The build defines `SPELUNK_SH2` and `SPELUNK_SKNS`,
and `Board` is `Skns` (`machine/board.h`). It shares the SH-2 build of the SH-3 core (`SPELUNK_SH2`), its on-chip
peripherals (`machine/sh2_onchip.cpp`), its bus/cache slowdown model (`machine/sh2_timing.*`), the static translator
(`tools/translate.py`), and Cave's YMZ280B (`machine/ymz280b.*`).

## What is where

| Piece | File |
|---|---|
| The SH-2 core and on-chip devices (interrupts, free-running timer, divider, DMA, cache/bus registers) | machine/sh3.*, machine/sh2_onchip.cpp |
| What the SH-2's bus and cache cost (the slowdown) | machine/sh2_timing.* |
| The board: memory map, inputs, HIT protection/collision chip, MSM6242 RTC, NVRAM, interrupts, YMZ280B | machine/skns.* |
| Video: VIEWIII-A ROZ/line-scroll tilemaps, palette brightness/alpha, SPCII-A/B RLE scaling sprites | machine/skns_video.cpp |
| The ROM set: BIOS (`skns.zip`), byte-interleaved program, RLE sprites, tiles0/tiles1, YMZ280B samples | runtime/romset_skns.cpp |
| The game program's board adapter (320 x 240 GPU output, NVRAM save, training tools, rollback) | port/hw_skns.h |
| Headless runner: screenshots, hashes, RAM dumps, recordings, WAV, features and hit boxes | port/headless_skns.cpp |

The memory map, HIT chip, video layers and RLE sprite engine follow MAME's `suprnova.cpp`, `suprnova_v.cpp` and
`kaneko_rlespr.cpp` (BSD-3-Clause; see `THIRD_PARTY_NOTICES.md`).

## The games

| Game | Set | Region | Found |
|---|---|---|---|
| Cyvern: The Dragon Weapons (`cyvern`, 1998) | `cyvern` + `skns` | US (`U`) | credits 0x0604D4A3 |
| Sengeki Striker (`sengekis`, 1997) | `sengekis` + `skns` | Asia (`A`) | credits 0x060B186B |

Both play from boot through their stages with YMZ280B sound on the interpreter and on translated code
(`tools/check.sh` and `TIMING=1 tools/check.sh`: 6,000 frames, translated == interpreted and repeatable),
with under one block in a million left to the interpreter ([NATIVE.md](NATIVE.md)).

## The board's slowdown

The Slowdown setting (Arcade perfect by default) uses the SH-2 bus, cache and pipeline model (`machine/sh2_timing.*`),
programmed from each game's own bus state controller registers at boot. No SKNS board has been measured yet and no
FPGA core exists to compare against. Translated and interpreted code charge the same time at the same places
(`TIMING=1 tools/check.sh`).

## The training features

Both games have full training features (`games/cyvern/src/` and `games/sengekis/src/`):

- **Cyvern**:
  - **Start at stage**: Stages 1 through 5 (hook at stage loader `0x04030854`, writing `0x0604D464`).
  - **Straight to the boss**: advances until the sound driver's tune byte (`0x0604D5A3`) reaches a boss theme.
  - **Out of harm, Bombs and Ships never run out**: P1 invincibility timer (`0x06000118`), bombs (`0x0604D507`) and ships (`0x0604D508`).
  - **Hit boxes**: read at Cyvern's software collision engine (`0x04057EC4`) from its `0x100`-stride object pools and ROM hitbox table (`0x040DC000`) — ship core, bullets, enemies, ground targets and player shots.
- **Sengeki Striker**:
  - **Start at stage**: Stages 1-1 through 2-5 (both loops; hook at stage loader `0x0600F368`, setting stage `0x060B1ED4` and loop `0x060B1ED0`).
  - **Straight to the boss**: advances until any of the 8 sound driver channels (`0x060DADE0`, stride `0x40`) switches to the boss theme (`0x8006`).
  - **Out of harm, Bombs and Ships never run out**: P1 ship HP (`0x060C9F68`), bombs (`0x060B1E91`) and ships (`0x060B1E88`).
  - **Hit boxes**: read from the unified 512-slot `0x70`-stride object table (`0x060BC02C`) — ship core, bullets (point hitboxes drawn with a 2x2 minimum), enemies/bosses and player shots.
  - **Respawn in place** (Japhei's, on the Mods tab, off unless chosen): from stage 3 on the play loop leaves `0x060B1EBC`
    at 0, which sends a lost ship back to the start of the section; a hook at `0x0600CB04` sets it to 1, as the game does
    in stages 1 and 2 and at each boss.
