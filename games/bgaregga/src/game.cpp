// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Battle Garegga: the game's own features (free play and the training features, from its facts: runtime/shmup.h).
#include "../../../runtime/native68k.h"
#include "../../../runtime/shmup.h"
#include "../../../runtime/touch_both.h"
#include "../../../runtime/touch_view.h"
#include "bgaregga.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>

namespace spelunk {

namespace {
    uint8_t &Byte(Board &board, uint32_t address) {
        return board.ram[address & 0xFFFF];
    }

    // A word or long where the 68000 reads it: the program's ROM below 100000, work RAM at 100000 (0 elsewhere)
    uint32_t Word(const Board &board, uint32_t address) {
        address &= 0xFFFFFE;
        if (address < board.program.size()) {
            return static_cast<uint32_t>(board.program[address] << 8 | board.program[address + 1]);
        }
        if ((address & 0xFF0000) == 0x100000) {
            return static_cast<uint32_t>(board.ram[address & 0xFFFF] << 8 | board.ram[(address + 1) & 0xFFFF]);
        }
        return 0;
    }
    int Signed(const Board &board, uint32_t address) {
        return static_cast<int16_t>(Word(board, address));
    }
    uint32_t Long(const Board &board, uint32_t address) {
        return Word(board, address) << 16 | Word(board, address + 2);
    }

    // A box of the game's (four words at `box`: half along, offset along, half across, offset across) for an object at
    // `along`, `across`, in the board's pixels: x up the stage from the picture's left as the board draws it (before
    // it is turned), y across it from the top, the view's place taken off. Its far edges are those the game's own
    // compare stops before
    HitBox Box(const Board &board, uint32_t box, uint32_t along, uint32_t across, HitBox::Kind kind) {
        const uint32_t view = Word(board, bgaregga::kView);
        const float halfAlong = static_cast<float>(Signed(board, box)) / 128.0f, halfAcross = static_cast<float>(Signed(board, box + 4)) / 128.0f;
        // (16-bit sums, as the game's: a position is a word, and one past the field's end comes round)
        const float x = static_cast<float>(static_cast<int16_t>(along + Signed(board, box + 2))) / 128.0f;
        const float y = static_cast<float>(static_cast<int16_t>(across + Signed(board, box + 6) - view)) / 128.0f;
        return {x - halfAlong, y - halfAcross, x + halfAlong, y + halfAcross, kind};
    }

    // Where the ship's box is: two indexes, each a word table's offset to the next table (00B784)
    uint32_t Look(const Board &board, uint32_t record, int table, int first, int second) {
        uint32_t at = Long(board, record + static_cast<uint32_t>(table)) & 0xFFFFFF;
        at += static_cast<uint32_t>(Signed(board, at + Word(board, record + static_cast<uint32_t>(first))));
        at += static_cast<uint32_t>(Signed(board, at + Word(board, record + static_cast<uint32_t>(second))));
        return at;
    }

    // The first tile of every sprite in the bullets' sets of pictures and the missiles' tables (bgaregga::kBulletSets,
    // kMissileTables), by tile number
    std::vector<bool> BulletTiles(const Board &board) {
        std::vector<bool> tiles(1 << 18);
        size_t count = 0;
        auto table = [&](uint32_t table) {
            for (uint32_t at = table; Word(board, at) != 0 && at < table + 128; at += 2) {
                const uint32_t sprite = table + static_cast<uint32_t>(Signed(board, at));
                const uint32_t attributes = Word(board, sprite);
                // (past a set's tables some offsets lead to what is not a sprite: bit 15 clear)
                if (attributes & 0x8000) {
                    const uint32_t tile = (attributes & 3) << 16 | Word(board, sprite + 2);
                    count += !tiles[tile];
                    tiles[tile] = true;
                }
            }
        };
        for (const uint32_t set : bgaregga::kBulletSets) {
            for (int n = 0; n < Signed(board, set) / 2; n++) {
                table(set + static_cast<uint32_t>(Signed(board, set + n * 2)));
            }
        }
        for (const uint32_t missile : bgaregga::kMissileTables) {
            table(missile);
        }
        // (217 bullets' sprites and 144 missiles', each looked at when found: another count, another program)
        if (count != 361) {
            fprintf(stderr, "bgaregga: %zu bullet sprites found, not the 361 expected\n", count);
        }
        return tiles;
    }

