// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// What a V25's instructions do, for the interpreter (machine/v25.cpp) and for translated code (runtime/native_v25.h) alike: one text,
// in which an instruction's bytes come from memory as it runs, or are the constants translated code was made from. So the two
// cannot differ in what an instruction does or in its clocks. Where the clocks come from: v25.cpp.
#pragma once

#include "v25.h"

#if defined(_MSC_VER) && !defined(__clang__)
#define V25_INLINE __forceinline
#else
#define V25_INLINE __attribute__((always_inline)) inline
#endif

namespace spelunk {

inline bool V25::Parity8(uint32_t v) {
    v &= 0xFF;
    v ^= v >> 4;
    v ^= v >> 2;
    v ^= v >> 1;
    return !(v & 1);
}

// The bytes of the instruction being interpreted
struct V25::FetchLive {
    uint8_t F8(V25 &c) {
        return c.Fetch8();
    }
    uint16_t F16(V25 &c) {
        return c.Fetch16();
    }
};

// ---- registers and memory --------------------------------------------------------------------------------------------

inline uint16_t V25::Bank16(int bank, int offset) const {
    const uint8_t *p = &m_s.iram[bank * 32 + offset];
    return static_cast<uint16_t>(p[0] | (p[1] << 8));
}

inline void V25::SetBank16(int bank, int offset, uint16_t v) {
    uint8_t *p = &m_s.iram[bank * 32 + offset];
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
}

inline uint16_t V25::W(int i) const {
    return Bank16(m_s.rb, 0x1E - 2 * i);
}

inline void V25::SetW(int i, uint16_t v) {
    SetBank16(m_s.rb, 0x1E - 2 * i, v);
}

// Byte registers: 0-3 are AL, CL, DL, BL and 4-7 are AH, CH, DH, BH
inline uint8_t V25::B(int i) const {
    return m_s.iram[m_s.rb * 32 + 0x1E - 2 * (i & 3) + (i >> 2)];
}

inline void V25::SetB(int i, uint8_t v) {
    m_s.iram[m_s.rb * 32 + 0x1E - 2 * (i & 3) + (i >> 2)] = v;
}

inline uint16_t V25::Sg(int i) const {
    return Bank16(m_s.rb, 0x0E - 2 * i);
}

inline void V25::SetSg(int i, uint16_t v) {
    SetBank16(m_s.rb, 0x0E - 2 * i, v);
}

inline bool V25::OnChip(uint32_t a) const {
    if (m_plain) {
        return false;
    }
    if (a == 0xFFFFF) {
        return true;
    }
    return (a & 0xFFE00) == m_s.idb && (m_s.ramen || (a & 0x100));
}

inline uint8_t V25::Rd8(uint32_t a) {
    a &= 0xFFFFF;
    if (OnChip(a)) {
        const uint32_t off = (a == 0xFFFFF && (a & 0xFFE00) != m_s.idb) ? 0x1FF : (a & 0x1FF);
        return off < 0x100 ? m_s.iram[off] : SfrRead(static_cast<uint8_t>(off));
    }
    return m_bus.Read8(a);
}

inline void V25::Wr8(uint32_t a, uint8_t v) {
    a &= 0xFFFFF;
    if (OnChip(a)) {
        const uint32_t off = (a == 0xFFFFF && (a & 0xFFE00) != m_s.idb) ? 0x1FF : (a & 0x1FF);
        if (off < 0x100) {
            m_s.iram[off] = v;
            if ((off & 0x1E) == 0x0C) {
                m_budget = 0; // (a register bank's PS)
            }
        } else {
            SfrWrite(static_cast<uint8_t>(off), v);
        }
        return;
    }
    m_bus.Write8(a, v);
}

inline uint16_t V25::Rd16(uint32_t a) {
    const uint8_t lo = Rd8(a);
    return static_cast<uint16_t>(lo | (Rd8(a + 1) << 8));
}

inline void V25::Wr16(uint32_t a, uint16_t v) {
    Wr8(a, static_cast<uint8_t>(v));
    Wr8(a + 1, static_cast<uint8_t>(v >> 8));
}

// A word at an offset in a segment: the offset wraps at 64 KB, so the high byte of a word at FFFFh is at offset 0
inline uint16_t V25::Rd16S(uint32_t base, uint16_t off) {
    const uint8_t lo = Rd8(base + off);
    return static_cast<uint16_t>(lo | (Rd8(base + static_cast<uint16_t>(off + 1)) << 8));
}

inline void V25::Wr16S(uint32_t base, uint16_t off, uint16_t v) {
    Wr8(base + off, static_cast<uint8_t>(v));
    Wr8(base + static_cast<uint16_t>(off + 1), static_cast<uint8_t>(v >> 8));
}

// The linear address of segment register `seg` and an offset; a segment prefix takes the place of DS and SS
inline uint32_t V25::Lin(int seg, uint16_t off) const {
    const int s = (m_segOverride >= 0 && (seg == DS0 || seg == SS)) ? m_segOverride : seg;
    return ((static_cast<uint32_t>(Sg(s)) << 4) + off) & 0xFFFFF;
}

inline uint8_t V25::Fetch8() {
    // (instructions are always fetched from the external bus: the chip's own RAM and registers are for data alone, so
    // the reset vector at FFFF0 is the board's memory though the chip's area is at FFE00 after reset)
    const uint8_t v = m_bus.Read8(((static_cast<uint32_t>(Sg(PS)) << 4) + m_s.ip) & 0xFFFFF);
    m_s.ip++;
    return v;
}

inline uint8_t V25::FetchOp() {
    const uint8_t v = Fetch8();
    return (m_opTable && !m_s.md) ? m_opTable[v] : v;
}

inline uint16_t V25::Fetch16() {
    const uint8_t lo = Fetch8();
    return static_cast<uint16_t>(lo | (Fetch8() << 8));
}

inline void V25::Push(uint16_t v) {
    const uint16_t sp = static_cast<uint16_t>(W(SP) - 2);
    SetW(SP, sp);
    Wr16S(static_cast<uint32_t>(Sg(SS)) << 4, sp, v);
}

inline uint16_t V25::Pop() {
    const uint16_t sp = W(SP);
    const uint16_t v = Rd16S(static_cast<uint32_t>(Sg(SS)) << 4, sp);
    SetW(SP, static_cast<uint16_t>(sp + 2));
    return v;
}

// ---- operands -----------------------------------------------------------------------------------------------------

template <class F>
V25_INLINE void V25::ComputeEa(F &f, Rm &m) {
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
        off = f.F16(*this);
        seg = DS0;
    } else if (mod == 1) {
        off = static_cast<uint16_t>(off + static_cast<int8_t>(f.F8(*this)));
    } else if (mod == 2) {
        off = static_cast<uint16_t>(off + f.F16(*this));
    }
    m.off = off;
    m.seg = static_cast<uint8_t>(seg);
    m.base = Lin(seg, 0);
    m.addr = (m.base + off) & 0xFFFFF;
}

