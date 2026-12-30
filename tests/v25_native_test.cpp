// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// The V25's translated code against its interpreter, with no game: tests/v25_native_test.sh makes a program of every form of
// instruction and translates it; each is then run both ways from made-up registers, flags, memory, timers and interrupts, alone and
// with what follows it. All of the chip's state, the clocks, and every read and write with its clock must be the same.
//   v25-native-test PROGRAM ENTRIES [N/M]
#include "../runtime/native_v25.h"

#include <cstdio>
#include <cstring>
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

struct Machine : V25Bus {
    const std::vector<uint8_t> &program;
    uint32_t seed = 0, run = 0;
    std::vector<Access> log;
    // (memory below 80000 is a pattern of the seed and the address, from there up the program, with what was written over it:
    // `written` holds the runs' numbers)
    std::vector<uint32_t> written = std::vector<uint32_t>(1 << 20, 0), changed;
    std::vector<uint8_t> memory = std::vector<uint8_t>(1 << 20, 0);
    V25 cpu{*this};
    V25Program code;
    explicit Machine(const std::vector<uint8_t> &program)
        : program(program) {}
    uint8_t Value(uint32_t a) const {
        uint32_t h = (a ^ seed) * 0x9E3779B1u;
        return static_cast<uint8_t>((h ^ h >> 13) >> 7);
    }
    uint8_t Byte(uint32_t a) const {
        return written[a] == run ? memory[a] : a >= 0x80000 ? program[a & 0x7FFFF] : Value(a);
    }
    uint8_t Read8(uint32_t a) override {
        a &= 0xFFFFF;
        if (a < 0x80000) { // (above, the interpreter reads its instructions)
            log.push_back({cpu.cycles, a, Byte(a), 'R'});
        }
        return Byte(a);
    }
    void Write8(uint32_t a, uint8_t v) override {
        a &= 0xFFFFF;
        log.push_back({cpu.cycles, a, v, 'W'});
        const uint8_t was = Byte(a);
        written[a] = run;
        memory[a] = v;
        if (a >= 0x80000) {
            code.Written(cpu, a & 0x7FFFF, was, v);
            changed.push_back(a);
        }
    }
    void Begin(uint32_t s) {
        for (const uint32_t a : changed) {
            code.Written(cpu, a & 0x7FFFF, Byte(a), program[a & 0x7FFFF]);
            memory[a] = program[a & 0x7FFFF];
        }
        changed.clear();
        run++;
        seed = s;
        log.clear();
    }
    uint8_t In8(uint16_t port) override {
        log.push_back({cpu.cycles, port, Value(port ^ 0x55555), 'I'});
        return Value(port ^ 0x55555);
    }
    void Out8(uint16_t port, uint8_t v) override {
        log.push_back({cpu.cycles, port, v, 'O'});
    }
    uint8_t ReadPort(int which) override {
        log.push_back({cpu.cycles, static_cast<uint32_t>(which), 0, 'P'});
        return Value(static_cast<uint32_t>(which) ^ 0x33333);
    }
    void WritePort(int which, uint8_t v) override {
        log.push_back({cpu.cycles, static_cast<uint32_t>(which), v, 'p'});
    }
};

struct V25Test {
    static int Run(int argc, char **argv);
    // A made-up state, the program counter at PS:IP
    template <class Roll>
    static void MakeUp(V25 &c, Roll &roll, int round, uint16_t ps, uint16_t ip) {
        c.cycles = c.clocks = 0;
        c.Reset();
        c.cycles = c.clocks = 100000;
        V25::State &s = c.m_s;
        for (uint8_t &b : s.iram) {
            b = static_cast<uint8_t>(roll() >> 8);
        }
        s.rb = roll() & 7;
        c.SetPsw(static_cast<uint16_t>((roll() & 0x0ED7) | 0x8000)); // (never the trap flag: checked by the games' runs being the interpreter's then)
        s.idb = roll() % 4 ? 0xFFE00 : (roll() & 0x7F) << 12 | 0xE00;
        s.pck = static_cast<uint8_t>(2 << roll() % 3);
        s.ramen = roll() & 1;
        for (int r = 0; r < 8; r++) {
            const uint16_t v = static_cast<uint16_t>(roll() >> 8);
            c.SetReg(r, round % 3 == 0 ? static_cast<uint16_t>(v & 0x801F) : v); // (small ones and signs now and then)
        }
        c.SetReg(V25::CW, static_cast<uint16_t>(c.Reg(V25::CW) & (round % 5 ? 0x1F : 0xFF))); // (the repeats: not too many)
        for (int r = 0; r < 4; r++) {
            c.SetSeg(r, static_cast<uint16_t>(roll() % 4 ? roll() >> 8 : s.idb >> 4)); // (some at the chip's own registers)
        }
        c.SetSeg(V25::PS, ps);
        s.ip = ip;
        s.prevIp = ip;
        s.shadow = roll() % 4 ? 0 : 1;
        if (roll() % 3 == 0) { // (requests, and what the chip makes of them)
            s.request = roll() & 0x1FFFE & (roll() % 4 ? ~2u : ~0u);
            s.unmasked = roll() & 0x1FFFE;
            s.bankSwitch = roll() & 0x1FFFE;
            s.prioTU = roll() & 7;
            s.prioD = roll() & 7;
            s.prioP = roll() & 7;
            s.prioS0 = roll() & 7;
            s.prioS1 = roll() & 7;
            s.ispr = static_cast<uint8_t>(roll() % 3 ? 0 : roll());
        }
        s.lastSync = c.cycles;
        s.tbEnd = c.cycles + 1 + roll() % 1000;
        s.md1 = s.tm1 = s.t1Load = static_cast<uint16_t>(1 + roll() % 100);
        s.t1Start = c.cycles;
        if (roll() & 1) { // (a timer about to run out)
            s.tmc1 = 0x80;
            s.t1End = c.cycles + 1 + roll() % 100;
        }
    }
};

