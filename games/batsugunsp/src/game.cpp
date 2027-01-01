// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Batsugun Special Version: the game's own features (free play and the training features, from its facts: runtime/shmup.h).
#include "../../../runtime/native68k.h"
#include "../../../runtime/shmup.h"
#include "batsugunsp.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace spelunk {

namespace {
    bool g_outOfHarm = false; // (the invulnerability switch to be on, as the game reads it: Out of harm, or on the way to a boss)
    bool g_begunLater = false; // (a game begun at a later stage, until its stage's palettes are faded in)

    uint32_t Long(const Board &board, uint32_t address) {
        if (address + 3 < board.program.size()) {
            return static_cast<uint32_t>(board.program[address] << 24 | board.program[address + 1] << 16 | board.program[address + 2] << 8 |
                                         board.program[address + 3]);
        }
        const uint8_t *r = board.ram.data();
        const uint32_t at = address & 0xFFFF;
        return static_cast<uint32_t>(r[at] << 24 | r[at + 1] << 16 | r[at + 2] << 8 | r[at + 3]);
    }
    unsigned Word(const Board &board, uint32_t address) {
        const uint32_t at = address & 0xFFFF;
        return static_cast<unsigned>(board.ram[at] << 8 | board.ram[(at + 1) & 0xFFFF]);
    }
    // (a position, from a little before the picture's edge: the game adds 0x1000 to compare them without a sign)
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
    // While a game is played: kMode is 7 with player 1 alone in it, 6 with player 2, and 0 with both, as it is as the board starts
    // too, with no ship there
    bool Playing(const Board &board) {
        using namespace batsugunsp;
        const int mode = Word(board, kMode);
        return mode == kModePlay || mode == kModePlay2 || (mode == 0 && ((Word(board, kShip1) | Word(board, kShip2)) & 0x8000));
    }
    // Touch movement 1:1 (Game::moveShip, Game::shipAt): player 1's ship's place, its box's middle along (from its
    // reaches on and back along, as Box takes them) and its position across (its reaches across change as it leans)
    bool Steered(const Board &board) {
        using namespace batsugunsp;
        const unsigned first = Word(board, kShip1);
        return (first & 0x8000) && !(first & 0x3000) && Playing(board) && board.ram[(kShip1 + kShipOut) & 0xFFFF] != 0;
    }
    float MiddleAlong(const Board &board) {
        using namespace batsugunsp;
        return static_cast<float>(static_cast<int16_t>(Word(board, kShip1 + 0x10)) - static_cast<int16_t>(Word(board, kShip1 + 0x12)) + 1) / 2.0f;
    }
    bool ShipAt(const Board &board, float &x, float &y) {
        using namespace batsugunsp;
        if (!Steered(board)) {
            return false;
        }
        x = (static_cast<float>(Word(board, kShip1 + 6)) + MiddleAlong(board)) / 128.0f;
        y = (static_cast<float>(Word(board, kShip1 + 8)) + 0.5f) / 128.0f;
        return true;
    }
    bool MoveShip(Board &board, float &x, float &y, bool put) {
        using namespace batsugunsp;
        if (!Steered(board)) {
            return false;
        }
        const float middle = MiddleAlong(board);
        const int along = std::clamp(static_cast<int>(std::lround(x * 128.0f - middle)), kShipAlongEdges[0], kShipAlongEdges[1]);
        const int across = std::clamp(static_cast<int>(std::lround(y * 128.0f - 0.5f)), kShipAcrossEdges[0], kShipAcrossEdges[1]);
        x = (static_cast<float>(along) + middle) / 128.0f;
        y = (static_cast<float>(across) + 0.5f) / 128.0f;
        if (put) {
            for (auto [at, word] : {std::pair{kShip1 + 6, along}, std::pair{kShip1 + 8, across}}) {
                board.ram[at & 0xFFFF] = static_cast<uint8_t>(word >> 8);
                board.ram[(at + 1) & 0xFFFF] = static_cast<uint8_t>(word);
            }
        }
        return true;
    }

