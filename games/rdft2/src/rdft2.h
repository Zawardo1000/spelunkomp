// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Raiden Fighters 2's places in its program and work RAM, with how each was found.
// (The game is the first one's engine, built again: games/rdft/src/rdft.h says what each thing is and how it was worked out.
// Here each place was found 2026-12-26 on the Germany set by lining the program's routines up with the first game's, whose
// places are known, and reading each routine; what a run also showed is said with it. The regions' sets are the same
// program but for the region's byte.)
#pragma once

#include <cstdint>

namespace spelunk::rdft2 {

// --- The board's settings ---
// The 30 bytes from the DS2404's battery RAM, the signature "eJJ7 " first (0x201E03 checks it; found in RAM and in the
// battery RAM of a run alike). The byte of flags at +0x0C: bit 4 is FREE PLAY (tested with BT at 0x2069AD and elsewhere)
constexpr uint32_t kSettings = 0x0285A4;
constexpr uint32_t kFlags = 0x0285B0;

// --- A game's beginning ---
// The stage's order is picked by the stick as the game is begun (0x204C7C) and its first stage's number written;
// kNewGame is the place just after both
constexpr uint32_t kNewGame = 0x204CF9;
// The stage's place in the order (0 to 6; 0x2054FE adds one, and past 6 puts 0 back and adds one to the loop), the loop
// (the game ends as it passes the setting at 0x285C1), the stage's number, the order chosen and the table of the orders
constexpr uint32_t kStageIndex = 0x0282D5;
constexpr int kStagesPerLoop = 7;
constexpr uint32_t kLoop = 0x0285C8;
constexpr uint32_t kStageId = 0x0282D4;
constexpr uint32_t kChoice = 0x0285B6;
constexpr uint32_t kStageOrder = 0x2044C0;
// The music now playing, and the bosses' (found in runs begun at each of the 7 stages: 0x0D as the boss came at five of them; at
// the third and the sixth 0x0E, with the WARNING sign, and 0x0D for the boss's last part)
constexpr uint32_t kMusic = 0x028285;
constexpr uint8_t kBossMusic1 = 0x0D, kBossMusic2 = 0x0E;

// --- The players' records ---
// +0 what the player does (2 playing), +1 the ships (three at the start, 2, 1 and 0 as they were lost in a run), +2 the bombs
// (0x204A09: 2, or 3 for the ships past the first eight), +3 the ship's kind, +0xC the ship's object, +0x10 the score,
// +0x18 the stick (0x2146CB), +0x50 the frames the stick is left out for (0x214FEE counts it down)
constexpr uint32_t kPlayer1 = 0x0284F8;
constexpr uint32_t kPlayerSize = 0x56;
constexpr uint32_t kStateOffset = 0, kShipsOffset = 1, kBombsOffset = 2, kShipKindOffset = 3, kShipObjectOffset = 0xC,
                   kScoreOffset = 0x10, kStickOffset = 0x18, kStunnedOffset = 0x50;
// The frames the shot has been held (a word, back to 0 as it is let go), and after it how many the ship's secondary weapon takes
// for its special attack: from the table at 0x217068 by the weapon's number (+6, 0 to 0xF none), as it is taken
constexpr uint32_t kChargeOffset = 0x30;
// The attract show's step (0 in a game; 0x2146C2 reads the demonstration's stick while it is not)
constexpr uint32_t kAttractStep = 0x028294;

// --- The objects ---
// As the first game's, in the same groups, with two more: 10, shots that also reach the ships of group 11 (0x210A32), and
// 11, the ship of kind 8 (0x23596E), tested as group 2 is
constexpr uint32_t kCollisions = 0x21092C;
constexpr uint32_t kGroupCounts = 0x028830;
constexpr uint32_t kGroupLists = 0x210874;
// The ship's routine as it flies (0x235996 puts its group back just before), and its control while it is steered
constexpr uint32_t kShipFlying = 0x2359BD;
constexpr uint32_t kShipSteered = 0x214B3C;
// The scroll, across and along
constexpr uint32_t kScroll = 0x028230;
// The camera (the first object): the routine that follows the players across, its edges, and its step about to be kept
constexpr uint32_t kFollowing = 0x212280;
constexpr uint32_t kCameraEdges[2] = {0x02833C, 0x028340};
constexpr uint32_t kCameraWent = 0x2123B4;
} // namespace spelunk::rdft2
