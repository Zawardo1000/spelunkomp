// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// Touch movement 1:1 (Game::moveShip, Game::shipAt) in Armed Police Batrider and Battle Bakraid, whose ship is steered
// the same way (Batrider's 02F1B8 on, Bakraid's 030018 on):
//
// The ship's task leans it by a word that goes 0 to 8 (4 level) while it is flown, the first index of its boxes'
// tables (Places::shipLook1), and is 0x0E as its bomb goes off, steered as ever; other values are its own moves (a ship
// flying in, one lost). Along, the stick steps the
// position by the ship's speed and keeps it within 0x800 to 0x8E00. Across, the field is wider than the picture, and
// the stick moves the view with the ship: to the left by the ship's step x view / (across - 0x400), to the right by
// its step x (0x2800 - view) / (0x9800 - across), each at most the ship's step, so that the view keeps its share of
// the way to the field's side as the ship goes (it is at 0 as the ship is at 0x400, at 0x2800 as it is at 0x9800); the
// view is kept within 0 to 0x2800 and the ship within 0x400 to 0x7380 of it. With the other player in, the view is not
// moved so far that the other ship would leave the picture.
//
// 1:1 puts the ship where the finger says in the picture, and the view where the stick would have it for the ship to
// go as far in the picture (not with player 2 in), so the field is seen as far to each side as with the stick.
#pragma once

#include "batrider_boxes.h"

#include <algorithm>
#include <cmath>

namespace spelunk::batrider_boxes {

struct TouchPlaces {
    uint32_t player2;
    bool (*inStage)(const Board &board);
};
constexpr int kTouchLeanMost = 8, kTouchBombing = 0x0E;
constexpr int kTouchAlong[2] = {0x800, 0x8E00}, kTouchInView[2] = {0x400, 0x7380}, kTouchViewMost = 0x2800;
constexpr int kTouchFieldLeft = 0x400, kTouchFieldRight = 0x9800;

inline bool TouchSteered(const Board &board, const Places &at, const TouchPlaces &touch) {
    const int look = Word(board, at.player1 + static_cast<uint32_t>(at.shipLook1));
    return (Word(board, at.player1) & 0x8000) && (look <= kTouchLeanMost || look == kTouchBombing) && touch.inStage(board);
}
// From the position to the middle of the ship's first box, in 128ths (along, across): the level ship's (the box is
// found by the lean, the first index, and moves a pixel as the ship leans: the finger goes with the ship, not its box),
// in its first picture (the second index, which goes past the level ship's pictures as the bomb goes off)
constexpr int kTouchLevel = 4;
inline void TouchMiddle(const Board &board, const Places &at, int &along, int &across) {
    uint32_t box = Long(board, at.player1 + static_cast<uint32_t>(at.shipBoxes)) & 0xFFFFFF;
    box += static_cast<uint32_t>(Signed(board, box + kTouchLevel));
    box += static_cast<uint32_t>(Signed(board, box));
    along = Signed(board, box + 2);
    across = Signed(board, box + 6);
}
inline bool TouchShipAt(const Board &board, const Places &at, const TouchPlaces &touch, float &x, float &y) {
    if (!TouchSteered(board, at, touch)) {
        return false;
    }
    int along = 0, across = 0;
    TouchMiddle(board, at, along, across);
    x = static_cast<float>(static_cast<int>(Word(board, at.player1 + static_cast<uint32_t>(at.shipAlong))) + along) / 128.0f;
    y = static_cast<float>(static_cast<int>(Word(board, at.player1 + static_cast<uint32_t>(at.shipAcross))) - static_cast<int>(Word(board, at.view)) + across) /
        128.0f;
    return true;
}
inline bool TouchMoveShip(Board &board, const Places &at, const TouchPlaces &touch, float &x, float &y, bool put) {
    if (!TouchSteered(board, at, touch)) {
        return false;
    }
    int middleAlong = 0, middleAcross = 0;
    TouchMiddle(board, at, middleAlong, middleAcross);
    const int along = std::clamp(static_cast<int>(std::lround(x * 128.0f)) - middleAlong, kTouchAlong[0], kTouchAlong[1]);
    const int inView = std::clamp(static_cast<int>(std::lround(y * 128.0f)) - middleAcross, kTouchInView[0], kTouchInView[1]);
    x = static_cast<float>(along + middleAlong) / 128.0f;
    y = static_cast<float>(inView + middleAcross) / 128.0f;
    if (put) {
        const double view = Word(board, at.view), across = Word(board, at.player1 + static_cast<uint32_t>(at.shipAcross));
        double newView = view;
        if (!(Word(board, touch.player2) & 0x8000)) {
            // (the view keeps its share of the way to the side the ship goes to, as the stick's steps keep it)
            // (a share of 1 or more, the ship at the picture's side, the stick moves the view with it: left as it is)
            if (inView < across - view && across > kTouchFieldLeft) {
                const double share = view / (across - kTouchFieldLeft);
                if (share < 1) {
                    newView = share * ((inView - share * kTouchFieldLeft) / (1 - share) - kTouchFieldLeft);
                }
            } else if (inView > across - view && across < kTouchFieldRight) {
                const double share = (kTouchViewMost - view) / (kTouchFieldRight - across);
                if (share < 1) {
                    newView = kTouchViewMost - share * (kTouchFieldRight - (inView + kTouchViewMost - share * kTouchFieldRight) / (1 - share));
                }
            }
        }
        const int viewWord = std::clamp(static_cast<int>(std::lround(newView)), 0, kTouchViewMost);
        const auto write = [&board](uint32_t address, int word) {
            board.ram[address & 0xFFFF] = static_cast<uint8_t>(word >> 8);
            board.ram[(address + 1) & 0xFFFF] = static_cast<uint8_t>(word);
        };
        write(at.player1 + static_cast<uint32_t>(at.shipAlong), along);
        write(at.player1 + static_cast<uint32_t>(at.shipAcross), inView + viewWord);
        write(at.view, viewWord);
    }
    return true;
}
} // namespace spelunk::batrider_boxes