    // The rank as a part of the way from the easiest to the floor, while a game is played (a stage of the seven)
    bool Rank(const Board &board, int &value, int &most) {
        const uint32_t floor = Long(board, bgaregga::kRankFloor);
        const uint8_t stage = board.ram[bgaregga::kStage & 0xFFFF];
        if (stage < 1 || stage > bgaregga::kStages || floor >= bgaregga::kRankEasiest) {
            return false;
        }
        most = static_cast<int>(bgaregga::kRankEasiest - floor);
        value = std::clamp(static_cast<int>(bgaregga::kRankEasiest) - static_cast<int>(Long(board, bgaregga::kRank)), 0, most);
        return true;
    }

    // The next items of the cycle (bgaregga::kItemCycle), from the one the next drop leaves on, while a game is played
    std::string NextItems(const Board &board) {
        using namespace bgaregga;
        const uint8_t stage = board.ram[kStage & 0xFFFF];
        if (stage < 1 || stage > kStages) {
            return std::string();
        }
        auto name = [](uint8_t code) -> std::string {
            switch (code) {
            case 0x00: return "POWER";
            case 0x02: return "POWER+";
            case 0x08: return "OPTION";
            case 0x0A: return "MEDAL";
            default: return "?";
            }
        };
        // (as 02C47C moves on: one on, and back to the first at the table's end)
        int at = board.ram[kItemNext & 0xFFFF];
        auto next = [&] {
            at = at + 1 < kItemCycleMost && !(board.program[kItemCycle + at + 1] & 0x80) ? at + 1 : 0;
            return board.program[kItemCycle + at];
        };
        const int kills = kItemKillsEach - board.ram[kItemKills & 0xFFFF];
        std::string text = name(next()) + "  IN " + std::to_string(kills) + "\nTHEN";
        for (int i = 0; i < 3; i++) {
            text += " " + name(next());
        }
        return text;
    }

    // Game::hitBoxes: as the game's tests (00B28C) see them after the frame
    void HitBoxes(const Board &board, std::vector<HitBox> &out) {
        using namespace bgaregga;
        // The enemies: each box of the chain, the kinds by what the tests do with them
        const uint32_t enemies = Word(board, kEnemyCount);
        for (uint32_t n = 0; n <= enemies && n < 64; n++) {
            const uint32_t at = kEnemies + n * kEnemySize;
            const uint8_t flags = board.ram[at & 0xFFFF];
            if (!(flags & (kHitsShip | kShotsHurt)) || (board.ram[(at + 1) & 0xFFFF] & kNotTested) ||
                board.ram[(at + kEnemyShown) & 0xFFFF] < board.ram[(at + kEnemyFrom) & 0xFFFF]) {
                continue;
            }
            const HitBox::Kind kind = flags & kHitsShip ? HitBox::Body : HitBox::Ground;
            const uint32_t along = Word(board, at + kEnemyAlong), across = Word(board, at + kEnemyAcross);
            uint32_t box = Long(board, at + kBoxes) & 0xFFFFFF;
            for (int i = 0; i < 16 && Word(board, box) != 0; i++, box += 10) {
                out.push_back(Box(board, box, along, across, kind));
            }
        }
        // The bullets
        const uint32_t bullets = Word(board, kBulletCount);
        for (uint32_t n = 0; n <= bullets && n < 256; n++) {
            const uint32_t at = kBullets + n * kBulletSize;
            if (!(board.ram[at & 0xFFFF] & kHitsShip)) {
                continue;
            }
            const uint32_t box = Long(board, at + kBoxes) & 0xFFFFFF;
            if (Word(board, box) != 0) {
                out.push_back(Box(board, box, Word(board, at + kEnemyAlong), Word(board, at + kEnemyAcross), HitBox::Bullet));
            }
        }
        // Player 1's shots, and its options'
        auto shots = [&](uint32_t from, uint32_t count) {
            for (uint32_t n = 0; n <= count && n < 64; n++) {
                const uint32_t at = from + n * kShotSize;
                const uint32_t box = Long(board, at + kBoxes) & 0xFFFFFF;
                if ((board.ram[at & 0xFFFF] & kShotOn) && Word(board, box) != 0) {
                    out.push_back(Box(board, box, Word(board, at + kShotAlong), Word(board, at + kShotAcross), HitBox::Shot));
                }
            }
        };
        shots(kShots, Word(board, kShotCount));
        for (uint32_t g = 0; g <= Word(board, kOptionCount) && g < 8; g++) {
            shots(kOptions + g * kOptionGroup, Word(board, kOptionShots));
        }
        // The ship, while it is in play (bit 15 of its first word: 00B2CA)
        if (Word(board, kPlayer1) & 0x8000) {
            const uint32_t box = Look(board, kPlayer1, kShipBoxes, kShipLook1, kShipLook2);
            out.push_back(Box(board, box, Word(board, kPlayer1 + kShipAlong), Word(board, kPlayer1 + kShipAcross), HitBox::Ship));
        }
    }

