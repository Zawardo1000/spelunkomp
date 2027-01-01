// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// What the Raiden Fighters games (Raiden Fighters, Raiden Fighters 2, Raiden Fighters Jet) share: one engine, whose program
// was built again for each, so that the same things are at other addresses. Each game's names header gives its places
// (Places below, with how each was found) and its own way to a stage; the free play, the ship out of harm, the hit
// boxes, the score and touch movement 1:1 are here, from those. The engine as it was worked out is in
// games/rdft/src/rdft.h.
#pragma once

#include "seibuspi_region.h"
#include "shmup.h"
#include "touch_both.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace spelunk::fighters {

// A game's places in its program and its work RAM
struct Places {
    // The settings' byte of flags (kFreePlayBit is FREE PLAY)
    uint32_t flags;
    // The program's places: a new game's stage chosen, the frame's collision tests, the camera following the players, its
    // step across about to be kept (EBP the camera, AX the step)
    uint32_t newGame, collisions, following, cameraWent;
    // The ship's routines: as it flies, and its control while the player steers it
    uint32_t shipFlying, shipSteered;
    // The groups' counts (a word each) and the program's table of their lists (the first entry of each is at +4), with the
    // last group
    uint32_t groupCounts, groupLists, groups;
    // The scroll (two words: across, along), the camera's edges across (two longs), the attract show's step (a byte, 0 in
    // a game), the music playing (a byte)
    uint32_t scroll, cameraEdges[2], attractStep, music;
    // The players' records: player 1's, the size of each, and in it: what the player does (2 playing), the ships, the
    // bombs, the ship's object, the score, the stick, the word that counts down while the stick is left out (0: none), and the
    // frames the shot has been held for the ship's special attack (a word; the next one is how many it takes)
    uint32_t player1, playerSize, state, ships, bombs, shipObject, score, stick, stunned, charge;
    // Whether this music is a boss's
    bool (*bossMusic)(uint8_t music);
    // The group a player's ship is in as it flies (none: kShipGroup), by the player's record
    uint8_t (*shipGroup)(const Board &board, uint32_t record) = nullptr;
};

constexpr uint8_t kFreePlayBit = 0x10;
constexpr uint32_t kFlagsInSettings = 0xC; // (the settings are the battery RAM's first bytes)
constexpr uint8_t kSafeGroup = 1, kShipGroup = 2;
// The same in every game's objects (games/rdft/src/rdft.h)
constexpr uint32_t kObjectGroup = 0x4B, kShipControl = 0xD8;
constexpr uint32_t kShipAcross = 0xC, kShipAlong = 0x10, kShipStepAcross = 0x14;
constexpr int kFieldEdges[2] = {8, 296}, kAlongEdges[2] = {17, 304};
constexpr uint32_t kCamera = 0x1000, kCameraAcross = 0xC, kCameraAlong = 0x12, kCameraStep = 0x14, kCameraRoutine = 0xD8,
                   kCameraDrawn = 0x4A;
constexpr int kPictureAcross = 0xE0;
constexpr uint32_t kStickLeft = 4, kStickRight = 8;

inline uint8_t Byte(const Board &board, uint32_t address) {
    return board.ram[address & (board.ram.size() - 1)];
}
inline uint16_t Word(const Board &board, uint32_t address) {
    return static_cast<uint16_t>(Byte(board, address) | Byte(board, address + 1) << 8);
}
inline int16_t Signed(const Board &board, uint32_t address) {
    return static_cast<int16_t>(Word(board, address));
}
inline uint32_t Dword(const Board &board, uint32_t address) {
    return Word(board, address) | static_cast<uint32_t>(Word(board, address + 2)) << 16;
}
inline uint32_t ProgramDword(const Board &board, uint32_t address) {
    const uint32_t at = address - 0x200000;
    uint32_t value = 0;
    for (uint32_t i = 0; i < 4 && at + i < board.program.size(); i++) {
        value |= static_cast<uint32_t>(board.program[at + i]) << (8 * i);
    }
    return value;
}
// An object's place in the work RAM (the first 0x3B000 bytes hold them: the pointers are checked)
inline bool IsObject(uint32_t at) {
    return at >= 0x1000 && at + 0x150 <= 0x3B000;
}

