// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// The Intel 80386's instructions (machine/i386.h, the machine around them is in i386.cpp).
//
// Written from the 80386 Programmer's Reference Manual (1986; 230985-003, 1990) instruction descriptions and the
// Intel386 DX datasheet, and settled against SingleStepTests' 80386 hardware recordings (tools/i386test), which also
// say what the flags the manual calls undefined are left as.
//
// Clock counts: each instruction form's count is a plain number, the 386DX's own (not the 386EX's, which has SMM and
// a 16-bit bus), from the Programmer's Reference Manual's per-instruction clock tables (chapter 17, repeated in the
// datasheet): the "real address mode" column when CR0.PE is clear, the "protected mode" one when it is set (where the
// two differ and the form is supported), with no wait states, a cached-address-size prefix costing nothing, and the
// tables' "m" (the number of components of the instruction a jump goes to) taken as 1. The tables' ranges are taken as:
//   MUL/IMUL: 6 + m clocks with m the number of significant bits of the multiplier (at least 3), plus 3 with a
//             memory operand: byte 9-14, word 9-22, doubleword 9-38 (the multiplier is the r/m source operand, for the
//             three-operand IMUL the immediate)
//   BSF 11 + 3n, BSR 9 + 3n, n the bits scanned before the one found (every bit for a zero source)
//   REP string: start + n * per iteration: MOVS 8 + 4n, STOS 5 + 5n, LODS 5 + 6n, SCAS 5 + 8n, CMPS 5 + 9n,
//             INS 14 + 6n, OUTS 12 + 8n (an empty REP: 5), the start clocks charged with the first iteration
//   ENTER: 10 (level 0), 12 (level 1), 15 + 4 * (level - 1) beyond
// The counts are written where the instruction is, as `Clk(n)`; the form each is for is the comment beside it.
#include "i386.h"

#include <cstring>

namespace spelunk {

namespace {

constexpr uint32_t MaskOf(unsigned size) {
    return size == 1 ? 0xFFu : size == 2 ? 0xFFFFu : 0xFFFFFFFFu;
}
constexpr uint32_t SignOf(unsigned size) {
    return size == 1 ? 0x80u : size == 2 ? 0x8000u : 0x80000000u;
}
constexpr int32_t SignExtend(uint32_t v, unsigned size) {
    return size == 1 ? static_cast<int8_t>(v) : size == 2 ? static_cast<int16_t>(v) : static_cast<int32_t>(v);
}

struct ParityTable {
    uint8_t even[256];
    constexpr ParityTable()
        : even() {
        for (int i = 0; i < 256; i++) {
            int bits = 0;
            for (int b = 0; b < 8; b++) {
                bits += (i >> b) & 1;
            }
            even[i] = (bits & 1) ? 0 : 1;
        }
    }
};
constexpr ParityTable kParity;

// The significant bits of a multiplier (for the clock count of MUL/IMUL: at least 3)
unsigned SignificantBits(uint32_t v, unsigned size, bool isSigned) {
    if (isSigned && (v & SignOf(size))) {
        v = (~v) & MaskOf(size);
    }
    unsigned n = 0;
    while (v) {
        n++;
        v >>= 1;
    }
    return n < 3 ? 3 : n;
}

} // namespace

// ---- flags ----------------------------------------------------------------------------------------------------

void I386::SetSzp(uint32_t result, unsigned size) {
    result &= MaskOf(size);
    uint32_t f = m_s.eflags & ~(kSF | kZF | kPF);
    if (result == 0) {
        f |= kZF;
    }
    if (result & SignOf(size)) {
        f |= kSF;
    }
    if (kParity.even[result & 0xFF]) {
        f |= kPF;
    }
    m_s.eflags = f;
}

bool I386::Condition(int cc) const {
    const uint32_t f = m_s.eflags;
    bool r;
    switch (cc >> 1) {
    case 0:
        r = (f & kOF) != 0;
        break;
    case 1:
        r = (f & kCF) != 0;
        break;
    case 2:
        r = (f & kZF) != 0;
        break;
    case 3:
        r = (f & (kCF | kZF)) != 0;
        break;
    case 4:
        r = (f & kSF) != 0;
        break;
    case 5:
        r = (f & kPF) != 0;
        break;
    case 6:
        r = ((f & kSF) != 0) != ((f & kOF) != 0);
        break;
    default:
        r = (f & kZF) != 0 || (((f & kSF) != 0) != ((f & kOF) != 0));
        break;
    }
    return (cc & 1) ? !r : r;
}

// ADD, OR, ADC, SBB, AND, SUB, XOR, CMP (op 0-7, the order of the opcode map); returns the result (CMP's is not
// stored by the caller). The logical operations clear CF, OF and AF.
uint32_t I386::Alu(int op, uint32_t a, uint32_t b, unsigned size) {
    const uint32_t mask = MaskOf(size), sign = SignOf(size);
    const unsigned bits = size * 8;
    uint64_t wide;
    uint32_t res;
    switch (op) {
    case 0: // ADD
    case 2: { // ADC
        const uint32_t c = (op == 2 && (m_s.eflags & kCF)) ? 1 : 0;
        wide = static_cast<uint64_t>(a) + b + c;
        res = static_cast<uint32_t>(wide) & mask;
        SetFlag(kCF, (wide >> bits) & 1);
        SetFlag(kOF, ((a ^ res) & (b ^ res) & sign) != 0);
        SetFlag(kAF, ((a ^ b ^ res) & 0x10) != 0);
        break;
    }
    case 3: // SBB
    case 5: // SUB
    case 7: { // CMP
        const uint32_t c = (op == 3 && (m_s.eflags & kCF)) ? 1 : 0;
        wide = static_cast<uint64_t>(a) - b - c;
        res = static_cast<uint32_t>(wide) & mask;
        SetFlag(kCF, (wide >> bits) & 1);
        SetFlag(kOF, ((a ^ b) & (a ^ res) & sign) != 0);
        SetFlag(kAF, ((a ^ b ^ res) & 0x10) != 0);
        break;
    }
    default: // OR, AND, XOR
        res = (op == 1 ? (a | b) : op == 4 ? (a & b) : (a ^ b)) & mask;
        m_s.eflags &= ~(kCF | kOF | kAF);
        break;
    }
    SetSzp(res, size);
    return res;
}

uint32_t I386::Inc(uint32_t v, unsigned size) {
    const uint32_t res = (v + 1) & MaskOf(size);
    SetFlag(kOF, res == SignOf(size));
    SetFlag(kAF, ((v ^ 1 ^ res) & 0x10) != 0);
    SetSzp(res, size);
    return res;
}

uint32_t I386::Dec(uint32_t v, unsigned size) {
    const uint32_t res = (v - 1) & MaskOf(size);
    SetFlag(kOF, v == SignOf(size));
    SetFlag(kAF, ((v ^ 1 ^ res) & 0x10) != 0);
    SetSzp(res, size);
    return res;
}

// ROL, ROR, RCL, RCR, SHL, SHR, SAL (an alias of SHL), SAR: op 0-7 as the group's reg field. The count is masked to
// five bits as the chip does; a count of 0 changes nothing, not even the flags. OF is the one-bit shift's definition
// for every count (the chip's value for larger counts is the manual's "undefined").
uint32_t I386::Shift(int op, uint32_t v, unsigned count, unsigned size) {
    count &= 31;
    if (count == 0) {
        return v;
    }
    const unsigned bits = size * 8;
    const uint32_t mask = MaskOf(size), sign = SignOf(size);
    v &= mask;
    uint32_t res = v;
    bool cf = (m_s.eflags & kCF) != 0;
    switch (op) {
    case 0: { // ROL
        const unsigned c = count % bits;
        res = c ? static_cast<uint32_t>(((static_cast<uint64_t>(v) << c) | (v >> (bits - c))) & mask) : v;
        cf = (res & 1) != 0;
        SetFlag(kCF, cf);
        SetFlag(kOF, ((res & sign) != 0) != cf);
        return res;
    }
    case 1: { // ROR
        const unsigned c = count % bits;
        res = c ? static_cast<uint32_t>(((v >> c) | (static_cast<uint64_t>(v) << (bits - c))) & mask) : v;
        cf = (res & sign) != 0;
        SetFlag(kCF, cf);
        SetFlag(kOF, ((res ^ (res << 1)) & sign) != 0);
        return res;
    }
    case 2: { // RCL
        const unsigned n = count % (bits + 1);
        for (unsigned i = 0; i < n; i++) {
            const bool out = (res & sign) != 0;
            res = ((res << 1) | (cf ? 1 : 0)) & mask;
            cf = out;
        }
        SetFlag(kCF, cf);
        SetFlag(kOF, ((res & sign) != 0) != cf);
        return res;
    }
    case 3: { // RCR
        const unsigned n = count % (bits + 1);
        for (unsigned i = 0; i < n; i++) {
            const bool out = (res & 1) != 0;
            res = (res >> 1) | (cf ? sign : 0);
            cf = out;
        }
        SetFlag(kCF, cf);
        SetFlag(kOF, ((res ^ (res << 1)) & sign) != 0);
        return res;
    }
    case 5: { // SHR
        res = v >> count;
        // (the chip's carry for a count beyond the width: 0, unless the count is a multiple of the width, which acts
        // as a count of exactly the width; OF is the top bit of what the last one-bit step shifted, so only a count
        // of 1 can set it)
        const unsigned c = count <= bits ? count : (count % bits == 0 ? bits : 0);
        SetFlag(kCF, c != 0 && ((v >> (c - 1)) & 1));
        SetFlag(kOF, count == 1 && (v & sign) != 0);
        break;
    }
    case 7: { // SAR
        const int64_t sv = SignExtend(v, size);
        res = static_cast<uint32_t>(sv >> count) & mask;
        SetFlag(kCF, (sv >> (count - 1)) & 1);
        SetFlag(kOF, false);
        break;
    }
    default: { // SHL, SAL
        const uint64_t wide = static_cast<uint64_t>(v) << count;
        res = static_cast<uint32_t>(wide) & mask;
        // (carry beyond the width as for SHR above)
        const unsigned c = count <= bits ? count : (count % bits == 0 ? bits : 0);
        cf = c != 0 && (((static_cast<uint64_t>(v) << c) >> bits) & 1);
        SetFlag(kCF, cf);
        SetFlag(kOF, ((res & sign) != 0) != cf);
        break;
    }
    }
    SetFlag(kAF, false);
    SetSzp(res, size);
    return res;
}

// SHLD (left) and SHRD (right): `dst` shifts and `src` supplies the bits that come in
uint32_t I386::DoubleShift(bool right, uint32_t dst, uint32_t src, unsigned count, unsigned size) {
    count &= 31;
    if (count == 0) {
        return dst;
    }
    const uint32_t mask = MaskOf(size), sign = SignOf(size);
    uint32_t res;
    bool cf;
    if (size == 4) {
        if (right) {
            res = (dst >> count) | (src << (32 - count));
            cf = (dst >> (count - 1)) & 1;
        } else {
            res = (dst << count) | (src >> (32 - count));
            cf = (dst >> (32 - count)) & 1;
        }
    } else {
        // (a count of 17 to 31 on a 16-bit operand is "undefined" in the manual: the chip shifts the register and
        // the source together with the source repeated, as the recordings show)
        const uint64_t d = dst & 0xFFFF, s = src & 0xFFFF;
        if (right) {
            const uint64_t ext = (s << 32) | (s << 16) | d;
            res = static_cast<uint32_t>(ext >> count) & 0xFFFF;
            cf = (ext >> (count - 1)) & 1;
        } else {
            const uint64_t ext = (d << 32) | (s << 16) | s;
            res = static_cast<uint32_t>((ext << count) >> 32) & 0xFFFF;
            cf = ((ext << count) >> 48) & 1;
        }
    }
    res &= mask;
    SetFlag(kCF, cf);
    SetFlag(kOF, ((res ^ dst) & sign) != 0);
    SetFlag(kAF, false);
    SetSzp(res, size);
    return res;
}

// ---- multiply, divide, BCD --------------------------------------------------------------------------------------

void I386::Mul(uint32_t src, unsigned size, bool isSigned) {
    bool overflow;
    if (size == 1) {
        const uint32_t al = m_s.r[EAX] & 0xFF;
        const uint32_t res = isSigned ? static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(al)) *
                                                              static_cast<int8_t>(src))
                                      : al * (src & 0xFF);
        SetRegSz(EAX, 2, res);
        overflow = isSigned ? (static_cast<int16_t>(res) != static_cast<int8_t>(res)) : ((res >> 8) != 0);
    } else if (size == 2) {
        const uint32_t ax = m_s.r[EAX] & 0xFFFF;
        const uint32_t res = isSigned ? static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(ax)) *
                                                              static_cast<int16_t>(src))
                                      : ax * (src & 0xFFFF);
        SetRegSz(EAX, 2, res);
        SetRegSz(EDX, 2, res >> 16);
        overflow = isSigned ? (static_cast<int32_t>(res) != static_cast<int16_t>(res)) : ((res >> 16) != 0);
    } else {
        const uint32_t eax = m_s.r[EAX];
        const uint64_t res = isSigned ? static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(eax)) *
                                                              static_cast<int32_t>(src))
                                      : static_cast<uint64_t>(eax) * src;
        m_s.r[EAX] = static_cast<uint32_t>(res);
        m_s.r[EDX] = static_cast<uint32_t>(res >> 32);
        overflow = isSigned ? (static_cast<int64_t>(res) != static_cast<int32_t>(res)) : ((res >> 32) != 0);
    }
    SetFlag(kCF, overflow);
    SetFlag(kOF, overflow);
    // (SF, ZF, AF and PF are undefined; the chip leaves them as the low half's result makes them, which is what the
    // recordings show)
    const uint32_t low = m_s.r[EAX];
    SetSzp(low, size);
    SetFlag(kAF, false);
}

