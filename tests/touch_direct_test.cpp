// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Touch movement 1:1 (port/touch.h's Direct): the ship where the finger says after each frame, leaning the way it
// goes; the edge of its play, a ship lost, the menu, off.
// c++ -std=c++20 tests/touch_direct_test.cpp port/touch.cpp $(pkg-config --cflags --libs sdl3) -o /tmp/touch-direct-test
#include "../port/touch.h"
#include "../port/bindings.h"
#include <algorithm>
#include <cassert>
#include <cmath>

int main() {
    using namespace port;
    constexpr uint32_t kUp = 1, kDown = 2, kLeft = 4, kRight = 8;
    TouchControls pad("Shot|Bomb");
    float shipX = 100, shipY = 100, edge = 1e9f;
    bool can = true;
    int puts = 0;
    TouchControls::Ship ship;
    ship.where = [&](float &x, float &y) {
        x = shipX;
        y = shipY;
        return true;
    };
    ship.fromWindow = [](float dx, float dy, float &x, float &y) {
        x = dx; // (a window pixel a board pixel)
        y = dy;
    };
    ship.moveTo = [&](float &x, float &y, bool put) {
        if (!can) {
            return false;
        }
        x = std::min(x, edge); // (within the game's edges)
        if (put) {
            shipX = x;
            shipY = y;
            puts++;
        }
        return true;
    };
    pad.SetShip(ship);
    pad.Follow(true);
    pad.Direct(true);
    pad.Layout(1000, 500, {300, 0, 400, 500});
    // A frame of the game: the controls read, then the ship's step their way (less across), held at its edge
    auto frame = [&]() {
        const uint32_t bits = pad.Read(false);
        if (can) {
            const float step = (bits & (kUp | kDown)) && (bits & (kLeft | kRight)) ? 1.875f : 2.625f;
            shipX = std::min(shipX + (bits & kRight ? step : bits & kLeft ? -step : 0), edge);
            shipY += bits & kDown ? step : bits & kUp ? -step : 0;
        }
        return bits;
    };
    auto finger = [&](SDL_EventType type, float x, float y) { pad.Scripted(type, x, y); };
    const auto near = [](float a, float b, float within = 0.01f) { return std::fabs(a - b) < within; };

    // Held still: nothing put, no stick
    finger(SDL_EVENT_FINGER_DOWN, 500, 250);
    assert(frame() == 0 && puts == 0);
    // A long way in one frame: there at once (within the game's step, not known yet), leaning the way it went
    finger(SDL_EVENT_FINGER_MOTION, 560, 210);
    assert(frame() == (kRight | kUp));
    assert(near(shipX, 160, 0.3f) && near(shipY, 60, 0.3f));
    // Held there: put exactly, not leaning
    assert(frame() == 0 && near(shipX, 160) && near(shipY, 60));
    // Moving on steadily: the game's step learnt, exactly there from the third frame
    for (int i = 1; i <= 6; i++) {
        finger(SDL_EVENT_FINGER_MOTION, 560 + 5.0f * i, 210);
        assert(frame() == kRight);
        assert(near(shipX, 160 + 5.0f * i, i >= 3 ? 0.01f : 0.7f));
    }
    // Against the edge of its play (the game holds it at 200): the finger's further way forgotten, and back at once
    edge = 200;
    finger(SDL_EVENT_FINGER_MOTION, 620, 210);
    frame();
    assert(near(shipX, 200));
    assert(frame() == 0 && near(shipX, 200));
    finger(SDL_EVENT_FINGER_MOTION, 610, 210);
    assert(frame() == kLeft && near(shipX, 190));
    edge = 1e9f;
    // A ship lost: not put, no stick; once it can be put, tied again where it came back, not sent back where it was
    can = false;
    finger(SDL_EVENT_FINGER_MOTION, 640, 210);
    assert(frame() == 0 && near(shipX, 190));
    shipX = 120;
    shipY = 200;
    can = true;
    assert(frame() == 0 && near(shipX, 120) && near(shipY, 200));
    finger(SDL_EVENT_FINGER_MOTION, 650, 215);
    assert(frame() == (kRight | kDown));
    assert(near(shipX, 130, 0.3f) && near(shipY, 205, 0.3f));
    // In the menu: a stick, nothing put
    const int before = puts;
    finger(SDL_EVENT_FINGER_MOTION, 700, 215);
    assert(pad.Read(true) == kRight && puts == before);
    finger(SDL_EVENT_FINGER_UP, 700, 215);
    // Off: the stick toward the finger again, at the game's speed
    pad.Direct(false);
    finger(SDL_EVENT_FINGER_DOWN, 500, 250);
    frame();
    finger(SDL_EVENT_FINGER_MOTION, 560, 250);
    assert(frame() == kRight && puts == before);
}
