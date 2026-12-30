// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Japhei, Tommy McLeroy. Part of spelunkomp.
// Nostradamus, Respawn in place: a new ship comes in as far across as the last one was lost, and the stage goes on under
// the continue's countdown. By Japhei, who made it for their own port of Nostradamus (the idea and the four places in the
// program are theirs); here as hooks of this toolkit's.
//
// The game itself never goes back: a new ship comes in at a fixed place across, player 1's or player 2's, and the last
// one's loss holds the whole stage still until the game is gone on with or the countdown ends. The attract show's
// demonstration is left as the board has it. Nothing is kept outside the board's own memory, so rewind, save states,
// run-ahead and online play need nothing of it.
#include "../../../runtime/native68k.h"
#include "../../../runtime/shmup.h"
#include "nost.h"
#include "respawn.h"

namespace spelunk::nost {

namespace {
    bool g_on = false;

    bool Past(M68K &c, uint32_t end) {
        if (!g_on || (native::R8(c, kFlags) & kDemo)) {
            return false;
        }
        c.pc = end;
        return true;
    }
} // namespace

recomp::FeatureInfo RespawnFeature() {
    return {"respawn_in_place", spelunk::kModsPage, "Respawn in place",
            "A new ship comes in where the last one was lost, and the stage goes on under the continue's countdown. Off: as "
            "the board, at a fixed place, and the stage held still. By Japhei.",
            0, {}};
}

void SetRespawn(bool on) {
    g_on = on;
}

void InstallRespawn() {
    AddHook(shmup::HookAt(kPlaced1), "nost: a ship's place, player 1", [](M68K &c) { return Past(c, kPlaced1End); });
    AddHook(shmup::HookAt(kPlaced2), "nost: a ship's place, player 2", [](M68K &c) { return Past(c, kPlaced2End); });
    AddHook(shmup::HookAt(kViewAdded), "nost: a ship's place, the view's added", [](M68K &c) { return Past(c, kViewAddedEnd); });
    AddHook(shmup::HookAt(kStageHeld), "nost: the stage held under the countdown", [](M68K &c) { return Past(c, kStageRuns); });
}

} // namespace spelunk::nost
