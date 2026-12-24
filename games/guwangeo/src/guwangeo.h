// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Guwange: Omen (guwangeo), Coin-Op Game Studio's arrangement of Blue Label: what is where in its memory, all as in Blue
// Label (games/guwanges: the arrangement moves none of it). Its own code is in ROM the game never runs or leaves empty
// (001974-001C0B, 0B7B00-0B91FD, 0CE100-0CE9FF), its own work RAM at 201660 on, clear of every place named here, and
// none of its patches is at an address this game hooks (each compared with the patched ranges, 2026-12-23).
#pragma once

#include <cstdint>

namespace spelunk::guwangeo {

// The credits, a byte of work RAM (word at 20101A, +0xA from guwange's 201010)
constexpr uint32_t kCredits = 0x20101B;

// --- The training facts ---
// Each character's record (0x60 bytes, +0xC from guwange's 2028DA / 20293A)
constexpr uint32_t kShip1 = 0x2028E6, kShip2 = 0x202946;
// The frames the character is still out of harm for after it appears (00C1D0 sets 0xF0)
constexpr uint32_t kSafeFrames = kShip1 + 0x3E;
// The bombs left (a byte at +0x1F of the record; 01648C takes one)
constexpr uint32_t kBombs = kShip1 + 0x1F;
// The game's flags (a byte, +0xA from guwange's 202642)
constexpr uint32_t kFlags = 0x20264C;

// --- A game's beginning, its stages and its bosses ---
// The start of a game for player d7, from the title's start (matched from guwange's 0052DE)
constexpr uint32_t kNewGame = 0x005DEE;
// What the game is doing (a word, +0xA from guwange's 202644): 0x0B character select, 7 P1 play, 8 continue
constexpr uint32_t kMode = 0x20264E;
constexpr uint32_t kModePlay = 7, kModeContinue = 8;
// The main loop's tasks (unchanged at 200002)
constexpr uint32_t kTasks = 0x200002;
// Task 1's first state: sets a stage up from kStage (matched from guwange's 0034DC)
constexpr uint32_t kBeginStage = 0x003FBC;
// The stage being played, from 0 (a word, 0 to 6; +0xC from guwange's 202700)
constexpr uint32_t kStage = 0x20270C;
// A stage's boss beaten flags
constexpr uint8_t kStageBeaten = 0x01, kShipLeaves = 0x20;
// The stage's coming in (unchanged at 200F38)
constexpr uint32_t kComingIn = 0x200F38;
// While a stage's boss is on (+0xA from guwange's 20249C)
constexpr uint32_t kBossOn = 0x2024A6;

// --- Player 1's lives (+0xC from guwange's 2026DA / 2026DE) ---
constexpr uint32_t kLife = 0x2026E6, kLives = 0x2026EA;
constexpr int kShipSize = 0xC00;

// --- What hits the character (008864, matched from guwange's 007D4C) ---
constexpr int kX = 2, kY = 4, kBoxRight = 0x10, kBoxLeft = 0x12, kBoxDown = 0x14, kBoxUp = 0x16;
// The bullets (+0xC from guwange's 207010 / 20EE2E)
constexpr uint32_t kBullets = 0x20701C;
constexpr int kBulletSize = 0x46;
constexpr uint32_t kMoreBullets = 0x20EE3A;
// The enemies (+0xC from guwange's 2049D0 / 20EAB2)
constexpr uint32_t kEnemies = 0x2049DC;
constexpr int kEnemySize = 0x20, kEnemyCount = 115;
constexpr uint32_t kMoreEnemies = 0x20EABE;

// --- What the player's shots hit ---
constexpr uint8_t kShootable = 0x20;
constexpr uint32_t kShots1 = 0x202A66, kShots2 = 0x202E86;
constexpr int kShotSize = 0x2C, kShotCount = 24;
constexpr uint32_t kShotsOn = 0x200F64;
constexpr uint32_t kShikigami1 = 0x203BA6, kShikigami2 = 0x203F96;
constexpr int kShikigamiSize = 0x38, kShikigamiCount = 18;
constexpr uint32_t kShikigamiOn = 0x200F66;

// --- What the gadgets read ---
// The rank (a byte, 0 to 63; +0xC from guwange's 2026EF)
constexpr uint32_t kRank = 0x2026FB;
constexpr int kRankMost = 63;
// Player 1's score (a long in BCD; +0xA from guwange's 2024A4)
constexpr uint32_t kScore1 = 0x2024AE;

} // namespace spelunk::guwangeo
