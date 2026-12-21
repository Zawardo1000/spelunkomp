// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// The Intel 80386 (machine/i386.h): the machine around the instructions: registers, memory and segments, descriptors,
// interrupts and exceptions, and the system instructions. The instructions themselves are in i386_ops.cpp.
//
// Written from Intel's documents: the 80386 Programmer's Reference Manual (1986, and the 1990 edition 230985-003: the
// instruction set, the protected mode chapters, the exception and interrupt tables) and the Intel386 DX datasheet
// (240430). The behaviour real chips have where the manuals say "undefined" (the flags above all) is settled against
// the hardware recordings of SingleStepTests' 80386 suite (a 386EX in real mode; tools/i386test). MAME's i386 core
// (src/devices/cpu/i386, BSD-3-Clause) was read for what the chips do in the corners the manuals do not say; none of
// its code or tables is used.
//
// Real mode keeps the segment limit and attributes a register had (a load only sets the base to selector * 16), as the
// 386 does, so "unreal mode" works. Protected mode is ring 0 only (see the header for what is left out).
#include "i386.h"

#include <cstring>

#include "../runtime/state.h"

namespace spelunk {

// ---- construction ---------------------------------------------------------------------------------------------

I386::I386(I386Bus &bus)
    : m_bus(bus) {
    memset(&m_s, 0, sizeof(m_s));
    Reset();
}

void I386::Raise(uint8_t vector, bool hasError, uint32_t error) {
    throw Fault{vector, hasError, error};
}

void I386::SetRealSeg(int seg, uint16_t sel) {
    SegCache &s = m_s.seg[seg];
    s.sel = sel;
    s.base = static_cast<uint32_t>(sel) << 4;
    // (the limit and the attributes stay as they were, as on the chip; a segment that was a null selector comes back
    // usable)
    s.flags |= kSegUsable;
    if (seg != CS) {
        s.flags |= kSegRead | kSegWrite;
    }
}

void I386::SetSegRealMode(int s, uint16_t sel) {
    SetRealSeg(s, sel);
}

void I386::Reset() {
    memset(&m_s, 0, sizeof(m_s));
    for (int i = 0; i < 6; i++) {
        SegCache &s = m_s.seg[i];
        s.sel = 0;
        s.base = 0;
        s.limit = 0xFFFF;
        s.flags = kSegUsable | kSegRead | kSegWrite;
        s.access = 0x93;
    }
    m_s.seg[CS].sel = 0xF000;
    m_s.seg[CS].base = 0xFFFF0000u;
    m_s.seg[CS].flags = kSegUsable | kSegRead | kSegCode;
    m_s.seg[CS].access = 0x9B;
    m_s.eip = 0xFFF0;
    m_s.eflags = 2;
    m_s.gdtr = {0, 0xFFFF};
    m_s.idtr = {0, 0x3FF};
    m_s.ldtr = {0, 0, 0, 0, 0};
    m_s.tr = {0, 0, 0, 0, 0};
    m_s.cr[0] = 0x10;  // ET
    m_s.dr[6] = 0xFFFF0FF0u;
    m_s.dr[7] = 0;
    m_s.r[EDX] = 0x00000303;  // component identifier: 386DX, stepping D1
    m_s.repCont = 0;
    m_segOverride = -1;
}

// ---- memory ---------------------------------------------------------------------------------------------------
//
// A segment access is checked against the cached limit (for the whole width of the access) and, in protected mode,
// that the segment is usable and, for a write, writable (for a read, readable). Failing is #GP(0), or #SS(0) for the
// stack segment. Real mode only checks the limit: the 386 keeps 64 KB (FFFFh) there unless a program set another in
// protected mode first.

uint32_t I386::CheckAccess(int seg, uint32_t offset, unsigned size, bool write) {
    const SegCache &s = m_s.seg[seg];
    const uint32_t last = offset + size - 1;
    if (m_s.cr[0] & 1) {
        if (!(s.flags & kSegUsable) || !(s.flags & (write ? kSegWrite : kSegRead))) {
            Raise(seg == SS ? 12 : 13, true, 0);
        }
        if (s.flags & kSegExpandDown) {
            const uint32_t top = (s.flags & kSegBig) ? 0xFFFFFFFFu : 0xFFFFu;
            if (offset <= s.limit || last > top || last < offset) {
                Raise(seg == SS ? 12 : 13, true, 0);
            }
            return s.base + offset;
        }
    }
    if (last > s.limit || last < offset) {
        Raise(seg == SS ? 12 : 13, true, 0);
    }
    return s.base + offset;
}

uint32_t I386::RdPhys(uint32_t address, unsigned size) {
    switch (size) {
    case 1:
        return m_bus.Read8(address);
    case 2:
        return m_bus.Read16(address);
    default:
        return m_bus.Read32(address);
    }
}

void I386::WrPhys(uint32_t address, uint32_t value, unsigned size) {
    switch (size) {
    case 1:
        m_bus.Write8(address, static_cast<uint8_t>(value));
        break;
    case 2:
        m_bus.Write16(address, static_cast<uint16_t>(value));
        break;
    default:
        m_bus.Write32(address, value);
        break;
    }
}

uint32_t I386::Rd(int seg, uint32_t offset, unsigned size) {
    return RdPhys(CheckAccess(seg, offset, size, false), size);
}

void I386::Wr(int seg, uint32_t offset, uint32_t value, unsigned size) {
    WrPhys(CheckAccess(seg, offset, size, true), value, size);
}

uint8_t I386::Fetch8() {
    const SegCache &cs = m_s.seg[CS];
    const uint32_t off = m_s.eip;
    if (off > cs.limit || (++m_insnLen > 15)) {
        Raise(13, true, 0);
    }
    m_s.eip = off + 1;
    return m_bus.Read8(cs.base + off);
}

uint16_t I386::Fetch16() {
    const uint16_t lo = Fetch8();
    return static_cast<uint16_t>(lo | (Fetch8() << 8));
}

uint32_t I386::Fetch32() {
    const uint32_t lo = Fetch16();
    return lo | (static_cast<uint32_t>(Fetch16()) << 16);
}

uint32_t I386::FetchImm(unsigned size) {
    return size == 1 ? Fetch8() : size == 2 ? Fetch16() : Fetch32();
}

uint32_t I386::StackPtr() const {
    return Is32Stack() ? m_s.r[ESP] : (m_s.r[ESP] & 0xFFFF);
}

void I386::SetStackPtr(uint32_t value) {
    if (Is32Stack()) {
        m_s.r[ESP] = value;
    } else {
        m_s.r[ESP] = (m_s.r[ESP] & 0xFFFF0000u) | (value & 0xFFFF);
    }
}

void I386::Push(uint32_t value, unsigned size) {
    uint32_t sp = StackPtr() - size;
    if (!Is32Stack()) {
        sp &= 0xFFFF;
    }
    Wr(SS, sp, value, size);
    SetStackPtr(sp);
}

uint32_t I386::Pop(unsigned size) {
    const uint32_t sp = StackPtr();
    const uint32_t v = Rd(SS, sp, size);
    SetStackPtr(Is32Stack() ? sp + size : ((sp + size) & 0xFFFF));
    return v;
}

// ---- registers and operands -----------------------------------------------------------------------------------

uint32_t I386::GetReg(int i, unsigned size) const {
    switch (size) {
    case 1:
        return i < 4 ? (m_s.r[i] & 0xFF) : ((m_s.r[i - 4] >> 8) & 0xFF);
    case 2:
        return m_s.r[i] & 0xFFFF;
    default:
        return m_s.r[i];
    }
}

void I386::SetRegSz(int i, unsigned size, uint32_t v) {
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

// Reads the ModR/M byte and what follows it (SIB, displacement) and works out the effective address: the offset in
// m_eaOff and the segment register it is relative to in m_eaSeg (the default is DS, SS for addresses based on EBP or
// ESP, the segment override prefix's if there is one).
//
// 32-bit addressing: a SIB byte whose index field is 4 (none) with a scale other than 1 is one the manual leaves out
// ("reserved") and the chip takes as the base register scaled (the recordings show this).
void I386::DecodeModrm() {
    m_modrm = Fetch8();
    const unsigned mod = m_modrm >> 6;
    const unsigned rm = m_modrm & 7;
    if (mod == 3) {
        m_rmIsReg = true;
        return;
    }
    m_rmIsReg = false;
    int defSeg = DS;
    uint32_t off;
    if (m_addr32) {
        if (rm == 4) {
            const uint8_t sib = Fetch8();
            const unsigned ss = sib >> 6;
            const unsigned idx = (sib >> 3) & 7;
            const unsigned base = sib & 7;
            uint32_t baseVal = 0;
            if (base == 5 && mod == 0) {
                baseVal = 0;
            } else {
                baseVal = m_s.r[base];
                if (base == 4 || base == 5) {
                    defSeg = SS;
                }
            }
            if (idx == 4) {
                off = baseVal << ss;
            } else {
                off = baseVal + (m_s.r[idx] << ss);
            }
            if (base == 5 && mod == 0) {
                off += Fetch32();
            }
        } else if (rm == 5 && mod == 0) {
            off = Fetch32();
        } else {
            off = m_s.r[rm];
            if (rm == 5) {
                defSeg = SS;
            }
        }
        if (mod == 1) {
            off += static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(Fetch8())));
        } else if (mod == 2) {
            off += Fetch32();
        }
    } else {
        const uint32_t bx = m_s.r[EBX], bp = m_s.r[EBP], si = m_s.r[ESI], di = m_s.r[EDI];
        switch (rm) {
        case 0:
            off = bx + si;
            break;
        case 1:
            off = bx + di;
            break;
        case 2:
            off = bp + si;
            defSeg = SS;
            break;
        case 3:
            off = bp + di;
            defSeg = SS;
            break;
        case 4:
            off = si;
            break;
        case 5:
            off = di;
            break;
        case 6:
            if (mod == 0) {
                off = Fetch16();
            } else {
                off = bp;
                defSeg = SS;
            }
            break;
        default:
            off = bx;
            break;
        }
        if (mod == 1) {
            off += static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(Fetch8())));
        } else if (mod == 2) {
            off += static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(Fetch16())));
        }
        off &= 0xFFFF;
    }
    m_eaOff = off;
    m_eaSeg = m_segOverride >= 0 ? m_segOverride : defSeg;
}

