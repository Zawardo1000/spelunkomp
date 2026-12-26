// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Viper Phase 1: its places, for what the two versions share (runtime/viper_phase1.h), and its title in Japan.
#include "../../../runtime/viper_phase1.h"
#include "viprp1o.h"

namespace spelunk {

// This program (the German set's, a late one) writes NEW VERSION under the title when its region is Japan, for which its
// text ROMs have no pictures; the set sold in Japan writes nothing there. Nor does this one, then
static void TitlePicture(I386 &cpu, void *context) {
    const uint32_t picture = viper::Dword(*static_cast<const Board *>(context), cpu.Reg(I386::EBP) + 8);
    if (picture == viprp1o::kLogoNewVersion) {
        cpu.SetReg(I386::ESI, viprp1o::kLogo);
    } else if (picture == viprp1o::kNewVersion) {
        cpu.SetReg(I386::ESI, viprp1o::kNothing);
    }
}

const Game &ThisGame() {
    static const Game game = [] {
        Game g = viper::MakeGame<viprp1o::kPlaces>();
        static void (*const start)(Board &) = g.start;
        g.start = [](Board &board) {
            start(board);
            board.cpu.SetHook(viprp1o::kPictureFound, TitlePicture, &board);
        };
        return g;
    }();
    return game;
}

} // namespace spelunk