void I386::Div(uint32_t src, unsigned size, bool isSigned) {
    if ((src & MaskOf(size)) == 0) {
        Raise(0);
    }
    if (size == 1) {
        const uint32_t ax = m_s.r[EAX] & 0xFFFF;
        if (isSigned) {
            const int32_t n = static_cast<int16_t>(ax), d = static_cast<int8_t>(src);
            const int32_t q = n / d, r = n % d;
            if (q > 127 || q < -128) {
                Raise(0);
            }
            SetRegSz(EAX, 2, (static_cast<uint32_t>(r) & 0xFF) << 8 | (static_cast<uint32_t>(q) & 0xFF));
        } else {
            const uint32_t d = src & 0xFF;
            const uint32_t q = ax / d, r = ax % d;
            if (q > 0xFF) {
                Raise(0);
            }
            SetRegSz(EAX, 2, (r << 8) | q);
        }
    } else if (size == 2) {
        const uint32_t n = ((m_s.r[EDX] & 0xFFFF) << 16) | (m_s.r[EAX] & 0xFFFF);
        if (isSigned) {
            const int64_t nn = static_cast<int32_t>(n), d = static_cast<int16_t>(src);
            const int64_t q = nn / d, r = nn % d;
            if (q > 32767 || q < -32768) {
                Raise(0);
            }
            SetRegSz(EAX, 2, static_cast<uint32_t>(q));
            SetRegSz(EDX, 2, static_cast<uint32_t>(r));
        } else {
            const uint32_t d = src & 0xFFFF;
            const uint32_t q = n / d, r = n % d;
            if (q > 0xFFFF) {
                Raise(0);
            }
            SetRegSz(EAX, 2, q);
            SetRegSz(EDX, 2, r);
        }
    } else {
        const uint64_t n = (static_cast<uint64_t>(m_s.r[EDX]) << 32) | m_s.r[EAX];
        if (isSigned) {
            const int64_t nn = static_cast<int64_t>(n), d = static_cast<int32_t>(src);
            // (INT64_MIN / -1 cannot be done in 64 bits, and is an overflow of 32 anyway)
            if (nn == INT64_MIN && d == -1) {
                Raise(0);
            }
            const int64_t q = nn / d, r = nn % d;
            if (q > 2147483647LL || q < -2147483648LL) {
                Raise(0);
            }
            m_s.r[EAX] = static_cast<uint32_t>(q);
            m_s.r[EDX] = static_cast<uint32_t>(r);
        } else {
            const uint64_t q = n / src, r = n % src;
            if (q > 0xFFFFFFFFull) {
                Raise(0);
            }
            m_s.r[EAX] = static_cast<uint32_t>(q);
            m_s.r[EDX] = static_cast<uint32_t>(r);
        }
    }
}

