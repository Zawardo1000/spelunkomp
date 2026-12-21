// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// The Intel 80386's two-byte (0Fh) instructions and its system instructions (machine/i386.h; the one-byte ones are in
// i386_ops.cpp). Written from the Programmer's Reference Manual's instruction descriptions and clock tables (see the
// header of i386_ops.cpp for how the clocks are given) and settled against the hardware recordings (tools/i386test).
//
// The descriptor-table instructions (LGDT, LIDT, LLDT, LTR and the loads of segment registers they feed) keep what a
// game's start-up code needs: the table registers, a LDT, the selector of a TSS (no task switching), the control and
// debug registers as plain storage.
#include "i386.h"

namespace spelunk {

namespace {

constexpr uint32_t MaskOf(unsigned size) {
    return size == 1 ? 0xFFu : size == 2 ? 0xFFFFu : 0xFFFFFFFFu;
}
constexpr int32_t SignExtend(uint32_t v, unsigned size) {
    return size == 1 ? static_cast<int8_t>(v) : size == 2 ? static_cast<int16_t>(v) : static_cast<int32_t>(v);
}

} // namespace

void I386::Group0FBA() {
    // BT, BTS, BTR, BTC r/m, imm8 (reg field 4-7)
    DecodeModrm();
    const int op = ((m_modrm >> 3) & 7) - 4;
    if (op < 0) {
        RaiseUd();
    }
    const uint32_t imm = Fetch8();
    BitTest(op, imm, true);
    Clk(op == 0 ? (m_rmIsReg ? 3 : 6) : (m_rmIsReg ? 6 : 8));
}

// MOV to and from the control (CR0, CR2, CR3), debug (DR0-DR7) and test (TR6, TR7) registers. The ModR/M byte's mod
// field is ignored: the operand is always a general register. They are storage only (the 386 has no CR4; the debug
// registers do not trap).
void I386::Movcr(bool toReg, bool debug) {
    // (the opcode: 0F 20 CR->r, 22 r->CR, 21 DR->r, 23 r->DR; 24/26 for the test registers are done by the caller)
    const uint8_t modrm = Fetch8();
    const int n = (modrm >> 3) & 7;
    const int r = modrm & 7;
    if (debug) {
        if (toReg) {
            m_s.r[r] = m_s.dr[n];
            Clk(n < 4 ? 22 : 14);
        } else {
            m_s.dr[n] = m_s.r[r];
            Clk(n < 4 ? 22 : 16);
        }
        return;
    }
    if (n != 0 && n != 2 && n != 3) {
        RaiseUd();
    }
    if (toReg) {
        m_s.r[r] = m_s.cr[n];
        Clk(6);
    } else {
        // (CR0: PG, ET, TS, EM, MP, PE; the 386 reads the unused bits as 1 in 80386 steppings, here they are kept as 0)
        m_s.cr[n] = n == 0 ? (m_s.r[r] & 0x8000001Fu) : m_s.r[r];
        Clk(n == 0 ? 11 : n == 2 ? 4 : 5);
    }
}

void I386::Arpl() {
    DecodeModrm();
    const uint32_t dst = GetRm(2);
    const uint32_t src = m_s.r[(m_modrm >> 3) & 7] & 0xFFFF;
    if ((dst & 3) < (src & 3)) {
        PutRm(2, (dst & ~3u) | (src & 3));
        m_s.eflags |= kZF;
    } else {
        m_s.eflags &= ~kZF;
    }
    Clk(m_rmIsReg ? 20 : 21);
}

// LAR and LSL: the access rights or the limit of the segment a selector names; ZF says it could be had
void I386::LarLsl(bool lsl) {
    const unsigned vsz = m_op32 ? 4 : 2;
    DecodeModrm();
    const uint16_t sel = static_cast<uint16_t>(GetRm(2));
    uint32_t lo = 0, hi = 0;
    bool ok = false;
    bool found = false;
    if ((sel & 0xFFFC) != 0 && ReadDescriptor(sel, lo, hi, ok, false) && ok) {
        const uint8_t access = static_cast<uint8_t>(hi >> 8);
        const unsigned type = access & 0x1F;
        // a code or data segment, or (system) an available/busy TSS or an LDT (LAR also takes gates)
        found = (access & 0x10) || type == 1 || type == 2 || type == 3 || type == 9 || type == 0xB ||
                (!lsl && (type == 4 || type == 5 || type == 6 || type == 7 || type == 0xC || type == 0xE || type == 0xF));
        if (lsl && !(access & 0x10) && !(type == 1 || type == 2 || type == 3 || type == 9 || type == 0xB)) {
            found = false;
        }
        if (found) {
            const int reg = (m_modrm >> 3) & 7;
            if (lsl) {
                uint32_t limit = (lo & 0xFFFF) | (hi & 0xF0000);
                if (hi & 0x800000) {
                    limit = (limit << 12) | 0xFFF;
                }
                SetRegSz(reg, vsz, limit);
            } else {
                SetRegSz(reg, vsz, hi & 0x00FFFF00u);
            }
        }
    }
    SetFlag(kZF, found);
    Clk(m_rmIsReg ? (lsl ? 20 : 15) : (lsl ? 21 : 16));
}

void I386::VerrVerw(bool write) {
    DecodeModrm();
    const uint16_t sel = static_cast<uint16_t>(GetRm(2));
    uint32_t lo = 0, hi = 0;
    bool ok = false;
    bool good = false;
    if ((sel & 0xFFFC) != 0 && ReadDescriptor(sel, lo, hi, ok, false) && ok) {
        const uint8_t access = static_cast<uint8_t>(hi >> 8);
        if (access & 0x10) {
            const bool code = (access & 0x08) != 0;
            good = write ? (!code && (access & 0x02)) : (!code || (access & 0x02));
        }
    }
    SetFlag(kZF, good);
    Clk(m_rmIsReg ? (write ? 15 : 10) : (write ? 16 : 11));
}

// SLDT, STR, LLDT, LTR, VERR, VERW (protected mode only)
void I386::Group0F00() {
    if (!Protected()) {
        RaiseUd();
    }
    // (peek the reg field first: VERR and VERW decode their own operand)
    const SegCache &cs = m_s.seg[CS];
    const uint8_t next = m_s.eip <= cs.limit ? m_bus.Read8(cs.base + m_s.eip) : 0;
    const int op = (next >> 3) & 7;
    switch (op) {
    case 4:
    case 5:
        VerrVerw(op == 5);
        return;
    case 0:
    case 1: { // SLDT, STR
        DecodeModrm();
        const uint32_t sel = op == 0 ? m_s.ldtr.sel : m_s.tr.sel;
        if (m_rmIsReg) {
            SetRegSz(m_modrm & 7, m_op32 ? 4 : 2, sel);
        } else {
            Wr(m_eaSeg, m_eaOff, sel, 2);
        }
        Clk(op == 0 ? 2 : 23);
        return;
    }
    case 2: { // LLDT
        DecodeModrm();
        const uint16_t sel = static_cast<uint16_t>(GetRm(2));
        if ((sel & 0xFFFC) == 0) {
            m_s.ldtr = SegCache{0, 0, sel, 0, 0};
        } else {
            uint32_t lo = 0, hi = 0;
            bool ok = false;
            if ((sel & 4) || !ReadDescriptor(sel, lo, hi, ok, false) || !ok) {
                RaiseGp(sel & 0xFFFC);
            }
            if (((hi >> 8) & 0x1F) != 2) {
                RaiseGp(sel & 0xFFFC);
            }
            if (!(hi & 0x8000)) {
                Raise(11, true, sel & 0xFFFC);
            }
            m_s.ldtr = MakeCache(sel, lo, hi);
            m_s.ldtr.flags = kSegUsable;
        }
        Clk(20);
        return;
    }
    case 3: { // LTR
        DecodeModrm();
        const uint16_t sel = static_cast<uint16_t>(GetRm(2));
        uint32_t lo = 0, hi = 0;
        bool ok = false;
        if ((sel & 0xFFFC) == 0 || (sel & 4) || !ReadDescriptor(sel, lo, hi, ok, false) || !ok) {
            RaiseGp(sel & 0xFFFC);
        }
        const unsigned type = (hi >> 8) & 0x1F;
        if (type != 1 && type != 9) {
            RaiseGp(sel & 0xFFFC);
        }
        m_s.tr = MakeCache(sel, lo, hi);
        m_s.tr.flags = kSegUsable;
        Clk(23);
        return;
    }
    default:
        RaiseUd();
    }
}

// SGDT, SIDT, LGDT, LIDT, SMSW, LMSW
void I386::Group0F01() {
    DecodeModrm();
    const int op = (m_modrm >> 3) & 7;
    const unsigned vsz = m_op32 ? 4 : 2;
    switch (op) {
    case 0: // SGDT
    case 1: { // SIDT
        if (m_rmIsReg) {
            RaiseUd();
        }
        const Table &t = op == 0 ? m_s.gdtr : m_s.idtr;
        Wr(m_eaSeg, m_eaOff, t.limit & 0xFFFF, 2);
        Wr(m_eaSeg, m_eaOff + 2, m_op32 ? t.base : (t.base & 0x00FFFFFFu), 4);
        Clk(9);
        break;
    }
    case 2: // LGDT
    case 3: { // LIDT
        if (m_rmIsReg) {
            RaiseUd();
        }
        const uint32_t limit = Rd(m_eaSeg, m_eaOff, 2);
        uint32_t base = Rd(m_eaSeg, m_eaOff + 2, 4);
        if (!m_op32) {
            base &= 0x00FFFFFFu; // (a 16-bit operand loads 24 bits of the base)
        }
        Table &t = op == 2 ? m_s.gdtr : m_s.idtr;
        t.limit = limit;
        t.base = base;
        Clk(11);
        break;
    }
    case 4: // SMSW
        if (m_rmIsReg) {
            SetRegSz(m_modrm & 7, vsz, vsz == 4 ? m_s.cr[0] : (m_s.cr[0] & 0xFFFF));
        } else {
            Wr(m_eaSeg, m_eaOff, m_s.cr[0] & 0xFFFF, 2);
        }
        Clk(m_rmIsReg ? 2 : 3);
        break;
    case 6: { // LMSW: the low four bits of CR0 (PE can be set but not cleared)
        const uint32_t v = GetRm(2);
        m_s.cr[0] = (m_s.cr[0] & ~0xEu) | (v & 0xE) | ((m_s.cr[0] | v) & 1);
        Clk(m_rmIsReg ? 11 : 14);
        break;
    }
    default:
        RaiseUd();
    }
}

void I386::ExecuteOp0F() {
    const unsigned vsz = m_op32 ? 4 : 2;
    const uint8_t op = Fetch8();
    switch (op) {
    case 0x00:
        Group0F00();
        break;
    case 0x01:
        Group0F01();
        break;
    case 0x02:
    case 0x03:
        if (!Protected()) {
            RaiseUd();
        }
        LarLsl(op == 3);
        break;
    case 0x06: // CLTS
        m_s.cr[0] &= ~0x8u;
        Clk(6);
        break;
    case 0x20:
        Movcr(true, false);
        break;
    case 0x21:
        Movcr(true, true);
        break;
    case 0x22:
        Movcr(false, false);
        break;
    case 0x23:
        Movcr(false, true);
        break;
    case 0x24:
    case 0x26: { // MOV r32, TRn / MOV TRn, r32
        const uint8_t modrm = Fetch8();
        const int n = (modrm >> 3) & 7;
        if (n != 6 && n != 7) {
            RaiseUd();
        }
        if (op == 0x24) {
            m_s.r[modrm & 7] = m_s.tr67[n - 6];
        } else {
            m_s.tr67[n - 6] = m_s.r[modrm & 7];
        }
        Clk(12);
        break;
    }
    case 0x80 ... 0x8F: { // Jcc rel16/32
        const int32_t d = SignExtend(FetchImm(vsz), vsz);
        if (Condition(op & 15)) {
            JumpRel(d);
            Clk(8);
        } else {
            Clk(3);
        }
        break;
    }
    case 0x90 ... 0x9F: { // SETcc r/m8
        DecodeModrm();
        PutRm(1, Condition(op & 15) ? 1 : 0);
        Clk(m_rmIsReg ? 4 : 5);
        break;
    }
    case 0xA0: // PUSH FS
        Push(m_s.seg[FS].sel, vsz);
        Clk(2);
        break;
    case 0xA8: // PUSH GS
        Push(m_s.seg[GS].sel, vsz);
        Clk(2);
        break;
    case 0xA1: // POP FS
        PopSeg(FS);
        Clk(Protected() ? 22 : 7);
        break;
    case 0xA9: // POP GS
        PopSeg(GS);
        Clk(Protected() ? 22 : 7);
        break;
    case 0xA3:
    case 0xAB:
    case 0xB3:
    case 0xBB: { // BT, BTS, BTR, BTC r/m, reg
        DecodeModrm();
        const int kind = op == 0xA3 ? 0 : op == 0xAB ? 1 : op == 0xB3 ? 2 : 3;
        BitTest(kind, GetReg((m_modrm >> 3) & 7, vsz), false);
        Clk(kind == 0 ? (m_rmIsReg ? 3 : 12) : (m_rmIsReg ? 6 : 13));
        break;
    }
    case 0xA4:
    case 0xA5:
    case 0xAC:
    case 0xAD: { // SHLD, SHRD r/m, reg, imm8 / CL
        DecodeModrm();
        const unsigned count = (op & 1) ? (m_s.r[ECX] & 0xFF) : Fetch8();
        const uint32_t dst = GetRm(vsz);
        const uint32_t res = DoubleShift(op >= 0xAC, dst, GetReg((m_modrm >> 3) & 7, vsz), count, vsz);
        if ((count & 31) != 0) {
            PutRm(vsz, res);
        }
        Clk(m_rmIsReg ? 3 : 7);
        break;
    }
    case 0xAF: { // IMUL reg, r/m
        DecodeModrm();
        const int reg = (m_modrm >> 3) & 7;
        const uint32_t src = GetRm(vsz);
        SetRegSz(reg, vsz, Imul3(GetReg(reg, vsz), src, vsz));
        // (9-22 or 9-38 clocks: 6 + the significant bits of the multiplier, 3 more with memory)
        {
            uint32_t v = src;
            if (v & (vsz == 4 ? 0x80000000u : 0x8000u)) {
                v = ~v & MaskOf(vsz);
            }
            unsigned n = 0;
            while (v) {
                n++;
                v >>= 1;
            }
            Clk(6 + (n < 3 ? 3 : n) + (m_rmIsReg ? 0 : 3));
        }
        break;
    }
    case 0xB2:
        Lxs(SS);
        break;
    case 0xB4:
        Lxs(FS);
        break;
    case 0xB5:
        Lxs(GS);
        break;
    case 0xB6:
    case 0xB7:
    case 0xBE:
    case 0xBF: { // MOVZX, MOVSX reg, r/m8 / r/m16
        DecodeModrm();
        const unsigned srcSize = (op & 1) ? 2 : 1;
        uint32_t v = GetRm(srcSize);
        if (op >= 0xBE) {
            v = static_cast<uint32_t>(SignExtend(v, srcSize));
        }
        SetRegSz((m_modrm >> 3) & 7, vsz, v);
        Clk(m_rmIsReg ? 3 : 6);
        break;
    }
    case 0xBA:
        Group0FBA();
        break;
    case 0xBC:
    case 0xBD: { // BSF, BSR
        DecodeModrm();
        const int reg = (m_modrm >> 3) & 7;
        const uint32_t v = GetRm(vsz);
        if (v == 0) {
            SetFlag(kZF, true);
            Clk((op == 0xBC ? 11 : 9) + 3 * vsz * 8); // n = every bit scanned
        } else {
            unsigned n = 0;
            if (op == 0xBC) {
                while (!((v >> n) & 1)) {
                    n++;
                }
            } else {
                n = vsz * 8 - 1;
                while (!((v >> n) & 1)) {
                    n--;
                }
            }
            SetFlag(kZF, false);
            SetRegSz(reg, vsz, n);
            Clk(op == 0xBC ? 11 + 3 * n : 9 + 3 * (vsz * 8 - 1 - n)); // n = bits scanned before the one found
        }
        break;
    }
    default:
        RaiseUd();
    }
}

} // namespace spelunk
