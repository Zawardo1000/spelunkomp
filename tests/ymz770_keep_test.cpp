// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// The CV1000 sound chip's decoders kept and put back (Ymz770::KeepDecoders, PutBackDecoders) in every slot the board
// keeps a moment in: Early frame's, the last, was once past the end of them, and the game crashed at the first press.
// No game data. Built only when asked for (ninja ymz770-keep-test).
#include "../machine/amm_decoder.h"
#include "../machine/ymz770.h"

#include <cstdio>
#include <vector>

int main() {
    const std::vector<uint8_t> rom(0x10000, 0);
    bool ok = true;
    {
        spelunk::Ymz770 chip;
        chip.rom = rom.data();
        chip.romSize = static_cast<uint32_t>(rom.size());
        chip.Reset();
        // (a state's bytes have the blocks of samples, which lie beside what is kept)
        std::vector<uint8_t> before, after;
        {
            spelunk::Archive ar(before, true);
            chip.Serialize(ar);
        }
        for (int round = 0; round < 3; round++) {
            for (int slot = 0; slot < spelunk::Ymz770::kKept; slot++) {
                chip.KeepDecoders(slot);
            }
            for (int slot = 0; slot < spelunk::Ymz770::kKept; slot++) {
                chip.PutBackDecoders(slot);
            }
        }
        {
            spelunk::Archive ar(after, true);
            chip.Serialize(ar);
        }
        ok = before == after;
    } // (and the chip let go: each decoder freed once)
    printf(ok ? "ymz770-keep-test: all ok\n" : "ymz770-keep-test: FAILED\n");
    return ok ? 0 : 1;
}
