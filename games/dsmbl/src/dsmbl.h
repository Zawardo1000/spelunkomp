// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Deathsmiles MegaBlack Label: where things are in the game's memory, with what each was found from. The game is
// Deathsmiles' (games/deathsml/src/deathsml.h says what each is and how it was found); these are its places here,
// found 2026-11-11 by the same means (the countdown after a hit at 0x0C66098A, then the ship handler 0x0C2023B0 and the
// collision routine 0x0C204650 that calls it).
#pragma once

#include <cstdint>

namespace spelunk::dsmbl {

// The credits (a byte; found as the one byte of RAM that counts three coins in: 0, 1, 2, 3)
constexpr uint32_t kCredits = 0x0C1E109Fu;
// The main loop's wait for the next frame (where the CPU is at the end of every frame)
constexpr uint32_t kIdleLoop = 0x0C1D1346u;

// --- A game's beginning ---
// The new-game routine takes the count of stages played in r5 (it allows 0 to 10; it keeps it at the game's record
// 0x0C660A18 + 0x5C), called once from kNewGameCaller as a game begins. Given n, the game skips the map and begins the
// place numbered n: 0 to 6 as Deathsmiles', 7 a canyon of this version's (its tunes 30 and 31), 8 the castle that is
// Deathsmiles' 8th place. 9 begins with broken graphics and is not offered
constexpr uint32_t kNewGame = 0x0C1EFE60u;       // (stages played in r5)
constexpr uint32_t kNewGameCaller = 0x0C2C6C10u;
// The bosses' tunes as Deathsmiles' (listed through each place begun as above; the castles' and the canyon's not known)
constexpr int kBossTunes[] = {12, 13, 17, 14};
constexpr uint32_t kShipState = 0x0C660A98u;     // 1 while the ship is flown, until the boss is beaten
// The ship is not the player's: 1 from its flying off at a stage's end through the results and the map; and 1 from a stage's
// opening until it has flown in (the halves of Deathsmiles' kShipAway, a word each here; found the same way)
constexpr uint32_t kShipAway = 0x0C660A9Cu, kShipComing = 0x0C660AA0u;

// --- Player 1's record ---
constexpr uint32_t kPlayer = 0x0C661458u;
constexpr uint32_t kLife = kPlayer + 6;          // 130 a ship (the same table of damages, 0x0C4737BC)
constexpr int kLifePerShip = 130;
constexpr uint32_t kBombs = 0x0C660B67u;         // (button 3; found by RAM dumps with and without bombs used)
// The safe count: the collision routine leaves the ship alone while it is not 0 (0x0C1F1EC0 reads kPlayer + 0xBC + 28)
constexpr uint32_t kSafeFrames = kPlayer + 0xD8;
// Where the ship is (as Deathsmiles' kShipAt: 16.16, across then up from the bottom, the up 3 more than the ship's
// object's copy; found 2026-12-21 the same way), and the same edges (the ship handler's constants, 0x0C202954)
constexpr uint32_t kShipAt = kPlayer + 0x70, kShipStart = kPlayer + 0x68; // (and where one starts: 0 until the first stage)
constexpr float kShipAcross[2] = {10.0f, 300.0f}, kShipUp[2] = {6.0f, 226.0f};

// --- What hits the ship ---
// The collision kinds as Deathsmiles' (12 bytes each, kind k at kKinds + 12k), except that a group's and a member's
// in-use flags at +8 are 32 bits. The ship is kind 2, the bullets kind 20 (tested as Deathsmiles', 0x0C1E68C0: points
// inside the ship's box). The bodies are tested as Deathsmiles' (read 2026-11-12: the pass 0x0C1E61E4 takes each member
// of the ship's kind and calls 0x0C1E6D00 with the kinds 0, 1 and 21: members whose words at +8 and +12 are not 0 and
// whose byte at +27 has bit 0 set, boxes that hit when they meet the ship's). 0x0C1E7120 and 0x0C1E7390, which round 1
// took for the bodies' test, test the enemies against the player's shots (kinds 4 and up), not the ship
constexpr uint32_t kKinds = 0x0C65E548u;
constexpr int kShipKind = 2, kBulletKind = 20;
constexpr int kBodyKinds[] = {0, 1, 21};
// What the player's shots hit: as Deathsmiles' (the enemies' pass 0x0C1E6340 tests every member of kinds 0, 1 and 21
// against the shots' kinds 4 and 5 by 0x0C1E7120, those needing their long at +12, and 6 to 15 by 0x0C1E7390; found
// 2026-11-12)
constexpr int kShotKindFirst = 4, kShotKindLast = 15;
constexpr int kMainShotKinds[] = {4, 5};
constexpr int kShotsPassKinds[] = {1, 21};
// The ship's box per character (five here) and the ship object's fields that choose it (0x0C203690)
constexpr uint32_t kShipBoxes = 0x0C47C388u;
constexpr uint32_t kCharacter = 0xB4, kTurned = 0x198;
constexpr int kOutOfHarmReach = 24;

// --- What the gadgets read (port/gadgets.h; found 2026-11-28 by dumps of headless play: Deathsmiles' places, deathsml.h,
// at this version's) ---
// The list of places (kGame + 0xD08, 8 bytes a stage: the place, then the level chosen for it: 1, 2, 3, and 4 for
// level 999; the map's four levels chosen for a first stage held 1 to 4 there) and the stages played before this one
// (kGame + 0x5C, the new-game routine's r5)
constexpr uint32_t kGame = 0x0C660A18u;
constexpr uint32_t kStages = kGame + 0xD08, kStagesPlayed = kGame + 0x5C;
constexpr int kStageEntry = 8, kStageCount = 9, kLevelHighest = 3;
constexpr const char *kPlaceNames[] = {"PORT", "GRAVEYARD", "FOREST", "LAKE", "RUINS", "CAVERN", "CASTLE", "CANYON", "CASTLE"};
constexpr const char *kLevelNames[] = {"", "1", "2", "3", "999"};
// How many play (32 bits, kGame + 0x4C: 1 through the map and the stage of games here, 2 in one of two, 0 through the logos,
// the title and the attract show's demonstration, whose ship is flown too. Not seen after a game's end)
constexpr uint32_t kGameOn = kGame + 0x4C;
// Player 1's score (fifteen bytes at kPlayer + 0x38, a digit each, the lowest first: 0, 6, 4, 2, 4 in a dump as the picture
// showed 42,460)
constexpr uint32_t kScore = kPlayer + 0x38;
constexpr bool kScoreDigits = true;

// --- The item counter and Power-up (found 2026-12-17 as Deathsmiles', deathsml.h: the number at the bottom left, 20
// in a --shot picture, at kPlayer + 0x12C; the items' routine 0x0C1F2270 read, and Power-up begun in headless play) ---
// The item counter (32 bits, kPlayer + 0x12C): the items' routine adds 3 (kinds 4, 7, and 10 alone), 5 (5, 8), 9 (6,
// 9) or 6 (kind 10 when 0x0C71FE6C is 2) and caps it at kCounterFull (0x0C1F22BA). Shot left and Shot right held
// together begin Power-up (0x0C203170): with the counter at 1000, Power-up's flag (32 bits, kPlayer + 0x14C) alone is
// set (0x0C203200); from 500 to 999, the flag and kHalfPowerUp (kPlayer + 0x150) both (0x0C1F3460) and the counter is
// cut to 500 (0x0C1F24E0; seen: 700 became 493 thirty frames in). In Power-up the counter is its time left, 1 off about
// every second frame with a shot held (0x0C1F2520: 1000 to 37 in 1,970 frames); at 0 both flags are put back to 0
// (0x0C203460, seen)
constexpr uint32_t kCounter = kPlayer + 0x12C, kPowerUp = kPlayer + 0x14C, kHalfPowerUp = kPlayer + 0x150;
constexpr int kCounterFull = 1000, kPowerUpLeast = 500;
// What fans call the overall counter (32 bits, kPlayer + 0x128, capped at 100,000 by 0x0C1F22AE): in Power-up each
// item adds 1 to 9 by its size (above 299, 499, 699, 999, 2999, 4999, 6999, 9999: 0x0C1F2320); outside Power-up the
// items' routine leaves it alone. Kept when Power-up ends (seen: 69 after a Power-up from 700, still 69 after); what
// it scores was not read here (Deathsmiles' adds it to each item's score)
constexpr uint32_t kOverall = kPlayer + 0x128;
constexpr int kOverallMost = 100000;

// --- Death Mode (found 2026-12-17 as Deathsmiles': RAM dumps of a 6th stage begun after the list's levels were poked
// to 1, 3 and 4, then SPELUNK_WATCH) ---
// The stages chosen on the map at level 3 or 999 (32 bits, kGame + 0x180): 0x0C1EF800 (level 3) and 0x0C1EF900 (level
// 999) add one, and when that makes more than 4 set Death Mode's flag (32 bits, kGame + 0x190; seen set as the 5th was
// chosen, the stage then with the purple bullets). The new game (0x0C1EF05A) alone puts it back to 0. 0x0C1EF900 also
// counts the level-999 stages (kGame + 0x184) and at more than 3 sets kGame + 0x194: what that changes was not read.
// Fans write that a level-999 stage is in Death Mode by itself: not this flag (one level-999 stage leaves it 0); not
// checked further
constexpr uint32_t kLevel3Stages = kGame + 0x180, kDeathMode = kGame + 0x190;
constexpr int kDeathModeAfter = 5;

// Once a frame, the view having moved across, and a ship not steered moved back by its way in the picture, and before the
// ships take their steps (the view's own object, the list of those it moves gone through)
constexpr uint32_t kViewMoved = 0x0C239B04u;

} // namespace spelunk::dsmbl
