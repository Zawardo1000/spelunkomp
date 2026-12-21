# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.

"""What the 68EC020 has over the 68000, for the translator (m68k.py calls here when m68k.CPU020 is set): the long forms
of an index's extension word, the instructions the 68000 has not, and the times. The same things as the interpreter's
machine/m68k_020.cpp, which says where they are from; the block check (tools/check68k.sh) holds the two together."""

FETCH = (0, 0, 4, 4, 5, 5, 7, 4, 4, 5, 7, 2)
ADDRESS = (0, 0, 2, 2, 2, 2, 4, 2, 4, 2, 4, 0)
JUMP = (0, 0, 2, 0, 0, 4, 6, 2, 2, 4, 6, 0)
MOVE_TO = (2, 2, 4, 4, 5, 5, 7, 4, 6, 0, 0, 0)
BRANCH_TAKEN = 6


def index_of(mode, reg):
    return mode if mode < 7 else min(7 + reg, 11)


def time(op, more, listed):
    """The time of an instruction the 68000 has too (M68K::Time020): `more` its full index words' time, `listed` the
    registers a MOVEM moves. A branch's is for one not taken"""
    mode, reg, size = (op >> 3) & 7, op & 7, (op >> 6) & 3
    at = index_of(mode, reg)
    register = mode < 2
    group, top = op >> 12, op & 0xFF00

    def fetch(sz):
        return (4 if at == 11 and sz == 2 else FETCH[at]) + more

    address = ADDRESS[at] + more
    jump = JUMP[at] + more
    if group == 0:
        if op & 0x0138 == 0x0108:
            return (17 if op & 0x40 else 11) if op & 0x80 else (18 if op & 0x40 else 12)
        if op & 0x013F == 0x003C and size < 2:
            return 12
        if op & 0x0100 or op & 0x0E00 == 0x0800:
            return 4 + (0 if register else fetch(0))
        return (2 if register else (2 if op & 0x0E00 == 0x0C00 else 4) + fetch(size)) + (2 if size == 2 else 0)
    if group in (1, 2, 3):
        return fetch({1: 0, 2: 2, 3: 1}[group]) + MOVE_TO[index_of((op >> 6) & 7, (op >> 9) & 7)]
    if group == 4:
        fixed = {0x4E70: 518, 0x4E71: 2, 0x4E72: 8, 0x4E73: 20, 0x4E75: 10, 0x4E76: 4, 0x4E77: 14}
        if op in fixed:
            return fixed[op]
        if op & 0xFFF8 == 0x4E50:
            return 5
        if op & 0xFFF8 == 0x4E58:
            return 6
        if op & 0xFFF0 == 0x4E60:
            return 2
        if op & 0xFF80 == 0x4E80:
            return jump + (4 if op & 0x40 else 5)
        if op & 0xF1C0 == 0x41C0:
            return 2 + address
        if op & 0xF1C0 == 0x4180:
            return 8 + fetch(1)
        if top in (0x4000, 0x4200, 0x4400, 0x4600):
            if size == 3:
                return 8 + (0 if register else address) if top == 0x4000 else (4 if top == 0x4400 else 8) + fetch(1)
            return 2 if register else 4 + address if top == 0x4200 else 4 + fetch(size)
        if top == 0x4800:
            if size == 0:
                return 6 if register else 6 + fetch(0)
            if size == 1:
                return 4 if register else 5 + address
            return 4 if mode == 0 else 4 + 3 * listed + address
        if top == 0x4C00:
            return 8 + 4 * listed + address
        if top == 0x4A00:
            return (4 if register else 12 + address) if size == 3 else 2 + fetch(size)
        return 4
    if group == 5:
        if size == 3:
            return 6 if mode == 1 else 4 if register else 6 + address
        return 2 if register else 4 + fetch(size)
    if group == 6:
        return 7 if (op >> 8) & 15 == 1 else 6 if op & 0x0F00 == 0 or op & 0xFF in (0, 0xFF) else 4
    if group == 7:
        return 2
    if group in (8, 0xC):
        if size == 3:
            return (27 if group == 0xC else 56 if op & 0x0100 else 44) + fetch(1)
        if op & 0x01F0 == 0x0100:
            return 16 if op & 8 else 4
        if group == 0xC and op & 0x0100 and register:
            return 2
        return (4 if op & 0x0100 else 2) + fetch(size)
    if group in (9, 0xD):
        if size == 3:
            return 2 + fetch(2 if op & 0x0100 else 1)
        if op & 0x0130 == 0x0100:
            return 12 if op & 8 else 2
        return (4 if op & 0x0100 else 2) + fetch(size)
    if group == 0xB:
        if size == 3:
            return 4 + fetch(2 if op & 0x0100 else 1)
        if not op & 0x0100:
            return 2 + fetch(size)
        return 9 if mode == 1 else 2 if register else 4 + fetch(size)
    if group == 0xE:
        if size == 3:
            return (5, 6, 5, 5, 5, 5, 7, 7)[(op >> 8) & 7] + fetch(1)
        kind = (op >> 3) & 3
        if kind == 1:
            return 6 if op & 0x20 else 4
        return 12 if kind == 2 else 8 if kind == 3 or op & 0x0100 else 6
    return 0


