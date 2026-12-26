// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Daioh: the game's own features (free play and the training features, from its facts: runtime/shmup.h).
#include "../../../runtime/native68k.h"
#include "../../../runtime/shmup.h"
#include "daioh.h"
#include "respawn.h"

#include <algorithm>
#include <cmath>
#include <iterator>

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
    bool InGame(const Board &board) {
        using namespace daioh;
        return Word(board, kBegun) && !Word(board, kDemo) && !Word(board, kOver);
    }
    bool Playing(const Board &board) {
        using namespace daioh;
        return InGame(board) && (Signed(board, kShips1) >= 0 || Signed(board, kShips2) >= 0);
    }
    bool BossOn(const Board &board) {
        using namespace daioh;
        return Word(board, kGone) >= kBossAt[Word(board, kStage) % kRound] && !Word(board, kStageWon);
    }

    // Out of harm: what may touch a ship is not tested against them
    bool g_outOfHarm = false;
    bool ShipsTested(M68K &c) {
        if (!g_outOfHarm) {
            return false;
        }
        c.pc = daioh::kShipsTestedEnd;
        return true;
    }

    // The boxes the game's hit test uses, as it left them
    void HitBoxes(const Board &board, std::vector<HitBox> &out) {
        using namespace daioh;
        auto has = [](const auto &kinds, uint8_t kind) { return std::find(std::begin(kinds), std::end(kinds), kind) != std::end(kinds); };
        auto box = [&](uint32_t at, HitBox::Kind kind) {
            out.push_back({static_cast<float>(Signed(board, at + 0x3E)), static_cast<float>(kAcross - Signed(board, at + 0x38)),
                           static_cast<float>(Signed(board, at + 0x3C) + 1), static_cast<float>(kAcross - Signed(board, at + 0x3A) + 1), kind});
        };
        for (uint32_t at = kEnemies; at < kEnemies + kEnemyCount * kRecordSize; at += kRecordSize) {
            const uint8_t kind = board.ram[at & 0xFFFF];
            if (kind && kind < 0xC0 && !(board.ram[(at + 7) & 0xFFFF] & 15)) {
                if (has(kBodyKinds, kind)) {
                    box(at, HitBox::Body);
                } else if (Word(board, at + 0x14)) {
                    box(at, HitBox::Ground);
                }
            }
        }
        for (const uint32_t shots : {kShots1, kShots2}) {
            for (uint32_t at = shots; at < shots + kShotCount * kRecordSize; at += kRecordSize) {
                const uint8_t kind = board.ram[at & 0xFFFF];
                if (kind && kind < 0xC0 && Word(board, at + 0x14)) {
                    box(at, HitBox::Shot);
                }
            }
        }
        for (uint32_t at = kLetGo; at < kLetGo + kLetGoCount * kRecordSize; at += kRecordSize) {
            if (has(kBulletKinds, board.ram[at & 0xFFFF])) {
                box(at, HitBox::Bullet);
            }
        }
        for (const uint32_t ship : {kShip1, kShip2}) {
            if (board.ram[ship & 0xFFFF] == kShipFlown) {
                box(ship, HitBox::Ship);
            }
        }
    }

    // Touch movement 1:1: the ship's place across the stage (its place in the picture less the view's) and up it
    bool Steered(const Board &board) {
        using namespace daioh;
        return InGame(board) && Signed(board, kShips1) >= 0 && board.ram[kShip1 & 0xFFFF] == kShipFlown && Word(board, kShip1 + 0x14) &&
               !Word(board, kFlownIn);
    }
    bool ShipAt(const Board &board, float &x, float &y) {
        using namespace daioh;
        if (!Steered(board)) {
            return false;
        }
        x = static_cast<float>(Signed(board, kShip1 + 0xC) + Word(board, kShip1 + 0xE) / 65536.0);
        y = static_cast<float>(kAcross - (Signed(board, kShip1 + 8) + Word(board, kShip1 + 0xA) / 65536.0 + Signed(board, kView)));
        return true;
    }
    bool MoveShip(Board &board, float &x, float &y, bool put) {
        using namespace daioh;
        if (!Steered(board)) {
            return false;
        }
        x = std::clamp(x, float(kUpEdges[0]), float(kUpEdges[1]));
        y = std::clamp(y, float(kAcross - kAcrossEdges[1]), float(kAcross - kAcrossEdges[0]));
        if (put) {
            const int32_t up = static_cast<int32_t>(std::lround(x * 65536.0));
            const int32_t across = static_cast<int32_t>(std::lround((kAcross - static_cast<double>(y) - Signed(board, kView)) * 65536.0));
            Put(board, kShip1 + 0xC, up >> 16);
            Put(board, kShip1 + 0xE, up);
            Put(board, kShip1 + 8, across >> 16);
            Put(board, kShip1 + 0xA, across);
        }
        return true;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        using namespace daioh;
        shmup::Facts f;
        for (int n = 1; n <= kStages; n++) {
            f.stages.push_back("Stage " + std::to_string(n));
        }
        f.newGame = shmup::HookAt(kNewGame);
        f.coinAtStart = true; // (the attract show looks for the coin itself, and takes a while over its title)
        f.startAgain = 30;
        f.stageWord = kStage;
        f.beginStage = shmup::HookAt(kStageBegins);
        f.newGameStage = [](M68K &, Board &board, int stage) { Put(board, kStage, stage); };
        f.ships = kShips1 + 1;
        f.bombs = kBombs1 + 1;
        f.safeSwitch = [](Board &, bool on) { g_outOfHarm = on; };
        f.bossOn = BossOn;
        f.hitBoxes = HitBoxes;
        f.hitKinds |= 1u << HitBox::Ground | 1u << HitBox::Shot;
        Game g = shmup::MakeGame(kCredits, f);
        // Japhei's option, after the game's own
        static const size_t respawnAt = g.features.size();
        g.features.push_back(RespawnFeature());
        static void (*const shared)(Board &, const std::vector<int> &) = g.beforeFrame;
        g.beforeFrame = [](Board &board, const std::vector<int> &values) {
            SetRespawn(respawnAt < values.size() && values[respawnAt] != 0);
            shared(board, values);
        };
        g.easier.push_back("respawn_in_place");
        static void (*const install)(Board &) = g.start;
        g.start = [](Board &board) {
            install(board);
            AddHook(shmup::HookAt(kShipsTested), "daioh: the ships tested", ShipsTested);
            InstallRespawn();
        };
        g.moveShip = MoveShip;
        g.shipAt = ShipAt;
        g.playing = [](Board &board) { return Playing(board); };
        g.score = [](const Board &board) {
            return Playing(board) ? static_cast<long long>(Word(board, kScore1)) << 16 | Word(board, kScore1 + 2) : -1LL;
        };
        g.stageNames = f.stages;
        g.stage = [](const Board &board) {
            const int stage = Word(board, kStage);
            return Playing(board) && stage < kStages ? stage : -1;
        };
        return g;
    }();
    return game;
}

} // namespace spelunk
