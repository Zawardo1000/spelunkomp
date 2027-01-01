// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Space Bomber: the game's own features (free play and the training features).
#include "../../../runtime/psikyosh_game.h"
#include "sbomber.h"

namespace spelunk {

namespace {
using namespace sbomber;

// A new game, its first stage about to begin: the world and part are put at the one chosen
bool ToStage(Board &board, int stage) {
    auto byte = [&](uint32_t address) -> uint8_t & { return board.ram[address & (SH3::kRamSize - 1)]; };
    if (byte(kWorld) || byte(kWorld + 1) || byte(kMode) || byte(kMode + 1)) {
        return false; // (a later stage of a game going on, or the attract show)
    }
    board.cpu.NoteRamWrite(kWorld);
    byte(kWorld) = static_cast<uint8_t>(stage / kPartsPerWorld);
    byte(kWorld + 1) = static_cast<uint8_t>(stage % kPartsPerWorld);
    return true;
}

void HitBoxes(const Board &board, std::vector<HitBox> &out) {
    const psikyosh::Ram m{board};
    auto groups = [&](uint32_t list, uint32_t first, uint32_t next, auto &&each) {
        uint32_t group = m.L(list);
        for (int n = 0; psikyosh::InRam(group) && n < 256; n++, group = m.L(group + next)) {
            uint32_t box = m.L(group + first);
            for (int k = 0; psikyosh::InRam(box) && k < 64; k++, box = m.L(box + 24)) {
                each(group, box);
            }
        }
    };
    auto add = [&](uint32_t box, HitBox::Kind kind) {
        psikyosh::Add(out, m.S(m.L(box + 8)) + m.S(box + 16), m.S(m.L(box + 12)) + m.S(box + 18), m.S(box + 20), m.S(box + 22), kind);
    };
    std::vector<uint32_t> bodies, touched;
    groups(kBodies, 0, 8, [&](uint32_t group, uint32_t box) {
        bodies.push_back(group);
        add(box, HitBox::Body);
    });
    groups(kTouched, 24, 32, [&](uint32_t group, uint32_t box) {
        if (m.L(box) != kOfItem && std::find(bodies.begin(), bodies.end(), group) == bodies.end()) {
            touched.push_back(group);
            add(box, HitBox::Body);
        }
    });
    bodies.insert(bodies.end(), touched.begin(), touched.end());
    groups(kTargets, 12, 20, [&](uint32_t group, uint32_t box) {
        if (std::find(bodies.begin(), bodies.end(), group) == bodies.end()) {
            add(box, HitBox::Ground);
        }
    });
    groups(kAttacks, 0, 8, [&](uint32_t, uint32_t box) { add(box, HitBox::Shot); });
    for (int i = 0; i < std::min<int>(m.W(kBulletCount), 256); i++) {
        const uint32_t b = kBullets + m.W(kBulletList + 2 * i) * kBulletBytes;
        const uint32_t box = kBulletBoxes + 8 * m.W(b + 40);
        psikyosh::Add(out, m.S(b) + m.S(box), m.S(b + 4) + m.S(box + 2), m.S(box + 4), m.S(box + 6), HitBox::Bullet);
    }
    groups(kShipHit, 12, 20, [&](uint32_t, uint32_t box) {
        if (m.L(box) == kOfShip) { // (a charged shot that clears the screen is in the list too)
            add(box, HitBox::Ship);
        }
    });
}
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        shmup::Facts f;
        for (int i = 0; i < kWorlds * kPartsPerWorld; i++) {
            f.stages.push_back("World " + std::to_string(i / kPartsPerWorld + 1) + "-" + std::to_string(i % kPartsPerWorld + 1));
        }
        f.scriptStage = kBeginStage;
        f.toStage = ToStage;
        f.shipState = kState;
        f.shipStateFlown = psikyosh::kPlaying;
        f.ships = kShips;
        f.shipsBytes = 2;
        f.shipsKept = 2; // (the count has the ship flown in it: the game ends as it goes to 0)
        f.safeFrames = kSafeFrames;
        f.safeFramesBytes = 2;
        f.safeFramesHeld = 0x20;
        f.hitBoxes = HitBoxes;
        f.hitTest = kHitTest;
        f.hitKinds |= 1u << HitBox::Ground | 1u << HitBox::Shot;
        Game g = shmup::MakeGame(kCredits, f);
        // (1:1's test of a stage played, a real game's: the state and the mode, as the other games' TrainingFacts has them)
        static const psikyosh::Places places = {kCredits, kState, kBeginStage, kMode, kWorld, kPartsPerWorld, kShips, 0, kSafeFrames, 0, {}};
        psikyosh::g_places = &places;
        psikyosh::TouchDirect(g, kShip, 0x15C);
        // (the score by stage, as the other Psikyo SH-2 games': the state 0 all through the attract show, its
        // demonstrations too, and 2 from a game's end; the score is 4 bytes after the ships)
        static constexpr auto playing = [](const Board &board) {
            const uint32_t state = psikyosh::Ram{board}.L(kState);
            return state != 0 && state != 2;
        };
        g.score = [](const Board &board) -> long long { return playing(board) ? static_cast<long long>(psikyosh::Ram{board}.L(kScore1)) : -1; };
        g.stage = [](const Board &board) {
            const uint8_t world = board.ram[kWorld & (SH3::kRamSize - 1)], part = board.ram[(kWorld + 1) & (SH3::kRamSize - 1)];
            return playing(board) && world < kWorlds && part < kPartsPerWorld ? world * kPartsPerWorld + part : -1;
        };
        g.stageNames = f.stages;
        g.stageFollowed = false; // (the worlds come in an order the player picks: the number is not which world is there)
        return g;
    }();
    return game;
}

} // namespace spelunk
