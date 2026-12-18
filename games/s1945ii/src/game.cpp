// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Strikers 1945 II: the game's own features (free play: runtime/shmup.h).
#include "../../../runtime/shmup.h"
#include "s1945ii.h"

namespace spelunk {

const Game &ThisGame() {
    static const Game game = shmup::MakeGame(s1945ii::kCredits, {});
    return game;
}

} // namespace spelunk
