// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The hit boxes of Armed Police Batrider and Battle Bakraid, which test hits as Battle Garegga does, with records of
// their own sizes (found 2026-12-17 in both programs; their names headers give the places):
//
// Positions are words in 128ths of a pixel, "along" up the stage (unsigned: the board's picture, before it is turned,
// has it from its left) and "across" it; an object's pixel across the picture is (across - view) / 128, the view a
// word the game takes from the across positions as it draws. A box is four words: its half size along, its centre's
// offset along from the position, its half size across, its offset across. Two boxes meet when their centres are less
// than the sum of their half sizes apart on both.
//
// The enemies (bit 3 of the first byte: hits the ship; bit 1: hurt by the shots; the second byte's bit 6, or +0x24
// below +0x6E: out of the tests) have their boxes from the long at +0x1A on, to one whose half size along is 0, the
// position at +0x2A and +0x2C. The bullets (bit 3: hits the ship) one box there, the same position. The shots are in
// lists of two kinds: records whose box is the first at +0x1A (position +0x2A, +0x2C), and smaller records (0x2C bytes)
// whose boxes are found by two indexes into tables, as the ship's are (position +0x16, +0x18). Each list is tested only
// while a byte of the game's says it holds any.
#pragma once

#include "game.h"

#include <cstdint>
#include <vector>

