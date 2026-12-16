// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Armed Police Batrider: the game's own features (free play: runtime/shmup.h).
#include "../../../runtime/shmup.h"
#include "batrider.h"

namespace spelunk {

const Game &ThisGame() {
    static const Game game = [] {
        shmup::Facts f;
        // (a coin as the board sees one at Start)
        f.coinAtStart = true;
        return shmup::MakeGame(batrider::kCredits, f);
    }();
    return game;
}

} // namespace spelunk
