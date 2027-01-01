// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// FixEight's places in its program and work RAM (machine/toaplan2_fixeight.cpp, board = fixeight).
#pragma once

#include <cstdint>

namespace spelunk::fixeight {

// Credits (a word: its low byte), decremented on Start at 002ADC
constexpr uint32_t kCredits = 0x100327;
// Player 1's lives (a word: its low byte; includes active life, set from SW2 at 002AC4 via 002410)
constexpr uint32_t kShips = 0x100671;
// Player 1's bombs (a word: its low byte; 3 at start)
constexpr uint32_t kBombs = 0x100677;
// Stage (0..6: 7 stages), music stage (0..6, table 009976), area/checkpoint within stage, and tile row (scroll >> 10)
constexpr uint32_t kArea = 0x10067C;
constexpr uint32_t kStage = 0x10067E;
constexpr uint32_t kStageMusic = 0x100680;
constexpr uint32_t kScrollRow = 0x100686;
constexpr int kStages = 7;
// Player 1's score (a BCD long: 1000 points is 0x00001000; found by RAM dumps of a game played, 2026-12-22)
constexpr uint32_t kScore1 = 0x1003FC;
// The attract show (bit 7 set through its title, ranking and demonstrations, clear in a game) and player 1's state (2 in
// play alone, 1 with player 2 in, 3 from the last ship lost through the continue offer and the game's end; 0 before a game)
constexpr uint32_t kShow = 0x1003D7;
constexpr uint32_t kPlayer1State = 0x1004C3;

// Pre-boss checkpoint area (kArea) and boss trigger scroll row (kScrollRow, cmd 4 in 009240) for each of the 7 stages
constexpr uint16_t kPreBossArea[kStages] = {7, 7, 9, 8, 5, 8, 7};
constexpr uint16_t kBossRow[kStages] = {0x0218, 0x04C1, 0x0799, 0x0A1A, 0x0C0B, 0x0ED8, 0x1118};

// New game from Start (001EC8): right after P1/P2/P3 init (002AA2..002B26)
constexpr uint32_t kNewGame = 0x001EC8;
// Stage setup (0096CC): where a trip to the boss starts
constexpr uint32_t kStageBegins = 0x0096CC;

// The hit test routine (011F2E):
//   Players: 0x102690, 3 records of 0x80 (active: word[0] & 0x8000); bullet hurtbox center (x - 0x200, y),
//            reaches from ROM 0x11F0C: +X=0, -X=0x200, +Y=0x400, -Y=0x400.
//   Enemy bullets: 0x1022D0, 20 records of 0x30 (active: (word[0] & 0x8000) && byte[1] == 0).
//   Enemies: 0x1017E0, 60 records of 0x28 (active: word[0] & 0x8000).
//   Player shots: 0x1037D0, 12 records of 0x30 (active: (word[0] & 0x8000) && !(word[0] & 0x0100)).
//   All coordinates at +6 (GP9001 X), +8 (GP9001 Y) in 128ths of a pixel; reaches at +0x12 (+X), +0x14 (-X), +0x16 (+Y), +0x18 (-Y).
constexpr uint32_t kHitTest = 0x011F2E;
// Right after both enemy-body (012426) and bullet (0124DA) hit loops set bit 6 of the player record
constexpr uint32_t kAfterPlayerHits = 0x0124EA;

constexpr uint32_t kPlayersRec = 0x102690, kPlayerCount = 3, kPlayerSize = 0x80;
constexpr uint32_t kBulletsRec = 0x1022D0, kBulletCount = 20, kBulletSize = 0x30;
constexpr uint32_t kEnemiesRec = 0x1017E0, kEnemyCount = 60, kEnemySize = 0x28;
constexpr uint32_t kShotsRec = 0x102810, kShotCount = 96, kShotSize = 0x30;

} // namespace spelunk::fixeight
