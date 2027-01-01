// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Batsugun Special Version's places in its program and work RAM (its 68000's side: machine/toaplan2_batsugun.cpp). Found 2026-12-17:
// RAM dumped through plays and compared, and the code that reads it. The Special Version's program is another build
// of the same code (found 2026-12-18): its routines and tables were found by the original's bytes around each place,
// each found once in it, and its RAM checked in play as the original's. The addresses in the notes below are the
// original's; the constants are this program's.
#pragma once

#include <cstdint>

namespace spelunk::batsugunsp {

// The credits: the low byte of the word at 100E84 (097C on)
constexpr uint32_t kCredits = 0x100E85;

// --- The board's switches as the game keeps them ---
// SW2, copied from the RAM it shares with the V25 by the blank's interrupt each frame (083A); its bit 6 is the
// invulnerability switch, which the game tests there (08F4, 1C72 and eight more places). At 0844 the copy has the test
// switch's bit (in d0, bit 6) put over it: Out of harm puts its own there
constexpr uint32_t kSwitches2 = 0x100E81;
constexpr uint32_t kSwitchCopy = 0x000844;

// --- Player 1 ---
// The ships left, the one flown counted (3, 2, 1: the game is over as the last is lost), and the bombs (a byte, 3 at a
// ship's start, one less for each bomb; 101408, taken for them until 2026-12-18, is the ship's box's reach upward,
// 0300, which Bombs held wrote over)
constexpr uint32_t kShips = 0x10139B, kBombs = 0x101415;

// --- The stages ---
// The stage (a word, 0 for the first: five, then the game goes round again), 0 from the clear of the game's state
// (BF9E) when the attract show begins or a coin is put in; the attract show's demonstrations set their own (C6B2). The
// game's hidden stage select (the invulnerability switch on and player 2's buttons held, 1F3E) sets it as Start at stage
// does, before the stage begins.
constexpr uint32_t kStage = 0x1013AA;
// Player 1's score, a long in BCD points (found 2026-12-21, as in Batsugun: the long of a game played that held the
// score shown; kept through the continue offer)
constexpr uint32_t kScore1 = 0x101096;
constexpr int kStages = 5;
// What the game is doing (a word): 2 the attract show, 4 the title with a credit, 0B the player select, 7 a game
// played (1, 3 and 5 the attract show's demonstrations). A game begins at D2E0, which sets it from d7: 7 from the
// player select
constexpr uint32_t kMode = 0x1011FC;
constexpr uint32_t kNewGame = 0x00D644;
constexpr uint16_t kModePlay = 7, kModePlay2 = 6, kModeSelect = 0x0B;
// The palettes a stage fades in as it begins (8758, 8768: lists of banks, 16 colours a bank): stage 1's list (2F580)
// is the others' (2F590) with the score bar's and the shared banks in front (01-04, 20-7F), which later stages leave
// as stage 1 left them. A game begun at a later stage is given stage 1's list, there (876E, the list's address in a0)
constexpr uint32_t kStageFadeList = 0x0089D6;
constexpr uint32_t kFirstStageFades = 0x02FA96;
// The score bar at the screen's foot is drawn while this word is not 0 (17C0A): stage 1's take-off sets it as the ship
// leaves its hangar (8804), and it stays set through the later stages; a game begun at a later stage sets it itself
constexpr uint32_t kBarShown = 0x1013F0;
// A stage begins (its tune asked for, 873C)
constexpr uint32_t kStageBegins = 0x0089A4;
// The stage's progress (a long, from 0 at its start), and where each stage's boss comes: the warning (887C, a long a
// stage) and the boss and its tune (88AA), as the game compares them (0872, 08A0)
constexpr uint32_t kProgress = 0x1013A0;
constexpr uint32_t kBossTable = 0x008B12;

// --- The hit boxes (the game's test of them: 3A59E, 3A5B4) ---
// Every record has its position at +6 (along the stage: the picture's across before it is turned) and +8, in 128ths
// of a pixel of the picture, and its box's reach from there at +0x10 (on along), +0x12 (back along), +0x14 and +0x16
// (across, down and up): two boxes meet when they overlap, their edges included. A record is in use while its first
// word's top bit is set.
// The ships (player 1's, player 2's); a ship hit has bit 4 of its first byte set
constexpr uint32_t kShip1 = 0x1013F2, kShip2 = 0x101432;

// --- Touch movement 1:1 ---
// The stick steps the ship's position (the words at +6, +8) and keeps it within 0x1000 to 0x8C00 along and 0x600 to
// 0x7200 across (found by the stick held to each side). The ship is steered while it is in use, not hit (bit 12 of its
// first word) and the stage not ending (bit 13: set as a boss is destroyed, 021FEC, the game flying the ship from
// there), in a game played (kMode 7: not the attract show's demonstrations), once it has left stage 1's hangar: until
// then the byte at +0x1A is 0 (it sits there as the stick is pushed, then flies out by itself; a ship back after one
// lost is steered at once)
constexpr int kShipAlongEdges[2] = {0x1000, 0x8C00}, kShipAcrossEdges[2] = {0x600, 0x7200};
constexpr uint32_t kShipOut = 0x1A;
// The enemy bullets: 40 records of 0x40 bytes, a bullet while bit 0 of its first word is set (and bit 4 not: it has
// hit), its box a point
constexpr uint32_t kBullets = 0x102F76, kBulletCount = 40, kBulletSize = 0x40;
// The enemies: two lists of records of 0x20 bytes (66 and 30); bit 6 of the first word: its body hits the ship; bit 5:
// the shots hurt it, unless bit 3 is set or its strength (+0x18) is below 0
constexpr uint32_t kEnemies = 0x102136, kEnemyCount = 66, kMoreEnemies = 0x10463C, kMoreEnemyCount = 30, kEnemySize = 0x20;
// The shots (player 1's, player 2's): 32 records of 0x20 bytes each, a shot while its type (the first word's low four
// bits) is not 6 and its power (+0x18) not below 0
constexpr uint32_t kShots1 = 0x101472, kShots2 = 0x101872, kShotCount = 32, kShotSize = 0x20;

} // namespace spelunk::batsugunsp
