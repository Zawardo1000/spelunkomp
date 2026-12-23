// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Japhei, Tommy McLeroy. Part of spelunkomp.
// Sengeki Striker — free play, stage select, boss skip, training features and hit boxes.
#include "sengekis.h"

namespace spelunk {

namespace {
uint32_t Ram32(const Board &b, uint32_t a) {
    const size_t o = a & (SH3::kRamSize - 1);
    return (uint32_t(b.ram[o]) << 24) | (uint32_t(b.ram[o + 1]) << 16) | (uint32_t(b.ram[o + 2]) << 8) | b.ram[o + 3];
}
uint16_t Ram16(const Board &b, uint32_t a) {
    const size_t o = a & (SH3::kRamSize - 1);
    return static_cast<uint16_t>((b.ram[o] << 8) | b.ram[o + 1]);
}
int16_t RamS16(const Board &b, uint32_t a) {
    return static_cast<int16_t>(Ram16(b, a));
}
void WriteRam32(Board &b, uint32_t a, uint32_t v) {
    const size_t o = a & (SH3::kRamSize - 1);
    b.ram[o] = static_cast<uint8_t>(v >> 24);
    b.ram[o + 1] = static_cast<uint8_t>(v >> 16);
    b.ram[o + 2] = static_cast<uint8_t>(v >> 8);
    b.ram[o + 3] = static_cast<uint8_t>(v);
    b.cpu.NoteRamWrite(a);
}
void WriteRam16(Board &b, uint32_t a, uint16_t v) {
    const size_t o = a & (SH3::kRamSize - 1);
    b.ram[o] = static_cast<uint8_t>(v >> 8);
    b.ram[o + 1] = static_cast<uint8_t>(v);
    b.cpu.NoteRamWrite(a);
}

bool ToStage(Board &board, int stage) {
    using namespace sengekis;
    if (Ram32(board, kInGame) != 1 || Ram32(board, kStage) != 0 || Ram32(board, kLoop) != 0) {
        return false;
    }
    const uint32_t st = static_cast<uint32_t>(stage % kStagesPerLoop);
    WriteRam32(board, kStage, st);
    WriteRam32(board, kLoop, static_cast<uint32_t>(stage / kStagesPerLoop));
    board.cpu.R[4] = st;
    return true;
}

void SafeSwitch(Board &board, bool on) {
    using namespace sengekis;
    if (Ram32(board, kInGame) != 1) {
        return;
    }
    const int16_t hp = RamS16(board, kShipP1 + 0x1C);
    if (on) {
        if (hp > 0) {
            WriteRam16(board, kShipP1 + 0x1C, 0x0100u);
        }
    } else if (hp > 1) {
        WriteRam16(board, kShipP1 + 0x1C, 1u);
    }
}

void EmitSlot(const Board &b, int slot, HitBox::Kind kind, bool pointMin, std::vector<HitBox> &out) {
    const uint32_t obj = sengekis::kObjects + static_cast<uint32_t>(slot) * sengekis::kObjectStride;
    const uint16_t flag = Ram16(b, obj + 0x00);
    if (flag == 0 || RamS16(b, obj + 0x1C) <= 0) {
        return;
    }
    if (kind == HitBox::Body && flag >= 0x006Cu && flag <= 0x006Fu) {
        return; // powerup items (P/L/V/B)
    }
    const int gx0 = RamS16(b, obj + 0x1E);
    const int gx1 = RamS16(b, obj + 0x20);
    const int gy1 = RamS16(b, obj + 0x22);
    const int gy0 = RamS16(b, obj + 0x24);
    if ((gx0 | gx1 | gy0 | gy1) == 0) {
        return;
    }
    float bx0 = static_cast<float>(320 - gy1);
    float bx1 = static_cast<float>(320 - gy0);
    float by0 = static_cast<float>(240 - gx1);
    float by1 = static_cast<float>(240 - gx0);
    if (pointMin && bx1 - bx0 < 2.0f && by1 - by0 < 2.0f) {
        bx0 -= 1.0f;
        bx1 += 1.0f;
        by0 -= 1.0f;
        by1 += 1.0f;
    }
    if (bx1 > bx0 && by1 > by0) {
        out.push_back({bx0, by0, bx1, by1, kind});
    }
}

void HitBoxes(const Board &b, std::vector<HitBox> &out) {
    if (Ram32(b, sengekis::kInGame) != 1) {
        return;
    }
    for (int s = 422; s <= 501; s++) {
        EmitSlot(b, s, HitBox::Body, false, out);
    }
    for (int s = 32; s <= 175; s++) {
        EmitSlot(b, s, HitBox::Shot, false, out);
    }
    for (int s = 176; s <= 421; s++) {
        EmitSlot(b, s, HitBox::Bullet, true, out);
    }
    EmitSlot(b, 510, HitBox::Ship, false, out);
    EmitSlot(b, 511, HitBox::Ship, false, out);
}
bool BossOn(const Board &b) {
    // Scan all 8 sound driver channels (0x060DADE0, stride 0x40) for Boss BGM 0x8006
    for (int ch = 0; ch < 8; ch++) {
        if (Ram16(b, 0x060DADE0u + static_cast<uint32_t>(ch) * 0x40u) == 0x8006u) {
            return true;
        }
    }
    return false;
}

// Respawn in place, by Japhei, who made it for their own port (there the branch at 0x0600CAFC taken out; here a hook
// where it goes, which sets what it skips). From stage 3 on the game then goes on as it does in stages 1 and 2
bool g_respawn = false;

recomp::FeatureInfo RespawnFeature() {
    return {"respawn_in_place", spelunk::kModsPage, "Respawn in place",
            "From stage 3 on, a ship lost is replaced where it was lost and the stage goes on, as the game does in "
            "stages 1 and 2 and against the bosses; a continue too. Off: as the board, back to the start of the section. By "
            "Japhei.",
            0, {}};
}
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        using namespace sengekis;
        shmup::Facts f;
        for (int i = 0; i < kStagesPerLoop * 2; i++) {
            f.stages.push_back("Stage " + std::to_string(i / kStagesPerLoop + 1) + "-" + std::to_string(i % kStagesPerLoop + 1));
        }
        f.scriptStage = kBeginStage;
        f.toStage = ToStage;
        f.shipState = kInGame;
        f.shipStateFlown = 1;
        f.ships = kShips;
        f.shipsBytes = 2;
        f.shipsKept = 2;
        f.bombs = kBombs;
        f.bombsHeld = 3;
        f.safeSwitch = SafeSwitch;
        f.bossOn = BossOn;
        f.hitBoxes = HitBoxes;
        f.hitKinds |= (1u << HitBox::Shot);
        Game g = shmup::MakeGame(kCredits, f);
        // (the score by stage: from a game's start to its end; 0 all through the attract show)
        g.score = [](const Board &board) -> long long { return Ram32(board, kInGame) == 1 ? static_cast<long long>(Ram32(board, kScore1)) : -1; };
        g.stage = [](const Board &board) {
            const uint32_t stage = Ram32(board, kStage), loop = Ram32(board, kLoop);
            return Ram32(board, kInGame) == 1 && stage < kStagesPerLoop && loop < 2 ? static_cast<int>(loop * kStagesPerLoop + stage) : -1;
        };
        g.stageNames = f.stages;
        static const size_t respawnAt = g.features.size();
        g.features.push_back(RespawnFeature());
        static void (*const shared)(Board &, const std::vector<int> &) = g.beforeFrame;
        g.beforeFrame = [](Board &board, const std::vector<int> &values) {
            g_respawn = respawnAt < values.size() && values[respawnAt] != 0;
            shared(board, values);
        };
        static void (*const install)(Board &) = g.start;
        g.start = [](Board &board) {
            install(board);
            board.cpu.SetNativeCall(kSectionStage, [](SH3 &, void *context) {
                Board &b = *static_cast<Board *>(context);
                if (g_respawn && Ram32(b, kPlaying) == 0) {
                    WriteRam32(b, kPlaying, 1);
                }
                return false; // (the game's own code goes on)
            }, &board);
        };
        return g;
    }();
    return game;
}

bool BossOn(const Board &b) {
    // Scan all 8 sound driver channels (0x060DADE0, stride 0x40) for Boss BGM 0x8006
    for (int ch = 0; ch < 8; ch++) {
        if (Ram16(b, 0x060DADE0u + static_cast<uint32_t>(ch) * 0x40u) == 0x8006u) {
            return true;
        }
    }
    return false;
}
} // namespace spelunk
