// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Armed Police Batrider (batrider, Raizing / Eighting, 1998): what is where in its memory.
#pragma once

#include <cstdint>

namespace spelunk::batrider {

// The credits, a byte of work RAM (found 2026-12-16: three coins at the title, the byte that went 1, 2, 3 and back to 2
// at a start; 20FA21 counts the coins too, but is not spent)
constexpr uint32_t kCredits = 0x203400;

// Player 1's record (player 2's follows at 2041F2): what follows is at its offsets (found 2026-12-17, by its code)
constexpr uint32_t kPlayer1 = 0x204062;
// The pilot flown: a word, one of the team's (below), bit 0 of its low byte clear
constexpr uint32_t kPilot = 0x12;
// The team: a word for each pilot, in the order they fly (20F9FD: their count less 1); bit 0 of a word's low byte set
// once that pilot is lost (the game's own lives: the team's pilots, one ship each)
constexpr uint32_t kTeam = 0x1A, kTeamLast = 0x20F9FD;
// The bombs held, a byte (the game gives 1 at a new game and refills them as a pilot is lost; at most 4)
constexpr uint32_t kBombs = kPlayer1 + 0x112;
// The board's invulnerability switch as the game reads it, a byte (FF: on; SW3 bit 4, the game's copy of it)
constexpr uint32_t kInvulnerable = 0x20F9FE;
// The third switch bank as the game read it (bit 4: the invulnerability switch)
constexpr uint32_t kSwitches3 = 0x203455;
// A pilot lost: the team's words searched for the pilot flown (a0 at its word, d7 the pilots after it), the pilot
// marked lost, then the next flown, or (d7 0: none after it) the game over
constexpr uint32_t kPilotLost = 0x02FA5E;


// --- The stages ---
// The game is run by a script of its own, as Garegga's: each stage begins with command 0824 and its map's number (a
// word); the command's handler (010B50, entered with a5 at the number) loads the map (kMap: 1 M.CITY, 2 AIRPORT,
// 3 SKY HIGH, 4 S.SYSTEM, 5 HIGH-WAY, 6 Z.CITY, 7 BUILDING, the names the game shows) and adds one to kRound, the
// stage being played (1 for the first). The attract show's demonstration plays the same script from the same place
// (kDemo's bit 7 set then). Found 2026-12-17: the handler traced through the Normal course with the board's
// invulnerability switch on, the script's 0824 commands by its bytes
constexpr uint32_t kMapCommand = 0x010B50, kStageBegins = 0x011BEA;
constexpr uint32_t kRound = 0x20E6A9, kMap = 0x20E6AA, kDemo = 0x20E69D;
constexpr int kStages = 7;
// Where each stage's command 0824 is in the script (its handler is entered with a5 2 past it)
constexpr uint32_t kStageScript[kStages] = {0x0220F0, 0x023616, 0x024424, 0x02482E, 0x025D92, 0x0263F6, 0x02847E};

// --- What hits what (the game's own tests, 009440 on; as Garegga's, the same boxes) ---
// Positions are words in 128ths of a pixel, "along" up the stage and "across" it; an object's pixel across the
// picture is (across - kView) / 128 (kView: the field's place under the picture, taken from the across positions as
// objects are drawn). A box is four words: its half size along, its centre's offset along, its half size across,
// its offset across. Found 2026-12-17: the tests' code, by Garegga's (the same compare, 0094CE)
constexpr uint32_t kView = 0x2034E2;
// The ship (player 1's record, kPlayer1: bit 15 of its first word while it is in play): its position along at +0x4A
// and across at +0x4C; its boxes found by two indexes into tables (+0x0A: a long, the table; +0x14 and +0x16), 0098AA,
// four words each to one whose half size along is 0 (the bullets meet any of them; an enemy's body only the first)
constexpr int kShipAlong = 0x4A, kShipAcross = 0x4C, kShipBoxes = 0x0A, kShipLook1 = 0x14, kShipLook2 = 0x16;
// The enemies: 0x72-byte records from 20869A, kEnemyCount of them plus one. First byte: bit 3 hits the ship (0098D6),
// bit 1 is hurt by the shots (0094A6); the second byte's bit 6 takes it out of the tests, and so does +0x24 below +0x6E.
// Their boxes run on from the long at +0x1A, four words each, to one whose half size along is 0; the position +0x2A
// along, +0x2C across
constexpr uint32_t kEnemies = 0x20869A, kEnemyCount = 0x204056;
constexpr int kEnemySize = 0x72, kBoxes = 0x1A, kEnemyAlong = 0x2A, kEnemyAcross = 0x2C;
constexpr int kEnemyShown = 0x24, kEnemyFrom = 0x6E;
constexpr uint8_t kHitsShip = 0x08, kShotsHurt = 0x02, kNotTested = 0x40;
// The enemies' bullets: 0x40-byte records from 20B15A, kBulletCount of them plus one; bit 3 of the first byte while
// one hits the ship; one box at +0x1A, the position +0x2A along and +0x2C across, tested against each of the ship's
// boxes (00998E). (The 0x38-byte records from 207DDA, tested at 009C86 the same way, are the items the ship picks up)
constexpr uint32_t kBullets = 0x20B15A, kBulletCount = 0x204058;
constexpr int kBulletSize = 0x40, kBulletAlong = 0x2A, kBulletAcross = 0x2C;
// Player 1's shots, in three lists the game tests each its own way (each frame half of the tests, by the frame's
// parity: 009398). Two of 0x4E-byte records: 24 from 20478A (while kShotsOut is not 0; 0093C8) and 20 from 20562A
// (while kMoreShotsOut is not 0; 00941A); bit 3 of the first byte while one is in flight, its box the first at +0x1A,
// the position +0x2A along and +0x2C across. And eighty 0x2C-byte records from 20625A (while kSmallShotsOut is not 0;
// 0095CE): bit 3 while in flight, its boxes found as the ship's (+0x0A the table, +0x10 and +0x12 the indexes), the
// position +0x16 along and +0x18 across
constexpr uint32_t kShots = 0x20478A, kShotsOut = 0x20E410, kMoreShots = 0x20562A, kMoreShotsOut = 0x20E414;
constexpr int kShotCount = 24, kMoreShotCount = 20, kShotSize = 0x4E, kShotAlong = 0x2A, kShotAcross = 0x2C;
constexpr uint32_t kSmallShots = 0x20625A, kSmallShotsOut = 0x20E416;
constexpr int kSmallShotCount = 80, kSmallShotSize = 0x2C, kSmallShotBoxes = 0x0A, kSmallShotLook1 = 0x10, kSmallShotLook2 = 0x12,
              kSmallShotAlong = 0x16, kSmallShotAcross = 0x18;
constexpr uint8_t kShotOn = 0x08;

} // namespace spelunk::batrider
