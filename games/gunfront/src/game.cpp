// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Gun Frontier: the game's own features (free play and the training features, from its facts: runtime/shmup.h).
#include "../../../runtime/native68k.h"
#include "../../../runtime/shmup.h"
#include "gunfront.h"
#include "japhei.h"

namespace spelunk {

namespace {
    int Word(const Board &board, uint32_t address) {
        const uint8_t *p = &board.ram[address & 0xFFFF];
        return (p[0] << 8) | p[1];
    }
    int Signed(const Board &board, uint32_t address) {
        return static_cast<int16_t>(Word(board, address));
    }
    void Put(Board &board, uint32_t address, int value) {
        board.ram[address & 0xFFFF] = static_cast<uint8_t>(value >> 8);
        board.ram[(address + 1) & 0xFFFF] = static_cast<uint8_t>(value);
    }
    bool Playing(const Board &board) {
        using namespace gunfront;
        return board.ram[kPlayers & 0xFFFF] != 0 && !(board.ram[kDoing & 0xFFFF] & kAttract);
    }
    bool BossOn(const Board &board) {
        using namespace gunfront;
        const int stage = Word(board, kStage);
        return (board.ram[kStageIsAt & 0xFFFF] & kBossOn) || (stage == 3 && Word(board, kDistance) >= kBattleship) ||
               stage == kStages;
    }

    // Out of harm: what touched the ship is forgotten as the game goes to look at it
    Board *g_board = nullptr;
    bool g_outOfHarm = false;
    bool ForgetHit(M68K &c) {
        if (g_outOfHarm) {
            Put(*g_board, c.a[1] + 4, 0);
        }
        return false; // (the game's own code goes on)
    }

    // The boxes the game's hit test uses, read as it reads them
    void HitBoxes(const Board &board, std::vector<HitBox> &out) {
        using namespace gunfront;
        if (board.ram[kPlayers & 0xFFFF] == 0) {
            return; // (nobody in the game: the records keep what was last there while a continue is offered)
        }
        const int view = Signed(board, kView);
        // (an edge itself touches between two boxes, and does not between a box and the ship's or a bullet's place)
        auto boxes = [&](uint32_t first, uint32_t count, HitBox::Kind kind, int edge, bool needsPower) {
            for (uint32_t at = first; at < first + count * kBoxSize; at += kBoxSize) {
                if (Signed(board, at) <= 0 || (needsPower && Word(board, at + 2) == 0)) {
                    continue;
                }
                const int x = Signed(board, at + 8), y = Signed(board, at + 10) - view;
                const int dx = Signed(board, at + 12), dy = Signed(board, at + 14);
                out.push_back({static_cast<float>(x - dx + 1 - edge), static_cast<float>(y - dy + 1 - edge),
                               static_cast<float>(x + dx + edge), static_cast<float>(y + dy + edge), kind});
            }
        };
        boxes(kGroundBoxes, kGroundBoxCount, HitBox::Ground, 1, false);
        boxes(kEnemyBoxes, kEnemyBoxCount, HitBox::Body, 0, false);
        boxes(kTouchBoxes, kTouchBoxCount, HitBox::Body, 0, true);
        boxes(kShotBoxes, kShotBoxCount, HitBox::Shot, 1, false);
        if (!(board.ram[kBombOff & 0xFFFF] & 0x80)) {
            boxes(kBombBoxes, kBombBoxCount, HitBox::Shot, 1, false);
        }
        boxes(kBulletBoxes, kBulletBoxCount, HitBox::Bullet, 0, false);
        boxes(kShipBoxes, kShipBoxCount, HitBox::Ship, 1, false);
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        using namespace gunfront;
        shmup::Facts f;
        for (int n = 1; n <= kStages; n++) {
            f.stages.push_back("Stage " + std::to_string(n));
        }
        f.newGame = shmup::HookAt(kNewGame);
        f.stageWord = kStage;
        f.beginStage = shmup::HookAt(kStageBegins);
        f.newGameStage = [](M68K &, Board &board, int stage) {
            // (the stage, and the least rank the game gives it: what beating the stages before would have left)
            Put(board, kStage, stage + 1);
            const int least = board.Fetch16(kRankByStage + static_cast<uint32_t>(stage + 1) * 2);
            Put(board, kRankLeast, least);
            if (Signed(board, kRank) < static_cast<int16_t>(least)) {
                Put(board, kRank, least);
            }
        };
        f.ships = kShips;
        f.bombs = kBombs;
        f.bombsHeld = 1; // (one whole bomb: a game begins with parts of one)
        f.safeSwitch = [](Board &, bool on) { g_outOfHarm = on; };
        f.bossOn = BossOn;
        f.hitBoxes = HitBoxes;
        f.hitKinds |= 1u << HitBox::Ground | 1u << HitBox::Shot;
        Game g = shmup::MakeGame(kCredits, f);
        // Japhei's options, after the game's own
        static const size_t japheis = g.features.size();
        const std::vector<recomp::FeatureInfo> options = JapheisFeatures();
        g.features.insert(g.features.end(), options.begin(), options.end());
        for (const recomp::FeatureInfo &option : options) {
            g.easier.push_back(option.name);
        }
        static void (*const before)(Board &, const std::vector<int> &) = g.beforeFrame;
        g.beforeFrame = [](Board &board, const std::vector<int> &values) {
            before(board, values);
            JapheisFrame(board, &values[japheis]);
        };
        static void (*const install)(Board &) = g.start;
        g.start = [](Board &board) {
            install(board);
            g_board = &board;
            AddHook(shmup::HookAt(kShipHitTaken), "gunfront: a hit", ForgetHit);
            AddHook(shmup::HookAt(kDuelHitTaken), "gunfront: a hit in the duel", ForgetHit);
            InstallJapheis(board);
        };
        g.playing = [](Board &board) { return Playing(board); };
        g.score = [](const Board &board) {
            return Playing(board) ? static_cast<long long>(Word(board, kScore)) << 16 | Word(board, kScore + 2) : -1LL;
        };
        g.stage = [](const Board &board) {
            const int stage = Word(board, kStage);
            return Playing(board) && stage >= 1 && stage <= kStages ? stage - 1 : -1;
        };
        return g;
    }();
    return game;
}

} // namespace spelunk
