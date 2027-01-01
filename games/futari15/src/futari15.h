// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Mushihimesama Futari Ver 1.5: where things are in the game's memory, with what each was found from.
#pragma once

#include <cstdint>

namespace spelunk::futari15 {

// The credits (a byte; found as the one byte of RAM that counts three coins in: 0, 1, 2, 3)
constexpr uint32_t kCredits = 0x0C0601E7u;
// The main loop's wait for the next frame (MAME's driver names it as the game's idle loop)
constexpr uint32_t kIdleLoop = 0x0C05176Au;


// --- A game's beginning: as Mushihimesama's (the first routine found by its code's shape, the second by a looser
// one: its registers differ). A game begun at a later stage shows the stage tally first and starts with 2,500,000
// points: the game's own doing ---
// (a real game calls the first from kNewGameCaller; the attract show's demonstration from elsewhere)
constexpr uint32_t kNewGameCaller = 0x0C100D76u;
constexpr uint32_t kNewGame = 0x0C066900u;    // (stage in r4)
constexpr uint32_t kBeginStage = 0x0C0685C0u; // (stage in r5)

// The sound chip's sequences a boss comes on to (found by listing the sequences started through the first three
// stages; the last bosses' are not checked)
constexpr int kBossTunes[] = {17};

// --- Player 1's record (found by RAM dumps as a ship idles and is lost, and with bombs used) ---
constexpr uint32_t kShips = 0x0C38AABFu;      // the ships left (a byte)
constexpr uint32_t kBombs = 0x0C38AAC2u;      // the bombs left (a byte)
constexpr uint32_t kShipState = 0x0C38AADCu;  // 1 while the ship is flown, 2 as it is lost and comes back
// (not only 1 and 2: read through a game's start and five hits, 2026-12-19, it is 0 while the first ship is out of
// harm, 1 once that is over, and one more at each hit after)
// A hit ship falls off the bottom of the picture on its own while this word is set (0x10000, from the hit until the
// next ship comes in, out of harm: read at five hits, 2026-12-19); the game ends the loss only once it has fallen
constexpr uint32_t kShipFalling = 0x0C38AB3Cu;
// Where the ship is (16.16, across then up from the bottom of the picture stood up; read with the ship moved and lost,
// 2026-12-19): the place its collision member is placed by is copied from it each frame, one less up
constexpr uint32_t kShipAt = 0x0C38AAF4u;
// The frames the ship is still out of harm for (0xFE as it comes back, counted down)
constexpr uint32_t kSafeFrames = 0x0C38AB24u;
// Where the game's steering takes the ship (Touch movement 1:1: the board's pixels, its across the game's up, its
// down the game's across; the middle of the ship's box): measured with the finger followed to each corner, 2026-12-19
constexpr float kShipUp[2] = {27.5f, 281.5f}, kShipAcross[2] = {8.5f, 232.5f};

// --- What hits the ship (found 2026-11-11: the ship's state set to 2 by 0x0C06B5D0, called from the ship's hit
// handler 0x0C079E10, which the collision pass calls; read from that pass, 0x0C064B40 for each player) ---
// The game tests collisions by kinds, as Espgaluda II does: a table of list heads, 12 bytes a kind, the first group at
// +4. A group: the next at +0, tested while its word at +8 is not 0, its first member at +28. A member: the next at +0,
// tested while its word at +8 is not 0, its position the whole parts of 16.16 words at +52 (across) and +56 (up), plus
// the whole parts of those of the block +60 points at (its owner's position, there if not 0), and a box from it reaching
// +32 right, +36 left, +40 up and +44 down (32 bits, both ends in it). Positions count across and up from the bottom of
// the picture stood up (240 x 320).
constexpr uint32_t kKinds = 0x0C38A2C4u;
// (where in a group or member: the word at +8 tested, the position at +52, the box at +32; the first member at +28)
constexpr bool kTestedLong = false;
constexpr bool kAddFixed = false;
// (each group of bullets tested by every member)
constexpr bool kBulletFirstOnly = false;
constexpr uint32_t kPosition = 52, kBox = 32;
// The ship: kind 2 (player 2's 3), its box (2 each way), tested against the bullets and the bodies (0x0C064C36). Kind 16
// (17) is tested as it is but against every body, not only those marked (none seen in play)
constexpr int kShipKind = 2, kShipKindAll = 16;
// The bullets: kind 20, points at their owner's position alone (0x0C065290: in when inside the ship's box)
constexpr int kBulletKind = 20;
// The bodies: kinds 0, 1 and 21, boxes that hit when they meet the ship's (0x0C065620), tested while the member's word
// at +12 is not 0, and against kind 2 only when bit 0 of its byte at +27 is set
constexpr int kBodyKinds[] = {0, 1, 21};

// --- What the player's shots hit (found 2026-11-12: the collision pass's second part, 0x0C064D70, called just after
// the ship's) ---
// The enemies are the bodies' members (kinds 0, 1 and 21), every one of them, whether or not it hits the ship, while
// the enemy member's word at +12 is not 0. Each is tested against the shots: kind 4 (player 2's 5), the main shot and
// laser, by 0x0C065810 (a shot member in use while its word at +8 and its long at +12 are not 0), and kinds 6 to 10
// (player 2's 11 to 15) by 0x0C065AC0 (its word at +8 alone). The shots' members are laid out as the bodies', boxes
// that hit when they meet. A member of kind 1 or 21 with bit 1 of its byte at +27 set is passed over (shots fly through
// it). The enemies whose bodies do not hit the ship (bit 0 of +27 clear) are the ground ones, drawn as such
constexpr int kShotKindFirst = 4, kShotKindLast = 15;
constexpr int kMainShotKinds[] = {4, 5};
constexpr int kShotsPassKinds[] = {1, 21};

// (the ship's box is the same out of harm: nothing put in its place)
constexpr uint32_t kSafeReach = 0, kShipSizes = 0, kShipType = 0, kSizesAt = 0, kSizesMode = 0, kSizesModeAt = 0;

// --- What the gadgets read (port/gadgets.h; found 2026-11-28 by RAM logs and dumps of headless play and the code that
// writes each, SPELUNK_WATCH on the interpreter) ---
// The game's rank (32 bits): made again each frame by 0x0C06C2C0 as the larger of the two players' parts (32 bits each,
// made by 0x0C06C380: 4 x the bombs held plus 2 x the record's byte after them: 12 with three bombs, 8, 4, 0 as they
// were used), plus the
// frames the game has been played over 512 (the 32 bits at kRankFrames, one more each frame), plus the mode's base
// (kRankBase: 12 in Original); in Original 16 more when 0x0C068E70 says so; then cut to the mode's most (208 in
// Original, 232 in Maniac, 248 in Ultra, 255 there from the 4th stage on). Found: it went up one about every 525
// frames in a log of a game, and down 4 as each bomb was used
constexpr uint32_t kRank = 0x0C38A4ACu;
constexpr uint32_t kRankPart1 = 0x0C38B390u, kRankPart2 = 0x0C38B394u, kRankFrames = 0x0C38A59Cu, kRankBase = 0x0C38A5A0u;
// The record the routine reads (0x0C38A570): at +4 how many play, 1 or 2 (from the choosing of the ship to the title
// after its end, its continue offered too; 0 through the attract show and its demonstration: found by RAM logs of
// both), the mode at +16 (0 Original, 1 Maniac, 2 Ultra: the most the rank goes to in each) and the stage played at
// +20 (from 0: the routine that begins a stage, kBeginStage, writes it, 0x0C0686AE; a game begun at stage 3 held 2)
constexpr uint32_t kGameOn = 0x0C38A574u, kMode = 0x0C38A580u, kStage = 0x0C38A584u;
constexpr int kRankMost[] = {208, 232, 248};
constexpr int kUltra = 2, kUltraLateStage = 3, kUltraLateMost = 255;
// Player 1's score (32 bits: 134,037 in a dump and 493,748 in another, as the picture showed them)
constexpr uint32_t kScore = 0x0C38AAD0u;
constexpr bool kScoreDigits = false;

// --- The counters (found 2026-12-17: the numbers drawn under the lives read off pictures of play, 66, 167, 237 and
// 412 in Original, matched to RAM; values put in by --poke and seen drawn; then the code that writes them, SPELUNK_WATCH
// on the interpreter). Player 1's record (0x0C38AABC) holds both from +0x94 ---
// The counter (32 bits): in Original and Ultra the stage counter, the small number under the lives, what each gem scores
// (the gem's handler 0x0C0943E0 adds the gem to it, then adds it to the score, twice for a gem flagged at +28 of the
// handler's block); in Maniac the multiplier drawn as "x N" (1 at least: a ship begins with 1). Gems add 1 to 20 to it
// by their kind, by the mode's routine (0x0C06AFB0 Original, 0x0C06AEC0 Maniac, 0x0C06B0F0 Ultra), which cuts it at
// 9999 (Original, Maniac) or 99999 (Ultra). A ship lost takes it to 2/3 (0x0C069DB6); it is 0 again as a stage begins
// (0x0C069A22: seen at the change from stage 1 to 2); a boss drains it a point a frame (0x0C06A72A, seen). In Maniac
// another gem (0x0C0944F0) scores by its own numbers and takes from it (0x0C06B2C0: seen taking 15 and 30, never
// leaving less than 1)
constexpr uint32_t kCounter = 0x0C38AB50u;
// The total counter (32 bits): the big number under the lives (put in by --poke and seen drawn there), added to with the
// counter but kept through the stages; cut at 99999 (Original), 999999 (Ultra). Taken to 2/3 with the counter as a ship
// is lost (0x0C069DE8), and drained with it by a boss
constexpr uint32_t kTotal = 0x0C38AB54u;
// Maniac's meter (32 bits, 0 to 48: the bar under the multiplier, its length seen to follow values put in by --poke;
// 0x0C06B370 and 0x0C06B480 fill it, cut at 48). 0 all through Original
constexpr uint32_t kMeter = 0x0C38AB60u;
constexpr int kMeterMost = 48;
// The most of each in each mode (Original, Maniac, Ultra: the cuts in the routines above)
constexpr int kCounterMost[] = {9999, 9999, 99999};
constexpr int kTotalMost[] = {99999, 99999, 999999};
// (the modes whose counter is a multiplier, with the meter: Maniac)
constexpr bool kMultiplierMode[] = {false, true, false};

// Once a frame, the view having moved across, and a ship not steered moved back by its way in the picture, and before the
// ships take their steps (the view's own object, the list of those it moves gone through)
constexpr uint32_t kViewMoved = 0x0C09B89Au;

} // namespace spelunk::futari15
