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
// Touch movement 1:1 (runtime/toaplan_touch.h): the stick keeps the ship within 0x1000 to 0x8C00 along and 0x800 to
// 0x7000 across (0024F2). It is steered while it is in use (0x82 in its first byte as a ship comes back, steered at
// once; a ship hit is out of use the frame after) and the stage not ending (bit 13 of its first word, set as the boss
// is destroyed: the game takes the ship from there), in a game: kGamesBegun is counted up as one begins (ABC) and
// wiped with the RAM as the attract show begins (636), whose demonstration flies a ship of its own
constexpr uint32_t kGamesBegun = 0x10039E;
// Two players take turns with the one ship, what is theirs brought to player 1's places meanwhile (but the score): whose turn
// it is, bit 6 of this byte, set in player 2's (0CFE takes the continue's Start by it)
constexpr uint32_t kTurn = 0x1005DF;
constexpr int kTurnBit = 6;
constexpr int kShipAlong = 0x06, kShipAcross = 0x08;
constexpr int kShipAlongEdges[2] = {0x1000, 0x8C00}, kShipAcrossEdges[2] = {0x800, 0x7000};
// The bullets: points, each hitting the ship where it falls inside the ship's box (bit 4 set: spent)
constexpr uint32_t kBullets = 0x101B4C, kBulletCount = 42;
// The enemies: bit 6, their body hits the ship; bit 5, the shots hit them (+18: their life, not while negative; bit 3:
// not yet)
constexpr uint32_t kEnemies = 0x100ACC, kEnemyCount = 100;
// The ship's shots (+18: their power, spent when negative)
constexpr uint32_t kShots = 0x10070C, kShotCount = 30;
constexpr uint32_t kRecordSize = 0x20;

// Respawn in place (respawn.cpp), by Japhei, from their port of Grind Stormer: its places there, found again here (the
// same code, moved, and its RAM 6 bytes lower from 1005DC on)
// A ship lost: its sounds stopped (2B48, the bsr), then at the death's end (2C74, a routine: the ships already taken)
// the game over flagged (1005DB bit 5) and the player's task ended, or, with ships left, the stage restarted from
// the checkpoint
constexpr uint32_t kDeathSounds = 0x002B48, kDeathSoundsDone = 0x002B4C;
constexpr uint32_t kDeathEnd = 0x002C74, kDeathEndNext = 0x002C7C;
constexpr uint32_t kGameOverFlags = 0x1005DB;
constexpr uint32_t kShipsWord = 0x10063A;
// The game over's sounds stopped and its tune (0FBC to 0FC8), the continue screen's stop and its own tune (0CCA, 0CF6)
constexpr uint32_t kGameOverSounds = 0x000FBC, kGameOverSoundsDone = 0x000FC8;
constexpr uint32_t kCountdownStop = 0x000CCA, kCountdownStopDone = 0x000CCE;
constexpr uint32_t kCountdownTune = 0x000CF6, kCountdownTuneDone = 0x000CFE;
// A continue taken (0DA2, in the countdown's task, A5 its slot): the sounds stopped, a tune, the credit's line cleared
// (1003B6), the task ended, then the restart from the checkpoint. The instructions after it, each reached only from
// here, are where the steps of the continue come back to
constexpr uint32_t kContinued = 0x000DA2;
constexpr uint32_t kContinueStep1 = 0x000DA6, kContinueStep2 = 0x000DAA, kContinueStep3 = 0x000DAE;
constexpr uint32_t kContinueStep4 = 0x000DB4;
constexpr uint32_t kCreditShown = 0x1003B6;
// The game's routines: tiles filled (D0 the tile, D1 the place, D2 columns - 1, D3 rows - 1), a task started (D0 its
// number), the ship set up as at a stage's start (A5 the player's task's slot, its byte 3 bit 0: set up already)
constexpr uint32_t kFillTiles = 0x005898, kStartTask = 0x006038, kSetUpShip = 0x0021E2;
// What the countdown drew: GAME OVER, CONTINUE? and the count (13 by 3 tiles), CREDIT n (6 by 1)
constexpr uint32_t kCountdownText = 0x1056, kCreditText = 0x1182;
// The game's state (a word: 4, playing; 5, the attract show's demonstration; 7, the countdown, and play after it), the
// stage's task's flags (task 1: bit 6, held) and the player's task's slot (task 2)
constexpr uint32_t kGameState = 0x1005DC, kStatePlaying = 4, kStateDemo = 5, kStateCountdown = 7;
// Player 1's score (a BCD long; found 2026-12-22 by RAM dumps of a game; the attract show keeps 70000 there)
constexpr uint32_t kScore1 = 0x10042E, kScore2 = 0x100432;
constexpr uint32_t kStageTaskFlags = 0x100012, kPlayerTask = 0x100022, kPlayerTaskNumber = 2;
// The ship's blinking after a shield is lost (a byte: frames), and "player down" (a word: the HUD's bar hidden,
// enemies and bosses waiting), cleared on the board by the restart's RAM wipe
constexpr uint32_t kShipBlink = 0x10060F;
constexpr uint32_t kPlayerDown = 0x102122;

} // namespace spelunk::vfive
