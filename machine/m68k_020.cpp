// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// What the 68EC020 (Psikyo's first boards: machine/psikyo.h) has over the 68000 the interpreter was written for
// (machine/m68k.cpp, M68K::is020): its own instructions, the scaled and memory-indirect operands, the exceptions'
// longer stack frames, and its times.
//
// Behaviour and times are from the MC68020 User's Manual (MC68020UM: section 8's "cache case" tables, which take the
// instruction to be in the CPU's 256-byte cache and memory to answer with no wait). The instruction cache's misses,
// the overlap of one instruction's end with the next one's start and the board's memory waits are not modelled.
// Every time is fixed by the instruction's own words, but for a branch's (taken or not): the translator
// (tools/m68k/m68k020.py) has the same tables and writes them as constants.
#include "m68k_execute.h"

#include <bit>
#include <cstdint>

namespace spelunk {

namespace {
    // An operand's time by mode (mode 7 by register after): its value fetched; its address only worked out; a jump's
    constexpr uint8_t kFetch[12] = {0, 0, 4, 4, 5, 5, 7, 4, 4, 5, 7, 2};
    constexpr uint8_t kAddress[12] = {0, 0, 2, 2, 2, 2, 4, 2, 4, 2, 4, 0};
    constexpr uint8_t kJump[12] = {0, 0, 2, 0, 0, 4, 6, 2, 2, 4, 6, 0};
    // A MOVE's destination, with the MOVE itself
    constexpr uint8_t kMoveTo[12] = {2, 2, 4, 4, 5, 5, 7, 4, 6, 0, 0, 0};
    // A bit field's instruction by kind: of a register; of memory
    constexpr uint8_t kField[8] = {6, 8, 12, 8, 12, 18, 12, 10};
    constexpr uint8_t kFieldMemory[8] = {11, 13, 16, 13, 16, 24, 16, 14};
    unsigned Index(unsigned mode, unsigned reg) {
        return mode < 7 ? mode : reg < 5 ? 7 + reg : 11;
    }
} // namespace

// The address an index's extension word makes, with `base` the address register or PC it goes from. The brief form has
// a scale here; the full form a displacement of up to 32 bits and an address read from memory on the way
uint32_t M68K::Indexed020(uint32_t base, uint16_t ext, bool &memory) {
    uint32_t index = (ext & 0x8000) ? a[(ext >> 12) & 7] : d[(ext >> 12) & 7];
    if (!(ext & 0x0800)) {
        index = static_cast<uint32_t>(static_cast<int16_t>(index));
    }
    index <<= (ext >> 9) & 3;
    if (!(ext & 0x0100)) {
        return base + static_cast<int8_t>(ext) + index;
    }
    if (ext & 0x0080) {
        base = 0;
        memory = true;
    }
    if (ext & 0x0040) {
        index = 0;
    }
    switch ((ext >> 4) & 3) {
    case 2:
        base += static_cast<uint32_t>(static_cast<int16_t>(Fetch()));
        m_indexTime += 2;
        break;
    case 3:
        base += Fetch32();
        m_indexTime += 6;
        break;
    default: break;
    }
    const unsigned indirect = ext & 7;
    if (!indirect) {
        return base + index;
    }
    memory = true;
    const bool after = (indirect & 4) && !(ext & 0x0040); // (the index added to what was read, not before)
    uint32_t outer = 0;
    m_indexTime += 5;
    if ((indirect & 3) == 2) {
        outer = static_cast<uint32_t>(static_cast<int16_t>(Fetch()));
        m_indexTime += 2;
    } else if ((indirect & 3) == 3) {
        outer = Fetch32();
        m_indexTime += 2;
    }
    return after ? Read(base, 2) + index + outer : Read(base + index, 2) + outer;
}

// The time of an instruction the 68000 has too, from its word (and the index words it had: m_indexTime)
uint32_t M68K::Time020(uint16_t op) const {
    const unsigned mode = (op >> 3) & 7, reg = op & 7, size = (op >> 6) & 3, at = Index(mode, reg);
    const bool isRegister = mode < 2;
    auto fetch = [&](unsigned sz) { return static_cast<uint32_t>(at == 11 && sz == 2 ? 4 : kFetch[at]) + m_indexTime; };
    auto address = [&]() { return kAddress[at] + m_indexTime; };
    auto jump = [&]() { return kJump[at] + m_indexTime; };
    switch (op >> 12) {
    case 0x0:
        if ((op & 0x0138) == 0x0108) {
            return op & 0x0080 ? (op & 0x0040 ? 17 : 11) : (op & 0x0040 ? 18 : 12); // MOVEP
        }
        if ((op & 0x013F) == 0x003C && size < 2) {
            return 12; // to CCR, SR
        }
        if ((op & 0x0100) || (op & 0x0E00) == 0x0800) {
            return 4 + (isRegister ? 0 : fetch(0)); // a bit
        }
        return (isRegister ? 2 : ((op & 0x0E00) == 0x0C00 ? 2 : 4) + fetch(size)) + (size == 2 ? 2 : 0);
    case 0x1: return fetch(0) + kMoveTo[Index((op >> 6) & 7, (op >> 9) & 7)];
    case 0x2: return fetch(2) + kMoveTo[Index((op >> 6) & 7, (op >> 9) & 7)];
    case 0x3: return fetch(1) + kMoveTo[Index((op >> 6) & 7, (op >> 9) & 7)];
    case 0x4:
        switch (op) {
        case 0x4E70: return 518;
        case 0x4E71: return 2;
        case 0x4E72: return 8;
        case 0x4E73: return 20;
        case 0x4E75: return 10;
        case 0x4E76: return 4;
        case 0x4E77: return 14;
        default: break;
        }
        if ((op & 0xFFF0) == 0x4E40) {
            return 0; // TRAP: the exception's own time
        }
        if ((op & 0xFFF8) == 0x4E50) {
            return 5;
        }
        if ((op & 0xFFF8) == 0x4E58) {
            return 6;
        }
        if ((op & 0xFFF0) == 0x4E60) {
            return 2;
        }
        if ((op & 0xFF80) == 0x4E80) {
            return jump() + (op & 0x0040 ? 4 : 5);
        }
        if ((op & 0xF1C0) == 0x41C0) {
            return 2 + address();
        }
        if ((op & 0xF1C0) == 0x4180) {
            return 8 + fetch(1);
        }
        switch (op & 0xFF00) {
        case 0x4000:
        case 0x4200:
        case 0x4400:
        case 0x4600:
            if (size == 3) {
                return (op & 0xFF00) == 0x4000 ? (isRegister ? 8 : 8 + address()) : (op & 0xFF00) == 0x4400 ? 4 + fetch(1) : 8 + fetch(1);
            }
            return isRegister ? 2 : (op & 0xFF00) == 0x4200 ? 4 + address() : 4 + fetch(size);
        case 0x4800:
            if (size == 0) {
                return isRegister ? 6 : 6 + fetch(0);
            }
            if (size == 1) {
                return isRegister ? 4 : 5 + address();
            }
            if (mode == 0) {
                return 4; // EXT
            }
            return 4 + 3 * m_listed + address();
        case 0x4C00: return 8 + 4 * m_listed + address();
        case 0x4A00:
            if (size == 3) {
                return isRegister ? 4 : 12 + address();
            }
            return 2 + fetch(size);
        default: return 4;
        }
    case 0x5:
        if (size == 3) {
            if (mode == 1) {
                return Condition((op >> 8) & 15) || (d[reg] & 0xFFFF) != 0xFFFF ? 6 : 10;
            }
            return isRegister ? 4 : 6 + address();
        }
        return isRegister ? 2 : 4 + fetch(size);
    case 0x6:
        if (((op >> 8) & 15) == 1) {
            return 7;
        }
        return Condition((op >> 8) & 15) || !(op & 0xFF) || (op & 0xFF) == 0xFF ? 6 : 4;
    case 0x7: return 2;
    case 0x8:
    case 0xC:
        if (size == 3) {
            return ((op >> 12) == 0xC ? 27 : (op & 0x0100) ? 56 : 44) + fetch(1);
        }
        if ((op & 0x01F0) == 0x0100) {
            return op & 8 ? 16 : 4; // ABCD, SBCD
        }
        if ((op >> 12) == 0xC && (op & 0x0100) && isRegister) {
            return 2; // EXG
        }
        return (op & 0x0100 ? 4 : 2) + fetch(size);
    case 0x9:
    case 0xD:
        if (size == 3) {
            return 2 + fetch(op & 0x0100 ? 2 : 1);
        }
        if ((op & 0x0130) == 0x0100) {
            return op & 8 ? 12 : 2; // ADDX, SUBX
        }
        return (op & 0x0100 ? 4 : 2) + fetch(size);
    case 0xB:
        if (size == 3) {
            return 4 + fetch(op & 0x0100 ? 2 : 1);
        }
        if (!(op & 0x0100)) {
            return 2 + fetch(size);
        }
        return mode == 1 ? 9 : isRegister ? 2 : 4 + fetch(size); // CMPM, EOR
    case 0xE: {
        if (size == 3) {
            static constexpr uint8_t kMemory[8] = {5, 6, 5, 5, 5, 5, 7, 7}; // asr asl lsr lsl roxr roxl ror rol
            return kMemory[((op >> 8) & 7)] + fetch(1);
        }
        const unsigned kind = (op >> 3) & 3;
        if (kind == 1) {
            return op & 0x0020 ? 6 : 4; // LSL, LSR
        }
        return kind == 2 ? 12 : kind == 3 ? 8 : (op & 0x0100) ? 8 : 6; // ROX, RO, ASL, ASR
    }
    default: return 0; // (lines 1010 and 1111: the exception's own time)
    }
}

// The instructions the 68000 has not, and those it does otherwise. False: not one of them (Execute does it)
bool M68K::Execute020(uint16_t op) {
    using Kind = Operand::Kind;
    const uint32_t at = pc - 2;
    const unsigned mode = (op >> 3) & 7, reg = op & 7, index = Index(mode, reg);
    instruction = at;
    auto set64 = [&](uint64_t value) {
        flagN = value >> 63;
        flagZ = value == 0;
        flagV = flagC = false;
    };
    switch (op >> 12) {
    case 0x0:
        if ((op & 0x0F00) == 0x0E00 || (op & 0x09C0) == 0x08C0 || (op & 0x09C0) == 0x00C0) {
            // MOVES, CAS, CAS2, CHK2, CMP2, CALLM, RTM: no game met uses them (08C0 is BSET #n too: not these)
            if ((op & 0x0FC0) == 0x08C0) {
                return false;
            }
            Illegal(op, at);
            return true;
        }
        return false;
    case 0x4:
        if (op == 0x4E7A || op == 0x4E7B) { // MOVEC
            if (Privileged(at)) {
                return true;
            }
            const uint16_t ext = Fetch();
            uint32_t &r = (ext & 0x8000) ? a[(ext >> 12) & 7] : d[(ext >> 12) & 7];
            uint32_t *control = nullptr;
            switch (ext & 0x0FFF) {
            case 0x000: control = &sourceCode; break;
            case 0x001: control = &destinationCode; break;
            case 0x002: control = &cacheControl; break;
            case 0x800: control = &otherSP; break;
            case 0x801: control = &vectorBase; break;
            case 0x802: control = &cacheAddress; break;
            case 0x804: control = &a[7]; break; // (the interrupt stack: the master one is not modelled)
            default: Illegal(op, at); return true;
            }
            if (op & 1) {
                // (the cache control register keeps two bits, enable and freeze; the two clears do their work at once)
                *control = control == &cacheControl ? r & 3 : control == &sourceCode || control == &destinationCode ? r & 7 : r;
                m_cycles += 12;
            } else {
                r = *control;
                m_cycles += 6;
            }
            return true;
        }
        if (op == 0x4E74) { // RTD
            const int16_t drop = static_cast<int16_t>(Fetch());
            pc = Pop32();
            a[7] += drop;
            m_cycles += 10;
            m_jumped = true;
            return true;
        }
        if ((op & 0xFFF8) == 0x4808) { // LINK.L
            Push32(a[reg]);
            a[reg] = a[7];
            a[7] += Fetch32();
            m_cycles += 6;
            return true;
        }
        if ((op & 0xFFF8) == 0x49C0) { // EXTB.L
            d[reg] = static_cast<uint32_t>(static_cast<int8_t>(d[reg]));
            Logic(d[reg], 2);
            m_cycles += 4;
            return true;
        }
        if ((op & 0xFFC0) == 0x42C0) { // MOVE from CCR
            Store(Locate(mode, reg, 1), 1, SR() & 0x1F);
            m_cycles += 4 + kAddress[index] + m_indexTime;
            return true;
        }
        if ((op & 0xFFC0) == 0x40C0) { // MOVE from SR: the supervisor's alone here
            return Privileged(at);
        }
        if ((op & 0xF1C0) == 0x4100) { // CHK.L
            const int32_t bound = static_cast<int32_t>(Load(Locate(mode, reg, 2), 2));
            const int32_t value = static_cast<int32_t>(d[(op >> 9) & 7]);
            m_cycles += 8 + kFetch[index] + m_indexTime;
            flagN = value < 0;
            if (value < 0 || value > bound) {
                Exception(6, pc, -1);
            }
            return true;
        }
        if ((op & 0xFFC0) == 0x4C00) { // MULU.L, MULS.L: 32 bits of the product or all 64
            const uint16_t ext = Fetch();
            const uint32_t source = Load(Locate(mode, reg, 2), 2);
            uint32_t &low = d[(ext >> 12) & 7];
            const uint64_t product = (ext & 0x0800) ? static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(low)) * static_cast<int32_t>(source))
                                                    : static_cast<uint64_t>(low) * source;
            if (ext & 0x0400) {
                d[ext & 7] = static_cast<uint32_t>(product >> 32);
                low = static_cast<uint32_t>(product);
                set64(product);
            } else {
                low = static_cast<uint32_t>(product);
                Logic(low, 2);
                flagV = (ext & 0x0800) ? static_cast<int64_t>(product) != static_cast<int32_t>(low) : (product >> 32) != 0;
            }
            m_cycles += 43 + (index == 11 ? 4 : kFetch[index]) + m_indexTime;
            return true;
        }
        if ((op & 0xFFC0) == 0x4C40) { // DIVU.L, DIVS.L: of 32 bits or of 64
            const uint16_t ext = Fetch();
            const uint32_t divisor = Load(Locate(mode, reg, 2), 2);
            uint32_t &q = d[(ext >> 12) & 7], &r = d[ext & 7];
            const bool isSigned = ext & 0x0800, wide = ext & 0x0400;
            m_cycles += (isSigned ? 90 : 78) + (index == 11 ? 4 : kFetch[index]) + m_indexTime;
            if (!divisor) {
                Exception(5, pc, -1);
                return true;
            }
            uint64_t quotient, remainder;
            flagC = flagV = false;
            if (isSigned) {
                // (worked out on magnitudes: the most negative number by -1 must not trap the host)
                const uint64_t dividend = wide ? (static_cast<uint64_t>(r) << 32) | q : static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(q)));
                const bool below = dividend >> 63, divisorBelow = divisor >> 31;
                const uint64_t magnitude = below ? 0 - dividend : dividend;
                const uint32_t by = divisorBelow ? 0u - divisor : divisor;
                const uint64_t whole = magnitude / by, rest = magnitude % by;
                flagV = whole > (below != divisorBelow ? 0x80000000ull : 0x7FFFFFFFull);
                quotient = below != divisorBelow ? 0 - whole : whole;
                remainder = below ? 0 - rest : rest;
            } else {
                const uint64_t dividend = wide ? (static_cast<uint64_t>(r) << 32) | q : q;
                quotient = dividend / divisor;
                remainder = dividend % divisor;
                flagV = quotient >> 32;
            }
            if (!flagV) {
                r = static_cast<uint32_t>(remainder); // (the same register for both: the quotient)
                q = static_cast<uint32_t>(quotient);
                flagN = q >> 31;
                flagZ = q == 0;
            }
            return true;
        }
        if ((op & 0xFFB8) == 0x48A0) { // MOVEM to -(An): with An itself in the list, what it has after one step down
            const uint16_t list = Fetch();
            const unsigned sz = op & 0x0040 ? 2 : 1;
            uint32_t address = a[reg];
            for (int i = 0; i < 16; i++) {
                if (list & (1u << i)) {
                    address -= kBytes[sz];
                    const unsigned r = 15 - i;
                    Write(address, sz, r < 8 ? d[r] : r == 8 + reg ? a[reg] - kBytes[sz] : a[r - 8]);
                }
            }
            a[reg] = address;
            m_cycles += 4 + 3 * static_cast<uint32_t>(std::popcount(list)) + kAddress[4];
            return true;
        }
        return false;
    case 0x5:
        if ((op & 0x00F8) == 0x00F8 && reg >= 2 && reg <= 4) { // TRAPcc, with an operand it passes over or none
            if (reg < 4) {
                Fetch();
                if (reg == 3) {
                    Fetch();
                }
            }
            m_cycles += reg == 4 ? 4 : reg == 2 ? 6 : 8;
            if (Condition((op >> 8) & 15)) {
                Exception(7, pc, -1);
            }
            return true;
        }
        return false;
    case 0x6:
        if ((op & 0xFF) == 0xFF) { // Bcc.L, BRA.L, BSR.L
            const uint32_t base = pc;
            const uint32_t displacement = Fetch32();
            const unsigned cc = (op >> 8) & 15;
            m_cycles += Time020(op);
            if (cc == 1) {
                Push32(pc);
                pc = base + displacement;
            } else if (Condition(cc)) {
                pc = base + displacement;
            }
            return true;
        }
        return false;
    case 0x8:
        if ((op & 0x01F0) == 0x0140 || (op & 0x01F0) == 0x0180) { // PACK, UNPK
            const bool memory = op & 8, pack = (op & 0x01F0) == 0x0140;
            const uint16_t adjust = Fetch();
            const unsigned to = (op >> 9) & 7;
            const uint32_t value = memory ? Load(Locate(4, reg, pack ? 1 : 0), pack ? 1 : 0) : d[reg];
            const uint32_t result = pack ? (((value + adjust) >> 4) & 0xF0) | ((value + adjust) & 0x0F)
                                         : ((((value << 4) & 0x0F00) | (value & 0x0F)) + adjust) & 0xFFFF;
            Store(memory ? Locate(4, to, pack ? 0 : 1) : Operand{Kind::Data, to}, pack ? 0 : 1, result);
            m_cycles += memory ? 13 : pack ? 6 : 8;
            return true;
        }
        return false;
    case 0xE:
        if ((op & 0x08C0) == 0x08C0) {
            BitField(op);
            return true;
        }
        return false;
    default: return false;
    }
}

