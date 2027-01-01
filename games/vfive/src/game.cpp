// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// V-Five: the game's own features (free play and the training features, from its facts: runtime/shmup.h).
#include "../../../runtime/native68k.h"
#include "../../../runtime/as_player.h"
#include "../../../runtime/shmup.h"
#include "../../../runtime/toaplan_touch.h"
#include "respawn.h"
#include "vfive.h"

namespace spelunk {

namespace {
    bool g_outOfHarm = false; // (the game's invulnerability to be on: Out of harm, or on the way to a boss)

    unsigned Word(const Board &board, uint32_t address) {
        const uint32_t at = address & 0xFFFF;
        return static_cast<unsigned>(board.ram[at] << 8 | board.ram[at + 1]);
    }
    // (a place, from a little before the picture's edge: the game adds 0x1000 to compare them without a sign)
    float Place(const Board &board, uint32_t address) {
        return static_cast<float>(static_cast<int>((Word(board, address) + 0x1000) & 0xFFFF) - 0x1000);
    }
    void Box(const Board &board, uint32_t record, HitBox::Kind kind, std::vector<HitBox> &out) {
        // (the reaches are words with a sign: one whose ends cross never meets anything, and is not shown)
        const auto reach = [&board](uint32_t address) { return static_cast<float>(static_cast<int16_t>(Word(board, address))); };
        const float along = Place(board, record + 6), across = Place(board, record + 8);
        const float x0 = along - reach(record + 0x12), x1 = along + reach(record + 0x10) + 1;
        const float y0 = across - reach(record + 0x16), y1 = across + reach(record + 0x14) + 1;
        if (x0 < x1 && y0 < y1) {
            out.push_back({x0 / 128.0f, y0 / 128.0f, x1 / 128.0f, y1 / 128.0f, kind});
        }
    }
    // Touch movement 1:1 (runtime/toaplan_touch.h)
    bool Steered(const Board &board) {
        using namespace vfive;
        const unsigned first = Word(board, kShip);
        const int turn = (board.ram[kTurn & 0xFFFF] >> kTurnBit) & 1;
        return (first & 0x8000) && !(first & 0x2000) && Word(board, kGamesBegun) != 0 && turn == AsPlayer::Now();
    }
    const toaplan_touch::Ship kTouchShip{vfive::kShip, 0xFFFF, vfive::kShipAlong, vfive::kShipAcross,
                                         {vfive::kShipAlongEdges[0], vfive::kShipAlongEdges[1]},
                                         {vfive::kShipAcrossEdges[0], vfive::kShipAcrossEdges[1]}, Steered, nullptr};
    bool ShipAt(const Board &board, float &x, float &y) {
        return toaplan_touch::ShipAt(board, kTouchShip, x, y);
    }
    bool MoveShip(Board &board, float &x, float &y, bool put) {
        return toaplan_touch::MoveShip(board, kTouchShip, x, y, put);
    }

    void HitBoxes(const Board &board, std::vector<HitBox> &out) {
        using namespace vfive;
        if (Word(board, kShip) & 0x8000) {
            Box(board, kShip, HitBox::Ship, out);
        }
        for (uint32_t i = 0; i < kBulletCount; i++) {
            const uint32_t at = kBullets + i * kRecordSize;
            if ((Word(board, at) & 0x9000) == 0x8000) {
                // (a point: the pixel it is in)
                const float x = Place(board, at + 6) / 128.0f, y = Place(board, at + 8) / 128.0f;
                out.push_back({x, y, x + 1, y + 1, HitBox::Bullet});
            }
        }
        for (uint32_t i = 0; i < kEnemyCount; i++) {
            const uint32_t at = kEnemies + i * kRecordSize, first = Word(board, at);
            if (!(first & 0x8000)) {
                continue;
            }
            if (first & 0x4000) {
                Box(board, at, HitBox::Body, out);
            } else if ((first & 0x2800) == 0x2000 && !(Word(board, at + 0x18) & 0x8000)) {
                Box(board, at, HitBox::Ground, out);
            }
        }
        for (uint32_t i = 0; i < kShotCount; i++) {
            const uint32_t at = kShots + i * kRecordSize;
            if ((Word(board, at) & 0x8000) && !(Word(board, at + 0x18) & 0x8000)) {
                Box(board, at, HitBox::Shot, out);
            }
        }
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        using namespace vfive;
        shmup::Facts f;
        // (a credit in its memory does not wake the attract show: only a coin's count, at 210CC, brings the title)
        f.coinAtStart = true;
        f.startAgain = 30;
        f.stages = {"Stage 1", "Stage 2", "Stage 3", "Stage 4", "Stage 5", "Stage 6"};
        f.newGame = shmup::HookAt(kNewGame);
        f.stageWord = kStage;
        f.beginStage = shmup::HookAt(kStageBegins);
        f.newGameStage = [](M68K &cpu, Board &board, int stage) {
            if (stage <= 0 || stage >= kStages) {
                return;
            }
            const uint32_t from = kStageScrolls + static_cast<uint32_t>(stage) * 2;
            board.ram[(kStage + 1) & 0xFFFF] = static_cast<uint8_t>(stage);
            board.ram[kScroll & 0xFFFF] = board.program[from];
            board.ram[(kScroll + 1) & 0xFFFF] = board.program[from + 1];
            board.ram[(kBegunOnce + 1) & 0xFFFF] = 1;
            (void)cpu;
        };
        f.bossOn = [](const Board &board) {
            if (Word(board, kStage) == kStage5) {
                return (Word(board, kStage5Section) & 0x4000) != 0;
            }
            return Word(board, kBossHold) != 0;
        };
        f.hitBoxes = HitBoxes;
        f.hitKinds |= 1u << HitBox::Ground | 1u << HitBox::Shot;
        f.ships = kShips;
        f.shipsKept = 2;
        f.bombs = kBombs;
        f.bombsHeld = 3;
        // (out of harm: the game's own invulnerability, which its SW2 bit 6 turns on, set after the main loop has set
        // it from the switch: the switch would also make player 2's Start pause the game)
        f.safeSwitch = [](Board &, bool on) { g_outOfHarm = on; };
        Game g = shmup::MakeGame(kCredits, f);
        // (the score by stage: the state playing, or the continue's countdown)
        static constexpr auto playing = [](const Board &board) {
            const unsigned state = Word(board, kGameState);
            return state == kStatePlaying || state == kStateCountdown;
        };
        g.score = [](const Board &board) -> long long {
            return playing(board) ? FromBcd(static_cast<uint32_t>(Word(board, kScore1)) << 16 | Word(board, kScore1 + 2)) : -1;
        };
        // (a lost ship goes back to a checkpoint: where it is, for the ghost)
        g.place = [](const Board &board) { return static_cast<int64_t>(Word(board, kScroll) << 16 | Word(board, kScroll + 2)); };
        g.stage = [](const Board &board) { return playing(board) && Word(board, kStage) < kStages ? static_cast<int>(Word(board, kStage)) : -1; };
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
            AddHook(shmup::HookAt(kAfterSwitches), "vfive: invulnerability", [](M68K &cpu) {
                if (g_outOfHarm) {
                    cpu.ram[(kInvulnerable - cpu.ramBase) + 0] = 0;
                    cpu.ram[(kInvulnerable - cpu.ramBase) + 1] = 1;
                }
                return false;
            });
        };
        g.moveShip = MoveShip;
        g.playersOwn = {{kScore1, kScore2, 4}}; // (the rest is the player's whose turn it is)
        g.shipAt = ShipAt;
        return g;
    }();
    return game;
}

} // namespace spelunk
