// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// What the two versions of Viper Phase 1 (the first and the New Version) share: the engine the Raiden Fighters games were
// made from (runtime/raiden_fighters.h, whose readers of the board's memory are used here), with its own objects, groups and
// camera. Each version's names header gives its places (Places below, with how each was found); the free play, the ship
// out of harm, the hit boxes, the stages, the score and touch movement 1:1 are here, from those.
#pragma once

#include "as_player.h"
#include "raiden_fighters.h"

namespace spelunk::viper {

using fighters::Byte, fighters::Dword, fighters::IsObject, fighters::Long, fighters::ProgramDword, fighters::PutLong, fighters::Signed,
    fighters::Word;

// A version's places in its program and its work RAM
struct Places {
    // The settings' FREE PLAY (a byte, 0 or not) in RAM, and where it is in the battery RAM
    uint32_t freePlay, freePlayKept;
    // The program's places: a new game's first map about to be loaded, where the frame comes to its collision tests (they
    // are made every other frame, against the groups the frame before filled: passed every frame), the routine the camera's
    // calls first while it follows the players, its way across just chosen (the word at cameraWay), its step across about
    // to be kept (EBP the camera, AX the step)
    uint32_t newGame, collisions, following, cameraChosen, cameraWent, cameraWay;
    // Where the steered ship's step by the stick comes back (EBP the ship), the camera having taken its own
    uint32_t shipStepped;
    // Each player's ship's routine as it flies, and as it comes in from below, and its three controls while the player steers it
    uint32_t shipFlying[2], shipComing[2], shipSteered[3];
    // The groups' counts (a word each) and the program's table of their lists (the first entry of each is at +4)
    uint32_t groupCounts, groupLists;
    // The map (a word, 1 the first), the rank and the program's table of each map's first rank, the attract show's step
    // (a word, 0 in a game), the music playing (a byte), who began the game (bit 0 player 1)
    uint32_t map, ranks, attractStep, music, began;
    // The size of a player's record, and in it the ships and the bombs
    uint32_t playerSize, ships, bombs;
    // Whether this music is a boss's
    bool (*bossMusic)(uint8_t music);
};

// --- The same in both versions ---
// The loop (a byte, 0 the first time round), the rank (a byte) and the scroll (two words: across, along)
constexpr uint32_t kLoop = 0x1E2BD, kRank = 0x1E2BC, kScroll = 0x1E284;
// The players' records: player 1's, and in each: whether the player is in (a word, 1), the ship's object, the score
constexpr uint32_t kPlayer1 = 0x1E4B4, kIn = 0, kShipObject = 4, kScore = 8;
// The objects are Raiden Fighters' but for their last bytes: +0x36 the hit points (a word), +0x47 the group, +0xD4 the control
constexpr uint32_t kHitPoints = 0x36, kObjectGroup = 0x47, kControl = 0xD4;
constexpr uint32_t kShipAcross = 0xC, kShipAlong = 0x10;
// The groups an object is tested in (the program's tests, after Places::collisions, say which against which):
//   2, 3    player 1's ship and player 2's: against 7, 9, 10 and 13
//   4, 5    their shots: against 7, 8, 13 and 14
//   6       bombs and what is fired as they are: against 7, 8, 9, 13 and 14
//   7       enemies in the air; 8 on the ground; 9 bullets; 10 pick-ups
//   11, 12  a ship that is safe (just come in, or the attract show's own): against the pick-ups alone
//   13, 14  bodies in the air and on the ground that are tested against their own kind too
constexpr uint8_t kShipGroup = 2, kSafeGroup = 11;
// The camera is the first object: across, it goes a pixel a frame the way the ship went the frame before (none while it
// stood still) and stops between these; along, with the map
constexpr uint32_t kCamera = 0x1000, kCameraAcross = 0xC, kCameraAlong = 0x12, kCameraDrawn = 0x46;
constexpr int kCameraEdges[2] = {2, 0x5E};
// The ship's place in the picture is held within these
constexpr int kAcrossEdges[2] = {8, 0xE8}, kAlongEdges[2] = {0x10, 0x130};

// The three layers' maps in RAM (as the game's own clearing of them has them)
constexpr uint32_t kLayers = 0x38000, kLayersEnd = 0x39800;

// The maps are played in order, 1 to 9: stage 4 is two of them (4 and 5: the program's table of the stages' figures,
// 1 2 3 4 4 5 6 7 8), so there are 8 stages; 10 is the flight between the loops
constexpr int kStagesPerLoop = 8;
constexpr int MapOf(int stage) {
    return stage < 4 ? stage + 1 : stage + 2;
}
inline int StageOf(int map) {
    return map < 1 || map > 9 ? -1 : map < 5 ? map - 1 : map - 2;
}

template <const Places &P>
void FreePlay(Board &board, bool on) {
    static bool was = false;
    if (board.frame < 10) {
        return; // (the game reads its settings as it starts)
    }
    if (on) {
        board.ram[P.freePlay] = 1;
    } else if (was) {
        board.ram[P.freePlay] = board.Nvram()[P.freePlayKept];
    }
    was = on;
}

// The ship (while its routine is the flying one) put in its player's safe group, where the attract show's demonstration has
// it; put back when the feature is turned off (only a ship we put there is safe with the flying routine)
template <const Places &P>
void OutOfHarm(Board &board, bool on) {
    for (uint32_t player = 0; player < 2; player++) {
        const uint32_t record = kPlayer1 + player * P.playerSize, ship = Dword(board, record + kShipObject);
        if (Word(board, record + kIn) != 1 || Word(board, P.attractStep) != 0 || !IsObject(ship) || Dword(board, ship) != P.shipFlying[player]) {
            continue;
        }
        uint8_t &group = board.ram[ship + kObjectGroup];
        const uint8_t own = static_cast<uint8_t>(kShipGroup + player), safe = static_cast<uint8_t>(kSafeGroup + player);
        if (group == (on ? own : safe)) {
            group = on ? safe : own;
        }
    }
}

// The game's lists of what can be hit, as its tests see them (the boxes' places as in runtime/raiden_fighters.h)
template <const Places &P>
void HitBoxes(const Board &board, std::vector<HitBox> &out) {
    const int scrollX = Signed(board, kScroll), scrollY = Signed(board, kScroll + 2);
    for (uint32_t group = 2; group <= 14; group++) {
        HitBox::Kind kind = HitBox::Body;
        switch (group) {
        case 2:
        case 3:
        case 11:
        case 12: kind = HitBox::Ship; break;
        case 4:
        case 5:
        case 6: kind = HitBox::Shot; break;
        case 8:
        case 14: kind = HitBox::Ground; break;
        case 9: kind = HitBox::Bullet; break;
        case 10: continue; // (pick-ups)
        default: break;
        }
        const uint32_t list = ProgramDword(board, P.groupLists + group * 4);
        const uint32_t count = std::min<uint32_t>(Word(board, P.groupCounts + group * 2), 255);
        for (uint32_t i = 1; i <= count; i++) {
            const uint32_t object = Dword(board, list + i * 4);
            if (!IsObject(object) || (kind != HitBox::Ship && kind != HitBox::Shot && Signed(board, object + kHitPoints) < 1)) {
                continue; // (nothing is tested against what has no hit points left)
            }
            out.push_back({static_cast<float>(Signed(board, object + 0x26) - scrollY), static_cast<float>(Signed(board, object + 0x24) - scrollX),
                           static_cast<float>(Signed(board, object + 0x2A) + 1 - scrollY),
                           static_cast<float>(Signed(board, object + 0x28) + 1 - scrollX), kind});
        }
    }
}

// --- Touch movement 1:1 ---
// Player 1's ship steered by the player: in a game, player 1 alone in, the ship not coming in, the camera there
template <const Places &P>
uint32_t SteeredShip(const Board &board) {
    if (Word(board, P.attractStep) != 0 || Word(board, kPlayer1 + kIn) != 1 ||
        Byte(board, kCamera + kCameraDrawn) != 1) {
        return 0;
    }
    const uint32_t ship = Dword(board, kPlayer1 + kShipObject);
    if (!IsObject(ship) || Dword(board, ship) == P.shipComing[0] || Dword(board, ship) == P.shipComing[1]) {
        return 0;
    }
    const uint32_t control = Dword(board, ship + kControl);
    return control == P.shipSteered[0] || control == P.shipSteered[1] || control == P.shipSteered[2] ? ship : 0;
}
template <const Places &P>
bool Following(const Board &board) {
    const uint32_t at = Dword(board, kCamera + kControl) - 0x200000;
    return at + 5 <= board.program.size() && board.program[at] == 0xE8 && at + 0x200000 + 5 + ProgramDword(board, at + 0x200000 + 1) == P.following;
}
template <const Places &P>
bool ShipAt(const Board &board, float &x, float &y) {
    const uint32_t ship = SteeredShip<P>(board);
    if (!ship) {
        return false;
    }
    x = static_cast<float>(Long(board, ship + kShipAlong)) / 65536.0f - static_cast<float>(Signed(board, kCamera + kCameraAlong));
    y = static_cast<float>(Long(board, ship + kShipAcross)) / 65536.0f - static_cast<float>(Long(board, kCamera + kCameraAcross) >> 16);
    return true;
}
// The camera is ours for the frame the ship was put in and the one after, whose step would go by the way the stick took the
// ship: its own step left out, and what it went counted from where it was drawn last, so that the backgrounds that go by
// that step go with it
struct Touched {
    int cameraHeld = 0;
    // The ship put, its next step by the stick to be left out (the stick is read before the step: the ship would go on
    // from where it was put)
    uint32_t ship = 0;
    float to[2] = {0, 0}; // (where the ship was last asked to be)
};
inline Touched g_touched;
// The ship where it was last asked to be in the picture, as the camera is
inline void PutShip(Board &board, uint32_t ship) {
    const auto fixed = [](float f) { return static_cast<int32_t>(std::lround(f * 65536.0f)); };
    PutLong(board, ship + kShipAcross, fixed(g_touched.to[1]) + (Long(board, kCamera + kCameraAcross) >> 16) * 65536);
    PutLong(board, ship + kShipAlong, fixed(g_touched.to[0]) + Signed(board, kCamera + kCameraAlong) * 65536);
}
// (put again: the camera has moved since, by the other ship too with both players in)
inline void ShipStepped(I386 &cpu, void *context) {
    for (int player = 0; player < 2; player++) {
        Board &board = *static_cast<Board *>(context);
        const AsPlayer asked(board, player);
        if (g_touched.ship && cpu.Reg(I386::EBP) == g_touched.ship) {
            PutShip(board, g_touched.ship);
            g_touched.ship = 0;
        }
    }
}
template <const Places &P>
void CameraChosen(I386 &cpu, void *context) {
    for (int player = 0; player < 2; player++) {
        const AsPlayer asked(*static_cast<Board *>(context), player);
        Board &board = *static_cast<Board *>(context);
        if (g_touched.cameraHeld > 0 && cpu.Reg(I386::EBP) == kCamera) {
            board.ram[P.cameraWay] = static_cast<uint8_t>(board.ram[P.cameraWay] & ~0xC); // (4 left, 8 right)
        }
    }
}
template <const Places &P>
void CameraWent(I386 &cpu, void *context) {
    for (int player = 0; player < 2; player++) {
        const AsPlayer asked(*static_cast<Board *>(context), player);
        const Board &board = *static_cast<const Board *>(context);
        if (g_touched.cameraHeld > 0 && cpu.Reg(I386::EBP) == kCamera) {
            g_touched.cameraHeld--;
            const uint16_t went = static_cast<uint16_t>(Word(board, kCamera + kCameraAcross + 2) - Word(board, kScroll));
            cpu.SetReg(I386::EAX, (cpu.Reg(I386::EAX) & 0xFFFF0000u) | went);
        }
    }
}
// Player 1's ship put where it was last asked to be in the picture, and not a step short of there, as the port would have it
// put: that step is the one left out. While the camera follows, it is brought toward as far along its way
// as the ship is across the picture (the middle and the edges are the game's own): by the part of the ship's way it has,
// and a pixel more, so that it never jumps where the stick had left the two apart
template <const Places &P>
bool MoveShip(Board &board, float &x, float &y, bool put) {
    const uint32_t ship = SteeredShip<P>(board);
    if (!ship) {
        return false;
    }
    x = std::clamp(x, static_cast<float>(kAlongEdges[0]), static_cast<float>(kAlongEdges[1]));
    y = std::clamp(y, static_cast<float>(kAcrossEdges[0]), static_cast<float>(kAcrossEdges[1]));
    if (!put) {
        g_touched.to[0] = x;
        g_touched.to[1] = y;
    } else {
        x = g_touched.to[0];
        y = g_touched.to[1];
        // (with player 2 in too the camera follows them both: left to the game)
        if (Following<P>(board) && Word(board, kPlayer1 + P.playerSize + kIn) == 0) {
            float nowX = 0, nowY = 0;
            ShipAt<P>(board, nowX, nowY);
            constexpr float share = static_cast<float>(kCameraEdges[1] - kCameraEdges[0]) / static_cast<float>(kAcrossEdges[1] - kAcrossEdges[0]);
            const int rest = kCameraEdges[0] + static_cast<int>(std::lround((y - static_cast<float>(kAcrossEdges[0])) * share));
            const int most = 1 + static_cast<int>(std::ceil(std::fabs(y - nowY) * share));
            const int camera = Long(board, kCamera + kCameraAcross) >> 16;
            PutLong(board, kCamera + kCameraAcross, std::clamp(rest, camera - most, camera + most) * 65536);
            g_touched.cameraHeld = 2;
        }
        PutShip(board, ship);
        g_touched.ship = ship;
    }
    return true;
}

template <const Places &P>
Game MakeGame() {
    shmup::Facts f;
    for (int loop = 0; loop < 2; loop++) {
        for (int stage = 1; stage <= kStagesPerLoop; stage++) {
            f.stages.push_back((loop ? "2nd loop, stage " : "Stage ") + std::to_string(stage));
        }
    }
    f.scriptStage = shmup::HookAt(P.newGame);
    // The map, the loop and the map's own first rank, as the game itself would have them
    f.toStage = [](Board &board, int stage) {
        const int map = MapOf(stage % kStagesPerLoop);
        board.ram[P.map] = static_cast<uint8_t>(map);
        board.ram[kLoop] = static_cast<uint8_t>(stage / kStagesPerLoop);
        if (map > 1) {
            board.ram[kRank] = std::max(board.ram[kRank], board.program[P.ranks - 0x200000 + static_cast<uint32_t>(map)]);
            // (stage 1's floor covers what the opening left in the layers; the others' skies would show it)
            std::fill(board.ram.begin() + kLayers, board.ram.begin() + kLayersEnd, uint8_t{0});
        }
        return true;
    };
    f.shipFlown = [](const Board &board) { return Word(board, P.attractStep) == 0 && Word(board, kPlayer1 + kIn) == 1; };
    f.bossOn = [](const Board &board) { return P.bossMusic(Byte(board, P.music)); };
    f.ships = kPlayer1 + P.ships;
    f.shipsBytes = 1;
    f.shipsKept = 2; // (the count has the ship flown in it: the game ends as it goes to 0)
    f.bombs = kPlayer1 + P.bombs;
    f.bombsHeld = 3;
    f.safeSwitch = OutOfHarm<P>;
    f.hitTest = P.collisions;
    f.hitBoxes = HitBoxes<P>;
    f.hitKinds |= 1u << HitBox::Ground | 1u << HitBox::Shot;
    Game g = shmup::MakeGame(0, f);
    // (the score by stage: player 1 in a game, or in its continue)
    static constexpr auto playing = [](const Board &board) {
        const int map = Word(board, P.map);
        return Word(board, P.attractStep) == 0 && map >= 1 && map <= 10 && (Word(board, kPlayer1 + kIn) == 1 || (Byte(board, P.began) & 1) != 0);
    };
    g.score = [](const Board &board) -> long long { return playing(board) ? static_cast<long long>(Dword(board, kPlayer1 + kScore)) : -1; };
    g.stage = [](const Board &board) {
        const int stage = playing(board) ? StageOf(Word(board, P.map)) : -1, loop = Byte(board, kLoop);
        return stage < 0 || loop > 1 ? -1 : loop * kStagesPerLoop + stage;
    };
    g.stageNames = f.stages;
    static const size_t regionAt = g.features.size();
    g.features.push_back(seibuspi::RegionFeature());
    static void (*const before)(Board &, const std::vector<int> &) = g.beforeFrame;
    g.beforeFrame = [](Board &board, const std::vector<int> &values) {
        before(board, values);
        FreePlay<P>(board, values[0] != 0);
        seibuspi::PutRegion(board, values[regionAt]);
    };
    static void (*const install)(Board &) = g.start;
    g.start = [](Board &board) {
        install(board);
        board.cpu.SetHook(P.cameraChosen, CameraChosen<P>, &board);
        board.cpu.SetHook(P.cameraWent, CameraWent<P>, &board);
        board.cpu.SetHook(P.shipStepped, ShipStepped, &board);
    };
    g.moveShip = MoveShip<P>;
    g.playersOwn = {{kPlayer1, kPlayer1 + P.playerSize, P.playerSize}};
    g.shipKept = [](Archive &ar) { ar.Pod(g_touched); };
    g.shipAt = ShipAt<P>;
    return g;
}

} // namespace spelunk::viper
