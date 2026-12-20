// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kurt. Part of spelunkomp.
// The Z80 interpreter's self-test (machine/z80.h): R's low seven bits count each M1 cycle and its top bit keeps its
// value (only LD R,A writes bit 7). Each case runs LD R,A; NOP; LD A,R and looks at A and R after it.
//   ninja -C build/<game> z80-test && build/<game>/z80-test
#include "../machine/z80.h"

#include <cstdio>
#include <vector>

using namespace spelunk;

namespace {

// 64 KB of memory at 0
struct Memory : Z80Bus {
    std::vector<uint8_t> bytes = std::vector<uint8_t>(0x10000, 0);
    uint8_t Read(uint16_t address) override {
        return bytes[address];
    }
    void Write(uint16_t address, uint8_t value) override {
        bytes[address] = value;
    }
};

struct Case {
    const char *name;
    uint8_t a;            // before
    uint8_t aAfter;       // expected after
    uint8_t refreshAfter; // expected R after
};

const Case kCases[] = {
    // LD R,A; NOP; LD A,R: bit 7 set stays set while the low seven bits wrap 0x7F -> 0x00
    {"bit 7 stays set at the wrap", 0xFF, 0x82, 0x82},
    // the same with bit 7 clear
    {"bit 7 stays clear at the wrap", 0x7F, 0x02, 0x02},
    // no wrap
    {"low seven bits count", 0x12, 0x15, 0x15},
};

bool Run(const Case &c) {
    Memory memory;
    memory.bytes[0] = 0xED; // LD R,A
    memory.bytes[1] = 0x4F;
    memory.bytes[2] = 0x00; // NOP
    memory.bytes[3] = 0xED; // LD A,R
    memory.bytes[4] = 0x5F;
    Z80 cpu(memory);
    cpu.Reset();
    cpu.r[7] = c.a;
    for (int i = 0; i < 3; i++) {
        cpu.Step();
    }
    const bool ok = cpu.r[7] == c.aAfter && cpu.refresh == c.refreshAfter;
    if (!ok) {
        printf("FAIL %s: A %02X (%02X), R %02X (%02X)\n", c.name, cpu.r[7], c.aAfter, cpu.refresh, c.refreshAfter);
    }
    return ok;
}

} // namespace

int main() {
    unsigned failed = 0, count = 0;
    for (const Case &c : kCases) {
        count++;
        failed += !Run(c);
    }
    printf("z80-test: %u of %u cases right\n", count - failed, count);
    return failed ? 1 : 0;
}