    // Touch movement 1:1 (Game::moveShip, Game::shipAt): player 1's ship while the player steers it in a game, the
    // middle of its box (as HitBoxes gives it, the view's place taken off). Across, the view is moved as the game's own
    // steering moves it with the ship (as far as the stick would have, for as far as the ship goes in the picture), so
    // the field is seen as far to each side as with the stick
    bool Steered(const Board &board) {
        using namespace bgaregga;
        const uint8_t stage = board.ram[kStage & 0xFFFF];
        const int look = Word(board, kPlayer1 + kShipLook1);
        return (Word(board, kPlayer1) & 0x8000) && (look <= kShipFlownMost || look == kShipSpecial) && stage != 0 && !(stage & kStageDemonstration);
    }
    // From the position to the box's middle, in 128ths (along, across)
    void Middle(const Board &board, int &along, int &across) {
        using namespace bgaregga;
        const uint32_t box = Look(board, kPlayer1, kShipBoxes, kShipLook1, kShipLook2);
        along = Signed(board, box + 2);
        across = Signed(board, box + 6);
    }
    // Whether both players' ships are there (the view goes by both their steps)
    bool TwoIn(const Board &board) {
        return (Word(board, bgaregga::kPlayer1) & 0x8000) && (Word(board, bgaregga::kPlayer2) & 0x8000);
    }
    // The view's place, as the ship is put by it: with both in, its whole pixels (touch_both.h)
    int View(const Board &board) {
        return static_cast<int>(Word(board, bgaregga::kView)) & (TwoIn(board) ? bgaregga::kWholePixels : 0xFFFF);
    }
    void SetWord(Board &board, uint32_t at, int word) {
        Byte(board, at) = static_cast<uint8_t>(word >> 8);
        Byte(board, at + 1) = static_cast<uint8_t>(word);
    }
    bool ShipAt(const Board &board, float &x, float &y) {
        using namespace bgaregga;
        if (!Steered(board)) {
            return false;
        }
        int along = 0, across = 0;
        Middle(board, along, across);
        x = static_cast<float>(static_cast<int>(Word(board, kPlayer1 + kShipAlong)) + along) / 128.0f;
        y = static_cast<float>(static_cast<int>(Word(board, kPlayer1 + kShipAcross)) - View(board) + across) / 128.0f;
        return true;
    }
    TouchView g_view;
    TouchAsked<std::array<int, 2>> g_to; // (where the ship is to be in the picture, along and across, once the game has moved it: asked first)
    bool MoveShip(Board &board, float &x, float &y, bool put) {
        using namespace bgaregga;
        if (!Steered(board)) {
            return false;
        }
        int middleAlong = 0, middleAcross = 0;
        Middle(board, middleAlong, middleAcross);
        const int along = std::clamp(static_cast<int>(std::lround(x * 128.0f)) - middleAlong, kEdgesAlong[0], kEdgesAlong[1]);
        const int inView = std::clamp(static_cast<int>(std::lround(y * 128.0f)) - middleAcross, kEdgesInView[0], kEdgesInView[1]);
        x = static_cast<float>(along + middleAlong) / 128.0f;
        y = static_cast<float>(inView + middleAcross) / 128.0f;
        if (!put) {
            g_to.Ask({along, inView}, board.frame);
        } else if (TwoIn(board)) {
            SetWord(board, kPlayer1 + kShipAlong, along);
            SetWord(board, kPlayer1 + kShipAcross, inView + View(board));
        } else {
            // (the view moved by the stick's share of the way: the game moves it speed x 0x50 / 0x130 a frame while the ship
            // goes speed across the field; not with the ship at the picture's side already, where that step alone takes the view on)
            const int speed = Signed(board, kPlayer1 + kAcrossSpeed);
            const int viewSpeed = speed * kViewSpeedTimes / kViewSpeedOver;
            const int viewNow = Word(board, kView), inViewNow = Word(board, kPlayer1 + kShipAcross) - viewNow;
            const bool shared = speed > viewSpeed && viewSpeed > 0 && g_to.to[1] != inViewNow;
            const double share = shared ? static_cast<double>(viewSpeed) / speed : 0;
            const int view = g_view.Put(g_view.Place(viewNow, 128), inViewNow, inView, g_to.to[1], share, kViewEdges, 128);
            SetWord(board, kPlayer1 + kShipAlong, along);
            SetWord(board, kPlayer1 + kShipAcross, inView + view);
            SetWord(board, kView, view);
            // (and the ship drawn with the view as its step leaves it)
            const int way = (g_to.to[1] > inView) - (g_to.to[1] < inView);
            const int after = shared ? g_view.word : std::clamp(view + way * viewSpeed, kViewEdges[0], kViewEdges[1]);
            SetWord(board, kViewDrawn, after & kWholePixels);
        }
        return true;
    }
    // Both ships have taken their steps (kBothMoved): with both in, each is put by the view as they leave it
    void BothMoved(Board &board) {
        if (!TwoIn(board)) {
            return;
        }
        PutOnceMoved(board, g_to, [&board](const std::array<int, 2> &to) {
            if (Steered(board)) {
                SetWord(board, bgaregga::kPlayer1 + bgaregga::kShipAlong, to[0]);
                SetWord(board, bgaregga::kPlayer1 + bgaregga::kShipAcross, to[1] + View(board));
            }
        });
    }
    Board *g_board = nullptr;
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        shmup::Facts f;
        // (a credit put in its memory leaves it at "insert coin": a coin as the board sees one wakes it)
        f.coinAtStart = true;
        f.stages = {"Stage 1 (Valley)", "Stage 2 (Plateau)", "Stage 3 (Factory)", "Stage 4 (Cloud)",
                    "Stage 5 (Plant)", "Stage 6 (Base)", "Stage 7 (Airport)"};
        // A real game's first stage's command: its stage word (the mode's byte, then the stage, 0 before the first) is
        // 0. The attract show's demonstration has the stage at 0x8F, and a later stage's command comes with the stage
        // before's number there
        f.newGame = shmup::HookAt(bgaregga::kMapCommand);
        f.stageWord = bgaregga::kMode;
        f.beginStage = shmup::HookAt(bgaregga::kStageStart);
        f.newGameStage = [](M68K &cpu, Board &board, int stage) {
            using namespace bgaregga;
            // (only the first stage's command as the script comes to it, the stage chosen a later one)
            if (stage <= 0 || stage >= kStages || cpu.a[5] != kStageScript[0] + 2) {
                return;
            }
            // The script sent on to the stage's own command, as if the stages before it were played: its map, tune,
            // enemies and boss; and the count one short of it (the stage's start adds the one)
            cpu.a[5] = kStageScript[stage] + 2;
            Byte(board, kStage) = static_cast<uint8_t>(stage);
        };
        f.ships = bgaregga::kShips;
        f.shipsKept = 1; // (the count is of the ships besides the one flown)
        f.bombs = bgaregga::kBombStock;
        f.bombsHeld = 1;
        f.safeFrames = bgaregga::kSafeFrames;
        f.safeFramesHeld = 2; // (1 after the game's own count that frame: its bit 1 clear, the ship as it looks)
        f.safeFramesBytes = 1;
        f.bossOn = [](const Board &board) {
            const uint8_t tune = board.ram[bgaregga::kTune & 0xFFFF];
            return tune == bgaregga::kBossTune || tune == bgaregga::kBigBossTune;
        };
        f.unlocks = {{bgaregga::kHiddenShips, 0xFF}};
        f.unlockWords = "the four hidden ships (Gain, Chitta, Miyamoto and Bornnam) on the select screen";
        f.hitBoxes = HitBoxes;
        f.hitKinds |= 1u << HitBox::Ground | 1u << HitBox::Shot;
        Game g = shmup::MakeGame(bgaregga::kCredits, f);
        // (the score by stage: while kStage is a stage of the seven, a player's game; the attract show's is 0x8F, and
        // the title's 0. Each mode, Harder, Extended..., keeps its own bests)
        g.score = [](const Board &board) -> long long {
            const uint8_t stage = board.ram[bgaregga::kStage & 0xFFFF];
            return stage >= 1 && stage <= bgaregga::kStages ? static_cast<long long>(Long(board, bgaregga::kScore)) : -1;
        };
        g.stage = [](const Board &board) {
            const uint8_t stage = board.ram[bgaregga::kStage & 0xFFFF];
            return stage >= 1 && stage <= bgaregga::kStages ? stage - 1 : -1;
        };
        g.mode = [](const Board &board) { return static_cast<int>(board.ram[bgaregga::kMode & 0xFFFF]); };
        g.stageNames = f.stages;
        // (the bullets drawn in another colour: only the picture, each player's own online, as M2's Rev.2016 has it)
        static const size_t bulletColourAt = g.features.size();
        g.features.push_back({"bullet_colour", "Display", "Bullet colour",
                              "The enemies' bullets drawn in shades of another colour, to stand out from the explosions and "
                              "the ground behind them. Only the picture changes: the game plays as ever.",
                              0, {"As the game has them", "Pink", "Cyan", "Green", "White"}});
        // (the gadgets, port/gadgets.h: the rank over time, from the game's easiest to its floor; the items to come)
        g.gadgets = {
            {"RANK", Gadget::Kind::Graph,
             [](const Board &board) {
                 int value, most;
                 if (!Rank(board, value, most)) {
                     return std::string();
                 }
                 const long long tenths = value * 1000LL / most;
                 return std::to_string(tenths / 10) + "." + std::to_string(tenths % 10) + "%";
             },
             Rank, 0xFF4070FFu},
            {"NEXT ITEM", Gadget::Kind::Words, NextItems},
        };
        // (the shared features, then: a bomb stock filled again is drawn again)
        static void (*const shared)(Board &, const std::vector<int> &) = g.beforeFrame;
        g.beforeFrame = [](Board &board, const std::vector<int> &values) {
            static constexpr uint32_t kTints[] = {0, 0xFF00FF, 0x40E8FF, 0x60FF60, 0xFFFFFF};
            const int colour = bulletColourAt < values.size() ? values[bulletColourAt] : 0;
            board.video.bulletTint = colour > 0 && colour < 5 ? kTints[colour] : 0;
            if (board.video.bulletTiles.empty()) {
                board.video.bulletTiles = BulletTiles(board);
            }
            const uint8_t before = Byte(board, bgaregga::kBombStock), safe = Byte(board, bgaregga::kSafeFrames);
            shared(board, values);
            if (Byte(board, bgaregga::kBombStock) != before) {
                Byte(board, bgaregga::kBombStockDrawn) = 0xFF;
            }
            // (a ship already hit, turned on now, is left to the game: its next one is out of harm)
            if (safe == bgaregga::kSafeHit) {
                Byte(board, bgaregga::kSafeFrames) = safe;
            }
        };
        g.moveShip = MoveShip;
        g.shipKept = [](Archive &ar) {
            ar.Pod(g_view);
            ar.Pod(g_to);
        };
        g.playersOwn = {{bgaregga::kPlayer1, bgaregga::kPlayer2, bgaregga::kPlayer2 - bgaregga::kPlayer1}};
        g.shipAt = ShipAt;
        static void (*const install)(Board &) = g.start;
        g.start = [](Board &board) {
            install(board);
            g_board = &board;
            AddHook(shmup::HookAt(bgaregga::kBothMoved), "bgaregga: both ships moved", [](M68K &) {
                BothMoved(*g_board);
                return false; // (the game's own code goes on)
            });
        };
        return g;
    }();
    return game;
}

} // namespace spelunk
