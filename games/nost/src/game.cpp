// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Nostradamus: the game's own features (free play and the training features, from its facts: runtime/shmup.h).
#include "../../../runtime/native68k.h"
#include "../../../runtime/shmup.h"
#include "nost.h"
#include "respawn.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace spelunk {

namespace {
    int Byte(const Board &board, uint32_t address) {
        return board.ram[address & 0xFFFF];
    }
    int Word(const Board &board, uint32_t address) {
        return Byte(board, address) << 8 | Byte(board, address + 1);
    }
    uint32_t Long(const Board &board, uint32_t address) {
        return static_cast<uint32_t>(Word(board, address)) << 16 | static_cast<uint32_t>(Word(board, address + 2));
    }
    void PutByte(Board &board, uint32_t address, int value) {
        board.ram[address & 0xFFFF] = static_cast<uint8_t>(value);
    }
    void PutLong(Board &board, uint32_t address, uint32_t value) {
        for (int i = 0; i < 4; i++) {
            PutByte(board, address + i, static_cast<int>(value >> (24 - i * 8) & 0xFF));
        }
    }
    bool InGame(const Board &board) {
        using namespace nost;
        return Word(board, kDoing) == kDoingGame && !(Byte(board, kFlags) & kDemo);
    }
    bool Playing(const Board &board) {
        return InGame(board) && (Byte(board, nost::kPlayersIn) & 3);
    }
    bool Flown(const Board &board, uint32_t ship) {
        return (Byte(board, ship) & 0x80) && Long(board, ship + 4) == nost::kFlown;
    }

    // Out of harm: the ship's own flag for it, as while it blinks when it comes in, without the blinking or its end (put
    // back only where this put it)
    void OutOfHarm(Board &board, bool on) {
        using namespace nost;
        uint32_t &put = board.featureWords[4];
        for (int n = 0; n < 2; n++) {
            const uint32_t ship = n ? kShip2 : kShip1, bit = 1u << n;
            if (!InGame(board) || !Flown(board, ship)) {
                put &= ~bit;
            } else if (on) {
                PutByte(board, ship, Byte(board, ship) | 2);
                PutByte(board, ship + 0x2C, 0);
                PutByte(board, ship + 0x22, 0);
                PutByte(board, ship + 0x23, 0);
                put |= bit;
            } else if (put & bit) {
                PutByte(board, ship, Byte(board, ship) & ~2);
                put &= ~bit;
            }
        }
    }

    bool BossOn(const Board &board) {
        using namespace nost;
        const int tune = Word(board, kTune);
        return InGame(board) && !Byte(board, kStageWon) && std::find(std::begin(kBossTunes), std::end(kBossTunes), tune) != std::end(kBossTunes);
    }

    // An object's box: half its size on each side of its place
    HitBox BoxOf(const Board &board, uint32_t object, HitBox::Kind kind) {
        using namespace nost;
        auto place = [&](uint32_t at, uint32_t view) {
            return static_cast<float>(static_cast<int32_t>(Long(board, at) - Long(board, view)) >> 8);
        };
        const float up = place(object + 8, kViewUp), across = place(object + 0xC, kViewAcross);
        const float high = static_cast<float>(Byte(board, object + 0x18)), wide = static_cast<float>(Byte(board, object + 0x19));
        return {up - high, across - wide, up + high, across + wide, kind};
    }
    // What the frame's objects tested, caught as each makes its test (only the game knows which do: it depends on the
    // routine each is run by): the last frames', by the frame's number. A copy to draw, not of the board's state
    struct Tested {
        uint64_t frame = ~0ull;
        std::vector<HitBox> boxes;
    } g_tested[8];
    Board *g_board = nullptr;
    bool Caught(M68K &c, bool ships) {
        using namespace nost;
        const uint32_t object = c.a[5];
        const int flags = Byte(*g_board, object);
        if ((object & 0xFF0000) != (kObjects & 0xFF0000) || (!ships && !(flags & kGround))) {
            return false; // (one that hurts the ships is caught at its other test)
        }
        Tested &now = g_tested[g_board->frame % std::size(g_tested)];
        if (now.frame != g_board->frame) {
            now.frame = g_board->frame;
            now.boxes.clear();
        }
        const uint32_t routine = Long(*g_board, object + 4);
        const bool bullet = (flags & kBullet) || (routine >= kBulletCode && routine < kBulletCodeEnd);
        now.boxes.push_back(BoxOf(*g_board, object, !ships ? HitBox::Ground : bullet ? HitBox::Bullet : HitBox::Body));
        return false;
    }
    // (read when a frame is done: the board's count is already the next's)
    void HitBoxes(const Board &board, std::vector<HitBox> &out) {
        using namespace nost;
        if (!InGame(board)) {
            return;
        }
        const Tested &last = g_tested[(board.frame - 1) % std::size(g_tested)];
        if (last.frame == board.frame - 1) {
            out.insert(out.end(), last.boxes.begin(), last.boxes.end());
        }
        for (const uint32_t shots : kShots) {
            for (uint32_t n = 0; n < kShotCount; n++) {
                const uint32_t shot = shots + n * kObjectSize;
                if ((Byte(board, shot) & 0x80) && !Byte(board, shot + 1)) {
                    out.push_back(BoxOf(board, shot, HitBox::Shot));
                }
            }
        }
        for (const uint32_t ship : {kShip1, kShip2}) {
            if (Flown(board, ship)) {
                out.push_back(BoxOf(board, ship, HitBox::Ship));
            }
        }
    }

