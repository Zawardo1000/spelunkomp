// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Sol Divide: the game's own features (free play and the training features).
#include "../../../runtime/psikyosh_game.h"
#include "soldivid.h"

#include <iterator>

namespace spelunk {

namespace {
using namespace soldivid;

// The stages and the parts they are in, by the names on the game's map
struct Part {
    const char *name;
    uint8_t stage, part;
};
constexpr Part kParts[] = {
    {"Stage 1", 1, 0},
    {"Mattium", 3, 0},
    {"Mattium, the boss", 3, 1},
    {"Pandione", 4, 0},
    {"Pandione, the boss", 4, 1},
    {"Enhilt Nerva", 5, 0},
    {"Enhilt Nerva, the boss", 5, 1},
    {"Hell Island, part 1", 6, 0},
    {"Hell Island, part 2", 6, 1},
    {"Hell Island, part 3", 6, 2},
    {"The last battle, part 1", 7, 0},
    {"The last battle, part 2", 7, 1},
    {"The last battle, part 3", 7, 2},
};

// A new game, its first stage about to be played: the number is put at the stage chosen, and the routine over at once, so
// that the game goes on as from a first stage's end: by the map, which loads the stage. (Not as the game begins, state 1:
// that sets the players up for the first stage only, and a later one would have nobody in it)
bool ToStage(Board &board, int stage) {
    if (stage < 0 || stage >= static_cast<int>(std::size(kParts))) {
        return false;
    }
    auto byte = [&](uint32_t address) -> uint8_t & {
        board.cpu.NoteRamWrite(address);
        return board.ram[address & (SH3::kRamSize - 1)];
    };
    if (byte(kSecondOfTwo) && byte(kFirstOfTwo) == byte(kStage)) {
        byte(kSecondOfTwo) = 0; // (as was put below, and never the game's own doing)
        return false;
    }
    if (!byte(kPlayers) || byte(kStage) != 1 || byte(kStage + 1) != 0) {
        return false;
    }
    if (stage == 0) {
        return true;
    }
    byte(kStage) = kParts[stage].stage;
    byte(kStage + 1) = kParts[stage].part;
    // The two stages the players choose between: the map asks which unless the first of them is done, so it is said to
    // be until the stage is on, and the other one still comes after it
    if (kParts[stage].stage < kTwoDone) {
        byte(kSecondOfTwo) = 1;
        byte(kFirstOfTwo) = kParts[stage].stage;
    }
    for (uint32_t player : {kPlayer, kPlayer + kPlayerBytes}) {
        uint8_t &flags = byte(player + kFlags + 1);
        flags |= (flags & 1) ? kInStage : 0;
    }
    board.cpu.R[0] = kMap;
    board.cpu.PC = board.cpu.PR;
    return true;
}

void HitBoxes(const Board &board, std::vector<HitBox> &out) {
    const psikyosh::Ram m{board};
    for (int i = 0; i < std::min<int>(m.W(kBoxCount), 128); i++) {
        const uint32_t box = kBoxes + 24 * m.W(kBoxList + 2 * i), owner = m.L(box + 4);
        const int as = m.W(box + 22) >> 8, of = m.W(owner + 40);
        HitBox::Kind kind;
        if (as & kHits) {
            const bool players = of == kAPlayer || (of == kAShot && board.cpu.Sh2Code(m.L(owner + 84)) < kAnEnemysShot);
            kind = players ? HitBox::Shot : of == kAShot ? HitBox::Bullet : HitBox::Body;
        } else if ((as & kIsHit) && of != kAnItem) {
            kind = of == kAPlayer ? HitBox::Ship : HitBox::Ground;
        } else {
            continue;
        }
        const int size = m.W(box + 20);
        psikyosh::Add(out, m.S(m.L(box + 8)) + m.S(box + 16), m.S(m.L(box + 12)) + m.S(box + 18), size >> 8, size & 0xFF, kind);
    }
}

uint32_t LifeMost(const Board &board) {
    return psikyosh::Ram{board}.L(kLifeMost);
}
uint32_t MagicMost(const Board &board) {
    return psikyosh::Ram{board}.L(kMagicMost);
}
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        shmup::Facts f;
        for (const Part &part : kParts) {
            f.stages.push_back(part.name);
        }
        f.scriptStage = kPlayStage;
        f.toStage = ToStage;
        f.shipState = kState;
        f.shipStateFlown = kPlaying;
        f.beginWaitsFlown = true; // (the map comes first)
        f.safeFrames = kSafeFrames;
        f.safeFramesBytes = 1;
        f.safeFramesHeld = 30;
        f.fullGauges.push_back({"endless_life", "Life never runs out", "The life bar is filled again after each hit.", kLife, 0, 4, LifeMost});
        f.fullGauges.push_back({"endless_magic", "Magic never runs out", "The magic bar is filled again as it is used.", kMagic, 0, 4, MagicMost});
        f.bossWord = kBoss;
        f.hitBoxes = HitBoxes;
        f.hitTest = kHitTest;
        f.hitKinds |= 1u << HitBox::Ground | 1u << HitBox::Shot;
        Game g = shmup::MakeGame(kCredits, f);
        // (the score by stage: a real game's (kPlayers 0 in the attract show's demonstrations, which score too), while a
        // stage begins or is played, the map between stages or the continue's count is up; stages by their place in the
        // game: the third and fourth come in the order the player picks)
        static constexpr auto playing = [](const Board &board) {
            const uint32_t state = psikyosh::Ram{board}.L(kState);
            return board.ram[kPlayers & (SH3::kRamSize - 1)] != 0 && (state == kBegun || state == kPlaying || state == kMap || state == kContinueCount);
        };
        g.score = [](const Board &board) -> long long { return playing(board) ? static_cast<long long>(psikyosh::Ram{board}.L(kScore1)) : -1; };
        g.stage = [](const Board &board) {
            const int stage = board.ram[kStage & (SH3::kRamSize - 1)];
            if (!playing(board) || stage < 1 || stage == 2 || stage > 7) {
                return -1;
            }
            return stage == 1 ? 0 : stage == 3 || stage == 4 ? (stage == board.ram[kFirstOfTwo & (SH3::kRamSize - 1)] ? 1 : 2) : stage - 2;
        };
        for (int place = 1; place <= 6; place++) {
            g.stageNames.push_back("Stage " + std::to_string(place));
        }
        g.stageFollowed = false; // (the third and fourth stages come in the order the player picks)
        return g;
    }();
    return game;
}

} // namespace spelunk
