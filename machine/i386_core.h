// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// The 386's arithmetic and its registers by size (machine/i386.h): what the interpreter (i386_ops.cpp, whose header says where
// each thing is from) and the translated code (runtime/native_i386.h) both do, so that it is one piece of code.
#pragma once

#include "i386.h"

#include <cstdint>

namespace spelunk {

namespace i386core {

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
inline constexpr ParityTable kParity;

// The significant bits of a multiplier (for the clock count of MUL/IMUL: at least 3)
inline unsigned SignificantBits(uint32_t v, unsigned size, bool isSigned) {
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

} // namespace i386core

// ---- registers ------------------------------------------------------------------------------------------------

inline uint32_t I386::GetReg(int i, unsigned size) const {
    switch (size) {
    case 1:
        return i < 4 ? (m_s.r[i] & 0xFF) : ((m_s.r[i - 4] >> 8) & 0xFF);
    case 2:
        return m_s.r[i] & 0xFFFF;
    default:
        return m_s.r[i];
    }
}

inline void I386::SetRegSz(int i, unsigned size, uint32_t v) {
    switch (size) {
    case 1:
        if (i < 4) {
            m_s.r[i] = (m_s.r[i] & 0xFFFFFF00u) | (v & 0xFF);
        } else {
            m_s.r[i - 4] = (m_s.r[i - 4] & 0xFFFF00FFu) | ((v & 0xFF) << 8);
        }
        break;
    case 2:
        m_s.r[i] = (m_s.r[i] & 0xFFFF0000u) | (v & 0xFFFF);
        break;
    default:
        m_s.r[i] = v;
        break;
    }
}

// ---- flags ----------------------------------------------------------------------------------------------------

inline void I386::SetSzp(uint32_t result, unsigned size) {
    result &= i386core::MaskOf(size);
    uint32_t f = m_s.eflags & ~(kSF | kZF | kPF);
    if (result == 0) {
        f |= kZF;
    }
    if (result & i386core::SignOf(size)) {
        f |= kSF;
    }
    if (i386core::kParity.even[result & 0xFF]) {
        f |= kPF;
    }
    m_s.eflags = f;
}

inline bool I386::Condition(int cc) const {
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
inline uint32_t I386::Alu(int op, uint32_t a, uint32_t b, unsigned size) {
    const uint32_t mask = i386core::MaskOf(size), sign = i386core::SignOf(size);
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

inline uint32_t I386::Inc(uint32_t v, unsigned size) {
    const uint32_t res = (v + 1) & i386core::MaskOf(size);
    SetFlag(kOF, res == i386core::SignOf(size));
    SetFlag(kAF, ((v ^ 1 ^ res) & 0x10) != 0);
    SetSzp(res, size);
    return res;
}

inline uint32_t I386::Dec(uint32_t v, unsigned size) {
    const uint32_t res = (v - 1) & i386core::MaskOf(size);
    SetFlag(kOF, v == i386core::SignOf(size));
    SetFlag(kAF, ((v ^ 1 ^ res) & 0x10) != 0);
    SetSzp(res, size);
    return res;
}

// ROL, ROR, RCL, RCR, SHL, SHR, SAL (an alias of SHL), SAR: op 0-7 as the group's reg field. The count is masked to
// five bits as the chip does; a count of 0 changes nothing, not even the flags. OF is the one-bit shift's definition
// for every count (the chip's value for larger counts is the manual's "undefined").
inline uint32_t I386::Shift(int op, uint32_t v, unsigned count, unsigned size) {
    count &= 31;
    if (count == 0) {
        return v;
    }
    const unsigned bits = size * 8;
    const uint32_t mask = i386core::MaskOf(size), sign = i386core::SignOf(size);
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
        const int64_t sv = i386core::SignExtend(v, size);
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
inline uint32_t I386::DoubleShift(bool right, uint32_t dst, uint32_t src, unsigned count, unsigned size) {
    count &= 31;
    if (count == 0) {
        return dst;
    }
    const uint32_t mask = i386core::MaskOf(size), sign = i386core::SignOf(size);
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

inline void I386::Mul(uint32_t src, unsigned size, bool isSigned) {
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

inline void I386::Div(uint32_t src, unsigned size, bool isSigned) {
    if ((src & i386core::MaskOf(size)) == 0) {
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
inline uint32_t I386::Imul3(uint32_t a, uint32_t b, unsigned size) {
    const int64_t prod = static_cast<int64_t>(i386core::SignExtend(a, size)) * i386core::SignExtend(b, size);
    const uint32_t res = static_cast<uint32_t>(prod) & i386core::MaskOf(size);
    const bool overflow = prod != i386core::SignExtend(res, size);
    SetFlag(kCF, overflow);
    SetFlag(kOF, overflow);
    SetSzp(res, size);
    SetFlag(kAF, false);
    return res;
}

} // namespace spelunk
