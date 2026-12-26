// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Japhei, Tommy McLeroy. Part of spelunkomp.
// Mad Shark, Respawn in place: a ship lost, or a game continued, without going back to the last checkpoint. By Japhei, who
// made it for their own port of Mad Shark (the idea and the four places in the program are theirs); here as hooks of this
// toolkit's.
//
// The game puts a ship back in where the stage is while another player flies. With one player it stops the round and
// begins it again from the part of it reached. The hooks have it go on as with two; and a new ship comes in as far across
// as the last one was, not in the middle. The attract show's demonstration is left as the board has it. Nothing is kept
// outside the board's own memory, so rewind, save states, run-ahead and online play need nothing of it.
#include "../../../runtime/native68k.h"
#include "../../../runtime/shmup.h"
#include "madshark.h"
#include "respawn.h"

namespace spelunk::madshark {

namespace {
    bool g_on = false;

    bool InPlay(M68K &c) {
        return g_on && !native::R16(c, kDemo);
    }
    // (only where the board's branch would stop the round: elsewhere its own instructions run, cycles and all)
    bool RoundStopped(M68K &c) {
        if (!InPlay(c) || c.flagZ) {
            return false;
        }
        c.pc = kRoundNotStopped;
        return true;
    }
    bool Alone1(M68K &c) {
        if (!InPlay(c) || !c.flagZ) {
            return false;
        }
        c.pc = kAlone1GoesOn;
        return true;
    }
    bool Alone2(M68K &c) {
        if (!InPlay(c) || !c.flagZ) {
            return false;
        }
        c.pc = kAlone2GoesOn;
        return true;
    }
    bool ShipPlaced(M68K &c) {
        if (!InPlay(c)) {
            return false;
        }
        c.pc = kShipPlacedEnd;
        return true;
    }
} // namespace

recomp::FeatureInfo RespawnFeature() {
    return {"respawn_in_place", spelunk::kModsPage, "Respawn in place",
            "A ship lost is replaced where it was lost and the round goes on, bosses and all; a continue too. Off: as the "
            "board, back to the last checkpoint. By Japhei.",
            0, {}};
}

void SetRespawn(bool on) {
    g_on = on;
}

void InstallRespawn() {
    AddHook(shmup::HookAt(kRoundStopped), "madshark: the round stopped", RoundStopped);
    AddHook(shmup::HookAt(kAlone1), "madshark: player 1 alone", Alone1);
    AddHook(shmup::HookAt(kAlone2), "madshark: player 2 alone", Alone2);
    AddHook(shmup::HookAt(kShipPlaced), "madshark: a ship comes in", ShipPlaced);
}

} // namespace spelunk::madshark
