// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The names of what the port uses in Viper Phase 1 (New Version): the 386's addresses in RAM and in the program (from
// 0x200000), for the engine the two versions share (runtime/viper_phase1.h, whose Places says what each is). Found in the
// set's program (MAME's viprp1) by its own reads and writes: the settings copied from the battery RAM as it starts, the
// new game's routine (0x203776), the frame's (0x216C38 on), the ship's control and the camera's
#pragma once

#include "../../../runtime/viper_phase1.h"

namespace spelunk::viprp1 {

inline constexpr viper::Places kPlaces{
    .freePlay = 0x1E703,
    .freePlayKept = 0x10,
    .newGame = 0x20387C,
    // (the flag of a game played tested, before the frame's parity and the call of the tests)
    .collisions = 0x216CF9,
    .following = 0x20D728,
    .cameraChosen = 0x20D7A1,
    .cameraWent = 0x20D7C7,
    .cameraWay = 0x20E60,
    .shipStep = 0x20FEC3,
    .shipStepped = 0x20FEC8,
    .shipFlying = {0x219FE8, 0x21A2EE},
    .shipComing = 0x21A53C,
    .shipSteered = {0x20FD1F, 0x20FD9C, 0x20FE10},
    .groupCounts = 0x1FFE4,
    .groupLists = 0x20C2EC,
    .map = 0x1E5D8,
    .ranks = 0x217AB8,
    .attractStep = 0x1E5B6,
    .music = 0x1E605,
    .began = 0x1FF70,
    .playerSize = 0x40,
    .ships = 0x26,
    .bombs = 0x27,
    // (one tune for the bosses of all eight stages)
    .bossMusic = [](uint8_t music) { return music == 9; },
};

} // namespace spelunk::viprp1