uint32_t I386::GetRm(unsigned size) {
    if (m_rmIsReg) {
        return GetReg(m_modrm & 7, size);
    }
    return Rd(m_eaSeg, m_eaOff, size);
}

void I386::PutRm(unsigned size, uint32_t v) {
    if (m_rmIsReg) {
        SetRegSz(m_modrm & 7, size, v);
    } else {
        Wr(m_eaSeg, m_eaOff, v, size);
    }
}

// ---- segments and descriptors ---------------------------------------------------------------------------------

I386::SegCache I386::MakeCache(uint16_t selector, uint32_t lo, uint32_t hi) const {
    SegCache c;
    c.sel = selector;
    c.base = (lo >> 16) | ((hi & 0xFF) << 16) | (hi & 0xFF000000u);
    uint32_t limit = (lo & 0xFFFF) | (hi & 0x000F0000u);
    if (hi & 0x00800000u) {
        limit = (limit << 12) | 0xFFF;
    }
    c.limit = limit;
    c.access = static_cast<uint8_t>(hi >> 8);
    c.flags = kSegUsable;
    if (hi & 0x00400000u) {
        c.flags |= kSegBig;
    }
    if (c.access & 0x08) { // code
        c.flags |= kSegCode;
        if (c.access & 0x02) {
            c.flags |= kSegRead;
        }
    } else {
        c.flags |= kSegRead;
        if (c.access & 0x02) {
            c.flags |= kSegWrite;
        }
        if (c.access & 0x04) {
            c.flags |= kSegExpandDown;
        }
    }
    return c;
}

