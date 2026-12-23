// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Japhei (Gun Frontier PC, its options), and Tommy McLeroy. Part of spelunkomp.
// Japhei's options for Gun Frontier, from their Gun Frontier PC: respawn in place, and a stronger ship. The places in the
// program and what each option does there are Japhei's; here they are hooks on spelunkomp's translated code. With an
// option off its hooks change nothing.
#include "japhei.h"

#include "../../../runtime/native68k.h"
#include "../../../runtime/shmup.h"
#include "gunfront.h"

#include <algorithm>

namespace spelunk::gunfront {

namespace {
    // A ship lost: the game goes to its fade and the last checkpoint, or, with a boss on or two players in, puts the new
    // ship in where the stage is (from 01AE34)
    constexpr uint32_t kShipLost = 0x01AE18, kShipInPlace = 0x01AE34;
    // The stage's loop: whether the stage is beaten or everyone out (then its continue screen, 014A0C), and on with it,
    // where a press of Start with a credit joins the game
    constexpr uint32_t kStageLoop = 0x0145F8, kStageGoesOn = 0x014612;
    constexpr uint8_t kStageBeaten = 0x01;
    // SW2 as read, its seventh: 1, a game can be gone on with
    constexpr uint32_t kSwitches2 = 0x100007;
    constexpr uint8_t kContinues = 0x40;
    constexpr uint32_t kContinueFrames = 600; // (how long Start is waited for before the continue screen)
    // A bomb part taken (2 more in its owner's +22), and a coin (1 more in +1A): the record is in A2
    constexpr uint32_t kPartTaken = 0x01C31C, kCoinTaken = 0x01C47E;
    // The carrier blown up: the parts it drops, less one, just put in D4
    constexpr uint32_t kCarrierDrops = 0x05E140;
    // A shot fired, 14 frames to the next just put in the record's +1D; and the place among its shots looked for (four)
    constexpr uint32_t kShotFired = 0x01AA94, kPlaceLookedFor = 0x01AA9A;
    // Enemies tried against a player's shots: the first shot's box in A1, how many less one in D3
    constexpr uint32_t kShotsTried = 0x01CD80;
    // The frame's hit tests are done: each enemy's box has the damage done it at +4
    constexpr uint32_t kTestsDone = 0x01CD16;
    constexpr uint32_t kPlayer2 = 0x107C20;
    constexpr uint32_t kPower = 0x18, kCoins = 0x1A, kParts = 0x22, kReload = 0x1D, kShots = 0x1E;

    bool g_respawn = false, g_rapid = false, g_items = false;
    uint32_t g_damage = 1;
    Board *g_board = nullptr;

    // Player 2's four shots go to player 1 while player 2 is not in the game: their records follow player 1's
    bool EightShots(M68K &c) {
        return g_rapid && (native::R16(c, kPlayer2) & 0x8000);
    }

