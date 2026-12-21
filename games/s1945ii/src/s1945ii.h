// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Strikers 1945 II: where things are in the game's memory, with what each was found from.
#pragma once

#include <cstdint>

namespace spelunk::s1945ii {

// The credits (a byte; found as the one byte of RAM that counts three coins in, 0 to 3, and gives one up to Start)
constexpr uint32_t kCredits = 0x0600C3BEu;

// --- A game's beginning (the engine's state machine: runtime/psikyosh_game.h) ---
// The word that says what the program is doing: 9 the ship chosen, 1 a stage begun, 10 a stage played
// (found from the new game's code, which writes 5 there, and by watching it from the coin to the first stage)
constexpr uint32_t kState = 0x0600C4D8u;
// State 1's routine, called from the state machine's table
constexpr uint32_t kBeginStage = 0x06097C18u;
// 0 in a real game (the word the state machine tests after it has set a new game up: not 0, the attract show goes on)
constexpr uint32_t kMode = 0x06000020u;
// The stage's number and, after it, the loop's (bytes; found by watching the copy of it that changes as stage 2 begins
// being written: a new game sets both to 0, a stage's end adds one, and the second loop begins at 8)
constexpr uint32_t kStage = 0x0600C674u;
constexpr int kStagesPerLoop = 8;

// --- Player 1's record (found by RAM dumps of ships being lost and bombs used, and what writes the words) ---
constexpr uint32_t kShips = 0x060103C0u;      // the ships left, the one flown with them (a word)
constexpr uint32_t kBombs = 0x060103C2u;      // the bombs left (a word)
constexpr uint32_t kSafeFrames = 0x060103FAu; // the frames the ship is still out of harm for (a word, 0x120 as it comes back)
// Touch movement 1:1 (found 2026-12-21): the ship's place (16.16, across then up: the record's first words, 0x060103A4,
// where its boxes are placed), the word that is 9 while the player steers it (record + 0x3C: 33 as a ship flies in, 5
// at the continue, as Gunbird 2's; by RAM dumps across a game with its ships lost), and its edges, the same for every
// plane (the steering's code: the whole pixels kept within 10 to 213 across, 0x0608CF82 and 0x0608D154, and 24 to 278
// up, 0x0608D166 and 0x0608D176)
constexpr psikyosh::ShipPlaces kShip = {0x060103A4u, 0x060103E0u, 9, 0, 0, {10, 213, 24, 278}};

// The tune the sound driver plays (a byte; found as the byte that is one value through each stage and another through
// its boss, in RAM dumps of the first three stages)
constexpr uint32_t kTune = 0x0600C3C2u;
constexpr int kBossTunes[] = {9, 10, 11}; // (12 is played as one is beaten, 13 at the end)

// --- What hits what (an earlier form of the engine's) ---
// One table of boxes, 28 bytes each: the routine told of a hit (which says whose the box is), its owner, pointers to the
// owner's x (+8) and y (+12), the corner from there (+16, +18), the size (+20, +22) and what it is tested as (+24: 1
// it hits, 2 it is hit, 4 it is touched). The boxes in use are the first kBoxCount of kBoxList.
// Found 2026-12-18 from the word the ship's routine sets as the ship is hit (0x060103FC, at pc 0x06091EB8), then the
// routine that calls it (0x06091560, once a frame) and the table as it is in play.
// The boxes are read as that routine begins: a bullet that hits is out of the table by the frame's end.
constexpr uint32_t kHitTest = 0x06091560u;
constexpr uint32_t kBoxCount = 0x06015D50u; // (a word)
constexpr uint32_t kBoxList = 0x06015D52u;  // (words)
constexpr uint32_t kBoxes = 0x0600C680u;
constexpr uint32_t kOfShip = 0x06091E48u, kOfEnemy = 0x060920C6u, kOfBullet = 0x060928C8u, kOfShot = 0x0609295Cu;

} // namespace spelunk::s1945ii
