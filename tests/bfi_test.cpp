// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Unit tests for port/bfi.h (subframe cadence calculation and high-refresh display mode selection).
#include "../port/bfi.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

int g_failed = 0;

void Expect(bool cond, const char *what) {
    if (!cond) {
        fprintf(stderr, "FAIL: %s\n", what);
        g_failed++;
    }
}

SDL_DisplayMode MakeMode(int w, int h, float density, float hz) {
    SDL_DisplayMode m{};
    m.w = w;
    m.h = h;
    m.pixel_density = density;
    m.refresh_rate = hz;
    return m;
}

void TestCadence() {
    using namespace port;
    // Off never activates
    Expect(!BfiCadenceFor(120.0, BfiMode::Off).active(), "Off at 120Hz");
    Expect(!BfiCadenceFor(240.0, BfiMode::Off).active(), "Off at 240Hz");

    // Below 120Hz or non-integer multiples of 60Hz are rejected
    for (double hz : {0.0, 50.0, 59.94, 60.0, 75.0, 90.0, 100.0, 144.0, 165.0}) {
        Expect(!BfiCadenceFor(hz, BfiMode::Sharpest).active(), "Rejected non-BFI rate (Sharpest)");
        Expect(!BfiCadenceFor(hz, BfiMode::Brighter).active(), "Rejected non-BFI rate (Brighter)");
    }

    // 120 Hz (and NTSC 119.88 Hz): 1 lit, 1 black in both modes
    for (double hz : {119.88, 120.0}) {
        const BfiCadence s = BfiCadenceFor(hz, BfiMode::Sharpest);
        Expect(s.active() && s.refreshes == 2 && s.lit == 1 && s.black == 1, "120Hz Sharpest");
        Expect(std::fabs(s.effectiveHz - hz / 2.0) < 0.01, "120Hz Sharpest effectiveHz");

        const BfiCadence b = BfiCadenceFor(hz, BfiMode::Brighter);
        Expect(b.active() && b.refreshes == 2 && b.lit == 1 && b.black == 1, "120Hz Brighter");
    }

    // 180 Hz: Sharpest = 1 lit + 2 black; Brighter = 2 lit + 1 black
    {
        const BfiCadence s = BfiCadenceFor(180.0, BfiMode::Sharpest);
        Expect(s.active() && s.refreshes == 3 && s.lit == 1 && s.black == 2, "180Hz Sharpest");
        const BfiCadence b = BfiCadenceFor(180.0, BfiMode::Brighter);
        Expect(b.active() && b.refreshes == 3 && b.lit == 2 && b.black == 1, "180Hz Brighter");
    }

    // 240 Hz (and 239.76 Hz): Sharpest = 1 lit + 3 black; Brighter = 2 lit + 2 black
    for (double hz : {239.76, 240.0}) {
        const BfiCadence s = BfiCadenceFor(hz, BfiMode::Sharpest);
        Expect(s.active() && s.refreshes == 4 && s.lit == 1 && s.black == 3, "240Hz Sharpest");
        const BfiCadence b = BfiCadenceFor(hz, BfiMode::Brighter);
        Expect(b.active() && b.refreshes == 4 && b.lit == 2 && b.black == 2, "240Hz Brighter");
    }

    // 360 Hz: Sharpest = 1 lit + 5 black; Brighter = 3 lit + 3 black
    {
        const BfiCadence s = BfiCadenceFor(360.0, BfiMode::Sharpest);
        Expect(s.active() && s.refreshes == 6 && s.lit == 1 && s.black == 5, "360Hz Sharpest");
        const BfiCadence b = BfiCadenceFor(360.0, BfiMode::Brighter);
        Expect(b.active() && b.refreshes == 6 && b.lit == 3 && b.black == 3, "360Hz Brighter");
    }

    // 480 Hz: Sharpest = 1 lit + 7 black; Brighter = 4 lit + 4 black
    {
        const BfiCadence s = BfiCadenceFor(480.0, BfiMode::Sharpest);
        Expect(s.active() && s.refreshes == 8 && s.lit == 1 && s.black == 7, "480Hz Sharpest");
        const BfiCadence b = BfiCadenceFor(480.0, BfiMode::Brighter);
        Expect(b.active() && b.refreshes == 8 && b.lit == 4 && b.black == 4, "480Hz Brighter");
    }
}