// --- Free play: the game's own setting (the test mode's FREE PLAY), held in its flags byte in RAM ---
// Put on by the feature, and given back from the battery RAM (the game's copy, which the test mode keeps) when the
// feature is turned off; with it off the byte is the game's, so that the test mode can still change it
inline bool g_freePlayWas = false;
template <const Places &P>
void FreePlay(Board &board, bool on) {
    if (board.frame < 10) {
        return; // (the game makes its settings at the second frame)
    }
    uint8_t &flags = board.ram[P.flags];
    if (on) {
        flags |= kFreePlayBit;
    } else if (g_freePlayWas) {
        flags = static_cast<uint8_t>((flags & ~kFreePlayBit) | (board.Nvram()[kFlagsInSettings] & kFreePlayBit));
    }
    g_freePlayWas = on;
}

// --- Out of harm ---
// The ship (while its routine is the flying one) put in group 1, the group a ship just born is in: only pick-ups
// touch it. Put back in its own group when the feature is turned off (only a ship we put there is in group 1 with the
// flying routine: the game's own safe time is another routine's)
template <const Places &P>
void OutOfHarm(Board &board, bool on) {
    for (uint32_t player = 0; player < 2; player++) {
        const uint32_t record = P.player1 + player * P.playerSize;
        if (Byte(board, record + P.state) != 2) {
            continue;
        }
        const uint32_t ship = Dword(board, record + P.shipObject);
        if (!IsObject(ship) || Dword(board, ship) != P.shipFlying) {
            continue;
        }
        uint8_t &group = board.ram[ship + kObjectGroup];
        const uint8_t own = P.shipGroup ? P.shipGroup(board, record) : kShipGroup;
        if (on && group == own) {
            group = kSafeGroup;
        } else if (!on && group == kSafeGroup) {
            group = own;
        }
    }
}

// --- The hit boxes ---
// The game's lists of what can be hit, as each frame leaves them (the groups are in games/rdft/src/rdft.h); the boxes' places are
// the game's (x across its 240, y along its 320 plus the scroll), which on the board's raw 320 x 240 picture are
// x along (the game's y less the scroll) and y down (the game's x less the scroll's)
template <const Places &P>
void HitBoxes(const Board &board, std::vector<HitBox> &out) {
    const int scrollX = Signed(board, P.scroll), scrollY = Signed(board, P.scroll + 2);
    for (uint32_t group = 1; group <= P.groups; group++) {
        if (group == 8) {
            continue; // (pick-ups)
        }
        const uint32_t list = ProgramDword(board, P.groupLists + group * 4);
        const uint32_t count = std::min<uint32_t>(Word(board, P.groupCounts + group * 2), 255);
        for (uint32_t i = 1; i <= count; i++) {
            const uint32_t object = Dword(board, list + i * 4);
            if (!IsObject(object)) {
                continue;
            }
            const int left = Signed(board, object + 0x24), top = Signed(board, object + 0x26);
            const int right = Signed(board, object + 0x28), bottom = Signed(board, object + 0x2A);
            HitBox::Kind kind;
            switch (group) {
            case 1: // (a ship born just now: only counted if it is a player's)
                if (object != Dword(board, P.player1 + P.shipObject) &&
                    object != Dword(board, P.player1 + P.playerSize + P.shipObject)) {
                    continue;
                }
                kind = HitBox::Ship;
                break;
            case 2:
        case 11: kind = HitBox::Ship; break;
            case 3:
            case 4:
            case 9:
        case 10: kind = HitBox::Shot; break;
            case 5:
            case 7:
                if (Dword(board, object + 0x2C) < 1) {
                    continue;
                }
                kind = group == 7 || (right - left <= 4 && bottom - top <= 4) ? HitBox::Bullet : HitBox::Body;
                break;
            default: // (6)
                if (Dword(board, object + 0x2C) < 1) {
                    continue;
                }
                kind = HitBox::Ground;
                break;
            }
            out.push_back({static_cast<float>(top - scrollY), static_cast<float>(left - scrollX),
                           static_cast<float>(bottom + 1 - scrollY), static_cast<float>(right + 1 - scrollX), kind});
        }
    }
}
// --- Touch movement 1:1 ---
inline int32_t Long(const Board &board, uint32_t address) {
    return static_cast<int32_t>(Dword(board, address));
}
inline void PutLong(Board &board, uint32_t address, int32_t value) {
    for (uint32_t i = 0; i < 4; i++) {
        board.ram[(address + i) & (board.ram.size() - 1)] = static_cast<uint8_t>(static_cast<uint32_t>(value) >> (8 * i));
    }
}
// Player 1's ship steered by the player: in a game (not the attract show's), the stick steering its ship, the camera there
template <const Places &P>
uint32_t SteeredShip(const Board &board) {
    if (Byte(board, P.attractStep) != 0 || Byte(board, P.player1 + P.state) != 2 || Byte(board, kCamera + kCameraDrawn) != 1) {
        return 0;
    }
    const uint32_t ship = Dword(board, P.player1 + P.shipObject);
    if (P.stunned && Word(board, P.player1 + P.stunned) != 0) {
        return 0; // (the game leaves the stick out while this counts down)
    }
    return IsObject(ship) && Dword(board, ship + kShipControl) == P.shipSteered ? ship : 0;
}
// Whether the camera follows the players across: its routine of the moment calls P.following first
template <const Places &P>
bool Following(const Board &board) {
    const uint32_t at = Dword(board, kCamera + kCameraRoutine) - 0x200000;
    if (at + 5 > board.program.size() || board.program[at] != 0xE8) {
        return false;
    }
    return at + 0x200000 + 5 + ProgramDword(board, at + 0x200000 + 1) == P.following;
}
// Player 1's ship's place (Game::shipAt), in the board's picture (on its side: x along, y across)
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
// The camera's step across as the game keeps it (Places::cameraWent), where 1:1 has put it since: from where it was drawn last
// (P.scroll), the way it was put counted in, so that the backgrounds that go by that step go with it. Told by the
// board's own RAM: a frame run unseen and taken back changes nothing. With both players in, each ship is put there again where
// it was in the picture: the camera has just moved by the middle of the two, and their steps are still to come (touch_both.h)
constexpr uint64_t kNever = ~uint64_t(0), kLateMost = 8; // (the game's own frame can take a few of the board's)
inline uint64_t g_cameraPutIn = kNever;
template <const Places &P>
void CameraWent(I386 &cpu, void *context) {
    Board &board = *static_cast<Board *>(context);
    if (cpu.Reg(I386::EBP) == kCamera) {
        put_again::Put(board);
    }
    if (g_cameraPutIn != kNever && board.frame <= g_cameraPutIn + kLateMost && g_cameraPutIn <= board.frame + kLateMost &&
        cpu.Reg(I386::EBP) == kCamera) {
        const uint16_t went = static_cast<uint16_t>(Word(board, kCamera + kCameraAcross + 2) - Word(board, P.scroll));
        cpu.SetReg(I386::EAX, (cpu.Reg(I386::EAX) & 0xFFFF0000u) | went);
    }
}
// The shot held is charged (Game::touchCharged): for as long as the ship's secondary weapon takes; or there is nothing to
// charge, the ship with none, or one of those without a special attack (0xFFFF in the program's table, Jet's 15 fewer)
constexpr uint16_t kNothingToCharge = 0xFF00;
template <const Places &P>
bool Charged(const Board &board) {
    const uint16_t takes = Word(board, P.player1 + P.charge + 2);
    return takes >= kNothingToCharge || Word(board, P.player1 + P.charge) >= takes;
}