namespace spelunk::batrider_boxes {

struct ShotList {
    uint32_t first, size, count, out; // (out: the byte that is not 0 while the list holds any)
    bool small;                       // (boxes found by indexes: +0x0A the table, +0x10 and +0x12; position +0x16, +0x18)
};

struct Places {
    uint32_t view;
    uint32_t player1;
    int shipAlong, shipAcross, shipBoxes, shipLook1, shipLook2;
    uint32_t enemies, enemyCount, enemySize;
    uint32_t bullets, bulletCount, bulletSize;
    std::vector<ShotList> shots;
};

// A word of the program's ROM or of work RAM (200000), where the 68000 reads it (0 elsewhere)
inline uint32_t Word(const Board &board, uint32_t address) {
    address &= 0xFFFFFE;
    if (address < board.program.size()) {
        return static_cast<uint32_t>(board.program[address] << 8 | board.program[address + 1]);
    }
    if ((address & 0xFF0000) == 0x200000) {
        return static_cast<uint32_t>(board.ram[address & 0xFFFF] << 8 | board.ram[(address + 1) & 0xFFFF]);
    }
    return 0;
}
inline int Signed(const Board &board, uint32_t address) {
    return static_cast<int16_t>(Word(board, address));
}
inline uint32_t Long(const Board &board, uint32_t address) {
    return Word(board, address) << 16 | Word(board, address + 2);
}
inline uint8_t Byte(const Board &board, uint32_t address) {
    return board.ram[address & 0xFFFF];
}

// A box found by two indexes into tables: the long at +table, then the word offsets the two indexes pick
inline uint32_t Look(const Board &board, uint32_t record, int table, int first, int second) {
    uint32_t at = Long(board, record + static_cast<uint32_t>(table)) & 0xFFFFFF;
    at += static_cast<uint32_t>(Signed(board, at + Word(board, record + static_cast<uint32_t>(first))));
    at += static_cast<uint32_t>(Signed(board, at + Word(board, record + static_cast<uint32_t>(second))));
    return at;
}

inline HitBox Box(const Board &board, const Places &at, uint32_t box, uint32_t along, uint32_t across, HitBox::Kind kind) {
    const uint32_t view = Word(board, at.view);
    const float halfAlong = static_cast<float>(Signed(board, box)) / 128.0f, halfAcross = static_cast<float>(Signed(board, box + 4)) / 128.0f;
    const float x = static_cast<float>(static_cast<uint16_t>(along + Signed(board, box + 2))) / 128.0f;
    const float y = static_cast<float>(static_cast<int16_t>(across + Signed(board, box + 6) - view)) / 128.0f;
    return {x - halfAlong, y - halfAcross, x + halfAlong, y + halfAcross, kind};
}

// (a chain of boxes, four words each, to one whose half size along is 0)
inline void Chain(const Board &board, const Places &at, uint32_t box, uint32_t along, uint32_t across, HitBox::Kind kind,
                  std::vector<HitBox> &out) {
    for (int i = 0; i < 16 && Word(board, box) != 0; i++, box += 8) {
        out.push_back(Box(board, at, box, along, across, kind));
    }
}

inline void HitBoxes(const Board &board, const Places &at, std::vector<HitBox> &out) {
    constexpr uint8_t kHitsShip = 0x08, kShotsHurt = 0x02, kNotTested = 0x40, kShotOn = 0x08;
    const uint32_t enemies = Word(board, at.enemyCount);
    for (uint32_t n = 0; n <= enemies && n < 96; n++) {
        const uint32_t e = at.enemies + n * at.enemySize;
        const uint8_t flags = Byte(board, e);
        if (!(flags & (kHitsShip | kShotsHurt)) || (Byte(board, e + 1) & kNotTested) || Byte(board, e + 0x24) < Byte(board, e + 0x6E)) {
            continue;
        }
        Chain(board, at, Long(board, e + 0x1A) & 0xFFFFFF, Word(board, e + 0x2A), Word(board, e + 0x2C),
              flags & kHitsShip ? HitBox::Body : HitBox::Ground, out);
    }
    const uint32_t bullets = Word(board, at.bulletCount);
    for (uint32_t n = 0; n <= bullets && n < 256; n++) {
        const uint32_t b = at.bullets + n * at.bulletSize;
        const uint32_t box = Long(board, b + 0x1A) & 0xFFFFFF;
        if ((Byte(board, b) & kHitsShip) && Word(board, box) != 0) {
            out.push_back(Box(board, at, box, Word(board, b + 0x2A), Word(board, b + 0x2C), HitBox::Bullet));
        }
    }
    for (const ShotList &list : at.shots) {
        if (!Byte(board, list.out)) {
            continue;
        }
        for (uint32_t n = 0; n < list.count; n++) {
            const uint32_t s = list.first + n * list.size;
            if (!(Byte(board, s) & kShotOn)) {
                continue;
            }
            if (list.small) {
                Chain(board, at, Look(board, s, 0x0A, 0x10, 0x12), Word(board, s + 0x16), Word(board, s + 0x18), HitBox::Shot, out);
            } else if (const uint32_t box = Long(board, s + 0x1A) & 0xFFFFFF; Word(board, box) != 0) {
                out.push_back(Box(board, at, box, Word(board, s + 0x2A), Word(board, s + 0x2C), HitBox::Shot));
            }
        }
    }
    // (the ship: bit 15 of its record's first word while it is in play; the bullets meet any of its boxes)
    if (Word(board, at.player1) & 0x8000) {
        Chain(board, at, Look(board, at.player1, at.shipBoxes, at.shipLook1, at.shipLook2), Word(board, at.player1 + static_cast<uint32_t>(at.shipAlong)),
              Word(board, at.player1 + static_cast<uint32_t>(at.shipAcross)), HitBox::Ship, out);
    }
}

// A boss is on (the training feature Straight to the boss) while the name the game shows at the top of the picture is
// not the stage's own: at a boss's arrival the game writes the boss's name there (Batrider's CONFRICT where M.CITY
// was). The name is eight characters of text-layer words in work RAM (`shown`: the character in each word's low byte);
// the stage's, eight bytes in the program's name table (`table`: a word offset from the table for each name, by the
// map's number)
inline bool NameIsNotTheStages(const Board &board, uint32_t shown, uint32_t table, uint32_t map) {
    const uint32_t name = table + Word(board, table + Byte(board, map) * 2u);
    bool blank = true, same = true;
    for (uint32_t i = 0; i < 8; i++) {
        const uint8_t c = Byte(board, shown + i * 2 + 1);
        const uint32_t at = name + i;
        const uint8_t own = at < board.program.size() ? board.program[at] : 0;
        blank = blank && (c == ' ' || c == 0);
        same = same && c == own;
    }
    return !blank && !same;
}

} // namespace spelunk::batrider_boxes
