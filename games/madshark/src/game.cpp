// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Mad Shark: the game's own features (free play and the training features, from its facts: runtime/shmup.h).
#include "../../../runtime/native68k.h"
#include "../../../runtime/shmup.h"
#include "../../../runtime/touch_both.h"
#include "madshark.h"
#include "respawn.h"

#include <algorithm>
#include <cmath>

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
        using namespace madshark;
        return Word(board, kDoing) == kDoingGame && !Word(board, kDemo);
    }
    bool Playing(const Board &board) {
        using namespace madshark;
        return InGame(board) && (Word(board, kPlayer1) != 1 || Word(board, kPlayer2) != 1);
    }
    bool BossOn(const Board &board) {
        using namespace madshark;
        const int round = Word(board, kRound);
        return round < kRounds && Word(board, kGone) >= kBossAt[round] && !Word(board, kRoundWon);
    }

    // Out of harm: the makers' own switch (put back only where this put it)
    void OutOfHarm(Board &board, bool on) {
        uint32_t &put = board.featureWords[4];
        if (on && Word(board, madshark::kCanBeHurt)) {
            Put(board, madshark::kCanBeHurt, 0);
            put = 1;
        } else if (!on && put) {
            Put(board, madshark::kCanBeHurt, 0xFFFF);
            put = 0;
        }
    }

    // The boxes the game's hit tests use, as they read them
    void HitBoxes(const Board &board, std::vector<HitBox> &out) {
        using namespace madshark;
        const int view = Signed(board, kView);
        auto box = [&](int x, int y, int wide, int high, HitBox::Kind kind) {
            out.push_back({static_cast<float>(x), static_cast<float>(y - view), static_cast<float>(x + wide + 1),
                           static_cast<float>(y - view + high + 1), kind});
        };
        for (uint32_t i = 0; i < kEnemyCount; i++) {
            const uint32_t at = kEnemies + i * kEnemySize;
            const bool hurts = Word(board, at + 0x18);
            if (Word(board, at) && (hurts || Word(board, at + 0x16))) {
                box(Signed(board, at + 0xC) + Signed(board, at + 0x1A), Signed(board, at + 0xE) + Signed(board, at + 0x1C),
                    Word(board, at + 0x1E), Word(board, at + 0x20), hurts ? HitBox::Body : HitBox::Ground);
            }
        }
        for (const uint32_t player : {kPlayer1, kPlayer2}) {
            if (Word(board, player)) {
                continue;
            }
            const uint32_t shots = static_cast<uint32_t>(Word(board, player + 0x74));
            for (uint32_t i = 0; i < kShotCount; i++) {
                const uint32_t at = shots + i * kShotSize;
                if (Signed(board, at) > 0) {
                    box(Signed(board, at + 0xE) + Signed(board, at + 0x12), Signed(board, at + 0x10) + Signed(board, at + 0x14),
                        Word(board, at + 0x16), Word(board, at + 0x18), HitBox::Shot);
                }
            }
        }
        for (uint32_t i = 0; i < kBulletCount; i++) {
            const uint32_t at = kBullets + i * kBulletSize;
            if (Signed(board, at) > 0 && !Word(board, at + 8)) {
                box(Signed(board, at + 4) + Signed(board, at + 0xA), Signed(board, at + 6) + Signed(board, at + 0xC),
                    Word(board, at + 0xE), Word(board, at + 0x10), HitBox::Bullet);
            }
        }
        for (const uint32_t player : {kPlayer1, kPlayer2}) {
            if (!Word(board, player) && !Word(board, player + 0x56)) {
                box(Signed(board, player + 0x30) + Signed(board, player + 0x34), Signed(board, player + 0x32) + Signed(board, player + 0x36),
                    Word(board, player + 0x38), Word(board, player + 0x3A), HitBox::Ship);
            }
        }
    }

    // Touch movement 1:1: the ship's place is two words, whole pixels, seen to before the stick's step. What the finger asked
    // for past the whole pixel is kept here (up the picture, then across), or a slow finger's way would be lost each frame
    float g_part[2] = {0, 0};
    bool Steered(const Board &board) {
        using namespace madshark;
        return InGame(board) && !Word(board, kPlayer1) && !Word(board, kPlayer1 + 0x56) && !Word(board, kRoundWon);
    }
    bool ShipAt(const Board &board, float &x, float &y) {
        using namespace madshark;
        if (!Steered(board)) {
            return false;
        }
        x = static_cast<float>(Signed(board, kPlayer1 + 0x30)) + g_part[0];
        y = static_cast<float>(Signed(board, kPlayer1 + 0x32) - Signed(board, kView)) + g_part[1];
        return true;
    }
    bool MoveShip(Board &board, float &x, float &y, bool put) {
        using namespace madshark;
        if (!Steered(board)) {
            return false;
        }
        x = std::clamp(x, float(kUpEdges[0]), float(kUpEdges[1]));
        y = std::clamp(y, float(kAcrossEdges[0]), float(kAcrossEdges[1]));
        if (put) {
            const int up = static_cast<int>(std::lround(x)), across = static_cast<int>(std::lround(y));
            g_part[0] = x - static_cast<float>(up);
            g_part[1] = y - static_cast<float>(across);
            Put(board, kPlayer1 + 0x30, up);
            Put(board, kPlayer1 + 0x32, across + Signed(board, kView));
        }
        return true;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        using namespace madshark;
        shmup::Facts f;
        for (int n = 1; n <= kRounds; n++) {
            f.stages.push_back("Round " + std::to_string(n));
        }
        f.newGame = shmup::HookAt(kNewGame);
        f.coinAtStart = true; // (the attract show looks for the coin itself, and takes a while over its title)
        f.startAgain = 30;
        f.stageWord = kRound;
        f.beginStage = shmup::HookAt(kRoundBegun);
        f.newGameStage = [](M68K &, Board &board, int stage) { Put(board, kRound, stage); };
        f.ships = kShips;
        f.bombs = kBombs;
        f.safeSwitch = OutOfHarm;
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
            InstallRespawn();
        };
        g.moveShip = MoveShip;
        g.playersOwn = {{madshark::kPlayer1, madshark::kPlayer2, madshark::kPlayer2 - madshark::kPlayer1}};
        g.shipAt = ShipAt;
        g.shipKept = [](Archive &ar) { ar.Pod(g_part); };
        g.playing = [](Board &board) { return Playing(board); };
        g.score = [](const Board &board) {
            return Playing(board) ? static_cast<long long>(Word(board, kScore)) << 16 | Word(board, kScore + 2) : -1LL;
        };
        g.stageNames = f.stages;
        g.stage = [](const Board &board) {
            const int round = Word(board, kRound);
            return Playing(board) && round < kRounds ? round : -1;
        };
        PutAgainAt(g, shmup::HookAt(kViewMoved), true);
        return g;
    }();
    return game;
}

} // namespace spelunk
