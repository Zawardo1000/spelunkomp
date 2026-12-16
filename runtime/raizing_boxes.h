// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The hit boxes of Raizing's games before Battle Garegga on Toaplan's second board (Sorcer Striker, Kingdom
// Grandprix), which test hits the same way (found 2026-12-16 in both programs; their names headers give the places):
//
// Positions are words in 128ths of a pixel: along the stage (x: 3000 to D000 is the picture) and across it (y: 4400 to
// BC00). Each frame the game lists the boxes of the players' side: the ships and their shots, a record's address and
// its box (x from, x to, y to, y from) an entry of 12 bytes. Enemies test themselves against that list: their boxes
// against the shots (the shot test: the boxes named by a word the enemy sets before it, most often its picture's but a
// large enemy's or a boss's its own, so they are read there, by a hook), their boxes against a ship (the enemies whose
// bodies hit it), or a bullet's point against a ship.
//
// The enemies and bullets are records of 0x20 bytes (a pool after a few larger ones). Word 0: bit 15 in use, bit 14
// free, bit 12 going (tested no more); its low byte 21 a bullet; 00 with byte 2 F0 to FF, a body that hits the ship.
// Position at +8 (along), +A (across), its picture at +14, which is also its boxes' unless it says otherwise: a long a
// picture in the box tables, to a word, the count less one, and that many boxes of four words: from y, to y, to x,
// from x, from the position.
#pragma once

#include "game.h"
#include "native68k.h"

#include <cstdint>
#include <utility>
#include <vector>

