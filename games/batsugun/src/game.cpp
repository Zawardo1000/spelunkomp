// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Batsugun: the game's own features (runtime/shmup.h).
#include "../../../runtime/native68k.h"
#include "../../../runtime/shmup.h"
#include "batsugun.h"

namespace spelunk {

const Game &ThisGame() {
    static const Game game = [] {
        shmup::Facts f;
        f.coinAtStart = true;
        return shmup::MakeGame(batsugun::kCredits, f);
    }();
    return game;
}

} // namespace spelunk
