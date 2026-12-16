// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Sorcer Striker (sstriker, Raizing, 1993): what is where in its memory.
#pragma once

#include <cstdint>

namespace spelunk::sstriker {

// The credits, a byte of work RAM (found 2026-12-15: three coins at the attract show, the byte that went 1, 2, 3 and
// back to 2 at a start; 100395 is the copy the screen shows, made from it each frame)
constexpr uint32_t kCredits = 0x100393;

// ---- Hit boxes (runtime/raizing_boxes.h; found 2026-12-16 in the game's tests) ----
// The players' side's list (FDFC empties it, FE10 adds an object's boxes): its entries, and their count less one
constexpr uint32_t kSideBoxes = 0x103066, kSideCount = 0x1034E6;
constexpr uint32_t kPlayer1 = 0x101710, kPlayer2 = 0x1017D0;
// The enemies' and bullets' records of 0x20 bytes (the larger ones before them: 100710, 100790, 101230...)
constexpr uint32_t kObjects = 0x101310, kObjectsEnd = 0x101710;
constexpr uint32_t kBoxTables = 0x033848;
// The shot test of an enemy (FF2C: its boxes against the shots'), and the word naming the boxes it tests (set by the
// enemy before the call: 0014(A6), its picture's, or a large enemy's own, 00C3 and the like)
constexpr uint32_t kShotTest = 0x00FF2C, kShotTestBoxes = 0x10305E;
// Its other tests: an enemy's boxes against a ship (010000), a bullet's point against a ship (010110)

} // namespace spelunk::sstriker