    void HitBoxes(const Board &board, std::vector<HitBox> &out) {
        using namespace batsugunsp;
        for (uint32_t ship : {kShip1, kShip2}) {
            if (Word(board, ship) & 0x8000) {
                Box(board, ship, HitBox::Ship, out);
            }
        }
        for (uint32_t i = 0; i < kBulletCount; i++) {
            const uint32_t at = kBullets + i * kBulletSize, first = Word(board, at);
            if ((first & 0x8011) == 0x8001) {
                Box(board, at, HitBox::Bullet, out);
            }
        }
        for (auto [list, count] : {std::pair{kEnemies, kEnemyCount}, std::pair{kMoreEnemies, kMoreEnemyCount}}) {
            for (uint32_t i = 0; i < count; i++) {
                const uint32_t at = list + i * kEnemySize, first = Word(board, at);
                if (!(first & 0x8000)) {
                    continue;
                }
                if (first & 0x40) {
                    Box(board, at, HitBox::Body, out);
                } else if ((first & 0x28) == 0x20 && !(Word(board, at + 0x18) & 0x8000)) {
                    Box(board, at, HitBox::Ground, out);
                }
            }
        }
        for (uint32_t shots : {kShots1, kShots2}) {
            for (uint32_t i = 0; i < kShotCount; i++) {
                const uint32_t at = shots + i * kShotSize, first = Word(board, at);
                if ((first & 0x8000) && (first & 0x0F) != 6 && !(Word(board, at + 0x18) & 0x8000)) {
                    Box(board, at, HitBox::Shot, out);
                }
            }
        }
    }
    unsigned Stage(const Board &board) {
        const uint32_t at = batsugunsp::kStage & 0xFFFF;
        return static_cast<unsigned>(board.ram[at] << 8 | board.ram[at + 1]);
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        using namespace batsugunsp;
        shmup::Facts f;
        // (a credit in its memory brings the title's "press start": Start pressed again until the game takes it)
        f.startAgain = 30;
        f.stages = {"Stage 1", "Stage 2", "Stage 3", "Stage 4", "Stage 5"};
        f.newGame = shmup::HookAt(kNewGame);
        f.stageWord = kStage;
        f.beginStage = shmup::HookAt(kStageBegins);
        f.newGameStage = [](M68K &cpu, Board &board, int stage) {
            // (only play begun from the player select, at the first stage: not a continue)
            const uint32_t mode = kMode & 0xFFFF;
            if (stage <= 0 || stage >= kStages || (cpu.d[7] & 0xFFFF) != kModePlay || (board.ram[mode] << 8 | board.ram[mode + 1]) != kModeSelect ||
                Stage(board) != 0) {
                return;
            }
            board.ram[kStage & 0xFFFF] = 0;
            board.ram[(kStage + 1) & 0xFFFF] = static_cast<uint8_t>(stage);
            board.ram[(kBarShown + 1) & 0xFFFF] = 1;
            g_begunLater = true;
        };
        // (the boss is on once the stage's progress has reached where the game brings it on)
        f.bossOn = [](const Board &board) {
            const unsigned stage = Stage(board);
            return stage < static_cast<unsigned>(kStages) && Long(board, kProgress) >= Long(board, kBossTable + stage * 4);
        };
        f.ships = kShips;
        f.shipsKept = 2;
        f.bombs = kBombs;
        f.bombsHeld = 3;
        f.hitBoxes = HitBoxes;
        f.hitKinds |= 1u << HitBox::Ground | 1u << HitBox::Shot;
        // (out of harm: the board's own invulnerability switch, on as the game reads it each frame)
        f.safeSwitch = [](Board &, bool on) { g_outOfHarm = on; };
        Game g = shmup::MakeGame(kCredits, f);
        // (the score by stage: while a game is played, or its continue offered, 8)
        static constexpr auto playing = [](const Board &board) { return Playing(board) || Word(board, kMode) == 8; };
        g.score = [](const Board &board) -> long long { return playing(board) ? FromBcd(Long(board, kScore1)) : -1; };
        g.stage = [](const Board &board) { return playing(board) ? static_cast<int>(Word(board, kStage)) : -1; };
        g.stageNames = f.stages;
        static void (*const install)(Board &) = g.start;
        g.start = [](Board &board) {
            install(board);
            g_begunLater = false;
            AddHook(shmup::HookAt(kStageFadeList), "batsugunsp: a stage's palettes", [](M68K &cpu) {
                if (g_begunLater) {
                    g_begunLater = false;
                    cpu.a[0] = kFirstStageFades;
                }
                return false;
            });
            AddHook(shmup::HookAt(kSwitchCopy), "batsugunsp: the switches copied", [](M68K &cpu) {
                if (g_outOfHarm) {
                    cpu.d[0] |= 0x40;
                }
                return false;
            });
        };
        g.moveShip = MoveShip;
        g.playersOwn = {{batsugunsp::kShip1, batsugunsp::kShip2, batsugunsp::kShip2 - batsugunsp::kShip1}};
        g.shipAt = ShipAt;
        return g;
    }();
    return game;
}

} // namespace spelunk
