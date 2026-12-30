// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The V60's translated code against its interpreter, with no game: tests/v60_native_test.sh makes a program of every form of
// instruction and translates it; each is then run both ways from made-up registers, flags and memory, alone and with what follows
// it, some writes bringing an interrupt. The registers, the flags, the clocks, and every read and write must be the same.
//   v60-native-test PROGRAM BASE ENTRIES [N/M]
#include "../runtime/native_v60.h"

#include <csetjmp>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <unordered_map>

using namespace spelunk;

// (what the interpreter refuses ends it, and a division by 0 ends it on some processors: here such a run is only left out. The
// test's copy of the interpreter calls this in the place of abort)
static sigjmp_buf g_refused;
[[noreturn]] void v60_test_refused() {
    siglongjmp(g_refused, 1);
}

// (the hooks are the board's: machine/ssv.cpp is not in the test)
void V60::RunHooks(uint32_t) {}

namespace {

struct Access {
    uint32_t address, value;
    char kind;
    bool operator==(const Access &o) const {
        return address == o.address && value == o.value && kind == o.kind;
    }
};

struct Machine;
Machine *g_now = nullptr;

struct Machine {
    const std::vector<uint8_t> &program;
    uint32_t base;
    uint32_t seed = 0;
    std::vector<Access> log;
    std::unordered_map<uint32_t, uint8_t> written;
    v60_mem bus{[](u32 a) { return static_cast<u8>(g_now->Read(a, 1)); }, [](u32 a) { return static_cast<u16>(g_now->Read(a, 2)); },
                [](u32 a) { return g_now->Read(a, 4); }, [](u32 a, u8 v) { g_now->Write(a, v, 1); }, [](u32 a, u16 v) { g_now->Write(a, v, 2); },
                [](u32 a, u32 v) { g_now->Write(a, v, 4); }};
    v60_core core{&bus, &bus};
    V60 cpu;
    V60Program code;
    Machine(const std::vector<uint8_t> &program, uint32_t base)
        : program(program)
        , base(base) {
        cpu.core = &core;
        // (outside the program: returns)
        core.m_pr8 = [this](u32 a) { return static_cast<u8>(Fetch(a)); };
        core.m_pr16 = [this](u32 a) { return static_cast<u16>(Fetch(a) | Fetch(a + 1) << 8); };
        core.m_pr32 = [this](u32 a) { return Fetch(a) | Fetch(a + 1) << 8 | Fetch(a + 2) << 16 | Fetch(a + 3) << 24; };
        core.irq_ack = [this] {
            core.m_irq_line = CLEAR_LINE;
            return 3;
        };
    }
    uint32_t Fetch(uint32_t a) const {
        a &= 0xFFFFFF;
        return a - base < program.size() ? program[a - base] : 0xCA;
    }
    uint32_t Byte(uint32_t a) const {
        a &= 0xFFFFFF;
        if (const auto at = written.find(a); at != written.end()) {
            return at->second;
        }
        if (a - base < program.size()) {
            return program[a - base];
        }
        uint32_t h = (a ^ seed) * 0x9E3779B1u;
        h = (h ^ h >> 13) >> 7;
        // (now and then all signs, or small numbers)
        return seed % 4 == 0 ? (h & 0x100 ? 0xFF : 0) : seed % 4 == 1 ? (a & 3 ? 0 : h & 0x1F) : h & 0xFF;
    }
    uint32_t Read(uint32_t a, unsigned size) {
        uint32_t v = 0;
        for (unsigned n = 0; n < size; n++) {
            v |= Byte(a + n) << 8 * n;
        }
        log.push_back({a, v, static_cast<char>('a' + size)});
        return v;
    }
    void Write(uint32_t a, uint32_t v, unsigned size) {
        for (unsigned n = 0; n < size; n++) {
            const uint32_t at = (a + n) & 0xFFFFFF;
            if (at - base >= program.size()) { // (the program is a ROM)
                written[at] = static_cast<uint8_t>(v >> 8 * n);
            }
        }
        log.push_back({a, v, static_cast<char>('0' + size)});
        if (((a >> 2 ^ seed) & 7) == 3) {
            core.m_irq_line = ASSERT_LINE;
        }
    }
};

} // namespace

