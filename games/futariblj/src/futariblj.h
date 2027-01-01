// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Mushihimesama Futari Black Label (the 2007/12/11 program): where things are in the game's memory, with what each was found from.
#pragma once

#include <cstdint>

namespace spelunk::futariblj {

// The credits (a byte; found as the one byte of RAM that counts three coins in: 0, 1, 2, 3)
constexpr uint32_t kCredits = 0x0C0601E7u;
// The main loop's wait for the next frame (where the CPU is at the end of every frame)
constexpr uint32_t kIdleLoop = 0x0C05176Au;


// --- As the 2009 Another Ver (games/futaribl/src/futaribl.h), which differs only in its program: found 2026-11-23 by
// that program's routines' instruction bytes (each the same here; the new-game call's caller moved), and its places in
// RAM through the literal pools of the same code (the player's record and the collision kinds 0x430 and 0x428 lower;
// the credits where they were) ---
constexpr uint32_t kNewGameCaller = 0x0C10223Eu;
constexpr uint32_t kNewGame = 0x0C066DE0u;    // (stage in r4)
constexpr uint32_t kBeginStage = 0x0C068B20u; // (stage in r5)
constexpr int kBossTunes[] = {17};
constexpr uint32_t kShips = 0x0C383A1Fu;      // the ships left (a byte)
constexpr uint32_t kBombs = 0x0C383A22u;      // the bombs left (a byte)
constexpr uint32_t kShipState = 0x0C383A50u;  // 1 while the ship is flown
// (not only 1: read through a game's start and six hits, 2026-12-19, it is 0 while the first ship is out of harm, 1
// once that is over, and one more at each hit after)
constexpr uint32_t kSafeFrames = 0x0C383A98u;
// A hit ship falls off the bottom of the picture on its own while this word is set (0x10000, from the hit until the
// next ship comes in, out of harm: read at six hits, 2026-12-19); the game ends the loss only once it has fallen
constexpr uint32_t kShipFalling = 0x0C383AB0u;
// Where the ship is (16.16, across then up from the bottom of the picture stood up; read with the ship moved and lost,
// 2026-12-19): the place its collision member is placed by is copied from it each frame, one less up
constexpr uint32_t kShipAt = 0x0C383A68u;
// Where the game's steering takes the ship (Touch movement 1:1: the board's pixels, its across the game's up, its
// down the game's across; the middle of the ship's box): measured with the finger followed to each corner, 2026-12-19
constexpr float kShipUp[2] = {27.5f, 281.5f}, kShipAcross[2] = {8.5f, 232.5f};
// What hits the ship: the collision kinds of games/futari15/src/futari15.h, the table here (found by the shape of the
// pass that tests the ship, 0x0C064CA0; the kinds and their members' layout as Futari 1.5's)
constexpr uint32_t kKinds = 0x0C383120u;
constexpr bool kTestedLong = false;
constexpr bool kAddFixed = false;
// (each group of bullets tested by every member)
constexpr bool kBulletFirstOnly = false;
constexpr uint32_t kPosition = 52, kBox = 32;
constexpr int kShipKind = 2, kShipKindAll = 16, kBulletKind = 20;
constexpr int kBodyKinds[] = {0, 1, 21};
// What the player's shots hit: as Futari 1.5's, kinds 4 to 15 tested against every member of the bodies' kinds (4 and 5
// also needing their long at +12), kinds 1 and 21 passed over with bit 1 of +27 set (found 2026-11-12 by the same
// pass's shape here, 0x0C064ED0)
constexpr int kShotKindFirst = 4, kShotKindLast = 15;
constexpr int kMainShotKinds[] = {4, 5};
constexpr int kShotsPassKinds[] = {1, 21};

// (the ship's box is the same out of harm: nothing put in its place)
constexpr uint32_t kSafeReach = 0, kShipSizes = 0, kShipType = 0, kSizesAt = 0, kSizesMode = 0, kSizesModeAt = 0;

// --- What the board's code unlocks (found 2026-11-25 by entering it after a coin, 1P holding B, 2P: B, B, down, down,
// C, up, A, C, left, A, right, B, and comparing RAM with a run without) ---
// Spiritual Larsa after God mode's Dragon Emperion even with a ship lost: a byte, 1 once the code is in (beside the
// word the code's presses are counted in, 12 when whole: the same record as Ver 1.0's Ultra code, whose byte alone
// unlocks Ultra). What it does was not played to: God mode's last boss
constexpr uint32_t kLarsaUnlocked = 0x0C7042B3u;

// --- What the gadgets read (port/gadgets.h; found 2026-11-28 by dumps of headless play and the game's code) ---
// The game's rank (32 bits): made again each frame by 0x0C06CAB0 as the larger of the two players' parts (32 bits
// each, made by 0x0C06CB50: 4 x the bombs held plus 2 x the record's byte after them), plus the frames played over
// 512 (kRankFrames, one more each frame), plus the mode's base (kRankBase), then cut to the mode's most
// (255 in Original, 232 in Maniac, 248 in God, 255 there from the 4th stage on: Black Label Another Ver's
// code, futaribl.h). Found: Ver 1.5's routine (futari15.h) at this place, the same code as Black Label Another Ver's
constexpr uint32_t kRank = 0x0C38330Cu;
constexpr uint32_t kRankPart1 = 0x0C38444Cu, kRankPart2 = 0x0C384450u, kRankFrames = 0x0C383404u, kRankBase = 0x0C383408u;
// The record the routine reads (0x0C3833D8): at +4 how many play, 1 or 2 (0 in the attract show's demonstration: a
// dump of it held 0), the mode at +16 (0 Original, 1 Maniac, 2 the third) and the stage played at +20 (from 0: a game
// begun at stage 3 held 2)
constexpr uint32_t kGameOn = 0x0C3833DCu, kMode = 0x0C3833E8u, kStage = 0x0C3833ECu;
constexpr int kRankMost[] = {255, 232, 248};
constexpr int kUltra = 2, kUltraLateStage = 3, kUltraLateMost = 255;
// Player 1's score (ten bytes, a digit each, the lowest first, as Black Label Another Ver's; read against the picture at
// one frame)
constexpr uint32_t kScore = 0x0C383A3Cu;
constexpr bool kScoreDigits = true;

// --- The counters (found 2026-12-17: the numbers drawn under the lives read off a picture of Original's play, 288 and
// 288, matched to RAM; values put in by --poke and seen drawn, in Maniac; the routines found by their code's
// shape: Black Label's, at the same places). Player 1's record (0x0C383A1C) holds both from
// +0xA8 ---
// The counter (32 bits): in Original the stage counter, the small number under the lives (what each gem scores); in
// Maniac and God the multiplier drawn as "x N" (1 as a game begins: seen in Maniac). Gems add to it by the mode's routine
// (picked by the gem's handler at 0x0C095062 by the mode: 0x0C06B540 Original, 0x0C06B3A0 Maniac, 0x0C06B730 God), which
// cuts it at 9999 (Original, Maniac) or 30000 (God). What a lost ship, a stage's start and a boss do to it here was not
// looked at
constexpr uint32_t kCounter = 0x0C383AC4u;
// The total counter (32 bits): the big number under the lives (put in by --poke and seen drawn there), added to with the
// counter; cut at 999999 (Original), 99999 (Maniac, God)
constexpr uint32_t kTotal = 0x0C383AC8u;
// The meter of Maniac and God (32 bits, 0 to 48: the bar under the multiplier, seen drawn from a value put in by
// --poke; 0x0C06BA10 and 0x0C06BB40 fill it, cut at 48)
constexpr uint32_t kMeter = 0x0C383AD4u;
constexpr int kMeterMost = 48;
// The most of each in each mode (Original, Maniac, God: the cuts in the routines above)
constexpr int kCounterMost[] = {9999, 9999, 30000};
constexpr int kTotalMost[] = {999999, 99999, 99999};
// (the modes whose counter is a multiplier, with the meter: Maniac and God)
constexpr bool kMultiplierMode[] = {false, true, true};

// Once a frame, the view having moved across, and a ship not steered moved back by its way in the picture, and before the
// ships take their steps (the view's own object, the list of those it moves gone through)
constexpr uint32_t kViewMoved = 0x0C09C98Au;

} // namespace spelunk::futariblj
