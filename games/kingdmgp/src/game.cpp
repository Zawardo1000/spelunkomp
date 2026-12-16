// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Kingdom Grandprix: the game's own features (free play: runtime/shmup.h).
#include "../../../runtime/shmup.h"
#include "kingdmgp.h"

namespace spelunk {

const Game &ThisGame() {
    static const Game game = [] {
        shmup::Facts f;
        // (a credit put in its memory leaves it at "insert coin": a coin as the board sees one wakes it)
        f.coinAtStart = true;
        return shmup::MakeGame(kingdmgp::kCredits, f);
    }();
    return game;
}

} // namespace spelunk
