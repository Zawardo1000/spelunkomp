// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Mushihimesama: where things are in the game's memory, with what each was found from.
#pragma once

#include <cstdint>

namespace spelunk::mushisam {

// The credits (a byte; found as the one byte of RAM that counts three coins in: 0, 1, 2, 3)
constexpr uint32_t kCredits = 0x0C056BE7u;
// The main loop's wait for the next frame (MAME's driver names it as the game's idle loop)
constexpr uint32_t kIdleLoop = 0x0C04A2AAu;


// --- A game's beginning ---
// The routine that sets a new game up takes the stage in r4 (0-4: it picks the stage's graphics by it), and the one
// that begins a stage's play takes it in r5 (its map and enemies). Both are called once with 0 as a game begins
// (found by watching the stage number at 0x0C1ECF9C being written, then trying the arguments). A game begun at a
// later stage starts with 100,000 points: the game's own doing.
// (a real game calls the first from kNewGameCaller; the attract show's demonstration from elsewhere)
constexpr uint32_t kNewGameCaller = 0x0C0D8436u;
constexpr uint32_t kNewGame = 0x0C05BCB0u;    // (stage in r4)
constexpr uint32_t kBeginStage = 0x0C05D4E0u; // (stage in r5)
constexpr uint32_t kStage = 0x0C1ECF9Cu;      // the stage being played, from 0 (32 bits)
// The sound chip's sequences a boss comes on to: 4 as it arrives, 5 its theme (found by listing the sequences
// started through the first three stages; the memory word first tried for this, 0x0C2088C4, is not at the same
// place in every game played). The last boss's are not checked
constexpr int kBossTunes[] = {4, 5, 16, 17}; // (16 and 17: the last stage's)

// --- Player 1's record (found by RAM dumps of the same moment with and without a bomb used) ---
constexpr uint32_t kShips = 0x0C1ED35Bu;      // the ships left (a byte)
constexpr uint32_t kBombs = 0x0C1ED35Fu;      // the bombs left (a byte)
constexpr uint32_t kScore = 0x0C1ED374u;      // the score; the words from here on are 32 bits. (The word before it is
                                              // not its upper half: the game sets it to 1 part of the way through a
                                              // stage, 0C05F034, and to 0 again, 0C05E53C, the score going on as it was)
constexpr uint32_t kShipState = 0x0C1ED380u;  // 1 while the ship is flown, 2 as it is lost and comes back
constexpr uint32_t kShipX = 0x0C1ED388u;      // where the ship is (16.16; the screen's own axes, sideways as the board has it)
constexpr uint32_t kShipY = 0x0C1ED38Cu;
// The frames the ship is still out of harm for (0x97 as it appears, counted down): held up, nothing hits it
constexpr uint32_t kSafeFrames = 0x0C1ED3E8u;
// (kShipState is not only 1 and 2: read through a game's start and two hits, 2026-12-19, it is 0 from the game's
// start, 1 once its first frames out of harm are over, and one more at each hit: 2 at the first, 3 at the second)
// A hit ship falls off the bottom of the picture on its own while this word is set (0x10000, from the hit until the
// next ship comes in, out of harm: read at both hits, 2026-12-19); the game ends the loss only once it has fallen
constexpr uint32_t kShipFalling = 0x0C1ED40Cu; // (the ship record + 0xBC)
// Where the game's steering takes the ship (kShipAt's across and up, in pixels: the stick held against each edge,
// 2026-12-19, 8 to 232 across, 51.6 to 280 up); the 1:1 movement keeps within it
constexpr float kShipAcross[2] = {8.0f, 232.0f}, kShipUp[2] = {51.6f, 280.0f};

// --- What hits the ship (the game's hit test at kHitTest, called each frame with the ship's record in r4) ---
// Found 2026-11-11: the ship's state (+0x30) set to 2 as it is hit, by 0x0C05F290 called from the test.
// Positions are 16.16 in the picture as it stands up, 240 across and 320 tall, counted up from the bottom.
constexpr uint32_t kHitTest = 0x0C05B110u;
constexpr uint32_t kShipRecord = 0x0C1ED350u; // (kShipState and the rest are in it)
constexpr uint32_t kShipAt = 0x0C1ED390u;     // where the ship is now (16.16, across then up; kShipX/Y is where a ship starts)
// The ship's box: a pointer at +0xB0 (0x0C05EEA0) to a box the game makes each frame while the ship can be hit (0
// while it is out of harm). A box: the position at +12 (across) and +16 (up), and how far it reaches right (+20), left
// (+24), up (+28) and down (+32), all 16.16; the ship's reaches 2.625 each way
constexpr uint32_t kShipBox = 0x0C1ED400u;
// The bullets, each a point that hits when it is inside the ship's box (the test's first part): a pointer at kBullets
// to a block where the list is at +0x62000 (32 bytes an entry, the bullet's record at +16, its position at +12, +16)
// and the count at +0x72000 (0x0C08D410)
constexpr uint32_t kBullets = 0x0C1CA084u;
constexpr uint32_t kBulletList = 0x62000u, kBulletCount = 0x72000u;
// The enemies' bodies, boxes that hit when they meet the ship's (the test's second and third parts): lists of lists,
// a header of 32 bytes each (the count at +0, the first box's record at +16; records 80 bytes apart, tested while the
// word at +4 is not 0, the box from +12 as the ship's), so many headers as the count says
constexpr uint32_t kBodyHeaders[2] = {0x0C26C030u, 0x0C23FC10u};
constexpr uint32_t kBodyHeaderCounts[2] = {0x0C2681A0u, 0x0C2BD7A8u};

// --- What the shots hit (found 2026-11-12: the collision pass at 0x0C05A9C0, which calls kHitTest first, then tests
// each of the bodies' lists against the shots, the lasers and the bombs, and clears the counts at its end) ---
// An enemy's box is tested against the shots while the word at +0 is set (1 in the first of kBodyHeaders, any in the
// second), whether or not it hits the ship (+4): those with +0 set and +4 clear are the ground ones (tanks, turrets)
constexpr uint32_t kHurtByShotsFirst = 1u; // (+0 must be this in the first list)
// The shots: headers as the bodies' (count, then the first record at +16; records 80 bytes apart, a shot while its
// word at +0 is set, its box from +12)
constexpr uint32_t kShotHeaders = 0x0C2681B0u, kShotHeaderCount = 0x0C26FEB0u;
// The lasers, the same: each tested against every enemy (from 0x0C09D690); the bombs' list (0x0C246D20) is not drawn
constexpr uint32_t kLaserHeaders = 0x0C2D32A0u, kLaserHeaderCount = 0x0C2D3290u;

// --- What the gadgets show (found 2026-11-27 by RAM dumps of real play, SPELUNK_WATCH on the writes, and the code that
// writes each; player 1's record is at kShipRecord and the words below are all 32 bits) ---
// The mode played: 0 Original, 1 Maniac (2 is taken to be Ultra: the code tests for 0, 1 and 2; Ultra was not played).
// Found by diffing a dump of each mode's play; it is set as play begins, so 0 before a mode is chosen
constexpr uint32_t kMode = 0x0C1ED040u;
// Who is in the game (bit 0 player 1, bit 1 player 2): from Start through the continue offer, 0 through the attract show, whose
// demonstrations fly a ship and score too. Found 2026-12-30 by RAM dumps of the demonstrations, before and after a game, of
// games of one and of two and of a continue. (Not 0x0C058C7C, 1 through the demonstrations: it says that the music fades out,
// as it does for a second or more before a boss and at a stage's end, the player flying as ever)
constexpr uint32_t kPlayersIn = 0x0C1ED0E0u;
// The counter Maniac and Ultra show under the ships as "+N" (the number was read off the picture at three moments
// and the word matched each: +30, +18, +6). It is set to a hit's value when that is higher (the write at 0x0C05EB80)
// and, once the timer below has run out, counts down in steps that grow with it: 2 up to 199, 8 up to 499, 24 up to
// 999, 48 up to 4999, 96 up to 9999 (the table at 0x0C05E732; found reading the code at 0x0C05E5E6). 0 all through
// Original, which has none. Its top is not known (the steps go on to 49999)
constexpr uint32_t kCounter = 0x0C1ED3B4u;
// A countdown beside it (written every frame by 0x0C05E5F6 and reloaded by the loop at 0x0C05E6D0): probably the
// frames the counter holds before it falls. Not checked against the counter, so the gadgets do not use it
constexpr uint32_t kCounterHold = 0x0C1ED3B8u;
// The score items taken, a count for each kind (0x0C05F110 adds one as the ship takes an item; its kind is the
// item's +48). Kind 0 matched the 100-point items (35 counted, 36 times the game gave 100 points in the same run),
// kind 2 the 200-point ones (6 and 7) and kind 3 the 500-point ones (3 and 3); kind 1 (0x0C1ED3A4) was never taken. The counts
// went back to 0 once between two looks after a ship was lost (the game sets the record up again), so they are
// since the last time the game did that
constexpr uint32_t kItemsKind0 = 0x0C1ED3A0u, kItemsKind2 = 0x0C1ED3A8u, kItemsKind3 = 0x0C1ED3ACu;
// The extra ship (found by diffing dumps taken before and after the score went past the first threshold, and the
// code at 0x0C05E5C0-0x0C05E726 that tests it). A record at kExtend (the ship record + 0x7C): +8, +12 and +16 are
// the scores to take a ship at, in order, 0xFFFFFFFF ending the list; +20 is how many are taken (it went 0 to 1 as
// the score was held just past the first); +24 is 0 for a list and 1 for "every so many points": then +8 is the next
// score and +12 is added to it each time. The record is set from a table by the board's extend setting (the tables
// are at 0x0C1C6E78 Original, 0x0C1C6EC8 Maniac, 0x0C1C6F18 Ultra, 16 bytes a setting; the default setting is 2.5
// million and 5 million in Original, 10 million and 25 million in Maniac and Ultra)
constexpr uint32_t kExtend = 0x0C1ED3CCu;
constexpr uint32_t kExtendList = 0x0C1ED3D4u, kExtendTaken = 0x0C1ED3E0u, kExtendEvery = 0x0C1ED3E4u;

// --- The rank (found 2026-12-17: a dump of the same moment with and without a bomb used differed in a word that fell
// by 4, 0x0C1EDA20; SPELUNK_WATCH on it led to the code that makes it and the one that reads it) ---
// The game's rank (32 bits): made again each frame by 0x0C05F890 (called with the game record 0x0C1ECFD0; it does
// nothing while the word at 0x0C26FF30 is set) as the larger of the two players' parts, plus the frames counted at
// kRankFrames over 512, plus the stage's base (kRankBase); then cut to the mode's most: 208 in Original, 232 in Maniac,
// 248 in Ultra, 255 there from the 4th stage on (the stage word 0x0C1ED044 over 2). Checked: it was base + part + time
// at each of four dumps (37, 33, 34, 38), and with the base poked to 250 and the mode and stage poked it came to 208,
// 232, 248 and 255. With the base poked to 207 the enemies fired about twice the bullets of the same 500 frames at 24
// (237 bullet-frames against 114, the bullet count read every 10 frames)
constexpr uint32_t kRank = 0x0C26FF28u;
// The players' parts (32 bits each, made each frame by 0x0C05F9E0 from the player's record, kShipRecord for player 1):
// 4 x the bombs (+12) + 3 x the word at +16 + 2 x the word at +20 + 3 x the word at +24. Those three are written by the
// item code (0x0C0996D6-0x0C099762): +20 is a count to 7 raised by one an item (copied from the word at +44 of the ship's object), +16 one to 4 and
// +24 another, all three left unnamed (what each item is was not checked). 12 as a game begins (three bombs); it fell
// 12 to 8 as a bomb was used; 0x0C05ED20 puts the bombs back to 3 and +16 and +24 to 0 (seen once, in a run where
// ships were lost)
constexpr uint32_t kRankPart1 = 0x0C1EDA20u, kRankPart2 = 0x0C1EDA24u;
// The frames played (32 bits, one more each frame by the rank's routine; 0 as a game begins, 0x0C05CA2C) and the base
// (set as a stage begins by 0x0C05F950 from a table at 0x0C1C6F68, 16 bytes for each stage and mode, the first word
// read: Original 24, 44, 64, 53, 48 by stage; Maniac 128, 136, 144, 240, 240; Ultra 208, 224, 240, 255, 255). Only the
// default Difficulty (2) was played: whether the board's Difficulty changes any of it was not checked
constexpr uint32_t kRankFrames = 0x0C1ED054u, kRankBase = 0x0C1ED058u;
// The stage's results are on (the high half: 1 from kStage moving on until they are over): the items are paid then, so
// what the score gains is still the stage's before. Found by dumps of the results against play
constexpr uint32_t kResults = 0x0C1ED064u;
constexpr uint32_t kRankStage = 0x0C1ED044u; // (the stage the routine tests, from 0: a copy of kBeginStage's argument)
constexpr int kRankMost[] = {208, 232, 248};
constexpr int kUltra = 2, kUltraLateStage = 3, kUltraLateMost = 255;

// Once a frame, the view having moved across, and a ship not steered moved back by its way in the picture, and before the
// ships take their steps (the view's own object, the list of those it moves gone through)
constexpr uint32_t kViewMoved = 0x0C0A90F8u;

} // namespace spelunk::mushisam
