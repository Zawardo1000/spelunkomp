// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// Touch movement 1:1 (Game::moveShip, Game::shipAt) in Psikyo's 68000 games: Samurai Aces, Gunbird, Strikers 1945 and
// Tengai. Each keeps player 1's ship's place as two longs in 16.16 (the high word the whole pixel its box is made from and
// it is drawn at, the low the steps between), steers it by adding its step to them while the stick is held, and keeps
// the whole pixels within its edges. A game gives where its longs are, its box about the whole pixel and its edges, as it
// has them now, and whether the player steers the ship now (not while it is lost, flies in by itself or the demo plays)
#pragma once

#include "../machine/board.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace spelunk::psikyo {

struct TouchShip {
    // The longs: the board's x from the first, its y from the second (the picture stood up: the game's up the board's x)
    uint32_t x, y;
    // The ship's box from the whole pixel, both ends in it: its first and last pixel each way, in the board's x and y
    int boxX[2], boxY[2];
    // The whole pixels the game's steering keeps the place within, each way
    int edgesX[2], edgesY[2];
};

inline int32_t TouchLong(const Board &board, uint32_t address) {
    const auto byte = [&](uint32_t a) { return static_cast<uint32_t>(board.ram[a & 0x1FFFF]); };
    return static_cast<int32_t>(byte(address) << 24 | byte(address + 1) << 16 | byte(address + 2) << 8 | byte(address + 3));
}
// The middle of the box, from the place (the box is a whole pixel's: the place's fraction moves it on)
inline float TouchMiddle(const int box[2]) {
    return (box[0] + box[1] + 1) / 2.0f;
}
inline void TouchShipAt(const Board &board, const TouchShip &s, float &x, float &y) {
    x = TouchLong(board, s.x) / 65536.0f + TouchMiddle(s.boxX);
    y = TouchLong(board, s.y) / 65536.0f + TouchMiddle(s.boxY);
}
// The place brought within the edges, and the ship put there if `put`
inline void TouchMoveShip(Board &board, const TouchShip &s, float &x, float &y, bool put) {
    const float middleX = TouchMiddle(s.boxX), middleY = TouchMiddle(s.boxY);
    x = std::clamp(x, s.edgesX[0] + middleX, s.edgesX[1] + middleX);
    y = std::clamp(y, s.edgesY[0] + middleY, s.edgesY[1] + middleY);
    if (put) {
        const auto write = [&board](uint32_t address, float value) {
            const uint32_t fixed = static_cast<uint32_t>(static_cast<int32_t>(std::lround(value * 65536.0f)));
            for (int i = 0; i < 4; i++) {
                board.ram[(address + i) & 0x1FFFF] = static_cast<uint8_t>(fixed >> (24 - i * 8));
            }
        };
        write(s.x, x - middleX);
        write(s.y, y - middleY);
    }
}

} // namespace spelunk::psikyo
