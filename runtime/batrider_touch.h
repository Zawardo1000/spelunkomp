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
// go as far in the picture (not with player 2 in), so the field is seen as far to each side as with the stick. Not as it is
// asked, when the game reads its controls, but as the ship's step begins (each pilot's code calls the step across, Batrider's
// 02F23C and Bakraid's 030090, then the one along): the game reads them in an interrupt, which can come between two of its
// tasks, and a picture made in between had the ship where it was put, its step yet to come.
#pragma once

#include "batrider_boxes.h"
#include "touch_view.h"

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
constexpr int32_t kTouchViewEdges[2] = {0, kTouchViewMost};
constexpr int32_t kTouchLeftmost[2] = {kTouchFieldLeft, 0}, kTouchRightmost[2] = {kTouchFieldRight, kTouchViewMost}; // (the ship, the view)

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
// Where the ship was last asked to be put, for its next step. As Daioh's (games/daioh/src/game.cpp): frames are run in between that
// are then taken back, so a step does not use it up, but it holds only for a ship where it was as it was asked, or as it was put
constexpr uint64_t kTouchNever = ~uint64_t(0), kTouchLateMost = 8; // (the game's own frame can take a few of the board's)
struct TouchAsked {
    uint64_t in = kTouchNever; // (the board's frame of the asking)
    int along = 0, inView = 0, to = 0; // (where it is put, and in the picture where its step then takes it)
    int from[2] = {}, put[2] = {};     // (the position's words, along and across, as it was asked and as last put)
    TouchView view;
};
inline TouchAsked g_touchAsked;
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
    if (!put) {
        g_touchAsked.to = inView;
    } else {
        g_touchAsked.in = board.frame;
        g_touchAsked.along = along;
        g_touchAsked.inView = inView;
        g_touchAsked.from[0] = Word(board, at.player1 + static_cast<uint32_t>(at.shipAlong));
        g_touchAsked.from[1] = Word(board, at.player1 + static_cast<uint32_t>(at.shipAcross));
    }
    return true;
}
// As a ship's step begins (its record in A6)
inline void TouchStep(Board &board, const Places &at, const TouchPlaces &touch, uint32_t record) {
    TouchAsked &asked = g_touchAsked;
    const uint32_t alongAt = at.player1 + static_cast<uint32_t>(at.shipAlong), acrossAt = at.player1 + static_cast<uint32_t>(at.shipAcross);
    const auto is = [&](const int place[2]) {
        return static_cast<int>(Word(board, alongAt)) == place[0] && static_cast<int>(Word(board, acrossAt)) == place[1];
    };
    if ((record & 0xFFFFFF) != at.player1 || asked.in == kTouchNever || board.frame < asked.in || board.frame > asked.in + kTouchLateMost ||
        !TouchSteered(board, at, touch) || (!is(asked.from) && !is(asked.put))) {
        return;
    }
    const int viewNow = Word(board, at.view), inViewNow = Word(board, acrossAt) - viewNow, view = asked.view.Place(viewNow, 128);
    const double share = Word(board, touch.player2) & 0x8000 ? 0 : TouchViewShare(view, inViewNow, asked.inView, asked.to, kTouchLeftmost, kTouchRightmost);
    const int viewWord = asked.view.Put(view, inViewNow, asked.inView, asked.to, share, kTouchViewEdges, 128);
    const auto write = [&board](uint32_t address, int word) {
        board.ram[address & 0xFFFF] = static_cast<uint8_t>(word >> 8);
        board.ram[(address + 1) & 0xFFFF] = static_cast<uint8_t>(word);
    };
    write(alongAt, asked.along);
    write(acrossAt, asked.inView + viewWord);
    write(at.view, viewWord);
    asked.put[0] = asked.along;
    asked.put[1] = asked.inView + viewWord;
}
inline void TouchKept(Archive &ar) {
    ar.Pod(g_touchAsked);
}
} // namespace spelunk::batrider_boxes
