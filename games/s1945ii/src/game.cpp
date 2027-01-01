// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Strikers 1945 II: the game's own features (free play and the training features: runtime/psikyosh_game.h).
#include "../../../runtime/psikyosh_game.h"
#include "s1945ii.h"

namespace spelunk {

namespace {
void HitBoxes(const Board &board, std::vector<HitBox> &out) {
    using namespace s1945ii;
    const psikyosh::Ram m{board};
    for (int i = 0; i < std::min<int>(m.W(kBoxCount), 256); i++) {
        const uint32_t box = kBoxes + 28 * m.W(kBoxList + 2 * i), of = m.L(box);
        const int as = m.W(box + 24);
        HitBox::Kind kind;
        if (of == kOfShip && (as & 2)) {
            kind = HitBox::Ship; // (its third box, as 4, is what items and the enemies' bodies touch: no bullet is tested with it)
        } else if (of == kOfEnemy && (as & 6)) {
            kind = (as & 4) ? HitBox::Body : HitBox::Ground;
        } else if (of == kOfBullet) {
            kind = HitBox::Bullet;
        } else if (of == kOfShot) {
            kind = HitBox::Shot;
        } else {
            continue;
        }
        psikyosh::Add(out, m.S(m.L(box + 8)) + m.S(box + 16), m.S(m.L(box + 12)) + m.S(box + 18), m.S(box + 20), m.S(box + 22), kind);
    }
}
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        using namespace s1945ii;
        Game g = shmup::MakeGame(kCredits, psikyosh::TrainingFacts({kCredits, kState, kBeginStage, kMode, kStage, kStagesPerLoop,
                                                                  kShips, kBombs, kSafeFrames, kTune, {std::begin(kBossTunes), std::end(kBossTunes)}, 0, HitBoxes, kHitTest}));
        psikyosh::AddScoreByStage(g);
        psikyosh::TouchDirect(g, kShip, 0x9C);
        return g;
    }();
    return game;
}

} // namespace spelunk
