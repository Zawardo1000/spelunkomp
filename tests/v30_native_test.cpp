// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The V30's translated code against its interpreter, with no game: tests/v30_native_test.sh makes a program of every form of
// instruction and translates it; each is then run both ways from made-up registers, flags, memory and queues, alone and with what
// follows it, with an interrupt now and then. The registers, the queue and the bus, the clocks, and every read and write with its
// clock must be the same.
//   v30-native-test PROGRAM ENTRIES [N/M]
#include "../runtime/native_v30.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>

using namespace spelunk;

namespace {

struct Access {
    uint64_t at;
    uint32_t address, value;
    char kind;
    bool operator==(const Access &o) const {
        return at == o.at && address == o.address && value == o.value && kind == o.kind;
    }
};

struct Machine : V30Bus {
    const std::vector<uint8_t> &program;
    uint32_t seed = 0;
    std::vector<Access> log;
    V30 cpu{*this};
    V30Program code;
    explicit Machine(const std::vector<uint8_t> &program)
        : program(program) {}
    // (memory is a pattern of the seed and the address, with what was written over it: `written` holds the runs' numbers, so
    // nothing has to be put back)
    std::vector<uint32_t> written = std::vector<uint32_t>((1 << 20) + 1, 0);
    std::vector<uint8_t> memory = std::vector<uint8_t>((1 << 20) + 1, 0);
    uint32_t run = 0;
    uint32_t Value(uint32_t a) const {
        uint32_t h = (a ^ seed) * 0x9E3779B1u;
        return (h ^ h >> 13) >> 7 & 0xFF;
    }
    uint32_t Byte(uint32_t a) const {
        return written[a] == run ? memory[a] : Value(a);
    }
    void Put(uint32_t a, uint32_t v) {
        written[a] = run;
        memory[a] = static_cast<uint8_t>(v);
        Note(a, v & 0xFF, 'W');
    }
    void Note(uint32_t a, uint32_t v, char kind) {
        log.push_back({cpu.AccessTime(), a, v, kind});
    }
    uint8_t Read8(uint32_t a) override {
        const uint32_t v = Byte(a);
        Note(a, v, 'R');
        return static_cast<uint8_t>(v);
    }
    uint16_t Read16(uint32_t a) override {
        const uint32_t v = Byte(a) | Byte(a + 1) << 8;
        Note(a, v, 'r');
        return static_cast<uint16_t>(v);
    }
    void Write8(uint32_t a, uint8_t v) override {
        Put(a, v);
    }
    void Write16(uint32_t a, uint16_t v) override {
        Put(a, v);
        Put(a + 1, v >> 8);
    }
    uint8_t Fetch8(uint32_t a) override {
        return program[a];
    }
    uint8_t In8(uint16_t port) override {
        const uint32_t v = Value(port ^ 0x55555);
        Note(port, v, 'I');
        return static_cast<uint8_t>(v);
    }
    void Out8(uint16_t port, uint8_t v) override {
        Note(port, v, 'O');
    }
    uint8_t InterruptAck() override {
        cpu.SetIrq(false);
        return 0x32;
    }
};

} // namespace

