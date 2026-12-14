// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// Whether a game on Cave's 68000 boards was late with a frame, for what shows its speed. These games write their
// sprites into the list not on show and swap the two when it is whole, so a frame with no swap is one the game did not
// have ready. The writes alone do not tell: a late game is still writing its list, in the late frame too. Where a game
// is not swapping (Hotdog Storm never does, and some screens of Air Gallet and Mazinger Z hold one list), a frame in
// which it wrote no sprites is the late one. A reading of the board, not part of its state.
#pragma once

namespace spelunk {

class ListPace {
public:
    // After each frame of play: the lists were swapped at its start, sprites were written since the one before
    bool Late(bool swapped, bool wrote) {
        if (swapped) {
            m_held = 0;
            return false;
        }
        if (m_held < kMostHeld) {
            m_held++;
            return true;
        }
        return !wrote;
    }

private:
    static constexpr unsigned kMostHeld = 8; // (frames with no swap before the game is taken not to be swapping)
    unsigned m_held = kMostHeld;
};

} // namespace spelunk
