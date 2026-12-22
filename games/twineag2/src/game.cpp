// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Twin Eagle II: the game's own features (free play from the board's switch, and the training features, from its
// facts: runtime/shmup.h).
#include "../../../runtime/shmup.h"
#include "twineag2.h"

#include <algorithm>

namespace spelunk {

namespace {
    using namespace twineag2;

    uint8_t Byte(const Board &board, uint32_t address) {
        return board.ram[address & (board.ram.size() - 1)];
    }
    int16_t Signed(const Board &board, uint32_t address) {
        return static_cast<int16_t>(Byte(board, address) | Byte(board, address + 1) << 8);
    }
    void SetWord(Board &board, uint32_t address, uint16_t value) {
        board.ram[address & (board.ram.size() - 1)] = static_cast<uint8_t>(value);
        board.ram[(address + 1) & (board.ram.size() - 1)] = static_cast<uint8_t>(value >> 8);
    }

    bool InGame(const Board &board, uint32_t record) {
        return Byte(board, record + kLoopOffset) != 0;
    }

    // --- In play: a player's ship flies (the attract show's records say so too, with no player in the game) ---
    bool Flown(const Board &board) {
        for (uint32_t p = 0; p < 2; p++) {
            const uint32_t record = kPlayer1 + p * kPlayerSize;
            if (InGame(board, record) && Byte(board, record + kStateOffset) == kFlying) {
                return true;
            }
        }
        return false;
    }

    // --- A game begun at a later stage ---
    // As a new game's first map is shown (the first stage's, its first area to come), the stage is put at the one
    // chosen: the map is that stage's, its areas picked from as ever. (The second loop's first map is not touched: the
    // game starts it as it does a new game, the stage at 0, but its players' loop is 2.)
    bool ToStage(Board &board, int stage) {
        bool newGame = false;
        for (uint32_t p = 0; p < 2; p++) {
            const uint8_t loop = Byte(board, kPlayer1 + p * kPlayerSize + kLoopOffset);
            if (loop > 1) {
                return false;
            }
            newGame = newGame || loop == 1;
        }
        if (!newGame || Signed(board, kStage) != 0 || Signed(board, kArea) != 0) {
            return false;
        }
        SetWord(board, kStage, static_cast<uint16_t>(stage));
        SetWord(board, kStageShown, static_cast<uint16_t>(stage + 1));
        return true;
    }

    // --- The boss: its tune asked for ---
    bool BossOn(const Board &board) {
        const uint8_t tune = Byte(board, kTune);
        return tune == kBossTune || tune == kFinalBossTune;
    }

    // --- Out of harm: the ships' tests let things through, as with a ship just come in ---
    bool g_safe = false;
    void OutOfHarm(Board &, bool on) {
        g_safe = on;
    }

    // --- The hit boxes: each harmful thing as the tests are given it in a frame, and the ships' ---
    struct Seen {
        int16_t x, y, w, h;
        HitBox::Kind kind;
    };
    std::vector<Seen> g_seen;
    uint64_t g_seenFrame = ~0ull;
    template <HitBox::Kind kKind> void SeeThing(V60 &cpu, void *context) {
        const Board &board = *static_cast<const Board *>(context);
        if (board.frame != g_seenFrame) {
            g_seen.clear();
            g_seenFrame = board.frame;
        }
        const uint32_t ap = cpu.Reg(30);
        if (static_cast<uint16_t>(Signed(board, ap + 0x0C)) != kHarmful || g_seen.size() >= 512) {
            return;
        }
        const int16_t w = Signed(board, ap + 0x0E), h = Signed(board, ap + 0x10);
        // (the objects' test is given the enemies' bullets and their aircraft: a bullet's box is 8 across, an
        // aircraft's 24 and more)
        const HitBox::Kind kind = kKind == HitBox::Bullet && (w > kBulletMost || h > kBulletMost) ? HitBox::Body : kKind;
        g_seen.push_back({Signed(board, ap + 0x08), Signed(board, ap + 0x0A), w, h, kind});
    }

