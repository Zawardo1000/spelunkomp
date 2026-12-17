// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// The NEC V25 (machine/v25.h).
//
// The instruction set is written from the 8086/V20 manuals and settled against the hardware-recorded V20 tests of
// SingleStepTests (tools/v25test), including the flags the manuals call undefined. MAME's nec/v25 core
// (src/devices/cpu/nec, BSD-3-Clause) was read as documentation for the V25's own parts (the register banks, the
// special function registers, the interrupt controller) and is where the clock counts come from: its V25 column,
// which that core takes from the V25 data sheet (section 2.9: internal RAM enabled, no wait states, effective
// address three clocks). Where this file's count differs from MAME's it says so.
//
// Not done: the serial units shift nothing (their registers read and write), the DMA controller does not transfer,
// the I/O break flag (IBRK) does not trap, and macro service: a source set to it is serviced as a vectored interrupt.
#include "v25.h"

#include <algorithm>

#include "../runtime/state.h"

#include <cstring>

namespace spelunk {

namespace {
    // The vectors of the on-chip interrupt sources
    constexpr unsigned kVecDivide = 0, kVecTrap = 1, kVecNmi = 2, kVecBrkv = 4, kVecBound = 5;

    bool Parity8(uint32_t v) {
        v &= 0xFF;
        v ^= v >> 4;
        v ^= v >> 2;
        v ^= v >> 1;
        return !(v & 1);
    }

    // the prescaler of a timer: CPU clocks per count (TMC0/TMC1 bit "PS")
    uint64_t Prescale(bool slow) {
        return slow ? 128 : 6;
    }

