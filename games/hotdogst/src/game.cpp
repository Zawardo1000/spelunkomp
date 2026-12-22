// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Hotdog Storm: the game's own features (free play and the training features, from its facts: runtime/shmup.h).
#include "../../../runtime/native68k.h"
#include "../../../runtime/shmup.h"
#include "hotdogst.h"

namespace spelunk {

namespace {
    int Word(const Board &board, uint32_t address) {
        const uint8_t *p = &board.ram[address & 0xFFFF];
        return (p[0] << 8) | p[1];
    }
    void SetWord(Board &board, uint32_t address, int value) {
        board.ram[address & 0xFFFF] = static_cast<uint8_t>(value >> 8);
        board.ram[(address + 1) & 0xFFFF] = static_cast<uint8_t>(value);
    }
    uint8_t &Byte(Board &board, uint32_t address) {
        return board.ram[address & 0xFFFF];
    }
    uint32_t Long(const Board &board, uint32_t address) {
        return static_cast<uint32_t>(Word(board, address)) << 16 | static_cast<uint32_t>(Word(board, address + 2));
    }

    // "Out of harm" (shmup::Facts::safeSwitch, before each frame): the ship's own bit for it (the one its first
    // moments set) held, and those moments counted out, so that it does not blink. Off, the bit is let go where the
    // game itself would have let it go: what is kept is the game's own state, so a state loaded or rolled back is right
    void SafeSwitch(Board &board, bool on) {
        using namespace hotdogst;
        struct Player { uint32_t ship, task; uint8_t flying; };
        for (const Player &p : {Player{kShip1, kShipTask1, 1}, Player{kShip2, kShipTask2, 2}}) {
            if (!Long(board, p.task) || !(Word(board, p.ship) & 0x8000) || (Byte(board, p.task + kTaskFlags) & kTaskHit) ||
                (Byte(board, kFlying) & p.flying)) {
                continue; // (no ship, one hit, or one flying in or off: its frame count is its flight's)
            }
            uint8_t &flags = Byte(board, p.ship);
            if (on) {
                flags = static_cast<uint8_t>(flags | kUnharmed | kShown);
                if (Word(board, p.task + kTaskFrames) < kSafeEnd) {
                    SetWord(board, p.task + kTaskFrames, kSafeEnd);
                }
            } else if ((flags & kUnharmed) && Word(board, p.task + kTaskFrames) >= kSafeEnd) {
                flags = static_cast<uint8_t>(flags & ~kUnharmed);
            }
        }
    }

    // An object's box as the hit test reads it (00A770), on the board's picture: its reaches from where it is, in
    // 64ths of a pixel, and the picture's shift and flip (hotdogst.h: kShift)
    HitBox Box(const Board &board, uint32_t at, HitBox::Kind kind) {
        using namespace hotdogst;
        const int a = Word(board, at + 4), b = Word(board, at + 6);
        const int shift = static_cast<int16_t>(Word(board, kShift));
        const float x0 = 448.0f - (a + Word(board, at + 0x1A)) / 64.0f, x1 = 448.0f - (a - Word(board, at + 0x18)) / 64.0f;
        const float y0 = 368.0f + shift - (b + Word(board, at + 0x1E)) / 64.0f, y1 = 368.0f + shift - (b - Word(board, at + 0x1C)) / 64.0f;
        return {x0, y0, x1, y1, kind};
    }
    // Whether the test takes the object: in use, not hit already, a box, not past the picture's edge
    bool Tested(const Board &board, uint32_t at, int mask) {
        const int flags = Word(board, at);
        return (flags & 0x8000) && !(flags & mask) && Word(board, at + 4) < hotdogst::kPastEdge &&
               (Word(board, at + 0x18) | Word(board, at + 0x1A) | Word(board, at + 0x1C) | Word(board, at + 0x1E)) != 0;
    }

