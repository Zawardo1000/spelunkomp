// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Space Bomber: where things are in the game's memory, with what each was found from.
#pragma once

#include <cstdint>

// Found 2026-12-20 by matching Strikers 1945 II's code, whose engine this is, with the routines that use each place here,
// then by watching them in play.

namespace spelunk::sbomber {

// The credits (a byte; also the one byte of RAM that counts three coins in, 0 to 3)
constexpr uint32_t kCredits = 0x0600C7C6u;

// --- A game's beginning (the engine's state machine: runtime/psikyosh_game.h) ---
// The word that says what the program is doing: 10 a stage played
constexpr uint32_t kState = 0x0600C8E0u;
// State 1's routine, from the state machine's table
constexpr uint32_t kBeginStage = 0x06098078u;
// 0 in a real game, 1 or 2 in the attract show
constexpr uint32_t kMode = 0x06000024u;
// The world (a byte, 0 the first) and, after it, the part of it (0 to 3). Which of the game's worlds each is stands in
// the six bytes before them
constexpr uint32_t kWorld = 0x0600E89Eu;
constexpr int kWorlds = 6, kPartsPerWorld = 4;

// --- Player 1's record (0x06014354) ---
constexpr uint32_t kShips = 0x06014380u;      // the ships left, the one flown with them (a word)
constexpr uint32_t kScore1 = 0x06014384u;     // the score (a long, in points; found 2026-12-22 by RAM dumps of a game)
constexpr uint32_t kSafeFrames = 0x060143C4u; // the frames the ship is still out of harm for (a word that counts down to -50)
// Touch movement 1:1 (found 2026-12-21): the ship's place (16.16, across then up: the record's first words, where its
// boxes are placed), the word that is 9 while the player steers it (record + 0x4A), and its edges, the same for every
// ship and as Strikers 1945 II's (the steering's code: the whole pixels kept within 10 to 213 across and 24 to 278 up,
// 0x0608D756)
constexpr psikyosh::ShipPlaces kShip = {0x06014354u, 0x0601439Eu, 9, 0, 0, {10, 213, 24, 278}};
// (the word after it is 0xB in the frame the ship is hit in, 1 else)

// The tune the sound driver plays (a byte)
constexpr uint32_t kTune = 0x0600C7CAu;

// --- What hits what ---
// From the routine that tests it all, once a frame. A box: the routine told of a hit (+0), its owner (+4), pointers to
// the owner's x (+8) and y (+12), the corner from there and the size (words, +16 to +22), the next box (+24). Boxes are
// in groups, and the groups in lists by what they do.
constexpr uint32_t kHitTest = 0x06092F48u;
constexpr uint32_t kAttacks = 0x06019FFCu; // the shots' groups: their boxes at +0, the next group at +8
constexpr uint32_t kBodies = 0x0601A000u;  // what hits a ship: the same
constexpr uint32_t kShipHit = 0x0601A004u; // the ships: their boxes at +12, the next group at +20
constexpr uint32_t kTargets = 0x0601A008u; // what can be shot: the same
constexpr uint32_t kTouched = 0x0601A010u; // what a ship touches, the items and most enemies: at +24, the next group at +32
// The enemies' bullets: how many, which (words), the records, and each type's box (its corner, its size)
constexpr uint32_t kBulletCount = 0x06013930u, kBulletList = 0x060137B0u, kBullets = 0x06010AB0u, kBulletBoxes = 0x0601A014u;
constexpr uint32_t kBulletBytes = 60;
// (the routines told that a ship is hit, and that an item is touched)
constexpr uint32_t kOfShip = 0x060933A4u, kOfItem = 0x0609402Au;

} // namespace spelunk::sbomber
