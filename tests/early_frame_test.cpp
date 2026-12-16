// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// Early frame (port/early_frame.h): buttons and directions pressed together are read together (shot + bomb,
// direction + button), pure direction motions are never shortened, and a released tap is kept for the next frame.
// No game data. Built only when asked for (ninja early-frame-test).
#include "../machine/inputs.h"
#include "../port/early_frame.h"

#include <cstdio>

namespace {

int failed = 0;

void Expect(bool ok, const char *what) {
    printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    failed += !ok;
}

} // namespace

int main() {
    using namespace spelunk;
    using namespace port;

    // 1. Two-button chord (shot + bomb): amended
    Expect(EarlyAmended(0, kInButton1, kInButton1 | kInButton2) == (kInButton1 | kInButton2),
           "B1 then B1+B2 amends to B1+B2");
    // 2. Three-button chord: amended
    Expect(EarlyAmended(0, kInButton1, kInButton1 | kInButton2 | kInButton3) == (kInButton1 | kInButton2 | kInButton3),
           "B1 then B1+B2+B3 amends to B1+B2+B3");
    // 3. Button first, then direction: amended
    Expect(EarlyAmended(0, kInButton1, kInButton1 | kInRight) == (kInButton1 | kInRight),
           "B1 then B1+Right amends to B1+Right");
    // 4. Direction first, then button: amended
    Expect(EarlyAmended(kInDown, kInRight, kInRight | kInButton1) == (kInRight | kInButton1),
           "Right then Right+B1 amends to Right+B1");
    // 5. Pure direction motion: never shortened
    Expect(EarlyAmended(0, kInDown, kInDown | kInRight) == kInDown,
           "Down then Down+Right (no button) does not amend");
    Expect(EarlyAmended(kInDown, kInDown | kInRight, kInRight) == (kInDown | kInRight),
           "Down+Right then Right (no button) does not amend");
    // 6. Tap released before due: kept for this frame
    Expect(EarlyAmended(0, kInButton1, 0) == kInButton1,
           "B1 released before due keeps B1 in this frame");
    // 7. EarlyLook transitions
    const uint64_t p0 = 0, p1 = PackEarlyControls(kInButton1, 0), p12 = PackEarlyControls(kInButton1 | kInButton2, 0);
    Expect(EarlyLook(p0, p1, p12, true, false, true) == EarlyStep::Again, "pending + chord before due -> Again");
    Expect(EarlyLook(p0, p1, p12, true, true, true) == EarlyStep::Again, "pending + chord at due -> Again");
    Expect(EarlyLook(p0, p1, p1, false, true, true) == EarlyStep::Wait, "settled + unchanged at due -> Wait");
    Expect(EarlyLook(p0, p0, p1, false, true, true) == EarlyStep::Start, "settled + new press at due -> Start");
    Expect(EarlyLook(p0, p0, p1, false, false, true) == EarlyStep::Wait, "not due + new press -> Wait");
    Expect(EarlyLook(p0, p0, p1, false, true, false) == EarlyStep::Wait, "may=false + new press -> Wait");

    printf(failed ? "early-frame-test: %d FAILED\n" : "early-frame-test: all ok\n", failed);
    return failed ? 1 : 0;
}