// The two and three operand IMUL: the signed product truncated to the operand size; CF = OF = the product did not fit
uint32_t I386::Imul3(uint32_t a, uint32_t b, unsigned size) {
    const int64_t prod = static_cast<int64_t>(SignExtend(a, size)) * SignExtend(b, size);
    const uint32_t res = static_cast<uint32_t>(prod) & MaskOf(size);
    const bool overflow = prod != SignExtend(res, size);
    SetFlag(kCF, overflow);
    SetFlag(kOF, overflow);
    SetSzp(res, size);
    SetFlag(kAF, false);
    return res;
}

void I386::Daa(bool sub) {
    uint32_t al = m_s.r[EAX] & 0xFF;
    const uint32_t oldAl = al;
    const bool oldCf = (m_s.eflags & kCF) != 0;
    bool cf = false;
    if ((al & 0xF) > 9 || (m_s.eflags & kAF)) {
        if (sub) {
            cf = oldCf || (al < 6);
            al = (al - 6) & 0xFF;
        } else {
            cf = oldCf || (al + 6 > 0xFF);
            al = (al + 6) & 0xFF;
        }
        SetFlag(kAF, true);
    } else {
        SetFlag(kAF, false);
    }
    if (oldAl > 0x99 || oldCf) {
        al = (sub ? al - 0x60 : al + 0x60) & 0xFF;
        cf = true;
    } else if (!sub) {
        cf = false;
    }
    SetFlag(kCF, cf);
    SetRegSz(EAX, 1, al);
    SetSzp(al, 1);
}

void I386::Aaa(bool sub) {
    uint32_t ax = m_s.r[EAX] & 0xFFFF;
    bool adj = ((ax & 0xF) > 9) || (m_s.eflags & kAF);
    if (adj) {
        if (sub) {
            ax = (ax - 6) & 0xFFFF;
            ax = (ax & 0x00FF) | (((ax >> 8) - 1) << 8 & 0xFF00);
        } else {
            ax = (ax + 6) & 0xFFFF;
            ax = (ax & 0x00FF) | (((ax >> 8) + 1) << 8 & 0xFF00);
        }
    }
    ax &= 0xFF0F;
    SetFlag(kAF, adj);
    SetFlag(kCF, adj);
    SetRegSz(EAX, 2, ax);
    // (SF, ZF, PF, OF are undefined; the recordings decide)
    SetSzp(ax & 0xFF, 1);
    SetFlag(kOF, false);
}

// ---- bit instructions -------------------------------------------------------------------------------------------

// BT, BTS, BTR, BTC (op 0-3) on the ModR/M operand; `bitOffset` is the register or immediate that picks the bit. With
// a memory operand and a register offset the offset reaches beyond the operand: the address moves by whole operands.
void I386::BitTest(int op, uint32_t bitOffset, bool immediate) {
    const unsigned size = m_op32 ? 4 : 2;
    const unsigned bits = size * 8;
    uint32_t off = m_eaOff;
    if (!m_rmIsReg && !immediate) {
        const int32_t signedOff = m_op32 ? static_cast<int32_t>(bitOffset) : static_cast<int16_t>(bitOffset);
        const int32_t units = signedOff >> (m_op32 ? 5 : 4);
        off += static_cast<uint32_t>(units) * size;
        if (!m_addr32) {
            off &= 0xFFFF;
        }
    }
    const unsigned bit = bitOffset & (bits - 1);
    uint32_t v = m_rmIsReg ? GetReg(m_modrm & 7, size) : Rd(m_eaSeg, off, size);
    SetFlag(kCF, (v >> bit) & 1);
    if (op != 0) {
        const uint32_t m = 1u << bit;
        v = op == 1 ? (v | m) : op == 2 ? (v & ~m) : (v ^ m);
        if (m_rmIsReg) {
            SetRegSz(m_modrm & 7, size, v);
        } else {
            Wr(m_eaSeg, off, v, size);
        }
    }
}

// ---- stack and control instructions -----------------------------------------------------------------------------

// PUSHA writes the eight registers from the lowest address up (EDI first, EAX last), each with its own limit check, so
// a block that wraps the stack segment has written what lay before the failing one when it faults (the recordings
// show this); the value of SP pushed is the one from before.
void I386::Pusha() {
    const unsigned size = m_op32 ? 4 : 2;
    const uint32_t vals[8] = {m_s.r[EAX], m_s.r[ECX], m_s.r[EDX], m_s.r[EBX], m_s.r[ESP], m_s.r[EBP], m_s.r[ESI], m_s.r[EDI]};
    const bool big = Is32Stack();
    const uint32_t sp = StackPtr();
    const uint32_t low = big ? sp - 8 * size : ((sp - 8 * size) & 0xFFFF);
    for (unsigned k = 0; k < 8; k++) {
        const uint32_t off = big ? low + k * size : ((low + k * size) & 0xFFFF);
        Wr(SS, off, vals[7 - k] & MaskOf(size), size);
    }
    SetStackPtr(low);
}

// POPA drops the ESP image, but a 32-bit POPAD on a 16-bit stack leaves the image's upper half in ESP (the chip loads
// ESP and then only SP is stepped)
void I386::Popa() {
    const unsigned size = m_op32 ? 4 : 2;
    const bool big = Is32Stack();
    const uint32_t sp = StackPtr();
    // (the registers load one at a time: one that is loaded before a pop faults stays loaded, as on the chip)
    for (unsigned k = 0; k < 8; k++) {
        const uint32_t off = big ? sp + k * size : ((sp + k * size) & 0xFFFF);
        const int reg = 7 - static_cast<int>(k);
        const uint32_t v = Rd(SS, off, size);
        SetRegSz(reg, size, v);
        if (reg != ESP) {
            m_savedR[reg] = m_s.r[reg];
        }
    }
    const uint32_t top = sp + 8 * size;
    SetStackPtr(big ? top : (top & 0xFFFF));
}

void I386::Enter() {
    const unsigned size = m_op32 ? 4 : 2;
    const uint32_t alloc = Fetch16();
    const unsigned level = Fetch8() & 31;
    const bool big = Is32Stack();
    Push(m_s.r[EBP], size);
    const uint32_t frame = StackPtr();
    if (level > 0) {
        uint32_t bp = m_s.r[EBP];
        for (unsigned i = 1; i < level; i++) {
            bp = big ? bp - size : ((bp - size) & 0xFFFF);
            Push(Rd(SS, big ? bp : (bp & 0xFFFF), size), size);
        }
        Push(frame, size);
    }
    SetRegSz(EBP, size, frame);  // (a 32-bit ENTER on a 16-bit stack gives EBP the zero-extended SP)
    SetStackPtr(big ? StackPtr() - alloc : ((StackPtr() - alloc) & 0xFFFF));
    Clk(level == 0 ? 10 : level == 1 ? 12 : 15 + 4 * (level - 1));
}

