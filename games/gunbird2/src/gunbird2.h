// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Gunbird 2: where things are in the game's memory, with what each was found from.
#pragma once

#include "../../../runtime/psikyosh_game.h"

#include <cstdint>

// Found 2026-12-18, most of them by matching Gunbird 2's code in RAM with the routines of Strikers 1945 III and Dragon
// Blaze that use each place there (the engine is the same), then by watching them in play.

namespace spelunk::gunbird2 {

// The credits (a byte)
constexpr uint32_t kCredits = 0x0604C62Cu;

// --- A game's beginning (the engine's state machine: runtime/psikyosh_game.h) ---
// The word that says what the program is doing: 9 the character chosen, 1 a stage begun, 10 a stage played
constexpr uint32_t kState = 0x0604C744u;
// State 1's routine, from the state machine's table
constexpr uint32_t kBeginStage = 0x0601EB2Cu;
// 0 in a real game
constexpr uint32_t kMode = 0x06040020u;
// The stage's number and, after it, the loop's (bytes)
constexpr uint32_t kStage = 0x0604C8C0u;
constexpr int kStagesPerLoop = 7;

// --- Player 1's record (0x06055010u) ---
constexpr uint32_t kShips = 0x0605502Cu;      // the lives left, the one played with them (a word)
constexpr uint32_t kBombs = 0x0605502Eu;      // the bombs left (a word)
constexpr uint32_t kSafeFrames = 0x06055062u; // the frames the player is still out of harm for (a word, 0x122 from a hit)
// (the word after it is 0xB in the frame the player is hit in, 1 else)
// Touch movement 1:1 (found 2026-12-21): the ship's place (16.16, across then up: the record's first words, where its
// boxes are placed, by RAM dumps), the word that is 9 while the player steers it (record + 0x44: 33 as it flies in, a
// new ship at once after a hit; 5 at the continue: by RAM dumps across a game with its ships lost), and its edges (the
// steering's, 0x06010BEC: the whole pixels kept within the words at +112 to +118 of the ship's table, record + 0x24)
constexpr psikyosh::ShipPlaces kShip = {0x06055010u, 0x06055054u, 9, 0x06055034u, 112};

// The tune the sound driver plays (a byte)
constexpr uint32_t kTune = 0x0604C631u;
constexpr int kBossTunes[] = {4, 9}; // (14 is played as one is beaten, 11 for the last one's second half)

// --- What hits what (the engine's groups of boxes: runtime/psikyosh_game.h, HitLists) ---
// From the routine that tests them all (0x06016340u) and the one that tells whether a place is free of them
// (0x060177D4u), which walk every list.
constexpr psikyosh::HitLists kHitLists = {
    0x0605CF74u, 0x0605CF70u, 0x0605CF78u, 0x0605CF6Cu, 0x0605CF80u, // the player, the enemies' bodies, those that can
                                                                     // be shot, the player's groups, what is touched
    0x06054FD4u, 0x06054CD4u, 0x0604ECD4u, 64, 0x0605CF84u,          // the enemies' bullets
    0x0605D0E0u, 0x0605D0A0u, 0x06055188u, 52,                       // the player's shots
    0x0605D262u, 0x0605D0E2u, 0x06055808u, 80,                       // and the larger ones
    0, 4, 50, false,
};

} // namespace spelunk::gunbird2
