// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// c++ -std=c++20 tests/touch_profile_test.cpp port/touch.cpp $(pkg-config --cflags --libs sdl3) -o /tmp/touch-test
#include "../port/touch.h"
#include "../port/bindings.h"
#include <cassert>

int main() {
    using namespace port;
    constexpr unsigned shot = 1u << kFirstButton, bomb = shot << 1, full = shot << 2;
    for (bool native : {true, false}) {
        const unsigned rapid = native ? full : kRapidBit;
        TouchControls pad(native ? "Shot|Bomb|Full auto" : "Shot|Bomb");
        bool playing = false;
        pad.SetShip({[&](float &x, float &y) { x = y = 100; return true; },
                     [](float dx, float dy, float &x, float &y) { x = dx; y = dy; }, [&] { return playing; }});
        pad.AutoShot(true);
        pad.Follow(true);
        pad.Layout(1000, 500, {300, 0, 400, 500});
        const float x = native ? 956 : 903;
        auto tap = [&](float at, float y) {
            pad.Scripted(SDL_EVENT_FINGER_DOWN, at, y);
            pad.Scripted(SDL_EVENT_FINGER_UP, at, y);
        };
        tap(x, 295);
        for (int i = 0; i < 4; ++i) assert(pad.Read(false) == shot);
        assert(pad.Read(false) == 0);
        playing = true;
        assert(pad.Read(false) == rapid);
        if (native) {
            tap(744, 333);
            assert(pad.Read(false) == 0);
            tap(744, 333);
            assert(pad.Read(false) == rapid);
        }
        tap(x, 295);
        assert(pad.Read(false) == shot);
        tap(150, 330);
        for (int i = 0; i < 4; ++i) assert(pad.Read(false) == (shot | bomb));
        tap(x, 295);
        assert(pad.Read(false) == rapid);
        pad.Scripted(SDL_EVENT_FINGER_DOWN, 500, 250);
        assert(pad.Read(false) == rapid);
        pad.Scripted(SDL_EVENT_FINGER_MOTION, 530, 250);
        assert(pad.Read(false) == (rapid | 8));
        pad.Scripted(SDL_EVENT_FINGER_UP, 530, 250);
        assert(pad.Read(true) == 0);
        tap(x, 295);
        for (int i = 0; i < 4; ++i) assert(pad.Read(true) == shot);
        assert(pad.Read(false) == rapid);
        playing = false;
        assert(pad.Read(false) == 0);
        playing = true;
        assert(pad.Read(false) == rapid);
        SDL_Event key{};
        key.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        pad.Event(key);
        assert(pad.Read(false) == 0);
        tap(500, 250);
        assert(pad.Read(false) == rapid);
        pad.AutoShot(false);
        pad.Layout(1000, 500, {300, 0, 400, 500});
        assert(pad.Read(false) == 0);
    }
}
