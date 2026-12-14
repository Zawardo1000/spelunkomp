// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// machine/list_pace.h: which frames a game on Cave's 68000 boards was late with
#include "../machine/list_pace.h"

#include <cstdio>

static int failures = 0;
static void Expect(int got, int want, const char *what) {
    if (got != want) {
        fprintf(stderr, "list_pace: %s: %d, not %d\n", what, got, want);
        failures++;
    }
}

int main() {
    using spelunk::ListPace;
    {
        ListPace pace;
        int late = 0;
        for (int f = 0; f < 60; f++) {
            late += pace.Late(true, true);
        }
        Expect(late, 0, "a swap every frame");
        for (int f = 0; f < 60; f++) {
            late += pace.Late(f % 2 == 1, true); // (writing its list all the while)
        }
        Expect(late, 30, "half speed, sprites written in every frame");
    }
    {
        ListPace pace;
        int late = 0;
        for (int f = 0; f < 60; f++) {
            late += pace.Late(false, f % 3 != 0);
        }
        Expect(late, 20, "a game that never swaps: the frames with no sprites written");
    }
    {
        ListPace pace;
        pace.Late(true, true);
        int late = 0;
        for (int f = 0; f < 500; f++) {
            late += pace.Late(false, true);
        }
        Expect(late, 8, "a screen that holds one list");
    }
    return failures != 0;
}