// Reads the descriptor a selector names from the GDT or the LDT. `ok` is false for a selector past the table's limit
// (or an LDT that is not there); the caller raises the fault it needs.
bool I386::ReadDescriptor(uint16_t selector, uint32_t &lo, uint32_t &hi, bool &ok, bool forSs) {
    const Table *table = nullptr;
    Table ldt{m_s.ldtr.base, m_s.ldtr.limit};
    if (selector & 4) {
        if (!(m_s.ldtr.flags & kSegUsable)) {
            ok = false;
            return false;
        }
        table = &ldt;
    } else {
        table = &m_s.gdtr;
    }
    const uint32_t index = selector & 0xFFF8u;
    if (index + 7 > table->limit) {
        ok = false;
        return false;
    }
    lo = m_bus.Read32(table->base + index);
    hi = m_bus.Read32(table->base + index + 4);
    ok = true;
    return true;
}

void I386::LoadSeg(int seg, uint16_t selector) {
    if (!(m_s.cr[0] & 1)) {
        SetRealSeg(seg, selector);
        return;
    }
    const uint32_t errSel = selector & 0xFFFCu;
    if (errSel == 0) {
        if (seg == SS || seg == CS) {
            Raise(13, true, 0);
        }
        SegCache &c = m_s.seg[seg];
        c.sel = selector;
        c.base = 0;
        c.limit = 0;
        c.flags = 0;
        c.access = 0;
        return;
    }
    uint32_t lo = 0, hi = 0;
    bool ok = false;
    if (!ReadDescriptor(selector, lo, hi, ok, seg == SS) || !ok) {
        Raise(13, true, errSel);
    }
    const uint8_t access = static_cast<uint8_t>(hi >> 8);
    if (!(access & 0x10)) { // a system descriptor
        Raise(13, true, errSel);
    }
    const bool code = (access & 0x08) != 0;
    if (seg == SS) {
        if (code || !(access & 0x02)) {
            Raise(13, true, errSel);
        }
    } else if (code && !(access & 0x02)) {
        Raise(13, true, errSel);
    }
    if (!(access & 0x80)) {
        Raise(seg == SS ? 12 : 11, true, errSel);
    }
    if (!(access & 1)) {
        const uint32_t addr = ((selector & 4) ? m_s.ldtr.base : m_s.gdtr.base) + (selector & 0xFFF8u) + 5;
        m_bus.Write8(addr, access | 1);
        hi |= 0x100;
    }
    m_s.seg[seg] = MakeCache(selector, lo, hi);
}

