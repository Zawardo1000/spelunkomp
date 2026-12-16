// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// Preferred side: which player the host is, from what each of the two online players wants (port/side_preference.h).
// No game data. Built only when asked for (ninja side-preference-test).
#include "../port/side_preference.h"

#include <cstdio>

int main() {
    int failed = 0;
    auto expect = [&](bool ok, const char *what) {
        printf("%s: %s\n", ok ? "ok" : "FAIL", what);
        failed += !ok;
    };
    using port::HostPlayer;
    expect(HostPlayer(0, 0, false) == 0 && HostPlayer(0, 0, true) == 0, "neither wants a side: the host is player 1");
    expect(HostPlayer(1, 0, true) == 0 && HostPlayer(2, 0, false) == 1, "the host's wish is given");
    expect(HostPlayer(0, 1, false) == 1 && HostPlayer(0, 2, true) == 0, "the joining player's wish is given");
    expect(HostPlayer(1, 2, true) == 0 && HostPlayer(2, 1, false) == 1, "different wishes: each gets theirs");
    expect(HostPlayer(1, 1, false) == 0 && HostPlayer(1, 1, true) == 1, "both want player 1: the coin decides");
    expect(HostPlayer(2, 2, false) == 0 && HostPlayer(2, 2, true) == 1, "both want player 2: the coin decides");
    return failed ? 1 : 0;
}
