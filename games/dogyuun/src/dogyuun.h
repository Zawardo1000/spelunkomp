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
// The scene (7 in a game, 4 from the last ship lost through the continue offer and the game's end; the attract show's
// title, ranking and demonstration 1, 2, 5, 11 and 12) and player 1's score (a BCD long; found 2026-12-22 by RAM dumps)
constexpr uint32_t kScene = 0x1003C9;
constexpr uint32_t kScore1 = 0x100342;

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
// Touch movement 1:1 (runtime/toaplan_touch.h): the stick keeps player 1's ship within 0x800 to 0x9400 along (0xC00 on
// while bit 3 of its first byte is set) and 0x600 to 0x7200 across (0072B2). It is steered while it is in play (as
// the hit test takes it) once it has flown in: as a stage begins and as a ship comes back, the game holds the stick up
// while the word at +0x30 (its frames) is below 0x28 (0069DC). Not in the attract show's demonstration (kGameState)
constexpr int kShipAlong = 0x26, kShipAcross = 0x28, kShipFrames = 0x30, kShipFlownIn = 0x28;
constexpr int kShipAlongEdges[2] = {0x800, 0x9400}, kShipAcrossEdges[2] = {0x600, 0x7200}, kShipAlongLeastHeld = 0xC00;
// With two players in, the view goes by the ships' steps (007322: this byte's bit 6 clear) and, as each frame begins, takes
// them with it (0022F0); then they move. They are put again here, between the two
constexpr uint32_t kOnePlayer = 0x1003CB, kShipsShifted = 0x002324;
constexpr uint8_t kOnePlayerBit = 0x40;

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

// Respawn in place (respawn.cpp, by Japhei): the places the two players' way is taken for one
constexpr uint8_t kStateDemo = 0x80;            // (kGameState's bit: the attract show's demonstration)
constexpr uint32_t kShipLost = 0x000650;        // beq $67E: a ship lost, ships left, alone (restart) or not
constexpr uint32_t kShipLostCoop = 0x00067E;
constexpr uint32_t kLastShipLost = 0x0006C0;    // bne $732: the last ship lost, alone
constexpr uint32_t kLastShipLostNext = 0x0006C2;
constexpr uint32_t kShipHitEnd = 0x007A04;      // beq $32A6: the hit, alone (fade, restart) or not
constexpr uint32_t kShipHitCoop = 0x0032A6;
constexpr uint32_t kContinued = 0x000D16;       // btst #6,d6; bne $D50: a continue taken, alone (restart) or not
constexpr uint32_t kContinueCoop = 0x000D22;
constexpr uint32_t kPlayerFlags = 0x1003CB;     // (bit 6: one player alone; 0x5(a5) at the places above)
constexpr uint8_t kAloneBit = 0x40;             // (also in d6 at the continue)
constexpr uint32_t kClearMiddleText = 0x002E02; // the middle text area erased (CONTINUE? and its count)
constexpr uint32_t kGameOver = 0x00076E;        // bne $53C: the game over, alone (its restart already ended it all)
constexpr uint32_t kGameOverCoop = 0x000772;    // the two players' game over: the stage's tasks ended (3D7E, 0780)

} // namespace spelunk::dogyuun
