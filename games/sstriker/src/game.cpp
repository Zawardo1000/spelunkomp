// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Sorcer Striker: the game's own features (free play and hit boxes: runtime/shmup.h, runtime/raizing_boxes.h).
#include "../../../runtime/native68k.h"
#include "../../../runtime/raizing_boxes.h"
#include "../../../runtime/shmup.h"
#include "sstriker.h"

namespace spelunk {

namespace {
    const raizing::Places kPlaces = raizing::Places{sstriker::kSideBoxes, false, sstriker::kSideCount, sstriker::kPlayer1, sstriker::kPlayer2,
                                    sstriker::kObjects, sstriker::kObjectsEnd, sstriker::kBoxTables, sstriker::kShotTestBoxes};
    const Board *g_board = nullptr;
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        shmup::Facts f;
        // (a credit put in its memory leaves it at "insert coin": a coin as the board sees one wakes it)
        f.coinAtStart = true;
        f.hitBoxes = [](const Board &board, std::vector<HitBox> &out) { raizing::HitBoxes(board, kPlaces, out); };
        f.hitKinds |= 1u << HitBox::Ground | 1u << HitBox::Shot;
        Game g = shmup::MakeGame(sstriker::kCredits, f);
        // (the score by stage: player 1 in the game (the attract show's demonstrations set other bits) and the BCD score)
        static constexpr auto playing = [](const Board &board) { return (board.ram[sstriker::kPlayer1State & 0xFFFF] & 0x84) == 0x04; };
        g.score = [](const Board &board) -> long long { return playing(board) ? FromBcd(raizing::Long(board, sstriker::kScore1)) : -1; };
        g.stage = [](const Board &board) {
            const int stage = board.ram[sstriker::kStagesPlayed & 0xFFFF];
            return playing(board) && stage < sstriker::kStages ? stage : -1;
        };
        for (int i = 0; i < sstriker::kStages; i++) {
            g.stageNames.push_back(i < 6 ? "Stage " + std::to_string(i + 1) : "Loop 2, stage " + std::to_string(i - 5));
        }
        // (the shared hooks, then the game's own: which boxes each enemy's shot test used)
        static void (*const shared)(Board &) = g.start;
        g.start = [](Board &board) {
            shared(board);
            g_board = &board;
            raizing::g_testedFrame = ~0ull;
            AddHook(shmup::HookAt(sstriker::kShotTest), "sstriker: an enemy's shot test", [](M68K &cpu) {
                raizing::Tested(*g_board, cpu, kPlaces);
                return false; // (the routine itself runs)
            });
        };
        return g;
    }();
    return game;
}

} // namespace spelunk
