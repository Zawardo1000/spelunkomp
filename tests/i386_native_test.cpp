// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The 386's translated code against its interpreter, with no game: tests/i386_native_test.sh makes a program of every form of
// instruction and translates it; each is then run both ways from made-up registers, flags and memory, alone and with what follows
// it, with an interrupt waiting now and then. The CPU's state, the clocks, and every read and write must be the same. Then a routine
// the program copies to RAM: its translated code must run while the RAM holds it, and not once a byte of it is another.
//   i386-native-test PROGRAM ENTRIES [N/M]
#include "../runtime/native_i386.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <unordered_map>

using namespace spelunk;

namespace {

constexpr uint32_t kBase = 0x200000, kTables = 0x1000, kRam = 0xA0000, kRoutine = 0x90000;

struct Access {
    uint32_t address, value;
    char kind;
    bool operator==(const Access &o) const {
        return address == o.address && value == o.value && kind == o.kind;
    }
};

struct Machine : I386Bus {
    const std::vector<uint8_t> &program;
    uint32_t seed = 0;
    std::vector<Access> log; // (the fetches are left out: only the interpreter makes them)
    std::unordered_map<uint32_t, uint8_t> written;
    I386 cpu{*this};
    I386Program code;
    std::vector<uint8_t> ram = std::vector<uint8_t>(kRam); // (in place of `written` and the made-up bytes when `real`)
    bool real = false;
    explicit Machine(const std::vector<uint8_t> &program)
        : program(program) {}
    uint32_t Value(uint32_t a) const {
        uint32_t h = (a ^ seed) * 0x9E3779B1u;
        return (h ^ h >> 13) >> 7 & 0xFF;
    }
    // The tables the segments and the interrupts come from: a null descriptor, code (8), data (10); every gate goes to kBase
    static uint8_t Table(uint32_t a) {
        static const uint8_t kGdt[24] = {0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 0, 0, 0, 0x9B, 0xCF, 0, 0xFF, 0xFF, 0, 0, 0, 0x93, 0xCF, 0};
        static const uint8_t kGate[8] = {0, 0, 8, 0, 0, 0x8E, 0x20, 0};
        return a < 0x800 ? (a < 24 ? kGdt[a] : 0) : kGate[a & 7];
    }
    uint32_t Byte(uint32_t a) const {
        if (real && a < kRam) {
            return ram[a];
        }
        if (!written.empty()) {
            if (const auto at = written.find(a); at != written.end()) {
                return at->second;
            }
        }
        if (a - kBase < program.size()) {
            return program[a - kBase];
        }
        return a - kTables < 0x1000 ? Table(a - kTables) : Value(a);
    }
    uint8_t Read8(uint32_t a) override {
        const uint32_t v = Byte(a);
        if (a - kBase >= program.size() && !(real && a - kRoutine < 8)) {
            log.push_back({a, v, 'R'});
        }
        return static_cast<uint8_t>(v);
    }
    uint16_t Read16(uint32_t a) override {
        const uint32_t v = Byte(a) | Byte(a + 1) << 8;
        log.push_back({a, v, 'r'});
        return static_cast<uint16_t>(v);
    }
    uint32_t Read32(uint32_t a) override {
        const uint32_t v = Byte(a) | Byte(a + 1) << 8 | Byte(a + 2) << 16 | Byte(a + 3) << 24;
        log.push_back({a, v, 'q'});
        return v;
    }
    void Put(uint32_t a, uint32_t v, unsigned size) {
        for (unsigned n = 0; n < size; n++) {
            if (real && a + n < kRam) {
                ram[a + n] = static_cast<uint8_t>(v >> 8 * n);
            } else if (a + n - kBase >= program.size()) { // (the program is a ROM)
                written[a + n] = static_cast<uint8_t>(v >> 8 * n);
            }
        }
        log.push_back({a, v, static_cast<char>('0' + size)});
    }
    void Write8(uint32_t a, uint8_t v) override {
        Put(a, v, 1);
    }
    void Write16(uint32_t a, uint16_t v) override {
        Put(a, v, 2);
    }
    void Write32(uint32_t a, uint32_t v) override {
        Put(a, v, 4);
    }
    uint8_t In8(uint16_t port) override {
        log.push_back({port, 1, 'I'});
        return static_cast<uint8_t>(Value(port));
    }
    uint16_t In16(uint16_t port) override {
        log.push_back({port, 2, 'I'});
        return static_cast<uint16_t>(Value(port) * 0x101);
    }
    uint32_t In32(uint16_t port) override {
        log.push_back({port, 4, 'I'});
        return Value(port) * 0x1010101u;
    }
    void Out8(uint16_t port, uint8_t v) override {
        log.push_back({port, v, 'O'});
    }
    void Out16(uint16_t port, uint16_t v) override {
        log.push_back({port, v, 'P'});
    }
    void Out32(uint16_t port, uint32_t v) override {
        log.push_back({port, v, 'Q'});
    }
    uint8_t IrqAcknowledge() override {
        cpu.SetIrq(0, false);
        return 0x20;
    }
};

void Start(Machine &m, uint32_t eip) {
    I386 &cpu = m.cpu;
    cpu.SetIrq(0, false);
    cpu.Reset();
    cpu.cycles = 1000;
    cpu.m_s.gdtr = {kTables, 23};
    cpu.m_s.idtr = {kTables + 0x800, 0x7FF};
    cpu.SetCr(0, 0x11);
    for (int s = 0; s < 6; s++) {
        cpu.LoadSeg(s == I386::CS ? static_cast<int>(I386::DS) : s, 0x10);
    }
    cpu.LoadCsDescriptor(8);
    cpu.SetEip(eip);
}

// The routine in RAM, its byte changed and put back (tests/i386_native_test.sh has the program), in slices of every length
int InRam(Machine &a, Machine &b) {
    for (uint64_t slice = 1; slice <= 200; slice++) {
        const uint64_t before = b.code.interpreted;
        for (Machine *m : {&a, &b}) {
            m->real = true;
            std::fill(m->ram.begin(), m->ram.end(), 0);
            for (uint32_t n = 0; n < 0x1000; n++) {
                m->ram[kTables + n] = Machine::Table(n);
            }
            Start(*m, kBase + 0x10000);
            m->cpu.SetReg(I386::ESP, 0x80000);
            m->cpu.SetEflags(2);
            m->log.clear();
        }
        while (a.cpu.cycles < 1600) {
            a.cpu.RunTo(a.cpu.cycles + slice);
            b.cpu.RunTo(b.cpu.cycles + slice);
            if (memcmp(&a.cpu.m_s, &b.cpu.m_s, sizeof a.cpu.m_s) || a.cpu.cycles != b.cpu.cycles || !(a.log == b.log) || a.ram != b.ram) {
                fprintf(stderr, "i386_native: code in RAM, slices of %llu: EIP %08X %08X, EAX %08X %08X, clocks %llu %llu\n", static_cast<unsigned long long>(slice),
                        a.cpu.Eip(), b.cpu.Eip(), a.cpu.Reg(I386::EAX), b.cpu.Reg(I386::EAX), static_cast<unsigned long long>(a.cpu.cycles),
                        static_cast<unsigned long long>(b.cpu.cycles));
                return 1;
            }
        }
        // (1 + 11 + 22 + 11; the three instructions of the changed routine interpreted, and only those)
        if (b.cpu.Reg(I386::EAX) != 0x45 || b.code.interpreted - before != 3) {
            fprintf(stderr, "i386_native: code in RAM, slices of %llu: EAX %X, not 45; %llu instructions interpreted, not 3\n", static_cast<unsigned long long>(slice),
                    b.cpu.Reg(I386::EAX), static_cast<unsigned long long>(b.code.interpreted - before));
            return 1;
        }
    }
    printf("i386_native: code in RAM, as made, changed and put back: ok\n");
    a.real = b.real = false;
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    if (argc < 3) {
        return 2;
    }
    std::ifstream in(argv[1], std::ios::binary);
    const std::vector<uint8_t> program((std::istreambuf_iterator<char>(in)), {});
    auto a = std::make_unique<Machine>(program), b = std::make_unique<Machine>(program);
    a->code.Attach(a->cpu, program.data(), program.size(), a->ram.data(), a->ram.size());
    b->code.Attach(b->cpu, program.data(), program.size(), b->ram.data(), b->ram.size());
    a->code.mode = I386Program::Mode::Interpreter;
    if (!b->code.Has()) {
        fprintf(stderr, "i386_native: the translated code is not this program's\n");
        return 1;
    }
    unsigned mine = 0, parts = 1, number = 0; // (N/M: one part of M, to run several at once)
    sscanf(argc > 3 ? argv[3] : "0/1", "%u/%u", &mine, &parts);
    if (mine == 0 && InRam(*a, *b)) {
        return 1;
    }
    uint32_t random = 12345 + mine;
    auto roll = [&]() {
        random ^= random << 13;
        random ^= random >> 17;
        random ^= random << 5;
        return random;
    };
    std::ifstream list(argv[2]);
    std::string line;
    uint64_t runs = 0, faults = 0, left = 0;
    int failures = 0;
    while (std::getline(list, line) && failures < 20) {
        const uint32_t eip = static_cast<uint32_t>(strtoul(line.c_str(), nullptr, 16));
        if (number++ % parts != mine) {
            continue;
        }
        for (int round = 0; round < 60; round++) {
            uint32_t regs[8];
            const uint32_t flags = roll() & 0xED5;
            for (uint32_t &r : regs) {
                r = roll();
                r = round % 4 == 0 ? r & 0x8000001F : round % 4 == 1 ? r & 0xFFFF : r; // (small ones and signs now and then)
            }
            if (round % 5) {
                regs[I386::ECX] &= 0x1F; // (the repeats and the shifts: not too many)
            } else {
                regs[I386::ECX] = regs[I386::ECX] % 200;
            }
            regs[I386::ESP] = 0x80000 + (regs[I386::ESP] & 0xFFFF);
            const uint32_t seed = roll();
            const bool irq = roll() % 4 == 0;
            const uint64_t length = round & 1 ? 1 + roll() % 100 : 1;
            for (Machine *m : {a.get(), b.get()}) {
                I386 &cpu = m->cpu;
                m->seed = seed;
                m->log.clear();
                m->written.clear();
                Start(*m, eip);
                for (int r = 0; r < 8; r++) {
                    cpu.SetReg(r, regs[r]);
                }
                cpu.SetEflags(flags);
                cpu.deliveries = 0;
                m->log.clear();
                cpu.SetIrq(0, irq);
                cpu.RunTo(cpu.cycles + length);
                for (int more = 0; cpu.InRep() && more < 200; more++) { // (a count made up on the way can be huge)
                    cpu.RunTo(cpu.cycles + 7);
                }
            }
            // (an access that runs over the segment's end, the 4 GB here, is refused by the chip and made in the translated code, as
            // runtime/native_i386.h says: no such run counts)
            bool over = false;
            for (const Access &access : b->log) {
                const unsigned size = access.kind == 'r' || access.kind == '2' ? 2 : access.kind == 'q' || access.kind == '4' ? 4 : 1;
                over |= access.address > 0xFFFFFFFFu - (size - 1);
            }
            if (over) {
                left++;
                continue;
            }
            runs++;
            faults += b->cpu.deliveries;
            const I386 &x = a->cpu, &y = b->cpu;
            if (memcmp(&x.m_s, &y.m_s, sizeof x.m_s) || x.cycles != y.cycles || !(a->log == b->log)) {
                const uint8_t *p = &program[eip - kBase];
                fprintf(stderr, "i386_native: %08X (%02X %02X %02X %02X %02X %02X), round %d: EIP %08X %08X, flags %05X %05X, clocks %llu %llu, %zu and %zu accesses\n",
                        eip, p[0], p[1], p[2], p[3], p[4], p[5], round, x.Eip(), y.Eip(), x.Eflags(), y.Eflags(),
                        static_cast<unsigned long long>(x.cycles), static_cast<unsigned long long>(y.cycles), a->log.size(), b->log.size());
                failures++;
                break;
            }
        }
    }
    printf("i386_native: %llu runs (%llu more over the end of the memory), %llu interrupts and faults, %llu instructions interpreted in the reference, %llu beside the translated code: %s\n",
           static_cast<unsigned long long>(runs), static_cast<unsigned long long>(left), static_cast<unsigned long long>(faults), static_cast<unsigned long long>(a->code.interpreted),
           static_cast<unsigned long long>(b->code.interpreted), failures || !runs ? "FAILED" : "ok");
    return failures != 0 || !runs;
}
