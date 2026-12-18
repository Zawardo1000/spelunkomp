// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Dogyuun (Toaplan, 1992): the addresses its features use.
#pragma once

#include <cstdint>

namespace spelunk::dogyuun {

// Credits (low byte of the word at 1001A2; 1001A5 is the display copy).
constexpr uint32_t kCredits = 0x1001A3;
// Player 1's remaining ships (low byte of the word at 1003E8; 3 by default).
constexpr uint32_t kShips = 0x1003E9;
// Player 1's held bomb/special item (low byte of the word at 102A6E, offset 0x14 in P1's 102A5A record: 0x0C = bomb).
constexpr uint32_t kBombs = 0x102A6F;
// Current stage (0 to 9: Stages 1 to 10) and checkpoint within the stage.
constexpr uint32_t kCheckpoint = 0x100406;
constexpr uint32_t kStage = 0x100408;
constexpr int kStages = 10;
// Current music track (0x0002 is the boss theme across all 10 stages, triggered from the event table at 02F6E6).
constexpr uint32_t kMusic = 0x10033E;

// Game-state flags (bit 7 set during attract demo).
constexpr uint32_t kGameState = 0x1003C7;

// New game setup (0027FA, right after 0027F4 clears 100408 and before the first stage starts at 001FCE).
constexpr uint32_t kNewGame = 0x0027FA;
// Stage load entry (001FCE, reads stage from 100408 and checkpoint from 100406).
constexpr uint32_t kStageBegins = 0x001FCE;
// Player hit check (006A30: tst.w 0x2(a6); bmi $7896).
constexpr uint32_t kShipHit = 0x006A30;
// Frame collision test (00431E: tests bomb, ships, enemy bullets, enemies, and player shots via box test at 0046B0).
constexpr uint32_t kHitTest = 0x00431E;

// Entity tables tested by 00431E (coordinates at +0x26/+0x28 in 1/128th pixels; half-extents +0x04/+0x06/+0x08/+0x0A).
constexpr uint32_t kShipsRec = 0x102A5A;
constexpr uint32_t kShipSize = 0xC0;
constexpr uint32_t kShipCount = 2;

constexpr uint32_t kBulletsRec = 0x10255A;
constexpr uint32_t kBulletSize = 0x40;
constexpr uint32_t kBulletCount = 20;

constexpr uint32_t kEnemiesRec = 0x100F9A;
constexpr uint32_t kEnemySize = 0x40;
constexpr uint32_t kEnemyCount = 20;

constexpr uint32_t kBossesRec = 0x100A92;
constexpr uint32_t kBossSize = 0x80;
constexpr uint32_t kBossCount = 4;

constexpr uint32_t kGroundRec = 0x100692;
constexpr uint32_t kGroundSize = 0x40;
constexpr uint32_t kGroundCount = 16;

constexpr uint32_t kShotsRec = 0x1014DA;
constexpr uint32_t kShotSize = 0x40;
constexpr uint32_t kShotCount = 66;

constexpr uint32_t kBombRec = 0x10149A;

} // namespace spelunk::dogyuun
