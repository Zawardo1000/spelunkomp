// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The view put with the ship under Touch movement 1:1 (runtime/touch_view.h): the ship, drawn at its whole pixels across the
// field less the view's, is where it is in the picture at any speed of the finger, and the view goes as far as it would.
// c++ -std=c++20 tests/touch_view_test.cpp -o /tmp/touch-view-test
#include "../runtime/touch_view.h"

#include <cstdio>

namespace {

int failed = 0;

// A ship going across the picture `speed` words a frame and back, `step` of them the game's own each frame, the view's share
// of its way across the field a quarter
void Sweep(int32_t pixel, int32_t speed, int32_t step) {
    const int32_t edges[2] = {0, 200 * pixel};
    const double share = 0.25, more = share / (1 - share);
    spelunk::TouchView kept;
    int32_t view = 20 * pixel, at = 40 * pixel + pixel / 3, wrong = 0;
    const int32_t from = view, begun = at;
    for (int frame = 0; frame < 400; frame++) {
        const int32_t way = frame < 200 ? 1 : -1, to = at + way * speed, put = to - way * step;
        view = kept.Put(kept.Place(view, pixel), at, put, to, share, edges, pixel);
        view += static_cast<int32_t>(std::lround(way * step * more)); // (the game's step)
        wrong += (to + view) / pixel - view / pixel != to / pixel;
        at = to;
        // (each step rounded to a whole word: half a one a frame at most)
        if (frame == 199 && std::abs(kept.Place(view, pixel) - from - (at - begun) * more) > pixel / 4 + 100) {
            printf("FAIL: pixel %d, speed %d, step %d: the view is not where the ship's way takes it\n", pixel, speed, step);
            failed++;
        }
    }
    if (wrong) {
        printf("FAIL: pixel %d, speed %d, step %d: drawn elsewhere in %d frames\n", pixel, speed, step, wrong);
        failed++;
    }
}

} // namespace

int main() {
    for (const int32_t pixel : {128, 65536}) {
        for (int32_t speed = pixel / 16; speed <= pixel; speed += pixel / 16 + 1) {
            Sweep(pixel, speed, 0);
            Sweep(pixel, speed, 2 * pixel);
        }
    }
    printf("%s\n", failed ? "FAILED" : "ok");
    return failed ? 1 : 0;
}
