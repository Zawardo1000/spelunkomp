// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Ibara Kuro Black Label: the game's own features (free play and the training features, from its facts: runtime/shmup.h).
#include "../../../runtime/shmup.h"
#include "../../../runtime/touch_both.h"
#include "../../../runtime/touch_view.h"
#include "ibarablk.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>

namespace spelunk {

namespace {
    uint8_t &Byte(Board &board, uint32_t address) {
        board.cpu.NoteRamWrite(address); // (run-ahead's keeps: the page written)
        return board.ram[address & (SH3::kRamSize - 1)];
    }
    uint32_t Long(const Board &board, uint32_t address) {
        const uint8_t *p = &board.ram[address & (SH3::kRamSize - 1)];
        return static_cast<uint32_t>(p[0]) << 24 | static_cast<uint32_t>(p[1]) << 16 | static_cast<uint32_t>(p[2]) << 8 | p[3];
    }
    void SetLong(Board &board, uint32_t address, uint32_t value) {
        for (int i = 0; i < 4; i++) {
            Byte(board, address + i) = static_cast<uint8_t>(value >> (24 - 8 * i));
        }
    }
    float Fixed(const Board &board, uint32_t address) {
        return static_cast<int32_t>(Long(board, address)) / 65536.0f;
    }
    // A list of the game's boxes (as Ibara's: half-sizes about a point, ibara.h) about a position, as the board's
    // pixels; `flagged` the boxes with the flag 0x20000000 (0: those without it, -1: all); `point` the boxes taken as
    // points of a half-size of 1
    void Boxes(const Board &board, uint32_t list, float x, float y, HitBox::Kind kind, int flagged, bool point,
               std::vector<HitBox> &out) {
        for (int n = 0; n < 16 && Long(board, list); n++, list += 16) {
            const uint32_t w = Long(board, list);
            if (flagged < 0 || !(w & 0x20000000u)) {
                const float half = point ? 1.0f : static_cast<float>(w & 0x0FFFFFFFu) / 65536.0f;
                const float tall = point ? 1.0f : Fixed(board, list + 4);
                const float cx = x + Fixed(board, list + 8), cy = y + Fixed(board, list + 12);
                out.push_back({cx - half, cy - tall, cx + half, cy + tall, kind});
            }
        }
    }
    // After the frame: the lists last from frame to frame
    void HitBoxes(const Board &board, std::vector<HitBox> &out) {
        using namespace ibarablk;
        const float camera = Fixed(board, kCamera);
        for (int i = 0; i < kEnemyCount; i++) {
            const uint32_t enemy = kEnemies + i * kEnemySize;
            const uint8_t *e = &board.ram[enemy & (SH3::kRamSize - 1)];
            const uint32_t flags = Long(board, enemy);
            if ((flags & 0x10000000u) && e[0xA9] >= e[0xAB]) {
                Boxes(board, Long(board, enemy + 28), Fixed(board, enemy + 36), Fixed(board, enemy + 40) - camera, HitBox::Body, 0, false, out);
            } else if ((flags & kShootable) && e[0xA9] >= e[0xAB]) {
                Boxes(board, Long(board, enemy + 28), Fixed(board, enemy + 36), Fixed(board, enemy + 40) - camera, HitBox::Ground, 0, false, out);
            }
        }
        // The shots (each player's every frame, though the game tests one player's a frame)
        const auto shot = [&](uint32_t record) {
            if (Long(board, record) & 0x08000000u) {
                const uint32_t byType = Long(board, kShotBoxes + Long(board, record + 4) * 8);
                const uint32_t byState = Long(board, byType + Long(board, record + 8) * 16);
                const uint32_t list = Long(board, byState + Long(board, record + 12) * 8 + 4);
                Boxes(board, list, Fixed(board, record + 16), Fixed(board, record + 20) - camera, HitBox::Shot, -1, false, out);
            }
        };
        for (uint32_t player = 0; player < 2; player++) {
            for (uint32_t n = 0; n < 32; n++) {
                shot(kShots + player * 0x680 + n * kShotSize);
            }
            for (uint32_t n = 0; n < 48; n++) {
                shot(kOtherShots + player * 0x9C0 + n * kShotSize);
            }
        }
        for (int i = 0; i < kBulletCount; i++) {
            const uint32_t bullet = kBullets + i * kBulletSize;
            if (Long(board, bullet) & 0x10000000u) {
                Boxes(board, Long(board, bullet + 32), Fixed(board, bullet + 40), Fixed(board, bullet + 44) - camera, HitBox::Bullet, -1, true, out);
            }
        }
        for (int player = 0; player < 2; player++) {
            const uint32_t ship = kShipRecord + player * 0x2A0;
            if (!(Long(board, ship) & 0x0C000000u)) {
                continue;
            }
            const uint32_t byType = Long(board, kShipBoxes + Long(board, ship + 4) * 8);
            const uint32_t byState = Long(board, byType + Long(board, ship + 8) * 16);
            const uint32_t list = Long(board, byState + Long(board, ship + 12) * 8 + 4);
            Boxes(board, list, Fixed(board, ship + 16), Fixed(board, ship + 20) - camera, HitBox::Ship, 0, false, out);
        }
    }
    // Player 1's ship while the player steers it (as Ibara's: in a game, its stages begun, and its state 1 to 9), and
    // where the middle of its hit box (the first box of its list without the flag) is from its place
    bool Steered(const Board &board, float &dx, float &dy) {
        using namespace ibarablk;
        const uint32_t state = Long(board, kShipState);
        const uint8_t begun = board.ram[kStagesBegun & (SH3::kRamSize - 1)];
        if (begun < 1 || begun > 7 || !(Long(board, kShipRecord) & 0x0C000000u) || state < 1 || state > 9) {
            return false;
        }
        const uint32_t byType = Long(board, kShipBoxes + Long(board, kShipRecord + 4) * 8);
        uint32_t list = Long(board, Long(board, byType + state * 16) + Long(board, kShipRecord + 12) * 8 + 4);
        for (int n = 0; n < 16 && Long(board, list); n++, list += 16) {
            if (!(Long(board, list) & 0x20000000u)) {
                dx = Fixed(board, list + 8);
                dy = Fixed(board, list + 12);
                return true;
            }
        }
        return false;
    }
    // Whether both players' ships are there (the camera goes by both their steps)
    bool TwoIn(const Board &board) {
        using namespace ibarablk;
        return (Long(board, kShipRecord) & 0x0C000000u) && (Long(board, kShipRecord + 0x2A0) & 0x0C000000u);
    }
    // Player 1's ship's place exactly (Game::shipAt), as Ibara's
    bool ShipAt(const Board &board, float &x, float &y) {
        using namespace ibarablk;
        float dx = 0, dy = 0;
        if (!Steered(board, dx, dy)) {
            return false;
        }
        x = Fixed(board, kShipRecord + 16) + dx;
        // (by its whole pixels with both in: touch_both.h)
        const float camera = TwoIn(board) ? static_cast<float>(Long(board, kCamera) >> 16) : Fixed(board, kCamera);
        y = Fixed(board, kShipRecord + 20) - camera + dy;
        return true;
    }
    TouchView g_view;
    TouchAsked<std::array<int32_t, 2>> g_to; // (where the ship is to be on the screen, up and across, once the game has moved it, 16.16: asked first)
    void Write(Board &board, uint32_t address, int32_t value) {
        for (int i = 0; i < 4; i++) {
            board.cpu.NoteRamWrite(address + i); // (kept and put back with the rest: rewind, the practice point)
            board.ram[(address + i) & (SH3::kRamSize - 1)] = static_cast<uint8_t>(static_cast<uint32_t>(value) >> (24 - i * 8));
        }
    }
    // Touch movement 1:1 (Game::moveShip), as Ibara's: the ship put, and the camera moved with it as the game's
    // steering moves it
    bool MoveShip(Board &board, float &x, float &y, bool put) {
        using namespace ibarablk;
        float dx = 0, dy = 0;
        if (!Steered(board, dx, dy)) {
            return false;
        }
        x = std::clamp(x, kShipUp[0] + dx, kShipUp[1] + dx);
        y = std::clamp(y, kOnScreen[0] + dy, kOnScreen[1] + dy);
        const auto fixed = [](float value) { return static_cast<int32_t>(std::lround(value * 65536.0f)); };
        if (!put) {
            g_to.Ask({fixed(x - dx), fixed(y - dy)}, board.frame);
        } else {
            // (with both in, the other's place may have moved the camera already: where this ship was is what it was asked to be)
            const bool two = TwoIn(board);
            const int32_t cameraNow = static_cast<int32_t>(Long(board, kCamera)), camera = g_view.Place(cameraNow, 65536);
            const int32_t now = two ? g_to.before[1] : static_cast<int32_t>(Long(board, kShipRecord + 20)) - cameraNow, at = fixed(y - dy); // (on the screen)
            const double share = TouchViewShare(camera, now, at, g_to.to[1], kLeftmost, kRightmost);
            const int32_t moved = g_view.Put(camera, now, at, g_to.to[1], share, kCameraEdges, 65536, !two);
            Write(board, kShipRecord + 16, fixed(x - dx));
            Write(board, kShipRecord + 20, at + moved);
            Write(board, kCamera, moved);
        }
        return true;
    }
    // Both ships have taken their steps (kBothMoved): with both in, each is put by the camera as they leave it
    void BothMoved(Board &board) {
        using namespace ibarablk;
        if (!TwoIn(board)) {
            return;
        }
        PutOnceMoved(board, g_to, [&board](const std::array<int32_t, 2> &to) {
            float dx = 0, dy = 0;
            if (Steered(board, dx, dy)) {
                Write(board, kShipRecord + 16, to[0]);
                Write(board, kShipRecord + 20, static_cast<int32_t>(Long(board, kCamera) & 0xFFFF0000u) + to[1]);
            }
        });
    }
    // As the script's "begin stage" is entered (as Ibara's): a real game's first stage, after the ship's arrival, is
    // about to be begun, and the script is sent on past the stages before the one chosen, as if they had been played
    bool ToStage(Board &board, int stage) {
        using namespace ibarablk;
        const uint32_t script = Long(board, kScript);
        if (Byte(board, kStagesBegun) != 1 || Byte(board, script + 1) != 1) {
            return false;
        }
        SetLong(board, kScript, script + stage * kBeginStageSize);
        Byte(board, kStagesBegun) = static_cast<uint8_t>(1 + stage);
        return true;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        shmup::Facts f;
        f.stages = {"Stage 1", "Stage 2", "Stage 3", "Stage 4", "Stage 5", "Stage 6"};
        f.scriptStage = ibarablk::kBeginStage;
        f.toStage = ToStage;
        f.ships = ibarablk::kShips;
        f.bombs = ibarablk::kBombs;
        f.bombsHeld = 1;
        f.safeFrames = ibarablk::kSafeFrames;
        f.safeFramesBytes = 1;
        f.safeFramesHeld = ibarablk::kSafeFramesHeld;
        f.bossTunes.assign(std::begin(ibarablk::kBossTunes), std::end(ibarablk::kBossTunes));
        f.hitBoxes = HitBoxes;
        f.hitKinds |= 1u << HitBox::Ground | 1u << HitBox::Shot;
        Game g = shmup::MakeGame(ibarablk::kCredits, f);
        g.moveShip = MoveShip;
        g.shipKept = [](Archive &ar) {
            ar.Pod(g_view);
            ar.Pod(g_to);
        };
        g.playersOwn = {{ibarablk::kShipRecord, ibarablk::kShipRecord + 0x2A0, 0x2A0}};
        g.shipAt = ShipAt;
        static void (*const install)(Board &) = g.start;
        g.start = [](Board &board) {
            install(board);
            board.cpu.SetNativeCall(ibarablk::kBothMoved, [](SH3 &, void *context) {
                BothMoved(*static_cast<Board *>(context));
                return false; // (the game's own code goes on)
            }, &board);
        };
        // (the score by stage, as Ibara's: a real game's, its stages counted from the ship's arrival; the attract show's
        // demonstrations, which score too, leave kStagesBegun 0, and between games the title's scripts play)
        static constexpr auto stagePlayed = [](const Board &board) {
            const int begun = board.ram[ibarablk::kStagesBegun & (SH3::kRamSize - 1)];
            const int script = board.ram[ibarablk::kStageScript & (SH3::kRamSize - 1)];
            return begun >= 1 && begun <= 7 && script != ibarablk::kScriptTitle && script != ibarablk::kScriptRanking ? std::max(begun - 2, 0) : -1;
        };
        g.score = [](const Board &board) -> long long { return stagePlayed(board) >= 0 ? static_cast<long long>(Long(board, ibarablk::kScore1)) : -1; };
        g.stage = [](const Board &board) { return stagePlayed(board); };
        g.stageNames = f.stages;
        return g;
    }();
    return game;
}

} // namespace spelunk
