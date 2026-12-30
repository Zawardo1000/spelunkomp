// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Viper Phase 1 (New Version): its places, for what the two versions share (runtime/viper_phase1.h).
#include "../../../runtime/viper_phase1.h"
#include "viprp1.h"

namespace spelunk {

const Game &ThisGame() {
    static const Game game = viper::MakeGame<viprp1::kPlaces>();
    return game;
}

} // namespace spelunk