// A new code segment for a far transfer in protected mode (JMP/CALL/RET/IRET/interrupt gates): the descriptor must be
// a present code segment (conforming or not; the privilege rules are not applied)
void I386::LoadCsDescriptor(uint16_t selector) {
    const uint32_t errSel = selector & 0xFFFCu;
    if (errSel == 0) {
        Raise(13, true, 0);
    }
    uint32_t lo = 0, hi = 0;
    bool ok = false;
    if (!ReadDescriptor(selector, lo, hi, ok, false) || !ok) {
        Raise(13, true, errSel);
    }
    const uint8_t access = static_cast<uint8_t>(hi >> 8);
    if ((access & 0x18) != 0x18) { // not a code segment (a gate, a TSS: not supported)
        Raise(13, true, errSel);
    }
    if (!(access & 0x80)) {
        Raise(11, true, errSel);
    }
    if (!(access & 1)) {
        const uint32_t addr = ((selector & 4) ? m_s.ldtr.base : m_s.gdtr.base) + (selector & 0xFFF8u) + 5;
        m_bus.Write8(addr, access | 1);
        hi |= 0x100;
    }
    m_s.seg[CS] = MakeCache(selector, lo, hi);
}

// ---- interrupts and exceptions --------------------------------------------------------------------------------
//
// Real mode: the vector's four bytes at IDTR.base + 4 * vector are the new IP and CS; FLAGS, CS and IP (16 bits
// each) are pushed on the way, IF and TF cleared. Protected mode (Programmer's Reference chapter 9): an 8-byte gate
// in the IDT, an interrupt gate (type 6 or Eh: clears IF) or a trap gate (7 or Fh: leaves it); the 32-bit gates push
// EFLAGS, CS, EIP and the error code as doublewords, the 16-bit ones as words. Task gates and a change of privilege
// level (stack switch) are not supported (the CPU is ring 0 and gates to other code run on the current stack).

void I386::DeliverInterrupt(uint8_t vector, uint32_t returnEip, bool hasError, uint32_t error) {
    deliveries++;
    if (!(m_s.cr[0] & 1)) {
        const uint32_t entry = static_cast<uint32_t>(vector) * 4;
        if (entry + 3 > m_s.idtr.limit) {
            Raise(13, false, 0);
        }
        const uint32_t ip = m_bus.Read16(m_s.idtr.base + entry);
        const uint16_t cs = m_bus.Read16(m_s.idtr.base + entry + 2);
        Push(m_s.eflags & 0xFFFF, 2);
        Push(m_s.seg[CS].sel, 2);
        Push(returnEip & 0xFFFF, 2);
        m_s.eflags &= ~(kIF | kTF);
        SetRealSeg(CS, cs);
        m_s.eip = ip;
        return;
    }
    const uint32_t entry = static_cast<uint32_t>(vector) * 8;
    if (entry + 7 > m_s.idtr.limit) {
        Raise(13, true, entry + 2);
    }
    const uint32_t lo = m_bus.Read32(m_s.idtr.base + entry);
    const uint32_t hi = m_bus.Read32(m_s.idtr.base + entry + 4);
    const unsigned type = (hi >> 8) & 0x1F;
    if (type != 0x06 && type != 0x07 && type != 0x0E && type != 0x0F) {
        Raise(13, true, entry + 2); // (a task gate or something that is no gate)
    }
    if (!(hi & 0x8000)) {
        Raise(11, true, entry + 2);
    }
    const bool gate32 = (type & 8) != 0;
    const uint16_t selector = static_cast<uint16_t>(lo >> 16);
    const uint32_t offset = gate32 ? ((lo & 0xFFFF) | (hi & 0xFFFF0000u)) : (lo & 0xFFFF);
    const SegCache oldCs = m_s.seg[CS];
    LoadCsDescriptor(selector);
    const SegCache newCs = m_s.seg[CS];
    m_s.seg[CS] = oldCs; // (the pushes below may fault; CS changes when they are done)
    const unsigned size = gate32 ? 4 : 2;
    Push(m_s.eflags, size);
    Push(oldCs.sel, size);
    Push(returnEip, size);
    if (hasError) {
        Push(error, size);
    }
    m_s.seg[CS] = newCs;
    m_s.eip = offset;
    m_s.eflags &= ~(kTF | kNT | kRF | kVM);
    if (!(type & 1)) {
        m_s.eflags &= ~kIF;
    }
}

