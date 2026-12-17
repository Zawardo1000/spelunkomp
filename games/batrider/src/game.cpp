// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Armed Police Batrider: the game's own features (free play and the training features, from its facts: runtime/shmup.h).
#include "../../../runtime/native68k.h"
#include "../../../runtime/shmup.h"
#include "batrider.h"

namespace spelunk {

namespace {
    Board *g_board = nullptr;
    bool g_endlessTeam = false;
    size_t g_endlessAt = 0, g_harmAt = 0;
    bool g_wasOutOfHarm = false;

    uint32_t Word(const Board &board, uint32_t address) {
        address &= 0xFFFFFE;
        if (address < board.program.size()) {
            return static_cast<uint32_t>(board.program[address] << 8 | board.program[address + 1]);
        }
        if ((address & 0xFF0000) == 0x200000) {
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

    HitBox Box(const Board &board, uint32_t box, uint32_t along, uint32_t across, HitBox::Kind kind) {
        const uint32_t view = Word(board, batrider::kView);
        const float halfAlong = static_cast<float>(Signed(board, box)) / 128.0f, halfAcross = static_cast<float>(Signed(board, box + 4)) / 128.0f;
        const float x = static_cast<float>(static_cast<uint16_t>(along + Signed(board, box + 2))) / 128.0f; // (unsigned: up to 0x9F80)
        const float y = static_cast<float>(static_cast<int16_t>(across + Signed(board, box + 6) - view)) / 128.0f;
        return {x - halfAlong, y - halfAcross, x + halfAlong, y + halfAcross, kind};
    }

    // (a box found by two indexes into tables: the long at +table, then the word offsets the two indexes pick)
    uint32_t Look(const Board &board, uint32_t record, int table, int first, int second) {
        uint32_t at = Long(board, record + static_cast<uint32_t>(table)) & 0xFFFFFF;
        at += static_cast<uint32_t>(Signed(board, at + Word(board, record + static_cast<uint32_t>(first))));
        at += static_cast<uint32_t>(Signed(board, at + Word(board, record + static_cast<uint32_t>(second))));
        return at;
    }

    void HitBoxes(const Board &board, std::vector<HitBox> &out) {
        using namespace batrider;
        const uint32_t enemies = Word(board, kEnemyCount);
        for (uint32_t n = 0; n <= enemies && n < 96; n++) {
            const uint32_t at = kEnemies + n * kEnemySize;
            const uint8_t flags = board.ram[at & 0xFFFF];
            if (!(flags & (kHitsShip | kShotsHurt)) || (board.ram[(at + 1) & 0xFFFF] & kNotTested) ||
                board.ram[(at + kEnemyShown) & 0xFFFF] < board.ram[(at + kEnemyFrom) & 0xFFFF]) {
                continue;
            }
            const HitBox::Kind kind = flags & kHitsShip ? HitBox::Body : HitBox::Ground;
            const uint32_t along = Word(board, at + kEnemyAlong), across = Word(board, at + kEnemyAcross);
            uint32_t box = Long(board, at + kBoxes) & 0xFFFFFF;
            for (int i = 0; i < 16 && Word(board, box) != 0; i++, box += 8) {
                out.push_back(Box(board, box, along, across, kind));
            }
        }
        const uint32_t bullets = Word(board, kBulletCount);
        for (uint32_t n = 0; n <= bullets && n < 256; n++) {
            const uint32_t at = kBullets + n * kBulletSize;
            if (!(board.ram[at & 0xFFFF] & kHitsShip)) {
                continue;
            }
            const uint32_t box = Long(board, at + kBoxes) & 0xFFFFFF;
            if (Word(board, box) != 0) {
                out.push_back(Box(board, box, Word(board, at + kBulletAlong), Word(board, at + kBulletAcross), HitBox::Bullet));
            }
        }
        auto shots = [&](uint32_t from, int count, uint32_t out_) {
            if (!board.ram[out_ & 0xFFFF]) {
                return;
            }
            for (int n = 0; n < count; n++) {
                const uint32_t at = from + static_cast<uint32_t>(n * kShotSize);
                const uint32_t box = Long(board, at + kBoxes) & 0xFFFFFF;
                if ((board.ram[at & 0xFFFF] & kShotOn) && Word(board, box) != 0) {
                    out.push_back(Box(board, box, Word(board, at + kShotAlong), Word(board, at + kShotAcross), HitBox::Shot));
                }
            }
        };
        shots(kShots, kShotCount, kShotsOut);
        shots(kMoreShots, kMoreShotCount, kMoreShotsOut);
        if (board.ram[kSmallShotsOut & 0xFFFF]) {
            for (int n = 0; n < kSmallShotCount; n++) {
                const uint32_t at = kSmallShots + static_cast<uint32_t>(n * kSmallShotSize);
                if (!(board.ram[at & 0xFFFF] & kShotOn)) {
                    continue;
                }
                uint32_t box = Look(board, at, kSmallShotBoxes, kSmallShotLook1, kSmallShotLook2);
                for (int i = 0; i < 8 && Word(board, box) != 0; i++, box += 8) {
                    out.push_back(Box(board, box, Word(board, at + kSmallShotAlong), Word(board, at + kSmallShotAcross), HitBox::Shot));
                }
            }
        }
        if (Word(board, kPlayer1) & 0x8000) {
            uint32_t box = Look(board, kPlayer1, kShipBoxes, kShipLook1, kShipLook2);
            for (int i = 0; i < 8 && Word(board, box) != 0; i++, box += 8) {
                out.push_back(Box(board, box, Word(board, kPlayer1 + kShipAlong), Word(board, kPlayer1 + kShipAcross), HitBox::Ship));
            }
        }
    }

    // (the team goes round again: every pilot back, the first flown next, where the last was lost)
    bool PilotLost(M68K &c) {
        using namespace batrider;
        if (!g_endlessTeam || !g_board || c.d[7] != 0) {
            return false;
        }
        Board &b = *g_board;
        const uint32_t team = kPlayer1 + kTeam, count = b.ram[kTeamLast & 0xFFFF] + 1u;
        for (uint32_t i = 0; i < count && i < 8; i++) {
            b.ram[(team + i * 2 + 1) & 0xFFFF] &= 0xFE;
        }
        c.d[7] = 1;
        c.a[0] = team - 2; // (the next pilot, at 2(a0), is the first)
        return false;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        shmup::Facts f;
        // (a coin as the board sees one at Start)
        f.coinAtStart = true;
        f.stages = {"Stage 1 (M.City)", "Stage 2 (Airport)", "Stage 3 (Sky High)", "Stage 4 (S.System)",
                    "Stage 5 (High-Way)", "Stage 6 (Z.City)", "Stage 7 (Building)"};
        f.newGame = shmup::HookAt(batrider::kMapCommand);
        f.stageWord = batrider::kRound - 1;
        f.beginStage = shmup::HookAt(batrider::kStageBegins);
        f.newGameStage = [](M68K &cpu, Board &board, int stage) {
            using namespace batrider;
            if (stage <= 0 || stage >= kStages || cpu.a[5] != kStageScript[0] + 2 || (board.ram[kDemo & 0xFFFF] & 0x80)) {
                return;
            }
            cpu.a[5] = kStageScript[stage] + 2;
            board.ram[kRound & 0xFFFF] = static_cast<uint8_t>(stage);
        };
        f.bombs = batrider::kBombs;
        f.bombsHeld = 3;
        f.safeFrames = batrider::kInvulnerable;
        f.safeFramesHeld = 0xFF;
        f.safeFramesBytes = 1;
        f.hitBoxes = HitBoxes;
        f.hitKinds |= 1u << HitBox::Ground | 1u << HitBox::Shot;
        Game g = shmup::MakeGame(batrider::kCredits, f);
        for (size_t i = 0; i < g.features.size(); i++) {
            if (std::string(g.features[i].name) == "out_of_harm") {
                g_harmAt = i;
            }
        }
        // (the game's lives are its team's pilots: not a count the shared feature can keep)
        g_endlessAt = g.features.size();
        g.features.push_back({"endless_ships", kTrainingPage, "Ships never run out",
                              "A pilot lost is not counted to the end: after the team's last, the whole team flies again, and the game "
                              "never ends for want of a ship.",
                              0, {}});
        static void (*const shared)(Board &, const std::vector<int> &) = g.beforeFrame;
        g.beforeFrame = [](Board &board, const std::vector<int> &values) {
            shared(board, values);
            g_endlessTeam = values[g_endlessAt] != 0;
            // (out of harm turned off: the switch's own setting again)
            const bool outOfHarm = values[g_harmAt] != 0;
            if (g_wasOutOfHarm && !outOfHarm && board.frame >= 1200) {
                board.ram[batrider::kInvulnerable & 0xFFFF] = board.ram[batrider::kSwitches3 & 0xFFFF] & 0x10 ? 0xFF : 0;
            }
            g_wasOutOfHarm = outOfHarm;
        };
        static void (*const install)(Board &) = g.start;
        g.start = [](Board &board) {
            install(board);
            g_board = &board;
            AddHook(shmup::HookAt(batrider::kPilotLost), "batrider: a pilot lost", PilotLost);
        };
        return g;
    }();
    return game;
}

} // namespace spelunk
