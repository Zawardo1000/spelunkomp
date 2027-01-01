// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// Touch movement 1:1 (Game::moveShip) in the games whose field is wider than the picture, the view going across it with
// the ship: where the view is put with the ship, so that the field is seen as far to each side as with the stick, and the
// ship is not drawn going back and forth.
//
// The ship is drawn at its whole pixels across the field less the view's, each cut to a whole one by itself. The stick goes
// some pixels a frame and it does not show there, but with the finger slow the ship would be drawn a pixel on, then back,
// each time the view's part of a pixel and the ship's in the picture make a whole one together. The view is put less by as
// much as that then, and is given it back at the next step: it goes as far in the end.
//
// With both players in, the view goes by both ships' steps, and no place of it put before them is where it will be: each
// ship is put where it was asked to be once both have taken theirs (touch_both.h), by the view's whole pixels, as
// the picture is drawn.
//
// Places are the game's own words, `pixel` of them to a pixel (a power of 2).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>

namespace spelunk {

struct TouchView {
    int32_t word = 0, held = 0; // (the view's word once the ship has taken its step, and how much less it is than its place)

    // The view's place, its word being `now` (one that something else has moved since is its place)
    int32_t Place(int32_t now, int32_t pixel) const {
        return now + (std::abs(now - word) <= pixel / 8 ? held : 0);
    }
    // The view's word to write as the ship is put at `put` in the picture, from `at`, for the game's step to take it to
    // `to`. `share`: how much of a step across the field is the view's; `edges`: where the view is kept; `hold`: whether
    // it is put less (not with both players in: the ships are put by its whole pixels then)
    int32_t Put(int32_t place, int32_t at, int32_t put, int32_t to, double share, const int32_t (&edges)[2], int32_t pixel, bool hold = true) {
        const double more = share / (1 - share);
        const int32_t after = static_cast<int32_t>(std::lround(std::clamp(place + (to - at) * more, double(edges[0]), double(edges[1]))));
        const int32_t part = after & (pixel - 1), rounding = pixel / 64; // (the game's steps are whole words)
        held = hold ? std::clamp(part + (to & (pixel - 1)) - (pixel - 1 - rounding), 0, part) : 0;
        word = after - held;
        return std::clamp(word - static_cast<int32_t>(std::lround((to - put) * more)), edges[0], edges[1]);
    }
};

// The view's share of the ship's step where the two go along the line to a point they reach together, one each way
// (across the field: the ship's place, the view's). None where that is not below the whole step, which only a ship off
// those lines could ask
inline double TouchViewShare(int32_t place, int32_t at, int32_t put, int32_t to, const int32_t (&leftmost)[2], const int32_t (&rightmost)[2]) {
    const int32_t(&point)[2] = (to != put ? to > put : to > at) ? rightmost : leftmost;
    const int32_t way = point[0] - (at + place);
    const double share = way != 0 ? static_cast<double>(point[1] - place) / way : 1.0;
    return share >= 0 && share < 0.95 ? share : 0;
}

} // namespace spelunk
