// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Dragon Blaze: the game's own features (free play: runtime/shmup.h).
#include "../../../runtime/shmup.h"
#include "dragnblz.h"

namespace spelunk {

const Game &ThisGame() {
    static const Game game = shmup::MakeGame(dragnblz::kCredits, {});
    return game;
}

} // namespace spelunk
