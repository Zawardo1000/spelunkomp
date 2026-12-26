// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The names of what the port uses in Viper Phase 1 (MAME's viprp1ot): as games/viprp1/src/viprp1.h's, which each was found
// from by the same instructions around it in this program
#pragma once

#include "../../../runtime/viper_phase1.h"

namespace spelunk::viprp1o {

inline constexpr viper::Places kPlaces{
    .freePlay = 0x1E711,
    .freePlayKept = 0x10,
    .newGame = 0x2037A7,
    // (the flag of a game played tested, before the frame's parity and the call of the tests)
    .collisions = 0x216A09,
    .following = 0x20D3DC,
    .cameraChosen = 0x20D455,
    .cameraWent = 0x20D47B,
    .cameraWay = 0x20E6C,
    .shipStep = 0x20FB5B,
    .shipStepped = 0x20FB60,
    .shipFlying = {0x219C91, 0x219EEB},
    .shipComing = 0x21A0C7,
    .shipSteered = {0x20F9B7, 0x20FA34, 0x20FAA8},
    .groupCounts = 0x1FFF0,
    .groupLists = 0x20BFA0,
    .map = 0x1E5C8,
    .ranks = 0x2177CC,
    .attractStep = 0x1E5A6,
    .music = 0x1E5F5,
    .began = 0x1FF7C,
    .playerSize = 0x38,
    .ships = 0x1E,
    .bombs = 0x1F,
    // (one tune for the bosses of all eight stages)
    .bossMusic = [](uint8_t music) { return music == 9; },
};

// The routine that writes a picture in the text (0x20654C: its number on the stack), its list found (ESI). Only the region
// Japan is given (0x201803 and 0x2013E2) the demonstration's logo with NEW VERSION under it, 0x24, for the one without, 0x25,
// and under the title 0x62, NEW VERSION alone. The lists of the logo without it, and one with nothing in it
inline constexpr uint32_t kPictureFound = 0x206564, kLogoNewVersion = 0x24, kNewVersion = 0x62, kLogo = 0x282F72, kNothing = 0x20199D;

} // namespace spelunk::viprp1o
