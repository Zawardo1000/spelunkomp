// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Strikers 1945: the game's own features (free play: runtime/arcade.h).
#include "../../../runtime/shmup.h"
#include "s1945.h"

namespace spelunk {

const Game &ThisGame() {
    static const Game game = [] {
        shmup::Facts f;
        f.startAgain = 30;
        return shmup::MakeGame(s1945::kCredits, f);
    }();
    return game;
}

} // namespace spelunk