    // The boxes the hit test (00A322) takes, read as it is entered (shmup::Facts::hitTest)
    void HitBoxes(const Board &board, std::vector<HitBox> &out) {
        using namespace hotdogst;
        if (Word(board, kBossStep) >= 2) {
            return; // (the boss beaten: nothing is tested)
        }
        for (int n = 0; n < kGroundCount; n++) {
            const uint32_t at = kGround + static_cast<uint32_t>(n) * kObjectSize;
            if (Tested(board, at, 0x100)) {
                out.push_back(Box(board, at, HitBox::Ground));
            }
        }
        for (int n = 0; n < kBodyCount; n++) {
            const uint32_t at = kBodies + static_cast<uint32_t>(n) * kObjectSize;
            if (Tested(board, at, 0x1FF) && Word(board, at + 0x12) != 0xFFFF) {
                out.push_back(Box(board, at, HitBox::Body));
            }
        }
        for (int n = 0; n < kBigBodyCount; n++) {
            const uint32_t at = kBigBodies + static_cast<uint32_t>(n) * kObjectSize;
            if (Tested(board, at, 0x1FF) && !(Word(board, at + 0x2E) & 0x8000)) {
                out.push_back(Box(board, at, HitBox::Body));
            }
        }
        struct Shots { uint32_t at; int count; };
        for (const Shots &s : {Shots{kShots1, kShotCount}, Shots{kMoreShots1, kMoreShotCount}, Shots{kShots2, kShotCount},
                               Shots{kMoreShots2, kMoreShotCount}}) {
            for (int n = 0; n < s.count; n++) {
                const uint32_t at = s.at + static_cast<uint32_t>(n) * kObjectSize;
                if (Tested(board, at, 0x100)) {
                    out.push_back(Box(board, at, HitBox::Shot));
                }
            }
        }
        for (int n = 0; n < kBulletCount; n++) {
            const uint32_t at = kBullets + static_cast<uint32_t>(n) * kObjectSize;
            if (Tested(board, at, 0x1FF)) {
                out.push_back(Box(board, at, HitBox::Bullet));
            }
        }
        for (uint32_t ship : {kShip1, kShip2}) {
            if (Tested(board, ship, 0x1FF)) {
                out.push_back(Box(board, ship, HitBox::Ship));
            }
        }
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        using namespace hotdogst;
        shmup::Facts f;
        f.stages = {"Stage 1", "Stage 2", "Stage 3", "Stage 4", "Stage 5"};
        f.startAgain = 30; // (the attract show answers a credit's first Start with the title: a second begins the game)
        f.newGame = shmup::HookAt(kNewGame);
        f.beginStage = shmup::HookAt(kBeginStage);
        f.stageWord = kStage;
        // (the stage chosen put where the new game has just put 0: its routine, started next, sets that stage up)
        f.newGameStage = [](M68K &, Board &board, int stage) {
            SetWord(board, kStage, stage);
            SetWord(board, kStagesPlayed, stage);
        };
        f.bossWord = kBossStep;
        f.ships = kShips1 + 1;
        f.shipsKept = 2;
        f.bombs = kBombs1 + 1;
        f.bombsMax = kBombsSet + 1; // (as many as a new ship is given)
        f.safeSwitch = SafeSwitch;
        f.hitBoxes = HitBoxes;
        f.hitTest = shmup::HookAt(kHitTest);
        f.hitKinds |= 1u << HitBox::Ground | 1u << HitBox::Shot;
        Game g = shmup::MakeGame(kCredits, f);
        // (in play: mode 3, a game; not set as the facts' mode word, which would leave the new game's routine, mode
        // 3's own first frame, alone)
        g.playing = [](Board &board) { return Word(board, kMode) == kModeGame; };
        // (the score by stage: a game, its continue too)
        g.score = [](const Board &board) -> long long {
            return Word(board, kMode) == kModeGame ? FromBcd(static_cast<uint32_t>(Word(board, kScore1)) << 16 | static_cast<uint32_t>(Word(board, kScore1 + 2))) : -1;
        };
        g.stage = [](const Board &board) { return Word(board, kMode) == kModeGame && Word(board, kStage) < kStages ? Word(board, kStage) : -1; };
        g.stageNames = f.stages;
        return g;
    }();
    return game;
}

} // namespace spelunk