// Touch movement 1:1 (Game::moveShip): player 1's ship put where (x, y) is in the picture, within the steering's
// edges. While the camera follows, it is put as well, the ship by it: as far along its way as the ship's place
// after the frame's step is along its own (as the stick keeps them; the stick held as the port holds it: towards a
// place further than a step, otherwise as the frame before). The camera takes its step by the stick a frame late
// (it moves before the stick is read): it is put a step back from there by the stick as the frame before left it,
// and where a step more by this frame's stick, which it takes the frame after (with the finger held still, the
// port puts nothing then), leaves its whole pixels as they are. With player 2 in, the camera follows the middle of the two:
// left to the game, the ship put by where it is, and once it has gone by where it is then (CameraWent)
template <const Places &P>
bool MoveShip(Board &board, float &x, float &y, bool put) {
    const uint32_t ship = SteeredShip<P>(board);
    if (!ship) {
        return false;
    }
    const auto fixed = [](float f) { return static_cast<int32_t>(std::lround(f * 65536.0f)); };
    const int left = static_cast<int>(Dword(board, P.cameraEdges[0])), right = static_cast<int>(Dword(board, P.cameraEdges[1]));
    const float along = std::clamp(x, static_cast<float>(kAlongEdges[0]), static_cast<float>(kAlongEdges[1]));
    const float across = std::clamp(y, static_cast<float>(kFieldEdges[0]), static_cast<float>(kFieldEdges[0] + kPictureAcross));
    const auto ways = [&](uint32_t stick) { return (stick & kStickRight) ? 1 : (stick & kStickLeft) ? -1 : 0; };
    const bool two = Byte(board, P.player1 + P.playerSize + P.state) == 2;
    const int late = two ? 0 : ways(Dword(board, P.player1 + P.stick));
    const int32_t cameraStep = Long(board, kCamera + kCameraStep);
    int32_t camera = Long(board, kCamera + kCameraAcross), after = camera;
    if (late < 0) {
        after = (after - cameraStep) >> 16 < left ? left * 65536 : after - cameraStep;
    } else if (late > 0) {
        after = (after + cameraStep) >> 16 > right ? right * 65536 : after + cameraStep;
    }
    if (put && !two && Following<P>(board) && right > left) {
        float nowX = 0, nowY = 0;
        ShipAt<P>(board, nowX, nowY);
        const float step = static_cast<float>(Long(board, ship + kShipStepAcross)) / 65536.0f, least = step - 0.5f;
        const int way = across - nowY >= least ? 1 : nowY - across >= least ? -1 : late;
        const float to = std::clamp(across + step * static_cast<float>(way), static_cast<float>(kFieldEdges[0]),
                                    static_cast<float>(kFieldEdges[0] + kPictureAcross));
        const int32_t rest = std::clamp(fixed(static_cast<float>(left) + (to - static_cast<float>(kFieldEdges[0])) *
                                                                               static_cast<float>(right - left) / kPictureAcross),
                                        left * 65536, right * 65536);
        after = (rest & ~0xFFFF) | (way > 0 ? 0 : way < 0 ? 0xFFFF : rest & 0xFFFF);
        camera = after - cameraStep * late;
    }
    const int32_t shipAcross = fixed(across) + (after >> 16) * 65536;
    const int32_t shipAlong = fixed(along) + Signed(board, kCamera + kCameraAlong) * 65536;
    x = along;
    y = static_cast<float>(shipAcross) / 65536.0f - static_cast<float>(after >> 16);
    if (put) {
        if (camera != Long(board, kCamera + kCameraAcross)) {
            PutLong(board, kCamera + kCameraAcross, camera);
            g_cameraPutIn = board.frame;
        }
        PutLong(board, ship + kShipAcross, shipAcross);
        PutLong(board, ship + kShipAlong, shipAlong);
    }
    return true;
}