// BFTST, BFEXTU, BFCHG, BFEXTS, BFCLR, BFFFO, BFSET, BFINS: 1 to 32 bits from any bit of memory or (turning round) of
// a data register
void M68K::BitField(uint16_t op) {
    const unsigned kind = (op >> 8) & 7, mode = (op >> 3) & 7, reg = op & 7;
    const uint32_t at = pc - 2;
    if (mode == 1 || mode == 3 || mode == 4 || (mode == 7 && reg > 3)) {
        Illegal(op, at);
        return;
    }
    const uint16_t ext = Fetch();
    int32_t offset = (ext & 0x0800) ? static_cast<int32_t>(d[(ext >> 6) & 7]) : (ext >> 6) & 31;
    const unsigned width = ((((ext & 0x0020) ? d[ext & 7] : ext) - 1) & 31) + 1;
    uint32_t &r = d[(ext >> 12) & 7];
    const uint32_t ones = width == 32 ? 0xFFFFFFFF : (1u << width) - 1;
    // (the field as a number, and what goes back in its place)
    uint32_t field = 0, address = 0;
    uint64_t window = 0;
    unsigned bytes = 0, shift = 0;
    if (mode == 0) {
        const unsigned first = static_cast<uint32_t>(offset) & 31;
        field = (std::rotl(d[reg], static_cast<int>(first)) >> (32 - width)) & ones;
        m_cycles += kField[kind];
    } else {
        address = Locate(mode, reg, 0).at + static_cast<uint32_t>(offset >> 3);
        const unsigned first = static_cast<uint32_t>(offset) & 7;
        bytes = (first + width + 7) / 8;
        for (unsigned i = 0; i < bytes; i++) {
            window = (window << 8) | Read(address + i, 0);
        }
        shift = bytes * 8 - first - width;
        field = static_cast<uint32_t>(window >> shift) & ones;
        m_cycles += kFieldMemory[kind] + (bytes == 5 ? (kind == 0 ? 4 : kind == 5 ? 4 : kind == 1 || kind == 3 ? 5 : kind == 7 ? 6 : 8) : 0) +
                    kAddress[Index(mode, reg)] + m_indexTime;
    }
    uint32_t result = field;
    uint32_t flags = field; // (BFINS: the flags are of what goes in)
    switch (kind) {
    case 1: r = field; break;
    case 2: result = ~field & ones; break;
    case 3: r = static_cast<uint32_t>(static_cast<int32_t>(field << (32 - width)) >> (32 - width)); break;
    case 4: result = 0; break;
    case 5: r = static_cast<uint32_t>(offset) + (field ? static_cast<uint32_t>(std::countl_zero(field << (32 - width))) : width); break;
    case 6: result = ones; break;
    case 7: result = flags = r & ones; break;
    default: break;
    }
    flagN = (flags >> (width - 1)) & 1;
    flagZ = flags == 0;
    flagV = flagC = false;
    if (kind == 2 || kind == 4 || kind == 6 || kind == 7) {
        if (mode == 0) {
            const int turn = static_cast<int>(static_cast<uint32_t>(offset) & 31);
            const uint32_t turned = std::rotl(d[reg], turn), top = ones << (32 - width);
            d[reg] = std::rotr((turned & ~top) | (result << (32 - width)), turn);
        } else {
            window = (window & ~(static_cast<uint64_t>(ones) << shift)) | (static_cast<uint64_t>(result) << shift);
            for (unsigned i = 0; i < bytes; i++) {
                Write(address + i, 0, static_cast<uint8_t>(window >> ((bytes - 1 - i) * 8)));
            }
        }
    }
}

} // namespace spelunk