    bool ShipLost(M68K &c) {
        if (!g_respawn) {
            return false;
        }
        c.pc = kShipInPlace;
        return true;
    }
    bool StageLoop(M68K &c) {
        uint32_t &waited = g_board->featureWords[4];
        if (!g_respawn || native::R8(c, kPlayers) != 0) {
            waited = 0;
            return false;
        }
        if ((native::R8(c, kStageIsAt) & kStageBeaten) || native::R16(c, kStage) >= kStages ||
            !(native::R8(c, kSwitches2) & kContinues) || waited >= kContinueFrames) {
            waited = 0;
            return false;
        }
        waited++;
        c.pc = kStageGoesOn;
        return true;
    }
    bool PartTaken(M68K &c) {
        if (g_items) {
            native::W16(c, c.a[2] + kParts, static_cast<uint16_t>(native::R16(c, c.a[2] + kParts) + 5));
        }
        return false;
    }
    bool CoinTaken(M68K &c) {
        if (g_items) {
            native::W16(c, c.a[2] + kCoins, static_cast<uint16_t>(native::R16(c, c.a[2] + kCoins) + 1));
        }
        return false;
    }
    bool CarrierDrops(M68K &c) {
        if (g_items) {
            native::Set16(c.d[4], 11);
        }
        return false;
    }
    bool ShotFired(M68K &c) {
        if (!g_rapid) {
            return false;
        }
        native::W8(c, c.a[0] + kReload, 7);
        if ((c.a[0] & 0xFFFFFF) != kPlayer1 || !EightShots(c)) {
            return false;
        }
        c.a[1] = native::R32(c, c.a[0] + kShots);
        c.d[1] = 7;
        c.pc = kPlaceLookedFor;
        return true;
    }
    bool ShotsTried(M68K &c) {
        if ((c.a[1] & 0xFFFFFF) == kShotBoxes && EightShots(c)) {
            native::Set16(c.d[3], 7);
        }
        return false;
    }
    bool TestsDone(M68K &c) {
        if (g_damage > 1) {
            const uint32_t lists[][2] = {{kEnemyBoxes, kEnemyBoxCount}, {kGroundBoxes, kGroundBoxCount}};
            for (const auto &list : lists) {
                for (uint32_t at = list[0]; at < list[0] + list[1] * kBoxSize; at += kBoxSize) {
                    if (const uint32_t damage = native::R16(c, at + 4)) {
                        native::W16(c, at + 4, static_cast<uint16_t>(std::min(damage * g_damage, 0x3FFFu)));
                    }
                }
            }
        }
        return false;
    }
} // namespace

std::vector<recomp::FeatureInfo> JapheisFeatures() {
    return {
        {"respawn_in_place", spelunk::kModsPage, "Respawn in place",
         "A ship lost is replaced where the stage is and the stage goes on, as the game has it against a boss or with two "
         "players; after the last ship it goes on for 10 seconds, and Start carries on there. Off: as the board, back to the "
         "last checkpoint. By Japhei.",
         0, {}},
        {"full_power", spelunk::kModsPage, "Full power",
         "The shot is always at its highest level, as after every coin is taken. Off: as the board. By Japhei.", 0, {}},
        {"shot_damage", spelunk::kModsPage, "Damage to enemies",
         "How many times the board's damage your shots and bombs do. By Japhei.", 0,
         {"As the board", "2 times", "3 times", "4 times", "5 times", "6 times", "7 times", "8 times"}},
        {"rapid_shot", spelunk::kModsPage, "Faster shots",
         "Holding the shot fires every 7 frames, not every 14, and one player alone can have 8 shots out, not 4. Off: as the "
         "board. By Japhei.",
         0, {}},
        {"more_items", spelunk::kModsPage, "More from items",
         "A coin counts for two, a bomb part for three and a half, and a carrier drops 12 parts, not 8. Off: as the board. "
         "By Japhei.",
         0, {}},
    };
}

void JapheisFrame(Board &board, const int *values) {
    g_board = &board;
    g_respawn = values[0] != 0;
    g_damage = static_cast<uint32_t>(std::clamp(values[2], 0, 7)) + 1;
    g_rapid = values[3] != 0;
    g_items = values[4] != 0;
    if (values[1] && !(board.ram[kDoing & 0xFFFF] & kAttract)) {
        for (uint32_t player : {kPlayer1, kPlayer2}) {
            uint8_t *record = &board.ram[player & 0xFFFF];
            // (the bit set at a player's record: not in the game)
            if (board.ram[kPlayers & 0xFFFF] != 0 && !(record[0] & 0x80) && record[kPower] == 0 && record[kPower + 1] < 4) {
                record[kPower + 1] = 4;
            }
        }
    }
}

void InstallJapheis(Board &board) {
    g_board = &board;
    AddHook(shmup::HookAt(kShipLost), "gunfront: a ship lost", ShipLost);
    AddHook(shmup::HookAt(kStageLoop), "gunfront: the stage's loop", StageLoop);
    AddHook(shmup::HookAt(kPartTaken), "gunfront: a bomb part taken", PartTaken);
    AddHook(shmup::HookAt(kCoinTaken), "gunfront: a coin taken", CoinTaken);
    AddHook(shmup::HookAt(kCarrierDrops), "gunfront: a carrier's parts", CarrierDrops);
    AddHook(shmup::HookAt(kShotFired), "gunfront: a shot fired", ShotFired);
    AddHook(shmup::HookAt(kShotsTried), "gunfront: shots tried", ShotsTried);
    AddHook(shmup::HookAt(kTestsDone), "gunfront: hit tests done", TestsDone);
}

} // namespace spelunk::gunfront
