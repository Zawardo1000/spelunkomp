// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Twin Eagle II: The Rescue Mission (Seta, 1994, on Seta's SSV board): where the game keeps what its features use.
// Read from the program (twineag2: sx002-12.u22 846044dc at E00000) and its runs.
#pragma once

#include <cstdint>

namespace spelunk::twineag2 {

// --- The game ---
// Free play is the board's own switch (DSW2's fourth: 0, on), read by the game each frame
constexpr int kFreePlayDips = 1;
constexpr uint16_t kFreePlayBit = 0x08;

// The stage (three, each of three areas played in the order the player picks them on its map): 16-bit words
// (a byte: 5 through a game and 17 through parts of it, 0 in the attract show; found 2026-12-22 by RAM dumps)
constexpr uint32_t kMode = 0x666, kModeGame = 5, kModeGameToo = 17;
constexpr uint32_t kScore1 = 0xE20C;            // (player 1's score, a long, the low byte first; found the same way)
constexpr uint32_t kStage = 0xE441;      // (from 0; 3 after the last, before the next loop's)
constexpr uint32_t kArea = 0xE443;       // (the area's place in its stage, from 0)
constexpr uint32_t kStageShown = 0xE447; // (kStage + 1, for the map)
constexpr uint32_t kAreaShown = 0xE449;  // (kArea + 1)
// The routine that shows a stage's map, its areas to pick from (called as each stage begins, E07FAC: kStage and
// kArea as they will be played; its picking time longer for a new game's)
constexpr uint32_t kStageMap = 0xE37A0C;

// The tune asked for (a 16-bit word): each area's boss has 3, the last stage's final boss 0x11
constexpr uint32_t kTune = 0xE21E;
constexpr uint8_t kBossTune = 0x03, kFinalBossTune = 0x11;

// --- The players' records (0xA5 bytes each, player 2's after player 1's) ---
constexpr uint32_t kPlayer1 = 0xE2DF, kPlayerSize = 0xA5;
// (16-bit words, the ship's place: X up the stood-up picture, from its bottom, as the board's picture's x; Y across it,
// from the left, in a field wider than the picture, which follows the ship across it: kCamera)
constexpr uint32_t kX = 0x0A, kY = 0x0E;
constexpr uint32_t kShipsOffset = 0x1C;    // (a 16-bit word: the ships besides the one flown; one lost at 0 ends it)
constexpr uint32_t kSafeOffset = 0x1E;     // (a 16-bit word: the frames the ship is out of harm for, 120 as it comes in)
constexpr uint32_t kStateOffset = 0x43;    // (a byte: 2 while the ship is flown, 1 as it comes in or blows up)
constexpr uint32_t kBombsOffset = 0x5F;    // (a 16-bit word: 3 with each ship)
constexpr uint32_t kLoopOffset = 0x85;     // (a byte: the player's loop, 1 from a new game, 2 after the third stage;
                                           // 0 in the attract show, whose ships fly too)
constexpr uint8_t kFlying = 2;

// --- The collisions with the ships ---
// Two routines test a thing against both ships (its box's centre and size, as arguments: 8[ap] x, a[ap] y, c[ap] its
// kind (0x81: one that can hit a ship), e[ap] width, 10[ap] height; ap, the V60's r30): the first for the game's
// objects (a case of E18F8B's), the second (E19C55) for the enemies' bodies. Each begins with player 1's test, and
// each player's test lets the thing through while the ship's safe timer runs (kSafe...: the test, and where it goes
// then)
constexpr uint32_t kObjectTest = 0xE19ABF, kBodyTest = 0xE19C7E;
constexpr uint32_t kSafe[4][2] = {{0xE19B2B, 0xE19B6C}, {0xE19BEF, 0xE19C30}, {0xE19CEA, 0xE19D2B}, {0xE19DAE, 0xE19DEF}};
constexpr uint16_t kHarmful = 0x81;
constexpr int kBulletMost = 12; // (the objects' test's bullets: 8 across; its aircraft, 24 and more)
// Where the picture is across the field (a 16-bit word: the field's Y at its left edge)
constexpr uint32_t kCamera = 0xE463;
// The board's picture (before it is stood up) from the game's places: its x the game's X less this, its y the game's
// Y less kCamera
constexpr int kPictureX = 18;
// The ship's box (the tests': 7 each side of its place)
constexpr int kShipHalf = 7;

} // namespace spelunk::twineag2
