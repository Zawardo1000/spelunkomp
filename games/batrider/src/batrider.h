// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Armed Police Batrider (batrider, Raizing / Eighting, 1998): what is where in its memory.
#pragma once

#include <cstdint>

namespace spelunk::batrider {

// The credits, a byte of work RAM (found 2026-12-16: three coins at the title, the byte that went 1, 2, 3 and back to 2
// at a start; 20FA21 counts the coins too, but is not spent)
constexpr uint32_t kCredits = 0x203400;

// Player 1's record (player 2's follows at 2041F2): what follows is at its offsets (found 2026-12-17, by its code)
constexpr uint32_t kPlayer1 = 0x204062;
// The pilot flown: a word, one of the team's (below), bit 0 of its low byte clear
constexpr uint32_t kPilot = 0x12;
// The team: a word for each pilot, in the order they fly (20F9FD: their count less 1); bit 0 of a word's low byte set
// once that pilot is lost (the game's own lives: the team's pilots, one ship each)
constexpr uint32_t kTeam = 0x1A, kTeamLast = 0x20F9FD;
// The bombs held, a byte (the game gives 1 at a new game and refills them as a pilot is lost; at most 4)
constexpr uint32_t kBombs = kPlayer1 + 0x112;
// The board's invulnerability switch as the game reads it, a byte (FF: on; SW3 bit 4, the game's copy of it)
constexpr uint32_t kInvulnerable = 0x20F9FE;
// The third switch bank as the game read it (bit 4: the invulnerability switch)
constexpr uint32_t kSwitches3 = 0x203455;
// A pilot lost: the team's words searched for the pilot flown (a0 at its word, d7 the pilots after it), the pilot
// marked lost, then the next flown, or (d7 0: none after it) the game over
constexpr uint32_t kPilotLost = 0x02FA5E;


// --- The stages ---
// The game is run by a script of its own, as Garegga's: each stage begins with command 0824 and its map's number (a
// word); the command's handler (010B50, entered with a5 at the number) loads the map (kMap: 1 M.CITY, 2 AIRPORT,
// 3 SKY HIGH, 4 S.SYSTEM, 5 HIGH-WAY, 6 Z.CITY, 7 BUILDING, the names the game shows) and adds one to kRound, the
// stage being played (1 for the first). The attract show's demonstration plays the same script from the same place
// (kDemo's bit 7 set then). Found 2026-12-17: the handler traced through the Normal course with the board's
// invulnerability switch on, the script's 0824 commands by its bytes
constexpr uint32_t kMapCommand = 0x010B50, kStageBegins = 0x011BEA;
constexpr uint32_t kRound = 0x20E6A9, kMap = 0x20E6AA, kDemo = 0x20E69D;
constexpr int kStages = 7;
// Where each stage's command 0824 is in the script (its handler is entered with a5 2 past it)
constexpr uint32_t kStageScript[kStages] = {0x0220F0, 0x023616, 0x024424, 0x02482E, 0x025D92, 0x0263F6, 0x02847E};

} // namespace spelunk::batrider
