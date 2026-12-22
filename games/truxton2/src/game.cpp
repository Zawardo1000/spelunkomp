// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Truxton II: the game's own features (free play and the training features, from its facts: runtime/shmup.h).
#include "../../../runtime/native68k.h"
#include "../../../runtime/shmup.h"
#include "respawn.h"
#include "truxton2.h"

#include <algorithm>

namespace spelunk {

namespace {
    bool g_outOfHarm = false;

    uint16_t Word(const Board &board, uint32_t address) {
        const uint32_t at = address & 0xFFFF;
        return static_cast<uint16_t>((board.ram[at] << 8) | board.ram[at + 1]);
    }
    uint32_t Long(const Board &board, uint32_t address) {
        return (static_cast<uint32_t>(Word(board, address)) << 16) | Word(board, address + 2);
    }
    void Box(const Board &board, uint32_t record, HitBox::Kind kind, std::vector<HitBox> &out) {
        // As 0258E4 compares them (unsigned 16-bit saturating add/sub in 128ths of a pixel)
        const uint32_t x = Word(board, record + 0x08), y = Word(board, record + 0x0A);
        const uint32_t xPlus = Word(board, record + 0x12), xMinus = Word(board, record + 0x14);
        const uint32_t yPlus = Word(board, record + 0x16), yMinus = Word(board, record + 0x18);
        const float x0 = static_cast<float>(x > xMinus ? x - xMinus : 0u) / 128.0f;
        const float x1 = static_cast<float>(std::min(x + xPlus, 0xFFFFu)) / 128.0f;
        const float y0 = static_cast<float>(y > yMinus ? y - yMinus : 0u) / 128.0f;
        const float y1 = static_cast<float>(std::min(y + yPlus, 0xFFFFu)) / 128.0f;
        if (x0 < x1 && y0 < y1) {
            out.push_back({x0, y0, x1, y1, kind});
        }
    }
    void HitBoxes(const Board &board, std::vector<HitBox> &out) {
        using namespace truxton2;
        for (uint32_t i = 0; i < kShipCount; i++) {
            const uint32_t at = kShipsRec + i * kShipSize;
            if (board.ram[at & 0xFFFF] & 0x10) {
                Box(board, at, HitBox::Ship, out);
            }
        }
        for (uint32_t i = 0; i < kBulletCount; i++) {
            const uint32_t at = kBulletsRec + i * kBulletSize;
            if (board.ram[at & 0xFFFF] & 0x10) {
                Box(board, at, HitBox::Bullet, out);
            }
        }
        for (uint32_t i = 0; i < kEnemyCount; i++) {
            const uint32_t at = kEnemiesRec + i * kEnemySize;
            const uint8_t flags = board.ram[at & 0xFFFF];
            if (flags & 0x20) {
                Box(board, at, HitBox::Body, out);
            } else if (flags & 0x10) {
                Box(board, at, HitBox::Ground, out);
            }
        }
        for (uint32_t i = 0; i < kShotCount; i++) {
            const uint32_t at = kShotsRec + i * kShotSize;
            if (board.ram[at & 0xFFFF] & 0x10) {
                Box(board, at, HitBox::Shot, out);
            }
        }
        for (uint32_t i = 0; i < kBombCount; i++) {
            const uint32_t at = kBombsRec + i * kBombSize;
            if (board.ram[at & 0xFFFF] & 0x10) {
                Box(board, at, HitBox::Shot, out);
            }
        }
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        using namespace truxton2;
        shmup::Facts f;
        f.coinAtStart = true;
        f.startAgain = 30;
        f.stages = {"Stage 1", "Stage 2", "Stage 3", "Stage 4", "Stage 5", "Stage 6"};
        f.newGame = shmup::HookAt(kNewGame);
        f.stageWord = kScroll;
        f.beginStage = shmup::HookAt(kStageBegins);
        f.newGameStage = [](M68K &cpu, Board &board, int stage) {
            if (stage <= 0 || stage >= kStages) {
                return;
            }
            const uint32_t scroll = kStageScrolls[stage];
            const uint32_t at = (cpu.a[5] + 0x0C - cpu.ramBase) & 0xFFFF;
            board.ram[at + 0] = static_cast<uint8_t>(scroll >> 24);
            board.ram[at + 1] = static_cast<uint8_t>(scroll >> 16);
            board.ram[at + 2] = static_cast<uint8_t>(scroll >> 8);
            board.ram[at + 3] = static_cast<uint8_t>(scroll);
        };
        f.bossOn = [](const Board &board) {
            const uint32_t scroll = Long(board, kScroll);
            for (const auto &range : kBossRanges) {
                if (scroll >= range[0] && scroll < range[1]) {
                    return true;
                }
            }
            return false;
        };
        f.hitBoxes = HitBoxes;
        f.hitTest = shmup::HookAt(kHitTest);
        f.hitKinds |= 1u << HitBox::Ground | 1u << HitBox::Shot;
        f.ships = kShips;
        f.shipsKept = 2;
        f.bombs = kBombs;
        f.bombsHeld = 3;
        f.safeSwitch = [](Board &, bool on) { g_outOfHarm = on; };
        Game g = shmup::MakeGame(kCredits, f);
        // (the score by stage: in a game, from its start through the continue's countdown; the attract show's state
        // has 0x80 set, and the board's start leaves it 0)
        static constexpr auto playing = [](const Board &board) {
            const uint8_t state = board.ram[kGameState & 0xFFFF];
            return state != 0 && !(state & kStateAttract);
        };
        g.score = [](const Board &board) -> long long { return playing(board) ? FromBcd(Long(board, kScore1)) * 10 : -1; };
        g.stage = [](const Board &board) {
            if (!playing(board)) {
                return -1;
            }
            const uint32_t scroll = Long(board, kScroll);
            int stage = 0;
            while (stage + 1 < kStages && scroll >= kStageScrolls[stage + 1]) {
                stage++;
            }
            return stage;
        };
        g.stageNames = f.stages;
        static const size_t respawnAt = g.features.size();
        g.features.push_back(RespawnFeature());
        static void (*const shared)(Board &, const std::vector<int> &) = g.beforeFrame;
        g.beforeFrame = [](Board &board, const std::vector<int> &values) {
            SetRespawn(respawnAt < values.size() && values[respawnAt] != 0);
            shared(board, values);
        };
        static void (*const install)(Board &) = g.start;
        g.start = [](Board &board) {
            install(board);
            InstallRespawn();
            AddHook(shmup::HookAt(kShipHit), "truxton2: invulnerability", [](M68K &cpu) {
                if (g_outOfHarm && !(cpu.ram[kGameState & 0xFFFF] & 0x80)) {
                    cpu.ram[(cpu.a[6] - cpu.ramBase) & 0xFFFF] &= ~0x40;
                }
                return false;
            });
        };
        return g;
    }();
    return game;
}

} // namespace spelunk
