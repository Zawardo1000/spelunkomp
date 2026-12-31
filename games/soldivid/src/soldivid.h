// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Sol Divide: where things are in the game's memory, with what each was found from (2026-12-18).
// The first of the engine's games here, and unlike the others it runs from its ROM (the routines' addresses below are
// ROM's), its player has a life bar and a magic one instead of ships and bombs, and a game is one road of stages.
#pragma once

#include <cstdint>

namespace spelunk::soldivid {

// The credits (a byte; matched from Strikers 1945 II's code, then watched: 1 at a coin, 0 at Start)
constexpr uint32_t kCredits = 0x0600B7F2u;

// --- A game's beginning (a state machine as the others', its routine at 0x00000F56) ---
// The word that says what the program is doing: 6 the player chosen, 1 a stage begun, 4 the story told, 3 a stage
// played, 5 the map between stages, 10 the continue's count
constexpr uint32_t kState = 0x0600BB34u;
constexpr uint32_t kPlaying = 3, kMap = 5, kBegun = 1, kContinueCount = 10;
// State 3's routine, entered as each stage, or part of one, begins to be played
constexpr uint32_t kPlayStage = 0x000024D4u;
// What the program runs (a word its main loop goes by, 0x00005868): 0 the attract show, its demonstrations too, 1 a game,
// 2 and 3 the test menu
constexpr uint32_t kProgram = 0x06000010u;
constexpr int kProgramGame = 1;
// The stage (a byte) and its part (the byte after it, 0 the first). Watched over a game played to the last boss: 1, then
// 3, 4, 5, 6 and 7. A game begun by two players has 0, a first stage of its own
constexpr uint32_t kStage = 0x0600BB2Au;
// After the first stage the players choose which of two, 3 and 4, comes first (a byte: the one chosen), and the other is
// next (a byte: 1 as it is)
constexpr uint32_t kFirstOfTwo = 0x0600BB29u, kSecondOfTwo = 0x0600BB2Du;
constexpr int kTwoDone = 5;

// The boss on the screen (a pointer; a stage's start clears it), with what its life bar is drawn from after it. Compared
// over 49 moments of a whole game: not 0 in each with the bar, 0 in each without
constexpr uint32_t kBoss = 0x0600BB94u;

// --- Player 1's record (from the routine that takes a hit, 0x00016A52; 16.16 each) ---
constexpr uint32_t kPlayer = 0x0600B8E8u, kPlayerBytes = 0xB4; // (player 2's after it)
constexpr uint32_t kFlags = 0x54;                               // (a word: 1 is playing, 0x10 is in the stage)
constexpr int kInStage = 0x10;
constexpr uint32_t kLifeMost = kPlayer + 0x20, kLife = kPlayer + 0x24;
constexpr uint32_t kScore1 = kPlayer + 0x38; // (the score, a long in points: not shown in play; found 2026-12-22 by RAM dumps)
constexpr uint32_t kMagicMost = kPlayer + 0x30, kMagic = kPlayer + 0x34;
// The frames the player is still out of harm for, without blinking (a byte: counted down at 0x0000CC08; the word at +0x6E
// is the same with the player blinking, which would hide it half the time if held. Over 30 it is put back to 0)
constexpr uint32_t kSafeFrames = kPlayer + 0xAF;
// Touch movement 1:1 (found 2026-12-21): the player's place is the record's first two longs, 16.16, down from the
// picture's top then across (where its boxes are placed; written, the player stays there), steered while kFlags has
// 0x11 and neither 0x20 (as it comes into a stage) nor 0x40 (its life gone). The steering (0x0000C3AC, from the ROM)
// keeps the whole pixels within 53 to 200 down and 16 to 272 across
constexpr uint32_t kSteered = 0x11, kNotSteered = 0x60;
constexpr float kDown[2] = {53.0f, 200.0f}, kAcross[2] = {16.0f, 272.0f};

// --- What hits what ---
// One table of boxes, 24 bytes each: the owner's routine, the owner, pointers to its y (+8, down from the picture's top)
// and its x (+12), the corner from there (+16, +18), the size (+20, +21: bytes) and what it is (+22: the bits below). The
// boxes in use are the first kBoxCount of kBoxList. Read as the routine that tests them begins. An owner's kind is its
// word at +40, and a shot's side the first word of its type, in the ROM, where its +84 points: under 3 a player's.
constexpr uint32_t kHitTest = 0x00015F10u;
constexpr uint32_t kBoxCount = 0x0600E524u; // (a word)
constexpr uint32_t kBoxList = 0x0600E526u;  // (words)
constexpr uint32_t kBoxes = 0x0600BBBCu;
// (what is solid only pushes what is: an enemy's touch does no harm, its blade does)
constexpr int kHits = 1, kIsHit = 2; // (4: it is solid)
constexpr int kAShot = 3, kAPlayer = 0x10, kAnItem = 0x20; // (1 and 0x30 an enemy)
constexpr int kAnEnemysShot = 3;

} // namespace spelunk::soldivid
