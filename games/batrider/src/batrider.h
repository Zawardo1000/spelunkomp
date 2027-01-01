// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Armed Police Batrider (batrider, Raizing / Eighting, 1998): what is where in its memory.
#pragma once

#include <cstdint>

namespace spelunk::batrider {

// The credits, a byte of work RAM (found 2026-12-16: three coins at the title, the byte that went 1, 2, 3 and back to 2
// at a start; 20FA21 counts the coins too, but is not spent)
constexpr uint32_t kCredits = 0x203400;

// The regions, by their code: the program's first byte, which the game copies to 20FD51 as it starts (0003BE). Their names are
// those of its table at 018168; each has its warning (01819A). 0 is the Japanese game, in Japanese
constexpr const char *kRegions[] = {"Japan", "USA", "Europe", "Asia", "Germany", "Austria", "Belgium", "Denmark", "Finland",
                                    "France", "Great Britain", "Greece", "Holland", "Italy", "Norway", "Portugal", "Spain",
                                    "Sweden", "Switzerland", "Australia", "New Zealand", "Taiwan", "Hong Kong", "Korea", "China"};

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
// Player 1's score, a long in points in the player's record (+0xF4: found 2026-12-21, the long of a game played that
// held the score shown; kept through the continue offer)
constexpr uint32_t kScore1 = kPlayer1 + 0xF4;
// The name at the top of the picture (eight text-layer words), written by 011BEA from the name table: the stage's at
// its start, a boss's as it arrives (Straight to the boss's cue: runtime/batrider_boxes.h)
constexpr uint32_t kNameShown = 0x203E66, kNames = 0x011C0C;
constexpr int kStages = 7;
// Where each stage's command 0824 is in the script (its handler is entered with a5 2 past it)
constexpr uint32_t kStageScript[kStages] = {0x0220F0, 0x023616, 0x024424, 0x02482E, 0x025D92, 0x0263F6, 0x02847E};

// --- What hits what (the game's own tests, 009398 on: runtime/batrider_boxes.h says how they go) ---
// Found 2026-12-17: the tests' code, by Garegga's (the same compare, 0094CE). The view, taken from the across
// positions as objects are drawn
constexpr uint32_t kView = 0x2034E2;
// The ship (player 1's record): its position along at +0x4A and across at +0x4C, its boxes by the table at +0x0A and
// the indexes at +0x14 and +0x16 (0098AA)
constexpr int kShipAlong = 0x4A, kShipAcross = 0x4C, kShipBoxes = 0x0A, kShipLook1 = 0x14, kShipLook2 = 0x16;

// --- Touch movement 1:1 (runtime/batrider_touch.h says how the ship is steered) ---
// Player 2's record, whose ship the game keeps in the picture as it moves the view (so 1:1 leaves the view as it is
// with player 2 in). The player's ship is in a stage with kRound not 0 and kDemo's bit 7 clear (the demonstration's is
// the game's own)
constexpr uint32_t kPlayer2 = 0x2041D4; // (the record 02F23C takes for the other player, from the table at 02F270)
// Where a ship is to take its step across, the one along next (its record in A6)
constexpr uint32_t kStepNext = 0x02F23C;

// The enemies: 0x72-byte records from 20869A, kEnemyCount of them plus one (0094A6, 0098D6)
constexpr uint32_t kEnemies = 0x20869A, kEnemyCount = 0x204056, kEnemySize = 0x72;
// The enemies' bullets: 0x40-byte records from 20B15A, kBulletCount of them plus one (00998E). (The 0x38-byte records
// from 207DDA, tested at 009C86 the same way, are the items the ship picks up)
constexpr uint32_t kBullets = 0x20B15A, kBulletCount = 0x204058, kBulletSize = 0x40;
// Player 1's shots, three lists (each frame the game tests half of them, by the frame's parity: 009398): 24 records
// of 0x4E bytes from 20478A while 20E410 is not 0 (0093C8), 20 from 20562A while 20E414 (00941A), and 80 smaller ones
// of 0x2C bytes from 20625A while 20E416 (0095CE)
constexpr uint32_t kShots = 0x20478A, kShotsOut = 0x20E410, kMoreShots = 0x20562A, kMoreShotsOut = 0x20E414;
constexpr uint32_t kSmallShots = 0x20625A, kSmallShotsOut = 0x20E416;

} // namespace spelunk::batrider