    // Touch movement 1:1: the ship's place is two longs, 256ths of a pixel, seen to before the stick's step
    bool ShipAt(const Board &board, float &x, float &y) {
        using namespace nost;
        if (!Playing(board) || !Flown(board, kShip1) || Byte(board, kStageWon)) {
            return false;
        }
        x = static_cast<float>(static_cast<int32_t>(Long(board, kShip1 + 8) - Long(board, kViewUp))) / 256;
        y = static_cast<float>(static_cast<int32_t>(Long(board, kShip1 + 0xC) - Long(board, kViewAcross))) / 256;
        return true;
    }
    bool MoveShip(Board &board, float &x, float &y, bool put) {
        using namespace nost;
        float isX, isY;
        if (!ShipAt(board, isX, isY)) {
            return false;
        }
        const int up = std::clamp(static_cast<int>(std::lround(x * 256)), kUpEdges[0], kUpEdges[1]);
        const int across = std::clamp(static_cast<int>(std::lround(y * 256)), kAcrossEdges[0], kAcrossEdges[1]);
        x = static_cast<float>(up) / 256;
        y = static_cast<float>(across) / 256;
        if (put) {
            PutLong(board, kShip1 + 8, static_cast<uint32_t>(up) + Long(board, kViewUp));
            PutLong(board, kShip1 + 0xC, static_cast<uint32_t>(across) + Long(board, kViewAcross));
        }
        return true;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        using namespace nost;
        shmup::Facts f;
        for (int n = 1; n <= 9; n++) {
            f.stages.push_back("Stage " + std::to_string(n));
        }
        f.newGame = shmup::HookAt(kNewGame);
        f.startAgain = 30;
        f.stageWord = kStage - 1; // (a word's low byte; only asked for by a game begun without newGameStage)
        f.beginStage = shmup::HookAt(kStageBegun);
        f.newGameStage = [](M68K &, Board &board, int stage) { PutByte(board, kStage, stage); };
        f.ships = kShips;
        f.safeSwitch = OutOfHarm;
        f.bossOn = BossOn;
        f.hitBoxes = HitBoxes;
        f.hitKinds |= 1u << HitBox::Ground | 1u << HitBox::Shot;
        Game g = shmup::MakeGame(kCredits, f);
        // Japhei's option, after the game's own
        static const size_t respawnAt = g.features.size();
        g.features.push_back(RespawnFeature());
        g.easier.push_back("respawn_in_place");
        static void (*const shared)(Board &, const std::vector<int> &) = g.beforeFrame;
        g.beforeFrame = [](Board &board, const std::vector<int> &values) {
            g_tested[board.frame % std::size(g_tested)].frame = ~0ull; // (a frame run again: caught anew)
            SetRespawn(respawnAt < values.size() && values[respawnAt] != 0);
            shared(board, values);
        };
        static void (*const install)(Board &) = g.start;
        g.start = [](Board &board) {
            install(board);
            InstallRespawn();
            g_board = &board;
            AddHook(shmup::HookAt(kTestShips), "nost: an object tests the ships", [](M68K &c) { return Caught(c, true); });
            AddHook(shmup::HookAt(kTestShots), "nost: an object tests the shots", [](M68K &c) { return Caught(c, false); });
        };
        g.moveShip = MoveShip;
        g.playersOwn = {{nost::kShip1, nost::kShip2, 0x40}};
        g.shipAt = ShipAt;
        g.playing = [](Board &board) { return Playing(board); };
        g.score = [](const Board &board) {
            if (!Playing(board)) {
                return -1LL;
            }
            long long score = 0;
            for (int digit = 28; digit >= 0; digit -= 4) {
                score = score * 10 + (Long(board, kScore) >> digit & 15);
            }
            return score * 100;
        };
        g.stageNames = f.stages;
        g.stage = [](const Board &board) { return Playing(board) ? Byte(board, kStage) : -1; };
        return g;
    }();
    return game;
}

} // namespace spelunk
