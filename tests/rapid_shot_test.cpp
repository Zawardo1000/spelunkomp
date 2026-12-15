// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// Rapid shot controls and Autofire (port/bindings.h, runtime/board_settings.h): single rapid shot for ordinary games,
// two rapid shot controls (Shot left and Shot right) for Deathsmiles, and Autofire pulsing button 1 / button 2 while
// clearing the rapid bits. No game data. Built only when asked for (ninja rapid-shot-test).
#include "../machine/inputs.h"
#include "../port/bindings.h"
#include "../runtime/board_settings.h"
#include "../runtime/game.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

int failed = 0;

void Expect(bool ok, const std::string &what) {
    printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
    failed += !ok;
}

} // namespace

int main() {
    // 1. Ordinary game (1 rapid button): 16 actions, no rapid2, title "Rapid shot (hold)"
    const port::BoundTable &one = port::MakeBoundTable(2, "Shot|Bomb|Full auto", 1);
    Expect(one.table.count == port::kBoundActionCount - 1, "1-rapid game has one less than all");
    Expect(std::strcmp(one.table.actions[one.table.count - 2].name, "rapid") == 0, "1-rapid game has rapid before quit");
    Expect(std::strcmp(one.table.actions[one.table.count - 2].title, "Rapid shot (hold)") == 0, "1-rapid title is Rapid shot (hold)");
    Expect(one.table.actions[one.table.count - 2].key[0] == SDL_SCANCODE_S, "1-rapid default key is S");
    Expect(recomp::QuitActionOf(one.table) == one.table.count - 1 && one.bits[one.table.count - 1] == 0, "1-rapid game ends with Quit to launcher, no game bit");
    Expect(one.table.actions[one.table.count - 1].key[0] == SDL_SCANCODE_UNKNOWN && one.table.actions[one.table.count - 1].pad[0].button < 0 &&
               one.table.actions[one.table.count - 1].pad[0].axis < 0, "Quit to launcher is unbound by default");

    // 2. Deathsmiles (2 rapid buttons): 17 actions, rapid + rapid2, titled for Shot left and Shot right
    const port::BoundTable &two = port::MakeBoundTable(2, "Shot left|Shot right|Bomb", 2);
    Expect(two.table.count == port::kBoundActionCount, "2-rapid game has every action");
    Expect(std::strcmp(two.table.actions[port::kRapidAction].name, "rapid") == 0, "first rapid action is rapid");
    Expect(std::strcmp(two.table.actions[port::kRapidAction].title, "Rapid shot left (hold)") == 0, "first rapid title is Rapid shot left (hold)");
    Expect(two.table.actions[port::kRapidAction].key[0] == SDL_SCANCODE_S, "first rapid default key is S");
    Expect(std::strcmp(two.table.actions[port::kRapid2Action].name, "rapid2") == 0, "second rapid action is rapid2");
    Expect(std::strcmp(two.table.actions[port::kRapid2Action].title, "Rapid shot right (hold)") == 0, "second rapid title is Rapid shot right (hold)");
    Expect(two.table.actions[port::kRapid2Action].key[0] == SDL_SCANCODE_D, "second rapid default key is D");
    Expect(recomp::QuitActionOf(two.table) == port::kRapid2Action + 1, "2-rapid game ends with Quit to launcher");
    Expect(two.bits[port::kRapidAction] == spelunk::kInRapidShot, "rapid bit matches kInRapidShot");
    Expect(two.bits[port::kRapid2Action] == spelunk::kInRapidShot2, "rapid2 bit matches kInRapidShot2");
    Expect((two.bits[port::kRapidAction] & ~0xFFFFu) == 0 && (two.bits[port::kRapid2Action] & ~0xFFFFu) == 0,
           "both rapid bits fit in uint16_t for online play");

    // 3. Autofire: default rapid timing is 4 frames pressed, 3 frames let go (period 7)
    const std::vector<int> features(spelunk::AllFeatures().size(), 0);
    bool leftOk = true, rightOk = true, bothOk = true;
    for (uint64_t frame = 0; frame < 14; frame++) {
        const bool want = (frame % 7) < 4;
        const uint32_t outL = spelunk::Autofire(spelunk::kInRapidShot, frame, features);
        const uint32_t outR = spelunk::Autofire(spelunk::kInRapidShot2, frame, features);
        const uint32_t outB = spelunk::Autofire(spelunk::kInRapidShot | spelunk::kInRapidShot2, frame, features);
        leftOk = leftOk && outL == (want ? spelunk::kInButton1 : 0u);
        rightOk = rightOk && outR == (want ? spelunk::kInButton2 : 0u);
        bothOk = bothOk && outB == (want ? (spelunk::kInButton1 | spelunk::kInButton2) : 0u);
    }
    Expect(leftOk, "kInRapidShot pulses Button 1 (4 on, 3 off) and clears rapid bit");
    Expect(rightOk, "kInRapidShot2 pulses Button 2 (4 on, 3 off) and clears rapid2 bit");
    Expect(bothOk, "both rapid shots held together pulse Button 1 and Button 2 together");

    // 4. Holding regular Shot left while holding Rapid shot right keeps Shot left solid and pulses Shot right
    const uint32_t mixedOff = spelunk::Autofire(spelunk::kInButton1 | spelunk::kInRapidShot2, 4, features);
    const uint32_t mixedOn = spelunk::Autofire(spelunk::kInButton1 | spelunk::kInRapidShot2, 0, features);
    Expect(mixedOff == spelunk::kInButton1, "Button 1 stays held during Rapid 2 let-go frames");
    Expect(mixedOn == (spelunk::kInButton1 | spelunk::kInButton2), "Button 1 + Rapid 2 both press on active frames");

    return failed ? 1 : 0;
}