    void InstallHooks(Board &board) {
        for (const auto &safe : kSafe) {
            board.cpu.SetHook(safe[0], [](V60 &cpu, void *next) {
                if (g_safe) {
                    cpu.SetPc(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(next)));
                }
            }, reinterpret_cast<void *>(static_cast<uintptr_t>(safe[1])));
        }
        g_seen.clear();
        g_seenFrame = ~0ull;
        board.cpu.SetHook(kObjectTest, SeeThing<HitBox::Bullet>, &board);
        board.cpu.SetHook(kBodyTest, SeeThing<HitBox::Body>, &board);
    }

    // (the board's picture's, before it is stood up (336 x 240): twineag2.h's kPictureX and kCamera)
    void HitBoxes(const Board &board, std::vector<HitBox> &out) {
        const int camera = Signed(board, kCamera);
        // (a rectangle of the game's: X from low to high, Y from low to high, the high ends not in it)
        auto box = [&](int x0, int y0, int x1, int y1, HitBox::Kind kind) {
            out.push_back({static_cast<float>(x0 - kPictureX), static_cast<float>(y0 - camera), static_cast<float>(x1 - kPictureX),
                           static_cast<float>(y1 - camera), kind});
        };
        for (uint32_t p = 0; p < 2; p++) {
            const uint32_t record = kPlayer1 + p * kPlayerSize;
            if (InGame(board, record) && Byte(board, record + kStateOffset) == kFlying) {
                const int x = Signed(board, record + kX), y = Signed(board, record + kY);
                box(x - kShipHalf, y - kShipHalf, x + kShipHalf, y + kShipHalf + 1, HitBox::Ship);
            }
        }
        if (g_seenFrame + 1 >= board.frame && g_seenFrame <= board.frame) {
            for (const Seen &s : g_seen) {
                box(s.x - s.w / 2, s.y - s.h / 2, s.x + s.w / 2, s.y + s.h / 2 + 1, s.kind);
            }
        }
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        shmup::Facts f;
        for (int stage = 1; stage <= 3; stage++) {
            f.stages.push_back("Stage " + std::to_string(stage));
        }
        f.scriptStage = kStageMap;
        f.toStage = ToStage;
        f.shipFlown = Flown;
        f.bossOn = BossOn;
        f.ships = kPlayer1 + kShipsOffset;
        f.shipsKept = 1; // (the count is of the ships besides the one flown)
        f.bombs = kPlayer1 + kBombsOffset;
        f.bombsHeld = 3;
        f.safeSwitch = OutOfHarm;
        f.hitBoxes = HitBoxes;
        // (free play is the board's switch: shmup's own, by the credits, is not used)
        Game g = shmup::MakeGame(0, f);
        // (the score by stage: a game, its continue too; the attract show's demonstrations, which score, leave kMode 0)
        static constexpr auto playing = [](const Board &board) { const uint8_t mode = Byte(board, kMode); return mode == kModeGame || mode == kModeGameToo; };
        g.score = [](const Board &board) -> long long {
            const uint32_t score = static_cast<uint32_t>(Byte(board, kScore1)) | static_cast<uint32_t>(Byte(board, kScore1 + 1)) << 8 |
                                   static_cast<uint32_t>(Byte(board, kScore1 + 2)) << 16 | static_cast<uint32_t>(Byte(board, kScore1 + 3)) << 24;
            return playing(board) ? static_cast<long long>(score) : -1;
        };
        g.stage = [](const Board &board) {
            const int stage = Byte(board, kStage), loop = Byte(board, kPlayer1 + kLoopOffset);
            return playing(board) && stage < 3 && loop >= 1 && loop <= 2 ? (loop - 1) * 3 + stage : -1;
        };
        g.stageNames = f.stages;
        for (int stage = 1; stage <= 3; stage++) {
            g.stageNames.push_back("Loop 2, stage " + std::to_string(stage));
        }
        static void (*const before)(Board &, const std::vector<int> &) = g.beforeFrame;
        g.beforeFrame = [](Board &board, const std::vector<int> &values) {
            board.dipsOn[kFreePlayDips] = !values.empty() && values[0] != 0 ? kFreePlayBit : 0;
            before(board, values);
        };
        static void (*const install)(Board &) = g.start;
        g.start = [](Board &board) {
            install(board);
            InstallHooks(board);
        };
        return g;
    }();
    return game;
}

} // namespace spelunk
