// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Hotdog Storm: the game's own features (free play: runtime/shmup.h).
#include "../../../runtime/shmup.h"
#include "hotdogst.h"

namespace spelunk {

const Game &ThisGame() {
    static const Game game = shmup::MakeGame(hotdogst::kCredits, {});
    return game;
}

} // namespace spelunk
