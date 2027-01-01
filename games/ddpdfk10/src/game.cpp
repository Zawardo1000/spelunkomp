// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// DoDonPachi Dai-Fukkatsu Ver 1.0: the game's own features (free play and the training features, from its facts: runtime/shmup.h).
#include "../../../runtime/shmup.h"
#include "../../../runtime/touch_both.h"
#include "ddpdfk10.h"

#include <algorithm>
#include <cmath>

namespace spelunk {

namespace NS = ddpdfk10;

namespace {
    uint32_t Long(const Board &board, uint32_t address) {
        const uint8_t *p = &board.ram[address & (SH3::kRamSize - 1)];
        return static_cast<uint32_t>(p[0]) << 24 | static_cast<uint32_t>(p[1]) << 16 | static_cast<uint32_t>(p[2]) << 8 | p[3];
    }
    int Word(const Board &board, uint32_t address) {
        const uint8_t *p = &board.ram[address & (SH3::kRamSize - 1)];
        return static_cast<int16_t>(p[0] << 8 | p[1]);
    }
    // Whether the game tests a group or a member: its word (or 32 bits) at +8 not 0
    bool Tested(const Board &board, uint32_t at) {
        return NS::kTestedLong ? Long(board, at + 8) != 0 : Word(board, at + 8) != 0;
    }
    // Each member of a kind's groups that the game tests
    template <typename Fn>
    void Members(const Board &board, int kind, Fn &&fn, bool firstOnly = false) {
        int guard = 0;
        for (uint32_t group = Long(board, NS::kKinds + 12 * kind + 4); group && guard < 4096; group = Long(board, group), guard++) {
            if (!Tested(board, group)) {
                continue;
            }
            for (uint32_t member = Long(board, group + 28); member && guard < 4096; member = Long(board, member), guard++) {
                if (Tested(board, member)) {
                    fn(member);
                }
                if (firstOnly) {
                    break;
                }
            }
        }
    }
    // A member's position, across and up: its own and its owner's added (the whole parts of each, or the whole part of
    // the two 16.16 values added, as the game does)
    void At(const Board &board, uint32_t member, int &x, int &y) {
        const uint32_t owner = Long(board, member + NS::kPosition + 8);
        if (NS::kAddFixed) {
            x = static_cast<int16_t>((Long(board, member + NS::kPosition) + (owner ? Long(board, owner) : 0)) >> 16);
            y = static_cast<int16_t>((Long(board, member + NS::kPosition + 4) + (owner ? Long(board, owner + 4) : 0)) >> 16);
            return;
        }
        x = Word(board, member + NS::kPosition);
        y = Word(board, member + NS::kPosition + 4);
        if (owner) {
            x += Word(board, owner);
            y += Word(board, owner + 4);
        }
    }
    // A member's box as the board's pixels (the board's across is the game's up, its down the game's across)
    void Box(const Board &board, uint32_t member, HitBox::Kind kind, std::vector<HitBox> &out) {
        int x, y;
        At(board, member, x, y);
        const uint32_t box = member + NS::kBox;
        const int right = static_cast<int32_t>(Long(board, box)), left = static_cast<int32_t>(Long(board, box + 4));
        const int up = static_cast<int32_t>(Long(board, box + 8)), down = static_cast<int32_t>(Long(board, box + 12));
        out.push_back({static_cast<float>(y - down), static_cast<float>(x - left), static_cast<float>(y + up + 1),
                       static_cast<float>(x + right + 1), kind});
    }
    // While the ship is out of harm (its safe time) the game gives it a box of kSafeReach each way, one that cannot be hit:
    // drawn instead is the box it is hit by when that ends, from the game's table of each ship's reaches
    void SafeShip(const Board &board, uint32_t member, HitBox &box) {
        const uint32_t owner = Long(board, member + NS::kPosition + 8);
        bool safe = owner != 0;
        for (int i = 0; i < 4; i++) {
            safe = safe && Long(board, member + NS::kBox + 4 * i) == NS::kSafeReach;
        }
        if (!safe) {
            return;
        }
        // (the ship's block is 4 before the position its member is placed by)
        const uint32_t ship = owner - 4, type = board.ram[(ship + NS::kShipType) & (SH3::kRamSize - 1)];
        const uint32_t sizes = Long(board, NS::kShipSizes + 4 * type) +
                               (NS::kSizesMode && Long(board, NS::kSizesMode) == 1 ? NS::kSizesModeAt : NS::kSizesAt);
        auto reach = [&](int i) { return static_cast<float>(board.ram[(sizes + i) & (SH3::kRamSize - 1)]); };
        int x, y;
        At(board, member, x, y);
        box = {y - reach(3), x - reach(1), y + reach(2) + 1, x + reach(0) + 1, HitBox::Ship};
    }
    // As the board is after a frame: the lists last until they are next changed
    void BoxesNow(const Board &board, std::vector<HitBox> &out) {
        bool everyBody = false;
        for (int player = 0; player < 2; player++) {
            Members(board, NS::kShipKindAll + player, [&](uint32_t) { everyBody = true; });
        }
        for (int kind : NS::kBodyKinds) {
            Members(board, kind, [&](uint32_t m) {
                const uint8_t flags = board.ram[(m + 27) & (SH3::kRamSize - 1)];
                if (!Long(board, m + 12)) {
                    return;
                }
                if (everyBody || (flags & 1)) {
                    Box(board, m, HitBox::Body, out);
                } else if ((flags & (NS::kNotShot | NS::kNotShotByKind4)) != (NS::kNotShot | NS::kNotShotByKind4)) {
                    Box(board, m, HitBox::Ground, out); // (shot at, but its body never hits the ship)
                }
            });
        }
        for (int kind : NS::kShotKinds) {
            Members(board, kind, [&](uint32_t m) { Box(board, m, HitBox::Shot, out); });
        }
        Members(board, NS::kBulletKind, [&](uint32_t m) {
            if (const uint32_t owner = Long(board, m + NS::kPosition + 8); owner && Long(board, m + 12)) {
                const float x = static_cast<float>(Word(board, owner)), y = static_cast<float>(Word(board, owner + 4));
                out.push_back({y, x, y + 1, x + 1, HitBox::Bullet});
            }
        }, NS::kBulletFirstOnly);
        for (int player = 0; player < 2; player++) {
            Members(board, NS::kShipKind + player, [&](uint32_t m) {
                Box(board, m, HitBox::Ship, out);
                if (NS::kShipSizes) {
                    SafeShip(board, m, out.back());
                }
            });
            Members(board, NS::kShipKindAll + player, [&](uint32_t m) { Box(board, m, HitBox::Ship, out); });
        }
    }
    float Fixed(const Board &board, uint32_t address) {
        return static_cast<float>(static_cast<int32_t>(Long(board, address))) / 65536.0f;
    }
    // Touch movement 1:1 (Game::moveShip, Game::shipAt): player 1's ship as its member of kind kShipKind places it: its
    // middle is the place the member's kPosition + 8 points to (16.16, across then up), the member's offset from it, and
    // half a pixel (Box's boxes reach one further right and up). That place follows kShipAt, which the ship is moved by.
    // False: no member (there is none while a lost ship's pieces fly)
    bool ShipPlace(const Board &board, uint32_t &place, float &across, float &up) {
        uint32_t member = 0;
        Members(board, NS::kShipKind, [&](uint32_t m) { member = member ? member : m; });
        place = member ? Long(board, member + NS::kPosition + 8) : 0;
        if (!place) {
            return false;
        }
        auto offset = [&](uint32_t at) { return NS::kAddFixed ? Fixed(board, at) : static_cast<float>(Word(board, at)); };
        across = offset(member + NS::kPosition) + 0.5f;
        up = offset(member + NS::kPosition + 4) + 0.5f;
        return true;
    }
    bool ShipAt(const Board &board, float &x, float &y) {
        uint32_t place = 0;
        float across = 0, up = 0;
        if (!ShipPlace(board, place, across, up)) {
            return false;
        }
        // (the place itself: its copy is still the frame before's where the view has just moved, touch_both.h)
        x = Fixed(board, NS::kShipAt + 4) + up; // (the board's across is the game's up, its down the game's across)
        y = Fixed(board, NS::kShipAt) + across;
        return true;
    }
    // The touch controls' Full auto and Hyper where the control select put them (Game::touchButtons): Type B has the
    // board's third and fourth buttons the other way round
    uint32_t TouchButtons(const Board &board, uint32_t bits) {
        if (board.ram[NS::kControlType & (SH3::kRamSize - 1)] != 1) {
            return bits;
        }
        return (bits & ~(kInButton3 | kInButton4)) | (bits & kInButton3 ? kInButton4 : 0u) | (bits & kInButton4 ? kInButton3 : 0u);
    }
    // The bomb button BOOST in the Power style, where it switches the shot between Normal and Boost (Game::touchLabel)
    const char *TouchLabel(const Board &board, int button) {
        return button == 1 && board.ram[NS::kStyle & (SH3::kRamSize - 1)] == 1 ? "BOOST" : nullptr;
    }
    // (while the player has the ship, never as a lost one is replaced; within where the game's own steering takes it)
    bool MoveShip(Board &board, float &x, float &y, bool put) {
        float nowX = 0, nowY = 0;
        if (Long(board, NS::kShipLost) != 0 || !ShipAt(board, nowX, nowY)) {
            return false;
        }
        x = std::clamp(x, NS::kShipUp[0], NS::kShipUp[1]);
        y = std::clamp(y, NS::kShipAcross[0], NS::kShipAcross[1]);
        if (put) {
            auto write = [&board](uint32_t address, float value) {
                const uint32_t fixed = static_cast<uint32_t>(static_cast<int32_t>(std::lround(value * 65536.0f)));
                for (int i = 0; i < 4; i++) {
                    board.cpu.NoteRamWrite(address + i); // (kept and put back with the rest: rewind, the practice point)
                    board.ram[(address + i) & (SH3::kRamSize - 1)] = static_cast<uint8_t>(fixed >> (24 - i * 8));
                }
            };
            write(NS::kShipAt, Fixed(board, NS::kShipAt) + y - nowY);
            write(NS::kShipAt + 4, Fixed(board, NS::kShipAt + 4) + x - nowX);
        }
        return true;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        shmup::Facts f;
        f.stages = {"Stage 1", "Stage 2", "Stage 3", "Stage 4", "Stage 5"};
        f.stageArguments = {{ddpdfk10::kBeginStage, 5, ddpdfk10::kBeginStageCaller}};
        f.ships = ddpdfk10::kShips;
        f.bombs = ddpdfk10::kBombs;
        f.bombsHeld = 2;
        f.safeFrames = ddpdfk10::kSafeFrames;
        f.safeFramesHeld = 0xE9;
        f.bossTunes.assign(std::begin(ddpdfk10::kBossTunes), std::end(ddpdfk10::kBossTunes));
        f.shipState = ddpdfk10::kShipState;
        f.hitBoxes = BoxesNow;
        f.hitKinds |= 1u << HitBox::Ground | 1u << HitBox::Shot;
        f.unlocks = {{ddpdfk10::kTypeBUnlocked}, {ddpdfk10::kStrongUnlocked}};
        f.unlockWords = "the Type-B ship and Strong Style";
        Game g = shmup::MakeGame(ddpdfk10::kCredits, f);
        g.moveShip = MoveShip;
        g.playersOwn = {{ddpdfk10::kShipAt, ddpdfk10::kShipAt + 0x2F4, 0x124}, {ddpdfk10::kKinds + 12 * ddpdfk10::kShipKind, ddpdfk10::kKinds + 12 * (ddpdfk10::kShipKind + 1), 12}};
        g.touchButtons = TouchButtons;
        g.touchLabel = TouchLabel;
        g.shipAt = ShipAt;
        // (the score by stage: in a game, not the attract show's demonstrations, which score as well)
        static constexpr auto playing = [](const Board &board) { return board.ram[NS::kInGame & (SH3::kRamSize - 1)] == 1; };
        g.score = [](const Board &board) -> long long {
            if (!playing(board)) {
                return -1;
            }
            long long n = 0;
            for (int i = NS::kScoreDigits - 1; i >= 0; i--) {
                n = n * 10 + board.ram[(NS::kScore + static_cast<uint32_t>(i)) & (SH3::kRamSize - 1)] % 10;
            }
            return n;
        };
        g.stage = [](const Board &board) {
            const int stage = board.ram[NS::kStage & (SH3::kRamSize - 1)];
            return playing(board) && stage < 5 ? stage : -1;
        };
        g.stageNames = f.stages;
        PutAgainAt(g, ddpdfk10::kViewMoved, true);
        return g;
    }();
    return game;
}

} // namespace spelunk
