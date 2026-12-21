// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Tengai: the game's own features (free play: runtime/arcade.h).
#include "../../../runtime/shmup.h"
#include "tengai.h"

namespace spelunk {

const Game &ThisGame() {
    static const Game game = [] {
        shmup::Facts f;
        f.startAgain = 30;
        return shmup::MakeGame(tengai::kCredits, f);
    }();
    return game;
}

} // namespace spelunk