int main(int argc, char **argv) {
    if (argc < 3) {
        return 2;
    }
    std::ifstream in(argv[1], std::ios::binary);
    const std::vector<uint8_t> program((std::istreambuf_iterator<char>(in)), {});
    auto a = std::make_unique<Machine>(program), b = std::make_unique<Machine>(program);
    a->code.Attach(a->cpu, 0, program.data(), program.size());
    b->code.Attach(b->cpu, 0, program.data(), program.size());
    a->code.mode = V30Program::Mode::Interpreter;
    if (!b->code.Has()) {
        fprintf(stderr, "v30_native: the translated code is not this program's\n");
        return 1;
    }
    const char *part = argc > 3 ? argv[3] : "0/1"; // (N/M: one part of M, to run several at once)
    unsigned mine = 0, parts = 1, number = 0;
    sscanf(part, "%u/%u", &mine, &parts);
    uint32_t random = 12345 + mine;
    auto roll = [&]() {
        random ^= random << 13;
        random ^= random >> 17;
        random ^= random << 5;
        return random;
    };
    std::ifstream list(argv[2]);
    std::string line;
    uint64_t runs = 0;
    int failures = 0;
    while (std::getline(list, line) && failures < 20) {
        unsigned which = 0, bank = 0, ps = 0, ip = 0;
        if (sscanf(line.c_str(), "%u %x:%x:%x", &which, &bank, &ps, &ip) != 4) {
            continue;
        }
        if (number++ % parts != mine) {
            continue;
        }
        for (int round = 0; round < 60; round++) {
            uint16_t regs[8], segs[4], psw = static_cast<uint16_t>(roll() & 0x0ED5);
            for (uint16_t &r : regs) {
                r = static_cast<uint16_t>(roll() >> 8);
                r = round % 3 == 0 ? static_cast<uint16_t>(r & 0x801F) : r; // (small ones and signs now and then)
            }
            regs[V30::CW] &= round % 5 ? 0x1F : 0xFF; // (the repeats and the shifts: not too many)
            for (uint16_t &s : segs) {
                s = static_cast<uint16_t>(roll() >> 8);
            }
            segs[V30::PS] = static_cast<uint16_t>(ps);
            const unsigned bytes = roll() % 7, busy = roll() % 6, irq = roll() % 4 ? 0 : 1 + roll() % 60;
            const uint32_t seed = roll();
            const uint64_t length = round & 1 ? 1 + roll() % 400 : 1;
            for (Machine *m : {a.get(), b.get()}) {
                V30 &cpu = m->cpu;
                m->seed = seed;
                m->log.clear();
                m->run++;
                cpu.SetIrq(false);
                cpu.cycles = 1000;
                cpu.Reset();
                for (int r = 0; r < 8; r++) {
                    cpu.SetReg(r, regs[r]);
                }
                for (int s = 0; s < 4; s++) {
                    cpu.SetSeg(s, segs[s]);
                }
                cpu.SetIp(static_cast<uint16_t>(ip));
                cpu.SetPsw(psw);
                cpu.SetQueue(bytes, cpu.cycles + busy);
                if (irq) {
                    cpu.SetIrq(true, cpu.cycles + irq);
                }
                cpu.RunTo(cpu.cycles + length);
                while (cpu.InRepeat()) {
                    cpu.RunTo(cpu.cycles + 7);
                }
            }
            runs++;
            const V30 &x = a->cpu, &y = b->cpu;
            const bool same = !memcmp(&x.m_s, &y.m_s, sizeof x.m_s) && !memcmp(&x.m_t, &y.m_t, sizeof x.m_t) && x.cycles == y.cycles && a->log == b->log;
            if (!same) {
                fprintf(stderr, "v30_native: %04X:%04X (%02X %02X %02X %02X %02X), round %d: IP %04X %04X, PSW %04X %04X, clocks %llu %llu, %zu and %zu accesses\n",
                        ps, ip, program[ps * 16 + ip], program[ps * 16 + ip + 1], program[ps * 16 + ip + 2], program[ps * 16 + ip + 3],
                        program[ps * 16 + ip + 4], round, x.Ip(), y.Ip(), x.Psw(), y.Psw(), static_cast<unsigned long long>(x.cycles),
                        static_cast<unsigned long long>(y.cycles), a->log.size(), b->log.size());
                failures++;
                break;
            }
        }
    }
    printf("v30_native: %llu runs, %llu instructions interpreted in the reference, %llu beside the translated code: %s\n",
           static_cast<unsigned long long>(runs), static_cast<unsigned long long>(a->code.interpreted),
           static_cast<unsigned long long>(b->code.interpreted), failures || !runs ? "FAILED" : "ok");
    return failures != 0 || !runs;
}
