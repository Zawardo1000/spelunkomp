// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Truxton II's places in its program and work RAM (machine/toaplan2_truxton2.cpp, board = truxton2).
#pragma once

#include <cstdint>

namespace spelunk::truxton2 {

// Game state byte: bit 7 set in attract mode, bit 3 set for 1P, bit 4 for 2P (02303E)
constexpr uint32_t kGameState = 0x1002A3;
// The credits (a word: its low byte), decremented on Start at 02354A
constexpr uint32_t kCredits = 0x1002A5;
// Player 1's ships (a word: its low byte; includes the ship flown, set from SW2 at 023482 via table 01F14A)
constexpr uint32_t kShips = 0x100429;
// Player 1's bombs (a word: its low byte; 3 at start, 0234A4, decremented at 002EE0)
constexpr uint32_t kBombs = 0x10042D;
// The continuous scroll coordinate across all six stages (a long, 0..0xA76000; 023716, 0006B6, 0007F6)
constexpr uint32_t kScroll = 0x1003EA;
constexpr int kStages = 6;

// Starting scroll checkpoints for Stages 1..6 (from the checkpoint table at 000C7A and music table at 000C46):
// Stage 1: 0x0000000 (music 1), Stage 2: 0x01C0000 (music 2), Stage 3: 0x0380000 (music 3),
// Stage 4: 0x0540000 (music 4), Stage 5: 0x0700000 (music 5), Stage 6: 0x08C0000 (music 6).
constexpr uint32_t kStageScrolls[kStages] = {
    0x0000000, 0x01C0000, 0x0380000, 0x0540000, 0x0700000, 0x08C0000,
};
// Boss scroll ranges [start, end) from the music table at 000C46 (where music switches to 0x0007, the boss theme)
constexpr uint32_t kBossRanges[kStages][2] = {
    {0x0178000, 0x01B8000},
    {0x0370000, 0x0380000},
    {0x04E0000, 0x0538000},
    {0x06EA000, 0x06F8000},
    {0x08AC000, 0x08B8000},
    {0x0A60000, 0x0A76000},
};

// A new game from Start (02303E..02309C): right after `move.l #$0, 0xC(a5)` at 02308E, where 0xC(a5) holds the
// starting scroll copied to kScroll at 023716
constexpr uint32_t kNewGame = 0x023096;
// Stage setup complete, spawning Player 1's ship (00083E): where a trip to the boss starts
constexpr uint32_t kStageBegins = 0x00083E;
// Player ship hit check (0017D4: `bclr #6,(a6); bne $1B14`): clearing bit 6 here keeps the ship out of harm without
// SW2 bit 6's pause or infinite bombs side effects
constexpr uint32_t kShipHit = 0x0017D4;

// The hit test routine (025792, called every frame from the main loop at 00030E):
// Each record has bit 4 of byte 0 (0x1000 of word 0) set while active (enemies also test bit 5, 0x2000, for body hits
// against the ship); position at +8 (along, GP9001 X) and +0xA (across, GP9001 Y) in 128ths of a pixel; reaches at
// +0x12 (+X), +0x14 (-X), +0x16 (+Y), +0x18 (-Y).
constexpr uint32_t kHitTest = 0x025792;
constexpr uint32_t kShipsRec = 0x1005E2, kShipCount = 2, kShipSize = 0x40;
constexpr uint32_t kShotsRec = 0x100662, kShotCount = 0x60, kShotSize = 0x30;
constexpr uint32_t kBombsRec = 0x101862, kBombCount = 2, kBombSize = 0x40;
constexpr uint32_t kEnemiesRec = 0x1018E2, kEnemyCount = 0x20, kEnemySize = 0x40;
constexpr uint32_t kBulletsRec = 0x1020E2, kBulletCount = 0x18, kBulletSize = 0x28;
constexpr uint32_t kItemsRec = 0x1024A2, kItemCount = 4, kItemSize = 0x30;

} // namespace spelunk::truxton2
