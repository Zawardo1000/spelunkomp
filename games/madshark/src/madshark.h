// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Mad Shark's places in its program and work RAM (machine/seta.h). The program keeps A5 at 200000 and finds its variables
// from it: $1CBA(A5) in its code is 201CBA here.
#pragma once

#include <cstdint>

namespace spelunk::madshark {

// The credits (a word, nine at most: 001E68), taken at Start at 0059EC and 005A1C, at a continue at 007246
constexpr uint32_t kCredits = 0x201CBB;
// What the program is doing (a word: 005A52 puts 1 there as a game begins), and the attract show's demonstration (a
// word, not 0 while it plays: 00FECA, 00A86C; 0 from a game's start: 006024)
constexpr uint32_t kDoing = 0x200480, kDemo = 0x205EC2;
constexpr int kDoingGame = 1;
// The round (a word, 0 to 6: 00EB46 adds one as a round's boss is beaten), the part of it a ship lost goes back to (a word),
// and how far the ground has gone by (a word: every round's is one long way, the next's after the last's)
constexpr uint32_t kRound = 0x205E9A, kGone = 0x201D08;
constexpr int kRounds = 7;
// Where in each round its boss's tune begins (the round's script, a list of places and what is done there, calls 00E118)
constexpr int kBossAt[kRounds] = {0x0FE0, 0x21E0, 0x3DE0, 0x56E0, 0x78E0, 0x92E0, 0xAB40};
// The round is won, and the ship flies on to the next (a word: 00EA48)
constexpr uint32_t kRoundWon = 0x205EBC;

// A new game's beginning, once: the round is set up (00F5B6, by the round's and the part's words) as this is called, and
// has begun at the next
constexpr uint32_t kNewGame = 0x00602A, kRoundBegun = 0x006030;

// The makers' own switch: 0 here and nothing hurts the ship (00A12C, 00A1EA). The program sets it as the board starts, to
// 0 only with a switch of the board's on that no manual lists and the bomb button held (0020C4)
constexpr uint32_t kCanBeHurt = 0x201CAC;

// A player's record (8A bytes each): 0 playing, 1 not in the game, 2 the last ship lost, 3 a ship lost (a word); the
// ships left besides the one flown (+28, a word), the score (+2A, a long), its place up the picture (+30) and
// across the stage (+32, both words, pixels) and its box from there (+34, +36, its size +38, +3A), the bombs (+44, a
// word), blowing up (+56, a word), the frames it is still out of harm for (+62, a word), its shots (+72, their address)
constexpr uint32_t kPlayer1 = 0x201D3A, kPlayer2 = 0x201DC4;
constexpr uint32_t kShips = kPlayer1 + 0x29, kBombs = kPlayer1 + 0x45, kScore = kPlayer1 + 0x2A;
// The view's place across the stage (a word), and where the game keeps the ship: up the picture, and across from the
// view (00713E)
constexpr uint32_t kView = 0x201D0A;
constexpr int kUpEdges[2] = {0, 0x140}, kAcrossEdges[2] = {-0x10, 0xC0};
// Once a frame, the view having gone across by where the ships are, and before they take their steps (00DB6C, called from
// 005F16, the ships' from 005E64 and 005E6E)
constexpr uint32_t kViewMoved = 0x00DC88;

// The hit tests (00993E): the enemies' records, on while not 0, that shots hurt (+16) and that hurt the ship (+18), their
// place (+C, +E), their box from there (+1A, +1C) and its size (+1E, +20); the bullets', on while above 0, harmless
// while +8 is not 0 (+4, +6; +A, +C; +E, +10); a player's shots (+E, +10; +12, +14; +16, +18). Edges that meet touch
constexpr uint32_t kEnemies = 0x2035E8, kEnemySize = 0x98, kEnemyCount = 40;
constexpr uint32_t kBullets = 0x204DA8, kBulletSize = 0x36, kBulletCount = 64;
constexpr uint32_t kShotSize = 0x42, kShotCount = 32;

// A player lost a ship (their state is 3), in the game's own loop (005DE0): where the round ends for it, player 1 alone,
// player 2 alone, or the two of them; and where the loop goes on
constexpr uint32_t kRoundStopped = 0x005E0A, kRoundNotStopped = 0x005E0C;
constexpr uint32_t kAlone1 = 0x005E2C, kAlone1GoesOn = 0x005E32, kAlone2 = 0x005E4C, kAlone2GoesOn = 0x005E50;
// A ship comes in: its place up the picture is set, and its place across is about to be the middle; and that done
constexpr uint32_t kShipPlaced = 0x0064C8, kShipPlacedEnd = 0x0064D8;

} // namespace spelunk::madshark
