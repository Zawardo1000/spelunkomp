// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Raiden Fighters Jet's places in its program and work RAM, with how each was found.
// (The game is the first one's engine, built again: games/rdft/src/rdft.h says what each thing is and how it was worked out.
// Here each place was found 2026-12-26 on the Germany set by lining the program's routines up with the first game's, whose
// places are known, and reading each routine; what a run also showed is said with it. The regions' sets are the same
// program but for the region's byte.)
#pragma once

#include <cstdint>

namespace spelunk::rfjet {

// --- The board's settings ---
// The 30 bytes from the DS2404's battery RAM, the signature "kJJ8 " first (0x20387F checks it; found in RAM and in the
// battery RAM of a run alike). The byte of flags at +0x0C: bit 4 is FREE PLAY (tested with BT at 0x208E3C and elsewhere)
constexpr uint32_t kSettings = 0x028C74;
constexpr uint32_t kFlags = 0x028C80;

// --- A game's beginning ---
// The first level's number is written at 0x206D7F; kNewGame is the place just after it
constexpr uint32_t kNewGame = 0x206D84;
// The game is levels on courses: a table of the levels' numbers, 8 to a course, 0xFF past a course's last (0x2061D0).
// All three begin at 1 and 2; after each level 0x200770 picks the course by how it was played (the medals, the ships
// lost, continues) and goes to the level at the next place on it. 1 to 10 are the Simulation levels 01 to 50, 11 and
// 12 the Real Battle's two phases (the program's names for them, in order, at 0x2C594D). A fourth course is the twelve in
// a row, numbered from 0x11, which the game keeps for its hidden choice (0x207ADB)
constexpr uint32_t kCourseLevels = 0x2061D0;
constexpr uint32_t kCourses = 3;
constexpr int kLevels = 12;
inline constexpr const char *kLevelNames[kLevels] = {"Level 01", "Level 05", "Level 10", "Level 15", "Level 20", "Level 30",
                                                     "Level 35", "Level 40", "Level 45", "Level 50", "Real Battle 1",
                                                     "Real Battle 2"};
// The level's number, its place on the course, the course and the loop (0x207624 adds one after a course's last level; the
// game ends as it passes the setting at 0x28C8C)
constexpr uint32_t kLevel = 0x028970;
constexpr uint32_t kLevelIndex = 0x028971;
constexpr uint32_t kCourse = 0x028CA8;
constexpr uint32_t kLoop = 0x028C98;
// The music now playing, and the bosses' (found: 8 as the boss came at each of the 12 levels in runs begun at each, and at no
// other time in them)
constexpr uint32_t kMusic = 0x028925;
constexpr uint8_t kBossMusic = 0x08;

// --- The players' records ---
// +0 the ship's object, +4 what the player does (2 playing), +5 the ships (0x2077D4 takes one), +6 the bombs (0x206949),
// +7 the ship's kind, +0x18 the stick (0x21A3AF), +0x1C the score (0x206980 clears it), +0x4E the frames the stick is
// left out for (0x21AD3E counts it down)
constexpr uint32_t kPlayer1 = 0x028B84;
constexpr uint32_t kPlayerSize = 0x78;
constexpr uint32_t kStateOffset = 4, kShipsOffset = 5, kBombsOffset = 6, kShipKindOffset = 7, kShipObjectOffset = 0,
                   kScoreOffset = 0x1C, kStickOffset = 0x18, kStunnedOffset = 0x4E;
// The frames the shot has been held (a word, back to 0 as it is let go), and after it how many the ship's secondary weapon takes
// for its special attack: from the table at 0x21CE84 by the weapon's number (+0xB, 0 to 0xF none), as it is taken; 15 fewer unless
// the byte at 0x28927 is 1
constexpr uint32_t kChargeOffset = 0x34;
// The attract show's step (0 in a game; 0x21A3A6 reads the demonstration's stick while it is not)
constexpr uint32_t kAttractStep = 0x028934;

// --- The objects ---
// As the first game's, in the same groups, with two more: 10, shots that also reach the ships of group 11 (0x216286), and
// 11, the ships of kinds 8 and 10 (0x23BA02), tested as group 2 is
constexpr uint32_t kCollisions = 0x216180;
constexpr uint32_t kGroupCounts = 0x028F24;
constexpr uint32_t kGroupLists = 0x2160C8;
// The ship's routine as it flies (0x23BA30 puts its group back just before), and its control while it is steered
constexpr uint32_t kShipFlying = 0x23BA57;
constexpr uint32_t kShipSteered = 0x21A820;
// The scroll, across and along
constexpr uint32_t kScroll = 0x0288D0;
// The camera (the first object): the routine that follows the players across, its edges, and its step about to be kept
constexpr uint32_t kFollowing = 0x217E94;
constexpr uint32_t kCameraEdges[2] = {0x0289C8, 0x0289CC};
constexpr uint32_t kCameraWent = 0x217FC8;
} // namespace spelunk::rfjet
