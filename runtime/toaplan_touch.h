// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// Touch movement 1:1 (Game::moveShip, Game::shipAt) for Toaplan's games whose ship's place is two words of its record
// in 128ths of a pixel of the picture, which the stick keeps within fixed edges: 1:1 puts it where the finger says
// (the finger going with the ship's position: its box's reaches change as it leans), within the same edges. Each game
// says where its words are, its edges, and when the player steers its ship.
#pragma once

#include "game.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace spelunk::toaplan_touch {

struct Ship {
    uint32_t record, ramMask;  // (the record's address; work RAM's, as the game's Word reads it)
    int along, across;         // (the offsets of the words: along the board's x, across its y)
    int alongEdges[2], acrossEdges[2];
    bool (*steered)(const Board &board);
    int (*alongLeast)(const Board &board); // (where the least along is not fixed: 0 for alongEdges[0])
    int alongOrigin = 0, acrossOrigin = 0; // (the picture's first pixel each way, where it is not at 0)
};

inline int Word(const Board &board, const Ship &ship, int offset) {
    const uint32_t at = (ship.record + static_cast<uint32_t>(offset)) & ship.ramMask;
    return board.ram[at] << 8 | board.ram[(at + 1) & ship.ramMask];
}
inline bool ShipAt(const Board &board, const Ship &ship, float &x, float &y) {
    if (!ship.steered(board)) {
        return false;
    }
    x = static_cast<float>(Word(board, ship, ship.along) - ship.alongOrigin) / 128.0f;
    y = static_cast<float>(Word(board, ship, ship.across) - ship.acrossOrigin) / 128.0f;
    return true;
}
inline bool MoveShip(Board &board, const Ship &ship, float &x, float &y, bool put) {
    if (!ship.steered(board)) {
        return false;
    }
    const int least = ship.alongLeast ? ship.alongLeast(board) : 0;
    const int along = std::clamp(static_cast<int>(std::lround(x * 128.0f)) + ship.alongOrigin, least ? least : ship.alongEdges[0], ship.alongEdges[1]);
    const int across = std::clamp(static_cast<int>(std::lround(y * 128.0f)) + ship.acrossOrigin, ship.acrossEdges[0], ship.acrossEdges[1]);
    x = static_cast<float>(along - ship.alongOrigin) / 128.0f;
    y = static_cast<float>(across - ship.acrossOrigin) / 128.0f;
    if (put) {
        for (const auto &[offset, word] : {std::pair{ship.along, along}, std::pair{ship.across, across}}) {
            const uint32_t at = (ship.record + static_cast<uint32_t>(offset)) & ship.ramMask;
            board.ram[at] = static_cast<uint8_t>(word >> 8);
            board.ram[(at + 1) & ship.ramMask] = static_cast<uint8_t>(word);
        }
    }
    return true;
}

} // namespace spelunk::toaplan_touch
