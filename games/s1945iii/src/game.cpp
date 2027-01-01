// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Strikers 1945 III: the game's own features (free play and the training features: runtime/psikyosh_game.h).
#include "s1945iii.h"

namespace spelunk {

namespace {
void HitBoxes(const Board &board, std::vector<HitBox> &out) {
    psikyosh::ReadHitLists(board, s1945iii::kHitLists, out);
}
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        using namespace s1945iii;
        Game g = shmup::MakeGame(kCredits, psikyosh::TrainingFacts({kCredits, kState, kBeginStage, kMode, kStage, kStagesPerLoop,
                                                                  kShips, kBombs, kSafeFrames, kTune, {std::begin(kBossTunes), std::end(kBossTunes)}, 0, HitBoxes}));
        psikyosh::AddScoreByStage(g);
        psikyosh::TouchDirect(g, kShip, 0x2EC);
        return g;
    }();
    return game;
}

} // namespace spelunk