namespace spelunk::raizing {

struct Places {
    uint32_t list;          // the list's first entry (or, with listPointer, a long holding where it is)
    bool listPointer;       // (Kingdom Grandprix keeps two lists, this frame's and the last, and swaps them)
    uint32_t count;         // the list's entries less one (a word; -1: none)
    uint32_t player1, player2;
    uint32_t pool, poolEnd; // the records of 0x20 bytes
    uint32_t boxTables;
    uint32_t shotTestBoxes; // the word naming the boxes of an enemy's shot test
};

// The boxes each enemy's shot test used, the record's and its boxes', and in which frame: kept by the game's hook on
// its shot test (Tested)
inline std::vector<std::pair<uint32_t, uint32_t>> g_tested;
inline uint64_t g_testedFrame = ~0ull;

// A word of the program's ROM (below 100000) or of work RAM (100000), where the 68000 reads it (0 elsewhere)
inline uint32_t Word(const Board &board, uint32_t address) {
    address &= 0xFFFFFE;
    if (address < board.program.size()) {
        return static_cast<uint32_t>(board.program[address] << 8 | board.program[address + 1]);
    }
    if ((address & 0xFF0000) == 0x100000) {
        return static_cast<uint32_t>(board.ram[address & 0xFFFF] << 8 | board.ram[(address + 1) & 0xFFFF]);
    }
    return 0;
}
inline uint32_t Long(const Board &board, uint32_t address) {
    return Word(board, address) << 16 | Word(board, address + 2);
}

// The hook on the shot test (at its first instruction: the enemy in A6, its boxes named)
inline void Tested(const Board &board, const M68K &cpu, const Places &at) {
    if (g_testedFrame != board.frame) {
        g_tested.clear();
        g_testedFrame = board.frame;
    }
    g_tested.emplace_back(cpu.a[6] & 0xFFFFFF, Word(board, at.shotTestBoxes));
}

// A box of the game's (from x, to x, from y, to y: its words) in the board's pixels: x up the stage from the picture's
// left as the board draws it (before it is turned), y across it from the top
inline HitBox Box(int x0, int x1, int y0, int y1, HitBox::Kind kind) {
    constexpr int kLeft = 0x3000, kTop = 0x4400; // (the picture's first pixel along and across)
    return {static_cast<float>(x0 - kLeft) / 128.0f, static_cast<float>(y0 - kTop) / 128.0f,
            static_cast<float>(x1 - kLeft) / 128.0f, static_cast<float>(y1 - kTop) / 128.0f, kind};
}

// An object's boxes from the box tables, as the game makes them (Sorcer Striker's FEC2): 16-bit sums, a box wholly off
// the picture left out (the game tests none of it), and one reaching back past the picture's start begun there
inline void Boxes(const Board &board, const Places &at, uint32_t record, uint32_t boxes, HitBox::Kind kind,
                  std::vector<HitBox> &out) {
    const uint32_t x = Word(board, record + 8), y = Word(board, record + 10);
    uint32_t box = Long(board, at.boxTables + (boxes & 0x3FFF) * 4) & 0xFFFFFF;
    const int count = static_cast<int16_t>(Word(board, box)) + 1;
    box += 2;
    for (int i = 0; i < count && i < 16; i++, box += 8) {
        const auto word = [&](uint32_t k) { return Word(board, box + k); };
        const uint32_t yFrom = (y + word(0)) & 0xFFFF, yTo = (y + word(2)) & 0xFFFF, xTo = (x + word(4)) & 0xFFFF;
        if (yFrom >= 0xBC00 || yTo < 0x4400 || xTo < 0x3000) {
            continue;
        }
        const uint32_t xFrom = x + word(6); // (unsigned: past 0xFFFF a carry)
        uint32_t from = xFrom & 0xFFFF;
        if (word(6) & 0x8000) {
            if (xFrom <= 0xFFFF) {
                from = 0x3000; // (no carry from a negative offset: it went back past 0)
            }
        } else if (xFrom > 0xFFFF) {
            continue;
        }
        if (from >= 0xD000) {
            continue;
        }
        out.push_back(Box(static_cast<int>(from), static_cast<int>(xTo), static_cast<int>(yFrom), static_cast<int>(yTo), kind));
    }
}

// Game::hitBoxes: as the game's tests see them after the frame
inline void HitBoxes(const Board &board, const Places &at, std::vector<HitBox> &out) {
    // The players' side: the ships and their shots, as the game listed them this frame
    const uint32_t list = at.listPointer ? Long(board, at.list) & 0xFFFFFF : at.list;
    const int listed = static_cast<int16_t>(Word(board, at.count)) + 1;
    for (int n = 0; n < listed && n < 0x80; n++) {
        const uint32_t entry = list + static_cast<uint32_t>(n) * 12;
        const uint32_t record = Long(board, entry) & 0xFFFFFF;
        if (record == 0) {
            continue; // (a shot spent on an enemy this frame)
        }
        const bool ship = record == at.player1 || record == at.player2;
        out.push_back(Box(static_cast<int>(Word(board, entry + 4)), static_cast<int>(Word(board, entry + 6)),
                          static_cast<int>(Word(board, entry + 10)), static_cast<int>(Word(board, entry + 8)),
                          ship ? HitBox::Ship : HitBox::Shot));
    }
    // The enemies the shots can hurt: those whose shot test ran, with the boxes it tested (this frame, or one of the
    // few before: run-ahead's, unseen)
    if (board.frame - g_testedFrame - 1 < 4) {
        for (const auto &[record, boxes] : g_tested) {
            if ((Word(board, record) & 0xD000) == 0x8000) {
                Boxes(board, at, record, boxes, HitBox::Ground, out);
            }
        }
    }
    // The bullets, and the enemies whose bodies hit the ship
    for (uint32_t record = at.pool; record < at.poolEnd; record += 0x20) {
        const uint32_t flags = Word(board, record);
        if ((flags & 0xD000) != 0x8000) {
            continue;
        }
        if ((flags & 0xFF) == 0x21) {
            const int x = static_cast<int>(Word(board, record + 8)), y = static_cast<int>(Word(board, record + 10));
            out.push_back(Box(x, x + 1, y, y + 1, HitBox::Bullet)); // (its point)
        } else if ((flags & 0xFF) == 0 && board.ram[(record + 2) & 0xFFFF] >= 0xF0) {
            Boxes(board, at, record, Word(board, record + 0x14), HitBox::Body, out);
        }
    }
}

} // namespace spelunk::raizing
