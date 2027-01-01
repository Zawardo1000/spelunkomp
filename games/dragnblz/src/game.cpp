// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Dragon Blaze: the game's own features (free play and the training features: runtime/psikyosh_game.h).
#include "dragnblz.h"

namespace spelunk {

namespace {
void HitBoxes(const Board &board, std::vector<HitBox> &out) {
    psikyosh::ReadHitLists(board, dragnblz::kHitLists, out);
}
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        using namespace dragnblz;
        Game g = shmup::MakeGame(kCredits, psikyosh::TrainingFacts({kCredits, kState, kBeginStage, kMode, kStage, kStagesPerLoop,
                                                                  kShips, kBombs, kSafeFrames, 0, {}, kBossOn, HitBoxes}));
        psikyosh::AddScoreByStage(g);
        psikyosh::TouchDirect(g, kShip, 0x308);
        return g;
    }();
    return game;
}

} // namespace spelunk
