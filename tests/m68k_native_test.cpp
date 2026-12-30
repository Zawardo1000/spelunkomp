// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Each instruction translated by itself (M68K::OneKnown, machine/m68k_execute.h) beside the interpreter, from the same
// made-up registers and memory: everything a CPU's state holds after it (with the clock and where it looked at the
// interrupt lines), what it read and wrote and when must be the same. tests/m68k_native_test.sh makes the instructions
// and builds this. Needs no game.
#include "../machine/m68k.h"
#include "../runtime/native68k.h"
#include "../runtime/state.h"

#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

using namespace spelunk;

struct KnownOne {
    uint32_t address;
    NativeFn fn;
    std::vector<uint16_t> words;
};
extern const KnownOne kKnown[];
extern const size_t kKnownCount;

namespace {
struct Access {
    uint32_t address, value;
    uint64_t at;
    bool operator==(const Access &) const = default;
};
// Memory whose every byte is made from its address; what is written is only noted
struct Memory : M68KBus {
    const KnownOne *one = nullptr;
    M68K *cpu = nullptr;
    uint32_t seed = 0;
    std::vector<Access> accesses;
    uint8_t Byte(uint32_t a) const {
        uint32_t x = (a & 0xFFFFFF) * 2654435761u ^ seed;
        x ^= x >> 15;
        return static_cast<uint8_t>(x * 0x2C1B3C6Du >> 24);
    }
    uint8_t Read8(uint32_t a) override {
        accesses.push_back({a, 0x1000000, cpu->ReadTime()});
        return Byte(a);
    }
    uint16_t Read16(uint32_t a) override {
        accesses.push_back({a, 0x2000000, cpu->ReadTime()});
        return static_cast<uint16_t>(Byte(a) << 8 | Byte(a + 1));
    }
    void Write8(uint32_t a, uint8_t v) override {
        accesses.push_back({a, 0x3000000u | v, cpu->WriteTime()});
    }
    void Write16(uint32_t a, uint16_t v) override {
        accesses.push_back({a, 0x4000000u | v, cpu->WriteTime()});
    }
    uint16_t Fetch16(uint32_t a) override {
        const uint32_t n = (a - one->address) / 2;
        return a >= one->address && n < one->words.size() ? one->words[n] : static_cast<uint16_t>(Byte(a) << 8 | Byte(a + 1));
    }
};
// (a board's waits, by the place and the time of each access)
uint32_t Wait(const void *, uint32_t address, uint64_t cycles, bool write) {
    return static_cast<uint32_t>((address >> 4 ^ cycles) & 3) + write;
}
} // namespace

int main() {
    std::mt19937 random(7);
    size_t bad = 0, runs = 0;
    for (size_t n = 0; n < kKnownCount; n++) {
        for (unsigned round = 0; round < 24; round++) {
            Memory memory[2];
            M68K cpu[2] = {M68K(memory[0]), M68K(memory[1])};
            const uint32_t seed = random();
            std::vector<uint8_t> state[2];
            for (int which = 0; which < 2; which++) {
                std::mt19937 same(seed);
                M68K &c = cpu[which];
                memory[which].one = &kKnown[n];
                memory[which].cpu = &c;
                memory[which].seed = seed;
                for (int r = 0; r < 8; r++) {
                    c.d[r] = same() >> (same() & 31); // (small numbers too)
                    c.a[r] = same() & 0xFFFFFE;
                }
                c.otherSP = same() & 0xFFFFFE;
                c.flagC = same() & 1, c.flagV = same() & 1, c.flagZ = same() & 1, c.flagN = same() & 1, c.flagX = same() & 1;
                c.supervisor = same() & 7;
                c.interruptMask = same() & 7;
                c.cycles = 1000000 + (same() & 0xFFFF);
                c.clearReads = same() & 1;
                if (same() & 1) {
                    c.accessWait = Wait;
                }
                c.pc = kKnown[n].address;
                if (which) {
                    kKnown[n].fn(c);
                } else {
                    c.Interpret(kKnown[n].address);
                }
                Archive out(state[which], true);
                c.Serialize(out);
            }
            runs++;
            if (state[0] != state[1] || memory[0].accesses != memory[1].accesses) {
                if (bad++ < 20) {
                    printf("%04X: translated by itself, it differs from the interpreter: pc %06X %06X, cycles +%lld, %zu and %zu accesses\n",
                           kKnown[n].words[0], cpu[0].pc, cpu[1].pc, static_cast<long long>(cpu[1].cycles - cpu[0].cycles),
                           memory[0].accesses.size(), memory[1].accesses.size());
                }
            }
        }
    }
    printf("m68k-native-test: %zu instructions, %zu runs, %zu differ\n", kKnownCount, runs, bad);
    return bad != 0;
}
