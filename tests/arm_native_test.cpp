// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// The ARM7's translated code against its interpreter, with no game: tests/arm_native_test.sh makes a program of every form of
// instruction and translates it; each is then run both ways from made-up registers of every mode, flags, memory and interrupt lines,
// alone and with what follows it. All of the processor's state, the clocks, the waits counted, and every read and write with its
// clock must be the same.
//   arm-native-test FOLDER [N/M]
#include "../runtime/native_arm.h"
#include "../runtime/state.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>

namespace spelunk {

struct Access {
    uint64_t at;
    uint32_t address, value;
    char kind;
    bool operator==(const Access &o) const {
        return at == o.at && address == o.address && value == o.value && kind == o.kind;
    }
};

struct Machine : Arm7Bus {
    Arm7 cpu{*this};
    Arm7Program code;
    uint32_t seed = 0;
    std::vector<Access> log;
    std::vector<std::pair<uint32_t, uint8_t>> written; // (few in a run: looked through from the last)
    // (memory is a pattern of the seed and the address, with what was written over it; the ROMs are not read but for instructions)
    uint8_t Byte(uint32_t a) const {
        for (size_t n = written.size(); n--;) {
            if (written[n].first == a) {
                return written[n].second;
            }
        }
        const uint32_t h = (a ^ seed) * 0x9E3779B1u;
        return static_cast<uint8_t>((h ^ h >> 13) >> 7);
    }
    uint32_t Get(uint32_t a, unsigned size) {
        uint32_t v = 0;
        for (unsigned n = 0; n < size; n++) {
            v |= static_cast<uint32_t>(Byte(a + n)) << (8 * n);
        }
        cpu.touched |= a >= 0x80000000u; // (memory shared with another)
        log.push_back({cpu.cycles, a, v, 'R'});
        if (a >> 28 == 0xF) {
            cpu.SetFiq(false); // (a latch)
        }
        return v;
    }
    void Put(uint32_t a, uint32_t v, unsigned size) {
        cpu.touched = true;
        log.push_back({cpu.cycles, a, v, 'W'});
        for (unsigned n = 0; n < size; n++) {
            written.push_back({a + n, static_cast<uint8_t>(v >> (8 * n))});
        }
    }
    uint32_t ArmRead32(uint32_t a) override { return Get(a, 4); }
    uint16_t ArmRead16(uint32_t a) override { return static_cast<uint16_t>(Get(a, 2)); }
    uint8_t ArmRead8(uint32_t a) override { return static_cast<uint8_t>(Get(a, 1)); }
    void ArmWrite32(uint32_t a, uint32_t v) override { Put(a, v, 4); }
    void ArmWrite16(uint32_t a, uint16_t v) override { Put(a, v, 2); }
    void ArmWrite8(uint32_t a, uint8_t v) override { Put(a, v, 1); }
};

struct Arm7Test {
    static int Run(int argc, char **argv);
    // A made-up state, about to run the instruction at `at`
    template <class Roll>
    static void MakeUp(Arm7 &c, Roll &roll, int round, uint32_t at, bool thumb) {
        static const uint32_t modes[] = {Arm7::kUser, Arm7::kFiq, Arm7::kIrq, Arm7::kSupervisor, Arm7::kAbort, Arm7::kUndefined, Arm7::kSystem};
        c.Reset();
        c.cycles = 1000;
        c.steps = c.skipped = 0;
        c.touched = false;
        c.m_loopCycles = c.m_loopSteps = 0;
        auto value = [&] {
            const uint32_t v = roll();
            switch (roll() % 6) {
            case 0: return v & 0xFFu;
            case 1: return 0x08000000u + (v & 0x1FFFFFu);
            case 2: return v & 0x8000001Fu;
            case 3: return ~(v & 0xFFu);
            default: return v;
            }
        };
        auto status = [&] { return (roll() & 0xF00000C0u) | modes[roll() % 7]; };
        for (auto &bank : c.m_banked) {
            for (uint32_t &v : bank) {
                v = value();
            }
        }
        for (unsigned n = 1; n < 6; n++) {
            c.m_spsr[n] = status() | (roll() & 0x20);
        }
        c.SetCpsr(status() | (thumb ? 0x20 : 0));
        for (unsigned n = 0; n < 15; n++) {
            c.r[n] = value();
        }
        if (round % 4 == 0) {
            c.r[0] = 5; // (the loops that wait)
        }
        c.SetFiq(roll() % 5 == 0);
        c.SetIrq(roll() % 7 == 0);
        c.m_next = at;
    }
};

int Arm7Test::Run(int argc, char **argv) {
    if (argc < 2) {
        return 2;
    }
    const std::string folder = argv[1];
    std::vector<uint8_t> roms[2];
    for (int n = 0; n < 2; n++) {
        std::ifstream in(folder + (n ? "/code.bin" : "/rom.bin"), std::ios::binary);
        roms[n].assign((std::istreambuf_iterator<char>(in)), {});
    }
    auto a = std::make_unique<Machine>(), b = std::make_unique<Machine>();
    for (Machine *m : {a.get(), b.get()}) {
        m->cpu.code[0] = {roms[0].data(), 0, static_cast<uint32_t>(roms[0].size())};
        m->cpu.code[1] = {roms[1].data(), 0x08000000, static_cast<uint32_t>(roms[1].size())};
        m->code.Attach(m->cpu);
    }
    a->cpu.program = nullptr; // (the interpreter by itself)
    unsigned mine = 0, parts = 1, number = 0; // (N/M: one part of M, to run several at once)
    sscanf(argc > 2 ? argv[2] : "0/1", "%u/%u", &mine, &parts);
    uint32_t random = 12345 + mine;
    auto roll = [&]() {
        random ^= random << 13;
        random ^= random >> 17;
        random ^= random << 5;
        return random;
    };
    std::ifstream list(folder + "/entries.txt");
    std::string line;
    uint64_t runs = 0, waits = 0;
    int failures = 0;
    while (std::getline(list, line) && failures < 20) {
        unsigned at = 0;
        char kind = 'A';
        if (sscanf(line.c_str(), "%x %c", &at, &kind) < 1 || number++ % parts != mine) {
            continue;
        }
        const uint64_t before = b->code.nativeCycles;
        for (int round = 0; round < 40; round++) {
            const uint32_t seed = roll(), start = roll();
            const uint64_t length = round & 1 ? 1 + roll() % 400 : 1;
            const bool handler = round % 8 == 7;
            std::vector<uint8_t> state[2];
            for (Machine *m : {a.get(), b.get()}) {
                random = start;
                m->seed = seed;
                m->log.clear();
                m->written.clear();
                MakeUp(m->cpu, roll, round, at, kind == 'T');
                if (handler) {
                    m->cpu.RunThroughFiq(m->cpu.cycles + length);
                } else {
                    m->cpu.Run(m->cpu.cycles + length);
                }
                Archive ar(state[m == b.get()], true);
                m->cpu.Serialize(ar);
            }
            runs++;
            waits += a->cpu.skipped != 0;
            if (state[0] != state[1] || a->cpu.skipped != b->cpu.skipped || a->cpu.touched != b->cpu.touched || !(a->log == b->log)) {
                const uint8_t *code = &roms[1][at & 0x1FFFFF];
                fprintf(stderr, "arm_native: %08X %c (%02X%02X%02X%02X), round %d: at %08X %08X, CPSR %08X %08X, cycles %llu %llu, steps %llu %llu, %zu and %zu accesses\n",
                        at, kind, code[3], code[2], code[1], code[0], round, a->cpu.Pc(), b->cpu.Pc(), a->cpu.Cpsr(), b->cpu.Cpsr(),
                        static_cast<unsigned long long>(a->cpu.cycles), static_cast<unsigned long long>(b->cpu.cycles),
                        static_cast<unsigned long long>(a->cpu.steps), static_cast<unsigned long long>(b->cpu.steps), a->log.size(), b->log.size());
                failures++;
                break;
            }
        }
        if (b->code.nativeCycles == before) {
            fprintf(stderr, "arm_native: %08X never ran translated\n", at);
            failures++;
        }
    }
    printf("arm_native: %llu runs, %llu with a wait counted, %.1f%% of the cycles translated: %s\n", static_cast<unsigned long long>(runs),
           static_cast<unsigned long long>(waits), 100.0 * static_cast<double>(b->code.nativeCycles) / static_cast<double>(b->code.nativeCycles + b->code.interpretedCycles + 1),
           failures || !runs ? "FAILED" : "ok");
    return failures != 0 || !runs;
}

} // namespace spelunk

int main(int argc, char **argv) {
    return spelunk::Arm7Test::Run(argc, argv);
}
