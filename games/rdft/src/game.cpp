// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Raiden Fighters: the game's own features. None yet (free play and the training tools are a later step).
#include "../../../runtime/game.h"

namespace spelunk {

const Game &ThisGame() {
    static const Game game;
    return game;
}

} // namespace spelunk
