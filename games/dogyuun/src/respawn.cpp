// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Japhei, Tommy McLeroy. Part of spelunkomp.
// Dogyuun, Respawn in place: a ship lost, or a game continued, without going back to the last checkpoint. By Japhei,
// who made it for their own port of Dogyuun (the idea and the four places in the program are theirs); here as hooks
// of this toolkit's.
//
// The game has the way for it already, for two players: while the other flies, a ship lost comes back at once where
// the game is, and a last ship lost puts CONTINUE? over the game going on. The hooks send a player alone that way too:
// a ship lost with ships left (0650), the last one (06C0), the hit itself (7A04: only the player's task ends, no fade
// and restart), and a continue taken (0D16: the countdown's text off, then the two players' resume at 0D22 in place
// of the restart at 0D50); and when the countdown runs out, the two players' game over (076E), which ends the stage's
// tasks. The attract show's demonstration is left as the board has it. Nothing is kept outside the
// board's own memory, so rewind, save states, run-ahead and online play need nothing of it.
#include "../../../runtime/native68k.h"
#include "../../../runtime/shmup.h"
#include "dogyuun.h"
#include "respawn.h"

namespace spelunk::dogyuun {

namespace {
    bool g_on = false;

    // (the attract show's demonstration is left as the board has it)
    bool InPlay(M68K &c) {
        return g_on && !(native::R8(c, kGameState) & kStateDemo);
    }
    // (only where the board's branch would go the other way: a player alone, 1003CB's bit 6; with two, the board's
    // own instructions run, cycles and all)
    bool Alone(M68K &c) {
        return native::R8(c, kPlayerFlags) & kAloneBit;
    }
    bool SkipTo(M68K &c, uint32_t to) {
        if (!InPlay(c) || !Alone(c)) {
            return false;
        }
        c.pc = to;
        return true;
    }

    // A ship lost, ships left: the two players' way (beq taken), the ship back at once
    bool ShipLost(M68K &c) {
        return SkipTo(c, kShipLostCoop);
    }
    // The last ship lost: the two players' game over, CONTINUE? over the game (bne not taken)
    bool LastShipLost(M68K &c) {
        return SkipTo(c, kLastShipLostNext);
    }
    // The hit: only the player's task ends (beq taken), no fade and restart
    bool ShipHit(M68K &c) {
        return SkipTo(c, kShipHitCoop);
    }
    // The countdown run out: the two players' game over, which ends the stage's tasks (alone, the restart had; without
    // this a game started again at once from the title found them still there, and the screen stayed black)
    bool GameOver(M68K &c) {
        return SkipTo(c, kGameOverCoop);
    }
    // A continue taken by a player alone: CONTINUE? and its count off, then the two players' resume (with two, as the
    // board)
    bool Continued(M68K &c) {
        if (!InPlay(c) || !(c.d[6] & kAloneBit)) {
            return false;
        }
        c.Push32(kContinueCoop);
        c.pc = kClearMiddleText;
        return true;
    }
} // namespace

recomp::FeatureInfo RespawnFeature() {
    return {"respawn_in_place", spelunk::kModsPage, "Respawn in place",
            "A ship lost is replaced where it was lost and the stage goes on, bosses and all, as the game does with "
            "two players and Batsugun has it; a continue too. Off: as the board, back to the last checkpoint. By "
            "Japhei.",
            0, {}};
}

void SetRespawn(bool on) {
    g_on = on;
}

void InstallRespawn() {
    AddHook(shmup::HookAt(kShipLost), "dogyuun: a ship lost", ShipLost);
    AddHook(shmup::HookAt(kLastShipLost), "dogyuun: the last ship lost", LastShipLost);
    AddHook(shmup::HookAt(kShipHitEnd), "dogyuun: the hit's end", ShipHit);
    AddHook(shmup::HookAt(kContinued), "dogyuun: a continue", Continued);
    AddHook(shmup::HookAt(kGameOver), "dogyuun: the game over", GameOver);
}

} // namespace spelunk::dogyuun
