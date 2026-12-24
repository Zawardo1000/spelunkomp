// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Raiden: the game's own features (free play and the training features, from its facts: runtime/shmup.h)
#include "../../../runtime/shmup.h"
#include "raiden.h"

#include <algorithm>

namespace spelunk {

namespace {
    using namespace raiden;

    uint16_t Word(const Board &board, uint32_t address) {
        return static_cast<uint16_t>(board.ram[address] | board.ram[address + 1] << 8);
    }

    // --- In play: a player in the game with the ship there and the controls the player's ---
    bool Flown(const Board &board) {
        if (Word(board, kDemo) != 0 || Word(board, kPhase) == 0 || Word(board, kControlsHeld) != 0) {
            return false;
        }
        for (uint32_t p = 0; p < 2; p++) {
            if (Word(board, kPlayer1 + p * kPlayerSize) != 0 && board.ram[kShip1 + p * kObjectSize] != 0) {
                return true;
            }
        }
        return false;
    }

    // --- A game begun at a later stage: the part of the game it begins with put there as the new game's was ---
    bool ToStage(Board &board, int stage) {
        if (stage < 0 || stage >= kStages) {
            return false;
        }
        board.ram[kPart] = kStageParts[stage];
        board.ram[kPart + 1] = 0;
        board.cpu.SetReg(V30::AW, kStageParts[stage]);
        return true;
    }

    // --- The boss: its tune playing (every stage's is the same one), the ship there (a tune left from the game before is
    // still the Z80's last as a new game begins) ---
    bool BossOn(const Board &board) {
        return Flown(board) && board.sound.Ram()[kTune - 0x2000] == kBossTune;
    }

    // --- Out of harm: the sub CPU's two tests of a ship (with what flies, and with the bullets) passed over ---
    bool g_safe = false;
    void OutOfHarm(Board &, bool on) {
        g_safe = on;
    }
    void InstallHooks(Board &board) {
        for (uint32_t test : {kShipBodiesTest, kShipBulletsTest}) {
            board.sub.SetHook(test, [](V30 &cpu, void *) {
                if (g_safe) {
                    cpu.GoTo(kNothingHit);
                }
            }, nullptr);
        }
    }

    // --- The hit boxes: the lists the sub CPU tests, as they stay in its RAM until the next frame's ---
    void HitBoxes(const Board &board, std::vector<HitBox> &out) {
        if (Word(board, kPhase) == 0) {
            return; // (nothing is tested: the lists are the last ones)
        }
        const int across = static_cast<int16_t>(Word(board, kCameraAcross)) + kFirstLine, along = static_cast<int16_t>(Word(board, kCameraAlong));
        for (const BoxList &list : kBoxLists) {
            const uint32_t count = std::min<uint32_t>(Word(board, SeibuV30::kSub + list.count), list.most);
            for (uint32_t i = 0; i < count; i++) {
                const uint32_t box = SeibuV30::kSub + list.boxes + i * kBoxSize;
                // (the game's places are across the screen, then up it from its foot: the board's picture is on its side)
                const int y = static_cast<int16_t>(Word(board, box)) - across, x = static_cast<int16_t>(Word(board, box + 2)) - along;
                const int width = static_cast<int16_t>(Word(board, box + 0xE)), height = static_cast<int16_t>(Word(board, box + 0x10));
                if (width > 0 && height > 0) {
                    out.push_back({static_cast<float>(x), static_cast<float>(y), static_cast<float>(x + width),
                                   static_cast<float>(y + height), list.kind});
                }
            }
        }
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        shmup::Facts f;
        for (int stage = 1; stage <= kStages; stage++) {
            f.stages.push_back("Stage " + std::to_string(stage));
        }
        f.scriptStage = kNewGameBegins;
        f.toStage = ToStage;
        f.shipFlown = Flown;
        f.bossOn = BossOn;
        f.ships = kPlayer1 + kShipsOffset;
        f.shipsKept = 2; // (the count has the ship flown in it: the game ends as it goes to 0)
        f.bombs = kPlayer1 + kBombsOffset;
        f.bombsHeld = 3;
        f.safeSwitch = OutOfHarm;
        f.hitBoxes = HitBoxes;
        Game g = shmup::MakeGame(0, f);
        // (the score by stage: player 1 in a real game)
        static constexpr auto playing = [](const Board &board) { return Word(board, kDemo) == 0 && Word(board, kPlayer1) != 0; };
        g.score = [](const Board &board) -> long long {
            const uint32_t score = Word(board, kPlayer1 + kScoreOffset) | static_cast<uint32_t>(Word(board, kPlayer1 + kScoreOffset + 2)) << 16;
            return playing(board) ? static_cast<long long>(score) : -1;
        };
        g.stage = [](const Board &board) {
            const int part = Word(board, kPart), loop = Word(board, kLoop);
            return playing(board) && part < kParts && loop < kLoops ? loop * kStages + kPartStages[part] : -1;
        };
        g.stageNames = f.stages;
        for (int stage = 1; stage <= kStages; stage++) {
            g.stageNames.push_back("Loop 2, stage " + std::to_string(stage));
        }
        // (free play: the board's own, its switches read as set so as the game reads them)
        static void (*const before)(Board &, const std::vector<int> &) = g.beforeFrame;
        g.beforeFrame = [](Board &board, const std::vector<int> &values) {
            board.dipsOn[0] = !values.empty() && values[0] != 0 ? kFreePlayBits : 0;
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
