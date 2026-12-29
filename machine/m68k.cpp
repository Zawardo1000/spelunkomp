// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp; from cps2recomp: https://github.com/tmcleroy/cps2recomp

#include "m68k_execute.h"

#include "../runtime/native68k.h"
#include "../runtime/state.h"

#include <bit>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <tuple>
#include <algorithm>
#include <utility>

namespace spelunk {

void M68K::Reset(bool hard) {
    if (hard) {
        for (int i = 0; i < 8; i++) {
            d[i] = a[i] = 0;
        }
        m_interruptLevel = 0;
        m_irqFrom = 0;
    }
    m_lastTail = 4;
    a[7] = ReadProgram(0, 2); // (the reset vector is read as program)
    otherSP = 0;
    pc = ReadProgram(4, 2);
    flagC = flagV = flagZ = flagN = flagX = false;
    supervisor = true;
    trace = false;
    interruptMask = 7;
    stopped = false;
    depth = 0;
    vectorBase = cacheControl = 0;
}

// --- memory ---

uint32_t M68K::Read(uint32_t address, unsigned size) {
    accessInto = 4u * ((fetchedWords ? fetchedWords - 1 : 0) + m_readCycles + m_writeCycles);
    m_readCycles += size == 2 ? 2 : 1;
    DataWait(address, false);
    if (size == 2) {
        accessInto += 4;
        DataWait(address + 2, false);
    }
#ifdef SPELUNK_CHECK68K
    if (check::side) {
        return native::CheckRead(*this, address, size);
    }
#endif
    if (is020 && size && (address & 1)) [[unlikely]] { // (a word or long at an odd address, in two or three goes)
        uint32_t value = 0;
        for (uint32_t i = 0; i < kBytes[size]; i++) {
            value = (value << 8) | bus.Read8((address + i) & 0xFFFFFF);
        }
        return value;
    }
    switch (size) {
    case 0: return bus.Read8(address & 0xFFFFFF);
    case 1: return bus.Read16(address & 0xFFFFFE);
    default: {
        const uint32_t high = bus.Read16(address & 0xFFFFFE);
        return (high << 16) | bus.Read16((address + 2) & 0xFFFFFE);
    }
    }
}
void M68K::Write(uint32_t address, unsigned size, uint32_t value) {
    accessInto = 4u * ((fetchedWords ? fetchedWords - 1 : 0) + m_readCycles + m_writeCycles);
    // (an instruction that reads its operand and writes it back, ADDQ to memory and the like, fetches the next word
    // between the two: its write comes 4 cycles later. A MOVE writes straight after its read)
    if (m_readCycles && !m_moving) {
        accessInto += 4;
    }
    m_writeCycles += size == 2 ? 2 : 1;
    DataWait(address, true);
    if (size == 2) {
        accessInto += 4;
        DataWait(address + 2, true);
    }
    if (is020 && size && (address & 1)) [[unlikely]] {
        for (uint32_t i = 0; i < kBytes[size]; i++) {
            Write(address + i, 0, value >> ((kBytes[size] - 1 - i) * 8));
        }
        return;
    }
#ifdef SPELUNK_CHECK68K
    if (check::side) {
        native::CheckWrite(*this, address, size, value);
        return;
    }
    if (check::noting) {
        check::Note(address, size, value);
    }
#endif
    if (noteWrites && (address & 0xFFFFFF) - ramBase < ramSize) [[unlikely]] {
        for (uint32_t at = address & 0xFFFFFE, end = (address & 0xFFFFFF) + kBytes[size]; at < end; at += 2) {
            const uint32_t i = (at - ramBase) & (ramSize - 1);
            notedWrites.push_back({at, static_cast<uint16_t>((ram[i] << 8) | ram[i + 1])});
        }
    }
    if (cycleTrace && traceWrites) { // (measurement: the writes too, with the time at the instruction's start)
        fprintf(cycleTrace, "W %06X %llu\n", address & 0xFFFFFF, static_cast<unsigned long long>(cycles));
    }
    if ((address & 0xFFFFFF) + kBytes[size] > watchLow && (address & 0xFFFFFF) <= watchHigh) {
        // (SPELUNK_WATCH_REPORTS=N for more: the board's memory test alone can take the first 2,000)
        static int reports = getenv("SPELUNK_WATCH_REPORTS") ? atoi(getenv("SPELUNK_WATCH_REPORTS")) : 2000;
        if (reports > 0) {
            reports--;
            fprintf(stderr, "watch: %06X writes %0*X to %06X (cycle %llu)\n", instruction, static_cast<int>(kBytes[size] * 2),
                    value & kMask[size], address & 0xFFFFFF, static_cast<unsigned long long>(cycles));
        }
    }
    switch (size) {
    case 0: bus.Write8(address & 0xFFFFFF, static_cast<uint8_t>(value)); break;
    case 1: bus.Write16(address & 0xFFFFFE, static_cast<uint16_t>(value)); break;
    default:
        bus.Write16(address & 0xFFFFFE, static_cast<uint16_t>(value >> 16));
        bus.Write16((address + 2) & 0xFFFFFE, static_cast<uint16_t>(value));
        break;
    }
}
uint32_t M68K::ReadProgram(uint32_t address, unsigned size) {
    m_readCycles += size == 2 ? 2 : 1;
    BusWait(address);
    if (size == 2) {
        BusWait(address + 2);
    }
    if (is020 && size && (address & 1)) [[unlikely]] {
        uint32_t value = 0;
        for (uint32_t i = 0; i < kBytes[size]; i++) {
            const uint16_t word = bus.Fetch16((address + i) & 0xFFFFFE);
            value = (value << 8) | (((address + i) & 1) ? (word & 0xFF) : (word >> 8));
        }
        return value;
    }
    switch (size) {
    case 0: {
        const uint16_t word = bus.Fetch16(address & 0xFFFFFE);
        return (address & 1) ? (word & 0xFF) : (word >> 8);
    }
    case 1: return bus.Fetch16(address & 0xFFFFFE);
    default: {
        const uint32_t high = bus.Fetch16(address & 0xFFFFFE);
        return (high << 16) | bus.Fetch16((address + 2) & 0xFFFFFE);
    }
    }
}
uint16_t M68K::Fetch() {
    BusWait(pc); // (a word of the instruction)
    fetchedWords++;
    const uint16_t word = bus.Fetch16(pc & 0xFFFFFE);
    pc += 2;
    return word;
}
uint32_t M68K::Fetch32() {
    const uint32_t high = Fetch();
    return (high << 16) | Fetch();
}
void M68K::Push16(uint16_t value) {
    a[7] -= 2;
    Write(a[7], 1, value);
}
uint16_t M68K::Pop16() {
    const uint16_t value = static_cast<uint16_t>(Read(a[7], 1));
    a[7] += 2;
    return value;
}

// --- exceptions ---

void M68K::Exception(unsigned vector, uint32_t returnAddress, int level) {
    const uint16_t before = SR();
    if (!supervisor) {
        std::swap(a[7], otherSP);
        supervisor = true;
    }
    trace = false;
    if (level >= 0) {
        interruptMask = static_cast<uint8_t>(level);
    }
    if (is020) {
        // (its frames say what they are: format 2, with the instruction's address, for the traps an instruction's own
        // work makes; format 0 for the rest)
        const bool longer = vector >= 5 && vector <= 7;
        if (longer) {
            Push32(instruction);
        }
        Push16(static_cast<uint16_t>((longer ? 0x2000 : 0) | (vector * 4)));
        m_exceptionTime = kException020;
    }
    Push32(returnAddress);
    Push16(before);
    pc = Read(vectorBase + vector * 4, 2);
    m_jumped = true;
}

void M68K::Illegal(uint16_t op, uint32_t address) {
    static unsigned reports = 8;
    // (lines 1010 and 1111 are a game's own exceptions, not a mistake: Battle Garegga's calls)
    if (reports && (op >> 12) != 0xA && (op >> 12) != 0xF) {
        reports--;
        fprintf(stderr, "68000: instruction %04X at %06X is not one this interpreter runs\n", op, address);
        if (keepHistory) {
            fprintf(stderr, "68000: the places before it:");
            for (unsigned n = 0; n < 64; n++) {
                fprintf(stderr, " %06X", history[(historyAt + n) & 63]);
            }
            fprintf(stderr, "\n");
        }
    }
    Exception((op >> 12) == 0xA ? 10 : (op >> 12) == 0xF ? 11 : 4, address, -1);
    m_cycles += 34;
}

// What an RTE takes off the stack: the PC, and the status register given back (the 68EC020's frame, whole)
uint16_t M68K::PopFrame() {
    const uint16_t sr = Pop16();
    pc = Pop32();
    if (is020 && (Pop16() >> 12) == 2) {
        a[7] += 4;
    }
    return sr;
}

// An instruction only the supervisor may run, met in user mode: the privilege violation, with the instruction's
// own address stacked (MC68000UM 6.3.7). False in supervisor mode, where it runs
bool M68K::Privileged(uint32_t address) {
    if (supervisor) {
        return false;
    }
    Exception(8, address, -1);
    m_cycles += 34;
    return true;
}

std::vector<uint8_t> M68K::RamAt(uint64_t at) const {
    std::vector<uint8_t> out(ram, ram + ramSize);
    if (!(notedStart < at && notedEnd > at) || notedWrites.empty()) {
        return out;
    }
    // Each word written is a bus cycle of 4 near the instruction's end: after its last prefetch, or (a MOVE, a MOVEM)
    // before it. A long's words: a MOVE's and a MOVEM's high one first, the rest low first (a MOVEM to -(An) too, its
    // registers going down; fx68k). A word is in RAM 3 cycles into its cycle
    const uint16_t op = notedOp;
    const bool movem = (op & 0xFB80) == 0x4880;
    const bool before = ((op >> 12) >= 1 && (op >> 12) <= 3 && ((op >> 6) & 7) != 4) || movem;
    const bool highFirst = before && !(movem && ((op >> 3) & 7) == 4);
    const size_t n = notedWrites.size();
    std::vector<NotedWrite> order(notedWrites);
    if (!highFirst) {
        // (a long written as low word, then high: swap each pair the interpreter noted high first)
        for (size_t i = 0; i + 1 < n; i++) {
            if (order[i + 1].address == order[i].address + 2) {
                std::swap(order[i], order[i + 1]);
                i++;
            }
        }
    }
    const uint64_t last = notedEnd - (before ? 4 : 0); // (where the last write's cycle ends)
    for (size_t k = n; k-- > 0;) { // (last to first: a word written twice gets back what it had first)
        const uint64_t start = last - 4 * (n - k);
        if (start + 3 > at) {
            const uint32_t i = (order[k].address - ramBase) & (ramSize - 1);
            out[i] = static_cast<uint8_t>(order[k].before >> 8);
            out[i + 1] = static_cast<uint8_t>(order[k].before);
        }
    }
    return out;
}

// What a DIVU or DIVS takes (without its operand's time), by its operands: the 68000 divides a bit at a time, and
// each step's time depends on what it finds. 140 and 158 are the most (the times the port had charged). The
// rules are Jorge Cwik's (2005), measured on the 68000 and the same in fx68k's microcode.
uint32_t M68K::DivideTime(uint32_t dividend, uint16_t divisor, bool isSigned) {
    if (!isSigned) {
        if ((dividend >> 16) >= divisor) {
            return 10; // (the quotient would not fit)
        }
        unsigned cycles = 38;
        const uint32_t high = static_cast<uint32_t>(divisor) << 16;
        for (int n = 0; n < 15; n++) {
            const bool carry = dividend & 0x80000000u;
            dividend <<= 1;
            if (carry) {
                dividend -= high;
            } else {
                cycles += 2;
                if (dividend >= high) {
                    dividend -= high;
                    cycles--;
                }
            }
        }
        return cycles * 2;
    }
    const int32_t sDividend = static_cast<int32_t>(dividend);
    const int16_t sDivisor = static_cast<int16_t>(divisor);
    unsigned cycles = sDividend < 0 ? 7 : 6;
    const uint32_t magnitude = sDividend < 0 ? 0u - dividend : dividend;
    const uint32_t divisorMagnitude = static_cast<uint32_t>(sDivisor < 0 ? -sDivisor : sDivisor);
    if ((magnitude >> 16) >= divisorMagnitude) {
        return (cycles + 2) * 2; // (the quotient would not fit)
    }
    uint32_t quotient = magnitude / divisorMagnitude;
    cycles += 55;
    if (sDivisor >= 0) {
        cycles += sDividend >= 0 ? -1 : 1;
    }
    for (int n = 0; n < 15; n++) {
        if (!(quotient & 0x8000)) {
            cycles++;
        }
        quotient <<= 1;
    }
    return cycles * 2;
}

// Takes the interrupt on the lines if the mask lets it, and the last instruction's last prefetch saw it
bool M68K::TakeInterrupt() {
    if ((m_interruptLevel == 7 || m_interruptLevel > interruptMask) && (stopped || cycles >= m_irqFrom + m_lastTail)) {
        m_lastTail = 4; // (the exception ends with two prefetches)
        stopped = false;
        const uint8_t level = m_interruptLevel;
        Exception(24 + level, pc, level); // (the board asks for the autovector)
        bus.InterruptAck(level);
        // (with the board's bus waits: the acknowledge cycle, and the two words fetched at the handler)
        cycles += busWait * 3;
        waitsCounted += busWait * 3;
        return true;
    }
    return false;
}

uint32_t M68K::Step() {
    if (TakeInterrupt()) {
        return InterruptTime();
    }
    if (stopped) {
        return 4;
    }
    m_cycles = 0;
    ExecuteOne();
    return m_cycles;
}

void M68K::Interpret(uint32_t address) {
    pc = address;
    m_cycles = 0;
    ExecuteOne();
    cycles += m_cycles;
}

M68K::Operand M68K::Locate(unsigned mode, unsigned reg, unsigned size) {
    BusWords code;
    return Locate(code, mode, reg, size);
}

void M68K::Execute(uint16_t op) {
    BusWords code;
    ExecuteFrom(code, op);
}

void M68K::Serialize(Archive &ar) {
    ar.Mark(0x4D36384B);
    ar.Pod(d);
    ar.Pod(a);
    ar.Pod(otherSP);
    ar.Pod(pc);
    ar.Pod(flagC);
    ar.Pod(flagV);
    ar.Pod(flagZ);
    ar.Pod(flagN);
    ar.Pod(flagX);
    ar.Pod(supervisor);
    ar.Pod(trace);
    ar.Pod(interruptMask);
    ar.Pod(stopped);
    ar.Pod(m_interruptLevel);
    ar.Pod(m_irqFrom);
    ar.Pod(m_lastTail);
    ar.Pod(cycles);
    if (is020) {
        ar.Pod(vectorBase);
        ar.Pod(cacheControl);
        ar.Pod(cacheAddress);
        ar.Pod(sourceCode);
        ar.Pod(destinationCode);
    }
    if (!ar.Saving()) {
        writeTime = readTime = 0; // (an instruction's of the time gone back from, which may be after `cycles` now)
    }
}

} // namespace spelunk
