// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Daioh's places in its program and work RAM (machine/seta.h). The program keeps A5 at 100000 and finds its variables from
// it: $754A(A5) in its code is 10754A here.
#pragma once

#include <cstdint>

namespace spelunk::daioh {

// The credits (a word, nine at most: 0009AE), taken at a game's start at 00AE68 and at a continue at 00C25C
constexpr uint32_t kCredits = 0x10745F;
// The stage (a word, 0 to 13: seven, and the same seven again, harder; 00B5B6), and how far it has gone by (a word)
constexpr uint32_t kStage = 0x10754A, kGone = 0x1075CE;
constexpr int kStages = 14, kRound = 7;
// Where in each of the seven the boss's tune begins (the stage's script, records of 16 bytes that 009FE4 goes through, has
// it played there: a record of the kind 11, tune 7; the stages' scripts are the table's at 037202 in the order 3, 4, 5,
// 0, 1, 2, 6). The last stage is a boss from its beginning
constexpr int kBossAt[kRound] = {0x2B92, 0x1600, 0x1670, 0x1B85, 0x1BA0, 0x1685, 0};
// The attract show's demonstration (a word, not 0 while it plays: 0007D2; 0 from a game's start: 00AD7C), and the game is
// over (a word: 00BA02; 0 from a game's start: 00ADE0)
constexpr uint32_t kDemo = 0x1067F8, kOver = 0x107494;
// The stage is won (a word)
constexpr uint32_t kStageWon = 0x10756C;

// A new game's start: its variables are clear and the credits not yet taken. Then a stage's beginning, wherever in the
// stage it begins
constexpr uint32_t kNewGame = 0x00ADFA, kStageBegins = 0x00AEDC;

// The ships left besides the one flown (a word for each player, below 0 for one not in the game: a game's start puts both
// there first, 00ADFA. Both are 0 from the board's start and through the attract show), the bombs (a word each), the scores
// (a long each)
constexpr uint32_t kShips1 = 0x10754C, kShips2 = 0x10754E, kBombs1 = 0x107550, kScore1 = 0x107484;

// Everything that moves is a record of 40 bytes: what it is (a byte, 0 for nothing, above C0 for what is not touched), its
// place in the picture (+2 across, +4 up), its place in the stage (+8 and +C, 16.16 pixels), its strength (+14, a word),
// and its box in the picture as the hit test takes it (+38 and +3A the most and the least across, +3C and +3E up, words).
// The bullets and what else is let go of, the enemies, each player's shots, and the ships
constexpr uint32_t kRecordSize = 0x40;
constexpr uint32_t kLetGo = 0x103084, kLetGoCount = 40;
constexpr uint32_t kEnemies = 0x103A84, kEnemyCount = 80;
constexpr uint32_t kShots1 = 0x104E84, kShots2 = 0x105584, kShotCount = 29;
constexpr uint32_t kShip1 = 0x105CC4, kShip2 = 0x105D04;
constexpr uint8_t kShipFlown = 0x10;
// Where what may touch a ship is tested against the two of them (each such record's own code comes here), and where that
// ends
constexpr uint32_t kShipsTested = 0x00A6E2, kShipsTestedEnd = 0x00A6E8;
// What comes there of what is let go of (the bullets and missiles), and of the enemies (those that fly: the others are only
// shot at): their code, found from the table at 0099B2, calls the test
constexpr uint8_t kBulletKinds[] = {0x14, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x47, 0x54, 0x84, 0xA5, 0xA6};
constexpr uint8_t kBodyKinds[] = {0x30, 0x31, 0x32, 0x33, 0x37, 0x38, 0x39, 0x3A, 0x3B, 0x43, 0x46, 0x48, 0x49, 0x4A, 0x4B,
                                  0x4C, 0x4E, 0x56, 0x69, 0x6A, 0x6B, 0x6F, 0x71, 0x72, 0x75, 0x82, 0x83, 0x8D, 0x8F, 0x9A};

// Where the game keeps the ship in the picture (00F5B2), and how much of its place across is the view's (a word: a value that
// goes toward the ships' places across, 8 a frame, 00BF8A, moves it by an eighth of its way)
constexpr uint32_t kView = 0x1075EC;
// The game counts across from the picture's last line: this less a place is the line it is at
constexpr int kAcross = 240;
constexpr int kAcrossEdges[2] = {0x0F, 0xE0}, kUpEdges[2] = {0x18, 0x14F};
// Where a ship is to take its step (its record in A4; the view has moved by then): each speed of its record (words, in
// 256ths of a pixel) added to its place across and up, and its place in the picture and its box made from them (009EA0)
constexpr uint32_t kStepNext = 0x00F5A6;
constexpr uint32_t kSeenAcross = 2, kAcrossOffset = 8, kUpOffset = 0xC, kAcrossSpeed = 0x10, kUpSpeed = 0x12;
// (a word, not 0 while the game itself flies the ships)
constexpr uint32_t kFlownIn = 0x107598;

// The game's own loop, a player's last or only ship gone (00B054): whether the stage starts again from a checkpoint (not
// where 107596 says a boss that is not left is on), and where it goes on with the ships put back in instead: player 1's,
// player 2's, and past them
constexpr uint32_t kFromCheckpoint = 0x00B06E, kGoesOn = 0x00B0D0;
constexpr uint32_t kShip1Back = 0x00B312, kShip2Back = 0x00B342, kShipsBack = 0x00B372;

} // namespace spelunk::daioh
