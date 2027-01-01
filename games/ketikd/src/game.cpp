// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Ketsui IKD 2007 Special: the game's own features (free play; the training features from its facts: runtime/shmup.h).
#include "../../../runtime/shmup.h"
#include "../../../runtime/touch_both.h"
#include "ketikd.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace spelunk {

namespace {
    int Word(const Board &board, uint32_t address) {
        const size_t mask = board.ram.size() - 1;
        return (board.ram[address & mask] << 8) | board.ram[(address + 1) & mask];
    }
    void SetWord(Board &board, uint32_t address, int value) {
        const size_t mask = board.ram.size() - 1;
        board.ram[address & mask] = static_cast<uint8_t>(value >> 8);
        board.ram[(address + 1) & mask] = static_cast<uint8_t>(value);
    }
    uint32_t Long(const Board &board, uint32_t address) {
        const size_t mask = board.ram.size() - 1;
        return (static_cast<uint32_t>(board.ram[address & mask]) << 24) |
               (static_cast<uint32_t>(board.ram[(address + 1) & mask]) << 16) |
               (static_cast<uint32_t>(board.ram[(address + 2) & mask]) << 8) | board.ram[(address + 3) & mask];
    }
    // While a player's game is played, not the attract show's demonstration, nor the title (the stage task's kind: ketikd.h)
    bool Playing(const Board &board) {
        using namespace ketikd;
        return Word(board, kTasks) == kStageTask && !Word(board, kDemo) && (Word(board, kShips - 1) & 0xFF) != 0xFF;
    }
    // The chips the game's kills draw on now: the small number, and from the boss's warning on the big one (ketikd.h)
    bool ChipsOnTotal(const Board &board) {
        return (Word(board, ketikd::kBossOn) & ketikd::kBossWarned) != 0;
    }
    // The boss now, from the HUD bar the game draws (ketikd.h): its name, health and most health. The stage, loop, Special
    // flag, occupied pool slot and registered bar width tell its entry of the table below apart
    bool BossNow(const Board &board, const char *&name, uint32_t &health, uint32_t &most) {
        using namespace ketikd;
        struct Boss {
            const char *name;
            uint32_t most;
            uint8_t stage, loop, gate; // (gate: 0 either, 1 Special off, 2 Special on)
            uint8_t hp;                // (offset of its HP long in its pool slot)
        };
        static constexpr Boss kBosses[] = {
            {"1-1A", 60416, 0, 0, 0, kBossHp},       {"1-1B", 139776, 0, 0, 0, kBossHp},
            {"1-2A", 209664, 1, 0, 0, kBossHpTotal}, {"1-2B", 232960, 1, 0, 0, kBossHp},
            {"1-3A", 28672, 2, 0, 0, kBossHp},       {"1-3B", 242944, 2, 0, 0, kBossHp},
            {"1-4A", 206336, 3, 0, 0, kBossHp},      {"1-4B", 515840, 3, 0, 0, kBossHp},
            {"1-5A", 242944, 4, 0, 0, kBossHp},      {"1-5B", 482560, 4, 0xFF, 1, kBossHp},
            {"2-1A", 60416, 0, 1, 0, kBossHp},       {"2-1B", 139776, 0, 1, 0, kBossHp},
            {"2-2A", 209664, 1, 1, 0, kBossHpTotal}, {"2-2B", 232960, 1, 1, 0, kBossHp},
            {"2-3A", 28672, 2, 1, 0, kBossHp},       {"2-3B", 242944, 2, 1, 0, kBossHp},
            {"2-4A", 206336, 3, 1, 0, kBossHp},      {"2-4B", 515840, 3, 1, 0, kBossHp},
            {"2-5A", 242944, 4, 1, 0, kBossHp},      {"2-5B", 399360, 4, 0xFF, 2, kBossHp},
            {"2-6", 537472, 4, 0xFF, 2, kBossHp2},
        };
        if (!Playing(board)) {
            return false;
        }
        const int stage = Word(board, kStage), loop = Word(board, kLoop), special = Word(board, kSpecialFlag) != 0;
        for (int b = 0; b < kBossBarSlots; b++) {
            const uint32_t entry = kBossBars + static_cast<uint32_t>(b) * kBossBarSize;
            if (!Word(board, entry)) {
                continue;
            }
            const uint32_t at = Long(board, entry + kBossBarPointer);
            if (at < kBossPool || at >= kBossPool + static_cast<uint32_t>(kBossSlots * kBossSlotSize)) {
                continue;
            }
            const int slot = static_cast<int>((at - kBossPool) / kBossSlotSize);
            const uint32_t slotAt = kBossPool + static_cast<uint32_t>(slot) * kBossSlotSize;
            if (Word(board, slotAt) != (0x8000 | slot)) {
                continue;
            }
            const uint32_t hp = Long(board, at);
            if (static_cast<int32_t>(hp) < 0) {
                continue; // (defeated: the bar is on its way out)
            }
            const int offset = static_cast<int>(at - slotAt), width = Word(board, entry + kBossBarWidth);
            for (const Boss &boss : kBosses) {
                if (boss.stage != stage || (boss.loop != 0xFF && boss.loop != loop)) {
                    continue;
                }
                if ((boss.gate == 1 && special) || (boss.gate == 2 && !special)) {
                    continue;
                }
                if (boss.hp != offset || static_cast<int>(boss.most / kBossBarDivisor) != width || hp > boss.most) {
                    continue;
                }
                name = boss.name;
                health = hp;
                most = boss.most;
                return true;
            }
        }
        return false;
    }
    // The boxes the game's hit test (0B02FC) uses, read as it reads them
    void HitBoxes(const Board &board, std::vector<HitBox> &out) {
        using namespace ketikd;
        // (64ths of a pixel; the far edges are in the box, so it reaches to the 64th after them)
        // (the reaches are signed: a negative one puts that edge on the other side of the position)
        auto reach = [&](uint32_t address) { return static_cast<int>(static_cast<int16_t>(Word(board, address))); };
        auto box = [&](uint32_t record, HitBox::Kind kind) {
            const int x = Word(board, record + kX), y = Word(board, record + kY);
            out.push_back({(x - reach(record + kBoxLeft)) / 64.0f, (y - reach(record + kBoxUp)) / 64.0f,
                           (x + reach(record + kBoxRight) + 1) / 64.0f, (y + reach(record + kBoxDown) + 1) / 64.0f, kind});
        };
        auto body = [&](uint32_t at) {
            return (Word(board, at) & 1) && ((Word(board, at + kX) + 0x2800 - Word(board, at + kBoxLeft)) & 0xFFFF) < 0xF800;
        };
        int enemies = Word(board, kEnemyCount1) + Word(board, kEnemyCount2);
        for (uint32_t at = kEnemies; enemies > 0 && at < kEnemyCount1; at += kEnemySize) {
            if (!(Word(board, at) & 0x8000)) {
                continue;
            }
            enemies--;
            if (body(at)) {
                box(at, HitBox::Body);
            }
        }
        // The enemies the shots hurt (in either group) that the ship's test leaves out: the ground's
        auto group = [&](uint32_t from, int slots, uint32_t count, int moved, int onScreen) {
            int left = Word(board, count);
            for (int n = 0; n < slots && left > 0; n++) {
                const uint32_t at = from + static_cast<uint32_t>(n) * kEnemySize;
                const int flags = Word(board, at);
                if (!(flags & 0x8000)) {
                    continue;
                }
                left--;
                if ((flags & kShootable) && !body(at) && ((Word(board, at + kX) + moved - Word(board, at + kBoxLeft)) & 0xFFFF) < onScreen) {
                    box(at, HitBox::Ground);
                }
            }
        };
        group(kEnemies, kAirSlots, kEnemyCount1, kAirMoved, kAirOnScreen);
        group(kGroundEnemies, kGroundSlots, kEnemyCount2, kGroundMoved, kGroundOnScreen);
        // The player's shots
        for (int player = 0; player < 2; player++) {
            int left = Word(board, player ? kShotCount2 : kShotCount1);
            for (int n = 0; n < kShotSlots && left > 0; n++) {
                const uint32_t at = (player ? kShots2 : kShots1) + static_cast<uint32_t>(n) * kShotSize;
                if (!(Word(board, at) & 0x8000)) {
                    continue;
                }
                left--;
                if (Word(board, at + kShotPower) & 0x8000) {
                    continue;
                }
                const int x = Word(board, at + kX) + reach(at + kShotRight), y = Word(board, at + kY) + reach(at + kShotDown);
                out.push_back({(x - reach(at + kShotWidth)) / 64.0f, (y - 2 * reach(at + kShotHalfHeight)) / 64.0f,
                               (x + 1) / 64.0f, (y + 1) / 64.0f, HitBox::Shot});
            }
        }
        const int bullets = (Word(board, kBulletRounds) + 1) * 10;
        for (int n = 0; n < bullets && n < 512; n++) {
            const uint32_t at = kBullets + static_cast<uint32_t>(n) * kBulletSize;
            const int flags = Word(board, at);
            if ((flags & 0x8000) && !(flags & 0x5100)) {
                const float x = Word(board, at + kX) / 64.0f, y = Word(board, at + kY) / 64.0f;
                out.push_back({x, y, x + 1 / 64.0f, y + 1 / 64.0f, HitBox::Bullet});
            }
        }
        for (uint32_t ship : {kShip1, kShip2}) {
            if (Word(board, ship) & 0x8000) {
                box(ship, HitBox::Ship);
            }
        }
    }
    // Player 1's ship's place (Game::shipAt): the middle of its box as hitBoxes gives it, and of no other's: player 2's
    // is not taken for it while it is lost
    bool ShipAt(const Board &board, float &x, float &y) {
        using namespace ketikd;
        if (!(Word(board, kShip1) & 0x8000)) {
            return false;
        }
        const auto middle = [&board](uint32_t at, uint32_t less, uint32_t more) {
            const auto reach = [&board](uint32_t address) { return static_cast<int>(static_cast<int16_t>(Word(board, address))); };
            return static_cast<float>(2 * static_cast<int>(Word(board, at)) - reach(kShip1 + less) + reach(kShip1 + more) + 1) / 128.0f;
        };
        x = middle(kShip1 + kX, kBoxLeft, kBoxRight);
        y = middle(kShip1 + kY, kBoxUp, kBoxDown);
        return true;
    }
    // Touch movement 1:1 (Game::moveShip): player 1's ship moved by its record's position (words at +2 across and +4
    // down, in 64ths of the board's pixels), the middle of its box (as HitBoxes gives it) put where it is told; while
    // the player has the ship (its record's first word negative: not as a lost one's pieces fly, nor as a beaten
    // stage's end has it: 0x2000 in that word) and within where the game's own steering takes it. As Dai-Ou-Jou's
    bool MoveShip(Board &board, float &x, float &y, bool put) {
        using namespace ketikd;
        if (!Playing(board) || (Word(board, kShip1) & 0xA000) != 0x8000) {
            return false;
        }
        x = std::clamp(x, kShipAcross[0], kShipAcross[1]);
        y = std::clamp(y, kShipDown[0], kShipDown[1]);
        if (put) {
            const auto reach = [&board](uint32_t address) { return static_cast<int>(static_cast<int16_t>(Word(board, address))); };
            const auto move = [&](uint32_t at, int less, int more, float to) {
                const float middle = (2.0f * Word(board, at) - reach(kShip1 + less) + reach(kShip1 + more) + 1) / 128.0f;
                // (half a unit up, always: rounded away from nought, a place between two units is one of them and the other in turn)
                SetWord(board, at, (Word(board, at) + static_cast<int>(std::floor((to - middle) * 64.0f + 0.5f))) & 0xFFFF);
            };
            move(kShip1 + kX, kBoxLeft, kBoxRight, x);
            move(kShip1 + kY, kBoxUp, kBoxDown, y);
        }
        return true;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        shmup::Facts f;
        f.stages = {"Stage 1", "Stage 2", "Stage 3", "Stage 4", "Stage 5"};
        f.newGame = shmup::HookAt(ketikd::kNewGame);
        f.newGameStage = [](M68K &cpu, Board &board, int stage) {
            const uint32_t at = (cpu.a[0] + ketikd::kTaskStage) & static_cast<uint32_t>(board.ram.size() - 1);
            SetWord(board, at, stage);
            if (stage == 3) {
                SetWord(board, ketikd::kScrollHeight, 0); // (set again by the scroll task's first run: sendOn waits for it)
            }
        };
        // Stage 4 is begun as stage 3's end begins it: ketikd.h
        f.sendOnStages = 1u << 3;
        f.sendOn = [](Board &board, int) {
            using namespace ketikd;
            if (Word(board, kScrollHeight) != kStage4Height) {
                return false; // (the scroll task has not had its first run yet)
            }
            SetWord(board, kScrollRunning, 1);
            SetWord(board, kScrollRunning2, 1);
            SetWord(board, kScrollSpeedSet, 0x0101);
            SetWord(board, kScrollSpeed, kStageEndSpeed);
            SetWord(board, kScrollSpeed2, kStageEndSpeed);
            SetWord(board, kScrollStands, 1);
            SetWord(board, kScrollTimer, 0xFFFF);
            SetWord(board, kScrollTimerCount, 1);
            SetWord(board, kScrollTimerReload, kTimerReload);
            SetWord(board, kScrollAsk, 2);
            SetWord(board, kScrollAskStage, 3);
            return true;
        };
        f.beginStage = shmup::HookAt(ketikd::kSetStage);
        f.flownWord = ketikd::kShipFlown;
        f.stageWord = ketikd::kStage;
        f.stagesPerLoop = 5;
        f.ships = ketikd::kShips;
        f.bombs = ketikd::kBombs;
        f.bombsHeld = 3;
        f.safeFrames = ketikd::kSafeFrames;
        f.safeFramesHeld = 0xE8;
        f.safeFramesBytes = 1;
        f.bossWord = ketikd::kBossOn;
        f.bossBits = ketikd::kBossWarned;
        f.hitBoxes = HitBoxes;
        f.hitKinds |= 1u << HitBox::Ground | 1u << HitBox::Shot;
        Game g = shmup::MakeGame(ketikd::kCredits, f);
        // (the gadgets, port/gadgets.h: the chips, the loop, the second loop's test and the boss's health; and the
        // score and stage, for the score by stage)
        using Kind = Gadget::Kind;
        g.gadgets = {
            // (the stock and the total as the HUD's two numbers, the one the game is counting now first)
            {"CHIPS", Kind::Words, [](const Board &board) {
                 using namespace ketikd;
                 if (!Playing(board)) {
                     return std::string();
                 }
                 const std::string stock = "STOCK " + std::to_string(Word(board, kChipStock)) + " / " + std::to_string(kChipStockMost);
                 const std::string total = "TOTAL " + std::to_string(Word(board, kChipTotal)) + " / " + std::to_string(kChipTotalMost);
                 return ChipsOnTotal(board) ? ">" + total + "\n " + stock : ">" + stock + "\n " + total;
             }},
            {"LOOP", Kind::Words, [](const Board &board) {
                 return Playing(board) ? std::string(Word(board, ketikd::kLoop) ? "SECOND LOOP" : "FIRST LOOP") : std::string();
             }},
            // (the second loop's terms as the game's own stage-end check reads them while the first loop is played)
            {"TO THE 2ND LOOP", Kind::Words, [](const Board &board) {
                 using namespace ketikd;
                 if (!Playing(board) || Word(board, kLoop)) {
                     return std::string();
                 }
                 const int lost = Word(board, kShipsLost), bombs = Word(board, kBombsFired), total = lost + bombs;
                 return "MISSES " + std::to_string(lost) + "\nBOMBS  " + std::to_string(bombs) + "\nTOTAL  " +
                        std::to_string(total) + " / " + std::to_string(kSecondLoopMost) +
                        (total <= kSecondLoopMost ? "  OK" : "  OUT");
             }},
            {"BOSS", Kind::Words, [](const Board &board) {
                 const char *name = nullptr;
                 uint32_t health = 0, most = 0;
                 if (!BossNow(board, name, health, most)) {
                     return std::string();
                 }
                 return std::string(name) + "\nHP " + std::to_string(health) + " / " + std::to_string(most);
             }},
        };
        g.score = [](const Board &board) -> long long {
            using namespace ketikd;
            if (!Playing(board)) {
                return -1;
            }
            return (static_cast<long long>(Word(board, kScore1)) << 16) | Word(board, kScore1 + 2);
        };
        // (the first loop's five stages, then the second's: the stage word begins again at 0)
        g.stage = [](const Board &board) { return Playing(board) ? Word(board, ketikd::kLoop) * 5 + Word(board, ketikd::kStage) : -1; };
        g.stageNames = {"1-1", "1-2", "1-3", "1-4", "1-5", "2-1", "2-2", "2-3", "2-4", "2-5"};
        g.moveShip = MoveShip;
        g.shipAt = ShipAt;
        // (and the ships left, a word each: 0xFF between games, and for the one whose game is over while the other flies on)
        g.playersOwn = {{ketikd::kShip1, ketikd::kShip2, ketikd::kShip2 - ketikd::kShip1}, {ketikd::kShips - 1, ketikd::kShips + 1, 2}};
        PutAgainAt(g, shmup::HookAt(ketikd::kShipMoved), false);
        return g;
    }();
    return game;
}

} // namespace spelunk
