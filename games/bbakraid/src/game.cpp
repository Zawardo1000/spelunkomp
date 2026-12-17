// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Battle Bakraid: the game's own features (free play and the training features, from its facts: runtime/shmup.h).
#include "../../../runtime/batrider_boxes.h"
#include "../../../runtime/native68k.h"
#include "../../../runtime/shmup.h"
#include "bbakraid.h"

namespace spelunk {

namespace {
    Board *g_board = nullptr;
    bool g_endlessTeam = false;
    size_t g_endlessAt = 0, g_harmAt = 0;
    bool g_wasOutOfHarm = false;

    void HitBoxes(const Board &board, std::vector<HitBox> &out) {
        using namespace bbakraid;
        static const batrider_boxes::Places places{kView, kPlayer1, kShipAlong, kShipAcross, kShipBoxes, kShipLook1, kShipLook2,
                                                   kEnemies, kEnemyCount, kEnemySize, kBullets, kBulletCount, kBulletSize,
                                                   {{kShots, 0x4E, 16, kShotsOut, false},
                                                    {kMoreShots, 0x4E, 20, kMoreShotsOut, false},
                                                    {kOtherShots, 0x4E, 20, kOtherShotsOut, false},
                                                    {kSmallShots, 0x2C, 64, kSmallShotsOut, true}}};
        batrider_boxes::HitBoxes(board, places, out);
    }

    // (the team flies again: where the pilot just lost was the last left, every other pilot is back, the first of them
    // flown next; a team of one flies its pilot again)
    bool PilotLost(M68K &c) {
        using namespace bbakraid;
        if (!g_endlessTeam || !g_board) {
            return false;
        }
        Board &b = *g_board;
        const uint32_t team = kPlayer1 + kTeam, lost = c.a[0] & 0xFFFF, count = b.ram[kTeamLast & 0xFFFF] + 1u;
        for (uint32_t i = 0; i < count && i < kTeamPlaces; i++) {
            const uint32_t at = (team + i * 2) & 0xFFFF;
            if (at != lost && !(b.ram[at + 1] & 1)) {
                return false; // (another pilot is left: the game's own way)
            }
        }
        for (uint32_t i = 0; i < count && i < kTeamPlaces; i++) {
            const uint32_t at = (team + i * 2) & 0xFFFF;
            if (at != lost || count == 1) {
                b.ram[at + 1] &= 0xFE;
            }
        }
        return false;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        shmup::Facts f;
        // (a coin as the board sees one at Start)
        f.coinAtStart = true;
        f.stages = {"Forest", "Desert", "Cloud", "Naval", "Sea Side", "Valley", "Railroad", "Empire"};
        f.newGame = shmup::HookAt(bbakraid::kMapCommand);
        f.stageWord = bbakraid::kRound - 1;
        f.firstStageByte = bbakraid::kRound;
        f.beginStage = shmup::HookAt(bbakraid::kStageBegins);
        f.newGameStage = [](M68K &cpu, Board &board, int stage) {
            using namespace bbakraid;
            if (stage <= 0 || stage >= kStages || cpu.a[5] != kStageScript[0] + 2 || (board.ram[kDemo & 0xFFFF] & 0x80)) {
                return;
            }
            cpu.a[5] = kStageScript[stage] + 2;
            board.ram[kRound & 0xFFFF] = static_cast<uint8_t>(stage);
        };
        f.bombs = bbakraid::kBombs;
        f.bombsHeld = 3;
        f.safeFrames = bbakraid::kInvulnerable;
        f.safeFramesHeld = 0xFF;
        f.safeFramesBytes = 1;
        f.bossOn = [](const Board &board) {
            return batrider_boxes::NameIsNotTheStages(board, bbakraid::kNameShown, bbakraid::kNames, bbakraid::kMap);
        };
        f.hitBoxes = HitBoxes;
        f.hitKinds |= 1u << HitBox::Ground | 1u << HitBox::Shot;
        Game g = shmup::MakeGame(bbakraid::kCredits, f);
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
                board.ram[bbakraid::kInvulnerable & 0xFFFF] = board.ram[bbakraid::kSwitches3 & 0xFFFF] & 0x10 ? 0xFF : 0;
            }
            g_wasOutOfHarm = outOfHarm;
        };
        static void (*const install)(Board &) = g.start;
        g.start = [](Board &board) {
            install(board);
            g_board = &board;
            AddHook(shmup::HookAt(bbakraid::kPilotLost), "bbakraid: a pilot lost", PilotLost);
        };
        return g;
    }();
    return game;
}

} // namespace spelunk
