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
        // (FOCUS over BOMB at the left, near the edge; no Full auto button)
        float column = 72;
        const float focusY = 296, bombY = 418;
        auto tap = [&](float at, float y) {
            pad.Scripted(SDL_EVENT_FINGER_DOWN, at, y);
            pad.Scripted(SDL_EVENT_FINGER_UP, at, y);
        };
        // (the controls of the last of some frames: in play from a few frames on, out of it after a few more)
        auto settle = [&](bool menu, int frames) {
            unsigned bits = 0;
            for (int i = 0; i < frames; ++i) {
                bits = pad.Read(menu);
            }
            return bits;
        };
        tap(column, focusY);
        for (int i = 0; i < 4; ++i) assert(pad.Read(false) == shot);
        assert(pad.Read(false) == 0);
        playing = true;
        assert(settle(false, 4) == rapid);
        tap(column, focusY);
        assert(pad.Read(false) == shot);
        tap(column, bombY);
        for (int i = 0; i < 4; ++i) assert(pad.Read(false) == (shot | bomb));
        tap(column, focusY);
        assert(pad.Read(false) == rapid);
        // (where Full auto's button was, at the right: the finger steers)
        tap(744, 333);
        assert(pad.Read(false) == rapid);
        pad.Scripted(SDL_EVENT_FINGER_DOWN, 500, 250);
        assert(pad.Read(false) == rapid);
        pad.Scripted(SDL_EVENT_FINGER_MOTION, 530, 250);
        assert(pad.Read(false) == (rapid | 8));
        pad.Scripted(SDL_EVENT_FINGER_UP, 530, 250);
        // The menu: no firing, at once (its choose is the shot)
        assert(pad.Read(true) == 0);
        tap(column, focusY);
        for (int i = 0; i < 4; ++i) assert(pad.Read(true) == shot);
        assert(settle(false, 4) == rapid);
        // A ship missing for a frame or two (a stage's tally): still in play, FOCUS and RAPID not flickering
        playing = false;
        assert(pad.Read(false) == rapid);
        assert(pad.Read(false) == rapid);
        playing = true;
        assert(pad.Read(false) == rapid);
        playing = false;
        assert(settle(false, 12) == 0);
        playing = true;
        assert(settle(false, 4) == rapid);
        // FOCUS kept while there is no ship
        tap(column, focusY);
        assert(pad.Read(false) == shot);
        playing = false;
        settle(false, 12);
        playing = true;
        assert(settle(false, 4) == shot);
        tap(column, focusY);
        assert(pad.Read(false) == rapid);
        SDL_Event key{};
        key.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        pad.Event(key);
        assert(pad.Read(false) == 0);
        tap(500, 250);
        assert(settle(false, 4) == rapid);
        // The buttons at the right (the left hand steering)
        pad.ButtonsRight(true);
        pad.Layout(1000, 500, {300, 0, 400, 500});
        column = 1000 - 72;
        tap(column, focusY);
        assert(pad.Read(false) == shot);
        tap(column, bombY);
        for (int i = 0; i < 4; ++i) assert(pad.Read(false) == (shot | bomb));
        tap(150, focusY); // (the left: steering now)
        assert(pad.Read(false) == shot);
        pad.AutoShot(false);
        pad.Layout(1000, 500, {300, 0, 400, 500});
        assert(pad.Read(false) == 0);
    }
}