def indexed(ea, dec, base, ext, n, sext8, sext16):
    """An operand's address by an index's extension word (M68K::Indexed020). base: the C++ of the register or PC it
    goes from. Sets ea's text, time and statements; returns (the C++ of the address, whether it went through memory)"""
    reg = ("c.a[%d]" if ext & 0x8000 else "c.d[%d]") % ((ext >> 12) & 7)
    index = reg if ext & 0x0800 else "S16(%s)" % reg
    scale = (ext >> 9) & 3
    name = "%s%d.%s%s" % ("a" if ext & 0x8000 else "d", (ext >> 12) & 7, "l" if ext & 0x0800 else "w",
                          "*%d" % (1 << scale) if scale else "")
    if scale:
        index = "(%s << %d)" % (index, scale)
    if not ext & 0x0100:
        return "%s + %s + 0x%Xu" % (base, index, sext8(ext & 0xFF) & 0xFFFFFFFF), False, name
    memory = False
    if ext & 0x0080:
        base, memory = "0u", True
    if ext & 0x0040:
        index, name = "0u", "-"
    size = (ext >> 4) & 3
    if size == 2:
        base += " + 0x%Xu" % (sext16(dec.word()) & 0xFFFFFFFF)
        ea.more += 2
    elif size == 3:
        base += " + 0x%Xu" % dec.long()
        ea.more += 6
    indirect = ext & 7
    if not indirect:
        return "%s + %s" % (base, index), memory, name
    outer = 0
    ea.more += 5
    if indirect & 3 == 2:
        outer = sext16(dec.word()) & 0xFFFFFFFF
        ea.more += 2
    elif indirect & 3 == 3:
        outer = dec.long()
        ea.more += 2
    at = "by%d" % n
    name = "[%s]+0x%X" % (name, outer)
    if indirect & 4 and not ext & 0x0040:
        ea.before = ["const uint32_t %s = R32(c, %s);" % (at, base)]
        return "%s + %s + 0x%Xu" % (at, index, outer), True, name
    ea.before = ["const uint32_t %s = R32(c, %s + %s);" % (at, base, index)]
    return "%s + 0x%Xu" % (at, outer), True, name


def decode(insn, dec, op, m):
    """The 68EC020's own instructions and those it does otherwise (M68K::Execute020), m the module m68k. False: not one
    of them. The rare ones are left to the interpreter"""
    mode, reg = (op >> 3) & 7, op & 7

    def interpreter(text, flow="next"):
        m.by_interpreter(insn, dec, text, flow=flow, length=dec.pos - insn.addr)
        return True

    if op & 0xF000 == 0:
        if op & 0x0F00 == 0x0E00 or op & 0x0FC0 in (0x0AC0, 0x0CC0) or op & 0x09C0 == 0x00C0:
            raise m.NotCode()
        return False
    if op in (0x4E7A, 0x4E7B):
        dec.word()
        return interpreter("movec")
    if op == 0x4E74:
        dec.word()
        return interpreter("rtd", flow="stop")
    if op & 0xFFF8 == 0x4808:
        dec.long()
        return interpreter("link.l a%d" % reg)
    if op & 0xFFF8 == 0x49C0:
        insn.text = "extb.l d%d" % reg
        insn.defs = insn.kills = m.NZVC
        insn.emit = lambda live: ["c.d[%d] = S8(c.d[%d]);" % (reg, reg)] + (
            ["c.Logic(c.d[%d], 2);" % reg] if live else []) + [m.cyc(4)]
        return True
    if op & 0xFFC0 in (0x42C0, 0x40C0):
        ea = dec.ea(mode, reg, 1)
        return interpreter("move %s,%s" % ("ccr" if op & 0x0200 else "sr", ea.text))
    if op & 0xF1C0 == 0x4100:
        ea = dec.ea(mode, reg, 2)
        return interpreter("chk.l %s,d%d" % (ea.text, (op >> 9) & 7))
    if op & 0xFF80 == 0x4C00:
        ext = dec.word()
        if mode == 1 or ext & 0x83F8:
            raise m.NotCode()
        ea = dec.ea(mode, reg, 2)
        return interpreter("%s%s.l %s,d%d:d%d" % ("div" if op & 0x40 else "mul", "s" if ext & 0x0800 else "u", ea.text,
                                                  ext & 7, (ext >> 12) & 7))
    if op & 0xFFB8 == 0x48A0 and dec.peek() & (0x80 >> reg):
        dec.word()
        return interpreter("movem to -(a%d), itself in the list" % reg)
    if op & 0xF0F8 == 0x50F8 and 2 <= reg <= 4:
        if reg == 2:
            dec.word()
        elif reg == 3:
            dec.long()
        return interpreter("trap%s" % m.CC_NAMES[(op >> 8) & 15])
    if op & 0xF1F0 in (0x8140, 0x8180):
        dec.word()
        return interpreter("pack" if op & 0x40 else "unpk")
    if op & 0xF8C0 == 0xE8C0:
        ext = dec.word()
        if mode in (1, 3, 4) or (mode == 7 and reg > 3) or ext & 0x8000:
            raise m.NotCode()
        ea = dec.ea(mode, reg, 0)
        kind = (op >> 8) & 7
        if ea.kind == "p" and kind in (2, 4, 6, 7):
            raise m.NotCode()
        return interpreter("%s %s{%X}" % (("bftst", "bfextu", "bfchg", "bfexts", "bfclr", "bfffo", "bfset", "bfins")[kind],
                                          ea.text, ext))
    return False
