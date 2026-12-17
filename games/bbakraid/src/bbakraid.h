// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Battle Bakraid (bbakraid, Eighting, 1999): what is where in its memory.
#pragma once

#include <cstdint>

namespace spelunk::bbakraid {

// The credits, a byte of work RAM, where Batrider has its (found 2026-12-16: three coins at the title, the byte
// that went 1, 2, 3 and back to 2 at a start)
constexpr uint32_t kCredits = 0x203400;

// Player 1's record (found 2026-12-17, by its code, laid out as Batrider's with other offsets)
constexpr uint32_t kPlayer1 = 0x20406E;
// The team: a word for each pilot, in five places (20F327: the team's count less 1; the places after it hold a pilot
// already marked lost); bit 0 of a word's low byte set once that pilot is lost (the game's own lives: the team's
// pilots, one ship each)
constexpr uint32_t kTeam = 0x0A, kTeamPlaces = 5, kTeamLast = 0x20F327;
// The bombs held, a byte (1 at a new game, refilled as a pilot is lost; at most 4)
constexpr uint32_t kBombs = kPlayer1 + 0x14C;
// The board's invulnerability switch as the game reads it, a byte (FF: on), and the third switch bank it came from
// (bit 4)
constexpr uint32_t kInvulnerable = 0x20F328, kSwitches3 = 0x20345F;
// A pilot lost: a0 at the pilot flown's word, just marked lost; the first pilot not lost flies next, or (none) the
// game over
constexpr uint32_t kPilotLost = 0x030970;

} // namespace spelunk::bbakraid
