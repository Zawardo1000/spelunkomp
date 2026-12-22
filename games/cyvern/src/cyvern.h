// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Cyvern: The Dragon Weapons (US, 1998) — RAM addresses and training facts, with how each was found.
#pragma once

#include "../../../runtime/game.h"
#include "../../../runtime/shmup.h"

#include <cstdint>

namespace spelunk::cyvern {

// Credits (byte: 0->1->2->3 on coins, decremented on Start)
constexpr uint32_t kCredits = 0x0604D4A3u;

// --- Stage & game state ---
// P1 / P2 playing state (longs: 0 title, 1 playing, 4 continue)
constexpr uint32_t kStateP1 = 0x0604D4E8u;
constexpr uint32_t kStateP2 = 0x0604D4ECu;
// Current stage (long, 1-indexed: 1..5; incremented at 0x0402E5B6, ending at 6)
constexpr uint32_t kStage = 0x0604D464u;
// Player 1's score (long, BCD points; found 2026-12-21: the long of a game played that held the score shown)
constexpr uint32_t kScore1 = 0x06053FBCu;
// Stage loader routine (called at 0x0402E4D8 after new game sets kStage = 1)
constexpr uint32_t kBeginStage = 0x04030854u;

// --- Player 1 status & ship object (found from RAM diffs and death routine 0x04033DDC) ---
constexpr uint32_t kBombs = 0x0604D507u;      // low byte of 32-bit bomb count at 0x0604D504 (starts at 2)
constexpr uint32_t kShips = 0x0604D508u;      // 32-bit extra ships count (starts at 2; < 0 is game over)
constexpr uint32_t kSafeFrames = 0x06000118u; // P1 ship (+0x18) 32-bit invincibility countdown (1/frame)

// --- Boss music cue (low byte of 0x0604D5A0, written by PlayBGM at 0x0403D060) ---
constexpr uint32_t kTune = 0x0604D5A3u;
constexpr int kBossTunes[] = {0x85, 0x87, 0x89, 0x8B, 0x0C, 0x0E, 0x0F};

// --- Hit boxes (SH-2 software collision engine at 0x04057EC4) ---
constexpr uint32_t kHitTest = 0x04057EC4u;
constexpr uint32_t kEngine = 0x06053F2Cu;        // +0x04 bomb active, +0x10 camX, +0x14 camY (16.16)
constexpr uint32_t kHitboxTable = 0x040DC000u;   // ROM pointer table of 16-byte hitbox entries
constexpr uint32_t kShipP1 = 0x06000100u;        // P1 ship object (stride 0x100)
constexpr uint32_t kShipP2 = 0x06000200u;        // P2 ship object
constexpr uint32_t kBombsPool = 0x06000300u;     // 6 bomb objects (stride 0x100)
constexpr uint32_t kShotsP1 = 0x06000900u;       // 66 P1 shot objects (stride 0x100)
constexpr uint32_t kShotsP2 = 0x06004B00u;       // 66 P2 shot objects (stride 0x100)
constexpr uint32_t kEnemyList1 = 0x0604D72Cu;    // null/negative-terminated object pointer list
constexpr uint32_t kEnemyList2 = 0x0604DA70u;    // second enemy/ground object pointer list
constexpr uint32_t kBulletList = 0x0604E64Cu;    // enemy bullet object pointer list

} // namespace spelunk::cyvern