void I386::Bound() {
    const unsigned size = m_op32 ? 4 : 2;
    DecodeModrm();
    if (m_rmIsReg) {
        RaiseUd();
    }
    const int32_t idx = SignExtend(GetReg((m_modrm >> 3) & 7, size), size);
    const int32_t lo = SignExtend(Rd(m_eaSeg, m_eaOff, size), size);
    const int32_t hi = SignExtend(Rd(m_eaSeg, EaPlus(size), size), size);
    if (idx < lo || idx > hi) {
        Raise(5);
    }
    Clk(10);
}

// A near transfer: the new EIP is checked against the code segment's limit at once (#GP(0), the instruction's own
// address in the frame), not when the first instruction there is fetched
void I386::Jump(uint32_t target) {
    target = m_op32 ? target : (target & 0xFFFF);
    if (target > m_s.seg[CS].limit) {
        RaiseGp(0);
    }
    m_s.eip = target;
}

void I386::JumpRel(int32_t disp) {
    Jump(m_s.eip + static_cast<uint32_t>(disp));
}

void I386::Call(uint32_t target) {
    const uint32_t t = m_op32 ? target : (target & 0xFFFF);
    if (t > m_s.seg[CS].limit) {
        RaiseGp(0);
    }
    Push(m_s.eip, m_op32 ? 4 : 2);
    m_s.eip = t;
}

// Loads CS for a far transfer to `eip` and checks the new EIP against the new segment's limit (#GP(0) with CS as it
// was). Real mode keeps the limit; protected mode needs a code segment descriptor (no call gates, no task gates).
void I386::LoadCsFar(uint16_t selector, uint32_t eip) {
    const SegCache old = m_s.seg[CS];
    if (!(m_s.cr[0] & 1)) {
        SetRealSeg(CS, selector);
    } else {
        LoadCsDescriptor(selector);
    }
    if (eip > m_s.seg[CS].limit) {
        m_s.seg[CS] = old;
        RaiseGp(0);
    }
}

// JMP and CALL to a selector:offset
void I386::FarTransfer(uint16_t selector, uint32_t offset, bool call) {
    const unsigned size = m_op32 ? 4 : 2;
    const uint32_t target = m_op32 ? offset : (offset & 0xFFFF);
    const SegCache old = m_s.seg[CS];
    LoadCsFar(selector, target);
    if (call) {
        const SegCache fresh = m_s.seg[CS];
        m_s.seg[CS] = old; // (the pushes are on the stack segment; CS goes back if one faults)
        Push(old.sel, size);
        Push(m_s.eip, size);
        m_s.seg[CS] = fresh;
    }
    m_s.eip = target;
}

// RET (near) and RETF; `pop` is the immediate added to the stack pointer afterwards (RET n)
void I386::Ret(bool far, bool pop) {
    const unsigned size = m_op32 ? 4 : 2;
    const uint32_t extra = pop ? Fetch16() : 0;
    const uint32_t eip = Pop(size);
    const uint32_t target = m_op32 ? eip : (eip & 0xFFFF);
    uint16_t cs = 0;
    if (far) {
        cs = static_cast<uint16_t>(Pop(size));
        LoadCsFar(cs, target);
    } else if (target > m_s.seg[CS].limit) {
        RaiseGp(0);
    }
    const uint32_t sp = StackPtr() + extra;
    SetStackPtr(Is32Stack() ? sp : (sp & 0xFFFF));
    m_s.eip = target;
}

void I386::IntN(uint8_t vector, uint32_t returnEip) {
    DeliverInterrupt(vector, returnEip, false, 0);
    Clk(Protected() ? 59 : 37); // INT n (INT 3 is 33 in real mode, set by its caller)
}

// POP into a segment register: with a 32-bit operand only 16 bits are read, but the stack pointer moves by 4
void I386::PopSeg(int seg) {
    const unsigned size = m_op32 ? 4 : 2;
    const uint32_t sp = StackPtr();
    const uint16_t sel = static_cast<uint16_t>(Rd(SS, sp, 2));
    LoadSeg(seg, sel);
    SetStackPtr(Is32Stack() ? sp + size : ((sp + size) & 0xFFFF));
}

void I386::Iret() {
    const unsigned size = m_op32 ? 4 : 2;
    const uint32_t eip = Pop(size);
    const uint16_t cs = static_cast<uint16_t>(Pop(size));
    const uint32_t flags = Pop(size);
    const uint32_t target = m_op32 ? eip : (eip & 0xFFFF);
    if ((m_s.cr[0] & 1) && (m_s.eflags & kNT)) {
        RaiseGp(0); // (a task return: not supported)
    }
    LoadCsFar(cs, target);
    const uint32_t mask = size == 4 ? (0x7FD5u | kRF) : 0x7FD5u;
    m_s.eflags = ((m_s.eflags & ~mask) | (flags & mask)) | 2;
    m_s.eip = target;
    Clk(Protected() ? 38 : 22);
}

// ---- strings ----------------------------------------------------------------------------------------------------
//
// MOVS, CMPS, STOS, LODS, SCAS, INS, OUTS. Each Step runs one iteration (a REP instruction's count and the registers
// are all the state there is, as on the chip); an iteration that is not the last leaves EIP at the instruction's
// first byte so the next Step runs the next.

void I386::StringOp(uint8_t opcode) {
    const unsigned size = (opcode & 1) ? (m_op32 ? 4 : 2) : 1;
    const uint32_t amask = m_addr32 ? 0xFFFFFFFFu : 0xFFFFu;
    const int srcSeg = m_segOverride >= 0 ? m_segOverride : DS;
    const uint32_t step = (m_s.eflags & kDF) ? static_cast<uint32_t>(-static_cast<int32_t>(size)) : size;
    const bool repeating = m_rep != 0;
    unsigned start = 0, each = 0;
    switch (opcode & 0xFE) {
    case 0xA4: // MOVS
        start = 8, each = 4;
        break;
    case 0xA6: // CMPS
        start = 5, each = 9;
        break;
    case 0xAA: // STOS
        start = 5, each = 5;
        break;
    case 0xAC: // LODS
        start = 5, each = 6;
        break;
    case 0xAE: // SCAS
        start = 5, each = 8;
        break;
    case 0x6C: // INS
        start = 14, each = 6;
        break;
    default: // OUTS
        start = 12, each = 8;
        break;
    }
    if (repeating) {
        if ((m_s.r[ECX] & amask) == 0) {
            Clk(5);
            m_s.repCont = 0;
            return;
        }
    }
    uint32_t si = m_s.r[ESI] & amask, di = m_s.r[EDI] & amask;
    bool compare = false;
    switch (opcode & 0xFE) {
    case 0xA4: { // MOVS: ES:[EDI] <- [seg:ESI]
        const uint32_t v = Rd(srcSeg, si, size);
        Wr(ES, di, v, size);
        si = (si + step) & amask;
        di = (di + step) & amask;
        break;
    }
    case 0xA6: { // CMPS: [seg:ESI] - ES:[EDI]
        const uint32_t a = Rd(srcSeg, si, size);
        const uint32_t b = Rd(ES, di, size);
        Alu(7, a, b, size);
        si = (si + step) & amask;
        di = (di + step) & amask;
        compare = true;
        break;
    }
    case 0xAA: // STOS
        Wr(ES, di, GetReg(EAX, size), size);
        di = (di + step) & amask;
        break;
    case 0xAC: // LODS
        SetRegSz(EAX, size, Rd(srcSeg, si, size));
        si = (si + step) & amask;
        break;
    case 0xAE: // SCAS: AL/AX/EAX - ES:[EDI]
        Alu(7, GetReg(EAX, size), Rd(ES, di, size), size);
        di = (di + step) & amask;
        compare = true;
        break;
    case 0x6C: { // INS
        const uint16_t port = static_cast<uint16_t>(m_s.r[EDX]);
        const uint32_t v = size == 1 ? m_bus.In8(port) : size == 2 ? m_bus.In16(port) : m_bus.In32(port);
        Wr(ES, di, v, size);
        di = (di + step) & amask;
        break;
    }
    default: { // OUTS
        const uint16_t port = static_cast<uint16_t>(m_s.r[EDX]);
        const uint32_t v = Rd(srcSeg, si, size);
        if (size == 1) {
            m_bus.Out8(port, static_cast<uint8_t>(v));
        } else if (size == 2) {
            m_bus.Out16(port, static_cast<uint16_t>(v));
        } else {
            m_bus.Out32(port, v);
        }
        si = (si + step) & amask;
        break;
    }
    }
    if (m_addr32) {
        m_s.r[ESI] = si;
        m_s.r[EDI] = di;
    } else {
        m_s.r[ESI] = (m_s.r[ESI] & 0xFFFF0000u) | si;
        m_s.r[EDI] = (m_s.r[EDI] & 0xFFFF0000u) | di;
    }
    if (!repeating) {
        // (the single instruction's own clocks: MOVS 7, CMPS 10, SCAS 7, LODS 5, STOS 4, INS 15, OUTS 14)
        switch (opcode & 0xFE) {
        case 0xA4:
            Clk(7);
            break;
        case 0xA6:
            Clk(10);
            break;
        case 0xAA:
            Clk(4);
            break;
        case 0xAC:
            Clk(5);
            break;
        case 0xAE:
            Clk(7);
            break;
        case 0x6C:
            Clk(15);
            break;
        default:
            Clk(14);
            break;
        }
        return;
    }
    // one iteration of REP: the count down, the start clocks with the first iteration
    const uint32_t count = ((m_s.r[ECX] & amask) - 1) & amask;
    if (m_addr32) {
        m_s.r[ECX] = count;
    } else {
        m_s.r[ECX] = (m_s.r[ECX] & 0xFFFF0000u) | count;
    }
    Clk(m_s.repCont ? each : start + each);
    bool again = count != 0;
    if (again && compare) {
        const bool zf = (m_s.eflags & kZF) != 0;
        again = (m_rep == 0xF3) ? zf : !zf;
    }
    if (again) {
        if (!m_s.repCont) {
            m_s.repOp = opcode;
            m_s.repOp32 = m_op32;
            m_s.repAddr32 = m_addr32;
            m_s.repSeg = static_cast<int8_t>(m_segOverride);
            m_s.repKind = static_cast<uint8_t>(m_rep);
            m_s.repNext = m_s.eip;
        }
        m_s.eip = m_startEip;
        m_s.repCont = 1;
    } else {
        m_s.repCont = 0;
    }
}

