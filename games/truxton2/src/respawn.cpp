// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Japhei, Tommy McLeroy. Part of spelunkomp.
// Truxton II, Respawn in place: a ship lost, or a game continued, without going back to the last checkpoint. By
// Japhei, who made it for their own port of the game (its idea, the places in the program and what a continue leaves on
// the screen are theirs); here as hooks of this toolkit's.
//
// The game already has it, for two players: while the other flies on, a ship lost is given back where it was lost and
// nothing stops. One player alone (or the last of the two) sends the game's state to the restart from the checkpoint
// (0C in 4(a5)) instead. So:
//   - a ship lost with ships left always takes the two players' way (0231CA on: player 1's half, then player 2's);
//   - a continue, which only ever restarts (both are out), brings the ship back by that same way, takes what the
//     countdown wrote off the screen (the restart would have cleared all of it) and plays the stage's tune again.
// The attract show's demonstration is left as the board has it. Nothing is kept outside the board's own memory, so
// rewind, save states, run-ahead and online play need nothing of it.
#include "../../../runtime/native68k.h"
#include "../../../runtime/shmup.h"
#include "respawn.h"
#include "truxton2.h"

namespace spelunk::truxton2 {

namespace {
    bool g_on = false;

    uint8_t State(M68K &c) {
        return static_cast<uint8_t>(native::R8(c, kGameState));
    }
    bool InPlay(M68K &c) {
        return g_on && !(State(c) & kStateAttract);
    }
    // (in the program's own terms: a column is 80 bytes on, a row 2 back, from the top left)
    void EraseText(M68K &c, uint32_t at, uint32_t rows, uint32_t columns) {
        for (uint32_t row = 0; row < rows; row++) {
            for (uint32_t column = 0; column < columns; column++) {
                native::W16(c, at - row * 2 + column * 0x80, kBlankText);
            }
        }
    }
    // What the countdown drew, and what it asked for that is not drawn yet
    void EraseCountdown(M68K &c) {
        EraseText(c, kContinueText, 3, 15);
        EraseText(c, kDigitText, 3, 2);
        EraseText(c, kCreditText, 1, 8);
        // The blocks of text waiting to be drawn: CONTINUE? and the digit become erasures (one taken out would hide
        // those after it: the game stops at the first that is empty)
        for (uint32_t i = 0; i < kBlockQueueCount; i++) {
            const uint32_t entry = kBlockQueue + i * kBlockQueueSize, at = native::R32(c, entry + 8);
            if (native::R16(c, entry) == kBlockDraw && (at == kContinueText || at == kDigitText)) {
                native::W16(c, entry, kBlockFill);
                native::W16(c, entry + 6, kBlankText);
            }
        }
        // The lines of text waiting: CREDIT taken out and those after it moved up, for the same reason
        uint32_t to = kLineQueue;
        for (uint32_t i = 0; i < kLineQueueCount; i++) {
            const uint32_t line = native::R32(c, kLineQueue + i * 4);
            if (line != kCreditLine) {
                native::W32(c, to, line);
                to += 4;
            }
        }
        for (; to < kLineQueue + kLineQueueCount * 4; to += 4) {
            native::W32(c, to, 0);
        }
        native::W16(c, kCreditDigitWanted, 0);
    }

    bool Player1Lost(M68K &c) {
        if (!InPlay(c)) {
            return false;
        }
        c.pc = kPlayer1Back;
        return true;
    }
    bool Player2Lost(M68K &c) {
        if (!InPlay(c)) {
            return false;
        }
        c.pc = kPlayer2Back;
        return true;
    }
    // Start taken in the countdown: the credit is spent, the player's score, ships and bombs are a new game's, and the
    // player is no longer marked out
    bool Continued(M68K &c) {
        if (!InPlay(c)) {
            return false;
        }
        EraseCountdown(c);
        const bool player2 = State(c) & kStatePlayer1Out;
        native::W16(c, player2 ? kScore2Wanted : kScore1Wanted, 1); // (0 again, as when a player joins)
        // The ship by the two players' way, whose end goes on past the restart: the sounds stopped, then a tune
        c.Push32(kContinueTune);
        c.Push32(kStopSounds);
        c.pc = player2 ? kPlayer2Back : kPlayer1Back;
        return true;
    }
    // The tune a restart begins with: the stage's in place of it, by the scroll, as the stage's setup finds it (0007F6)
    bool ContinueTune(M68K &c) {
        if (!InPlay(c)) {
            return false;
        }
        const uint32_t row = (native::R32(c, kScroll) >> 10) & 0xFFFF;
        uint32_t entry = kTunes;
        while (native::R16(c, entry) <= row) {
            entry += 4; // (the last is FFFF; the scroll never comes to it)
        }
        native::Set16(c.d[0], native::R16(c, entry - 2));
        c.pc = kPlayContinueTune;
        return true;
    }
    // Back from the countdown: a game continued has nothing to clear (a countdown run out has: the game is over)
    bool CountdownDone(M68K &c) {
        const uint8_t state = State(c);
        if (!InPlay(c) || (state & kStateCountdown) || (state & kStateBothOut) == kStateBothOut) {
            return false;
        }
        Return(c);
        return true;
    }
} // namespace

recomp::FeatureInfo RespawnFeature() {
    return {"respawn_in_place", spelunk::kModsPage, "Respawn in place",
            "A ship lost is replaced where it was lost and the stage goes on, bosses and all, as Batsugun has it and as this "
            "game itself has it for two players; a continue too. Off: as the board, back to the last checkpoint. By Japhei.",
            0, {}};
}

void SetRespawn(bool on) {
    g_on = on;
}

void InstallRespawn() {
    AddHook(shmup::HookAt(kPlayer1Alone), "truxton2: player 1's ship lost", Player1Lost);
    AddHook(shmup::HookAt(kPlayer2Alone), "truxton2: player 2's ship lost", Player2Lost);
    AddHook(shmup::HookAt(kContinueTaken), "truxton2: a continue", Continued);
    AddHook(shmup::HookAt(kContinueTune), "truxton2: a continue's tune", ContinueTune);
    AddHook(shmup::HookAt(kCountdownDone), "truxton2: the countdown done", CountdownDone);
}

} // namespace spelunk::truxton2
