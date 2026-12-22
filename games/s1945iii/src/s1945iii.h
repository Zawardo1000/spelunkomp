// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Strikers 1945 III: where things are in the game's memory, with what each was found from.
#pragma once

#include "../../../runtime/psikyosh_game.h"

#include <cstdint>

namespace spelunk::s1945iii {

// The credits (a byte; found as the one byte of RAM that counts three coins in, 0 to 3, and gives one up to Start)
constexpr uint32_t kCredits = 0x060678D8u;

// --- A game's beginning (the engine's state machine: runtime/psikyosh_game.h) ---
// The word that says what the program is doing: 9 the ship chosen, 1 a stage begun, 10 a stage played
// (found from the new game's code, which writes 5 there, and by watching it from the coin to the first stage)
constexpr uint32_t kState = 0x060679F0u;
// State 1's routine, called from the state machine's table
constexpr uint32_t kBeginStage = 0x0601E31Cu;
// 0 in a real game (the word the state machine tests after it has set a new game up: not 0, the attract show goes on)
constexpr uint32_t kMode = 0x06060020u;
// The stage's number and, after it, the loop's (bytes; found by watching the copy of it that changes as stage 2 begins
// being written: a new game sets both to 0, a stage's end adds one, and the second loop begins at 8)
constexpr uint32_t kStage = 0x06067B2Eu;
constexpr int kStagesPerLoop = 8;

// --- Player 1's record (found by RAM dumps of ships being lost and bombs used, and what writes the words) ---
constexpr uint32_t kShips = 0x0607271Cu;      // the ships left, the one flown with them (a word)
constexpr uint32_t kBombs = 0x0607271Eu;      // the bombs left (a word)
constexpr uint32_t kSafeFrames = 0x06072760u; // the frames the ship is still out of harm for (a word, 0x120 as it comes back)
// Touch movement 1:1 (found 2026-12-21): the ship's place (16.16, across then up, where its boxes are placed: the
// steering's record is 0x0607268C, the place at +4), the word that is 0x8004 while the player steers it (+0xC2: 0x8010
// as a ship flies in, 0x8002 at the continue, as Dragon Blaze's; by RAM dumps across a game with its ships lost), and
// its edges (the steering's, 0x0600F780: the whole pixels kept within the words at +0x8C to +0x92 of the ship's table,
// +0x98)
constexpr psikyosh::ShipPlaces kShip = {0x06072690u, 0x0607274Eu, 0x8004, 0x06072724u, 0x8C};

// The tune the sound driver plays (a byte; found as the byte that is one value through each stage and another through
// its boss, in RAM dumps of the first three stages)
constexpr uint32_t kTune = 0x060678DDu;
constexpr int kBossTunes[] = {9, 12, 13}; // (12 the big ones' from stage 1-5 on, 13 the last one's; 10 is played as one is beaten)

// --- What hits what (the engine's groups of boxes: runtime/psikyosh_game.h, HitLists) ---
// Found 2026-12-18 from the word set to 2 as the ship is hit (0x06072762u, player 1's record + 0x82): what sets it
// is called from the routine that tests the bullets, one of those kHitTests calls for each pair of lists.
constexpr uint32_t kHitTests = 0x06016374u;
constexpr psikyosh::HitLists kHitLists = {
    0x0607E6A8u, 0x0607E6B0u, 0x0607E6B4u, 0x0607E6A4u, 0x0607E6B8u,                                   // the ship, the enemies' bodies, those that can be shot, the player's
                                                                       // groups, what the ship touches
    0x06072644u, 0x06072344u, 0x06069F44u, 88, 0x0607E6BCu, // the enemies' bullets
    0x0607E8C0u, 0x0607E830u, 0x0607807Cu, 52,              // the player's shots
    0x0607EA42u, 0x0607E8C2u, 0x06078F1Cu, 108,              // and the larger ones
};

} // namespace spelunk::s1945iii
