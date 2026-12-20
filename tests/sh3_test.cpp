// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kurt. Part of spelunkomp.
// The SH-3's unknown on-chip registers kept by full address (machine/sh3.h): two addresses whose old hash collided
// (0xFFFFFF00 and 0xFFFFFF40) read back their own values, and the table survives a save state.
//   ninja -C build/<game> sh3-test && build/<game>/sh3-test
#include "../machine/sh3.h"
#include "../runtime/state.h"

#include <cstdio>
#include <vector>

using namespace spelunk;

int main() {
    unsigned failed = 0, count = 0;
    auto check = [&](const char *name, bool ok) {
        count++;
        if (!ok) {
            failed++;
            printf("FAIL %s\n", name);
        }
    };
    SH3 cpu;
    cpu.WriteRegister(0xFFFFFF00u, 0x11111111u, 4);
    cpu.WriteRegister(0xFFFFFF40u, 0x22222222u, 4);
    check("0xFFFFFF00 reads back its own value", cpu.ReadRegister(0xFFFFFF00u, 4) == 0x11111111u);
    check("0xFFFFFF40 reads back its own value", cpu.ReadRegister(0xFFFFFF40u, 4) == 0x22222222u);
    cpu.WriteRegister(0xFFFFFF80u, 0x33333333u, 4);
    check("a third address keeps the others",
          cpu.ReadRegister(0xFFFFFF00u, 4) == 0x11111111u && cpu.ReadRegister(0xFFFFFF40u, 4) == 0x22222222u &&
              cpu.ReadRegister(0xFFFFFF80u, 4) == 0x33333333u);
    check("an unwritten address reads 0", cpu.ReadRegister(0xFFFFFF44u, 4) == 0);

    std::vector<uint8_t> bytes;
    Archive save(bytes, true);
    cpu.Serialize(save);
    SH3 loaded;
    Archive load(bytes, false);
    loaded.Serialize(load);
    check("the state saves and loads", load.Ok());
    check("the registers survive the state",
          loaded.ReadRegister(0xFFFFFF00u, 4) == 0x11111111u && loaded.ReadRegister(0xFFFFFF40u, 4) == 0x22222222u &&
              loaded.ReadRegister(0xFFFFFF80u, 4) == 0x33333333u);
    printf("sh3-test: %u of %u cases right\n", count - failed, count);
    return failed ? 1 : 0;
}
