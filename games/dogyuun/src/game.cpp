// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Dogyuun: the game's own features (free play and the training features, from its facts: runtime/shmup.h).
#include "../../../runtime/touch_both.h"
#include "../../../runtime/native68k.h"
#include "../../../runtime/shmup.h"
#include "../../../runtime/toaplan_touch.h"
#include "dogyuun.h"
#include "respawn.h"

#include <array>

namespace spelunk {

namespace {
    bool g_outOfHarm = false;

    uint16_t Word(const Board &board, uint32_t address) {
        const uint32_t at = address & 0x3FFF;
        return static_cast<uint16_t>((board.ram[at] << 8) | board.ram[at + 1]);
    }
    uint32_t Long(const Board &board, uint32_t address) {
        return (static_cast<uint32_t>(Word(board, address)) << 16) | Word(board, address + 2);
    }
    void Box(const Board &board, uint32_t record, HitBox::Kind kind, std::vector<HitBox> &out) {
        // As 0046B0 compares them: coordinates at +0x26/+0x28 (1/128th pixel, shifted by +0x3000 to stay unsigned),
        // half-extents +0x04 (x+), +0x06 (x-), +0x08 (y+), +0x0A (y-).
        const int32_t x = static_cast<int32_t>(static_cast<uint16_t>(Word(board, record + 0x26) + 0x3000)) - 0x3000;
        const int32_t y = static_cast<int32_t>(static_cast<uint16_t>(Word(board, record + 0x28) + 0x3000)) - 0x3000;
        const int32_t xPlus = Word(board, record + 0x04), xMinus = Word(board, record + 0x06);
        const int32_t yPlus = Word(board, record + 0x08), yMinus = Word(board, record + 0x0A);
        const float x0 = static_cast<float>(x - xMinus) / 128.0f;
        const float x1 = static_cast<float>(x + xPlus) / 128.0f;
        const float y0 = static_cast<float>(y - yMinus) / 128.0f;
        const float y1 = static_cast<float>(y + yPlus) / 128.0f;
        if (x0 < x1 && y0 < y1 && x1 > 0.0f && y1 > 0.0f && x0 < 320.0f && y0 < 240.0f) {
            out.push_back({x0, y0, x1, y1, kind});
        }
    }
    // Touch movement 1:1 (runtime/toaplan_touch.h)
    bool Steered(const Board &board) {
        using namespace dogyuun;
        const uint32_t flags = Long(board, kShipsRec);
        return (flags & 0x80000000u) && !(flags & 0x4000C000u) && Word(board, kShipsRec + kShipFrames) >= kShipFlownIn &&
               !(board.ram[kGameState & 0x3FFF] & 0x80);
    }
    int AlongLeast(const Board &board) {
        using namespace dogyuun;
        return (board.ram[kShipsRec & 0x3FFF] & 0x08) ? kShipAlongLeastHeld : 0;
    }
    const toaplan_touch::Ship kTouchShip{dogyuun::kShipsRec, 0x3FFF, dogyuun::kShipAlong, dogyuun::kShipAcross,
                                         {dogyuun::kShipAlongEdges[0], dogyuun::kShipAlongEdges[1]},
                                         {dogyuun::kShipAcrossEdges[0], dogyuun::kShipAcrossEdges[1]}, Steered, AlongLeast};
    bool ShipAt(const Board &board, float &x, float &y) {
        return toaplan_touch::ShipAt(board, kTouchShip, x, y);
    }
    TouchAsked<std::array<float, 2>> g_to;
    bool MoveShip(Board &board, float &x, float &y, bool put) {
        const bool may = toaplan_touch::MoveShip(board, kTouchShip, x, y, put);
        if (may) {
            g_to.Ask({x, y}, board.frame); // (the view moves before the step: the last place asked, which is the one put)
        }
        return may;
    }
    Board *g_board = nullptr;
    void ShipsShifted(Board &board) {
        if (board.ram[dogyuun::kOnePlayer & 0x3FFF] & dogyuun::kOnePlayerBit) {
            return;
        }
        PutOnceMoved(board, g_to, [&board](std::array<float, 2> at) {
            toaplan_touch::MoveShip(board, kTouchShip, at[0], at[1], true);
        });
    }

