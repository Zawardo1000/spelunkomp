// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Kingdom Grandprix (kingdmgp, Raizing / Eighting, 1994): what is where in its memory.
#pragma once

#include <cstdint>

namespace spelunk::kingdmgp {

// The credits, a byte of work RAM (found 2026-12-16: three coins at the title, the byte that went 1, 2, 3; 10041F is
// the copy the screen shows, made from it each frame)
constexpr uint32_t kCredits = 0x10041D;

// ---- Hit boxes (runtime/raizing_boxes.h; found 2026-12-16 in the game's tests) ----
// The players' side's lists, two, this frame's and the last frame's, swapped at each frame's start (0135CC): where this
// frame's is (a long), and its count less one (0AE5A adds an object's boxes)
constexpr uint32_t kSideList = 0x1036E2, kSideCount = 0x103F62;
constexpr uint32_t kPlayer1 = 0x1012AA, kPlayer2 = 0x1013AA;
// The enemies' and bullets' records of 0x20 bytes (the larger ones before them: 1006AA, 10070A...)
constexpr uint32_t kObjects = 0x100D0A, kObjectsEnd = 0x1012AA;
constexpr uint32_t kBoxTables = 0x05397A;
// The shot test of an enemy (0136D0: its boxes against the shots'), and the word naming the boxes it tests (set by the
// enemy before the call)
constexpr uint32_t kShotTest = 0x0136D0, kShotTestBoxes = 0x1036E0;
// Its other tests: an enemy's boxes against a ship (0137A4), a bullet's point against a ship or a shot (01395A)

} // namespace spelunk::kingdmgp
