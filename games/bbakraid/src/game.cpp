// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Battle Bakraid: the game's own features (free play and the training features, from its facts: runtime/shmup.h).
#include "../../../runtime/as_player.h"
#include "../../../runtime/batrider_boxes.h"
#include "../../../runtime/batrider_touch.h"
#include "../../../runtime/native68k.h"
#include "../../../runtime/shmup.h"
#include "bbakraid.h"

namespace spelunk {

namespace {
    Board *g_board = nullptr;
    bool g_endlessTeam = false;
    size_t g_endlessAt = 0, g_harmAt = 0;
    bool g_wasOutOfHarm = false;

    const batrider_boxes::Places &ThePlaces() {
        using namespace bbakraid;
        static const batrider_boxes::Places places{kView, kPlayer1, kShipAlong, kShipAcross, kShipBoxes, kShipLook1, kShipLook2,
                                                   kEnemies, kEnemyCount, kEnemySize, kBullets, kBulletCount, kBulletSize,
                                                   {{kShots, 0x4E, 16, kShotsOut, false},
                                                    {kMoreShots, 0x4E, 20, kMoreShotsOut, false},
                                                    {kOtherShots, 0x4E, 20, kOtherShotsOut, false},
                                                    {kSmallShots, 0x2C, 64, kSmallShotsOut, true}}};
        return places;
    }

    void HitBoxes(const Board &board, std::vector<HitBox> &out) {
        batrider_boxes::HitBoxes(board, ThePlaces(), out);
    }

    // Touch movement 1:1 (runtime/batrider_touch.h)
    bool InStage(const Board &board) {
        using namespace bbakraid;
        return board.ram[kRound & 0xFFFF] != 0 && !(board.ram[kDemo & 0xFFFF] & 0x80);
    }
    const batrider_boxes::TouchPlaces kTouch{bbakraid::kPlayer2, InStage};
    bool ShipAt(const Board &board, float &x, float &y) {
        return batrider_boxes::TouchShipAt(board, ThePlaces(), kTouch, x, y);
    }
    bool MoveShip(Board &board, float &x, float &y, bool put) {
        return batrider_boxes::TouchMoveShip(board, ThePlaces(), kTouch, x, y, put);
    }
    bool StepNext(M68K &cpu) {
        const uint32_t record = cpu.a[6] & 0xFFFFFF;
        const AsPlayer asked(*g_board, record == bbakraid::kPlayer2);
        batrider_boxes::TouchStep(*g_board, ThePlaces(), kTouch, record == bbakraid::kPlayer2 ? bbakraid::kPlayer1 : record);
        return false;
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
        // (the score by stage: while kRound is a stage of the eight and kDemo's bit 7 is clear, a player's game; the
        // attract show's demonstration has it set)
        static constexpr auto playing = [](const Board &board) {
            const uint8_t round = board.ram[bbakraid::kRound & 0xFFFF];
            return !(board.ram[bbakraid::kDemo & 0xFFFF] & 0x80) && round >= 1 && round <= bbakraid::kStages;
        };
        g.score = [](const Board &board) -> long long {
            const uint8_t *r = &board.ram[bbakraid::kScore1 & 0xFFFF];
            return playing(board) ? static_cast<long long>(static_cast<uint32_t>(r[0] << 24 | r[1] << 16 | r[2] << 8 | r[3])) : -1;
        };
        g.stage = [](const Board &board) { return playing(board) ? board.ram[bbakraid::kRound & 0xFFFF] - 1 : -1; };
        // (Side art's Follow the stage: the map's picture, the course choosing which map a round plays)
        g.stagePicture = [](const Board &board) {
            const uint8_t map = board.ram[bbakraid::kMap & 0xFFFF];
            return map >= 1 && map <= bbakraid::kStages ? map - 1 : -1;
        };
        // (by round: the maps after the second come in an order of the player's choosing, so a round's name is not its map's)
        g.stageNames = {"Stage 1", "Stage 2", "Stage 3", "Stage 4", "Stage 5", "Stage 6", "Stage 7", "Stage 8"};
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
            AddHook(shmup::HookAt(bbakraid::kStepNext), "bbakraid: a ship's step", StepNext);
        };
        g.moveShip = MoveShip;
        g.playersOwn = {{bbakraid::kPlayer1, bbakraid::kPlayer2, bbakraid::kPlayer2 - bbakraid::kPlayer1}};
        g.shipAt = ShipAt;
        g.shipKept = batrider_boxes::TouchKept;
        return g;
    }();
    return game;
}

} // namespace spelunk