    void HitBoxes(const Board &board, std::vector<HitBox> &out) {
        using namespace dogyuun;
        // Player ships (0043AA)
        for (uint32_t i = 0; i < kShipCount; i++) {
            const uint32_t at = kShipsRec + i * kShipSize;
            const uint32_t flags = Long(board, at);
            if ((flags & 0x80000000u) && !(flags & 0x4000C000u)) {
                Box(board, at, HitBox::Ship, out);
            }
        }
        // Enemy bullets (0043B8)
        for (uint32_t i = 0; i < kBulletCount; i++) {
            const uint32_t at = kBulletsRec + i * kBulletSize;
            const uint32_t flags = Long(board, at);
            if ((flags & 0x80000000u) && !(flags & 0x4000C000u)) {
                Box(board, at, HitBox::Bullet, out);
            }
        }
        // Air and ground enemies (0044B0, 004614)
        for (uint32_t i = 0; i < kEnemyCount; i++) {
            const uint32_t at = kEnemiesRec + i * kEnemySize;
            const uint32_t flags = Long(board, at);
            if (!(flags & 0x80000000u)) {
                continue;
            }
            if (!(flags & 0x4040D000u)) {
                Box(board, at, HitBox::Body, out);
            } else if (!(flags & 0x40004400u)) {
                Box(board, at, HitBox::Ground, out);
            }
        }
        // Large enemies and bosses (00450C, 004624)
        for (uint32_t i = 0; i < kBossCount; i++) {
            const uint32_t at = kBossesRec + i * kBossSize;
            const uint32_t flags = Long(board, at);
            if (!(flags & 0x80000000u)) {
                continue;
            }
            if (!(flags & 0x4000D000u)) {
                Box(board, at, HitBox::Body, out);
            } else if (!(flags & 0x40804000u)) {
                Box(board, at, HitBox::Ground, out);
            }
        }
        // Ground targets (004592)
        for (uint32_t i = 0; i < kGroundCount; i++) {
            const uint32_t at = kGroundRec + i * kGroundSize;
            const uint32_t flags = Long(board, at);
            if ((flags & 0x80000000u) && !(flags & 0x40004400u)) {
                Box(board, at, HitBox::Ground, out);
            }
        }
        // Player shots (004564)
        for (uint32_t i = 0; i < kShotCount; i++) {
            const uint32_t at = kShotsRec + i * kShotSize;
            if (Word(board, at) & 0x8000u) {
                Box(board, at, HitBox::Shot, out);
            }
        }
        // Active bomb (00432A)
        if (Word(board, kBombRec) & 0x8000u) {
            Box(board, kBombRec, HitBox::Shot, out);
        }
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        using namespace dogyuun;
        shmup::Facts f;
        f.coinAtStart = true;
        f.startAgain = 30;
        f.stages = {"Stage 1", "Stage 2", "Stage 3", "Stage 4", "Stage 5",
                    "Stage 6", "Stage 7", "Stage 8", "Stage 9", "Stage 10"};
        f.newGame = shmup::HookAt(kNewGame);
        f.stageWord = kStage;
        f.beginStage = shmup::HookAt(kStageBegins);
        f.newGameStage = [](M68K &, Board &board, int stage) {
            if (stage < 0 || stage >= kStages) {
                return;
            }
            const uint32_t cpAt = kCheckpoint & 0x3FFF;
            board.ram[cpAt] = 0;
            board.ram[cpAt + 1] = 0;
            const uint32_t stAt = kStage & 0x3FFF;
            board.ram[stAt] = 0;
            board.ram[stAt + 1] = static_cast<uint8_t>(stage);
        };
        f.bossOn = [](const Board &board) { return Word(board, kMusic) == 0x0002; };
        f.hitBoxes = HitBoxes;
        f.hitTest = shmup::HookAt(kHitTest);
        f.hitKinds |= (1u << HitBox::Ground) | (1u << HitBox::Shot);
        f.ships = kShips;
        f.shipsKept = 3;
        f.bombs = kBombs;
        f.bombsHeld = 0x0C;
        f.safeSwitch = [](Board &, bool on) { g_outOfHarm = on; };
        Game g = shmup::MakeGame(kCredits, f);
        static const size_t respawnAt = g.features.size();
        g.features.push_back(RespawnFeature());
        static void (*const shared)(Board &, const std::vector<int> &) = g.beforeFrame;
        g.beforeFrame = [](Board &board, const std::vector<int> &values) {
            SetRespawn(respawnAt < values.size() && values[respawnAt] != 0);
            shared(board, values);
        };
        // (the score by stage: in a game, its ships played or its continue offer, not the attract show's)
        static constexpr auto playing = [](const Board &board) {
            const uint8_t scene = board.ram[kScene & 0x3FFF];
            return !(board.ram[kGameState & 0x3FFF] & kStateDemo) && (scene == 7 || scene == 4);
        };
        g.score = [](const Board &board) -> long long { return playing(board) ? FromBcd(Long(board, kScore1)) : -1; };
        // (a lost ship goes back to a checkpoint: where it is, for the ghost)
        static constexpr uint32_t kLevelAt = 0x100414; // (how far the level has come, for the ghost: found by Arcade Laoban)
        g.place = [](const Board &board) { return static_cast<int64_t>(Long(board, kLevelAt)); };
        g.stage = [](const Board &board) { return playing(board) && Word(board, kStage) < kStages ? static_cast<int>(Word(board, kStage)) : -1; };
        g.stageNames = f.stages;
        static void (*const install)(Board &) = g.start;
        g.start = [](Board &board) {
            install(board);
            InstallRespawn();
            g_board = &board;
            AddHook(shmup::HookAt(kShipsShifted), "dogyuun: the ships shifted", [](M68K &) {
                ShipsShifted(*g_board);
                return false; // (the game's own code goes on)
            });
            AddHook(shmup::HookAt(kShipHit), "dogyuun: invulnerability", [](M68K &cpu) {
                if (g_outOfHarm && !(cpu.ram[kGameState & 0x3FFF] & 0x80)) {
                    cpu.ram[(cpu.a[6] + 2 - cpu.ramBase) & 0x3FFF] &= ~0x80;
                }
                return false;
            });
        };
        g.moveShip = MoveShip;
        g.shipKept = [](Archive &ar) { ar.Pod(g_to); };
        g.playersOwn = {{dogyuun::kShipsRec, dogyuun::kShipsRec + dogyuun::kShipSize, dogyuun::kShipSize}};
        g.shipAt = ShipAt;
        return g;
    }();
    return game;
}

} // namespace spelunk
