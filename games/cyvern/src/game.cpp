// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Cyvern: The Dragon Weapons — free play, stage select, boss skip, training features and hit boxes.
#include "cyvern.h"

namespace spelunk {

namespace {
uint32_t Ram32(const Board &b, uint32_t a) {
    const size_t o = a & (SH3::kRamSize - 1);
    return (uint32_t(b.ram[o]) << 24) | (uint32_t(b.ram[o + 1]) << 16) | (uint32_t(b.ram[o + 2]) << 8) | b.ram[o + 3];
}
uint8_t Ram8(const Board &b, uint32_t a) {
    return b.ram[a & (SH3::kRamSize - 1)];
}
void WriteRam32(Board &b, uint32_t a, uint32_t v) {
    const size_t o = a & (SH3::kRamSize - 1);
    b.ram[o] = static_cast<uint8_t>(v >> 24);
    b.ram[o + 1] = static_cast<uint8_t>(v >> 16);
    b.ram[o + 2] = static_cast<uint8_t>(v >> 8);
    b.ram[o + 3] = static_cast<uint8_t>(v);
    b.cpu.NoteRamWrite(a);
}
uint32_t Rom32(const Board &b, uint32_t a) {
    if (a < 0x04000000u || a + 4 > 0x04000000u + b.program.size()) {
        return 0;
    }
    const size_t o = a - 0x04000000u;
    return (uint32_t(b.program[o]) << 24) | (uint32_t(b.program[o + 1]) << 16) | (uint32_t(b.program[o + 2]) << 8) | b.program[o + 3];
}
bool InRam(uint32_t a) {
    return a >= 0x06000000u && a + 0x40 <= 0x06000000u + SH3::kRamSize;
}

bool ToStage(Board &board, int stage) {
    using namespace cyvern;
    const bool playing = Ram32(board, kStateP1) == 1 || Ram32(board, kStateP2) == 1;
    if (!playing || Ram32(board, kStage) != 1) {
        return false;
    }
    WriteRam32(board, kStage, static_cast<uint32_t>(stage + 1));
    return true;
}

void EmitObjBox(const Board &b, uint32_t obj, uint32_t boxWordOff, int32_t camX, int32_t camY,
                HitBox::Kind kind, bool checkHurtPlayer, bool &outHurtsPlayer, std::vector<HitBox> &out) {
    const uint32_t word = Ram32(b, obj + boxWordOff);
    const uint32_t idx = word & 0xFFFFu;
    const uint32_t flip = word >> 16;
    const int32_t entryPtr = static_cast<int32_t>(Rom32(b, cyvern::kHitboxTable + idx * 4u));
    if (entryPtr <= 0x04000000 || static_cast<uint32_t>(entryPtr) + 16u > 0x04000000u + b.program.size()) {
        return;
    }
    const uint32_t e = static_cast<uint32_t>(entryPtr);
    const int32_t rawY = static_cast<int32_t>(Rom32(b, e + 0));
    const int32_t rawX = static_cast<int32_t>(Rom32(b, e + 4));
    const uint32_t hitMask = Rom32(b, e + 12);
    outHurtsPlayer = (hitMask & 1u) != 0;
    if (checkHurtPlayer && !outHurtsPlayer) {
        return;
    }
    const float halfH = static_cast<float>(rawY & 0xFFFF);
    const float halfW = static_cast<float>(rawX & 0xFFFF);
    if (halfH <= 0.0f || halfW <= 0.0f) {
        return;
    }
    const int32_t wx = static_cast<int32_t>(Ram32(b, obj + 0x30));
    const int32_t wy = static_cast<int32_t>(Ram32(b, obj + 0x34));
    const int32_t cy = wy + ((flip & 2u) ? -rawY : rawY);
    const int32_t cx = wx + ((flip & 1u) ? -rawX : rawX);
    const float bx = static_cast<float>(cy - camY) / 65536.0f;
    const float by = static_cast<float>(cx - camX) / 65536.0f;
    out.push_back({bx - halfH, by - halfW, bx + halfH, by + halfW, kind});
}

void HitBoxes(const Board &b, std::vector<HitBox> &out) {
    using namespace cyvern;
    if (Ram32(b, kStateP1) != 1 && Ram32(b, kStateP2) != 1) {
        return;
    }
    const int32_t camX = static_cast<int32_t>(Ram32(b, kEngine + 0x10));
    const int32_t camY = static_cast<int32_t>(Ram32(b, kEngine + 0x14));
    bool hurts = false;

    // Enemies and ground targets
    auto walkEnemies = [&](uint32_t listAddr) {
        for (int i = 0; i < 256; i++) {
            const int32_t ptr = static_cast<int32_t>(Ram32(b, listAddr + static_cast<uint32_t>(i) * 4u));
            if (ptr <= 0 || !InRam(static_cast<uint32_t>(ptr))) {
                break;
            }
            const uint32_t obj = static_cast<uint32_t>(ptr);
            const uint8_t fl = Ram8(b, obj);
            if (!(fl & 0x20u)) {
                continue;
            }
            if (fl & 0x02u) {
                const size_t before = out.size();
                EmitObjBox(b, obj, 0x24, camX, camY, HitBox::Body, false, hurts, out);
                if (out.size() > before && !hurts) {
                    out.back().kind = HitBox::Ground;
                }
            }
            if (fl & 0x04u) {
                EmitObjBox(b, obj, 0x28, camX, camY, HitBox::Ground, false, hurts, out);
            }
        }
    };
    walkEnemies(kEnemyList1);
    walkEnemies(kEnemyList2);

    // Player shots and bombs
    auto walkPool = [&](uint32_t base, int count) {
        for (int i = 0; i < count; i++) {
            const uint32_t obj = base + static_cast<uint32_t>(i) * 0x100u;
            if (Ram32(b, obj + 0x10) != 0 && (Ram8(b, obj) & 0x22u) == 0x22u) {
                EmitObjBox(b, obj, 0x24, camX, camY, HitBox::Shot, false, hurts, out);
            }
        }
    };
    walkPool(kShotsP1, 66);
    walkPool(kShotsP2, 66);
    if (Ram32(b, kEngine + 0x04) != 0) {
        walkPool(kBombsPool, 6);
    }

    // Enemy bullets
    for (int i = 0; i < 256; i++) {
        const int32_t ptr = static_cast<int32_t>(Ram32(b, kBulletList + static_cast<uint32_t>(i) * 4u));
        if (ptr <= 0 || !InRam(static_cast<uint32_t>(ptr))) {
            break;
        }
        const uint32_t obj = static_cast<uint32_t>(ptr);
        if ((Ram8(b, obj) & 0x22u) == 0x22u) {
            EmitObjBox(b, obj, 0x24, camX, camY, HitBox::Bullet, true, hurts, out);
        }
    }

    // Player ships
    for (uint32_t ship : {kShipP1, kShipP2}) {
        if (Ram32(b, ship + 0x10) != 0) {
            EmitObjBox(b, ship, 0x24, camX, camY, HitBox::Ship, false, hurts, out);
        }
    }
}
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        using namespace cyvern;
        shmup::Facts f;
        f.stages = {"Stage 1", "Stage 2", "Stage 3", "Stage 4", "Stage 5"};
        f.scriptStage = kBeginStage;
        f.toStage = ToStage;
        f.shipState = kStateP1;
        f.shipStateFlown = 1;
        f.ships = kShips;
        f.shipsBytes = 4;
        f.shipsKept = 1;
        f.bombs = kBombs;
        f.bombsHeld = 2;
        f.safeFrames = kSafeFrames;
        f.safeFramesBytes = 4;
        f.safeFramesHeld = 0x40;
        f.tuneByte = kTune;
        f.bossTunes.assign(std::begin(kBossTunes), std::end(kBossTunes));
        f.hitTest = kHitTest;
        f.hitBoxes = HitBoxes;
        f.hitKinds |= (1u << HitBox::Ground) | (1u << HitBox::Shot);
        Game g = shmup::MakeGame(kCredits, f);
        // (the score by stage: while player 1's state is not the title's 0, a stage of the five begun; the attract show's
        // demonstration has it 0)
        static constexpr auto playing = [](const Board &board) {
            const uint32_t stage = Ram32(board, kStage);
            return Ram32(board, kStateP1) != 0 && stage >= 1 && stage <= 5;
        };
        g.score = [](const Board &board) -> long long { return playing(board) ? FromBcd(Ram32(board, kScore1)) : -1; };
        g.stage = [](const Board &board) { return playing(board) ? static_cast<int>(Ram32(board, kStage)) - 1 : -1; };
        g.stageNames = f.stages;
        return g;
    }();
    return game;
}

} // namespace spelunk
