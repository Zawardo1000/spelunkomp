// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Nostradamus's places in its program and work RAM (machine/linda.h). The program keeps A6 at 100000 and finds its
// variables from it: $4F(A6) in its code is 10004F here.
#pragma once

#include <cstdint>

namespace spelunk::nost {

// The credits (a byte, two decimal digits; the second slot's are the next byte), taken at Start at 006F56 and 063050
constexpr uint32_t kCredits = 0x10000E;
// What the program is doing (a word, an index into 0021C4: 5 a game), and flags of it (a byte: the attract show's
// demonstration is bit 7, the continue's countdown bit 4, a game ending bit 3, one finished bit 2)
constexpr uint32_t kDoing = 0x100038, kFlags = 0x100002;
constexpr int kDoingGame = 5, kDemo = 0x80;
// Who is in the game (a byte, a bit each)
constexpr uint32_t kPlayersIn = 0x100003;
// The stage (a byte, 0 the first: 009E18 adds one as the next begins), how far the ground has gone by in it (a word), and
// the stage's boss beaten, the ships flying on to the next (a byte: 00A1D8 puts 0 back)
constexpr uint32_t kStage = 0x10004F, kGone = 0x10007E, kStageWon = 0x1001D4;

// A new game's beginning (0021C4's sixth), before anything of the stage is set up; and the stage set up, about to be shown
constexpr uint32_t kNewGame = 0x006C46, kStageBegun = 0x006CE2;

// Objects: 0x180 records of 0x40 bytes, each run by the routine it holds (+4, a long). Flags (+0: bit 7 there, 5 the
// second player's, 1 out of harm), hit (+1), its place up the picture and across the stage (+8, +C, longs, 256ths of a
// pixel) and half its box's size (+18, +19, bytes)
constexpr uint32_t kObjects = 0x104000, kObjectSize = 0x40;
// The two ships' (0x80 apart): flown while they are run by this routine; blinking (+22, a word) and the frames left of it
// (+2C, a byte), which end with the ship in harm's way (0087B0)
constexpr uint32_t kShip1 = 0x104000, kShip2 = 0x104080, kFlown = 0x008792;
// The view's place in the stage (longs, 256ths of a pixel), and where the game keeps a ship in it (0088B4)
constexpr uint32_t kViewUp = 0x100050, kViewAcross = 0x100054;
constexpr int kUpEdges[2] = {0x1000, 0x12000}, kAcrossEdges[2] = {0xC00, 0xD400};
// The hit tests an object makes with itself as A5: with the ships (0065F2; it hurts them), and with their shots (006530).
// Flags of an object's: it never tests the ships (bit 2: on the ground); a bullet's (bit 3), and the bullets' routines,
// some of which have it not
constexpr uint32_t kTestShips = 0x0065F2, kTestShots = 0x006530;
constexpr int kGround = 0x04, kBullet = 0x08;
constexpr uint32_t kBulletCode = 0x025896, kBulletCodeEnd = 0x027000;
// The players' shots: 30 records each, there (bit 7) and not spent (+1)
constexpr uint32_t kShots[2] = {0x104300, 0x104A80}, kShotCount = 30;
// The tune (a word: the sound driver's number), and the bosses'
constexpr uint32_t kTune = 0x100192;
constexpr int kBossTunes[] = {0x19, 0x1C, 0x20};
// The ships left besides the one flown (a byte each, decimal), and the scores (a long each, decimal, in hundreds)
constexpr uint32_t kShips = 0x1000FC, kScore = 0x100010;

// A new ship comes in (0085C2): its place across the stage is set, 0040 for player 1 and 00A0 for player 2, and the view's
// added, in three places; and past each
constexpr uint32_t kPlaced1 = 0x00863E, kPlaced1End = 0x008646, kPlaced2 = 0x008654, kPlaced2End = 0x00865C;
constexpr uint32_t kViewAdded = 0x008676, kViewAddedEnd = 0x00867A;
// The continue's countdown, in the game's own loop: on to the frame's end, past the stage's own step and every object's;
// and that step
constexpr uint32_t kStageHeld = 0x006E54, kStageRuns = 0x006E76;

} // namespace spelunk::nost
