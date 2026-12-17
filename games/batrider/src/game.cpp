// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Armed Police Batrider: the game's own features (free play and the training features, from its facts: runtime/shmup.h).
#include "../../../runtime/native68k.h"
#include "../../../runtime/shmup.h"
#include "batrider.h"

namespace spelunk {

namespace {
    Board *g_board = nullptr;
    bool g_endlessTeam = false;
    size_t g_endlessAt = 0, g_harmAt = 0;
    bool g_wasOutOfHarm = false;

    // (the team goes round again: every pilot back, the first flown next, where the last was lost)
    bool PilotLost(M68K &c) {
        using namespace batrider;
        if (!g_endlessTeam || !g_board || c.d[7] != 0) {
            return false;
        }
        Board &b = *g_board;
        const uint32_t team = kPlayer1 + kTeam, count = b.ram[kTeamLast & 0xFFFF] + 1u;
        for (uint32_t i = 0; i < count && i < 8; i++) {
            b.ram[(team + i * 2 + 1) & 0xFFFF] &= 0xFE;
        }
        c.d[7] = 1;
        c.a[0] = team - 2; // (the next pilot, at 2(a0), is the first)
        return false;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        shmup::Facts f;
        // (a coin as the board sees one at Start)
        f.coinAtStart = true;
        f.bombs = batrider::kBombs;
        f.bombsHeld = 3;
        f.safeFrames = batrider::kInvulnerable;
        f.safeFramesHeld = 0xFF;
        f.safeFramesBytes = 1;
        Game g = shmup::MakeGame(batrider::kCredits, f);
        for (size_t i = 0; i < g.features.size(); i++) {
            if (std::string(g.features[i].name) == "out_of_harm") {
                g_harmAt = i;
            }
        }
        // (the game's lives are its team's pilots: not a count the shared feature can keep)
        g_endlessAt = g.features.size();
        g.features.push_back({"endless_ships", kTrainingPage, "Ships never run out",
                              "A pilot lost is not counted to the end: after the team's last, the whole team flies again, and the game "
                              "never ends for want of a ship.",
                              0, {}});
        static void (*const shared)(Board &, const std::vector<int> &) = g.beforeFrame;
        g.beforeFrame = [](Board &board, const std::vector<int> &values) {
            shared(board, values);
            g_endlessTeam = values[g_endlessAt] != 0;
            // (out of harm turned off: the switch's own setting again)
            const bool outOfHarm = values[g_harmAt] != 0;
            if (g_wasOutOfHarm && !outOfHarm && board.frame >= 1200) {
                board.ram[batrider::kInvulnerable & 0xFFFF] = board.ram[batrider::kSwitches3 & 0xFFFF] & 0x10 ? 0xFF : 0;
            }
            g_wasOutOfHarm = outOfHarm;
        };
        static void (*const install)(Board &) = g.start;
        g.start = [](Board &board) {
            install(board);
            g_board = &board;
            AddHook(shmup::HookAt(batrider::kPilotLost), "batrider: a pilot lost", PilotLost);
        };
        return g;
    }();
    return game;
}

} // namespace spelunk
