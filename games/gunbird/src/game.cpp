// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Gunbird: the game's own features.
#include "../../../runtime/shmup.h"
#include "gunbird.h"

namespace spelunk {

const Game &ThisGame() {
    static const Game game{};
    return game;
}

} // namespace spelunk
