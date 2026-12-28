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
#include "v25_core.h"

#include <algorithm>

#include "../runtime/native_v25.h"
#include "../runtime/state.h"

#include <cstring>

namespace spelunk {

namespace {
    // The vectors of the on-chip interrupt sources
    constexpr unsigned kVecTrap = 1, kVecNmi = 2;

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

uint8_t V25::ReadMem8(uint32_t address) {
    return Rd8(address);
}
void V25::WriteMem8(uint32_t address, uint8_t value) {
    Wr8(address, value);
}

// ---- interrupts ---------------------------------------------------------------------------------------------------

// A vectored interrupt: flags, PS and IP are pushed and the vector's PS:IP loaded
void V25::Interrupt(unsigned vector) {
    m_budget = 0;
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
    m_budget = 0;
    const uint16_t psw = Psw();
    m_s.tf = m_s.ie = 0;
    m_s.md = StartMode();
    m_s.rb = bank & 7;
    SetBank16(m_s.rb, 0x04, psw);
    SetBank16(m_s.rb, 0x06, m_s.ip);
    m_s.ip = Bank16(m_s.rb, 0x02);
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
    m_budget = 0; // (it may have to do with the interrupts or the timers)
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
            m_budget = 0;
            return;
        }
    } while (true);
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

    FetchLive f;
    ExecuteOp<-1>(f, op, repKind);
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

// Halted: time passes, up to `until` or the next change in the peripherals. False if it was not, or no longer is
bool V25::Asleep(uint64_t until) {
    if (!m_s.halted) {
        return false;
    }
    Catchup();
    WakeCheck();
    if (!m_s.halted) {
        return false;
    }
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
    return true;
}

void V25::RunTo(uint64_t until) {
    if (program) {
        program->Run(*this, until);
        return;
    }
    while (cycles < until) {
        if (!Asleep(until)) {
            Step();
        }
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