template <class F>
V25_INLINE V25::Rm V25::DecodeRm(F &f, bool fetchEa) {
    Rm m{};
    m.modrm = f.F8(*this);
    m.reg = (m.modrm >> 3) & 7;
    m.rm = m.modrm & 7;
    m.isReg = (m.modrm >> 6) == 3;
    if (!m.isReg && fetchEa) {
        ComputeEa(f, m);
    }
    return m;
}

inline uint8_t V25::GetRm8(const Rm &m) {
    return m.isReg ? B(m.rm) : Rd8(m.addr);
}
inline uint16_t V25::GetRm16(const Rm &m) {
    return m.isReg ? W(m.rm) : Rd16S(m.base, m.off);
}
inline void V25::PutRm8(const Rm &m, uint8_t v) {
    if (m.isReg) {
        SetB(m.rm, v);
    } else {
        Wr8(m.addr, v);
    }
}
inline void V25::PutRm16(const Rm &m, uint16_t v) {
    if (m.isReg) {
        SetW(m.rm, v);
    } else {
        Wr16S(m.base, m.off, v);
    }
}
// The word after a memory operand (LES, LDS, far jumps and calls, BOUND): offset + 2 wraps in the segment
inline uint16_t V25::GetRmNext16(const Rm &m) {
    return Rd16S(m.base, static_cast<uint16_t>(m.off + 2));
}

