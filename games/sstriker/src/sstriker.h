// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Sorcer Striker (sstriker, Raizing, 1993): what is where in its memory.
#pragma once

#include <cstdint>

namespace spelunk::sstriker {

// The credits, a byte of work RAM (found 2026-12-15: three coins at the attract show, the byte that went 1, 2, 3 and
// back to 2 at a start; 100395 is the copy the screen shows, made from it each frame)
constexpr uint32_t kCredits = 0x100393;

// ---- The score by stage (found 2026-12-22 by RAM dumps of the attract show and of a long game continued) ----
// Player 1's score (a BCD long), player 1's state (a byte: 4 in the game, its continue offer too; 0 choosing the ship,
// 0x80 and up through the attract show and at the title) and the stages played (a byte: 0 the first, 1 from the second;
// 0 all through the attract show)
constexpr uint32_t kScore1 = 0x100496, kPlayer1State = 0x10049F, kStagesPlayed = 0x100247;
constexpr int kStages = 12; // (six stages, and the second loop's)

// ---- Hit boxes (runtime/raizing_boxes.h; found 2026-12-16 in the game's tests) ----
// The players' side's list (FDFC empties it, FE10 adds an object's boxes): its entries, and their count less one
constexpr uint32_t kSideBoxes = 0x103066, kSideCount = 0x1034E6;
// Touch movement 1:1 (runtime/toaplan_touch.h): the ship's place is the words at +8 (along) and +0xA (across) of
// player 1's record, its velocity added each frame and kept within 0x3800 to 0xC800 along and 0x4800 to 0xB800 across
// (the picture's first pixel at 0x3000 and 0x4400: runtime/raizing_boxes.h). It is steered while it is in play and not
// hit (bit 7 of its first and second bytes), and the player has it: the word at +0x16 is 2 then, 0 as a ship comes
// back and flies in by itself. Not in the attract show's demonstration: the byte at 100028 has bit 7 set through it
// (found comparing the RAM of the demonstration and of a game)
constexpr uint32_t kDemonstration = 0x100028;
constexpr int kShipAlong = 0x08, kShipAcross = 0x0A, kShipControl = 0x16, kShipPlayers = 2;
constexpr int kShipAlongEdges[2] = {0x3800, 0xC800}, kShipAcrossEdges[2] = {0x4800, 0xB800};
constexpr int kPictureAlong = 0x3000, kPictureAcross = 0x4400;
constexpr uint32_t kPlayer1 = 0x101710, kPlayer2 = 0x1017D0;
// The enemies' and bullets' records of 0x20 bytes (the larger ones before them: 100710, 100790, 101230...)
constexpr uint32_t kObjects = 0x101310, kObjectsEnd = 0x101710;
constexpr uint32_t kBoxTables = 0x033848;
// The shot test of an enemy (FF2C: its boxes against the shots'), and the word naming the boxes it tests (set by the
// enemy before the call: 0014(A6), its picture's, or a large enemy's own, 00C3 and the like)
constexpr uint32_t kShotTest = 0x00FF2C, kShotTestBoxes = 0x10305E;
// Its other tests: an enemy's boxes against a ship (010000), a bullet's point against a ship (010110)

} // namespace spelunk::sstriker
