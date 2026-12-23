// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Japhei, Tommy McLeroy. Part of spelunkomp.
// V-Five, Respawn in place: a ship lost, or a game continued, without going back to the last checkpoint. By Japhei, who
// made it for their own port of Grind Stormer (the export release of this game: the idea, what is done at a death's
// end and at a continue, and the places in the program are theirs, found again here in V-Five's); here as hooks of
// this toolkit's.
//
// At a death's end, with ships left, the ship is set up again where the game is, blinking (out of harm) for 128
// frames, and "player down" is cleared, as the restart would have; with none left, the game over as ever. A continue
// takes the countdown's text off the screen, starts the player's task again, sets the ship up the same way, and lets
// the stage's task go on. The music plays on through a death, the game over and the countdown (on the board each
// stops it). The attract show's demonstration is left as the board has it.
//
// A routine of the game's that a step needs is called with its return at the next step: each of those places is the
// instruction after the hooked one, reached only from the hook while it is on (each step asks what its hook asked:
// a demonstration, or the feature off, goes on through them as the board). Nothing is kept outside the
// board's own memory, so rewind, save states, run-ahead and online play need nothing of it.
#include "../../../runtime/native68k.h"
#include "../../../runtime/shmup.h"
#include "respawn.h"
#include "vfive.h"

namespace spelunk::vfive {

namespace {
    bool g_on = false;

    // (the attract show's demonstration is left as the board has it)
    bool InPlay(M68K &c) {
        return g_on && native::R16(c, kGameState) != kStateDemo;
    }

    // A routine of the game's, coming back to `back`
    void Call(M68K &c, uint32_t routine, uint32_t back) {
        c.Push32(back);
        c.pc = routine;
    }
    void Skip(M68K &c, uint32_t to) {
        c.pc = to;
    }
    void FillTiles(M68K &c, uint32_t at, uint32_t columns, uint32_t rows, uint32_t back) {
        c.d[0] = 0;
        native::Set16(c.d[1], at);
        c.d[2] = columns - 1;
        c.d[3] = rows - 1;
        Call(c, kFillTiles, back);
    }

    // The death's end: with ships left, the ship set up again (its return to the death's next step)
    bool DeathEnd(M68K &c) {
        if (!InPlay(c)) {
            return false;
        }
        const uint32_t task = c.a[5];
        if (native::R16(c, kShipsWord) == 0) {
            // (the board's own, without the sounds stopped after it)
            native::W8(c, kGameOverFlags, native::R8(c, kGameOverFlags) | 0x20);
            native::W16(c, task, 0);
            Return(c);
            return true;
        }
        native::W8(c, task + 3, native::R8(c, task + 3) & ~1u);
        Call(c, kSetUpShip, kDeathEndNext);
        return true;
    }
    // The ship is set up: out of harm a while, and the stage goes on
    void ShipBack(M68K &c) {
        native::W8(c, kShipBlink, 0x80);
        native::W16(c, kPlayerDown, 0);
        Return(c);
    }
    bool DeathEndNext(M68K &c) {
        if (!InPlay(c)) {
            return false;
        }
        ShipBack(c);
        return true;
    }

    // A continue taken: the credit's line and the countdown's task ended, then its text taken off
    bool Continued(M68K &c) {
        if (!InPlay(c)) {
            return false;
        }
        native::W16(c, kCreditShown, 0);
        native::W16(c, c.a[5], 0);
        FillTiles(c, kCountdownText, 13, 3, kContinueStep1);
        return true;
    }
    bool ContinueStep1(M68K &c) {
        if (!InPlay(c)) {
            return false;
        }
        FillTiles(c, kCreditText, 6, 1, kContinueStep2);
        return true;
    }
    // Playing again, the stage's task let go on, and the player's task started
    bool ContinueStep2(M68K &c) {
        if (!InPlay(c)) {
            return false;
        }
        native::W16(c, kGameState, kStatePlaying);
        native::W8(c, kStageTaskFlags, native::R8(c, kStageTaskFlags) & ~0x40u);
        c.d[0] = kPlayerTaskNumber;
        Call(c, kStartTask, kContinueStep3);
        return true;
    }
    bool ContinueStep3(M68K &c) {
        if (!InPlay(c)) {
            return false;
        }
        c.a[5] = kPlayerTask;
        Call(c, kSetUpShip, kContinueStep4);
        return true;
    }
    bool ContinueStep4(M68K &c) {
        if (!InPlay(c)) {
            return false;
        }
        ShipBack(c);
        return true;
    }

    bool DeathSounds(M68K &c) {
        if (!InPlay(c)) {
            return false;
        }
        Skip(c, kDeathSoundsDone);
        return true;
    }
    bool GameOverSounds(M68K &c) {
        if (!InPlay(c)) {
            return false;
        }
        Skip(c, kGameOverSoundsDone);
        return true;
    }
    bool CountdownStop(M68K &c) {
        if (!InPlay(c)) {
            return false;
        }
        Skip(c, kCountdownStopDone);
        return true;
    }
    bool CountdownTune(M68K &c) {
        if (!InPlay(c)) {
            return false;
        }
        Skip(c, kCountdownTuneDone);
        return true;
    }
} // namespace

recomp::FeatureInfo RespawnFeature() {
    return {"respawn_in_place", spelunk::kModsPage, "Respawn in place",
            "A ship lost is replaced where it was lost and the stage goes on, bosses and all, as Batsugun has it; a "
            "continue too, and the music plays on. Off: as the board, back to the last checkpoint. By Japhei.",
            0, {}};
}

void SetRespawn(bool on) {
    g_on = on;
}

void InstallRespawn() {
    AddHook(shmup::HookAt(kDeathSounds), "vfive: a death's sounds", DeathSounds);
    AddHook(shmup::HookAt(kDeathEnd), "vfive: a death's end", DeathEnd);
    AddHook(shmup::HookAt(kDeathEndNext), "vfive: the ship back", DeathEndNext);
    AddHook(shmup::HookAt(kGameOverSounds), "vfive: the game over's sounds", GameOverSounds);
    AddHook(shmup::HookAt(kCountdownStop), "vfive: the countdown's stop", CountdownStop);
    AddHook(shmup::HookAt(kCountdownTune), "vfive: the countdown's tune", CountdownTune);
    AddHook(shmup::HookAt(kContinued), "vfive: a continue", Continued);
    AddHook(shmup::HookAt(kContinueStep1), "vfive: a continue, the credit's text", ContinueStep1);
    AddHook(shmup::HookAt(kContinueStep2), "vfive: a continue, the player's task", ContinueStep2);
    AddHook(shmup::HookAt(kContinueStep3), "vfive: a continue, the ship", ContinueStep3);
    AddHook(shmup::HookAt(kContinueStep4), "vfive: a continue, the ship back", ContinueStep4);
}

} // namespace spelunk::vfive