int main(int argc, char **argv) {
    if (argc < 4) {
        return 2;
    }
    std::ifstream in(argv[1], std::ios::binary);
    const std::vector<uint8_t> program((std::istreambuf_iterator<char>(in)), {});
    const uint32_t base = static_cast<uint32_t>(strtoul(argv[2], nullptr, 16));
    auto a = std::make_unique<Machine>(program, base), b = std::make_unique<Machine>(program, base);
    a->code.Attach(a->cpu, program.data(), program.size());
    b->code.Attach(b->cpu, program.data(), program.size());
    a->code.mode = V60Program::Mode::Interpreter;
    if (!b->code.Has()) {
        fprintf(stderr, "v60_native: the translated code is not this program's\n");
        return 1;
    }
    signal(SIGFPE, [](int) { siglongjmp(g_refused, 1); });
    unsigned mine = 0, parts = 1, number = 0; // (N/M: one part of M, to run several at once)
    sscanf(argc > 4 ? argv[4] : "0/1", "%u/%u", &mine, &parts);
    uint32_t random = 12345 + mine;
    auto roll = [&]() {
        random ^= random << 13;
        random ^= random >> 17;
        random ^= random << 5;
        return random;
    };
    std::ifstream list(argv[3]);
    std::string line;
    static uint64_t runs = 0, interrupts = 0, left = 0;
    static int failures = 0;
    while (std::getline(list, line) && failures < 20) {
        const uint32_t pc = static_cast<uint32_t>(strtoul(line.c_str(), nullptr, 16));
        if (number++ % parts != mine) {
            continue;
        }
        for (int round = 0; round < 40; round++) {
            uint32_t regs[68] = {};
            for (int r = 0; r < 32; r++) {
                const uint32_t v = roll();
                regs[r] = round % 4 == 0 ? v & 0x8000001F : round % 4 == 1 ? v & 0xFFFF : round % 4 == 2 ? 0u - (v & 0x1F) : v;
            }
            regs[31] = 0x80000 + (regs[31] & 0xFFFF);
            for (int r = 36; r < 65; r++) {
                regs[r] = roll() & 0xFFFFF;
            }
            regs[32] = pc;
            regs[33] = 0x10000000 | (roll() & 1 << 18);
            const uint32_t flags = roll(), seed = roll();
            const int length = round & 1 ? 8 * static_cast<int>(1 + roll() % 6) : 8;
            static bool refused; // (static: kept over the jump back)
            refused = false;
            for (Machine *m : {a.get(), b.get()}) {
                g_now = m;
                v60_core &c = m->core;
                m->seed = seed;
                m->log.clear();
                m->written.clear();
                memcpy(c.m_reg, regs, sizeof regs);
                c.m_flags = {static_cast<uint8_t>(flags & 1), static_cast<uint8_t>(flags & 2 ? 4 : 0), static_cast<uint8_t>(flags & 4 ? 2 : 0), static_cast<uint8_t>(flags >> 3 & 1)};
                c.m_icount = 0;
                c.m_PPC = 0;
                c.m_irq_line = c.m_nmi_line = CLEAR_LINE;
                c.m_stall_io = 0;
                c.m_amflag = c.m_flag1 = c.m_flag2 = 0;
                m->cpu.instructions = 0;
                if (sigsetjmp(g_refused, 1)) {
                    refused = true;
                    break;
                }
                m->code.Run(m->cpu, length);
            }
            if (refused) {
                left++;
                continue;
            }
            runs++;
            const v60_core &x = a->core, &y = b->core;
            interrupts += y.m_reg[33] >> 31;
            if (memcmp(x.m_reg, y.m_reg, sizeof x.m_reg) || memcmp(&x.m_flags, &y.m_flags, sizeof x.m_flags) || x.m_icount != y.m_icount ||
                x.m_PPC != y.m_PPC || x.m_irq_line != y.m_irq_line || a->cpu.instructions != b->cpu.instructions || !(a->log == b->log)) {
                const uint8_t *p = &program[pc - base];
                fprintf(stderr, "v60_native: %08X (%02X %02X %02X %02X %02X %02X), round %d: PC %08X %08X, flags %d%d%d%d %d%d%d%d, clocks %d %d, %zu and %zu accesses;",
                        pc, p[0], p[1], p[2], p[3], p[4], p[5], round, x.m_reg[32], y.m_reg[32], x.m_flags.CY, x.m_flags.OV, x.m_flags.S, x.m_flags.Z,
                        y.m_flags.CY, y.m_flags.OV, y.m_flags.S, y.m_flags.Z, x.m_icount, y.m_icount, a->log.size(), b->log.size());
                for (int r = 0; r < 68; r++) {
                    if (x.m_reg[r] != y.m_reg[r]) {
                        fprintf(stderr, " r%d %08X %08X", r, x.m_reg[r], y.m_reg[r]);
                    }
                }
                fprintf(stderr, "\n");
                failures++;
                break;
            }
        }
    }
    printf("v60_native: %llu runs (%llu more the interpreter refuses), %llu with an interrupt, %llu instructions interpreted in the reference, %llu beside the translated code: %s\n",
           static_cast<unsigned long long>(runs), static_cast<unsigned long long>(left), static_cast<unsigned long long>(interrupts),
           static_cast<unsigned long long>(a->code.interpreted), static_cast<unsigned long long>(b->code.interpreted), failures || !runs ? "FAILED" : "ok");
    return failures != 0 || !runs;
}
