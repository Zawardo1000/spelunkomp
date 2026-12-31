// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Battle Bakraid (bbakraid, Eighting, 1999): what is where in its memory.
#pragma once

#include <cstdint>

namespace spelunk::bbakraid {

// The credits, a byte of work RAM, where Batrider has its (found 2026-12-16: three coins at the title, the byte
// that went 1, 2, 3 and back to 2 at a start)
constexpr uint32_t kCredits = 0x203400;

// Player 1's record (found 2026-12-17, by its code, laid out as Batrider's with other offsets)
constexpr uint32_t kPlayer1 = 0x20406E;
// The team: a word for each pilot, in five places (20F327: the team's count less 1; the places after it hold a pilot
// already marked lost); bit 0 of a word's low byte set once that pilot is lost (the game's own lives: the team's
// pilots, one ship each)
constexpr uint32_t kTeam = 0x0A, kTeamPlaces = 5, kTeamLast = 0x20F327;
// The bombs held, a byte (1 at a new game, refilled as a pilot is lost; at most 4)
constexpr uint32_t kBombs = kPlayer1 + 0x14C;
// The board's invulnerability switch as the game reads it, a byte (FF: on), and the third switch bank it came from
// (bit 4)
constexpr uint32_t kInvulnerable = 0x20F328, kSwitches3 = 0x20345F;
// A pilot lost: a0 at the pilot flown's word, just marked lost; the first pilot not lost flies next, or (none) the
// game over
constexpr uint32_t kPilotLost = 0x030970;


// --- The stages ---
// The script of Batrider's (and Garegga's) kind: each stage begins with command 0824 and its map's number; the
// command's handler (00D2CA, a5 at the number) adds one to kRound (1 for the first) and loads the map (kMap: 1 FOREST,
// 2 DESERT, 3 CLOUD, 4 NAVAL, 5 SEA SIDE, 6 VALLEY, 7 RAILROAD, 8 EMPIRE, the names the game shows). The course
// branches: the stages after the first two are played in an order of the course's and the player's choosing (one
// game went FOREST, DESERT, SEA SIDE, NAVAL). The attract show's demonstration plays the script from the same place
// (kDemo's bit 7 set then). Found 2026-12-17: the handler traced through a long game, the script's 0824 commands by its
// bytes
constexpr uint32_t kMapCommand = 0x00D2CA, kStageBegins = 0x00D2FC;
constexpr uint32_t kRound = 0x20DFCB, kMap = 0x20DFCC, kDemo = 0x20DFBF;
// Player 1's score, a long in points in the player's record (+0x13C: found 2026-12-21, the long of a game played that
// rose with the score shown)
constexpr uint32_t kScore1 = kPlayer1 + 0x13C;
// The name at the top of the picture (eight text-layer words), written by 00DF7A from the name table: the stage's at
// its start, a boss's as it arrives (Straight to the boss's cue: runtime/batrider_boxes.h)
constexpr uint32_t kNameShown = 0x203E72, kNames = 0x00DF9E;
constexpr int kStages = 8;
// Where each map's command 0824 is in the script (its handler is entered with a5 2 past it)
constexpr uint32_t kStageScript[kStages] = {0x02490C, 0x024ABC, 0x0250F0, 0x0254E6, 0x026246, 0x0267F0, 0x026F5C, 0x027594};

// --- What hits what (the game's own tests, 009672 on: runtime/batrider_boxes.h says how they go, as Batrider's) ---
// Found 2026-12-17: the tests' code, by Batrider's (the same compare, 00980A). The view
constexpr uint32_t kView = 0x2034EC;
// The ship (player 1's record): its position along at +0x6C and across at +0x6E, its boxes by the table at +0x124
// and the indexes at +0x04 and +0x06 (009BD4)
constexpr int kShipAlong = 0x6C, kShipAcross = 0x6E, kShipBoxes = 0x124, kShipLook1 = 0x04, kShipLook2 = 0x06;

// --- Touch movement 1:1 (runtime/batrider_touch.h says how the ship is steered) ---
// Player 2's record, whose ship the game keeps in the picture as it moves the view (so 1:1 leaves the view as it is
// with player 2 in). The player's ship is in a stage with kRound not 0 and kDemo's bit 7 clear (the demonstration's is
// the game's own)
constexpr uint32_t kPlayer2 = kPlayer1 ^ 0x23E; // (the other player's record, as 030018 finds it)
// Where a ship is to take its step across, the one along next (its record in A6)
constexpr uint32_t kStepNext = 0x030090;

// The enemies: 0x72-byte records from 208AE6, kEnemyCount of them plus one (0097CA, 009BF4)
constexpr uint32_t kEnemies = 0x208AE6, kEnemyCount = 0x204062, kEnemySize = 0x72;
// The enemies' bullets: 0x40-byte records from 20AE86, kBulletCount of them plus one (009CB8). (The records from
// 2084C6 and 208226, tested at 00A016, are the items)
constexpr uint32_t kBullets = 0x20AE86, kBulletCount = 0x204064, kBulletSize = 0x40;
// Player 1's shots, four lists: of 0x4E-byte records 16 from 204A06 while 20DD3C is not 0 (0096B2), 20 from 204EE6
// while 20DD3E (009704) and 20 from 2054FE while 20DD42 (009756); and 64 smaller ones of 0x2C bytes from 206C26 while
// 20DD44 (0098FC)
constexpr uint32_t kShots = 0x204A06, kShotsOut = 0x20DD3C, kMoreShots = 0x204EE6, kMoreShotsOut = 0x20DD3E;
constexpr uint32_t kOtherShots = 0x2054FE, kOtherShotsOut = 0x20DD42, kSmallShots = 0x206C26, kSmallShotsOut = 0x20DD44;

} // namespace spelunk::bbakraid
