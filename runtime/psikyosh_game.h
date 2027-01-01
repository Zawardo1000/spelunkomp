// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// What Psikyo's SH-2 games share: they are built on one engine (Strikers 1945 II, Gunbird 2, Strikers 1945 III, Dragon Blaze), with
// the same routines and records at other addresses in each. A game gives its places (games/<id>/src/<id>.h, with how
// each was found) and gets its training features (runtime/shmup.h).
//
// The program is a state machine: a word says which of its parts runs (kChoosing the ship, kBeginning a stage, kPlaying
// it), and each part's routine runs until that is over and returns the next one. A new game sets the stage's number (a
// byte, 0 the first) and the loop's (a byte, 1 in the second) to 0 and shuffles the order the first stages come in; a
// stage's end adds one to the number, so the number is the place in the game ("1-3"), not which stage is there.
#pragma once

#include "shmup.h"

#include <algorithm>
#include <cmath>

namespace spelunk::psikyosh {

struct Places {
    uint32_t credits;    // the credits (a byte)
    uint32_t state;      // what the program is doing (32 bits)
    uint32_t beginStage; // the routine that begins a stage (state 1's), after the ship is chosen
    uint32_t mode;       // 0 in a real game, else which of the attract show's parts is on (a word)
    uint32_t stage;      // the stage's number (a byte, 0 the first; the byte after it is the loop's)
    int stagesPerLoop;
    // Player 1's record: the ships left with the one flown, the bombs (words), and the frames it is out of harm for
    uint32_t ships, bombs, safeFrames;
    uint32_t tune = 0;          // the tune the sound driver plays (a byte), with the bosses' tunes
    std::vector<int> bossTunes;
    uint32_t bossWord = 0;      // or a word that is not 0 while a boss is on
    void (*hitBoxes)(const Board &board, std::vector<HitBox> &out) = nullptr;
    uint32_t hitTest = 0; // (the routine to read them at the entry of, or 0: after the frame)
};

constexpr uint32_t kPlaying = 10; // (the state while a stage is played)

// The game begun as ever, its first stage about to begin: the number is put at the stage chosen
inline const Places *g_places = nullptr;
inline bool ToStage(Board &board, int stage) {
    const Places &p = *g_places;
    auto byte = [&](uint32_t address) -> uint8_t & { return board.ram[address & (SH3::kRamSize - 1)]; };
    if (byte(p.stage) || byte(p.stage + 1) || byte(p.mode) || byte(p.mode + 1)) {
        return false; // (a later stage of a game going on, or the attract show)
    }
    board.cpu.NoteRamWrite(p.stage);
    byte(p.stage) = static_cast<uint8_t>(stage);
    byte(p.stage + 1) = stage >= p.stagesPerLoop;
    return true;
}

// --- Touch movement 1:1 (Game::moveShip, Game::shipAt) ---
// Player 1's ship's place, 16.16: across from the picture's left at `at`, then up from its bottom at `at` + 4 (the
// place its boxes are placed by, ReadHitLists below). The player steers it, in a real game's stage played, while the
// word at `steered` is `steeredValue` (not as it flies in, nor once it is hit). The game's steering keeps the place's
// whole pixels within the edges of the ship's own table in the program ROM (each character has one): the long at
// `table` points to it, and its four words from `edges` on are the least and most across, then up. (Strikers 1945 II,
// the oldest, has one set of edges in its code: `table` 0, and the edges given)
struct ShipPlaces {
    uint32_t at;
    uint32_t steered;
    uint16_t steeredValue;
    uint32_t table, edges;
    int16_t fixedEdges[4] = {0, 0, 0, 0};
};
inline const ShipPlaces *g_ship = nullptr;
inline uint32_t RamLong(const Board &board, uint32_t address) {
    const auto byte = [&](uint32_t a) { return static_cast<uint32_t>(board.ram[a & (SH3::kRamSize - 1)]); };
    return byte(address) << 24 | byte(address + 1) << 16 | byte(address + 2) << 8 | byte(address + 3);
}
inline float Fixed(const Board &board, uint32_t address) {
    return static_cast<float>(static_cast<int32_t>(RamLong(board, address))) / 65536.0f;
}
// The ship's edges from its table (none while the pointer is not into the program ROM)
inline bool ShipEdges(const Board &board, float across[2], float up[2]) {
    const ShipPlaces &s = *g_ship;
    if (!s.table) {
        across[0] = s.fixedEdges[0], across[1] = s.fixedEdges[1], up[0] = s.fixedEdges[2], up[1] = s.fixedEdges[3];
        return true;
    }
    const uint32_t table = RamLong(board, s.table) + s.edges;
    if (table + 8 > board.program.size()) {
        return false;
    }
    const auto word = [&](int i) {
        return static_cast<float>(static_cast<int16_t>(board.program[table + 2 * i] << 8 | board.program[table + 2 * i + 1]));
    };
    across[0] = word(0), across[1] = word(1), up[0] = word(2), up[1] = word(3);
    return across[0] <= across[1] && up[0] <= up[1];
}
// The middle of the pixel it is at, as the board's pixels: its across the game's up, its down the game's across
inline bool ShipAt(const Board &board, float &x, float &y) {
    const Places &p = *g_places;
    const ShipPlaces &s = *g_ship;
    const auto word = [&](uint32_t address) { return RamLong(board, address) >> 16; };
    if (RamLong(board, p.state) != kPlaying || word(p.mode) != 0 || word(s.steered) != s.steeredValue) {
        return false;
    }
    x = Fixed(board, s.at + 4) + 0.5f;
    y = Fixed(board, s.at) + 0.5f;
    return true;
}
// The ship's place written where the game keeps it, within where the game's own steering takes it
inline bool MoveShip(Board &board, float &x, float &y, bool put) {
    const ShipPlaces &s = *g_ship;
    float nowX = 0, nowY = 0, across[2], up[2];
    if (!ShipAt(board, nowX, nowY) || !ShipEdges(board, across, up)) {
        return false;
    }
    x = std::clamp(x, up[0] + 0.5f, up[1] + 0.5f);
    y = std::clamp(y, across[0] + 0.5f, across[1] + 0.5f);
    if (put) {
        auto write = [&board](uint32_t address, float value) {
            const uint32_t fixed = static_cast<uint32_t>(static_cast<int32_t>(std::lround(value * 65536.0f)));
            for (int i = 0; i < 4; i++) {
                board.cpu.NoteRamWrite(address + i); // (kept and put back with the rest: rewind, the practice point)
                board.ram[(address + i) & (SH3::kRamSize - 1)] = static_cast<uint8_t>(fixed >> (24 - i * 8));
            }
        };
        write(s.at, y - 0.5f);
        write(s.at + 4, x - 0.5f);
    }
    return true;
}
// A game's 1:1, after TrainingFacts has its places
// (`apart`: how far player 2's record is from player 1's)
inline void TouchDirect(Game &game, const ShipPlaces &ship, uint32_t apart) {
    static ShipPlaces kept;
    kept = ship;
    g_ship = &kept;
    game.moveShip = MoveShip;
    game.playersOwn = {{ship.at, ship.at + apart, apart}};
    game.shipAt = ShipAt;
}

inline shmup::Facts TrainingFacts(const Places &places) {
    static Places kept;
    kept = places;
    g_places = &kept;
    shmup::Facts f;
    for (int i = 0; i < places.stagesPerLoop * 2; i++) {
        f.stages.push_back("Stage " + std::to_string(i / places.stagesPerLoop + 1) + "-" + std::to_string(i % places.stagesPerLoop + 1));
    }
    f.scriptStage = places.beginStage;
    f.toStage = ToStage;
    f.shipState = places.state;
    f.shipStateFlown = kPlaying;
    f.ships = places.ships;
    f.shipsBytes = 2;
    f.shipsKept = 2; // (the count has the ship flown in it: the game ends as it goes to 0)
    f.bombs = places.bombs + 1;
    f.bombsHeld = 2; // (as many as a ship comes in with)
    f.safeFrames = places.safeFrames;
    f.safeFramesBytes = 2;
    f.safeFramesHeld = 0x20;
    f.tuneByte = places.tune;
    f.bossTunes = places.bossTunes;
    f.bossWord = places.bossWord;
    f.hitBoxes = places.hitBoxes;
    f.hitTest = places.hitTest;
    f.hitKinds |= 1u << HitBox::Ground | 1u << HitBox::Shot;
    return f;
}

// The score by stage (port/gadgets.h): player 1's score, a long in points 4 bytes after the ships (found 2026-12-21 in
// Strikers 1945 II, Gunbird 2 and Dragon Blaze: the long of a game played that held the score shown), and the stage's
// number, while a player's game is on: the state is 0 all through the attract show (its demonstrations' scores
// too) and 2 from a game's end; 9 or 8 the ship chosen, 1 a stage begun, 10 played, 8 between stages
inline void AddScoreByStage(Game &g) {
    auto playing = [](const Board &board) {
        const uint32_t at = g_places->state & (SH3::kRamSize - 1);
        const uint32_t state = static_cast<uint32_t>(board.ram[at] << 24 | board.ram[at + 1] << 16 | board.ram[at + 2] << 8 | board.ram[at + 3]);
        return state != 0 && state != 2;
    };
    static bool (*const isPlaying)(const Board &) = playing;
    g.score = [](const Board &board) -> long long {
        if (!isPlaying(board)) {
            return -1;
        }
        const uint32_t at = (g_places->ships + 4) & (SH3::kRamSize - 1);
        return static_cast<long long>(static_cast<uint32_t>(board.ram[at] << 24 | board.ram[at + 1] << 16 | board.ram[at + 2] << 8 | board.ram[at + 3]));
    };
    g.stage = [](const Board &board) {
        return isPlaying(board) ? static_cast<int>(board.ram[g_places->stage & (SH3::kRamSize - 1)]) : -1;
    };
    g.stageFollowed = false; // (the first stages come in a shuffled order: the number is not which stage is there)
    // ("1-1" to "2-7": the place in the game, as the training features name it)
    g.stageNames.clear();
    for (int i = 0; i < g_places->stagesPerLoop * 2; i++) {
        g.stageNames.push_back("Stage " + std::to_string(i / g_places->stagesPerLoop + 1) + "-" + std::to_string(i % g_places->stagesPerLoop + 1));
    }
}

// --- The hit boxes ---
// The games count positions in the picture as it stands up: across from its left, and up from its bottom.

struct Ram {
    const Board &board;
    uint32_t L(uint32_t a) const { return static_cast<uint32_t>(W(a)) << 16 | W(a + 2); }
    uint16_t W(uint32_t a) const {
        return static_cast<uint16_t>(board.ram[a & (SH3::kRamSize - 1)] << 8 | board.ram[(a + 1) & (SH3::kRamSize - 1)]);
    }
    int S(uint32_t a) const { return static_cast<int16_t>(W(a)); }
};
// (a pointer read from a list: in RAM, or the list is over or not one yet)
inline bool InRam(uint32_t a) {
    return a >= 0x06000000u && a < 0x06000000u + SH3::kRamSize;
}
// A box of the game's: its corner nearest 0, its size (the test: they overlap by a pixel or more)
inline void Add(std::vector<HitBox> &out, int x, int y, int w, int h, HitBox::Kind kind) {
    if (w > 0 && h > 0) {
        out.push_back({static_cast<float>(y), static_cast<float>(x), static_cast<float>(y + h), static_cast<float>(x + w), kind});
    }
}

// Gunbird 2's, Dragon Blaze's and Strikers 1945 III's. What can touch something is in a group of three lists of boxes (a box: where
// its owner's x and y are, two pointers, then its corner from there and its size, words, then the next box), and the
// groups are in lists by what they do, tested against each other each frame (kHitTests in the games' headers):
//   the ship (its boxes at +12) with the enemies that hit it (theirs at +0), and with each bullet;
//   the enemies that can be shot (at +12) with the player's groups that hit them (at +0) and the player's shots
struct HitLists {
    uint32_t ship, bodies, targets, attacks; // (the first group of each: lists linked at +20, +8, +20, +8)
    // What the ship touches (linked at +32): the items, and the enemies whose touch costs it power and not a life
    uint32_t touched;
    // The enemies' bullets: how many, which (words), the records with the bytes each is, and each type's box (8 bytes:
    // its corner from the bullet, its size; the type at +32, the position at +4 and +8)
    uint32_t bulletCount, bulletList, bullets, bulletBytes, bulletBoxes;
    // The player's shots, of two sorts: one box each (its corner at +44, its size at +48, the position at +16 and +20),
    // and the larger ones' several (the first as those, the rest from the pointer at +60, as many as at +54 in all)
    uint32_t shotCount, shotList, shots, shotBytes;
    uint32_t bigShotCount, bigShotList, bigShots, bigShotBytes;
    // Gunbird 2, the oldest of the three, has its bullets' place and type elsewhere in their records, and one box to a
    // larger shot
    uint32_t bulletX = 4, bulletY = 8, bulletType = 32;
    bool bigShotParts = true;
};

inline void ReadHitLists(const Board &board, const HitLists &at, std::vector<HitBox> &out) {
    const Ram m{board};
    auto boxes = [&](uint32_t box, HitBox::Kind kind) {
        for (int n = 0; InRam(box) && n < 64; n++, box = m.L(box + 16)) {
            Add(out, m.S(m.L(box)) + m.S(box + 8), m.S(m.L(box + 4)) + m.S(box + 10), m.S(box + 12), m.S(box + 14), kind);
        }
    };
    std::vector<uint32_t> bodies, touched;
    uint32_t group = m.L(at.touched);
    for (int n = 0; InRam(group) && n < 256; n++, group = m.L(group + 32)) {
        touched.push_back(group);
    }
    group = m.L(at.bodies);
    for (int n = 0; InRam(group) && n < 256; n++, group = m.L(group + 8)) {
        bodies.push_back(group);
        boxes(m.L(group), HitBox::Body);
    }
    group = m.L(at.targets);
    for (int n = 0; InRam(group) && n < 256; n++, group = m.L(group + 20)) {
        if (std::find(bodies.begin(), bodies.end(), group) == bodies.end()) {
            const bool touches = std::find(touched.begin(), touched.end(), group) != touched.end();
            boxes(m.L(group + 12), touches ? HitBox::Body : HitBox::Ground);
        }
    }
    group = m.L(at.attacks);
    for (int n = 0; InRam(group) && n < 256; n++, group = m.L(group + 8)) {
        boxes(m.L(group), HitBox::Shot);
    }
    for (int i = 0; i < std::min(m.S(at.shotCount), 1024); i++) {
        const uint32_t s = at.shots + m.W(at.shotList + 2 * i) * at.shotBytes;
        Add(out, m.S(s + 16) + m.S(s + 44), m.S(s + 20) + m.S(s + 46), m.S(s + 48), m.S(s + 50), HitBox::Shot);
    }
    for (int i = 0; i < std::min(m.S(at.bigShotCount), 1024); i++) {
        const uint32_t s = at.bigShots + m.W(at.bigShotList + 2 * i) * at.bigShotBytes;
        for (int part = 0; part < (at.bigShotParts ? std::min(m.S(s + 54), 16) : 1); part++) {
            const uint32_t box = part == 0 ? s + 44 : m.L(s + 60) + 8 * (part - 1);
            if (part && !InRam(box)) {
                break;
            }
            Add(out, m.S(s + 16) + m.S(box), m.S(s + 20) + m.S(box + 2), m.S(box + 4), m.S(box + 6), HitBox::Shot);
        }
    }
    for (int i = 0; i < std::min(m.S(at.bulletCount), 1024); i++) {
        const uint32_t b = at.bullets + m.W(at.bulletList + 2 * i) * at.bulletBytes;
        const uint32_t box = at.bulletBoxes + 8 * m.W(b + at.bulletType);
        Add(out, m.S(b + at.bulletX) + m.S(box), m.S(b + at.bulletY) + m.S(box + 2), m.S(box + 4), m.S(box + 6), HitBox::Bullet);
    }
    group = m.L(at.ship);
    for (int n = 0; InRam(group) && n < 8; n++, group = m.L(group + 20)) {
        boxes(m.L(group + 12), HitBox::Ship);
    }
}

} // namespace spelunk::psikyosh
