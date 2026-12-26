// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
#include "../../../runtime/seibuspi_region.h"
#include "../../../runtime/shmup.h"
namespace spelunk {
const Game &ThisGame() {
    static const Game game = [] {
        Game g;
        g.features.push_back(seibuspi::RegionFeature());
        g.beforeFrame = [](Board &board, const std::vector<int> &values) { seibuspi::PutRegion(board, values[0]); };
        return g;
    }();
    return game;
}
} // namespace spelunk