void TestModeSelection() {
    using namespace port;

    // 4K 120Hz desktop where max supported is 120Hz -> returns -1 (keep borderless fullscreen, no mode switch)
    {
        SDL_DisplayMode cur = MakeMode(3840, 2160, 1.0f, 120.0f);
        SDL_DisplayMode m0 = MakeMode(3840, 2160, 1.0f, 60.0f);
        SDL_DisplayMode m1 = MakeMode(3840, 2160, 1.0f, 120.0f);
        const SDL_DisplayMode *list[] = {&m0, &m1};
        Expect(HighRefreshModeIndex(list, 2, cur) == -1, "4K120 desktop stays borderless");
    }

    // 4K 60Hz desktop on a display supporting 120Hz and 240Hz -> picks 240Hz
    {
        SDL_DisplayMode cur = MakeMode(3840, 2160, 1.0f, 60.0f);
        SDL_DisplayMode m0 = MakeMode(3840, 2160, 1.0f, 60.0f);
        SDL_DisplayMode m1 = MakeMode(3840, 2160, 1.0f, 120.0f);
        SDL_DisplayMode m2 = MakeMode(3840, 2160, 1.0f, 144.0f);
        SDL_DisplayMode m3 = MakeMode(3840, 2160, 1.0f, 240.0f);
        const SDL_DisplayMode *list[] = {&m0, &m1, &m2, &m3};
        Expect(HighRefreshModeIndex(list, 4, cur) == 3, "4K60 desktop picks 240Hz over 120Hz/144Hz");
    }

    // 1440p 120Hz desktop on a display supporting 240Hz -> picks 240Hz
    {
        SDL_DisplayMode cur = MakeMode(2560, 1440, 1.0f, 120.0f);
        SDL_DisplayMode m0 = MakeMode(2560, 1440, 1.0f, 120.0f);
        SDL_DisplayMode m1 = MakeMode(2560, 1440, 1.0f, 240.0f);
        const SDL_DisplayMode *list[] = {&m0, &m1};
        Expect(HighRefreshModeIndex(list, 2, cur) == 1, "120Hz desktop upgrades to 240Hz");
    }

    // 1440p 144Hz desktop on a display supporting 120Hz -> picks 120Hz (valid BFI rate)
    {
        SDL_DisplayMode cur = MakeMode(2560, 1440, 1.0f, 144.0f);
        SDL_DisplayMode m0 = MakeMode(2560, 1440, 1.0f, 60.0f);
        SDL_DisplayMode m1 = MakeMode(2560, 1440, 1.0f, 120.0f);
        SDL_DisplayMode m2 = MakeMode(2560, 1440, 1.0f, 144.0f);
        const SDL_DisplayMode *list[] = {&m0, &m1, &m2};
        Expect(HighRefreshModeIndex(list, 3, cur) == 1, "144Hz desktop switches to 120Hz for BFI");
    }

    // Never picks a mode with a different resolution or pixel density (preserves HiDPI/HDR)
    {
        SDL_DisplayMode cur = MakeMode(1920, 1080, 2.0f, 60.0f);
        SDL_DisplayMode m0 = MakeMode(1920, 1080, 1.0f, 240.0f); // different density & pixel size
        SDL_DisplayMode m1 = MakeMode(3840, 2160, 1.0f, 120.0f); // same pixels, different density
        SDL_DisplayMode m2 = MakeMode(1920, 1080, 2.0f, 120.0f); // exact match
        const SDL_DisplayMode *list[] = {&m0, &m1, &m2};
        Expect(HighRefreshModeIndex(list, 3, cur) == 2, "Preserves pixel resolution and density");
    }

    // 60Hz-only display -> returns -1
    {
        SDL_DisplayMode cur = MakeMode(1920, 1080, 1.0f, 60.0f);
        SDL_DisplayMode m0 = MakeMode(1920, 1080, 1.0f, 60.0f);
        const SDL_DisplayMode *list[] = {&m0};
        Expect(HighRefreshModeIndex(list, 1, cur) == -1, "60Hz-only returns -1");
    }
}

} // namespace

int main() {
    TestCadence();
    TestModeSelection();
    if (g_failed) {
        fprintf(stderr, "bfi_test: %d failed\n", g_failed);
        return 1;
    }
    fprintf(stderr, "bfi_test: all passed\n");
    return 0;
}
