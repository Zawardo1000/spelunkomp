// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Raiden DX: the game's own features (free play and the training features, from its facts: runtime/shmup.h)
#include "../../../runtime/shmup.h"
#include "raidendx.h"

#include <algorithm>

namespace spelunk {

namespace {
    using namespace raidendx;

    uint16_t Word(const Board &board, uint32_t address) {
        return static_cast<uint16_t>(board.ram[address] | board.ram[address + 1] << 8);
    }

    // --- In play: a player in the game with the ship there and the controls the player's ---
    bool Flown(const Board &board) {
        if (Word(board, kAttract) != 0 || Word(board, kPhase) != kPhasePlayed || Word(board, kControlsHeld) != 0) {
            return false;
        }
        for (uint32_t p = 0; p < 2; p++) {
            const uint32_t player = kPlayer1 + p * kPlayerSize;
            const uint32_t ship = Word(board, player + kShipOffset);
            if (Word(board, player) != 0 && ship != 0 && Word(board, ship + kObjectLeft) != 0) {
                return true;
            }
        }
        return false;
    }

    // --- A game begun at a later stage: its mission (in place of the one picked) and part put there as the new game's were ---
    bool ToStage(Board &board, int stage) {
        if (stage < 0 || stage >= kStages) {
            return false;
        }
        board.ram[kMission] = kStarts[stage].mission;
        board.ram[kMission + 1] = 0;
        board.ram[kPart] = kStarts[stage].part;
        board.ram[kPart + 1] = 0;
        return true;
    }

    // --- The boss: its tune playing (the extra stage's is its own), the ship there (a tune left from the game before is
    // still the Z80's last as a new game begins) ---
    bool BossOn(const Board &board) {
        const uint8_t tune = board.sound.Ram()[kTune - 0x2000];
        return Flown(board) && (tune == kBossTune || tune == kExtraBossTune);
    }

    // --- Out of harm: the test of a ship passed on to the game's own for one that nothing can hurt ---
    bool g_safe = false;
    void OutOfHarm(Board &, bool on) {
        g_safe = on;
    }
    void InstallHooks(Board &board) {
        board.cpu.SetHook(kShipTest, [](V30 &cpu, void *) {
            if (g_safe) {
                cpu.GoTo(kShipItemsTest);
            }
        }, nullptr);
    }

    // --- The hit boxes: the objects of the lists the game tests, as they stay in its RAM until the next frame's ---
    void HitBoxes(const Board &board, std::vector<HitBox> &out) {
        if (Word(board, kPhase) != kPhasePlayed) {
            return; // (nothing is tested: the lists are the last ones)
        }
        const int across = Word(board, kCornerAcross), down = Word(board, kCornerDown);
        for (const ObjectList &list : kLists) {
            const uint32_t count = std::min<uint32_t>(Word(board, list.count), list.most);
            for (uint32_t i = 0; i < count; i++) {
                const uint32_t object = Word(board, list.objects + i * 2);
                if (Word(board, object + kObjectLeft) == 0) {
                    continue;
                }
                const uint32_t box = kBoxes + Word(board, kBoxes + (Word(board, object + kObjectBox) * 4u & 0xFFFF));
                const int y = static_cast<int16_t>(Word(board, object + kObjectDown) - down) + static_cast<int8_t>(board.ram[box & 0x1FFFF]);
                const int x = static_cast<int16_t>(Word(board, object + kObjectAcross) - across) + static_cast<int8_t>(board.ram[(box + 2) & 0x1FFFF]);
                const int height = board.ram[(box + 1) & 0x1FFFF], width = board.ram[(box + 3) & 0x1FFFF];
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
        for (const Start &start : kStarts) {
            f.stages.push_back(start.name);
        }
        f.scriptStage = kNewGameBegins;
        f.toStage = ToStage;
        f.shipFlown = Flown;
        f.bossOn = BossOn;
        f.bossTrip = kBossTrip;
        f.ships = kPlayer1 + kShipsOffset;
        f.shipsKept = 2; // (the count has the ship flown in it: the game ends as it goes to 0)
        f.bombs = kPlayer1 + kBombsOffset + kBombsAtStart - 1; // (the third there again as it is used: a red one)
        f.bombsHeld = 1;
        f.safeSwitch = OutOfHarm;
        f.hitBoxes = HitBoxes;
        f.hitKinds |= 1u << HitBox::Ground;
        Game g = shmup::MakeGame(0, f);
        // (the score by stage: player 1 in a real game)
        static constexpr auto playing = [](const Board &board) { return Word(board, kAttract) == 0 && Word(board, kPlayer1) != 0; };
        g.score = [](const Board &board) -> long long {
            const uint32_t score = Word(board, kPlayer1 + kScoreOffset) | static_cast<uint32_t>(Word(board, kPlayer1 + kScoreOffset + 2)) << 16;
            return playing(board) ? static_cast<long long>(score) : -1;
        };
        g.stage = [](const Board &board) {
            const int part = Word(board, kPart), loop = Word(board, kLoop);
            if (!playing(board) || loop >= kLoops) {
                return -1;
            }
            int stage = -1; // (the last begun with at or before this part)
            for (int i = 0; i < kStages; i++) {
                stage = kStarts[i].mission == Word(board, kMission) && kStarts[i].part <= part ? i : stage;
            }
            return stage < 0 ? -1 : loop * kStages + stage;
        };
        // (LEVEL CLEAR's bonus is paid on the way to the next stage, which the game has moved on to: the ships fly themselves)
        g.stagePaying = [](const Board &board) { return playing(board) && Word(board, kControlsHeld) != 0; };
        g.stageNames = f.stages;
        for (const Start &start : kStarts) {
            g.stageNames.push_back(std::string("Loop 2, ") + start.name);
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