// ---- flags and the ALU --------------------------------------------------------------------------------------------

inline void V25::SetSzp8(uint32_t r) {
    m_s.sf = (r >> 7) & 1;
    m_s.zf = (r & 0xFF) == 0;
    m_s.pf = Parity8(r);
}
inline void V25::SetSzp16(uint32_t r) {
    m_s.sf = (r >> 15) & 1;
    m_s.zf = (r & 0xFFFF) == 0;
    m_s.pf = Parity8(r);
}

// op: 0 ADD, 1 OR, 2 ADC, 3 SBB, 4 AND, 5 SUB, 6 XOR, 7 CMP (the result of CMP is the same as SUB's; the caller
// does not store it)
inline uint32_t V25::Alu8(int op, uint32_t d, uint32_t s) {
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

inline uint32_t V25::Alu16(int op, uint32_t d, uint32_t s) {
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
inline uint32_t V25::ShiftRotate(int op, uint32_t v, unsigned count, bool word, bool countIsOne) {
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

inline bool V25::Condition(int cc) const {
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

inline void V25::DivideError() {
    Interrupt(0);
}

// ---- the V25's own bit fields ---

// INS (insert a bit field from AW at ES:IY) and EXT (extract one from DS0:IX into AW). The operands are two byte
// registers (start bit, length - 1) or a register and an immediate length.
template <class F>
V25_INLINE void V25::BitField(F &f, bool insert, bool immediate) {
    const Rm m = DecodeRm(f, false);
    const unsigned start = B(m.rm) & 0x0F;
    const unsigned length = (immediate ? (f.F8(*this) & 0x0F) : (B(m.reg) & 0x0F)) + 1;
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

// ---- instruction groups -------------------------------------------------------------------------------------------

template <class F>
V25_INLINE void V25::Group80(F &f, uint8_t opcode) {
    const bool word = opcode & 1;
    const Rm m = DecodeRm(f);
    uint32_t imm;
    if (word) {
        imm = (opcode == 0x83) ? static_cast<uint16_t>(static_cast<int16_t>(static_cast<int8_t>(f.F8(*this)))) : f.F16(*this);
    } else {
        imm = f.F8(*this);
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

inline void V25::Div8(const Rm &m, bool isSigned) {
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

inline void V25::Div16(const Rm &m, bool isSigned) {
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
template <class F>
V25_INLINE void V25::GroupF6(F &f, bool word) {
    const Rm m = DecodeRm(f);
    switch (m.reg) {
    case 0:
    case 1: // TEST (1 is an alias)
        if (word) {
            const uint32_t a = GetRm16(m);
            const uint32_t r = a & f.F16(*this);
            m_s.cf = m_s.of = m_s.af = 0;
            SetSzp16(r);
            Clk(m.isReg ? 4 : 11);
        } else {
            const uint32_t a = GetRm8(m);
            const uint32_t r = a & f.F8(*this);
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

template <class F>
V25_INLINE void V25::GroupFE(F &f) {
    const Rm m = DecodeRm(f);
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

template <class F>
V25_INLINE void V25::GroupFF(F &f) {
    const Rm m = DecodeRm(f);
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
template <int OP, class F>
V25_INLINE void V25::ExecuteGroup0F(F &f) {
    const uint8_t got = f.F8(*this);
    const uint8_t op = OP < 0 ? got : static_cast<uint8_t>(OP);
    switch (op) {
    case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: case 0x16: case 0x17:
    case 0x18: case 0x19: case 0x1A: case 0x1B: case 0x1C: case 0x1D: case 0x1E: case 0x1F: {
        // TEST1, CLR1, SET1, NOT1 (bit number from CL, or an immediate)
        const bool word = op & 1;
        const bool imm = op >= 0x18;
        const Rm m = DecodeRm(f);
        uint32_t v = word ? GetRm16(m) : GetRm8(m);
        const unsigned bit = (imm ? f.F8(*this) : B(1)) & (word ? 0xF : 7);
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
        const Rm m = DecodeRm(f);
        // (the hardware also moves AL's low nibble to its high one)
        const uint32_t v = (static_cast<uint32_t>(GetRm8(m)) << 4) | (B(0) & 0x0F);
        const uint8_t al = static_cast<uint8_t>((B(0) << 4) | ((v >> 8) & 0x0F));
        PutRm8(m, static_cast<uint8_t>(v));
        SetB(0, al);
        Clk(m.isReg ? 17 : 21);
        return;
    }
    case 0x2A: { // ROR4
        const Rm m = DecodeRm(f);
        const uint32_t v = GetRm8(m);
        const uint32_t out = ((B(0) & 0x0F) << 4) | (v >> 4);
        PutRm8(m, static_cast<uint8_t>(out));
        SetB(0, static_cast<uint8_t>(v)); // (AL takes the whole of the old byte)
        Clk(m.isReg ? 21 : 27);
        return;
    }
    case 0x2D: { // BRKCS reg16: software register bank switch
        const Rm m = DecodeRm(f, false);
        if (m.isReg) {
            BankSwitch(W(m.rm) & 7);
        }
        Clk(15);
        return;
    }
    case 0x31: BitField(f, true, false); return;
    case 0x33: BitField(f, false, false); return;
    case 0x39: BitField(f, true, true); return;
    case 0x3B: BitField(f, false, true); return;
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
        const Rm m = DecodeRm(f, false);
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
        const Rm m = DecodeRm(f, false);
        const unsigned bank = m.isReg ? (W(m.rm) & 7) : 0;
        SetBank16(bank, 0x0A, Sg(SS));
        SetBank16(bank, 0x16, W(SP));
        Clk(11);
        return;
    }
    case 0x9C: { // BTCLR sfr, bit, rel8: branch if the bit of the register is set, and clear it
        const uint8_t sfr = f.F8(*this);
        const unsigned bit = f.F8(*this) & 7;
        const int8_t disp = static_cast<int8_t>(f.F8(*this));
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
        f.F8(*this);
        Clk(50);
        return;
    default: // unknown: does nothing
        Clk(10);
        return;
    }
}

// What an opcode does: OP is the opcode where it is known as the code is made (translated code: 0F and its second byte are 0Fxx),
// -1 where it is `live`, just fetched
template <int OP, class F>
V25_INLINE void V25::ExecuteOp(F &f, uint8_t live, int repKind) {
    const uint8_t op = OP < 0 ? live : static_cast<uint8_t>(OP > 0xFF ? OP >> 8 : OP);
    // 00-3F: the eight ALU operations in six forms, and what is left in the gaps
    if (op < 0x40 && (op & 7) < 6) {
        const int alu = (op >> 3) & 7;
        switch (op & 7) {
        case 0: {
            const Rm m = DecodeRm(f);
            const uint32_t r = Alu8(alu, GetRm8(m), B(m.reg));
            if (alu != 7) {
                PutRm8(m, static_cast<uint8_t>(r));
            }
            Clk(m.isReg ? 2 : (alu == 7 ? 9 : 11));
            return;
        }
        case 1: {
            const Rm m = DecodeRm(f);
            const uint32_t r = Alu16(alu, GetRm16(m), W(m.reg));
            if (alu != 7) {
                PutRm16(m, static_cast<uint16_t>(r));
            }
            Clk(m.isReg ? 2 : (alu == 7 ? 11 : 15));
            return;
        }
        case 2: {
            const Rm m = DecodeRm(f);
            const uint32_t r = Alu8(alu, B(m.reg), GetRm8(m));
            if (alu != 7) {
                SetB(m.reg, static_cast<uint8_t>(r));
            }
            Clk(m.isReg ? 2 : 9);
            return;
        }
        case 3: {
            const Rm m = DecodeRm(f);
            const uint32_t r = Alu16(alu, W(m.reg), GetRm16(m));
            if (alu != 7) {
                SetW(m.reg, static_cast<uint16_t>(r));
            }
            Clk(m.isReg ? 2 : 11);
            return;
        }
        case 4: {
            const uint32_t r = Alu8(alu, B(0), f.F8(*this));
            if (alu != 7) {
                SetB(0, static_cast<uint8_t>(r));
            }
            Clk(5);
            return;
        }
        default: {
            const uint32_t imm = f.F16(*this);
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
    case 0x0F: ExecuteGroup0F < OP < 0 ? -1 : (OP & 0xFF) > (f); return;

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
        const Rm m = DecodeRm(f);
        const int16_t low = static_cast<int16_t>(GetRm16(m));
        const int16_t high = static_cast<int16_t>(m.isReg ? low : GetRmNext16(m));
        const int16_t v = static_cast<int16_t>(W(m.reg));
        if (v < low || v > high) {
            Interrupt(5);
        }
        Clk(29);
        return;
    }
    case 0x68: Push(f.F16(*this)); Clk(14); return;
    case 0x69:
    case 0x6B: {
        const Rm m = DecodeRm(f);
        const int32_t a = static_cast<int16_t>(GetRm16(m));
        const int32_t b = (op == 0x69) ? static_cast<int16_t>(f.F16(*this)) : static_cast<int8_t>(f.F8(*this));
        const int32_t r = a * b;
        SetW(m.reg, static_cast<uint16_t>(r));
        Alu16(0, static_cast<uint16_t>(r), static_cast<uint16_t>(r)); // (S, Z, A and P are those of the low half doubled)
        m_s.cf = m_s.of = (r != static_cast<int16_t>(r));
        Clk(op == 0x69 ? (m.isReg ? 40 : 47) : (m.isReg ? 39 : 46));
        return;
    }
    case 0x6A: Push(static_cast<uint16_t>(static_cast<int16_t>(static_cast<int8_t>(f.F8(*this))))); Clk(13); return;
    case 0x6C: case 0x6D: case 0x6E: case 0x6F:
    case 0xA4: case 0xA5: case 0xA6: case 0xA7: case 0xAA: case 0xAB: case 0xAC: case 0xAD: case 0xAE: case 0xAF:
        StringOp(op, repKind, m_segOverride);
        return;

    case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x76: case 0x77:
    case 0x78: case 0x79: case 0x7A: case 0x7B: case 0x7C: case 0x7D: case 0x7E: case 0x7F: {
        const int8_t d = static_cast<int8_t>(f.F8(*this));
        if (Condition(op & 0xF)) {
            m_s.ip = static_cast<uint16_t>(m_s.ip + d);
            Clk(15);
        } else {
            Clk(8);
        }
        return;
    }

    case 0x80: case 0x81: case 0x82: case 0x83: Group80(f, op); return;
    case 0x84: {
        const Rm m = DecodeRm(f);
        Alu8(4, GetRm8(m), B(m.reg));
        Clk(m.isReg ? 4 : 11);
        return;
    }
    case 0x85: {
        const Rm m = DecodeRm(f);
        Alu16(4, GetRm16(m), W(m.reg));
        Clk(m.isReg ? 4 : 13);
        return;
    }
    case 0x86: {
        const Rm m = DecodeRm(f);
        const uint8_t a = GetRm8(m), b = B(m.reg);
        SetB(m.reg, a);
        PutRm8(m, b);
        Clk(m.isReg ? 3 : 13);
        return;
    }
    case 0x87: {
        const Rm m = DecodeRm(f);
        const uint16_t a = GetRm16(m), b = W(m.reg);
        SetW(m.reg, a);
        PutRm16(m, b);
        Clk(m.isReg ? 3 : 17);
        return;
    }
    case 0x88: {
        const Rm m = DecodeRm(f);
        PutRm8(m, B(m.reg));
        Clk(m.isReg ? 2 : 7);
        return;
    }
    case 0x89: {
        const Rm m = DecodeRm(f);
        PutRm16(m, W(m.reg));
        Clk(m.isReg ? 2 : 9);
        return;
    }
    case 0x8A: {
        const Rm m = DecodeRm(f);
        SetB(m.reg, GetRm8(m));
        Clk(m.isReg ? 2 : 9);
        return;
    }
    case 0x8B: {
        const Rm m = DecodeRm(f);
        SetW(m.reg, GetRm16(m));
        Clk(m.isReg ? 2 : 11);
        return;
    }
    case 0x8C: { // MOV r/m, sreg (only the low two bits of the register field count)
        const Rm m = DecodeRm(f);
        // the segment register numbers: ES 0, CS 1, SS 2, DS 3 (the V25's SegReg order is DS1, PS, SS, DS0)
        PutRm16(m, Sg(m.reg & 3));
        Clk(m.isReg ? 3 : 10);
        return;
    }
    case 0x8D: { // LEA
        const Rm m = DecodeRm(f);
        if (!m.isReg) {
            SetW(m.reg, m.off);
        }
        Clk(5);
        return;
    }
    case 0x8E: { // MOV sreg, r/m
        const Rm m = DecodeRm(f);
        const uint16_t v = GetRm16(m);
        SetSg(m.reg & 3, v);
        m_s.shadow = 1;
        Clk(m.isReg ? 4 : 13);
        return;
    }
    case 0x8F: { // POP r/m (the address is worked out after the pop)
        const uint16_t v = Pop();
        const Rm m = DecodeRm(f);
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
        const uint16_t off = f.F16(*this);
        const uint16_t seg = f.F16(*this);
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
    case 0xA0: SetB(0, Rd8(Lin(DS0, f.F16(*this)))); Clk(9); return;
    case 0xA1: SetW(AW, Rd16S(Lin(DS0, 0), f.F16(*this))); Clk(11); return;
    case 0xA2: Wr8(Lin(DS0, f.F16(*this)), B(0)); Clk(7); return;
    case 0xA3: Wr16S(Lin(DS0, 0), f.F16(*this), W(AW)); Clk(9); return;
    case 0xA8: Alu8(4, B(0), f.F8(*this)); Clk(5); return;
    case 0xA9: Alu16(4, W(AW), f.F16(*this)); Clk(6); return;
    case 0xB0: case 0xB1: case 0xB2: case 0xB3: case 0xB4: case 0xB5: case 0xB6: case 0xB7:
        SetB(op & 7, f.F8(*this));
        Clk(5);
        return;
    case 0xB8: case 0xB9: case 0xBA: case 0xBB: case 0xBC: case 0xBD: case 0xBE: case 0xBF:
        SetW(op & 7, f.F16(*this));
        Clk(6);
        return;

    case 0xC0: case 0xC1: case 0xD0: case 0xD1: case 0xD2: case 0xD3: {
        const bool word = op & 1;
        const Rm m = DecodeRm(f);
        const uint32_t v = word ? GetRm16(m) : GetRm8(m);
        unsigned count;
        bool one = false;
        if (op < 0xD0) {
            count = f.F8(*this);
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
        const uint16_t n = f.F16(*this);
        m_s.ip = Pop();
        SetW(SP, static_cast<uint16_t>(W(SP) + n));
        Clk(20);
        return;
    }
    case 0xC3: m_s.ip = Pop(); Clk(20); return;
    case 0xC4: // LES
    case 0xC5: { // LDS
        const Rm m = DecodeRm(f);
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
        const Rm m = DecodeRm(f);
        const uint8_t v = f.F8(*this);
        PutRm8(m, v);
        Clk(m.isReg ? 5 : 8);
        return;
    }
    case 0xC7: {
        const Rm m = DecodeRm(f);
        const uint16_t v = f.F16(*this);
        PutRm16(m, v);
        Clk(m.isReg ? 6 : 8);
        return;
    }
    case 0xC8: { // ENTER
        const uint16_t size = f.F16(*this);
        const unsigned level = f.F8(*this);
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
        const uint16_t n = f.F16(*this);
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
    case 0xCD: Interrupt(f.F8(*this)); Clk(56); return;
    case 0xCE:
        if (m_s.of) {
            Interrupt(4);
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
        const uint8_t base = f.F8(*this);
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
        f.F8(*this);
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
            Interrupt(f.F8(*this));
            m_s.md = 1;
            Clk(56);
            return;
        }
        [[fallthrough]];
    case 0xD8: case 0xD9: case 0xDA: case 0xDB: case 0xDC: case 0xDD: case 0xDE: case 0xDF:
    case 0x66: case 0x67: { // coprocessor escapes (and the undefined 63): the operand is read and nothing else happens
        const Rm m = DecodeRm(f);
        if (!m.isReg) {
            Rd8(m.addr);
        }
        Clk(2);
        return;
    }

    case 0xE0: case 0xE1: case 0xE2: case 0xE3: {
        const int8_t d = static_cast<int8_t>(f.F8(*this));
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
    case 0xE4: SetB(0, m_bus.In8(f.F8(*this))); Clk(14); return;
    case 0xE5: {
        const uint8_t port = f.F8(*this);
        const uint8_t lo = m_bus.In8(port);
        SetW(AW, static_cast<uint16_t>(lo | (m_bus.In8(static_cast<uint16_t>(port + 1)) << 8)));
        Clk(16);
        return;
    }
    case 0xE6: m_bus.Out8(f.F8(*this), B(0)); Clk(10); return;
    case 0xE7: {
        const uint8_t port = f.F8(*this);
        m_bus.Out8(port, B(0));
        m_bus.Out8(static_cast<uint16_t>(port + 1), B(4));
        Clk(10);
        return;
    }
    case 0xE8: {
        const uint16_t d = f.F16(*this);
        Push(m_s.ip);
        m_s.ip = static_cast<uint16_t>(m_s.ip + d);
        Clk(22);
        return;
    }
    case 0xE9: {
        const uint16_t d = f.F16(*this);
        m_s.ip = static_cast<uint16_t>(m_s.ip + d);
        Clk(12);
        return;
    }
    case 0xEA: {
        const uint16_t off = f.F16(*this);
        const uint16_t seg = f.F16(*this);
        m_s.ip = off;
        SetSg(PS, seg);
        Clk(15);
        return;
    }
    case 0xEB: {
        const int8_t d = static_cast<int8_t>(f.F8(*this));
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
            Interrupt(f.F8(*this));
            m_s.md = 0;
            Clk(56);
        } else {
            Clk(2);
        }
        return;
    case 0xF4: m_s.halted = 1; Clk(2); return;
    case 0xF5: m_s.cf = !m_s.cf; Clk(2); return;
    case 0xF6: GroupF6(f, false); return;
    case 0xF7: GroupF6(f, true); return;
    case 0xF8: m_s.cf = 0; Clk(2); return;
    case 0xF9: m_s.cf = 1; Clk(2); return;
    case 0xFA: m_s.ie = 0; Clk(4); return;
    case 0xFB: m_s.ie = 1; m_s.shadow = 1; Clk(12); return;
    case 0xFC: m_s.df = 0; Clk(2); return;
    case 0xFD: m_s.df = 1; Clk(2); return;
    case 0xFE: GroupFE(f); return;
    case 0xFF: GroupFF(f); return;
    default: Clk(10); return;
    }
}

} // namespace spelunk
