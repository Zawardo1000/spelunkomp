// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The 68000 interpreter's self-test (machine/m68k.h): what issue #198 found (a divide by zero counting its source's
// time, 4AFC (ILLEGAL) trapping instead of running as TAS, and the privileged instructions trapping in user mode), and
// CHK's N flag (set if its value is negative, cleared otherwise, whether or not it traps).
// Each case runs one instruction at 0x400 with Step and looks at the time, the PC, SR and what was stacked. What is
// expected is from the MC68000 User's Manual (table 8-14, sections 6.3.6 and 6.3.7, and CHK's condition codes), not
// from running it. The 68EC020's cases (M68K::is020, kCases020) are from the MC68020 User's Manual.
//   ninja -C build/<game> m68k-test && build/<game>/m68k-test
#include "../machine/m68k.h"

#include <cstdio>
#include <vector>

using namespace spelunk;

namespace {

// 64 KB of memory at 0, big-endian
struct Memory : M68KBus {
    std::vector<uint8_t> bytes = std::vector<uint8_t>(0x10000, 0);
    uint8_t Read8(uint32_t a) override {
        return bytes[a & 0xFFFF];
    }
    uint16_t Read16(uint32_t a) override {
        return static_cast<uint16_t>(bytes[a & 0xFFFF] << 8 | bytes[(a + 1) & 0xFFFF]);
    }
    void Write8(uint32_t a, uint8_t v) override {
        bytes[a & 0xFFFF] = v;
    }
    void Write16(uint32_t a, uint16_t v) override {
        bytes[a & 0xFFFF] = static_cast<uint8_t>(v >> 8);
        bytes[(a + 1) & 0xFFFF] = static_cast<uint8_t>(v);
    }
    uint16_t Fetch16(uint32_t a) override {
        return Read16(a);
    }
    void Put32(uint32_t a, uint32_t v) {
        Write16(a, static_cast<uint16_t>(v >> 16));
        Write16(a + 2, static_cast<uint16_t>(v));
    }
};

constexpr uint32_t kStart = 0x400, kHandler = 0x800, kStack = 0x2F00, kUserStack = 0x1F00;

struct Case {
    const char *name;
    std::vector<uint16_t> words; // at kStart
    uint16_t sr;                 // before
    uint32_t cycles;             // expected
    int vector;                  // the exception expected (-1: none)
    uint32_t stacked;            // the PC it stacks
    uint32_t d0 = 0, d1 = 0;     // before
    int n = -1;                  // the N flag expected after (-1: not checked)
    int stackedSR = -1;          // the SR it stacks, if not the one before (-1: the one before)
};

const Case kCases[] = {
    // A divide by zero: 38 and the source's time (table 8-14: "38(4/3)+")
    {"DIVU.W D1,D0 by zero", {0x80C1}, 0x2000, 38, 5, 0x402},
    {"DIVU.W (A0),D0 by zero", {0x80D0}, 0x2000, 42, 5, 0x402},
    {"DIVU.W 4(A0),D0 by zero", {0x80E8, 0x0004}, 0x2000, 46, 5, 0x404},
    {"DIVU.W #0,D0", {0x80FC, 0x0000}, 0x2000, 42, 5, 0x404},
    {"DIVS.W (A0),D0 by zero", {0x81D0}, 0x2000, 42, 5, 0x402},
    // ILLEGAL (and the other TAS forms that are not data-alterable)
    {"ILLEGAL (4AFC)", {0x4AFC, 0x4E71}, 0x2000, 34, 4, 0x400},
    {"4AFA", {0x4AFA, 0x0000}, 0x2000, 34, 4, 0x400},
    {"TAS (A1) still runs", {0x4AD1}, 0x2000, 14, -1, 0},
    // The privileged instructions in user mode: the violation, the instruction's own address stacked
    {"MOVE.W D0,SR in user mode", {0x46C0}, 0x0000, 34, 8, 0x400},
    {"ORI #$700,SR in user mode", {0x007C, 0x0700}, 0x0000, 34, 8, 0x400},
    {"ANDI #$F8FF,SR in user mode", {0x027C, 0xF8FF}, 0x0000, 34, 8, 0x400},
    {"EORI #$0700,SR in user mode", {0x0A7C, 0x0700}, 0x0000, 34, 8, 0x400},
    {"MOVE USP,A0 in user mode", {0x4E68}, 0x0000, 34, 8, 0x400},
    {"RTE in user mode", {0x4E73}, 0x0000, 34, 8, 0x400},
    {"RESET in user mode", {0x4E70}, 0x0000, 34, 8, 0x400},
    {"STOP #$2000 in user mode", {0x4E72, 0x2000}, 0x0000, 34, 8, 0x400},
    // and what is not privileged on the 68000, or is run by the supervisor
    {"MOVE SR,D0 in user mode", {0x40C0}, 0x0000, 6, -1, 0},
    {"ORI #1,CCR in user mode", {0x003C, 0x0001}, 0x0000, 20, -1, 0},
    {"MOVE.W D0,SR as supervisor", {0x46C0}, 0x2000, 12, -1, 0, 0x2700},
    {"MOVE USP,A0 as supervisor", {0x4E68}, 0x2000, 4, -1, 0},
    // CHK.W D1,D0 (bound D1, value D0): N is set if the value is negative, cleared otherwise (whether or not it traps)
    {"CHK.W D1,D0 in bounds clears N", {0x4181}, 0x2008, 10, -1, 0, 5, 10, 0},
    // (CHK sets N before it traps, so the SR it stacks is the one after N changed)
    {"CHK.W D1,D0 negative traps, sets N", {0x4181}, 0x2000, 38, 6, 0x402, 0xFFFF, 0, 1, 0x2008},
    {"CHK.W D1,D0 over bound traps, clears N", {0x4181}, 0x2008, 38, 6, 0x402, 20, 10, 0, 0x2000},
};

bool Run(const Case &c) {
    Memory memory;
    for (unsigned v = 2; v < 64; v++) {
        memory.Put32(v * 4, kHandler + v * 4); // each vector to its own place, to tell which was taken
    }
    for (size_t n = 0; n < c.words.size(); n++) {
        memory.Write16(kStart + 2 * static_cast<uint32_t>(n), c.words[n]);
    }
    memory.Write16(0x1100, 0x0080); // (for TAS (A1); (A0) is a zero divisor)
    M68K cpu(memory);
    cpu.supervisor = true;
    cpu.a[7] = kStack;
    cpu.otherSP = kUserStack;
    cpu.SetSR(c.sr); // (to user mode, where asked: the stacks change places)
    cpu.a[0] = 0x1000;
    cpu.a[1] = 0x1100;
    cpu.d[0] = c.d0;
    cpu.d[1] = c.d1;
    cpu.pc = kStart;
    const uint32_t cycles = cpu.Step();
    bool ok = cycles == c.cycles;
    if (c.n >= 0 && cpu.flagN != (c.n != 0)) {
        ok = false;
        printf("FAIL %s: N %d (%d)\n", c.name, cpu.flagN, c.n);
    }
    if (c.vector >= 0) {
        const uint32_t handler = kHandler + static_cast<uint32_t>(c.vector) * 4;
        const uint32_t stacked = memory.Read16(cpu.a[7] + 2) << 16 | memory.Read16(cpu.a[7] + 4);
        const uint16_t stackedSR = memory.Read16(cpu.a[7]);
        const uint16_t expectedSR = static_cast<uint16_t>(c.stackedSR >= 0 ? c.stackedSR : c.sr);
        ok = ok && cpu.pc == handler && cpu.supervisor && cpu.a[7] == kStack - 6 && stacked == c.stacked &&
             stackedSR == expectedSR;
        if (!ok) {
            printf("FAIL %s: %u cycles (%u), PC %06X (%06X), S %d, SP %06X (%06X), stacked %06X (%06X) SR %04X (%04X)\n",
                   c.name, cycles, c.cycles, cpu.pc, handler, cpu.supervisor, cpu.a[7], kStack - 6, stacked, c.stacked,
                   stackedSR, expectedSR);
        }
    } else {
        ok = ok && cpu.pc == kStart + 2 * static_cast<uint32_t>(c.words.size());
        if (!ok) {
            printf("FAIL %s: %u cycles (%u), PC %06X (%06X)\n", c.name, cycles, c.cycles, cpu.pc,
                   kStart + 2 * static_cast<uint32_t>(c.words.size()));
        }
    }
    return ok;
}

// The 68EC020: what it has over the 68000. (A0) is 1000, (A1) 1100, (A2) 1200, where the longs below are
struct Case020 {
    const char *name;
    std::vector<uint16_t> words;
    uint32_t d[4];            // D0 to D3 before
    uint32_t after[4];        // and after
    uint32_t cycles;          // expected
    int ccr = -1;             // expected after (-1: not checked)
    uint32_t at = 0, long_ = 0; // a long in memory after (at 0: not checked)
};
// 1000: 00001100 12345678 ...   1100: 89ABCDEF 01234567   1200: 00001000
const Case020 kCases020[] = {
    {"MOVE.L 1(A0),D0 at an odd address", {0x2028, 0x0001}, {}, {0x00110012}, 7},
    {"MOVE.W D0,1(A1) at an odd address", {0x3340, 0x0001}, {0xBEEF}, {0xBEEF}, 5, 8, 0x1100, 0x89BEEFEF},
    {"MOVE.L (A0,D1.W*4),D0", {0x2030, 0x1400}, {0, 1}, {0x12345678, 1}, 9},
    {"MOVE.L (A0,D1.L*2,4) full form", {0x2030, 0x1B20, 0x0000}, {0, 2}, {0x12345678, 2}, 11},
    {"MOVE.L ([A0]),D0 through memory", {0x2030, 0x0151}, {}, {0x89ABCDEF}, 14},
    {"MOVE.L ([A0],D1.W,4) index after", {0x2030, 0x1116 | 0x0000, 0x0002}, {0, 2}, {0x01234567, 2}, 16},
    {"MULU.L D1,D2", {0x4C01, 0x2000}, {0, 0x10000, 0x10001}, {0, 0x10000, 0x10000}, 43, 2},
    {"MULU.L D1,D3:D2", {0x4C01, 0x2403}, {0, 0x10000, 0x10001}, {0, 0x10000, 0x10000, 1}, 43, 0},
    {"MULS.L D1,D3:D2", {0x4C01, 0x2C03}, {0, 0xFFFFFFFF, 2}, {0, 0xFFFFFFFF, 0xFFFFFFFE, 0xFFFFFFFF}, 43, 8},
    {"DIVU.L D1,D2 (D3 the rest)", {0x4C41, 0x2003}, {0, 10, 1234567}, {0, 10, 123456, 7}, 78, 0},
    {"DIVU.L D1,D2 alone", {0x4C41, 0x2002}, {0, 10, 1234567}, {0, 10, 123456}, 78, 0},
    {"DIVS.L D1,D2 (D3 the rest)", {0x4C41, 0x2803}, {0, 10, 0xFFFFFFF9 - 10}, {0, 10, 0xFFFFFFFF, 0xFFFFFFF9}, 90, 8},
    {"DIVU.L D1,D3:D2 of 64 bits", {0x4C41, 0x2403}, {0, 0x10, 0, 1}, {0, 0x10, 0x10000000, 0}, 78, 0},
    {"DIVU.L that overflows changes nothing", {0x4C41, 0x2403}, {0, 1, 5, 1}, {0, 1, 5, 1}, 78},
    {"EXTB.L D0", {0x49C0}, {0x1280}, {0xFFFFFF80}, 4, 8},
    {"BFEXTU D0{4:8},D1", {0xE9C0, 0x1108}, {0x12345678}, {0x12345678, 0x23}, 8, 0},
    {"BFEXTS D0{28:8},D1 goes round", {0xEBC0, 0x1708}, {0x92345678}, {0x92345678, 0xFFFFFF89}, 8, 8},
    {"BFINS D0,D1{8:4}", {0xEFC1, 0x0204}, {0xA, 0}, {0xA, 0x00A00000}, 10, 8},
    {"BFFFO D0{0:32},D1", {0xEDC0, 0x1000}, {0x00010000}, {0x00010000, 15}, 18, 0},
    {"BFEXTU (A0){36:8},D1 of memory", {0xE9D0, 0x1888}, {0, 0, 36}, {0, 0x23, 36}, 15, 0},
    {"BFSET (A1){4:32} over five bytes", {0xEED1, 0x0100}, {}, {}, 26, 8, 0x1100, 0x8FFFFFFF},
    {"MOVEC D0,VBR", {0x4E7B, 0x0801}, {0x2000}, {0x2000}, 12},
    {"TST.L A0", {0x4A88}, {}, {}, 2, 0},
    {"ADDQ.L #1,D0", {0x5280}, {1}, {2}, 2, 0},
    {"MULU.W D1,D0", {0xC0C1}, {3, 4}, {12, 4}, 27, 0},
    {"LSL.L #4,D0", {0xE988}, {1}, {16}, 4, 0},
};

bool Run020(const Case020 &c) {
    Memory memory;
    memory.Put32(0x1000, 0x00001100);
    memory.Put32(0x1004, 0x12345678);
    memory.Put32(0x1100, 0x89ABCDEF);
    memory.Put32(0x1104, 0x01234567);
    for (size_t n = 0; n < c.words.size(); n++) {
        memory.Write16(kStart + 2 * static_cast<uint32_t>(n), c.words[n]);
    }
    M68K cpu(memory);
    cpu.is020 = true;
    cpu.supervisor = true;
    cpu.a[7] = kStack;
    cpu.a[0] = 0x1000;
    cpu.a[1] = 0x1100;
    for (int n = 0; n < 4; n++) {
        cpu.d[n] = c.d[n];
    }
    cpu.pc = kStart;
    const uint32_t cycles = cpu.Step();
    bool ok = cycles == c.cycles && cpu.pc == kStart + 2 * static_cast<uint32_t>(c.words.size());
    for (int n = 0; n < 4; n++) {
        ok = ok && cpu.d[n] == c.after[n];
    }
    const int ccr = cpu.SR() & 0xF; // (X aside)
    ok = ok && (c.ccr < 0 || ccr == c.ccr);
    const uint32_t found = c.at ? static_cast<uint32_t>(memory.Read16(c.at) << 16 | memory.Read16(c.at + 2)) : 0;
    ok = ok && (!c.at || found == c.long_);
    if (!ok) {
        printf("FAIL %s: %u cycles (%u), PC %06X, D %08X %08X %08X %08X, CCR %X (%d), memory %08X (%08X)\n", c.name, cycles, c.cycles,
               cpu.pc, cpu.d[0], cpu.d[1], cpu.d[2], cpu.d[3], ccr, c.ccr, found, c.long_);
    }
    return ok;
}

// An exception and the RTE from it: the frame with its format word, through the vector base
bool Frames020() {
    Memory memory;
    memory.Put32(0x2000 + 33 * 4, kHandler);
    memory.Put32(0x2000 + 5 * 4, kHandler);
    memory.Write16(kStart, 0x4E41);     // TRAP #1
    memory.Write16(kStart + 2, 0x80C1); // DIVU.W D1,D0, by zero
    memory.Write16(kHandler, 0x4E73);   // RTE
    M68K cpu(memory);
    cpu.is020 = true;
    cpu.supervisor = true;
    cpu.vectorBase = 0x2000;
    cpu.a[7] = kStack;
    cpu.pc = kStart;
    cpu.Step();
    bool ok = cpu.pc == kHandler && cpu.a[7] == kStack - 8 && memory.Read16(kStack - 2) == 33 * 4;
    cpu.Step();
    ok = ok && cpu.pc == kStart + 2 && cpu.a[7] == kStack;
    cpu.Step();
    ok = ok && cpu.pc == kHandler && cpu.a[7] == kStack - 12 && memory.Read16(kStack - 6) == (0x2000 | 5 * 4) &&
         memory.Read16(kStack - 2) == kStart + 2;
    cpu.Step();
    ok = ok && cpu.pc == kStart + 4 && cpu.a[7] == kStack;
    if (!ok) {
        printf("FAIL 68EC020 exception frames: PC %06X, SP %06X\n", cpu.pc, cpu.a[7]);
    }
    return ok;
}

} // namespace

int main() {
    unsigned failed = 0, count = 1;
    failed += !Frames020();
    for (const Case020 &c : kCases020) {
        count++;
        failed += !Run020(c);
    }
    for (const Case &c : kCases) {
        count++;
        failed += !Run(c);
    }
    printf("m68k-test: %u of %u cases right\n", count - failed, count);
    return failed ? 1 : 0;
}