int V25Test::Run(int argc, char **argv) {
    if (argc < 3) {
        return 2;
    }
    std::ifstream in(argv[1], std::ios::binary);
    const std::vector<uint8_t> program((std::istreambuf_iterator<char>(in)), {});
    auto a = std::make_unique<Machine>(program), b = std::make_unique<Machine>(program);
    for (Machine *m : {a.get(), b.get()}) {
        m->code.Attach(m->cpu, program.data(), program.size());
    }
    a->code.mode = V25Program::Mode::Interpreter;
    unsigned mine = 0, parts = 1, number = 0; // (N/M: one part of M, to run several at once)
    sscanf(argc > 3 ? argv[3] : "0/1", "%u/%u", &mine, &parts);
    uint32_t random = 12345 + mine;
    auto roll = [&]() {
        random ^= random << 13;
        random ^= random >> 17;
        random ^= random << 5;
        return random;
    };
    std::ifstream list(argv[2]);
    std::string line;
    uint64_t runs = 0, alone = 0, translated = 0;
    int failures = 0;
    while (std::getline(list, line) && failures < 20) {
        unsigned ps = 0, ip = 0;
        if (sscanf(line.c_str(), "%x:%x", &ps, &ip) != 2 || number++ % parts != mine) {
            continue;
        }
        bool ran = false;
        for (int round = 0; round < 60; round++) {
            const uint32_t seed = roll(), start = roll();
            const uint64_t length = round & 1 ? 1 + roll() % 400 : 1;
            const uint64_t before = b->code.nativeCycles;
            for (Machine *m : {a.get(), b.get()}) {
                random = start;
                m->Begin(seed);
                MakeUp(m->cpu, roll, round, static_cast<uint16_t>(ps), static_cast<uint16_t>(ip));
                m->cpu.RunTo(m->cpu.cycles + length);
            }
            runs++;
            ran = ran || b->code.nativeCycles != before;
            if (length == 1) {
                alone++;
                translated += b->code.nativeCycles != before;
            }
            const V25 &x = a->cpu, &y = b->cpu;
            if (memcmp(&x.m_s, &y.m_s, sizeof x.m_s) || x.cycles != y.cycles || x.clocks != y.clocks || !(a->log == b->log)) {
                const uint8_t *code = &program[(ps * 16 + ip) & 0x7FFFF];
                size_t differ = 0;
                while (differ < sizeof x.m_s && reinterpret_cast<const uint8_t *>(&x.m_s)[differ] == reinterpret_cast<const uint8_t *>(&y.m_s)[differ]) {
                    differ++;
                }
                fprintf(stderr, "v25_native: %04X:%04X (%02X %02X %02X %02X %02X), round %d: IP %04X %04X, PSW %04X %04X, clocks %llu %llu, %zu and %zu accesses, state from %zu\n",
                        ps, ip, code[0], code[1], code[2], code[3], code[4], round, x.ip(), y.ip(), x.Psw(), y.Psw(),
                        static_cast<unsigned long long>(x.cycles), static_cast<unsigned long long>(y.cycles), a->log.size(), b->log.size(), differ);
                failures++;
                break;
            }
        }
        if (!ran) {
            fprintf(stderr, "v25_native: %04X:%04X never ran translated\n", ps, ip);
            failures++;
        }
    }
    printf("v25_native: %llu runs, %llu of one step, %llu of those translated (the rest interrupts): %s\n", static_cast<unsigned long long>(runs),
           static_cast<unsigned long long>(alone), static_cast<unsigned long long>(translated), failures || !runs ? "FAILED" : "ok");
    return failures != 0 || !runs;
}

} // namespace spelunk

int main(int argc, char **argv) {
    return spelunk::V25Test::Run(argc, argv);
}