// The game from its places, its stages (their names in order, and how a new game is sent to one) and which of them is
// played now (-1: none)
template <const Places &P>
Game MakeGame(std::vector<std::string> stages, bool (*toStage)(Board &board, int stage), int (*stageNow)(const Board &board)) {
    shmup::Facts f;
    f.stages = std::move(stages);
    f.scriptStage = shmup::HookAt(P.newGame);
    f.toStage = toStage;
    f.shipFlown = [](const Board &board) { return Byte(board, P.player1 + P.state) == 2; };
    f.bossOn = [](const Board &board) { return P.bossMusic(Byte(board, P.music)); };
    f.ships = P.player1 + P.ships;
    f.shipsBytes = 1;
    f.shipsKept = 2; // (the count has the ship flown in it: the game ends as it goes to 0)
    f.bombs = P.player1 + P.bombs;
    f.bombsHeld = 2;
    f.safeSwitch = OutOfHarm<P>;
    f.hitTest = P.collisions;
    f.hitBoxes = HitBoxes<P>;
    f.hitKinds |= 1u << HitBox::Ground | 1u << HitBox::Shot;
    Game g = shmup::MakeGame(0, f);
    // (the score by stage: player 1 in a game or its continue, while the attract show's steps are not running: its
    // demonstrations score in the same record)
    static constexpr auto playing = [](const Board &board) {
        const uint8_t state = Byte(board, P.player1 + P.state);
        return Byte(board, P.attractStep) == 0 && (state == 1 || state == 2);
    };
    g.score = [](const Board &board) -> long long {
        return playing(board) ? static_cast<long long>(Dword(board, P.player1 + P.score)) : -1;
    };
    static int (*const now)(const Board &) = stageNow;
    g.stage = [](const Board &board) { return playing(board) ? now(board) : -1; };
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
        board.cpu.SetHook(P.cameraWent, CameraWent<P>, &board);
    };
    g.moveShip = MoveShip<P>;
    g.playersOwn = {{P.player1, P.player1 + P.playerSize, P.playerSize}};
    g.shipKept = [](Archive &ar) { ar.Pod(g_cameraPutIn); };
    g.shipAt = ShipAt<P>;
    PutAgain(g, true);
    g.touchCharged = Charged<P>;
    return g;
}

} // namespace spelunk::fighters