// An exception: the registers go back to what they were when the instruction began (it can be run again) and the
// handler is entered with the instruction's address pushed. A fault while that is going on is a double fault; one
// in the double fault's delivery shuts the processor down.
void I386::TakeFault(const Fault &first) {
    memcpy(m_s.r, m_savedR, sizeof(m_s.r));
    m_s.eflags = m_savedFlags;
    Fault f = first;
    for (int depth = 0;; depth++) {
        try {
            DeliverInterrupt(f.vector, m_startEip, f.hasError && (m_s.cr[0] & 1), f.error);
            return;
        } catch (const Fault &) {
            if (depth >= 2 || f.vector == 8) {
                m_s.shutdown = 1;
                m_s.halted = 1;
                return;
            }
            f = Fault{8, true, 0};
        }
    }
}

void I386::SetIrq(int line, bool on) {
    if (line == 0) {
        m_s.irqLine = on;
    } else {
        if (on && !m_s.nmiPin) {
            m_s.nmiPending = 1;
        }
        m_s.nmiPin = on;
    }
}

// Takes a pending interrupt if there is one that can be (NMI first; INTR when IF is set; both wait one instruction
// after STI and after a load of SS). The return address is the next instruction's.
bool I386::CheckInterrupts() {
    if (m_s.shadow) {
        return false;
    }
    int vector = -1;
    if (m_s.nmiPending) {
        m_s.nmiPending = 0;
        vector = 2;
    } else if (m_s.irqLine && (m_s.eflags & kIF)) {
        vector = m_bus.IrqAcknowledge();
    }
    if (vector < 0) {
        return false;
    }
    m_s.halted = 0;
    memcpy(m_savedR, m_s.r, sizeof(m_savedR));
    m_savedFlags = m_s.eflags;
    m_startEip = m_s.eip;
    try {
        DeliverInterrupt(static_cast<uint8_t>(vector), m_s.eip, false, 0);
    } catch (const Fault &f) {
        TakeFault(f);
    }
    // (an interrupt is about as long as INT n: 37 clocks in real mode, 59 in protected mode through a gate)
    Clk((m_s.cr[0] & 1) ? 59 : 37);
    m_s.repCont = 0;
    return true;
}

unsigned I386::Step() {
    const uint64_t before = cycles;
    if (m_s.shutdown) {
        Clk(1);
        return 1;
    }
    if (CheckInterrupts()) {
        return static_cast<unsigned>(cycles - before);
    }
    if (m_s.halted) {
        Clk(1);
        return 1;
    }
    if ((m_hookBits >> (m_s.eip & 63)) & 1) {
        RunHooks();
    }
    memcpy(m_savedR, m_s.r, sizeof(m_savedR));
    m_savedFlags = m_s.eflags;
    m_startEip = m_s.eip;
    m_insnLen = 0;
    try {
        Execute();
    } catch (const Fault &f) {
        TakeFault(f);
        m_s.repCont = 0;
        m_s.shadow = 0;
        Clk(40);
        return static_cast<unsigned>(cycles - before);
    }
    if (m_s.shadow) {
        m_s.shadow--;
    }
    return static_cast<unsigned>(cycles - before);
}

void I386::SetHook(uint32_t eip, Hook fn, void *context) {
    m_hooks.push_back({eip, fn, context});
    m_hookBits |= 1ull << (eip & 63);
}

void I386::ClearHooks() {
    m_hooks.clear();
    m_hookBits = 0;
}

void I386::RunHooks() {
    const uint32_t eip = m_s.eip;
    for (size_t i = 0; i < m_hooks.size(); i++) { // (a hook may not add or remove hooks)
        if (m_hooks[i].eip == eip) {
            m_hooks[i].fn(*this, m_hooks[i].context);
        }
    }
}

void I386::RunTo(uint64_t until) {
    while (cycles < until) {
        Step();
    }
}

void I386::Serialize(Archive &ar) {
    ar.Mark(0x33383620); // "386 "
    ar.Pod(m_s);
    ar.Pod(cycles);
}

} // namespace spelunk