    // Sources subject to the priority resolution and their vectors
    struct SourceInfo {
        uint32_t bit;
        unsigned vector;
    };
} // namespace

// ---- construction -------------------------------------------------------------------------------------------------

V25::V25(V25Bus &bus)
    : m_bus(bus) {
    memset(&m_s, 0, sizeof(m_s));
    Reset();
}

void V25::ResetPeripherals() {
    m_s.ramen = 1;
    m_s.tb = 20;
    m_s.pck = 8;
    m_s.rfm = 0xFC;
    m_s.wtc = 0xFFFF;
    m_s.idb = 0xFFE00;
    m_s.request = 0;
    m_s.unmasked = 0;
    m_s.macroService = 0;
    m_s.bankSwitch = 0;
    m_s.prioTU = m_s.prioD = m_s.prioP = m_s.prioS0 = m_s.prioS1 = 7;
    m_s.ispr = m_s.irqs = 0;
    m_s.intm = 0;
    m_s.pins = 0x0F;
    memset(m_s.ems, 0, sizeof(m_s.ems));
    memset(m_s.srms, 0, sizeof(m_s.srms));
    memset(m_s.stms, 0, sizeof(m_s.stms));
    memset(m_s.tmms, 0, sizeof(m_s.tmms));
    m_s.tm0 = m_s.md0 = m_s.tm1 = m_s.md1 = 0;
    m_s.tmc0 = m_s.tmc1 = 0;
    m_s.t0Start = m_s.t0End = m_s.t0bEnd = m_s.t1Start = m_s.t1End = 0;
    m_s.t0Load = m_s.t1Load = 0;
    m_s.tbEnd = cycles + (uint64_t(1) << m_s.tb);
    m_s.lastSync = cycles;
    memset(m_s.port, 0, sizeof(m_s.port));
    memset(m_s.pm, 0xFF, sizeof(m_s.pm));
    memset(m_s.pmc, 0, sizeof(m_s.pmc));
    memset(m_s.scm, 0, sizeof(m_s.scm));
    memset(m_s.scc, 0, sizeof(m_s.scc));
    memset(m_s.brg, 0, sizeof(m_s.brg));
    memset(m_s.sce, 0, sizeof(m_s.sce));
    memset(m_s.txb, 0, sizeof(m_s.txb));
    memset(m_s.rxb, 0, sizeof(m_s.rxb));
    memset(m_s.dmac, 0, sizeof(m_s.dmac));
    memset(m_s.dmam, 0, sizeof(m_s.dmam));
}

void V25::Reset() {
    memset(m_s.iram, 0, sizeof(m_s.iram));
    ResetPeripherals();
    m_s.cf = m_s.pf = m_s.af = m_s.zf = m_s.sf = m_s.of = 0;
    m_s.ie = m_s.df = m_s.tf = 0;
    m_s.f0 = m_s.f1 = 0;
    m_s.ibrk = 1;
    m_s.md = StartMode();
    m_s.rb = 7;
    m_s.halted = 0;
    m_s.shadow = 0;
    SetSg(PS, 0xFFFF);
    SetSg(SS, 0);
    SetSg(DS0, 0);
    SetSg(DS1, 0);
    m_s.ip = 0;
    m_s.prevIp = 0;
    m_segOverride = -1;
}

// ---- registers ----------------------------------------------------------------------------------------------------
//
// A register bank is 32 bytes of the internal RAM, bank n at 20h*n: +2 vector PC, +4 saved PSW, +6 saved PC,
// +8 DS0, +Ah SS, +Ch PS, +Eh DS1, +10h IY, +12h IX, +14h BP, +16h SP, +18h BW, +1Ah DW, +1Ch CW, +1Eh AW.

uint16_t V25::Bank16(int bank, int offset) const {
    const uint8_t *p = &m_s.iram[bank * 32 + offset];
    return static_cast<uint16_t>(p[0] | (p[1] << 8));
}

void V25::SetBank16(int bank, int offset, uint16_t v) {
    uint8_t *p = &m_s.iram[bank * 32 + offset];
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
}

uint16_t V25::W(int i) const {
    return Bank16(m_s.rb, 0x1E - 2 * i);
}

void V25::SetW(int i, uint16_t v) {
    SetBank16(m_s.rb, 0x1E - 2 * i, v);
}

// Byte registers: 0-3 are AL, CL, DL, BL and 4-7 are AH, CH, DH, BH
uint8_t V25::B(int i) const {
    return m_s.iram[m_s.rb * 32 + 0x1E - 2 * (i & 3) + (i >> 2)];
}

void V25::SetB(int i, uint8_t v) {
    m_s.iram[m_s.rb * 32 + 0x1E - 2 * (i & 3) + (i >> 2)] = v;
}

uint16_t V25::Sg(int i) const {
    return Bank16(m_s.rb, 0x0E - 2 * i);
}

void V25::SetSg(int i, uint16_t v) {
    SetBank16(m_s.rb, 0x0E - 2 * i, v);
}

uint16_t V25::Reg(int r) const {
    return W(r);
}
void V25::SetReg(int r, uint16_t v) {
    SetW(r, v);
}
uint16_t V25::Seg(int s) const {
    return Sg(s);
}
void V25::SetSeg(int s, uint16_t v) {
    SetSg(s, v);
}
void V25::SetBank(int bank) {
    m_s.rb = bank & 7;
}

uint16_t V25::Psw() const {
    return static_cast<uint16_t>(m_s.cf | (m_s.ibrk << 1) | (m_s.pf << 2) | (m_s.f0 << 3) | (m_s.af << 4) |
                                 (m_s.f1 << 5) | (m_s.zf << 6) | (m_s.sf << 7) | (m_s.tf << 8) | (m_s.ie << 9) |
                                 (m_s.df << 10) | (m_s.of << 11) | (m_s.rb << 12) | (m_s.md << 15));
}

// The register bank bits are left alone: only BRKCS, RETRBI, TSKSW and the interrupts change the bank
void V25::ExpandFlags(uint16_t f) {
    m_s.cf = f & 1;
    m_s.ibrk = (f >> 1) & 1;
    m_s.pf = (f >> 2) & 1;
    m_s.f0 = (f >> 3) & 1;
    m_s.af = (f >> 4) & 1;
    m_s.f1 = (f >> 5) & 1;
    m_s.zf = (f >> 6) & 1;
    m_s.sf = (f >> 7) & 1;
    m_s.tf = (f >> 8) & 1;
    m_s.ie = (f >> 9) & 1;
    m_s.df = (f >> 10) & 1;
    m_s.of = (f >> 11) & 1;
    m_s.md = (f >> 15) & 1;
    if (m_plain) {
        // the V20: the bits that are the V25's I/O break flag, user flags and mode flag read as 1, 0, 0 and 1
        m_s.ibrk = 1;
        m_s.f0 = m_s.f1 = 0;
        m_s.md = 1;
    }
}

void V25::SetPsw(uint16_t value) {
    ExpandFlags(value);
}

// ---- memory -------------------------------------------------------------------------------------------------------

bool V25::OnChip(uint32_t a) const {
    if (m_plain) {
        return false;
    }
    if (a == 0xFFFFF) {
        return true;
    }
    return (a & 0xFFE00) == m_s.idb && (m_s.ramen || (a & 0x100));
}

uint8_t V25::Rd8(uint32_t a) {
    a &= 0xFFFFF;
    if (OnChip(a)) {
        const uint32_t off = (a == 0xFFFFF && (a & 0xFFE00) != m_s.idb) ? 0x1FF : (a & 0x1FF);
        return off < 0x100 ? m_s.iram[off] : SfrRead(static_cast<uint8_t>(off));
    }
    return m_bus.Read8(a);
}

void V25::Wr8(uint32_t a, uint8_t v) {
    a &= 0xFFFFF;
    if (OnChip(a)) {
        const uint32_t off = (a == 0xFFFFF && (a & 0xFFE00) != m_s.idb) ? 0x1FF : (a & 0x1FF);
        if (off < 0x100) {
            m_s.iram[off] = v;
        } else {
            SfrWrite(static_cast<uint8_t>(off), v);
        }
        return;
    }
    m_bus.Write8(a, v);
}

uint16_t V25::Rd16(uint32_t a) {
    const uint8_t lo = Rd8(a);
    return static_cast<uint16_t>(lo | (Rd8(a + 1) << 8));
}

void V25::Wr16(uint32_t a, uint16_t v) {
    Wr8(a, static_cast<uint8_t>(v));
    Wr8(a + 1, static_cast<uint8_t>(v >> 8));
}

// A word at an offset in a segment: the offset wraps at 64 KB, so the high byte of a word at FFFFh is at offset 0
uint16_t V25::Rd16S(uint32_t base, uint16_t off) {
    const uint8_t lo = Rd8(base + off);
    return static_cast<uint16_t>(lo | (Rd8(base + static_cast<uint16_t>(off + 1)) << 8));
}

void V25::Wr16S(uint32_t base, uint16_t off, uint16_t v) {
    Wr8(base + off, static_cast<uint8_t>(v));
    Wr8(base + static_cast<uint16_t>(off + 1), static_cast<uint8_t>(v >> 8));
}

uint8_t V25::ReadMem8(uint32_t address) {
    return Rd8(address);
}
void V25::WriteMem8(uint32_t address, uint8_t value) {
    Wr8(address, value);
}

// The linear address of segment register `seg` and an offset; a segment prefix takes the place of DS and SS
uint32_t V25::Lin(int seg, uint16_t off) const {
    const int s = (m_segOverride >= 0 && (seg == DS0 || seg == SS)) ? m_segOverride : seg;
    return ((static_cast<uint32_t>(Sg(s)) << 4) + off) & 0xFFFFF;
}

uint8_t V25::Fetch8() {
    // (instructions are always fetched from the external bus: the chip's own RAM and registers are for data alone, so
    // the reset vector at FFFF0 is the board's memory though the chip's area is at FFE00 after reset)
    const uint8_t v = m_bus.Read8(((static_cast<uint32_t>(Sg(PS)) << 4) + m_s.ip) & 0xFFFFF);
    m_s.ip++;
    return v;
}

uint8_t V25::FetchOp() {
    const uint8_t v = Fetch8();
    return (m_opTable && !m_s.md) ? m_opTable[v] : v;
}

uint16_t V25::Fetch16() {
    const uint8_t lo = Fetch8();
    return static_cast<uint16_t>(lo | (Fetch8() << 8));
}

void V25::Push(uint16_t v) {
    const uint16_t sp = static_cast<uint16_t>(W(SP) - 2);
    SetW(SP, sp);
    Wr16S(static_cast<uint32_t>(Sg(SS)) << 4, sp, v);
}

uint16_t V25::Pop() {
    const uint16_t sp = W(SP);
    const uint16_t v = Rd16S(static_cast<uint32_t>(Sg(SS)) << 4, sp);
    SetW(SP, static_cast<uint16_t>(sp + 2));
    return v;
}

// ---- operands -----------------------------------------------------------------------------------------------------

void V25::ComputeEa(Rm &m) {
    const unsigned mod = m.modrm >> 6, r = m.modrm & 7;
    uint16_t off = 0;
    int seg = DS0;
    switch (r) {
    case 0: off = W(BW) + W(IX); break;
    case 1: off = W(BW) + W(IY); break;
    case 2: off = W(BP) + W(IX); seg = SS; break;
    case 3: off = W(BP) + W(IY); seg = SS; break;
    case 4: off = W(IX); break;
    case 5: off = W(IY); break;
    case 6: off = W(BP); seg = SS; break;
    default: off = W(BW); break;
    }
    if (mod == 0 && r == 6) {
        off = Fetch16();
        seg = DS0;
    } else if (mod == 1) {
        off = static_cast<uint16_t>(off + static_cast<int8_t>(Fetch8()));
    } else if (mod == 2) {
        off = static_cast<uint16_t>(off + Fetch16());
    }
    m.off = off;
    m.seg = static_cast<uint8_t>(seg);
    m.base = Lin(seg, 0);
    m.addr = (m.base + off) & 0xFFFFF;
}

V25::Rm V25::DecodeRm(bool fetchEa) {
    Rm m{};
    m.modrm = Fetch8();
    m.reg = (m.modrm >> 3) & 7;
    m.rm = m.modrm & 7;
    m.isReg = (m.modrm >> 6) == 3;
    if (!m.isReg && fetchEa) {
        ComputeEa(m);
    }
    return m;
}

uint8_t V25::GetRm8(const Rm &m) {
    return m.isReg ? B(m.rm) : Rd8(m.addr);
}
uint16_t V25::GetRm16(const Rm &m) {
    return m.isReg ? W(m.rm) : Rd16S(m.base, m.off);
}
void V25::PutRm8(const Rm &m, uint8_t v) {
    if (m.isReg) {
        SetB(m.rm, v);
    } else {
        Wr8(m.addr, v);
    }
}
void V25::PutRm16(const Rm &m, uint16_t v) {
    if (m.isReg) {
        SetW(m.rm, v);
    } else {
        Wr16S(m.base, m.off, v);
    }
}
// The word after a memory operand (LES, LDS, far jumps and calls, BOUND): offset + 2 wraps in the segment
uint16_t V25::GetRmNext16(const Rm &m) {
    return Rd16S(m.base, static_cast<uint16_t>(m.off + 2));
}

// ---- flags and the ALU --------------------------------------------------------------------------------------------

void V25::SetSzp8(uint32_t r) {
    m_s.sf = (r >> 7) & 1;
    m_s.zf = (r & 0xFF) == 0;
    m_s.pf = Parity8(r);
}
void V25::SetSzp16(uint32_t r) {
    m_s.sf = (r >> 15) & 1;
    m_s.zf = (r & 0xFFFF) == 0;
    m_s.pf = Parity8(r);
}

// op: 0 ADD, 1 OR, 2 ADC, 3 SBB, 4 AND, 5 SUB, 6 XOR, 7 CMP (the result of CMP is the same as SUB's; the caller
// does not store it)
uint32_t V25::Alu8(int op, uint32_t d, uint32_t s) {
    uint32_t r = 0;
    switch (op) {
    case 0:
    case 2: {
        const uint32_t c = (op == 2) ? m_s.cf : 0;
        r = d + s + c;
        m_s.cf = (r >> 8) & 1;
        m_s.of = ((r ^ s) & (r ^ d) & 0x80) != 0;
        m_s.af = ((r ^ s ^ d) & 0x10) != 0;
        break;
    }
    case 3:
    case 5:
    case 7: {
        const uint32_t c = (op == 3) ? m_s.cf : 0;
        r = d - s - c;
        m_s.cf = (r >> 8) & 1;
        m_s.of = ((d ^ s) & (d ^ r) & 0x80) != 0;
        m_s.af = ((r ^ s ^ d) & 0x10) != 0;
        break;
    }
    case 1:
        r = d | s;
        m_s.cf = m_s.of = m_s.af = 0;
        break;
    case 4:
        r = d & s;
        m_s.cf = m_s.of = m_s.af = 0;
        break;
    default:
        r = d ^ s;
        m_s.cf = m_s.of = m_s.af = 0;
        break;
    }
    SetSzp8(r);
    return r & 0xFF;
}

uint32_t V25::Alu16(int op, uint32_t d, uint32_t s) {
    uint32_t r = 0;
    switch (op) {
    case 0:
    case 2: {
        const uint32_t c = (op == 2) ? m_s.cf : 0;
        r = d + s + c;
        m_s.cf = (r >> 16) & 1;
        m_s.of = ((r ^ s) & (r ^ d) & 0x8000) != 0;
        m_s.af = ((r ^ s ^ d) & 0x10) != 0;
        break;
    }
    case 3:
    case 5:
    case 7: {
        const uint32_t c = (op == 3) ? m_s.cf : 0;
        r = d - s - c;
        m_s.cf = (r >> 16) & 1;
        m_s.of = ((d ^ s) & (d ^ r) & 0x8000) != 0;
        m_s.af = ((r ^ s ^ d) & 0x10) != 0;
        break;
    }
    case 1:
        r = d | s;
        m_s.cf = m_s.of = m_s.af = 0;
        break;
    case 4:
        r = d & s;
        m_s.cf = m_s.of = m_s.af = 0;
        break;
    default:
        r = d ^ s;
        m_s.cf = m_s.of = m_s.af = 0;
        break;
    }
    SetSzp16(r);
    return r & 0xFFFF;
}

// The shifts and rotates one bit at a time, as the V20 does (it does not mask the count). op is the ModR/M reg
// field: 0 ROL, 1 ROR, 2 RCL, 3 RCR, 4 SHL, 5 SHR, 6 SHL (undocumented alias), 7 SAR.
uint32_t V25::ShiftRotate(int op, uint32_t v, unsigned count, bool word, bool countIsOne) {
    const uint32_t sign = word ? 0x8000 : 0x80;
    const uint32_t mask = word ? 0xFFFF : 0xFF;
    (void)countIsOne;
    for (unsigned i = 0; i < count; i++) {
        const uint32_t before = v;
        const uint32_t carry = m_s.cf;
        switch (op) {
        case 0:
            m_s.cf = (v & sign) != 0;
            v = (v << 1) | m_s.cf;
            break;
        case 1:
            m_s.cf = v & 1;
            v = (v >> 1) | (m_s.cf ? sign : 0);
            break;
        case 2:
            m_s.cf = (v & sign) != 0;
            v = (v << 1) | carry;
            break;
        case 3:
            m_s.cf = v & 1;
            v = (v >> 1) | (carry ? sign : 0);
            break;
        case 4:
        case 6:
            m_s.cf = (v & sign) != 0;
            v <<= 1;
            break;
        case 5:
            m_s.cf = v & 1;
            v >>= 1;
            break;
        default:
            m_s.cf = v & 1;
            v = (v >> 1) | (v & sign);
            break;
        }
        v &= mask;
        m_s.of = (op == 7) ? 0 : (((before ^ v) & sign) != 0);
    }
    if (count && op >= 4) {
        m_s.af = 0;
        if (word) {
            SetSzp16(v);
        } else {
            SetSzp8(v);
        }
    }
    return v;
}

bool V25::Condition(int cc) const {
    bool r = false;
    switch (cc >> 1) {
    case 0: r = m_s.of; break;
    case 1: r = m_s.cf; break;
    case 2: r = m_s.zf; break;
    case 3: r = m_s.cf || m_s.zf; break;
    case 4: r = m_s.sf; break;
    case 5: r = m_s.pf; break;
    case 6: r = m_s.sf != m_s.of; break;
    default: r = m_s.zf || (m_s.sf != m_s.of); break;
    }
    return (cc & 1) ? !r : r;
}

// ---- interrupts ---------------------------------------------------------------------------------------------------

// A vectored interrupt: flags, PS and IP are pushed and the vector's PS:IP loaded
void V25::Interrupt(unsigned vector) {
    Push(Psw());
    m_s.tf = m_s.ie = 0;
    m_s.md = StartMode(); // (the chip's mode as it started: secure, with a table)
    const uint16_t off = Rd16(vector * 4);
    const uint16_t seg = Rd16(vector * 4 + 2);
    Push(Sg(PS));
    Push(m_s.ip);
    m_s.ip = off;
    SetSg(PS, seg);
}

// Register bank switching: the flags and IP go to the new bank's save words and its own PS:IP take over
void V25::BankSwitch(unsigned bank) {
    const uint16_t psw = Psw();
    m_s.tf = m_s.ie = 0;
    m_s.md = StartMode();
    m_s.rb = bank & 7;
    SetBank16(m_s.rb, 0x04, psw);
    SetBank16(m_s.rb, 0x06, m_s.ip);
    m_s.ip = Bank16(m_s.rb, 0x02);
}

void V25::DivideError() {
    Interrupt(kVecDivide);
}

namespace {
    const SourceInfo kTUSources[] = {{1u << 2, 28}, {1u << 3, 29}, {1u << 4, 30}};
    const SourceInfo kDSources[] = {{1u << 5, 20}, {1u << 6, 21}};
    const SourceInfo kPSources[] = {{1u << 7, 24}, {1u << 8, 25}, {1u << 9, 26}};
    const SourceInfo kS0Sources[] = {{1u << 10, 12}, {1u << 11, 13}, {1u << 12, 14}};
    const SourceInfo kS1Sources[] = {{1u << 13, 16}, {1u << 14, 17}, {1u << 15, 18}};
    const SourceInfo kTBSource = {1u << 16, 31};
} // namespace

// The request to take next, by the priority rules: levels are 0 (highest) to 7; a request is taken if no
// interrupt of its level or a higher one is in service (ISPR)
bool V25::Acceptable(uint32_t &source, unsigned &priority, unsigned &vector) const {
    const uint32_t pending = m_s.request & m_s.unmasked;
    if (!(pending & 0x1FFFC)) {
        return false;
    }
    auto group = [&](const SourceInfo *list, size_t n, unsigned level, unsigned i) {
        if (level != i) {
            return false;
        }
        for (size_t k = 0; k < n; k++) {
            if (pending & list[k].bit) {
                source = list[k].bit;
                vector = list[k].vector;
                priority = i;
                return true;
            }
        }
        return false;
    };
    for (unsigned i = 0; i < 8; i++) {
        if (m_s.ispr & (1u << i)) {
            break;
        }
        if (group(kTUSources, 3, m_s.prioTU, i) || group(kDSources, 2, m_s.prioD, i) ||
            group(kPSources, 3, m_s.prioP, i) || group(kS0Sources, 3, m_s.prioS0, i) ||
            group(kS1Sources, 3, m_s.prioS1, i)) {
            return true;
        }
        if (i == 7 && (pending & kTBSource.bit)) {
            source = kTBSource.bit;
            vector = kTBSource.vector;
            priority = 7;
            return true;
        }
    }
    return false;
}

// Takes a pending interrupt if one may be taken now; false if not
bool V25::TakeInterrupt() {
    if (m_s.shadow) {
        return false;
    }
    if ((m_s.request & kNmi) && (m_s.unmasked & kNmi)) {
        m_s.request &= ~kNmi;
        m_s.halted = 0;
        Interrupt(kVecNmi);
        Clk(56);
        return true;
    }
    if (!m_s.ie) {
        return false;
    }
    uint32_t source = 0;
    unsigned priority = 0, vector = 0;
    if (!Acceptable(source, priority, vector)) {
        return false;
    }
    m_s.request &= ~source;
    m_s.irqs = static_cast<uint8_t>(vector);
    m_s.ispr |= static_cast<uint8_t>(1u << priority);
    m_s.halted = 0;
    if (m_s.bankSwitch & source) {
        BankSwitch(priority);
        Clk(15);
    } else {
        Interrupt(vector);
        Clk(56);
    }
    return true;
}

// Whether HALT or STOP ends now: an interrupt that the controller would take, whatever the IE flag (the
// instruction after HALT then runs); for STOP only NMI and the external interrupt pins
void V25::WakeCheck() {
    if (!m_s.halted) {
        return;
    }
    if (m_s.request & kNmi) {
        m_s.halted = 0;
        return;
    }
    uint32_t source = 0;
    unsigned priority = 0, vector = 0;
    if (Acceptable(source, priority, vector)) {
        if (m_s.halted == 1 || (source & (kP0 | kP1 | kP2))) {
            m_s.halted = 0;
        }
    }
}

void V25::SetIrq(int line, bool on) {
    if (line < 0 || line > 3) {
        return;
    }
    const uint8_t bit = static_cast<uint8_t>(1u << line);
    const bool was = (m_s.pins & bit) != 0;
    if (was == on) {
        return;
    }
    if (on) {
        m_s.pins |= bit;
    } else {
        m_s.pins &= static_cast<uint8_t>(~bit);
    }
    // INTM: bit 0 NMI, bit 2 INTP0, bit 4 INTP1, bit 6 INTP2 select the rising edge (0: falling)
    const int polarityBit = (line == 3) ? 0 : (line + 1) * 2;
    const bool rising = (m_s.intm >> polarityBit) & 1;
    if (on == rising) {
        m_s.request |= (line == 3) ? kNmi : (kP0 << line);
    }
}

// ---- the chip's peripherals ---------------------------------------------------------------------------------------

uint16_t V25::Tm1Now() const {
    if (!(m_s.tmc1 & 0x80) || !m_s.t1End) {
        return m_s.tm1;
    }
    const uint64_t ticks = (cycles - m_s.t1Start) / Prescale(m_s.tmc1 & 0x40);
    return static_cast<uint16_t>(m_s.t1Load - (ticks < m_s.t1Load ? ticks : m_s.t1Load));
}

uint16_t V25::Tm0Now() const {
    if (!(m_s.tmc0 & 0x80) || !m_s.t0End) {
        return m_s.tm0;
    }
    const uint64_t ticks = (cycles - m_s.t0Start) / Prescale(m_s.tmc0 & 0x40);
    return static_cast<uint16_t>(m_s.t0Load - (ticks < m_s.t0Load ? ticks : m_s.t0Load));
}

void V25::StartTimer1() {
    m_s.tm1 = m_s.md1;
    m_s.t1Load = m_s.md1;
    m_s.t1Start = cycles;
    m_s.t1End = cycles + (static_cast<uint64_t>(m_s.md1) + 1) * Prescale(m_s.tmc1 & 0x40);
}

// TMC0: bit 7 starts TM0, bit 6 its prescaler (1: /128, 0: /6), bit 5 starts the second one-shot timer (MD0), bit 4
// its prescaler, bit 0 selects one-shot mode (the two timers raise INTTU0 and INTTU1 once) over interval mode
void V25::ApplyTmc0(uint8_t v) {
    m_s.tmc0 = v;
    if (v & 1) {
        if ((v & 0x80) && m_s.tm0) {
            m_s.t0Load = m_s.tm0;
            m_s.t0Start = cycles;
            m_s.t0End = cycles + static_cast<uint64_t>(m_s.tm0) * Prescale(v & 0x40);
        } else {
            m_s.t0End = 0;
        }
        m_s.t0bEnd = ((v & 0x20) && m_s.md0) ? cycles + static_cast<uint64_t>(m_s.md0) * Prescale(v & 0x10) : 0;
    } else {
        if (v & 0x80) {
            m_s.tm0 = m_s.md0;
            m_s.t0Load = m_s.md0;
            m_s.t0Start = cycles;
            m_s.t0End = cycles + (static_cast<uint64_t>(m_s.md0) + 1) * Prescale(v & 0x40);
        } else {
            m_s.t0End = 0;
        }
        m_s.t0bEnd = 0;
    }
}

// PRC: bit 6 RAMEN, bits 3-2 the time base (2^10, 2^13, 2^16, 2^20 CPU clocks), bits 1-0 the clock divider (2, 4, 8)
void V25::ApplyPrc(uint8_t v) {
    static const uint8_t timeBase[4] = {10, 13, 16, 20};
    static const uint8_t divider[4] = {2, 4, 8, 8};
    m_s.ramen = (v >> 6) & 1;
    m_s.tb = timeBase[(v >> 2) & 3];
    m_s.pck = divider[v & 3];
    m_s.tbEnd = cycles + (uint64_t(1) << m_s.tb);
}

// Brings the timers and the time base up to `cycles`, raising the requests they have made on the way
void V25::Catchup() {
    for (;;) {
        uint64_t best = ~uint64_t(0);
        int which = -1;
        if (m_s.t0End && m_s.t0End <= cycles && m_s.t0End < best) {
            best = m_s.t0End;
            which = 0;
        }
        if (m_s.t0bEnd && m_s.t0bEnd <= cycles && m_s.t0bEnd < best) {
            best = m_s.t0bEnd;
            which = 1;
        }
        if (m_s.t1End && m_s.t1End <= cycles && m_s.t1End < best) {
            best = m_s.t1End;
            which = 2;
        }
        if (m_s.tbEnd <= cycles && m_s.tbEnd < best) {
            best = m_s.tbEnd;
            which = 3;
        }
        if (which < 0) {
            break;
        }
        switch (which) {
        case 0:
            m_s.request |= kTU0;
            if (m_s.tmc0 & 1) {
                m_s.t0End = 0;
            } else {
                m_s.t0Load = m_s.md0;
                m_s.t0Start = best;
                m_s.t0End = best + (static_cast<uint64_t>(m_s.md0) + 1) * Prescale(m_s.tmc0 & 0x40);
            }
            break;
        case 1:
            m_s.request |= kTU1;
            m_s.t0bEnd = 0;
            break;
        case 2:
            // Timer 1 reloads MD1 at each underflow; in TM0's interval mode INTTU1 comes with it (in one-shot mode
            // INTTU1 belongs to MD0)
            m_s.request |= kTU2;
            if (!(m_s.tmc0 & 1)) {
                m_s.request |= kTU1;
            }
            m_s.t1Load = m_s.md1;
            m_s.t1Start = best;
            m_s.t1End = best + (static_cast<uint64_t>(m_s.md1) + 1) * Prescale(m_s.tmc1 & 0x40);
            break;
        default:
            m_s.request |= kTB;
            m_s.tbEnd = best + (uint64_t(1) << m_s.tb);
            break;
        }
    }
    m_s.lastSync = cycles;
}

// The time of the next change in the peripherals (0 if none)
uint64_t V25::NextEvent() const {
    uint64_t best = m_s.tbEnd;
    const uint64_t t[3] = {m_s.t0End, m_s.t0bEnd, m_s.t1End};
    for (uint64_t e : t) {
        if (e && e < best) {
            best = e;
        }
    }
    return best;
}

uint8_t V25::PinsP1() const {
    return m_s.pins & 0x0F;
}

uint8_t V25::ReadPortReg(int which) {
    const uint8_t pins = m_bus.ReadPort(which);
    uint8_t v = static_cast<uint8_t>((pins & m_s.pm[which]) | (m_s.port[which] & ~m_s.pm[which]));
    if (which == 1) {
        // P1's low nibble is the NMI and INTP0-2 pins, whatever the mode register says
        v = static_cast<uint8_t>((v & 0xF0) | PinsP1());
    }
    return v;
}

uint8_t V25::IcRead(uint32_t source, uint8_t priority) const {
    return static_cast<uint8_t>(((m_s.request & source) ? 0x80 : 0) | ((m_s.unmasked & source) ? 0 : 0x40) |
                                ((m_s.macroService & source) ? 0x20 : 0) | ((m_s.bankSwitch & source) ? 0x10 : 0) |
                                (priority & 7));
}

// bit 7 request (writing 1 requests an interrupt by program), 6 mask, 5 macro service, 4 register bank switching
void V25::IcWrite(uint32_t source, uint8_t v) {
    auto set = [&](uint32_t &field, bool on) {
        if (on) {
            field |= source;
        } else {
            field &= ~source;
        }
    };
    set(m_s.request, v & 0x80);
    set(m_s.unmasked, !(v & 0x40));
    set(m_s.macroService, v & 0x20);
    set(m_s.bankSwitch, v & 0x10);
}

// The special function registers: offsets 00-FF are those of IDB:100h-1FFh
uint8_t V25::SfrRead(uint8_t off) {
    Catchup();
    switch (off) {
    case 0x00: return ReadPortReg(0);
    case 0x01: return m_s.pm[0];
    case 0x02: return m_s.pmc[0];
    case 0x08: return ReadPortReg(1);
    case 0x09: return m_s.pm[1];
    case 0x0A: return m_s.pmc[1];
    case 0x10: return ReadPortReg(2);
    case 0x11: return m_s.pm[2];
    case 0x12: return m_s.pmc[2];
    case 0x38: return m_bus.ReadPort(3);
    case 0x3B: return m_s.pm[3];
    case 0x40: return m_s.intm;
    case 0x44: case 0x45: case 0x46: return m_s.ems[off - 0x44];
    case 0x4C: return IcRead(kP0, m_s.prioP);
    case 0x4D: return IcRead(kP1, 7);
    case 0x4E: return IcRead(kP2, 7);
    case 0x60: return m_s.rxb[0];
    case 0x62: return m_s.txb[0];
    case 0x65: return m_s.srms[0];
    case 0x66: return m_s.stms[0];
    case 0x68: return m_s.scm[0];
    case 0x69: return m_s.scc[0];
    case 0x6A: return m_s.brg[0];
    case 0x6B: return m_s.sce[0] | 0x80;
    case 0x6C: return IcRead(kSER0, m_s.prioS0);
    case 0x6D: return IcRead(kSR0, 7);
    case 0x6E: return IcRead(kST0, 7);
    case 0x70: return m_s.rxb[1];
    case 0x72: return m_s.txb[1];
    case 0x75: return m_s.srms[1];
    case 0x76: return m_s.stms[1];
    case 0x78: return m_s.scm[1];
    case 0x79: return m_s.scc[1];
    case 0x7A: return m_s.brg[1];
    case 0x7B: return m_s.sce[1] | 0x80;
    case 0x7C: return IcRead(kSER1, m_s.prioS1);
    case 0x7D: return IcRead(kSR1, 7);
    case 0x7E: return IcRead(kST1, 7);
    case 0x80: return static_cast<uint8_t>(Tm0Now());
    case 0x81: return static_cast<uint8_t>(Tm0Now() >> 8);
    case 0x82: return static_cast<uint8_t>(m_s.md0);
    case 0x83: return static_cast<uint8_t>(m_s.md0 >> 8);
    case 0x88: return static_cast<uint8_t>(Tm1Now());
    case 0x89: return static_cast<uint8_t>(Tm1Now() >> 8);
    case 0x8A: return static_cast<uint8_t>(m_s.md1);
    case 0x8B: return static_cast<uint8_t>(m_s.md1 >> 8);
    case 0x90: return m_s.tmc0;
    case 0x91: return m_s.tmc1;
    case 0x94: case 0x95: case 0x96: return m_s.tmms[off - 0x94];
    case 0x9C: return IcRead(kTU0, m_s.prioTU);
    case 0x9D: return IcRead(kTU1, 7);
    case 0x9E: return IcRead(kTU2, 7);
    case 0xA0: return m_s.dmac[0];
    case 0xA1: return m_s.dmam[0];
    case 0xA2: return m_s.dmac[1];
    case 0xA3: return m_s.dmam[1];
    case 0xAC: return IcRead(kD0, m_s.prioD);
    case 0xAD: return IcRead(kD1, 7);
    case 0xE1: return m_s.rfm;
    case 0xE8: return static_cast<uint8_t>(m_s.wtc);
    case 0xE9: return static_cast<uint8_t>(m_s.wtc >> 8);
    case 0xEA: return static_cast<uint8_t>((m_s.f0 << 3) | (m_s.f1 << 5));
    case 0xEB: {
        uint8_t v = m_s.ramen ? 0x40 : 0;
        v |= (m_s.tb == 13) ? 0x04 : (m_s.tb == 16) ? 0x08 : (m_s.tb == 20) ? 0x0C : 0;
        v |= (m_s.pck == 4) ? 1 : (m_s.pck == 8) ? 2 : 0;
        return v;
    }
    case 0xEC: return IcRead(kTB, 7);
    case 0xEF: return m_s.irqs;
    case 0xFC: return m_s.ispr;
    case 0xFF: return static_cast<uint8_t>(m_s.idb >> 12);
    default: return 0xFF;
    }
}

uint8_t V25::PeekSfr(uint8_t offset) {
    return SfrRead(offset);
}

void V25::SfrWrite(uint8_t off, uint8_t v) {
    Catchup();
    switch (off) {
    case 0x00:
        m_s.port[0] = v;
        m_bus.WritePort(0, v);
        break;
    case 0x01: m_s.pm[0] = v; break;
    case 0x02: m_s.pmc[0] = v; break;
    case 0x08:
        m_s.port[1] = v & 0xF0; // only the upper four bits can be outputs
        m_bus.WritePort(1, v & 0xF0);
        break;
    case 0x09: m_s.pm[1] = v; break;
    case 0x0A: m_s.pmc[1] = v; break;
    case 0x10:
        m_s.port[2] = v;
        m_bus.WritePort(2, v);
        break;
    case 0x11: m_s.pm[2] = v; break;
    case 0x12: m_s.pmc[2] = v; break;
    case 0x3B: m_s.pm[3] = v; break;
    case 0x40: m_s.intm = v & 0x55; break;
    case 0x44: case 0x45: case 0x46: m_s.ems[off - 0x44] = v & 0xF7; break;
    case 0x4C:
        IcWrite(kP0, v);
        m_s.prioP = v & 7;
        break;
    case 0x4D: IcWrite(kP1, v); break;
    case 0x4E: IcWrite(kP2, v); break;
    case 0x62: m_s.txb[0] = v; break;
    case 0x65: m_s.srms[0] = v & 0xF7; break;
    case 0x66: m_s.stms[0] = v & 0xF7; break;
    case 0x68: m_s.scm[0] = v; break;
    case 0x69: m_s.scc[0] = v & 0x0F; break;
    case 0x6A: m_s.brg[0] = v; break;
    case 0x6C:
        IcWrite(kSER0, v & 0xD0); // no macro service for the error interrupt
        m_s.prioS0 = v & 7;
        break;
    case 0x6D: IcWrite(kSR0, v); break;
    case 0x6E: IcWrite(kST0, v); break;
    case 0x72: m_s.txb[1] = v; break;
    case 0x75: m_s.srms[1] = v & 0xF7; break;
    case 0x76: m_s.stms[1] = v & 0xF7; break;
    case 0x78: m_s.scm[1] = v; break;
    case 0x79: m_s.scc[1] = v & 0x0F; break;
    case 0x7A: m_s.brg[1] = v; break;
    case 0x7C:
        IcWrite(kSER1, v & 0xD0);
        m_s.prioS1 = v & 7;
        break;
    case 0x7D: IcWrite(kSR1, v); break;
    case 0x7E: IcWrite(kST1, v); break;
    case 0x80: m_s.tm0 = static_cast<uint16_t>((m_s.tm0 & 0xFF00) | v); break;
    case 0x81: m_s.tm0 = static_cast<uint16_t>((m_s.tm0 & 0x00FF) | (v << 8)); break;
    case 0x82: m_s.md0 = static_cast<uint16_t>((m_s.md0 & 0xFF00) | v); break;
    case 0x83: m_s.md0 = static_cast<uint16_t>((m_s.md0 & 0x00FF) | (v << 8)); break;
    case 0x88:
    case 0x89:
        m_s.tm1 = (off == 0x88) ? static_cast<uint16_t>((m_s.tm1 & 0xFF00) | v)
                                : static_cast<uint16_t>((m_s.tm1 & 0x00FF) | (v << 8));
        if ((m_s.tmc1 & 0x80) && m_s.t1End) {
            m_s.t1Load = m_s.tm1;
            m_s.t1Start = cycles;
            m_s.t1End = cycles + (static_cast<uint64_t>(m_s.tm1) + 1) * Prescale(m_s.tmc1 & 0x40);
        }
        break;
    case 0x8A: m_s.md1 = static_cast<uint16_t>((m_s.md1 & 0xFF00) | v); break;
    case 0x8B: m_s.md1 = static_cast<uint16_t>((m_s.md1 & 0x00FF) | (v << 8)); break;
    case 0x90: ApplyTmc0(v); break;
    case 0x91:
        // Stopping keeps the count; starting loads MD1, also into a timer that is running already
        m_s.tm1 = Tm1Now();
        m_s.tmc1 = v & 0xC0;
        if (v & 0x80) {
            StartTimer1();
        } else {
            m_s.t1End = 0;
        }
        break;
    case 0x94: case 0x95: case 0x96: m_s.tmms[off - 0x94] = v & 0xF7; break;
    case 0x9C:
        IcWrite(kTU0, v);
        m_s.prioTU = v & 7;
        break;
    case 0x9D: IcWrite(kTU1, v); break;
    case 0x9E: IcWrite(kTU2, v); break;
    case 0xA0: m_s.dmac[0] = v & 0x33; break;
    case 0xA1: m_s.dmam[0] = v & 0xFC; break;
    case 0xA2: m_s.dmac[1] = v & 0x33; break;
    case 0xA3: m_s.dmam[1] = v & 0xFC; break;
    case 0xAC:
        IcWrite(kD0, v);
        m_s.prioD = v & 7;
        break;
    case 0xAD: IcWrite(kD1, v); break;
    case 0xE1: m_s.rfm = v; break;
    case 0xE8: m_s.wtc = static_cast<uint16_t>((m_s.wtc & 0xFF00) | v); break;
    case 0xE9: m_s.wtc = static_cast<uint16_t>((m_s.wtc & 0x00FF) | (v << 8)); break;
    case 0xEA:
        m_s.f0 = (v >> 3) & 1;
        m_s.f1 = (v >> 5) & 1;
        break;
    case 0xEB: ApplyPrc(v); break;
    case 0xEC: IcWrite(kTB, v & 0xC0); break; // the time base interrupt has no macro service, banks or priority
    case 0xFF: m_s.idb = (static_cast<uint32_t>(v) << 12) | 0xE00; break;
    default: break;
    }
}

// ---- the V25's own bit field and decimal instructions --------------------------------------------------------------

// ADD4S, SUB4S, CMP4S: CL decimal digits (CL+1)/2 bytes, from DS0:IX to ES:IY (IX and IY are not changed). The
// bytes need not be BCD: each is added or subtracted as a byte, with the carry of the one before, and then given
// the decimal adjust of DAA or DAS. Z is set if every result byte is zero, C is the last carry or borrow.
// kind 0 add, 1 sub, 2 compare.
void V25::Bcd4s(int kind) {
    const unsigned count = (B(1) + 1) / 2;
    uint16_t si = W(IX), di = W(IY);
    static const uint8_t perByte[3] = {27, 27, 23}; // V25 column of MAME's table
    unsigned nonzero = 0;
    unsigned carry = 0;
    for (unsigned i = 0; i < count; i++) {
        Clk(perByte[kind]);
        const uint32_t src = Rd8(Lin(DS0, si));
        const uint32_t dst = Rd8(Lin(DS1, di));
        uint32_t r = kind == 0 ? dst + src + carry : dst - src - carry;
        const bool af = ((r ^ src ^ dst) & 0x10) != 0;
        const bool cf = (r & 0x100) != 0;
        const uint32_t al = r & 0xFF;
        const bool low = af || (al & 0xF) > 9;
        const bool high = cf || al > (af ? 0x9Fu : 0x99u);
        r = al;
        if (low) {
            r = kind == 0 ? r + 6 : r - 6;
        }
        if (high) {
            r = kind == 0 ? r + 0x60 : r - 0x60;
        }
        r &= 0xFF;
        carry = high;
        if (kind != 2) {
            Wr8(Lin(DS1, di), static_cast<uint8_t>(r));
        }
        nonzero |= r;
        si++;
        di++;
    }
    // (S and A follow the last carry, P is clear unless the whole result is zero and there was no carry, V is clear)
    m_s.cf = m_s.sf = m_s.af = carry;
    m_s.zf = nonzero == 0;
    m_s.pf = !(nonzero || carry);
    m_s.of = 0;
    Clk(7);
}

// INS (insert a bit field from AW at ES:IY) and EXT (extract one from DS0:IX into AW). The operands are two byte
// registers (start bit, length - 1) or a register and an immediate length.
void V25::BitField(bool insert, bool immediate) {
    const Rm m = DecodeRm(false);
    const unsigned start = B(m.rm) & 0x0F;
    const unsigned length = (immediate ? (Fetch8() & 0x0F) : (B(m.reg) & 0x0F)) + 1;
    const uint32_t fieldMask = (1u << length) - 1;
    if (insert) {
        // (the hardware updates the start register first, so that AW is read with it changed when AL or AH is it)
        SetB(m.rm, static_cast<uint8_t>((start + length) & 0x0F));
        uint16_t di = W(IY);
        const uint32_t base = Lin(DS1, 0);
        uint16_t word = Rd16S(base, di);
        word = static_cast<uint16_t>((word & ~(fieldMask << start)) | ((W(AW) & fieldMask) << start));
        Wr16S(base, di, word);
        if (start + length > 15) {
            di += 2;
            SetW(IY, di);
            const uint32_t hiMask = (1u << (length - (16 - start))) - 1;
            Wr16S(base, di, static_cast<uint16_t>((Rd16S(base, di) & ~hiMask) | ((W(AW) >> (16 - start)) & hiMask)));
        }
        Clk(immediate ? 103 : 113);
    } else {
        uint16_t si = W(IX);
        uint32_t v = Rd16S(Lin(DS0, 0), si) >> start;
        if (start + length > 15) {
            si += 2;
            SetW(IX, si);
            v |= static_cast<uint32_t>(Rd16S(Lin(DS0, 0), si)) << (16 - start);
        }
        SetW(AW, static_cast<uint16_t>(v & fieldMask));
        Clk(immediate ? 52 : 59);
    }
    if (!insert) {
        SetB(m.rm, static_cast<uint8_t>((start + length) & 0x0F));
    }
    // the flags are those of the end position of the field (one less for EXT) as a signed byte, taken from the
    // bit counting: S, P as for that number, Z unless it is 15, C if it is 16 or more, A and V clear
    const unsigned end = start + length - (insert ? 0 : 1);
    SetSzp8(end < 16 ? end : end - 32);
    m_s.zf = end == 15;
    m_s.cf = end >= 16;
    m_s.af = m_s.of = 0;
}

// ---- strings ------------------------------------------------------------------------------------------------------

// One iteration of a string instruction
void V25::StringStep(uint8_t op, int) {
    const int step = (op & 1) ? 2 : 1;
    const int dir = m_s.df ? -step : step;
    switch (op) {
    case 0x6C:
    case 0x6D: {
        const uint16_t port = W(DW);
        if (op == 0x6C) {
            Wr8(Lin(DS1, W(IY)), m_bus.In8(port));
            Clk(19);
        } else {
            const uint8_t lo = m_bus.In8(port);
            Wr16S(Lin(DS1, 0), W(IY), static_cast<uint16_t>(lo | (m_bus.In8(static_cast<uint16_t>(port + 1)) << 8)));
            Clk(21);
        }
        SetW(IY, static_cast<uint16_t>(W(IY) + dir));
        break;
    }
    case 0x6E:
    case 0x6F: {
        const uint16_t port = W(DW);
        if (op == 0x6E) {
            m_bus.Out8(port, Rd8(Lin(DS0, W(IX))));
            Clk(19);
        } else {
            const uint16_t v = Rd16S(Lin(DS0, 0), W(IX));
            m_bus.Out8(port, static_cast<uint8_t>(v));
            m_bus.Out8(static_cast<uint16_t>(port + 1), static_cast<uint8_t>(v >> 8));
            Clk(21);
        }
        SetW(IX, static_cast<uint16_t>(W(IX) + dir));
        break;
    }
    case 0xA4:
    case 0xA5:
        if (op == 0xA4) {
            Wr8(Lin(DS1, W(IY)), Rd8(Lin(DS0, W(IX))));
            Clk(20);
        } else {
            Wr16S(Lin(DS1, 0), W(IY), Rd16S(Lin(DS0, 0), W(IX)));
            Clk(24);
        }
        SetW(IY, static_cast<uint16_t>(W(IY) + dir));
        SetW(IX, static_cast<uint16_t>(W(IX) + dir));
        break;
    case 0xA6:
    case 0xA7:
        if (op == 0xA6) {
            const uint32_t s = Rd8(Lin(DS1, W(IY)));
            const uint32_t d = Rd8(Lin(DS0, W(IX)));
            Alu8(7, d, s);
            Clk(23);
        } else {
            const uint32_t s = Rd16S(Lin(DS1, 0), W(IY));
            const uint32_t d = Rd16S(Lin(DS0, 0), W(IX));
            Alu16(7, d, s);
            Clk(27);
        }
        SetW(IY, static_cast<uint16_t>(W(IY) + dir));
        SetW(IX, static_cast<uint16_t>(W(IX) + dir));
        break;
    case 0xAA:
    case 0xAB:
        if (op == 0xAA) {
            Wr8(Lin(DS1, W(IY)), B(0));
            Clk(12);
        } else {
            Wr16S(Lin(DS1, 0), W(IY), W(AW));
            Clk(14);
        }
        SetW(IY, static_cast<uint16_t>(W(IY) + dir));
        break;
    case 0xAC:
    case 0xAD:
        if (op == 0xAC) {
            SetB(0, Rd8(Lin(DS0, W(IX))));
            Clk(12);
        } else {
            SetW(AW, Rd16S(Lin(DS0, 0), W(IX)));
            Clk(14);
        }
        SetW(IX, static_cast<uint16_t>(W(IX) + dir));
        break;
    default: // AE, AF
        if (op == 0xAE) {
            Alu8(7, B(0), Rd8(Lin(DS1, W(IY))));
            Clk(17);
        } else {
            Alu16(7, W(AW), Rd16S(Lin(DS1, 0), W(IY)));
            Clk(19);
        }
        SetW(IY, static_cast<uint16_t>(W(IY) + dir));
        break;
    }
}

// repKind: 0 none, 2 REPNE, 3 REPE, 4 REPNC, 5 REPC
void V25::StringOp(uint8_t op, int repKind, int segOverride) {
    if (!repKind) {
        StringStep(op, segOverride);
        return;
    }
    Clk(2);
    uint16_t c = W(CW);
    const bool compares = (op == 0xA6 || op == 0xA7 || op == 0xAE || op == 0xAF);
    // (REPC and REPNC end a CMPS or SCAS repeat by the carry flag; on the other string instructions they are a
    // plain REP)
    if (!c) {
        return;
    }
    do {
        StringStep(op, segOverride);
        c--;
        SetW(CW, c);
        if (!c) {
            break;
        }
        bool again = true;
        if (repKind == 3 && compares) {
            again = m_s.zf;
        } else if (repKind == 2 && compares) {
            again = !m_s.zf;
        } else if (repKind == 5 && compares) {
            again = m_s.cf;
        } else if (repKind == 4 && compares) {
            again = !m_s.cf;
        }
        if (!again) {
            break;
        }
        // an interrupt ends the repeat between iterations: it comes back to the instruction (and its prefixes)
        Catchup();
        if (!m_s.shadow && ((m_s.request & kNmi) || (m_s.ie && [&] {
                                uint32_t s;
                                unsigned p, v;
                                return Acceptable(s, p, v);
                            }()))) {
            m_s.ip = m_startIp;
            m_irqStop = true;
            return;
        }
    } while (true);
}

// ---- instruction groups -------------------------------------------------------------------------------------------

void V25::Group80(uint8_t opcode) {
    const bool word = opcode & 1;
    const Rm m = DecodeRm();
    uint32_t imm;
    if (word) {
        imm = (opcode == 0x83) ? static_cast<uint16_t>(static_cast<int16_t>(static_cast<int8_t>(Fetch8()))) : Fetch16();
    } else {
        imm = Fetch8();
    }
    const int op = m.reg;
    if (word) {
        const uint32_t d = GetRm16(m);
        const uint32_t r = Alu16(op, d, imm);
        if (op != 7) {
            PutRm16(m, static_cast<uint16_t>(r));
        }
        Clk(m.isReg ? 6 : (op == 7 ? 13 : 17));
    } else {
        const uint32_t d = GetRm8(m);
        const uint32_t r = Alu8(op, d, imm);
        if (op != 7) {
            PutRm8(m, static_cast<uint8_t>(r));
        }
        Clk(m.isReg ? 5 : (op == 7 ? 10 : 12));
    }
}

void V25::Div8(const Rm &m, bool isSigned) {
    const uint8_t d = GetRm8(m);
    const uint16_t ax = W(AW);
    if (!isSigned) {
        if (!d || (ax / d) > 0xFF) {
            Alu8(5, ax >> 8, d);
            DivideError();
            return;
        }
        SetB(0, static_cast<uint8_t>(ax / d));
        SetB(4, static_cast<uint8_t>(ax % d));
        // flags as the hardware leaves them: those of the old AH minus the divisor
        Alu8(5, ax >> 8, d);
    } else {
        const int32_t a = static_cast<int16_t>(ax);
        const int32_t dd = static_cast<int8_t>(d);
        if (!dd) {
            m_s.cf = m_s.of = 0;
            DivideError();
            return;
        }
        const int32_t q = a / dd;
        if (q > 0x7F || q < -0x7F) {
            m_s.cf = m_s.of = 0;
            DivideError();
            return;
        }
        SetB(0, static_cast<uint8_t>(q));
        SetB(4, static_cast<uint8_t>(a % dd));
        // S, Z and P are those of the size of the quotient; C and A are clear, V is set
        Alu8(5, ax >> 8, d);
    }
}

void V25::Div16(const Rm &m, bool isSigned) {
    const uint16_t d = GetRm16(m);
    const uint32_t dx_ax = (static_cast<uint32_t>(W(DW)) << 16) | W(AW);
    if (!isSigned) {
        if (!d || (dx_ax / d) > 0xFFFF) {
            Alu16(5, dx_ax >> 16, d);
            DivideError();
            return;
        }
        SetW(AW, static_cast<uint16_t>(dx_ax / d));
        SetW(DW, static_cast<uint16_t>(dx_ax % d));
        Alu16(5, dx_ax >> 16, d);
    } else {
        const int64_t a = static_cast<int32_t>(dx_ax);
        const int64_t dd = static_cast<int16_t>(d);
        if (!dd) {
            m_s.cf = m_s.of = 0;
            DivideError();
            return;
        }
        const int64_t q = a / dd;
        if (q > 0x7FFF || q < -0x7FFF) {
            m_s.cf = m_s.of = 0;
            DivideError();
            return;
        }
        SetW(AW, static_cast<uint16_t>(q));
        SetW(DW, static_cast<uint16_t>(a % dd));
        Alu16(5, dx_ax >> 16, d);
    }
}

// F6 (byte) and F7 (word): TEST, NOT, NEG, MUL, IMUL, DIV, IDIV on a register or memory operand
void V25::GroupF6(bool word) {
    const Rm m = DecodeRm();
    switch (m.reg) {
    case 0:
    case 1: // TEST (1 is an alias)
        if (word) {
            const uint32_t a = GetRm16(m);
            const uint32_t r = a & Fetch16();
            m_s.cf = m_s.of = m_s.af = 0;
            SetSzp16(r);
            Clk(m.isReg ? 4 : 11);
        } else {
            const uint32_t a = GetRm8(m);
            const uint32_t r = a & Fetch8();
            m_s.cf = m_s.of = m_s.af = 0;
            SetSzp8(r);
            Clk(m.isReg ? 7 : 14);
        }
        break;
    case 2:
        if (word) {
            PutRm16(m, static_cast<uint16_t>(~GetRm16(m)));
            Clk(m.isReg ? 5 : 18);
        } else {
            PutRm8(m, static_cast<uint8_t>(~GetRm8(m)));
            Clk(m.isReg ? 5 : 14);
        }
        break;
    case 3:
        if (word) {
            PutRm16(m, static_cast<uint16_t>(Alu16(5, 0, GetRm16(m))));
            Clk(m.isReg ? 5 : 18);
        } else {
            PutRm8(m, static_cast<uint8_t>(Alu8(5, 0, GetRm8(m))));
            Clk(m.isReg ? 5 : 14);
        }
        break;
    case 4: // MULU
        if (word) {
            const uint32_t r = static_cast<uint32_t>(W(AW)) * GetRm16(m);
            SetW(AW, static_cast<uint16_t>(r));
            SetW(DW, static_cast<uint16_t>(r >> 16));
            m_s.cf = m_s.of = (r >> 16) != 0;
            Clk(m.isReg ? 32 : 37);
        } else {
            const uint32_t r = static_cast<uint32_t>(B(0)) * GetRm8(m);
            SetW(AW, static_cast<uint16_t>(r));
            m_s.cf = m_s.of = (r >> 8) != 0;
            Clk(m.isReg ? 24 : 29);
        }
        break;
    case 5: // MUL
        if (word) {
            const int32_t r = static_cast<int32_t>(static_cast<int16_t>(W(AW))) * static_cast<int16_t>(GetRm16(m));
            SetW(AW, static_cast<uint16_t>(r));
            SetW(DW, static_cast<uint16_t>(static_cast<uint32_t>(r) >> 16));
            Alu16(0, static_cast<uint16_t>(r), static_cast<uint16_t>(r));
            m_s.cf = m_s.of = (r != static_cast<int16_t>(r));
            Clk(m.isReg ? 39 : 46);
        } else {
            const int32_t r = static_cast<int32_t>(static_cast<int8_t>(B(0))) * static_cast<int8_t>(GetRm8(m));
            SetW(AW, static_cast<uint16_t>(r));
            Alu8(0, B(0), B(0));
            m_s.cf = m_s.of = (r != static_cast<int8_t>(r));
            Clk(m.isReg ? 31 : 36);
        }
        break;
    case 6:
        if (word) {
            Div16(m, false);
            Clk(m.isReg ? 39 : 46);
        } else {
            Div8(m, false);
            Clk(m.isReg ? 31 : 36);
        }
        break;
    default:
        if (word) {
            Div16(m, true);
            Clk(m.isReg ? 54 : 61);
        } else {
            Div8(m, true);
            Clk(m.isReg ? 46 : 51);
        }
        break;
    }
}

void V25::GroupFE() {
    const Rm m = DecodeRm();
    const uint32_t v = GetRm8(m);
    if (m.reg == 0 || m.reg == 1) {
        const bool inc = m.reg == 0;
        const uint32_t r = inc ? v + 1 : v - 1;
        m_s.of = inc ? (v == 0x7F) : (v == 0x80);
        m_s.af = ((r ^ v ^ 1) & 0x10) != 0;
        SetSzp8(r);
        PutRm8(m, static_cast<uint8_t>(r));
        Clk(m.isReg ? 5 : 14);
    } else {
        Clk(10); // undefined forms: nothing happens (MAME's count)
    }
}

void V25::GroupFF() {
    const Rm m = DecodeRm();
    const uint32_t v = GetRm16(m);
    switch (m.reg) {
    case 0:
    case 1: {
        const bool inc = m.reg == 0;
        const uint32_t r = inc ? v + 1 : v - 1;
        m_s.of = inc ? (v == 0x7FFF) : (v == 0x8000);
        m_s.af = ((r ^ v ^ 1) & 0x10) != 0;
        SetSzp16(r);
        PutRm16(m, static_cast<uint16_t>(r));
        Clk(m.isReg ? 2 : 18);
        break;
    }
    case 2:
        Push(m_s.ip);
        m_s.ip = static_cast<uint16_t>(v);
        Clk(m.isReg ? 22 : 29);
        break;
    case 3: {
        const uint16_t seg = m.isReg ? v : GetRmNext16(m);
        const uint16_t oldCs = Sg(PS);
        Push(oldCs);
        Push(m_s.ip);
        m_s.ip = static_cast<uint16_t>(v);
        SetSg(PS, seg);
        Clk(m.isReg ? 38 : 39);
        break;
    }
    case 4:
        m_s.ip = static_cast<uint16_t>(v);
        Clk(13);
        break;
    case 5:
        m_s.ip = static_cast<uint16_t>(v);
        SetSg(PS, GetRmNext16(m));
        Clk(15);
        break;
    default: // PUSH (7 is an alias). PUSH SP pushes SP as it is after the push.
        if (m.isReg && m.rm == SP) {
            SetW(SP, static_cast<uint16_t>(W(SP) - 2));
            Wr16S(static_cast<uint32_t>(Sg(SS)) << 4, W(SP), W(SP));
        } else {
            Push(static_cast<uint16_t>(v));
        }
        // MAME has only 4 here (its V25 column was never filled in for this one); this is PUSH reg's count and,
        // for memory, a memory read more
        Clk(m.isReg ? 10 : 20);
        break;
    }
}

// The V20's two-byte opcodes (0F xx), and the V25's own
void V25::ExecuteGroup0F() {
    const uint8_t op = Fetch8();
    switch (op) {
    case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: case 0x16: case 0x17:
    case 0x18: case 0x19: case 0x1A: case 0x1B: case 0x1C: case 0x1D: case 0x1E: case 0x1F: {
        // TEST1, CLR1, SET1, NOT1 (bit number from CL, or an immediate)
        const bool word = op & 1;
        const bool imm = op >= 0x18;
        const Rm m = DecodeRm();
        uint32_t v = word ? GetRm16(m) : GetRm8(m);
        const unsigned bit = (imm ? Fetch8() : B(1)) & (word ? 0xF : 7);
        static const uint8_t clkReg[4] = {7, 8, 7, 7};
        static const uint8_t clkImm[4] = {6, 7, 6, 6};
        const int kind = (op >> 1) & 3;
        Clk(imm ? clkImm[kind] : clkReg[kind]);
        switch (kind) {
        case 0:
            // the flags are those of v AND the bit (a byte or a word)
            if (word) {
                SetSzp16(v & (1u << bit));
            } else {
                SetSzp8(v & (1u << bit));
            }
            m_s.cf = m_s.of = m_s.af = 0;
            return;
        case 1: v &= ~(1u << bit); break;
        case 2: v |= (1u << bit); break;
        default: v ^= (1u << bit); break;
        }
        if (word) {
            PutRm16(m, static_cast<uint16_t>(v));
        } else {
            PutRm8(m, static_cast<uint8_t>(v));
        }
        return;
    }
    case 0x20: Bcd4s(0); return;
    case 0x22: Bcd4s(1); return;
    case 0x26: Bcd4s(2); return;
    case 0x25: { // MOVSPA: SS and SP of the register bank the PSW save word names (the bank we came from)
        const int from = (Bank16(m_s.rb, 0x04) >> 12) & 7;
        SetSg(SS, Bank16(from, 0x0A));
        SetW(SP, Bank16(from, 0x16));
        Clk(16);
        return;
    }
    case 0x28: { // ROL4
        const Rm m = DecodeRm();
        // (the hardware also moves AL's low nibble to its high one)
        const uint32_t v = (static_cast<uint32_t>(GetRm8(m)) << 4) | (B(0) & 0x0F);
        const uint8_t al = static_cast<uint8_t>((B(0) << 4) | ((v >> 8) & 0x0F));
        PutRm8(m, static_cast<uint8_t>(v));
        SetB(0, al);
        Clk(m.isReg ? 17 : 21);
        return;
    }
    case 0x2A: { // ROR4
        const Rm m = DecodeRm();
        const uint32_t v = GetRm8(m);
        const uint32_t out = ((B(0) & 0x0F) << 4) | (v >> 4);
        PutRm8(m, static_cast<uint8_t>(out));
        SetB(0, static_cast<uint8_t>(v)); // (AL takes the whole of the old byte)
        Clk(m.isReg ? 21 : 27);
        return;
    }
    case 0x2D: { // BRKCS reg16: software register bank switch
        const Rm m = DecodeRm(false);
        if (m.isReg) {
            BankSwitch(W(m.rm) & 7);
        }
        Clk(15);
        return;
    }
    case 0x31: BitField(true, false); return;
    case 0x33: BitField(false, false); return;
    case 0x39: BitField(true, true); return;
    case 0x3B: BitField(false, true); return;
    case 0x91: { // RETRBI
        const uint16_t psw = Bank16(m_s.rb, 0x04);
        m_s.ip = Bank16(m_s.rb, 0x06);
        ExpandFlags(psw);
        m_s.rb = (psw >> 12) & 7;
        Clk(12);
        return;
    }
    case 0x92: { // FINT: ends the interrupt of highest priority in service
        for (unsigned bit = 1; bit < 0x100; bit <<= 1) {
            if (m_s.ispr & bit) {
                m_s.ispr &= static_cast<uint8_t>(~bit);
                break;
            }
        }
        m_s.shadow = 1;
        Clk(2);
        return;
    }
    case 0x94: { // TSKSW reg16: task switch to a register bank
        const Rm m = DecodeRm(false);
        const unsigned bank = m.isReg ? (W(m.rm) & 7) : 0;
        SetBank16(m_s.rb, 0x04, Psw());
        SetBank16(m_s.rb, 0x06, m_s.ip);
        m_s.rb = bank;
        m_s.ip = Bank16(m_s.rb, 0x06);
        ExpandFlags(Bank16(m_s.rb, 0x04));
        Clk(20);
        return;
    }
    case 0x95: { // MOVSPB reg16: SS and SP into another register bank
        const Rm m = DecodeRm(false);
        const unsigned bank = m.isReg ? (W(m.rm) & 7) : 0;
        SetBank16(bank, 0x0A, Sg(SS));
        SetBank16(bank, 0x16, W(SP));
        Clk(11);
        return;
    }
    case 0x9C: { // BTCLR sfr, bit, rel8: branch if the bit of the register is set, and clear it
        const uint8_t sfr = Fetch8();
        const unsigned bit = Fetch8() & 7;
        const int8_t disp = static_cast<int8_t>(Fetch8());
        const uint8_t v = SfrRead(sfr);
        if (v & (1u << bit)) {
            SfrWrite(sfr, static_cast<uint8_t>(v & ~(1u << bit)));
            m_s.ip = static_cast<uint16_t>(m_s.ip + disp);
            Clk(29);
        } else {
            Clk(21);
        }
        return;
    }
    case 0x9E: // STOP: the oscillator stops until NMI or an external interrupt
        m_s.halted = 2;
        Clk(2);
        return;
    case 0xFF: // BRKEM (the V20's 8080 mode): the V25 has none; it takes the operand byte
        Fetch8();
        Clk(50);
        return;
    default: // unknown: does nothing
        Clk(10);
        return;
    }
}

// The one-byte opcodes
void V25::Execute() {
    m_startIp = m_s.ip;
    m_segOverride = -1;
    int repKind = 0;
    uint8_t op;
    for (;;) {
        op = FetchOp();
        switch (op) {
        case 0x26: m_segOverride = DS1; Clk(2); continue;
        case 0x2E: m_segOverride = PS; Clk(2); continue;
        case 0x36: m_segOverride = SS; Clk(2); continue;
        case 0x3E: m_segOverride = DS0; Clk(2); continue;
        case 0xF0: m_s.shadow = 1; Clk(2); continue;
        case 0xF2: repKind = 2; continue;
        case 0xF3: repKind = 3; continue;
        case 0x64: repKind = 4; continue;
        case 0x65: repKind = 5; continue;
        default: break;
        }
        break;
    }

    // 00-3F: the eight ALU operations in six forms, and what is left in the gaps
    if (op < 0x40 && (op & 7) < 6) {
        const int alu = (op >> 3) & 7;
        switch (op & 7) {
        case 0: {
            const Rm m = DecodeRm();
            const uint32_t r = Alu8(alu, GetRm8(m), B(m.reg));
            if (alu != 7) {
                PutRm8(m, static_cast<uint8_t>(r));
            }
            Clk(m.isReg ? 2 : (alu == 7 ? 9 : 11));
            return;
        }
        case 1: {
            const Rm m = DecodeRm();
            const uint32_t r = Alu16(alu, GetRm16(m), W(m.reg));
            if (alu != 7) {
                PutRm16(m, static_cast<uint16_t>(r));
            }
            Clk(m.isReg ? 2 : (alu == 7 ? 11 : 15));
            return;
        }
        case 2: {
            const Rm m = DecodeRm();
            const uint32_t r = Alu8(alu, B(m.reg), GetRm8(m));
            if (alu != 7) {
                SetB(m.reg, static_cast<uint8_t>(r));
            }
            Clk(m.isReg ? 2 : 9);
            return;
        }
        case 3: {
            const Rm m = DecodeRm();
            const uint32_t r = Alu16(alu, W(m.reg), GetRm16(m));
            if (alu != 7) {
                SetW(m.reg, static_cast<uint16_t>(r));
            }
            Clk(m.isReg ? 2 : 11);
            return;
        }
        case 4: {
            const uint32_t r = Alu8(alu, B(0), Fetch8());
            if (alu != 7) {
                SetB(0, static_cast<uint8_t>(r));
            }
            Clk(5);
            return;
        }
        default: {
            const uint32_t imm = Fetch16();
            const uint32_t r = Alu16(alu, W(AW), imm);
            if (alu != 7) {
                SetW(AW, static_cast<uint16_t>(r));
            }
            Clk(6);
            return;
        }
        }
    }

    switch (op) {
    case 0x06: Push(Sg(DS1)); Clk(11); return;
    case 0x0E: Push(Sg(PS)); Clk(11); return;
    case 0x16: Push(Sg(SS)); Clk(11); return;
    case 0x1E: Push(Sg(DS0)); Clk(11); return;
    case 0x07: SetSg(DS1, Pop()); m_s.shadow = 1; Clk(13); return;
    case 0x17: SetSg(SS, Pop()); m_s.shadow = 1; Clk(13); return;
    case 0x1F: SetSg(DS0, Pop()); m_s.shadow = 1; Clk(13); return;
    case 0x0F: ExecuteGroup0F(); return;

    case 0x27: // DAA
    case 0x2F: { // DAS
        // (as the hardware does it: both decisions are made on the AL, AF and CF the instruction began with)
        const bool sub = op == 0x2F;
        uint32_t al = B(0);
        const bool low = m_s.af || (al & 0xF) > 9;
        const bool high = m_s.cf || al > (m_s.af ? 0x9Fu : 0x99u);
        // (the flags are those of the two steps, an add or subtract of 6 and then of 60h, with O kept from the first)
        uint32_t r = Alu8(sub ? 5 : 0, al, low ? 6 : 0);
        if (high) {
            const uint8_t overflow = m_s.of;
            r = Alu8(sub ? 5 : 0, r, 0x60);
            m_s.of |= overflow;
        }
        m_s.af = low;
        m_s.cf = high;
        SetB(0, static_cast<uint8_t>(r));
        Clk(9);
        return;
    }
    case 0x37: // AAA
    case 0x3F: { // AAS
        const bool sub = op == 0x3F;
        const bool adjust = m_s.af || (B(0) & 0xF) > 9;
        if (adjust) {
            SetB(4, static_cast<uint8_t>(B(4) + (sub ? -1 : 1)));
        }
        // (the flags are those of the add or subtract of 6, S, Z and P of the whole byte before it is masked)
        const uint32_t r = Alu8(sub ? 5 : 0, B(0), adjust ? 6 : 0);
        m_s.af = m_s.cf = adjust;
        SetB(0, static_cast<uint8_t>(r & 0x0F));
        Clk(17);
        return;
    }

    case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: case 0x45: case 0x46: case 0x47:
    case 0x48: case 0x49: case 0x4A: case 0x4B: case 0x4C: case 0x4D: case 0x4E: case 0x4F: {
        const int r = op & 7;
        const bool inc = op < 0x48;
        const uint32_t v = W(r);
        const uint32_t res = inc ? v + 1 : v - 1;
        m_s.of = inc ? (v == 0x7FFF) : (v == 0x8000);
        m_s.af = ((res ^ v ^ 1) & 0x10) != 0;
        SetSzp16(res);
        SetW(r, static_cast<uint16_t>(res));
        Clk(2);
        return;
    }
    case 0x50: case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: case 0x57:
        // (PUSH SP pushes the value it has after the push, as on the 8086)
        if ((op & 7) == SP) {
            SetW(SP, static_cast<uint16_t>(W(SP) - 2));
            Wr16S(static_cast<uint32_t>(Sg(SS)) << 4, W(SP), W(SP));
        } else {
            Push(W(op & 7));
        }
        Clk(10);
        return;
    case 0x58: case 0x59: case 0x5A: case 0x5B: case 0x5C: case 0x5D: case 0x5E: case 0x5F:
        SetW(op & 7, Pop());
        Clk(12);
        return;

    case 0x60: { // PUSHA
        const uint16_t sp = W(SP);
        Push(W(AW));
        Push(W(CW));
        Push(W(DW));
        Push(W(BW));
        Push(sp);
        Push(W(BP));
        Push(W(IX));
        Push(W(IY));
        Clk(82);
        return;
    }
    case 0x61: // POPA
        SetW(IY, Pop());
        SetW(IX, Pop());
        SetW(BP, Pop());
        Pop();
        SetW(BW, Pop());
        SetW(DW, Pop());
        SetW(CW, Pop());
        SetW(AW, Pop());
        Clk(82);
        return;
    case 0x62: { // BOUND
        const Rm m = DecodeRm();
        const int16_t low = static_cast<int16_t>(GetRm16(m));
        const int16_t high = static_cast<int16_t>(m.isReg ? low : GetRmNext16(m));
        const int16_t v = static_cast<int16_t>(W(m.reg));
        if (v < low || v > high) {
            Interrupt(kVecBound);
        }
        Clk(29);
        return;
    }
    case 0x68: Push(Fetch16()); Clk(14); return;
    case 0x69:
    case 0x6B: {
        const Rm m = DecodeRm();
        const int32_t a = static_cast<int16_t>(GetRm16(m));
        const int32_t b = (op == 0x69) ? static_cast<int16_t>(Fetch16()) : static_cast<int8_t>(Fetch8());
        const int32_t r = a * b;
        SetW(m.reg, static_cast<uint16_t>(r));
        Alu16(0, static_cast<uint16_t>(r), static_cast<uint16_t>(r)); // (S, Z, A and P are those of the low half doubled)
        m_s.cf = m_s.of = (r != static_cast<int16_t>(r));
        Clk(op == 0x69 ? (m.isReg ? 40 : 47) : (m.isReg ? 39 : 46));
        return;
    }
    case 0x6A: Push(static_cast<uint16_t>(static_cast<int16_t>(static_cast<int8_t>(Fetch8())))); Clk(13); return;
    case 0x6C: case 0x6D: case 0x6E: case 0x6F:
    case 0xA4: case 0xA5: case 0xA6: case 0xA7: case 0xAA: case 0xAB: case 0xAC: case 0xAD: case 0xAE: case 0xAF:
        StringOp(op, repKind, m_segOverride);
        return;

    case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x76: case 0x77:
    case 0x78: case 0x79: case 0x7A: case 0x7B: case 0x7C: case 0x7D: case 0x7E: case 0x7F: {
        const int8_t d = static_cast<int8_t>(Fetch8());
        if (Condition(op & 0xF)) {
            m_s.ip = static_cast<uint16_t>(m_s.ip + d);
            Clk(15);
        } else {
            Clk(8);
        }
        return;
    }

    case 0x80: case 0x81: case 0x82: case 0x83: Group80(op); return;
    case 0x84: {
        const Rm m = DecodeRm();
        Alu8(4, GetRm8(m), B(m.reg));
        Clk(m.isReg ? 4 : 11);
        return;
    }
    case 0x85: {
        const Rm m = DecodeRm();
        Alu16(4, GetRm16(m), W(m.reg));
        Clk(m.isReg ? 4 : 13);
        return;
    }
    case 0x86: {
        const Rm m = DecodeRm();
        const uint8_t a = GetRm8(m), b = B(m.reg);
        SetB(m.reg, a);
        PutRm8(m, b);
        Clk(m.isReg ? 3 : 13);
        return;
    }
    case 0x87: {
        const Rm m = DecodeRm();
        const uint16_t a = GetRm16(m), b = W(m.reg);
        SetW(m.reg, a);
        PutRm16(m, b);
        Clk(m.isReg ? 3 : 17);
        return;
    }
    case 0x88: {
        const Rm m = DecodeRm();
        PutRm8(m, B(m.reg));
        Clk(m.isReg ? 2 : 7);
        return;
    }
    case 0x89: {
        const Rm m = DecodeRm();
        PutRm16(m, W(m.reg));
        Clk(m.isReg ? 2 : 9);
        return;
    }
    case 0x8A: {
        const Rm m = DecodeRm();
        SetB(m.reg, GetRm8(m));
        Clk(m.isReg ? 2 : 9);
        return;
    }
    case 0x8B: {
        const Rm m = DecodeRm();
        SetW(m.reg, GetRm16(m));
        Clk(m.isReg ? 2 : 11);
        return;
    }
    case 0x8C: { // MOV r/m, sreg (only the low two bits of the register field count)
        const Rm m = DecodeRm();
        // the segment register numbers: ES 0, CS 1, SS 2, DS 3 (the V25's SegReg order is DS1, PS, SS, DS0)
        PutRm16(m, Sg(m.reg & 3));
        Clk(m.isReg ? 3 : 10);
        return;
    }
    case 0x8D: { // LEA
        const Rm m = DecodeRm();
        if (!m.isReg) {
            SetW(m.reg, m.off);
        }
        Clk(5);
        return;
    }
    case 0x8E: { // MOV sreg, r/m
        const Rm m = DecodeRm();
        const uint16_t v = GetRm16(m);
        SetSg(m.reg & 3, v);
        m_s.shadow = 1;
        Clk(m.isReg ? 4 : 13);
        return;
    }
    case 0x8F: { // POP r/m (the address is worked out after the pop)
        const uint16_t v = Pop();
        const Rm m = DecodeRm();
        PutRm16(m, v);
        Clk(19);
        return;
    }
    case 0x90: Clk(4); return;
    case 0x91: case 0x92: case 0x93: case 0x94: case 0x95: case 0x96: case 0x97: {
        const uint16_t t = W(op & 7);
        SetW(op & 7, W(AW));
        SetW(AW, t);
        Clk(4);
        return;
    }
    case 0x98: SetB(4, (B(0) & 0x80) ? 0xFF : 0); Clk(3); return;
    case 0x99: SetW(DW, (B(4) & 0x80) ? 0xFFFF : 0); Clk(8); return;
    case 0x9A: {
        const uint16_t off = Fetch16();
        const uint16_t seg = Fetch16();
        Push(Sg(PS));
        Push(m_s.ip);
        m_s.ip = off;
        SetSg(PS, seg);
        Clk(38);
        return;
    }
    case 0x9B: Clk(5); return; // WAIT: the POLL pin is not wired
    case 0x9C: Push(Psw()); Clk(10); return;
    case 0x9D: {
        ExpandFlags(Pop());
        if (m_s.ie) {
            m_s.shadow = 1;
        }
        Clk(14);
        return;
    }
    case 0x9E: {
        const uint8_t ah = B(4);
        m_s.cf = ah & 1;
        m_s.pf = (ah >> 2) & 1;
        m_s.af = (ah >> 4) & 1;
        m_s.zf = (ah >> 6) & 1;
        m_s.sf = (ah >> 7) & 1;
        Clk(3);
        return;
    }
    case 0x9F: SetB(4, static_cast<uint8_t>(Psw() & 0xFF)); Clk(2); return;
    case 0xA0: SetB(0, Rd8(Lin(DS0, Fetch16()))); Clk(9); return;
    case 0xA1: SetW(AW, Rd16S(Lin(DS0, 0), Fetch16())); Clk(11); return;
    case 0xA2: Wr8(Lin(DS0, Fetch16()), B(0)); Clk(7); return;
    case 0xA3: Wr16S(Lin(DS0, 0), Fetch16(), W(AW)); Clk(9); return;
    case 0xA8: Alu8(4, B(0), Fetch8()); Clk(5); return;
    case 0xA9: Alu16(4, W(AW), Fetch16()); Clk(6); return;
    case 0xB0: case 0xB1: case 0xB2: case 0xB3: case 0xB4: case 0xB5: case 0xB6: case 0xB7:
        SetB(op & 7, Fetch8());
        Clk(5);
        return;
    case 0xB8: case 0xB9: case 0xBA: case 0xBB: case 0xBC: case 0xBD: case 0xBE: case 0xBF:
        SetW(op & 7, Fetch16());
        Clk(6);
        return;

    case 0xC0: case 0xC1: case 0xD0: case 0xD1: case 0xD2: case 0xD3: {
        const bool word = op & 1;
        const Rm m = DecodeRm();
        const uint32_t v = word ? GetRm16(m) : GetRm8(m);
        unsigned count;
        bool one = false;
        if (op < 0xD0) {
            count = Fetch8();
        } else if (op < 0xD2) {
            count = 1;
            one = true;
        } else {
            count = B(1);
        }
        // the counts: MAME's V25 column for the form, plus a clock for each bit a shift moves (rotates by more than
        // one bit cost two a bit)
        if (op < 0xD0) {
            Clk(m.isReg ? 9 : (word ? 20 : 16));
        } else if (op < 0xD2) {
            Clk(m.isReg ? 8 : (word ? 21 : 17));
        } else {
            Clk(m.isReg ? 11 : (word ? 24 : 20));
        }
        if (m.reg >= 4) {
            Clk(count);
        } else if (!one) {
            Clk(2 * count);
        }
        if (count) {
            const uint32_t r = ShiftRotate(m.reg, v, count, word, one);
            if (word) {
                PutRm16(m, static_cast<uint16_t>(r));
            } else {
                PutRm8(m, static_cast<uint8_t>(r));
            }
        }
        return;
    }
    case 0xC2: {
        const uint16_t n = Fetch16();
        m_s.ip = Pop();
        SetW(SP, static_cast<uint16_t>(W(SP) + n));
        Clk(20);
        return;
    }
    case 0xC3: m_s.ip = Pop(); Clk(20); return;
    case 0xC4: // LES
    case 0xC5: { // LDS
        const Rm m = DecodeRm();
        if (!m.isReg) {
            const uint16_t off = GetRm16(m);
            const uint16_t seg = GetRmNext16(m);
            SetW(m.reg, off);
            SetSg(op == 0xC4 ? DS1 : DS0, seg);
        }
        Clk(22);
        return;
    }
    case 0xC6: {
        const Rm m = DecodeRm();
        const uint8_t v = Fetch8();
        PutRm8(m, v);
        Clk(m.isReg ? 5 : 8);
        return;
    }
    case 0xC7: {
        const Rm m = DecodeRm();
        const uint16_t v = Fetch16();
        PutRm16(m, v);
        Clk(m.isReg ? 6 : 8);
        return;
    }
    case 0xC8: { // ENTER
        const uint16_t size = Fetch16();
        const unsigned level = Fetch8();
        Clk(27);
        Push(W(BP));
        const uint16_t frame = W(SP);
        uint16_t bp = W(BP);
        if (level) {
            for (unsigned i = 1; i < level; i++) {
                bp = static_cast<uint16_t>(bp - 2);
                Push(Rd16S(static_cast<uint32_t>(Sg(SS)) << 4, bp));
                Clk(19);
            }
            Push(frame);
        }
        SetW(BP, frame);
        SetW(SP, static_cast<uint16_t>(W(SP) - size));
        return;
    }
    case 0xC9:
        SetW(SP, W(BP));
        SetW(BP, Pop());
        Clk(12);
        return;
    case 0xCA: {
        const uint16_t n = Fetch16();
        m_s.ip = Pop();
        SetSg(PS, Pop());
        SetW(SP, static_cast<uint16_t>(W(SP) + n));
        Clk(30);
        return;
    }
    case 0xCB:
        m_s.ip = Pop();
        SetSg(PS, Pop());
        Clk(29);
        return;
    case 0xCC: Interrupt(3); Clk(55); return;
    case 0xCD: Interrupt(Fetch8()); Clk(56); return;
    case 0xCE:
        if (m_s.of) {
            Interrupt(kVecBrkv);
            Clk(55);
        } else {
            Clk(3);
        }
        return;
    case 0xCF: // IRET (the in-service bit is cleared by FINT, not by this)
        m_s.ip = Pop();
        SetSg(PS, Pop());
        ExpandFlags(Pop());
        Clk(45);
        return;

    case 0xD4: { // AAM: the operand is the divisor
        // (a base of 0 does not trap: AH gets FFh and AL stays)
        const uint8_t base = Fetch8();
        const uint8_t al = B(0);
        SetB(4, base ? al / base : 0xFF);
        if (base) {
            SetB(0, al % base);
        }
        SetSzp8(B(0));
        m_s.cf = m_s.af = m_s.of = 0;
        Clk(19);
        return;
    }
    case 0xD5: { // AAD: the operand is not used; the multiplier is always ten
        Fetch8();
        const uint32_t v = Alu8(0, B(0), static_cast<uint8_t>(B(4) * 10));
        SetB(0, static_cast<uint8_t>(v));
        SetB(4, 0);
        Clk(20);
        return;
    }
    case 0xD6: // (the V20 takes this for XLAT)
    case 0xD7: SetB(0, Rd8(Lin(DS0, static_cast<uint16_t>(W(BW) + B(0))))); Clk(10); return;
    case 0x63: // BRKN on the chips with the table: a vector called in the native mode
        if (m_opTable) {
            Interrupt(Fetch8());
            m_s.md = 1;
            Clk(56);
            return;
        }
        [[fallthrough]];
    case 0xD8: case 0xD9: case 0xDA: case 0xDB: case 0xDC: case 0xDD: case 0xDE: case 0xDF:
    case 0x66: case 0x67: { // coprocessor escapes (and the undefined 63): the operand is read and nothing else happens
        const Rm m = DecodeRm();
        if (!m.isReg) {
            Rd8(m.addr);
        }
        Clk(2);
        return;
    }

    case 0xE0: case 0xE1: case 0xE2: case 0xE3: {
        const int8_t d = static_cast<int8_t>(Fetch8());
        bool take;
        if (op == 0xE3) {
            take = W(CW) == 0;
        } else {
            SetW(CW, static_cast<uint16_t>(W(CW) - 1));
            take = W(CW) != 0;
            if (op == 0xE0) {
                take = take && !m_s.zf;
            } else if (op == 0xE1) {
                take = take && m_s.zf;
            }
        }
        if (take) {
            m_s.ip = static_cast<uint16_t>(m_s.ip + d);
            Clk(op == 0xE3 ? 15 : 17);
        } else {
            Clk(8);
        }
        return;
    }
    case 0xE4: SetB(0, m_bus.In8(Fetch8())); Clk(14); return;
    case 0xE5: {
        const uint8_t port = Fetch8();
        const uint8_t lo = m_bus.In8(port);
        SetW(AW, static_cast<uint16_t>(lo | (m_bus.In8(static_cast<uint16_t>(port + 1)) << 8)));
        Clk(16);
        return;
    }
    case 0xE6: m_bus.Out8(Fetch8(), B(0)); Clk(10); return;
    case 0xE7: {
        const uint8_t port = Fetch8();
        m_bus.Out8(port, B(0));
        m_bus.Out8(static_cast<uint16_t>(port + 1), B(4));
        Clk(10);
        return;
    }
    case 0xE8: {
        const uint16_t d = Fetch16();
        Push(m_s.ip);
        m_s.ip = static_cast<uint16_t>(m_s.ip + d);
        Clk(22);
        return;
    }
    case 0xE9: {
        const uint16_t d = Fetch16();
        m_s.ip = static_cast<uint16_t>(m_s.ip + d);
        Clk(12);
        return;
    }
    case 0xEA: {
        const uint16_t off = Fetch16();
        const uint16_t seg = Fetch16();
        m_s.ip = off;
        SetSg(PS, seg);
        Clk(15);
        return;
    }
    case 0xEB: {
        const int8_t d = static_cast<int8_t>(Fetch8());
        m_s.ip = static_cast<uint16_t>(m_s.ip + d);
        Clk(12);
        return;
    }
    case 0xEC: SetB(0, m_bus.In8(W(DW))); Clk(13); return;
    case 0xED: {
        const uint16_t port = W(DW);
        const uint8_t lo = m_bus.In8(port);
        SetW(AW, static_cast<uint16_t>(lo | (m_bus.In8(static_cast<uint16_t>(port + 1)) << 8)));
        Clk(15);
        return;
    }
    case 0xEE: m_bus.Out8(W(DW), B(0)); Clk(9); return;
    case 0xEF: {
        const uint16_t port = W(DW);
        m_bus.Out8(port, B(0));
        m_bus.Out8(static_cast<uint16_t>(port + 1), B(4));
        Clk(9);
        return;
    }
    case 0xF1: // BRKS: a vector called in the secure mode (the chips with the table; nothing on the others)
        if (m_opTable) {
            Interrupt(Fetch8());
            m_s.md = 0;
            Clk(56);
        } else {
            Clk(2);
        }
        return;
    case 0xF4: m_s.halted = 1; Clk(2); return;
    case 0xF5: m_s.cf = !m_s.cf; Clk(2); return;
    case 0xF6: GroupF6(false); return;
    case 0xF7: GroupF6(true); return;
    case 0xF8: m_s.cf = 0; Clk(2); return;
    case 0xF9: m_s.cf = 1; Clk(2); return;
    case 0xFA: m_s.ie = 0; Clk(4); return;
    case 0xFB: m_s.ie = 1; m_s.shadow = 1; Clk(12); return;
    case 0xFC: m_s.df = 0; Clk(2); return;
    case 0xFD: m_s.df = 1; Clk(2); return;
    case 0xFE: GroupFE(); return;
    case 0xFF: GroupFF(); return;
    default: Clk(10); return;
    }
}

// ---- running ------------------------------------------------------------------------------------------------------

unsigned V25::Step() {
    const uint64_t start = cycles;
    Catchup();
    if (m_s.halted) {
        WakeCheck();
    }
    if (m_s.halted) {
        // asleep: time passes, up to the next change in the peripherals (STOP: nothing changes)
        uint64_t to = cycles + 64;
        if (m_s.halted == 1) {
            const uint64_t next = NextEvent();
            if (next > cycles && next < to) {
                to = next;
            }
        }
        const uint64_t delta = to - cycles;
        clocks += delta * static_cast<uint64_t>(m_s.pck);
        cycles = to;
        if (m_s.halted == 2) {
            // the oscillator is stopped: the timers do not count
            if (m_s.t0End) m_s.t0End += delta;
            if (m_s.t0bEnd) m_s.t0bEnd += delta;
            if (m_s.t1End) m_s.t1End += delta;
            m_s.t0Start += delta;
            m_s.t1Start += delta;
            m_s.tbEnd += delta;
        }
        return static_cast<unsigned>(cycles - start);
    }
    if (TakeInterrupt()) {
        return static_cast<unsigned>(cycles - start);
    }
    if (m_s.shadow) {
        m_s.shadow--;
    }
    const bool trap = m_s.tf;
    m_s.prevIp = m_s.ip;
    m_irqStop = false;
    Execute();
    m_segOverride = -1;
    if (trap && m_s.tf && !m_irqStop) {
        Interrupt(kVecTrap);
        Clk(56);
    }
    return static_cast<unsigned>(cycles - start);
}

void V25::RunTo(uint64_t until) {
    while (cycles < until) {
        if (m_s.halted) {
            Catchup();
            WakeCheck();
            if (m_s.halted) {
                uint64_t to = until;
                if (m_s.halted == 1) {
                    const uint64_t next = NextEvent();
                    if (next > cycles && next < to) {
                        to = next;
                    }
                } else {
                    // stopped: nothing runs until an NMI or INTP, which only the host can raise
                    const uint64_t delta = to - cycles;
                    if (m_s.t0End) m_s.t0End += delta;
                    if (m_s.t0bEnd) m_s.t0bEnd += delta;
                    if (m_s.t1End) m_s.t1End += delta;
                    m_s.t0Start += delta;
                    m_s.t1Start += delta;
                    m_s.tbEnd += delta;
                }
                clocks += (to - cycles) * static_cast<uint64_t>(m_s.pck);
                cycles = to;
                continue;
            }
        }
        Step();
    }
}

void V25::Serialize(Archive &ar) {
    ar.Mark(0x56323520); // "V25 "
    ar.Pod(m_s);
    ar.Pod(cycles);
    ar.Pod(clocks);
}

void V25::RunToClock(uint64_t until) {
    // (in CPU clocks, a whole one at least each time: the divider may change on the way)
    while (clocks < until) {
        const uint64_t pck = static_cast<uint64_t>(m_s.pck);
        RunTo(cycles + std::max<uint64_t>(1, (until - clocks + pck - 1) / pck));
    }
}

} // namespace spelunk
