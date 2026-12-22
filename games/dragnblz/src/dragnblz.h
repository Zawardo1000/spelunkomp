// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Dragon Blaze: where things are in the game's memory, with what each was found from.
#pragma once

#include "../../../runtime/psikyosh_game.h"

#include <cstdint>

namespace spelunk::dragnblz {

// The credits (a byte; found as the one byte of RAM that counts three coins in, 0 to 3, and gives one up to Start)
constexpr uint32_t kCredits = 0x0606678Cu;

// --- A game's beginning (the engine's state machine: runtime/psikyosh_game.h) ---
// The word that says what the program is doing: 9 the ship chosen, 1 a stage begun, 10 a stage played
// (found from the new game's code, which writes 5 there, and by watching it from the coin to the first stage)
constexpr uint32_t kState = 0x060668A4u;
// State 1's routine, called from the state machine's table
constexpr uint32_t kBeginStage = 0x0601D2F4u;
// 0 in a real game (the word the state machine tests after it has set a new game up: not 0, the attract show goes on)
constexpr uint32_t kMode = 0x0606001Au;
// The stage's number and, after it, the loop's (bytes; found by watching the copy of it that changes as stage 2 begins
// being written: a new game sets both to 0, a stage's end adds one, and the second loop begins at 7)
constexpr uint32_t kStage = 0x060669C2u;
constexpr int kStagesPerLoop = 7;

// --- Player 1's record (found by RAM dumps of ships being lost and bombs used, and what writes the words) ---
constexpr uint32_t kShips = 0x06070F30u;      // the ships left, the one flown with them (a word)
constexpr uint32_t kBombs = 0x06070F32u;      // the bombs left (a word)
constexpr uint32_t kSafeFrames = 0x06070F74u; // the frames the ship is still out of harm for (a word, 0x120 as it comes back)
// Touch movement 1:1 (found 2026-12-21): the ship's place (16.16, across then up: record + 4, where its boxes are
// placed), the word that is 0x8004 while the player steers it (record + 0x6C: 0x8010 as it flies in, a new ship at
// once after a hit; 0x8002 at the continue: by RAM dumps across a game with its ships lost), and its edges (the
// steering's, 0x0601030C: the whole pixels kept within the words at +0x88 to +0x8E of the ship's table, record + 0x300)
constexpr psikyosh::ShipPlaces kShip = {0x06070EF8u, 0x06070F60u, 0x8004, 0x060711F4u, 0x88};

// 1 while a boss is on (a word; found as the one that is so in RAM dumps of the first two stages)
constexpr uint32_t kBossOn = 0x0607C6D2u;

// --- What hits what (the engine's groups of boxes: runtime/psikyosh_game.h, HitLists) ---
// Found 2026-12-18 from the word set to 2 as the ship is hit (0x06070F76u, player 1's record + 0x82): what sets it
// is called from the routine that tests the bullets, one of those kHitTests calls for each pair of lists.
constexpr uint32_t kHitTests = 0x06017790u;
constexpr psikyosh::HitLists kHitLists = {
    0x0607CAD4u, 0x0607CADCu, 0x0607CAE0u, 0x0607CAD0u, 0x0607CAE4u,                                   // the ship, the enemies' bodies, those that can be shot, the player's
                                                                       // groups, what the ship touches
    0x06070ED4u, 0x06070BD4u, 0x06068DD4u, 84, 0x0607CAE8u, // the enemies' bullets
    0x0607CCF0u, 0x0607CC60u, 0x0607715Cu, 52,              // the player's shots
    0x0607CE72u, 0x0607CCF2u, 0x06077FFCu, 92,              // and the larger ones
};

} // namespace spelunk::dragnblz
