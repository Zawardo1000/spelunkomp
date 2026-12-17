// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// V-Five's places in its program and work RAM (its 68000's side: machine/toaplan2_batsugun.cpp, board = vfive).
#pragma once

#include <cstdint>

namespace spelunk::vfive {

// The credits (a word: its low byte), kept at 9 at most; the coins are counted at 210CC
constexpr uint32_t kCredits = 0x1003B3;
// Player 1's ships (a word: its low byte; the one flown among them: a ship lost at 0 ends the game, 2C0A), set from
// SW2's lives at the game's start (B08)
constexpr uint32_t kShips = 0x10063B;
// Player 1's bombs (a word: its low byte), 3 again with each ship (2C46: 2 at the game's start), 6 at most; in the
// game's other mode (1005D8 not 0) button 2 is not a bomb
constexpr uint32_t kBombs = 0x100659;
// The stage (a word, 0 for the first: six stages, the sixth's end the ending) and the scroll's place in it (a long)
constexpr uint32_t kStage = 0x100644;
constexpr uint32_t kScroll = 0x10063E;
constexpr int kStages = 6;
// A new game, from the title's Start (AD0): its RAM wiped in the attract show (636), it sets the stage up from the
// stage and scroll at B9C; the game begins each next stage the same way at 42C4 (its scroll from the table at 42E4)
constexpr uint32_t kNewGame = 0x000B9C;
constexpr uint32_t kStageScrolls = 0x0042E4;
// (a word) not 0 once the scroll has reached the stage's boss and stopped for it (52FA, 534A: the stage's place in
// the table at 533E)
constexpr uint32_t kBossHold = 0x10211A;
// Stage 5's is a section of its own (5400: the scroll speeding up over a looped map, then set on to 1380), and the
// boss's is the next hold: its word's bit 14 is set at 56C2 as the scroll reaches 13A8, where the boss comes on
constexpr uint32_t kStage5Section = 0x10212A;
constexpr int kStage5 = 4;
// (a word: 0 until the first stage has begun) the first stage's beginning flies the ship in over the map's start, the
// scroll held while bit 1 is set (4BEE to 19C0C); once it is 1, a stage begins at 4C80 from the scroll, as each later
// stage and each life does
constexpr uint32_t kBegunOnce = 0x10064C;
// The routine that sets a stage up, which the new game calls next (1C6AA), as each next stage (42D8)
constexpr uint32_t kStageBegins = 0x008706;
// The game's invulnerability (a word: not 0, the ship is not hit), set each frame from SW2's bit 6 at 5AE, by the
// main loop before it runs the next frame's objects at 5DE
constexpr uint32_t kInvulnerable = 0x10214E;
constexpr uint32_t kAfterSwitches = 0x0005DE;

// The hit test (1F532, each frame after the switches): records of 0x20 bytes (the ship's 0x40), their first word's bit
// 15 set while in use (the bits below are its high byte's, as the game tests them: bit 4 is the word's bit 12); the place +6 and +8 (along and across the picture, in 128ths of a pixel), and the reaches from
// it +10 and +12 (along: forward, back) and +14 and +16 (across)
constexpr uint32_t kShip = 0x1005E2;
// The bullets: points, each hitting the ship where it falls inside the ship's box (bit 4 set: spent)
constexpr uint32_t kBullets = 0x101B4C, kBulletCount = 42;
// The enemies: bit 6, their body hits the ship; bit 5, the shots hit them (+18: their life, not while negative; bit 3:
// not yet)
constexpr uint32_t kEnemies = 0x100ACC, kEnemyCount = 100;
// The ship's shots (+18: their power, spent when negative)
constexpr uint32_t kShots = 0x10070C, kShotCount = 30;
constexpr uint32_t kRecordSize = 0x20;

} // namespace spelunk::vfive
