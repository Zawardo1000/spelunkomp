// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Armed Police Batrider: the game's own features (free play and the training features, from its facts: runtime/shmup.h).
#include "../../../runtime/batrider_boxes.h"
#include "../../../runtime/batrider_touch.h"
#include "../../../runtime/native68k.h"
#include "../../../runtime/shmup.h"
#include "batrider.h"

#include <iterator>
#include <string>
#include <utility>

namespace spelunk {

namespace {
    Board *g_board = nullptr;
    bool g_endlessTeam = false;
    size_t g_endlessAt = 0, g_harmAt = 0;
    bool g_wasOutOfHarm = false;
    size_t g_regionAt = 0;

    const batrider_boxes::Places &ThePlaces() {
        using namespace batrider;
        static const batrider_boxes::Places places{kView, kPlayer1, kShipAlong, kShipAcross, kShipBoxes, kShipLook1, kShipLook2,
                                                   kEnemies, kEnemyCount, kEnemySize, kBullets, kBulletCount, kBulletSize,
                                                   {{kShots, 0x4E, 24, kShotsOut, false},
                                                    {kMoreShots, 0x4E, 20, kMoreShotsOut, false},
                                                    {kSmallShots, 0x2C, 80, kSmallShotsOut, true}}};
        return places;
    }

    void HitBoxes(const Board &board, std::vector<HitBox> &out) {
        batrider_boxes::HitBoxes(board, ThePlaces(), out);
    }

    // Touch movement 1:1 (runtime/batrider_touch.h)
    bool InStage(const Board &board) {
        using namespace batrider;
        return board.ram[kRound & 0xFFFF] != 0 && !(board.ram[kDemo & 0xFFFF] & 0x80);
    }
    const batrider_boxes::TouchPlaces kTouch{batrider::kPlayer2, InStage};
    bool ShipAt(const Board &board, float &x, float &y) {
        return batrider_boxes::TouchShipAt(board, ThePlaces(), kTouch, x, y);
    }
    bool MoveShip(Board &board, float &x, float &y, bool put) {
        return batrider_boxes::TouchMoveShip(board, ThePlaces(), kTouch, x, y, put);
    }
    bool StepNext(M68K &cpu) {
        batrider_boxes::TouchStep(*g_board, ThePlaces(), kTouch, cpu.a[6]);
        return false;
    }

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
        f.stages = {"Stage 1 (M.City)", "Stage 2 (Airport)", "Stage 3 (Sky High)", "Stage 4 (S.System)",
                    "Stage 5 (High-Way)", "Stage 6 (Z.City)", "Stage 7 (Building)"};
        f.newGame = shmup::HookAt(batrider::kMapCommand);
        f.stageWord = batrider::kRound - 1;
        f.firstStageByte = batrider::kRound;
        f.beginStage = shmup::HookAt(batrider::kStageBegins);
        f.newGameStage = [](M68K &cpu, Board &board, int stage) {
            using namespace batrider;
            if (stage <= 0 || stage >= kStages || cpu.a[5] != kStageScript[0] + 2 || (board.ram[kDemo & 0xFFFF] & 0x80)) {
                return;
            }
            cpu.a[5] = kStageScript[stage] + 2;
            board.ram[kRound & 0xFFFF] = static_cast<uint8_t>(stage);
        };
        f.bombs = batrider::kBombs;
        f.bombsHeld = 3;
        f.safeFrames = batrider::kInvulnerable;
        f.safeFramesHeld = 0xFF;
        f.safeFramesBytes = 1;
        f.bossOn = [](const Board &board) {
            return batrider_boxes::NameIsNotTheStages(board, batrider::kNameShown, batrider::kNames, batrider::kMap);
        };
        f.hitBoxes = HitBoxes;
        f.hitKinds |= 1u << HitBox::Ground | 1u << HitBox::Shot;
        Game g = shmup::MakeGame(batrider::kCredits, f);
        // (the score by stage: while kRound is a stage of the seven and kDemo's bit 7 is clear, a player's game; the
        // attract show's demonstration has it set)
        static constexpr auto playing = [](const Board &board) {
            const uint8_t round = board.ram[batrider::kRound & 0xFFFF];
            return !(board.ram[batrider::kDemo & 0xFFFF] & 0x80) && round >= 1 && round <= batrider::kStages;
        };
        g.score = [](const Board &board) -> long long {
            const uint8_t *r = &board.ram[batrider::kScore1 & 0xFFFF];
            return playing(board) ? static_cast<long long>(static_cast<uint32_t>(r[0] << 24 | r[1] << 16 | r[2] << 8 | r[3])) : -1;
        };
        g.stage = [](const Board &board) { return playing(board) ? board.ram[batrider::kRound & 0xFFFF] - 1 : -1; };
        // (Side art's Follow the stage: the map's picture, the course choosing which map a round plays)
        g.stagePicture = [](const Board &board) {
            const uint8_t map = board.ram[batrider::kMap & 0xFFFF];
            return map >= 1 && map <= batrider::kStages ? map - 1 : -1;
        };
        g.stageNames = f.stages;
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
        g_regionAt = g.features.size();
        recomp::FeatureInfo region{"batrider_region", "Board", "Region",
                                   "The region the game is sold in: its language, its warning and its own differences. As the set is: "
                                   "the USA. Taken as the board starts (and at Reset). Online, the host's.",
                                   recomp::kFeatureOwn, {"As the set is"}};
        for (const char *name : batrider::kRegions) {
            region.choices.push_back(name);
        }
        g.features.push_back(region);
        static void (*const shared)(Board &, const std::vector<int> &) = g.beforeFrame;
        g.beforeFrame = [](Board &board, const std::vector<int> &values) {
            if (board.frame == 0) {
                const int chosen = values[g_regionAt];
                // (the Japanese game reads three of SW3's switches the other way round, 01549E: on, they turn their things on)
                if (chosen == 1) {
                    for (const auto &[name, bit] : {std::pair{"board_guests", 5}, {"board_player_select", 6}, {"board_special_course", 7}}) {
                        const size_t at = FeatureIndex(std::string(name));
                        if (const int v = at < values.size() ? values[at] : 0; v == 1 || v == 2) {
                            board.dips[2] = static_cast<uint16_t>((board.dips[2] & ~(1u << bit)) | (v == 1 ? 1u << bit : 0u));
                        }
                    }
                }
                board.SetRegion(chosen > 0 && chosen <= static_cast<int>(std::size(batrider::kRegions)) ? static_cast<uint8_t>(chosen - 1) : board.setRegion);
            }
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
            AddHook(shmup::HookAt(batrider::kStepNext), "batrider: a ship's step", StepNext);
        };
        g.moveShip = MoveShip;
        g.shipAt = ShipAt;
        g.shipKept = batrider_boxes::TouchKept;
        return g;
    }();
    return game;
}

} // namespace spelunk
