// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// Touch movement 1:1 (Game::moveShip) with both players in, in the games whose field is wider than the picture: the view goes
// across it by both ships, after moveShip has put them. Each ship is put where it was asked to be in the picture once the view
// has moved by both: it stays there whatever the other does, and where the game takes two steps for one reading of the controls.
//
// The picture is drawn by the view's whole pixels, and the ship is put by them too.
#pragma once

#include "as_player.h"
#ifdef SPELUNK_CAVE68K
#include "native68k.h"
#endif

#include <array>
#include <cstdint>

namespace spelunk {

// Where a ship was asked to be in the picture, last
template <typename Place>
struct TouchAsked {
    Place to{}, before{}; // (`before`: where it was asked to be the frame before, and was put)
    uint64_t frame = 0;   // (asked in this one; 0: never)

    // Whether it was lately: in a game slowed down, two frames can go by with nothing asked
    bool Lately(uint64_t now) const {
        return frame != 0 && now - frame <= 2;
    }

    void Ask(const Place &place, uint64_t now) {
        before = Lately(now) ? to : place;
        to = place;
        frame = now;
    }
};

// From the game's hook where the view has moved by both ships: `put(place)` with each ship asked to be somewhere, as player
// 1's (AsPlayer)
template <typename Place, typename Put>
void PutOnceMoved(Board &board, TouchAsked<Place> &ship, const Put &put) {
    for (int player = 0; player < 2; player++) {
        const AsPlayer as(board, player);
        if (ship.Lately(board.frame)) {
            put(ship.to);
        }
    }
}

// The same for a game whose moveShip writes the ship's place in the picture and no more: PutAgain(g, whether the ships' steps
// are still to come there), once g has its moveShip, shipAt and shipKept, and put_again::Put from the game's own hook; or
// PutAgainAt below
namespace put_again {
    inline bool (*moveShip)(Board &board, float &x, float &y, bool put) = nullptr;
    inline void (*kept)(Archive &ar) = nullptr;
    inline bool stepsToCome = false;
    inline TouchAsked<std::array<float, 2>> asked; // (after the ships' steps, where it is to be; before them, where it was put, a step short)

    inline bool Move(Board &board, float &x, float &y, bool put) {
        const bool can = moveShip(board, x, y, put);
        if (can && (!put || stepsToCome)) {
            asked.Ask({x, y}, board.frame);
        }
        return can;
    }
    // (with both in: the view goes by a ship alone only as that one goes, and the port puts it with that counted in)
    inline void Put(Board &board) {
        for (int player = 0; player < 2; player++) {
            const AsPlayer as(board, player);
            float x = 0, y = 0;
            if (!ThisGame().shipAt(board, x, y)) {
                return;
            }
        }
        PutOnceMoved(board, asked, [&board](const std::array<float, 2> &place) {
            float x = place[0], y = place[1];
            moveShip(board, x, y, true);
        });
    }
} // namespace put_again
inline void PutAgain(Game &g, bool stepsToCome) {
    put_again::moveShip = g.moveShip;
    put_again::kept = g.shipKept;
    put_again::stepsToCome = stepsToCome;
    g.moveShip = put_again::Move;
    g.shipKept = [](Archive &ar) {
        if (put_again::kept) {
            put_again::kept(ar);
        }
        ar.Pod(put_again::asked);
    };
}

#ifndef SPELUNK_INTERPRETED_ONLY
// PutAgain from a place `at` in the program, once g has its start too: for the games that move their ships back by the view's
// way in the picture as it goes. (A place the game comes to for each ship, its step taken, will do: both are put there again
// each time, and the one whose step is to come once more after it)
namespace put_again {
    inline void (*start)(Board &board) = nullptr;
    inline uint32_t at = 0;
    inline Board *board = nullptr;

    inline void Start(Board &of) {
        if (start) {
            start(of);
        }
        board = &of;
#ifdef SPELUNK_CAVE68K
        AddHook(at, "touch: the view has moved", [](M68K &) {
            Put(*board);
            return false; // (the game's own code goes on)
        });
#else
        of.cpu.SetNativeCall(at, [](auto &, void *) {
            Put(*board);
            return false; // (the game's own code goes on)
        }, nullptr);
#endif
    }
} // namespace put_again
inline void PutAgainAt(Game &g, uint32_t at, bool stepsToCome) {
    PutAgain(g, stepsToCome);
    put_again::start = g.start;
    put_again::at = at;
    g.start = put_again::Start;
}
#endif

} // namespace spelunk