// ---- the one-byte opcodes ---------------------------------------------------------------------------------------

void I386::Group1(uint8_t opcode) {
    // 80: Eb,Ib   81: Ev,Iv   82: Eb,Ib (an alias of 80)   83: Ev,Ib (sign extended)
    const unsigned size = (opcode & 1) ? (m_op32 ? 4 : 2) : 1;
    DecodeModrm();
    const int op = (m_modrm >> 3) & 7;
    uint32_t imm;
    if (opcode == 0x83) {
        imm = static_cast<uint32_t>(SignExtend(Fetch8(), 1)) & MaskOf(size);
    } else {
        imm = FetchImm(size);
    }
    const uint32_t a = GetRm(size);
    const uint32_t r = Alu(op, a, imm, size);
    if (op != 7) {
        PutRm(size, r);
    }
    Clk(m_rmIsReg ? 2 : (op == 7 ? 5 : 7));
}

void I386::GroupShift(uint8_t opcode) {
    // C0/C1: by an immediate byte, D0/D1: by 1, D2/D3: by CL
    const unsigned size = (opcode & 1) ? (m_op32 ? 4 : 2) : 1;
    DecodeModrm();
    const int op = (m_modrm >> 3) & 7;
    unsigned count;
    if (opcode < 0xD0) {
        count = Fetch8();
    } else if (opcode < 0xD2) {
        count = 1;
    } else {
        count = m_s.r[ECX] & 0xFF;
    }
    const uint32_t v = GetRm(size);
    const uint32_t r = Shift(op, v, count, size);
    if ((count & 31) != 0) {
        PutRm(size, r);
    }
    Clk(m_rmIsReg ? 3 : 7);
}

void I386::GroupF6F7(uint8_t opcode) {
    const unsigned size = (opcode & 1) ? (m_op32 ? 4 : 2) : 1;
    DecodeModrm();
    const int op = (m_modrm >> 3) & 7;
    switch (op) {
    case 0:
    case 1: { // TEST r/m, imm
        const uint32_t imm = FetchImm(size);
        Alu(4, GetRm(size), imm, size);
        Clk(m_rmIsReg ? 2 : 5);
        break;
    }
    case 2: // NOT
        PutRm(size, ~GetRm(size) & MaskOf(size));
        Clk(m_rmIsReg ? 2 : 6);
        break;
    case 3: { // NEG
        const uint32_t v = GetRm(size);
        const uint32_t r = Alu(5, 0, v, size);
        PutRm(size, r);
        Clk(m_rmIsReg ? 2 : 6);
        break;
    }
    case 4:
    case 5: { // MUL, IMUL
        const uint32_t v = GetRm(size);
        Mul(v, size, op == 5);
        Clk(6 + SignificantBits(v, size, op == 5) + (m_rmIsReg ? 0 : 3));
        break;
    }
    default: { // DIV, IDIV: 14, 22, 38 clocks (IDIV 19, 27, 43), 2 more with a memory operand
        const uint32_t v = GetRm(size);
        Div(v, size, op == 7);
        const unsigned base = size == 1 ? 14 : size == 2 ? 22 : 38;
        Clk(base + (op == 7 ? 5 : 0) + (m_rmIsReg ? 0 : 3));
        break;
    }
    }
}

void I386::GroupFEFF(uint8_t opcode) {
    const unsigned size = (opcode & 1) ? (m_op32 ? 4 : 2) : 1;
    const unsigned vsz = m_op32 ? 4 : 2;
    DecodeModrm();
    const int op = (m_modrm >> 3) & 7;
    if (opcode == 0xFE && op > 1) {
        RaiseUd();
    }
    switch (op) {
    case 0:
        PutRm(size, Inc(GetRm(size), size));
        Clk(m_rmIsReg ? 2 : 6);
        break;
    case 1:
        PutRm(size, Dec(GetRm(size), size));
        Clk(m_rmIsReg ? 2 : 6);
        break;
    case 2: { // CALL r/m (near)
        const uint32_t target = GetRm(vsz);
        Call(target);
        Clk(m_rmIsReg ? 8 : 11);
        break;
    }
    case 3: // CALL m16:16/32 (far)
    case 5: { // JMP m16:16/32
        if (m_rmIsReg) {
            RaiseUd();
        }
        const uint32_t off = Rd(m_eaSeg, m_eaOff, vsz);
        const uint16_t sel = static_cast<uint16_t>(Rd(m_eaSeg, EaPlus(vsz), 2));
        FarTransfer(sel, off, op == 3);
        if (op == 3) {
            Clk(Protected() ? 39 : 23);
        } else {
            Clk(Protected() ? 32 : 18); // JMP m16:16/32: 17 + m real, 31 + m protected
        }
        break;
    }
    case 4: // JMP r/m (near)
        Jump(GetRm(vsz));
        Clk(m_rmIsReg ? 8 : 11);
        break;
    case 6: { // PUSH r/m
        const uint32_t v = GetRm(vsz);
        Push(v, vsz);
        Clk(m_rmIsReg ? 2 : 5);
        break;
    }
    default:
        RaiseUd();
    }
}

// LOCK is allowed on the instructions that write a memory operand: ADD, OR, ADC, SBB, AND, SUB, XOR (not CMP), NOT,
// NEG, INC, DEC, XCHG, BTS, BTR, BTC. Anything else with LOCK is #UD (the recordings show this), and so is a
// register operand.
static bool LockAllowed(uint8_t op, bool twoByte, uint8_t modrm) {
    if ((modrm >> 6) == 3) {
        return false;
    }
    const int reg = (modrm >> 3) & 7;
    if (twoByte) {
        return op == 0xAB || op == 0xB3 || op == 0xBB || (op == 0xBA && reg >= 5);
    }
    if (op < 0x40 && (op & 6) == 0 && (op & 0xF8) != 0x38) {
        return true;
    }
    switch (op) {
    case 0x80:
    case 0x81:
    case 0x82:
    case 0x83:
        return reg != 7;
    case 0x86:
    case 0x87:
        return true;
    case 0xF6:
    case 0xF7:
        return reg == 2 || reg == 3;
    case 0xFE:
    case 0xFF:
        return reg <= 1;
    default:
        return false;
    }
}

