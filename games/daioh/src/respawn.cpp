// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Japhei, Tommy McLeroy. Part of spelunkomp.
// Daioh, Respawn in place: a ship lost, or a game continued, without going back to the last checkpoint. By Japhei, who made
// it for their own port of Daioh (the idea and the three places in the program are theirs); here as hooks of this
// toolkit's.
//
// The game puts a ship back in where the stage is while two players are in it, and at some bosses. With one player it
// starts the stage again from its last checkpoint. The hooks have it go on as with two, and keep a player who is not in the
// game out of it (alone, the game would put a ship in for them too). Nothing is kept outside the board's own memory, so
// rewind, save states, run-ahead and online play need nothing of it.
#include "../../../runtime/native68k.h"
#include "../../../runtime/shmup.h"
#include "daioh.h"
#include "respawn.h"

namespace spelunk::daioh {

namespace {
    bool g_on = false;

    bool InPlay(M68K &c) {
        return g_on && !native::R16(c, kDemo);
    }
    bool FromCheckpoint(M68K &c) {
        if (!InPlay(c)) {
            return false;
        }
        c.pc = kGoesOn;
        return true;
    }
    bool Ship1Back(M68K &c) {
        if (!InPlay(c) || !(native::R16(c, kShips1) & 0x8000)) {
            return false;
        }
        c.pc = kShip2Back;
        return true;
    }
    bool Ship2Back(M68K &c) {
        if (!InPlay(c) || !(native::R16(c, kShips2) & 0x8000)) {
            return false;
        }
        c.pc = kShipsBack;
        return true;
    }
} // namespace

recomp::FeatureInfo RespawnFeature() {
    return {"respawn_in_place", spelunk::kModsPage, "Respawn in place",
            "A ship lost is replaced where it was lost and the stage goes on, bosses and all; a continue too. Off: as the "
            "board, back to the last checkpoint. By Japhei.",
            0, {}};
}

void SetRespawn(bool on) {
    g_on = on;
}

void InstallRespawn() {
    AddHook(shmup::HookAt(kFromCheckpoint), "daioh: from a checkpoint", FromCheckpoint);
    AddHook(shmup::HookAt(kShip1Back), "daioh: player 1's ship back", Ship1Back);
    AddHook(shmup::HookAt(kShip2Back), "daioh: player 2's ship back", Ship2Back);
}

} // namespace spelunk::daioh
