// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The region of a Seibu SPI game (the Board page's Region): a byte at the program's end, for which each program has every
// region's licensee and warning, whatever the region its set was sold in. The Raiden Fighters games' and Viper Phase 1's
// programs all know the same regions (the chain of comparisons that picks the title's licensee: 0x202EB0 in Raiden Fighters).
#pragma once

#include "../machine/board.h"
#include "../recomp-common/settings.h"

#include <cstddef>
#include <cstdint>
#include <iterator>

namespace spelunk::seibuspi {

struct Region {
    const char *name;
    uint8_t code;
};
inline constexpr Region kRegions[] = {
    {"Japan", 0x01},       {"USA", 0x10},           {"Taiwan", 0x20},      {"Hong Kong", 0x22}, {"Korea", 0x24},
    {"Germany", 0x80},     {"Austria", 0x82},       {"Belgium", 0x84},     {"Denmark", 0x86},   {"Finland", 0x88},
    {"France", 0x8A},      {"Great Britain", 0x8C}, {"Greece", 0x8E},      {"Holland", 0x90},   {"Italy", 0x92},
    {"Norway", 0x94},      {"Portugal", 0x96},      {"Spain", 0x98},       {"Sweden", 0x9A},    {"Switzerland", 0x9C},
    {"Australia", 0x9E},   {"New Zealand", 0xA0},
};

inline recomp::FeatureInfo RegionFeature() {
    recomp::FeatureInfo f{"seibu_region", "Board", "Region",
                          "The region the game is sold in: its licensee, its warning and its own differences. As the set is: "
                          "the ROM set's. Taken as the board starts (and at Reset). Online, the host's.",
                          recomp::kFeatureOwn, {"As the set is"}};
    for (const Region &region : kRegions) {
        f.choices.push_back(region.name);
    }
    return f;
}

// Before each frame, with the feature's value: put in as the board starts
inline void PutRegion(Board &board, int choice) {
    if (board.frame == 0) {
        const bool chosen = choice > 0 && static_cast<size_t>(choice) <= std::size(kRegions);
        board.SetRegion(chosen ? kRegions[choice - 1].code : board.setRegion);
    }
}

} // namespace spelunk::seibuspi