void I386::Execute() {
    if (m_s.repCont) {
        // the next iteration of a REP string instruction, as it was decoded
        m_op32 = m_s.repOp32;
        m_addr32 = m_s.repAddr32;
        m_segOverride = m_s.repSeg;
        m_rep = m_s.repKind;
        m_lock = false;
        m_s.eip = m_s.repNext;
        StringOp(m_s.repOp);
        return;
    }
    const bool big = (m_s.seg[CS].flags & kSegBig) != 0;
    m_op32 = m_addr32 = big;
    m_segOverride = -1;
    m_rep = 0;
    m_lock = false;
    uint8_t op;
    for (;;) {
        op = Fetch8();
        switch (op) {
        case 0x26:
            m_segOverride = ES;
            continue;
        case 0x2E:
            m_segOverride = CS;
            continue;
        case 0x36:
            m_segOverride = SS;
            continue;
        case 0x3E:
            m_segOverride = DS;
            continue;
        case 0x64:
            m_segOverride = FS;
            continue;
        case 0x65:
            m_segOverride = GS;
            continue;
        case 0x66:
            m_op32 = !big;
            continue;
        case 0x67:
            m_addr32 = !big;
            continue;
        case 0xF0:
            m_lock = true;
            continue;
        case 0xF2:
        case 0xF3:
            m_rep = op;
            continue;
        default:
            break;
        }
        break;
    }
    if (m_lock) {
        // (peek at the ModR/M byte the instruction will read)
        const SegCache &cs = m_s.seg[CS];
        const uint8_t next = m_s.eip <= cs.limit ? m_bus.Read8(cs.base + m_s.eip) : 0xC0;
        bool two = false;
        uint8_t o = op, modrm = next;
        if (op == 0x0F) {
            two = true;
            o = next;
            modrm = (m_s.eip + 1 <= cs.limit) ? m_bus.Read8(cs.base + m_s.eip + 1) : 0xC0;
        }
        if (!LockAllowed(o, two, modrm)) {
            RaiseUd();
        }
    }
    const unsigned vsz = m_op32 ? 4 : 2;

    if (op < 0x40 && (op & 7) < 6) { // ADD OR ADC SBB AND SUB XOR CMP
        const int alu = op >> 3;
        switch (op & 7) {
        case 0:
        case 1: { // r/m, reg
            const unsigned size = (op & 1) ? vsz : 1;
            DecodeModrm();
            const uint32_t r = Alu(alu, GetRm(size), GetReg((m_modrm >> 3) & 7, size), size);
            if (alu != 7) {
                PutRm(size, r);
            }
            Clk(m_rmIsReg ? 2 : (alu == 7 ? 5 : 7));
            break;
        }
        case 2:
        case 3: { // reg, r/m
            const unsigned size = (op & 1) ? vsz : 1;
            DecodeModrm();
            const int reg = (m_modrm >> 3) & 7;
            const uint32_t r = Alu(alu, GetReg(reg, size), GetRm(size), size);
            if (alu != 7) {
                SetRegSz(reg, size, r);
            }
            Clk(m_rmIsReg ? 2 : 6);
            break;
        }
        default: { // AL/eAX, imm
            const unsigned size = (op & 1) ? vsz : 1;
            const uint32_t imm = FetchImm(size);
            const uint32_t r = Alu(alu, GetReg(EAX, size), imm, size);
            if (alu != 7) {
                SetRegSz(EAX, size, r);
            }
            Clk(2);
            break;
        }
        }
        return;
    }

    switch (op) {
    case 0x06: // PUSH ES, CS, SS, DS
    case 0x0E:
    case 0x16:
    case 0x1E:
        Push(m_s.seg[op == 0x06 ? ES : op == 0x0E ? CS : op == 0x16 ? SS : DS].sel, vsz);
        Clk(2);
        break;
    case 0x07: // POP ES
    case 0x17: // POP SS
    case 0x1F: { // POP DS
        const int seg = op == 0x07 ? ES : op == 0x17 ? SS : DS;
        PopSeg(seg);
        if (seg == SS) {
            m_s.shadow = 2;
        }
        Clk(Protected() ? 21 : 7);
        break;
    }
    case 0x0F:
        ExecuteOp0F();
        break;
    case 0x27: // DAA
        Daa(false);
        Clk(4);
        break;
    case 0x2F: // DAS
        Daa(true);
        Clk(4);
        break;
    case 0x37: // AAA
        Aaa(false);
        Clk(4);
        break;
    case 0x3F: // AAS
        Aaa(true);
        Clk(4);
        break;
    case 0x40 ... 0x47: { // INC reg
        const int r = op & 7;
        SetRegSz(r, vsz, Inc(GetReg(r, vsz), vsz));
        Clk(2);
        break;
    }
    case 0x48 ... 0x4F: { // DEC reg
        const int r = op & 7;
        SetRegSz(r, vsz, Dec(GetReg(r, vsz), vsz));
        Clk(2);
        break;
    }
    case 0x50 ... 0x57: { // PUSH reg (PUSH SP pushes the value from before)
        Push(GetReg(op & 7, vsz), vsz);
        Clk(2);
        break;
    }
    case 0x58 ... 0x5F: { // POP reg
        SetRegSz(op & 7, vsz, Pop(vsz));
        Clk(4);
        break;
    }
    case 0x60:
        Pusha();
        Clk(18);
        break;
    case 0x61:
        Popa();
        Clk(24);
        break;
    case 0x62:
        Bound();
        break;
    case 0x63: // ARPL (protected mode only)
        if (!Protected()) {
            RaiseUd();
        }
        Arpl();
        break;
    case 0x68: // PUSH imm
        Push(FetchImm(vsz), vsz);
        Clk(2);
        break;
    case 0x6A:
        Push(static_cast<uint32_t>(SignExtend(Fetch8(), 1)) & MaskOf(vsz), vsz);
        Clk(2);
        break;
    case 0x69: // IMUL reg, r/m, imm
    case 0x6B: {
        DecodeModrm();
        const uint32_t src = GetRm(vsz);
        const uint32_t imm = op == 0x69 ? FetchImm(vsz) : (static_cast<uint32_t>(SignExtend(Fetch8(), 1)) & MaskOf(vsz));
        SetRegSz((m_modrm >> 3) & 7, vsz, Imul3(src, imm, vsz));
        Clk(6 + SignificantBits(imm, vsz, true) + (m_rmIsReg ? 0 : 3));
        break;
    }
    case 0x6C ... 0x6F: // INS, OUTS
    case 0xA4 ... 0xA7:
    case 0xAA ... 0xAF:
        StringOp(op);
        break;
    case 0x70 ... 0x7F: { // Jcc rel8
        const int32_t d = SignExtend(Fetch8(), 1);
        if (Condition(op & 15)) {
            JumpRel(d);
            Clk(8); // 7 + m
        } else {
            Clk(3);
        }
        break;
    }
    case 0x80 ... 0x83:
        Group1(op);
        break;
    case 0x84:
    case 0x85: { // TEST r/m, reg
        const unsigned size = (op & 1) ? vsz : 1;
        DecodeModrm();
        Alu(4, GetRm(size), GetReg((m_modrm >> 3) & 7, size), size);
        Clk(m_rmIsReg ? 2 : 5);
        break;
    }
    case 0x86:
    case 0x87: { // XCHG r/m, reg
        const unsigned size = (op & 1) ? vsz : 1;
        DecodeModrm();
        const int reg = (m_modrm >> 3) & 7;
        const uint32_t a = GetRm(size), b = GetReg(reg, size);
        PutRm(size, b);
        SetRegSz(reg, size, a);
        Clk(m_rmIsReg ? 3 : 5);
        break;
    }
    case 0x88:
    case 0x89: { // MOV r/m, reg
        const unsigned size = (op & 1) ? vsz : 1;
        DecodeModrm();
        PutRm(size, GetReg((m_modrm >> 3) & 7, size));
        Clk(2);
        break;
    }
    case 0x8A:
    case 0x8B: { // MOV reg, r/m
        const unsigned size = (op & 1) ? vsz : 1;
        DecodeModrm();
        SetRegSz((m_modrm >> 3) & 7, size, GetRm(size));
        Clk(m_rmIsReg ? 2 : 4);
        break;
    }
    case 0x8C: { // MOV r/m, Sreg
        DecodeModrm();
        const int seg = (m_modrm >> 3) & 7;
        if (seg > 5) {
            RaiseUd();
        }
        if (m_rmIsReg) {
            SetRegSz(m_modrm & 7, vsz, m_s.seg[seg].sel);
        } else {
            Wr(m_eaSeg, m_eaOff, m_s.seg[seg].sel, 2);
        }
        Clk(2);
        break;
    }
    case 0x8D: { // LEA
        DecodeModrm();
        if (m_rmIsReg) {
            RaiseUd();
        }
        SetRegSz((m_modrm >> 3) & 7, vsz, m_eaOff);
        Clk(2);
        break;
    }
    case 0x8E: { // MOV Sreg, r/m
        DecodeModrm();
        const int seg = (m_modrm >> 3) & 7;
        if (seg > 5 || seg == CS) {
            RaiseUd();
        }
        const uint16_t sel = static_cast<uint16_t>(GetRm(2));
        LoadSeg(seg, sel);
        if (seg == SS) {
            m_s.shadow = 2;
        }
        Clk(Protected() ? (m_rmIsReg ? 18 : 19) : (m_rmIsReg ? 2 : 5));
        break;
    }
    case 0x8F: { // POP r/m (a memory destination's address is made with the stack pointer after the pop)
        const uint32_t sp = StackPtr();
        const uint32_t v = Rd(SS, sp, vsz);
        SetStackPtr(Is32Stack() ? sp + vsz : ((sp + vsz) & 0xFFFF));
        DecodeModrm();
        if (((m_modrm >> 3) & 7) != 0) {
            RaiseUd();
        }
        PutRm(vsz, v);
        Clk(m_rmIsReg ? 4 : 5);
        break;
    }
    case 0x90:
        Clk(3); // NOP
        break;
    case 0x91 ... 0x97: { // XCHG eAX, reg
        const int r = op & 7;
        const uint32_t a = GetReg(EAX, vsz), b = GetReg(r, vsz);
        SetRegSz(EAX, vsz, b);
        SetRegSz(r, vsz, a);
        Clk(3);
        break;
    }
    case 0x98: // CBW / CWDE
        if (m_op32) {
            m_s.r[EAX] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(m_s.r[EAX])));
        } else {
            SetRegSz(EAX, 2, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(m_s.r[EAX]))));
        }
        Clk(3);
        break;
    case 0x99: // CWD / CDQ
        if (m_op32) {
            m_s.r[EDX] = (m_s.r[EAX] & 0x80000000u) ? 0xFFFFFFFFu : 0;
        } else {
            SetRegSz(EDX, 2, (m_s.r[EAX] & 0x8000) ? 0xFFFF : 0);
        }
        Clk(2);
        break;
    case 0x9A: { // CALL ptr16:16/32
        const uint32_t off = FetchImm(vsz);
        const uint16_t sel = Fetch16();
        FarTransfer(sel, off, true);
        Clk(Protected() ? 35 : 18);
        break;
    }
    case 0x9B: // WAIT (no coprocessor: with CR0.MP and TS set it is #NM)
        if ((m_s.cr[0] & 0x2) && (m_s.cr[0] & 0x8)) {
            Raise(7);
        }
        Clk(7); // 7 minimum
        break;
    case 0x9C: // PUSHF (RF and VM read as 0)
        Push((m_s.eflags & ~(kRF | kVM)) & 0xFFFFu, vsz);  // (bits 16 and up read as 0: RF and VM are cleared)
        Clk(4);
        break;
    case 0x9D: { // POPF
        const uint32_t v = Pop(vsz);
        const uint32_t mask = 0x7FD5u;
        m_s.eflags = ((m_s.eflags & ~mask) | (v & mask)) | 2;
        Clk(5);
        break;
    }
    case 0x9E: { // SAHF
        const uint32_t ah = (m_s.r[EAX] >> 8) & 0xD5;
        m_s.eflags = (m_s.eflags & ~0xD5u) | ah;
        Clk(3);
        break;
    }
    case 0x9F: // LAHF
        SetRegSz(4, 1, (m_s.eflags & 0xD5) | 2); // AH
        Clk(2);
        break;
    case 0xA0 ... 0xA3: { // MOV AL/eAX <-> [moffs]
        const unsigned size = (op & 1) ? vsz : 1;
        const uint32_t off = m_addr32 ? Fetch32() : Fetch16();
        const int seg = m_segOverride >= 0 ? m_segOverride : DS;
        if (op < 0xA2) {
            SetRegSz(EAX, size, Rd(seg, off, size));
            Clk(4);
        } else {
            Wr(seg, off, GetReg(EAX, size), size);
            Clk(2);
        }
        break;
    }
    case 0xA8:
    case 0xA9: { // TEST AL/eAX, imm
        const unsigned size = (op & 1) ? vsz : 1;
        Alu(4, GetReg(EAX, size), FetchImm(size), size);
        Clk(2);
        break;
    }
    case 0xB0 ... 0xB7:
        SetRegSz(op & 7, 1, Fetch8());
        Clk(2);
        break;
    case 0xB8 ... 0xBF:
        SetRegSz(op & 7, vsz, FetchImm(vsz));
        Clk(2);
        break;
    case 0xC0:
    case 0xC1:
    case 0xD0 ... 0xD3:
        GroupShift(op);
        break;
    case 0xC2: // RET n
        Ret(false, true);
        Clk(11);
        break;
    case 0xC3:
        Ret(false, false);
        Clk(11);
        break;
    case 0xC4: // LES
        Lxs(ES);
        break;
    case 0xC5: // LDS
        Lxs(DS);
        break;
    case 0xC6:
    case 0xC7: { // MOV r/m, imm
        const unsigned size = (op & 1) ? vsz : 1;
        DecodeModrm();
        if (((m_modrm >> 3) & 7) != 0) {
            RaiseUd();
        }
        PutRm(size, FetchImm(size));
        Clk(2);
        break;
    }
    case 0xC8:
        Enter();
        break;
    case 0xC9: { // LEAVE
        const unsigned size = vsz;
        if (Is32Stack()) {
            m_s.r[ESP] = m_s.r[EBP];
        } else {
            SetStackPtr(m_s.r[EBP] & 0xFFFF);
        }
        SetRegSz(EBP, size, Pop(size));
        Clk(4);
        break;
    }
    case 0xCA: // RETF n
        Ret(true, true);
        Clk(Protected() ? 33 : 19); // RETF: 18 + m real, 32 + m protected
        break;
    case 0xCB:
        Ret(true, false);
        Clk(Protected() ? 33 : 19); // RETF: 18 + m real, 32 + m protected
        break;
    case 0xCC: // INT3
        IntN(3, m_s.eip);
        if (!Protected()) {
            cycles -= 4; // 33 in real mode
        }
        break;
    case 0xCD:
        IntN(Fetch8(), m_s.eip);
        break;
    case 0xCE: // INTO
        if (m_s.eflags & kOF) {
            IntN(4, m_s.eip);
            if (!Protected()) {
                cycles -= 2; // 35
            }
        } else {
            Clk(3);
        }
        break;
    case 0xCF:
        Iret();
        break;
    case 0xD4: { // AAM
        const uint32_t base = Fetch8();
        if (base == 0) {
            // (the divide error of AAM leaves SF and ZF clear and PF the parity of AL's bits 7-1 in the flags it pushes and keeps)
            const uint32_t al0 = (m_s.r[EAX] & 0xFF) >> 1;
            m_savedFlags = (m_savedFlags & ~(kSF | kZF | kPF)) | (kParity.even[al0] ? kPF : 0);
            Raise(0);
        }
        const uint32_t al = m_s.r[EAX] & 0xFF;
        SetRegSz(EAX, 2, ((al / base) << 8) | (al % base));
        SetSzp(al % base, 1);
        SetFlag(kCF, false);
        SetFlag(kOF, false);
        SetFlag(kAF, false);
        Clk(17);
        break;
    }
    case 0xD5: { // AAD
        const uint32_t base = Fetch8();
        const uint32_t ax = m_s.r[EAX];
        const uint32_t al = (((ax >> 8) & 0xFF) * base + (ax & 0xFF)) & 0xFF;
        SetRegSz(EAX, 2, al);
        SetSzp(al, 1);
        SetFlag(kCF, false);
        SetFlag(kOF, false);
        SetFlag(kAF, false);
        Clk(19);
        break;
    }
    case 0xD6: // SALC (undocumented: AL = CF ? FF : 0)
        SetRegSz(EAX, 1, (m_s.eflags & kCF) ? 0xFF : 0);
        Clk(3);
        break;
    case 0xD7: { // XLAT
        const int seg = m_segOverride >= 0 ? m_segOverride : DS;
        const uint32_t off = (m_addr32 ? m_s.r[EBX] : (m_s.r[EBX] & 0xFFFF)) + (m_s.r[EAX] & 0xFF);
        SetRegSz(EAX, 1, Rd(seg, m_addr32 ? off : (off & 0xFFFF), 1));
        Clk(5);
        break;
    }
    case 0xD8 ... 0xDF:
        Esc();
        break;
    case 0xE0:
    case 0xE1:
    case 0xE2:
    case 0xE3: { // LOOPNZ, LOOPZ, LOOP, JCXZ
        const int32_t d = SignExtend(Fetch8(), 1);
        const uint32_t amask = m_addr32 ? 0xFFFFFFFFu : 0xFFFFu;
        bool take;
        if (op == 0xE3) {
            take = (m_s.r[ECX] & amask) == 0;
            Clk(take ? 10 : 5); // 9 + m, 5
        } else {
            const uint32_t c = ((m_s.r[ECX] & amask) - 1) & amask;
            if (m_addr32) {
                m_s.r[ECX] = c;
            } else {
                m_s.r[ECX] = (m_s.r[ECX] & 0xFFFF0000u) | c;
            }
            take = c != 0;
            if (op == 0xE0) {
                take = take && !(m_s.eflags & kZF);
            } else if (op == 0xE1) {
                take = take && (m_s.eflags & kZF);
            }
            Clk(12); // 11 + m (the table gives one figure, taken or not)
        }
        if (take) {
            JumpRel(d);
        }
        break;
    }
    case 0xE4:
    case 0xE5: { // IN AL/eAX, imm8
        const uint16_t port = Fetch8();
        if (op == 0xE4) {
            SetRegSz(EAX, 1, m_bus.In8(port));
        } else if (m_op32) {
            m_s.r[EAX] = m_bus.In32(port);
        } else {
            SetRegSz(EAX, 2, m_bus.In16(port));
        }
        Clk(12);
        break;
    }
    case 0xE6:
    case 0xE7: { // OUT imm8, AL/eAX
        const uint16_t port = Fetch8();
        if (op == 0xE6) {
            m_bus.Out8(port, static_cast<uint8_t>(m_s.r[EAX]));
        } else if (m_op32) {
            m_bus.Out32(port, m_s.r[EAX]);
        } else {
            m_bus.Out16(port, static_cast<uint16_t>(m_s.r[EAX]));
        }
        Clk(10);
        break;
    }
    case 0xE8: { // CALL rel
        const int32_t d = SignExtend(FetchImm(vsz), vsz);
        Call(m_s.eip + static_cast<uint32_t>(d));
        Clk(8);
        break;
    }
    case 0xE9: {
        const int32_t d = SignExtend(FetchImm(vsz), vsz);
        JumpRel(d);
        Clk(8);
        break;
    }
    case 0xEA: { // JMP ptr16:16/32
        const uint32_t off = FetchImm(vsz);
        const uint16_t sel = Fetch16();
        FarTransfer(sel, off, false);
        Clk(Protected() ? 28 : 13);
        break;
    }
    case 0xEB:
        JumpRel(SignExtend(Fetch8(), 1));
        Clk(8);
        break;
    case 0xEC:
    case 0xED: { // IN AL/eAX, DX
        const uint16_t port = static_cast<uint16_t>(m_s.r[EDX]);
        if (op == 0xEC) {
            SetRegSz(EAX, 1, m_bus.In8(port));
        } else if (m_op32) {
            m_s.r[EAX] = m_bus.In32(port);
        } else {
            SetRegSz(EAX, 2, m_bus.In16(port));
        }
        Clk(13);
        break;
    }
    case 0xEE:
    case 0xEF: { // OUT DX, AL/eAX
        const uint16_t port = static_cast<uint16_t>(m_s.r[EDX]);
        if (op == 0xEE) {
            m_bus.Out8(port, static_cast<uint8_t>(m_s.r[EAX]));
        } else if (m_op32) {
            m_bus.Out32(port, m_s.r[EAX]);
        } else {
            m_bus.Out16(port, static_cast<uint16_t>(m_s.r[EAX]));
        }
        Clk(11);
        break;
    }
    case 0xF1: // ICEBP / INT1
        IntN(1, m_s.eip);
        break;
    case 0xF4: // HLT
        m_s.halted = 1;
        Clk(5);
        break;
    case 0xF5:
        m_s.eflags ^= kCF;
        Clk(2);
        break;
    case 0xF6:
    case 0xF7:
        GroupF6F7(op);
        break;
    case 0xF8:
        m_s.eflags &= ~kCF;
        Clk(2);
        break;
    case 0xF9:
        m_s.eflags |= kCF;
        Clk(2);
        break;
    case 0xFA:
        m_s.eflags &= ~kIF;
        Clk(3);
        break;
    case 0xFB:
        m_s.eflags |= kIF;
        m_s.shadow = 2;
        Clk(3);
        break;
    case 0xFC:
        m_s.eflags &= ~kDF;
        Clk(2);
        break;
    case 0xFD:
        m_s.eflags |= kDF;
        Clk(2);
        break;
    case 0xFE:
    case 0xFF:
        GroupFEFF(op);
        break;
    default:
        RaiseUd();
    }
}

// LES, LDS, LSS, LFS, LGS: a segment:offset pair from memory
void I386::Lxs(int seg) {
    const unsigned vsz = m_op32 ? 4 : 2;
    DecodeModrm();
    if (m_rmIsReg) {
        RaiseUd();
    }
    const uint32_t off = Rd(m_eaSeg, m_eaOff, vsz);
    const uint16_t sel = static_cast<uint16_t>(Rd(m_eaSeg, EaPlus(vsz), 2));
    LoadSeg(seg, sel);
    if (seg == SS) {
        m_s.shadow = 2;
    }
    SetRegSz((m_modrm >> 3) & 7, vsz, off);
    Clk(Protected() ? 22 : 7);
}

// The x87 is not on the board: an ESC opcode is what a 386 with no 387 does with CR0.EM set (or TS: a task switch
// happened), #NM, which an OS uses to emulate. With neither set the real chip waits for a coprocessor that is not
// there; this core raises #NM then too, so a program that probes for one finds it absent.
void I386::Esc() {
    Raise(7);
}

}  // namespace spelunk
