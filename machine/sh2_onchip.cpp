// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp; the peripherals are the author's SH7604's from satrecomp:
// https://github.com/tmcleroy/satrecomp
//
// The SH-2 build of the CPU core (SPELUNK_SH2: Psikyo's SH-2 boards): what the SH-2 does its own way. Power on, the way
// into an exception (SR and the return address pushed, the handler's address read from the vector table at VBR), and
// the SH7604's on-chip peripherals the games use: the interrupt controller, the free-running timer, the divider and the
// DMA controller (a channel copies its whole block at once), at 0xFFFFFE00 up; the bus state controller's, the cache's
// and the watchdog's registers kept as written. The cache's data array (0xC0000000 up) is 4 KB of RAM.
#ifdef SPELUNK_SH2

#include "sh3.h"

#include <cstdio>
#include <cstring>
#include <cstdlib>

namespace spelunk {

namespace {
    enum Source : uint8 { kNone, kExternal, kDivider, kDma0, kDma1, kCapture, kCompare, kOverflow };
} // namespace

// Power on: interrupts masked, PC and the stack pointer from the first two entries of the vector table
void SH3::Reset() {
    R.fill(0);
    bank.fill(0);
    sr = 0;
    T = 0;
    GBR = VBR = PR = MACH = MACL = 0;
    sh2 = Sh2OnChip{};
    sh2Timing = Sh2Timing{};
    SetSR(kSrImask);
    sleeping = false;
    irqLines = 0;
    eventAt = ~0ull;
    // (none yet when the CPU is made: the board resets it again once it is attached)
    if (bus) {
        PC = Read32(0x00000000u);
        R[15] = Read32(0x00000004u);
        sh2Timing.Jump(PC, cycles);
    }
    RecalcInterrupts();
}

void SH3::RecalcInterrupts() {
    uint32 level = 0, vector = 0, source = kNone;
    auto consider = [&](bool active, uint32 itsLevel, uint32 itsVector, uint32 itsSource) {
        if (active && itsLevel > level) {
            level = itsLevel;
            vector = itsVector;
            source = itsSource;
        }
    };
    // (an IRL level from the board, auto-vectored: 64 + level / 2)
    consider(sh2.externalLevel != 0, sh2.externalLevel, 64 + sh2.externalLevel / 2, kExternal);
    consider((sh2.DVCR & 3) == 3, sh2.IPRA >> 12, sh2.VCRDIV & 0x7F, kDivider);
    consider((sh2.dma[0].control & 6) == 6, (sh2.IPRA >> 8) & 15, sh2.VCRDMA[0] & 0x7F, kDma0);
    consider((sh2.dma[1].control & 6) == 6, (sh2.IPRA >> 8) & 15, sh2.VCRDMA[1] & 0x7F, kDma1);
    const uint32 timerLevel = (sh2.IPRB >> 8) & 15;
    const uint8 timerFlags = sh2.FTCSR & sh2.TIER;
    consider(timerFlags & 0x80, timerLevel, (sh2.VCRC >> 8) & 0x7F, kCapture);
    consider(timerFlags & 0x0C, timerLevel, sh2.VCRC & 0x7F, kCompare);
    consider(timerFlags & 0x02, timerLevel, (sh2.VCRD >> 8) & 0x7F, kOverflow);
    pendingLevel = level;
    pendingCode = vector;
    sh2.pendingVector = static_cast<uint8>(vector);
    sh2.pendingSource = static_cast<uint8>(source);
    interruptReady = level > ((sr & kSrImask) >> 4);
}

void SH3::TakeInterrupt() {
    const uint32 level = pendingLevel;
    // (its own three accesses are charged here: no instruction makes them)
    const bool timed = timing;
    timing = false;
    if (timed) {
        PollForget();
        cycles += sh2Timing.Interrupt(PC, cycles, [this](uint32 p) { return Sh2Code(p); });
    }
    const auto access = [&](uint32 a, bool write) { cycles += timed ? sh2Timing.Data(a, 4, write) : 0; };
    R[15] -= 4;
    access(R[15], true);
    Write32(R[15], GetSR());
    R[15] -= 4;
    access(R[15], true);
    Write32(R[15], PC);
    const uint32 vector = VBR + sh2.pendingVector * 4u;
    if (sh2.pendingSource == kExternal && sh2.onExternalAck) {
        sh2.onExternalAck(sh2.onExternalAckContext, level);
    }
    SetSR((GetSR() & ~kSrImask) | ((level > 15 ? 15 : level) << 4));
    access(vector, false);
    PC = Read32(vector);
    sleeping = false;
    cycles += 9;
    if (timed) {
        sh2Timing.Jump(PC, cycles);
    }
    timing = timed;
    if (getenv("SPELUNK_TRACE_IRQ")) [[unlikely]] {
        fprintf(stderr, "sh2: interrupt level %u vector %u -> %08X\n", level, sh2.pendingVector, PC);
    }
}

// TRAPA (code 0x160: the vector is the instruction's immediate), an illegal instruction (0x180: vector 4) or one in a
// delay slot (0x1A0: vector 6)
void SH3::TakeException(uint32 code, uint32 returnPc) {
    uint32 vector = 4;
    if (code == 0x160) {
        vector = Fetch(PC) & 0xFF;
    } else if (code == 0x1A0) {
        vector = 6;
    }
    R[15] -= 4;
    Write32(R[15], GetSR());
    R[15] -= 4;
    Write32(R[15], returnPc);
    PC = Read32(VBR + vector * 4);
}

// ---------------------------------------------------------------------------------------------------------
// The free-running timer: counts up every 8, 32 or 128 cycles; compare matches and overflow set flags

void SH3::Sh2SyncTimer() {
    if (cycles <= sh2.synced) {
        return;
    }
    static constexpr unsigned kShift[4] = {3, 5, 7, 3};
    const unsigned shift = kShift[sh2.TCR & 3];
    sh2.partial += cycles - sh2.synced;
    sh2.synced = cycles;
    const uint64 ticks = sh2.partial >> shift;
    sh2.partial &= (1ull << shift) - 1;
    if (!ticks) {
        return;
    }
    const uint64 before = sh2.FRC, after = before + ticks;
    uint8 flags = 0;
    auto hit = [&](uint32 target) {
        return (before < target && after >= target) || (after >= 0x10000ull + target);
    };
    if (hit(sh2.OCRA)) {
        flags |= 0x08;
    }
    if (hit(sh2.OCRB)) {
        flags |= 0x04;
    }
    if (after > 0xFFFF) {
        flags |= 0x02;
    }
    sh2.FRC = static_cast<uint16>(after);
    if ((flags & 0x08) && (sh2.FTCSR & 0x01)) {
        const uint64 matchAt = (before < sh2.OCRA && after >= sh2.OCRA) ? sh2.OCRA : (0x10000ull + sh2.OCRA);
        sh2.FRC = static_cast<uint16>(after - matchAt); // (cleared at the compare match)
    }
    sh2.FTCSR |= flags;
}

void SH3::SyncTimers() {
    Sh2SyncTimer();
}

// (the cycle of the timer's next flag that would interrupt: none unless one is enabled)
uint64 SH3::NextTimerEvent() const {
    if (!(sh2.TIER & 0x0E)) {
        return UINT64_MAX;
    }
    static constexpr unsigned kShift[4] = {3, 5, 7, 3};
    const unsigned shift = kShift[sh2.TCR & 3];
    uint64 ticks = UINT64_MAX;
    auto upTo = [&](uint32 value) {
        const uint64 need = value > sh2.FRC ? value - sh2.FRC : 0x10000u - sh2.FRC + value;
        ticks = std::min(ticks, need);
    };
    if ((sh2.TIER & 0x08) && !(sh2.FTCSR & 0x08)) {
        upTo(sh2.OCRA);
    }
    if ((sh2.TIER & 0x04) && !(sh2.FTCSR & 0x04)) {
        upTo(sh2.OCRB);
    }
    if ((sh2.TIER & 0x02) && !(sh2.FTCSR & 0x02)) {
        upTo(0x10000u);
    }
    if (ticks == UINT64_MAX) {
        return UINT64_MAX;
    }
    const uint64 need = (ticks << shift) - std::min<uint64>(sh2.partial, ticks << shift);
    return sh2.synced + need;
}

// ---------------------------------------------------------------------------------------------------------
// Memory outside main RAM: the cache's arrays and the on-chip registers by the top three address bits, the rest the
// board's (the cache-through mirror the same)

uint32 SH3::ReadSlow(uint32 a, unsigned size) {
    switch (a >> 29) {
    case 6: { // (the cache's data array)
        uint32 v = 0;
        for (unsigned i = 0; i < size; i++) {
            v = (v << 8) | sh2.cacheData[(a + i) & 0xFFF];
        }
        return v;
    }
    case 7:
        if (a >= 0xFFFFFE00u) {
            return ReadRegister(a, size);
        }
        return 0;
    case 2: case 3: case 4: case 5:
        return 0; // (the associative purge and the address array)
    default:
        return bus->Read(a & 0x1FFFFFFFu, size);
    }
}

void SH3::WriteSlow(uint32 a, uint32 v, unsigned size) {
    switch (a >> 29) {
    case 6:
        for (unsigned i = 0; i < size; i++) {
            sh2.cacheData[(a + i) & 0xFFF] = static_cast<uint8>(v >> ((size - 1 - i) * 8));
        }
        return;
    case 7:
        if (a >= 0xFFFFFE00u) {
            WriteRegister(a, v, size);
        }
        return;
    case 2: case 3: case 4: case 5:
        return;
    default:
        bus->Write(a & 0x1FFFFFFFu, v, size);
        return;
    }
}

// ---------------------------------------------------------------------------------------------------------
// On-chip registers (0xFFFFFE00-0xFFFFFFFF)

uint32 SH3::ReadRegister(uint32 address, unsigned size) {
    address &= 0x1FF;
    if (address < 0x100) {
        if (size > 1) { // (the registers down here are bytes, or words read a byte at a time)
            uint32 value = 0;
            for (unsigned i = 0; i < size; i++) {
                value = (value << 8) | ReadRegister(0xFFFFFE00u + address + i, 1);
            }
            return value;
        }
        switch (address) {
        case 0x10: return sh2.TIER;
        case 0x11: Sh2SyncTimer(); return sh2.FTCSR;
        case 0x12: Sh2SyncTimer(); sh2.latch = static_cast<uint8>(sh2.FRC); return sh2.FRC >> 8;
        case 0x13: return sh2.latch;
        case 0x14: return ((sh2.TOCR & 0x10) ? sh2.OCRB : sh2.OCRA) >> 8;
        case 0x15: return ((sh2.TOCR & 0x10) ? sh2.OCRB : sh2.OCRA) & 0xFF;
        case 0x16: return sh2.TCR;
        case 0x17: return sh2.TOCR;
        case 0x18: sh2.latch = static_cast<uint8>(sh2.FICR); return sh2.FICR >> 8;
        case 0x19: return sh2.latch;
        case 0x60: return sh2.IPRB >> 8;
        case 0x61: return sh2.IPRB & 0xFF;
        case 0x62: return sh2.VCRA >> 8;
        case 0x63: return sh2.VCRA & 0xFF;
        case 0x64: return sh2.VCRB >> 8;
        case 0x65: return sh2.VCRB & 0xFF;
        case 0x66: return sh2.VCRC >> 8;
        case 0x67: return sh2.VCRC & 0xFF;
        case 0x68: return sh2.VCRD >> 8;
        case 0x69: return sh2.VCRD & 0xFF;
        case 0x71: return sh2.dma[0].request;
        case 0x72: return sh2.dma[1].request;
        case 0x80: return sh2.WTCSR;
        case 0x81: return sh2.WTCNT;
        case 0x83: return sh2.RSTCSR;
        case 0x92: return sh2.CCR;
        case 0xE0: return sh2.ICR >> 8;
        case 0xE1: return sh2.ICR & 0xFF;
        case 0xE2: return sh2.IPRA >> 8;
        case 0xE3: return sh2.IPRA & 0xFF;
        case 0xE4: return sh2.VCRWDT >> 8;
        case 0xE5: return sh2.VCRWDT & 0xFF;
        default:
            if (getenv("SPELUNK_TRACE_ONCHIP")) {
                fprintf(stderr, "sh2: on-chip read %03X (pc %08X)\n", address, PC);
            }
            return 0;
        }
    }
    uint32 value = 0;
    switch (address & 0x1FC) {
    case 0x100: case 0x120: value = sh2.DVSR; break;
    case 0x104: case 0x124: value = sh2.DVDNT; break;
    case 0x108: case 0x128: value = sh2.DVCR; break;
    case 0x10C: case 0x12C: value = sh2.VCRDIV; break;
    case 0x110: case 0x130: value = sh2.DVDNTH; break;
    case 0x114: case 0x134: value = sh2.DVDNTL; break;
    case 0x118: case 0x138: value = sh2.DVDNTUH; break;
    case 0x11C: case 0x13C: value = sh2.DVDNTUL; break;
    case 0x180: case 0x190: value = sh2.dma[(address >> 4) & 1].source; break;
    case 0x184: case 0x194: value = sh2.dma[(address >> 4) & 1].target; break;
    case 0x188: case 0x198: value = sh2.dma[(address >> 4) & 1].count; break;
    case 0x18C: case 0x19C: value = sh2.dma[(address >> 4) & 1].control; break;
    case 0x1A0: value = sh2.VCRDMA[0]; break;
    case 0x1A8: value = sh2.VCRDMA[1]; break;
    case 0x1B0: value = sh2.DMAOR; break;
    case 0x1E0: value = sh2.BCR1; break;
    case 0x1E4: value = sh2.BCR2; break;
    case 0x1E8: value = sh2.WCR; break;
    case 0x1EC: value = sh2.MCR; break;
    case 0x1F0: value = sh2.RTCSR; break;
    case 0x1F4: value = sh2.RTCNT; break;
    case 0x1F8: value = sh2.RTCOR; break;
    default:
        if (getenv("SPELUNK_TRACE_ONCHIP")) {
            fprintf(stderr, "sh2: on-chip read %03X (pc %08X)\n", address, PC);
        }
        break;
    }
    // (a word or byte of a long word register)
    if (size == 2) {
        return (address & 2) ? (value & 0xFFFF) : (value >> 16);
    }
    if (size == 1) {
        return (value >> ((3 - (address & 3)) * 8)) & 0xFF;
    }
    return value;
}

void SH3::WriteRegister(uint32 address, uint32 value, unsigned size) {
    address &= 0x1FF;
    // (SPELUNK_TRACE_ONCHIP=all: every write, not only those to registers not modelled)
    static const bool traceAll = getenv("SPELUNK_TRACE_ONCHIP") && std::strcmp(getenv("SPELUNK_TRACE_ONCHIP"), "all") == 0;
    if (traceAll) {
        fprintf(stderr, "sh2: on-chip write %03X = %08X (%u bytes, pc %08X)\n", address, value, size, PC);
    }
    if (address < 0x100) {
        if (size > 1) {
            // (the watchdog's registers take a word with a key in its top byte: 5A the count, A5 the control)
            if (size == 2 && (address == 0x80 || address == 0x82)) {
                const uint8 key = static_cast<uint8>(value >> 8), byte = static_cast<uint8>(value);
                if (address == 0x80) {
                    if (key == 0x5A) {
                        sh2.WTCNT = byte;
                    } else if (key == 0xA5) {
                        sh2.WTCSR = byte | 0x18;
                    }
                } else {
                    sh2.RSTCSR = byte | 0x1F;
                }
                return;
            }
            for (unsigned i = 0; i < size; i++) {
                WriteRegister(0xFFFFFE00u + address + i, (value >> ((size - 1 - i) * 8)) & 0xFF, 1);
            }
            return;
        }
        const uint8 byte = static_cast<uint8>(value);
        auto high = [&](uint16 &reg) { reg = static_cast<uint16>((reg & 0x00FF) | (byte << 8)); };
        auto low = [&](uint16 &reg) { reg = static_cast<uint16>((reg & 0xFF00) | byte); };
        switch (address) {
        case 0x10: Sh2SyncTimer(); sh2.TIER = (byte & 0x8E) | 0x01; RecalcInterrupts(); break;
        case 0x11: // (flags can only be cleared)
            Sh2SyncTimer();
            sh2.FTCSR = static_cast<uint8>((sh2.FTCSR & byte & 0x8E) | (byte & 0x01));
            RecalcInterrupts();
            break;
        case 0x12: sh2.latch = byte; break;
        case 0x13: Sh2SyncTimer(); sh2.FRC = static_cast<uint16>((sh2.latch << 8) | byte); break;
        case 0x14: sh2.latch = byte; break;
        case 0x15: Sh2SyncTimer(); ((sh2.TOCR & 0x10) ? sh2.OCRB : sh2.OCRA) = static_cast<uint16>((sh2.latch << 8) | byte); break;
        case 0x16: Sh2SyncTimer(); sh2.TCR = byte & 0x83; break;
        case 0x17: sh2.TOCR = (byte & 0x13) | 0xE0; break;
        case 0x60: high(sh2.IPRB); RecalcInterrupts(); break;
        case 0x61: break;
        case 0x62: high(sh2.VCRA); break;
        case 0x63: low(sh2.VCRA); break;
        case 0x64: high(sh2.VCRB); break;
        case 0x65: low(sh2.VCRB); break;
        case 0x66: high(sh2.VCRC); break;
        case 0x67: low(sh2.VCRC); break;
        case 0x68: high(sh2.VCRD); break;
        case 0x69: break;
        case 0x71: sh2.dma[0].request = byte & 3; break;
        case 0x72: sh2.dma[1].request = byte & 3; break;
        case 0x92: sh2.CCR = byte & 0xCF; sh2Timing.SetCcr(byte); break;
        case 0xE0: high(sh2.ICR); break;
        case 0xE1: low(sh2.ICR); break;
        case 0xE2: high(sh2.IPRA); RecalcInterrupts(); break;
        case 0xE3: low(sh2.IPRA); RecalcInterrupts(); break;
        case 0xE4: high(sh2.VCRWDT); break;
        case 0xE5: low(sh2.VCRWDT); break;
        default:
            if (getenv("SPELUNK_TRACE_ONCHIP")) {
                fprintf(stderr, "sh2: on-chip write %03X = %02X (pc %08X)\n", address, byte, PC);
            }
            break;
        }
        return;
    }
    switch (address & 0x1FC) {
    case 0x100: case 0x120: sh2.DVSR = value; break;
    case 0x104: case 0x124:
        sh2.DVDNT = value;
        Sh2Divide32();
        break;
    case 0x108: case 0x128:
        sh2.DVCR = value & 3;
        RecalcInterrupts();
        break;
    case 0x10C: case 0x12C: sh2.VCRDIV = static_cast<uint16>(value); break;
    case 0x110: case 0x130: sh2.DVDNTH = value; break;
    case 0x114: case 0x134:
        sh2.DVDNTL = value;
        Sh2Divide64();
        break;
    case 0x118: case 0x138: sh2.DVDNTUH = value; break;
    case 0x11C: case 0x13C: sh2.DVDNTUL = value; break;
    case 0x180: case 0x190: sh2.dma[(address >> 4) & 1].source = value; break;
    case 0x184: case 0x194: sh2.dma[(address >> 4) & 1].target = value; break;
    case 0x188: case 0x198: sh2.dma[(address >> 4) & 1].count = value & 0xFFFFFF; break;
    case 0x18C: case 0x19C: {
        Sh2OnChip::Channel &channel = sh2.dma[(address >> 4) & 1];
        // (the "transfer ended" flag can only be cleared)
        channel.control = (value & 0xFFFD) | (channel.control & value & 2);
        Sh2RunDma((address >> 4) & 1);
        RecalcInterrupts();
        break;
    }
    case 0x1A0: sh2.VCRDMA[0] = value & 0xFF; break;
    case 0x1A8: sh2.VCRDMA[1] = value & 0xFF; break;
    case 0x1B0:
        sh2.DMAOR = (value & 0x9) | (sh2.DMAOR & value & 0x6);
        Sh2RunDma(0);
        Sh2RunDma(1);
        RecalcInterrupts();
        break;
    // (the bus state controller's: written as a long word with 0xA55A in the top half)
    case 0x1E0: sh2.BCR1 = static_cast<uint16>((sh2.BCR1 & 0x8000) | (value & 0x1FF7)); sh2Timing.bcr1 = sh2.BCR1; break;
    case 0x1E4: sh2.BCR2 = static_cast<uint16>(value & 0xFC); sh2Timing.bcr2 = sh2.BCR2; break;
    case 0x1E8: sh2.WCR = static_cast<uint16>(value); sh2Timing.wcr = sh2.WCR; break;
    case 0x1EC: sh2.MCR = static_cast<uint16>(value & 0xFEFC); sh2Timing.mcr = sh2.MCR; break;
    case 0x1F0: sh2.RTCSR = static_cast<uint16>(value & 0xF8); sh2Timing.rtcsr = sh2.RTCSR; break;
    case 0x1F4: sh2.RTCNT = static_cast<uint16>(value & 0xFF); break;
    case 0x1F8: sh2.RTCOR = static_cast<uint16>(value & 0xFF); sh2Timing.rtcor = sh2.RTCOR; break;
    default:
        if (getenv("SPELUNK_TRACE_ONCHIP")) {
            fprintf(stderr, "sh2: on-chip write %03X = %08X (pc %08X)\n", address, value, PC);
        }
        break;
    }
}

// The divider: 32 / 32 bits and 64 / 32 bits, signed, with the results the hardware gives on overflow
void SH3::Sh2Divide32() {
    const sint32 dividend = static_cast<sint32>(sh2.DVDNT);
    const sint32 divisor = static_cast<sint32>(sh2.DVSR);
    if (divisor != 0) {
        if (dividend == INT32_MIN && divisor == -1) {
            sh2.DVDNTL = sh2.DVDNT = 0x80000000u;
            sh2.DVDNTH = 0;
        } else {
            sh2.DVDNTL = sh2.DVDNT = static_cast<uint32>(dividend / divisor);
            sh2.DVDNTH = static_cast<uint32>(dividend % divisor);
        }
    } else {
        sh2.DVDNTH = static_cast<uint32>(dividend >> 29);
        if (sh2.DVCR & 2) {
            sh2.DVDNTL = sh2.DVDNT = (static_cast<uint32>(dividend) << 3) | ((~static_cast<uint32>(dividend) >> 31) & 7);
        } else {
            sh2.DVDNTL = sh2.DVDNT = dividend < 0 ? 0x80000000u : 0x7FFFFFFFu;
        }
        sh2.DVCR |= 1;
        RecalcInterrupts();
    }
    sh2.DVDNTUH = sh2.DVDNTH;
    sh2.DVDNTUL = sh2.DVDNTL;
}

void SH3::Sh2Divide64() {
    sint64 dividend = static_cast<sint64>((static_cast<uint64>(sh2.DVDNTH) << 32) | sh2.DVDNTL);
    const sint32 divisor = static_cast<sint32>(sh2.DVSR);
    bool overflow = false;
    if (divisor == 0) {
        overflow = true;
    } else if (dividend == -0x80000000ll && (divisor == 1 || divisor == -1)) {
        sh2.DVDNTH = sh2.DVDNTUH = 0;
        sh2.DVDNT = sh2.DVDNTL = sh2.DVDNTUL = 0x80000000u;
        return;
    } else if (dividend == INT64_MIN && divisor == -1) {
        overflow = true;
    } else {
        const sint64 quotient = dividend / divisor;
        const sint32 remainder = static_cast<sint32>(dividend % divisor);
        if (((quotient == INT32_MIN && divisor > 0) || (quotient == 0x80000000ll && divisor < 0)) && remainder == 0) {
            sh2.DVDNTL = sh2.DVDNT = static_cast<uint32>(quotient);
            sh2.DVDNTH = static_cast<uint32>(remainder);
        } else if (quotient <= INT32_MIN || quotient > INT32_MAX) {
            overflow = true;
        } else {
            sh2.DVDNTL = sh2.DVDNT = static_cast<uint32>(quotient);
            sh2.DVDNTH = static_cast<uint32>(remainder);
        }
    }
    if (overflow) {
        // (the hardware notices after three steps of its division, and leaves what those made)
        const sint64 original = dividend;
        bool q = dividend < 0;
        const bool m = divisor < 0;
        for (int i = 0; i < 3; i++) {
            if (q == m) {
                dividend = static_cast<sint64>(static_cast<uint64>(dividend) - (static_cast<uint64>(static_cast<sint64>(divisor)) << 32));
            } else {
                dividend = static_cast<sint64>(static_cast<uint64>(dividend) + (static_cast<uint64>(static_cast<sint64>(divisor)) << 32));
            }
            q = dividend < 0;
            dividend = static_cast<sint64>((static_cast<uint64>(dividend) << 1) | (q == m));
        }
        if (sh2.DVCR & 2) {
            sh2.DVDNTL = sh2.DVDNT = static_cast<uint32>(dividend);
        } else {
            sh2.DVDNTL = sh2.DVDNT = static_cast<sint32>((original >> 32) ^ divisor) < 0 ? 0x80000000u : 0x7FFFFFFFu;
        }
        sh2.DVDNTH = static_cast<uint32>(dividend >> 32);
        sh2.DVCR |= 1;
        RecalcInterrupts();
    }
    sh2.DVDNTUH = sh2.DVDNTH;
    sh2.DVDNTUL = sh2.DVDNTL;
}

// The DMA controller: a channel that is enabled copies its block at once
void SH3::Sh2RunDma(unsigned index) {
    Sh2OnChip::Channel &channel = sh2.dma[index];
    if (!(channel.control & 1) || (channel.control & 2) || (sh2.DMAOR & 7) != 1) {
        return;
    }
    static constexpr uint32 kUnit[4] = {1, 2, 4, 16};
    const uint32 unit = kUnit[(channel.control >> 10) & 3];
    const uint32 sourceMode = (channel.control >> 12) & 3, targetMode = (channel.control >> 14) & 3;
    auto step = [](uint32 &address, uint32 mode, uint32 by) {
        if (mode == 1) {
            address += by;
        } else if (mode == 2) {
            address -= by;
        }
    };
    uint32 count = channel.count ? channel.count : 0x1000000;
    const bool timed = timing;
    timing = false; // (the transfers are not the CPU's own accesses)
    while (count--) {
        switch (unit) {
        case 1: Write8(channel.target, Read8(channel.source)); break;
        case 2: Write16(channel.target, Read16(channel.source)); break;
        case 4: Write32(channel.target, Read32(channel.source)); break;
        default: // (16 bytes: four long words, the source counting up)
            for (int i = 0; i < 4; i++) {
                Write32(channel.target + (targetMode ? i * 4 : 0), Read32(channel.source + i * 4));
            }
            break;
        }
        step(channel.source, unit == 16 ? 1 : sourceMode, unit);
        step(channel.target, targetMode, unit);
        cycles += unit == 16 ? 8 : 2;
    }
    timing = timed;
    channel.count = 0;
    channel.control |= 2;
}

void SH3::RunDma(unsigned channel) {
    Sh2RunDma(channel & 1);
}

} // namespace spelunk

#endif // SPELUNK_SH2
