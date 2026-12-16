// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// Preferred side (the Online page's, each player's own): which player the host is in a match of two, from what each
// of the two wants. 0 no preference, 1 player 1, 2 player 2. Kept apart from netplay.cpp so that a test can run it
// (tests/side_preference_test.cpp).
#pragma once

namespace port {

// The host's player, 0 or 1. One who wants a side gets it; both wanting the same one, the coin (a fair one, the host's
// to flip) says; neither wanting one, the host is player 1 as ever
inline int HostPlayer(int hostWants, int otherWants, bool coin) {
    if (hostWants && otherWants && hostWants == otherWants) {
        return coin ? 1 : 0;
    }
    if (hostWants) {
        return hostWants - 1;
    }
    if (otherWants) {
        return otherWants == 1 ? 1 : 0; // (the other wants player 1: the host is player 2)
    }
    return 0;
}

} // namespace port
