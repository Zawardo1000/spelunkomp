# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
"""A NEC V30's instructions, decoded and written as C++ in terms of runtime/native_v30.h (for tools/v30/recompv30.py).

Each instruction does what V30::Execute (machine/v30.cpp) does for its bytes, in the same order, with what is known when the
code is made put in as constants: the operands, and the clocks from one event to the next (machine/v30_times.h, read here
as v30.cpp reads it). tests/v30_native_test.cpp runs every form both ways.
"""

import os
import re

PREFIX_SEG = {0x26: 0, 0x2E: 1, 0x36: 2, 0x3E: 3}
REPEATS = {0xF2: 2, 0xF3: 3, 0x64: 4, 0x65: 5}
STRINGS = {0x6C, 0x6D, 0x6E, 0x6F, 0xA4, 0xA5, 0xA6, 0xA7, 0xAA, 0xAB, 0xAC, 0xAD, 0xAE, 0xAF}
RESERVE = 2  # (v30_core.h's kReserve)
W = ["aw", "cw", "dw", "bw", "sp", "bp", "ix", "iy"]
B = ["al", "cl", "dl", "bl", "ah", "ch", "dh", "bh"]
S = ["ds1", "ps", "ss", "ds0"]
ALU = ["add", "or", "addc", "subc", "and", "sub", "xor", "cmp"]
CC = ["v", "nv", "c", "nc", "z", "nz", "nh", "h", "n", "p", "pe", "po", "lt", "ge", "le", "gt"]
SHIFT = ["rol", "ror", "rolc", "rorc", "shl", "shr", "shl2", "shra"]


def load_times():
    """opcode, group, mode, jumped -> (gaps, bus), as V30's Lookup has it"""
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../machine/v30_times.h")
    rows = {}
    pattern = re.compile(r"^\{(0x[0-9A-F]+),(\d+),(\d+),(\d+),(\d+),\{([\d,]*)\},\{([\d,]*)\}\}", re.M)
    for m in pattern.finditer(open(path).read()):
        op, group, mode, jumped, count = int(m[1], 16), int(m[2]), int(m[3]), int(m[4]), int(m[5])
        gaps = [int(x) for x in m[6].split(",") if x][:count]
        bus = [int(x) for x in m[7].split(",") if x][:count]
        gaps += [0] * (count - len(gaps))
        bus += [0] * (count - len(bus))
        for g in range(8) if group == 8 else [group]:
            rows[op, g, mode, jumped] = (gaps, bus)

    def copy(a, b):
        for g in range(8):
            for mode in range(5):
                for j in range(2):
                    rows.pop((b, g, mode, j), None)
                    if (a, g, mode, j) in rows:
                        rows[b, g, mode, j] = rows[a, g, mode, j]
    for first in (0x40, 0x48, 0x50, 0x58, 0xB0, 0xB8):
        for r in range(1, 8):
            copy(first, first + r)
    copy(0x80, 0x82)
    return rows


TIMES = load_times()


class Clocks:
    """The clocks of the form an instruction is in, one event after another (V30::Form, Gap, TakeJump, SetGaps)"""

    def __init__(self, op):
        self.used = 0
        self.form(op, 0, 0)

    def form(self, op, group, mode):
        self.key = (op, group, mode)
        self.own = False
        self.row = TIMES.get((op, group, mode, 0)) or TIMES.get((op, group, mode, 1)) or ([], [])

    def set(self, gaps):
        self.row = (gaps, [RESERVE] * len(gaps))
        self.used = 0
        self.own = True

    def jump(self):
        row = TIMES.get(self.key + (1,))
        if row and not self.own:
            self.row = row

    def take(self, spare):
        gaps, bus = self.row
        if self.used < len(gaps):
            self.used += 1
            return gaps[self.used - 1], bus[self.used - 1]
        return 4, spare

    def byte(self):
        gap, each = self.take(0)
        return "N::Byte(c, %d, %s);" % (gap, "true" if gap == 2 and not each else "false")

    def bus(self, more=""):
        gap, last = self.take(RESERVE)
        return "%d%s, %d" % (gap, more, last)

    def end(self, more=""):
        return "N::End(c, %d%s);" % (self.take(0)[0], more)

    def flush(self):
        gap, last = self.take(15)
        return "%d, %d" % (gap, last)


class Insn:
    """`lines`: what it does, but for how it ends: `flow`
         next     runs on to `next`                    shadow   the same, with the interrupt held off for one more
         jump     to `target` (the lines have flushed)  cond     to `target` if `cond` (`taken`: its lines), else `ends`, on
         leave    the lines have set the place, or do   maybe    on to `next`, unless `cond`: leaves (the place is set)
       `text` for the listing; `rare`: left to the interpreter"""

    def __init__(self, ip):
        self.ip = ip
        self.lines = []
        self.flow = "next"
        self.target = None
        self.far = None  # (another segment's: (PS, IP), known)
        self.cond = None
        self.taken = []
        self.ends = []
        self.rare = False
        self.text = ""
        self.call = False


def s8(v):
    return v - 0x100 if v & 0x80 else v


class Decoder:
    def __init__(self, fetch, ip):
        self.fetch = fetch
        self.start = self.ip = ip

    def byte(self):
        v = self.fetch(self.ip)
        self.ip = (self.ip + 1) & 0xFFFF
        return v

    # The ModR/M byte, with its displacement: the form's clocks from here on
    def modrm(self, op):
        self.out.append("N::ModRm(c);")
        v = self.byte()
        self.mod, self.reg, self.rm = v >> 6, v >> 3 & 7, v & 7
        self.is_reg = self.mod == 3
        t = self.t
        t.used = 2 if op >= 0x100 else 1
        t.form(op, self.reg, 4 if self.is_reg else (1 if self.rm == 6 else 0) if self.mod == 0 else self.mod + 1)
        if self.is_reg:
            return
        parts = [["c.W(3)", "c.W(6)"], ["c.W(3)", "c.W(7)"], ["c.W(5)", "c.W(6)"], ["c.W(5)", "c.W(7)"],
                 ["c.W(6)"], ["c.W(7)"], ["c.W(5)"], ["c.W(3)"]][self.rm]
        seg = 2 if self.rm in (2, 3, 6) else 3
        name = ["bw+ix", "bw+iy", "bp+ix", "bp+iy", "ix", "iy", "bp", "bw"][self.rm]
        disp = 0
        if self.mod == 0 and self.rm == 6:
            disp, parts, seg, name = self.imm16(), [], 3, ""
        elif self.mod == 1:
            disp = s8(self.imm8()) & 0xFFFF
        elif self.mod == 2:
            disp = self.imm16()
        if disp or not parts:
            parts = parts + ["0x%04X" % disp]
            name += ("+" if name else "") + "%04X" % disp
        if self.seg is not None:
            seg = self.seg
        self.ea_seg = seg
        self.ea = "[%s:%s]" % (S[seg], name)
        self.out.append("const uint16_t off = static_cast<uint16_t>(%s);" % " + ".join(parts))
        self.out.append("const uint32_t base = N::Base(c, %d);" % seg)

    def imm8(self):
        self.out.append(self.t.byte())
        return self.byte()

    def imm16(self):
        low = self.imm8()
        return low | self.imm8() << 8

    def operand(self, word):
        return (W if word else B)[self.rm] if self.is_reg else self.ea

    def get(self, word):
        """A C++ expression for the r/m operand (a read of memory: used once, where its time is)"""
        if self.is_reg:
            return "c.%s(%d)" % ("W" if word else "B", self.rm)
        return "N::Rd%s(c, base, off, %s)" % ("16" if word else "8", self.t.bus())

    def put(self, word, value, more=""):
        if self.is_reg:
            self.set_reg(word, self.rm, value)
        else:
            self.out.append("N::Wr%s(c, base, off, %s, %s);" % ("16" if word else "8", value, self.t.bus(more)))

    def set_reg(self, word, n, value):
        self.out.append("c.Set%s(%d, static_cast<uint%d_t>(%s));" % ("W" if word else "B", n, 16 if word else 8, value))

    def logic_flags(self, word, value):
        self.out.append("c.SetSzp%d(%s);" % (16 if word else 8, value))
        self.out.append("c.m_s.cf = c.m_s.of = c.m_s.af = 0;")

    def data_seg(self, seg):  # (V30::Lin: a prefix moves any but DS1's)
        return self.seg if self.seg is not None and seg != 0 else seg

    def shared(self, op, group=0, mode=0):
        self.out.append("N::Shared(c, 0x%04X, 0x%03X, %d, %d, %d);" % (self.ip, op, group, mode, self.t.used))

    def decode(self):
        insn = Insn(self.start)
        self.out = out = insn.lines
        self.seg = None
        repeat = 0
        prefixes = 0
        while True:
            out.append("N::Op(c);")
            op = self.byte()
            if op in PREFIX_SEG:
                self.seg = PREFIX_SEG[op]
            elif op in REPEATS:
                repeat = REPEATS[op]
            else:
                break
            prefixes += 1
            if prefixes > 6:
                insn.rare = True
                insn.flow = "leave"
                insn.next = self.ip
                insn.text = "(prefixes)"
                return insn
        self.t = Clocks(op)
        self.insn = insn
        self.one(op, repeat)
        insn.next = self.ip
        if insn.flow in ("next", "shadow") and not insn.rare and not insn.ends:
            out.append(self.t.end(insn.more if hasattr(insn, "more") else ""))
        return insn

    def rare(self, text):
        self.insn.rare = True
        self.insn.text = text

    def jump_to(self, target):
        """The end of a jump that is always taken: `target` in this segment"""
        self.out.append("N::Jump(c, 0x%04X, %s);" % (target, self.t.flush()))
        self.insn.flow = "jump"
        self.insn.target = target

    def jump_away(self, value, seg=None):
        """... to a place only the run knows (`seg`: and its segment)"""
        self.out.append("const uint16_t to = static_cast<uint16_t>(%s);" % value)
        if seg:
            self.out.append("c.SetSg(1, static_cast<uint16_t>(%s));" % seg)
        self.insn.flow = "leave"

    def leave(self):
        self.out.append("N::Jump(c, to, %s);" % self.t.flush())
        self.out.append("VLEAVE(to);")

    def one(self, op, repeat):
        out, t, insn = self.out, self.t, self.insn
        word = bool(op & 1)

        if op < 0x40 and (op & 7) < 6:
            alu, kind = op >> 3 & 7, op & 7
            if kind < 4:
                self.modrm(op)
                if kind < 2:
                    out.append("const uint32_t r = c.Alu%d(%d, %s, c.%s(%d));" % (16 if word else 8, alu, self.get(word), "W" if word else "B", self.reg))
                    insn.text = "%s %s,%s" % (ALU[alu], self.operand(word), (W if word else B)[self.reg])
                    if alu != 7:
                        self.put(word, "r")
                else:
                    out.append("const uint32_t r = c.Alu%d(%d, c.%s(%d), %s);" % (16 if word else 8, alu, "W" if word else "B", self.reg, self.get(word)))
                    insn.text = "%s %s,%s" % (ALU[alu], (W if word else B)[self.reg], self.operand(word))
                    if alu != 7:
                        self.set_reg(word, self.reg, "r")
            else:
                imm = self.imm16() if word else self.imm8()
                out.append("const uint32_t r = c.Alu%d(%d, c.%s(0), 0x%X);" % (16 if word else 8, alu, "W" if word else "B", imm))
                insn.text = "%s %s,%X" % (ALU[alu], "aw" if word else "al", imm)
                if alu != 7:
                    self.set_reg(word, 0, "r")
            return

        if op in (0x06, 0x0E, 0x16, 0x1E):
            out.append("N::Push(c, c.Sg(%d), %s);" % (op >> 3, t.bus()))
            insn.text = "push " + S[op >> 3]
        elif op in (0x07, 0x17, 0x1F):
            out.append("c.SetSg(%d, N::Pop(c, %s));" % (op >> 3, t.bus()))
            insn.flow = "shadow"
            insn.text = "pop " + S[op >> 3]
        elif op == 0x0F:
            self.second()
        elif op in (0x27, 0x2F, 0x37, 0x3F):
            sub = 5 if op & 8 else 0
            insn.text = ["adj4a", "adj4s", "adjba", "adjbs"][(op - 0x27) >> 3]
            if op < 0x37:
                out += ["const uint32_t al = c.B(0);",
                        "const bool low = c.m_s.af || (al & 0xF) > 9, high = c.m_s.cf || al > (c.m_s.af ? 0x9Fu : 0x99u);",
                        "uint32_t r = c.Alu8(%d, al, low ? 6 : 0);" % sub,
                        "if (high) {",
                        "    const uint8_t overflow = c.m_s.of;",
                        "    r = c.Alu8(%d, r, 0x60);" % sub,
                        "    c.m_s.of |= overflow;",
                        "}",
                        "c.m_s.af = low;", "c.m_s.cf = high;", "c.SetB(0, static_cast<uint8_t>(r));"]
            else:
                out += ["const bool adjust = c.m_s.af || (c.B(0) & 0xF) > 9;",
                        "if (adjust) {", "    c.SetB(4, static_cast<uint8_t>(c.B(4) %s 1));" % ("-" if sub else "+"), "}",
                        "const uint32_t r = c.Alu8(%d, c.B(0), adjust ? 6 : 0);" % sub,
                        "c.m_s.af = c.m_s.cf = adjust;", "c.SetB(0, static_cast<uint8_t>(r & 0x0F));"]
        elif 0x40 <= op < 0x50:
            r = op & 7
            self.set_reg(True, r, "N::Step<true, %s>(c, c.W(%d))" % ("true" if op < 0x48 else "false", r))
            insn.text = "%s %s" % ("inc" if op < 0x48 else "dec", W[r])
        elif 0x50 <= op < 0x58:
            r = op & 7
            out.append("N::Push(c, %s, %s);" % ("c.W(4) - 2u" if r == 4 else "c.W(%d)" % r, t.bus()))
            insn.text = "push " + W[r]
        elif 0x58 <= op < 0x60:
            out.append("c.SetW(%d, N::Pop(c, %s));" % (op & 7, t.bus()))
            insn.text = "pop " + W[op & 7]
        elif op == 0x60:
            out.append("const uint16_t sp = c.W(4);")
            for r in range(8):
                out.append("N::Push(c, %s, %s);" % ("sp" if r == 4 else "c.W(%d)" % r, t.bus()))
            insn.text = "push r"
        elif op == 0x61:
            for r in range(7, -1, -1):
                if r == 4:
                    out.append("c.SetW(4, static_cast<uint16_t>(c.W(4) + 2));")
                else:
                    out.append("c.SetW(%d, N::Pop(c, %s));" % (r, t.bus()))
            insn.text = "pop r"
        elif op in (0x68, 0x6A):
            imm = self.imm16() if op == 0x68 else s8(self.imm8()) & 0xFFFF
            out.append("N::Push(c, 0x%04X, %s);" % (imm, t.bus()))
            insn.text = "push %X" % imm
        elif op in (0x69, 0x6B):
            self.modrm(op)
            out.append("const uint16_t a = static_cast<uint16_t>(%s);" % self.get(True))
            imm = self.imm16() if op == 0x69 else s8(self.imm8()) & 0xFFFF
            b = imm - 0x10000 if imm & 0x8000 else imm
            out += ["const unsigned more = (a ^ 0x%04X) & 0x8000 ? 4 : 0;" % imm,
                    "const int32_t r = static_cast<int32_t>(static_cast<int16_t>(a)) * %d;" % b,
                    "c.SetW(%d, static_cast<uint16_t>(r));" % self.reg,
                    "c.Alu16(0, static_cast<uint16_t>(r), static_cast<uint16_t>(r));",
                    "c.m_s.cf = c.m_s.of = r != static_cast<int16_t>(r);"]
            insn.more = " + more"
            insn.text = "mul %s,%s,%X" % (W[self.reg], self.operand(True), imm)
        elif op in STRINGS:
            t.used = 0
            self.shared(op)
            out.append("c.m_segOverride = %d;" % (-1 if self.seg is None else self.seg))
            out.append("c.StringOp(0x%02X, %d);" % (op, repeat))
            out.append("c.Finish(false);")
            if repeat:
                insn.flow = "maybe"
                insn.cond = "c.m_s.repOp || c.m_irqStop"
            insn.ends = ["(done)"]
            insn.text = "%sstring %02X" % ("rep%d " % repeat if repeat else "", op)
        elif 0x70 <= op < 0x80:
            target = s8(self.imm8())
            target = (self.ip + target) & 0xFFFF
            self.branch(target, "c.Condition(%d)" % (op & 0xF))
            insn.text = "b%s %04X" % (CC[op & 0xF], target)
        elif 0x80 <= op < 0x84:
            self.modrm(op)
            alu = self.reg
            out.append("const uint32_t d = %s;" % self.get(word))
            imm = self.imm8() if op != 0x81 else self.imm16()
            if op == 0x83:
                imm = s8(imm) & 0xFFFF
            out.append("const uint32_t r = c.Alu%d(%d, d, 0x%X);" % (16 if word else 8, alu, imm))
            if alu != 7:
                self.put(word, "r")
            insn.text = "%s %s,%X" % (ALU[alu], self.operand(word), imm)
        elif op in (0x84, 0x85):
            self.modrm(op)
            out.append("c.Alu%d(4, %s, c.%s(%d));" % (16 if word else 8, self.get(word), "W" if word else "B", self.reg))
            insn.text = "test %s,%s" % (self.operand(word), (W if word else B)[self.reg])
        elif op in (0x86, 0x87):
            self.modrm(op)
            out.append("const uint32_t a = %s, b = c.%s(%d);" % (self.get(word), "W" if word else "B", self.reg))
            self.set_reg(word, self.reg, "a")
            self.put(word, "b")
            insn.text = "xch %s,%s" % (self.operand(word), (W if word else B)[self.reg])
        elif op in (0x88, 0x89):
            self.modrm(op)
            self.put(word, "c.%s(%d)" % ("W" if word else "B", self.reg))
            insn.text = "mov %s,%s" % (self.operand(word), (W if word else B)[self.reg])
        elif op in (0x8A, 0x8B):
            self.modrm(op)
            self.set_reg(word, self.reg, self.get(word))
            insn.text = "mov %s,%s" % ((W if word else B)[self.reg], self.operand(word))
        elif op == 0x8C:
            self.modrm(op)
            self.put(True, "c.Sg(%d)" % (self.reg & 3))
            insn.text = "mov %s,%s" % (self.operand(True), S[self.reg & 3])
        elif op == 0x8D:
            self.modrm(op)
            if not self.is_reg:
                self.set_reg(True, self.reg, "off")
            insn.text = "ldea %s,%s" % (W[self.reg], self.operand(True))
        elif op == 0x8E:
            self.modrm(op)
            if self.reg & 3 == 1:
                self.rare("mov ps,%s" % self.operand(True))
                return
            out.append("c.SetSg(%d, static_cast<uint16_t>(%s));" % (self.reg & 3, self.get(True)))
            insn.flow = "shadow"
            insn.text = "mov %s,%s" % (S[self.reg & 3], self.operand(True))
        elif op == 0x8F:
            self.modrm(op)
            if self.is_reg:
                out.append("c.SetW(4, static_cast<uint16_t>(c.W(4) + 2));")
            else:
                out.append("const uint16_t v = N::Pop(c, %s);" % t.bus())
                self.put(True, "v")
            insn.text = "pop " + self.operand(True)
        elif op == 0x90 or op == 0x9B:
            insn.text = "nop" if op == 0x90 else "poll"
        elif 0x91 <= op < 0x98:
            out += ["const uint16_t v = c.W(%d);" % (op & 7), "c.SetW(%d, c.W(0));" % (op & 7), "c.SetW(0, v);"]
            insn.text = "xch aw," + W[op & 7]
        elif op == 0x98:
            out.append("c.SetB(4, c.B(0) & 0x80 ? 0xFF : 0);")
            insn.text = "cvtbw"
        elif op == 0x99:
            out.append("c.SetW(2, c.B(4) & 0x80 ? 0xFFFF : 0);")
            insn.text = "cvtwl"
        elif op in (0x9A, 0xEA):
            off, seg = self.imm16(), 0
            seg = self.imm16()
            if op == 0x9A:
                out.append("N::Push(c, c.Sg(1), %s);" % t.bus())
                out.append("N::Push(c, 0x%04X, %s);" % (self.ip, t.bus()))
                insn.call = True
            out.append("N::Jump(c, 0x%04X, %s);" % (off, t.flush()))
            out.append("c.SetSg(1, 0x%04X);" % seg)
            out.append("VLEAVE(0x%04X);" % off)
            insn.flow = "leave"
            insn.far = (seg, off)
            insn.text = "%s %04X:%04X" % ("call" if op == 0x9A else "br", seg, off)
        elif op == 0x9C:
            out.append("N::Push(c, c.Psw(), %s);" % t.bus())
            insn.text = "push psw"
        elif op == 0x9D:
            out.append("c.SetPsw(N::Pop(c, %s));" % t.bus())
            out.append(t.end())
            out.append("VLEAVE(0x%04X);" % self.ip)
            insn.flow = "leave"
            insn.call = True
            insn.text = "pop psw"
        elif op == 0x9E:
            out += ["const uint8_t ah = c.B(4);", "c.m_s.cf = ah & 1;", "c.m_s.pf = ah >> 2 & 1;", "c.m_s.af = ah >> 4 & 1;",
                    "c.m_s.zf = ah >> 6 & 1;", "c.m_s.sf = ah >> 7 & 1;"]
            insn.text = "mov psw,ah"
        elif op == 0x9F:
            out.append("c.SetB(4, static_cast<uint8_t>(c.Psw()));")
            insn.text = "mov ah,psw"
        elif 0xA0 <= op < 0xA4:
            off = self.imm16()
            seg = self.data_seg(3)
            size = 16 if word else 8
            if op < 0xA2:
                self.set_reg(word, 0, "N::Rd%d(c, N::Base(c, %d), 0x%04X, %s)" % (size, seg, off, t.bus()))
                insn.text = "mov %s,[%s:%04X]" % ("aw" if word else "al", S[seg], off)
            else:
                out.append("N::Wr%d(c, N::Base(c, %d), 0x%04X, c.%s(0), %s);" % (size, seg, off, "W" if word else "B", t.bus()))
                insn.text = "mov [%s:%04X],%s" % (S[seg], off, "aw" if word else "al")
        elif op in (0xA8, 0xA9):
            imm = self.imm16() if word else self.imm8()
            out.append("c.Alu%d(4, c.%s(0), 0x%X);" % (16 if word else 8, "W" if word else "B", imm))
            insn.text = "test %s,%X" % ("aw" if word else "al", imm)
        elif 0xB0 <= op < 0xC0:
            word = op >= 0xB8
            imm = self.imm16() if word else self.imm8()
            self.set_reg(word, op & 7, "0x%X" % imm)
            insn.text = "mov %s,%X" % ((W if word else B)[op & 7], imm)
        elif op in (0xC0, 0xC1, 0xD0, 0xD1, 0xD2, 0xD3):
            self.shift(op, word)
        elif op in (0xC2, 0xC3, 0xCA, 0xCB):
            n = 0 if word else self.imm16()
            self.jump_away("N::Pop(c, %s)" % t.bus(), "N::Pop(c, %s)" % t.bus() if op >= 0xCA else None)
            if n:
                out.append("c.SetW(4, static_cast<uint16_t>(c.W(4) + 0x%X));" % n)
            self.leave()
            insn.text = "%s %X" % ("ret" if op < 0xCA else "retf", n)
        elif op in (0xC4, 0xC5):
            self.modrm(op)
            if not self.is_reg:
                out.append("const uint16_t a = static_cast<uint16_t>(%s);" % self.get(True))
                out.append("const uint32_t s = N::Rd16(c, base, static_cast<uint16_t>(off + 2), %s);" % t.bus())
                self.set_reg(True, self.reg, "a")
                out.append("c.SetSg(%d, static_cast<uint16_t>(s));" % (0 if op == 0xC4 else 3))
            insn.text = "mov %s,%s,%s" % ("ds1" if op == 0xC4 else "ds0", W[self.reg], self.operand(True))
        elif op in (0xC6, 0xC7):
            self.modrm(op)
            imm = self.imm16() if word else self.imm8()
            self.put(word, "0x%X" % imm)
            insn.text = "mov %s,%X" % (self.operand(word), imm)
        elif op == 0xC8:
            size = self.imm16()
            t.set([3, 4])
            out.append("const uint64_t before = c.m_t.at;")
            out.append("N::Push(c, c.W(5), %s);" % t.bus())
            out.append("const uint64_t pushed = c.m_t.at;")
            out.append("c.m_t.at = before;")
            level = self.imm8()
            insn.text = "prepare %X,%X" % (size, level)
            if level:
                self.rare(insn.text)
                return
            out.append("c.m_t.at = std::max(c.m_t.at, pushed);")
            t.set([4])
            out.append("c.SetW(5, c.W(4));")
            out.append("c.SetW(4, static_cast<uint16_t>(c.W(4) - 0x%X));" % size)
        elif op == 0xC9:
            out.append("c.SetW(4, c.W(5));")
            out.append("c.SetW(5, N::Pop(c, %s));" % t.bus())
            insn.text = "dispose"
        elif op in (0xCC, 0xCD):
            vector = 3 if op == 0xCC else self.imm8()
            self.shared(op)
            out += ["c.Interrupt(%d);" % vector, "c.Finish(false);", "return;"]
            insn.flow = "leave"
            insn.call = True
            insn.text = "brk %X" % vector
        elif op == 0xCE:
            self.shared(op)
            out += ["if (c.m_s.of) {", "    c.Interrupt(4);", "}", "c.Finish(false);"]
            insn.flow, insn.cond, insn.ends = "maybe", "c.m_jumped", ["(done)"]
            insn.text = "brkv"
        elif op == 0xCF:
            self.jump_away("N::Pop(c, %s)" % t.bus(), "N::Pop(c, %s)" % t.bus())
            out.append("c.SetPsw(N::Pop(c, %s));" % t.bus())
            self.leave()
            insn.text = "reti"
        elif op == 0xD4:
            base = self.imm8()
            if base:
                out += ["const uint8_t al = c.B(0);", "c.SetB(4, al / %d);" % base, "c.SetB(0, al %% %d);" % base]
            else:
                out.append("c.SetB(4, 0xFF);")
            self.logic_flags(False, "c.B(0)")
            insn.text = "cvtbd %X" % base
        elif op == 0xD5:
            self.imm8()
            out += ["const uint32_t v = c.Alu8(0, c.B(0), static_cast<uint8_t>(c.B(4) * 10));", "c.SetB(0, static_cast<uint8_t>(v));", "c.SetB(4, 0);"]
            insn.text = "cvtdb"
        elif op in (0xD6, 0xD7):
            seg = self.data_seg(3)
            self.set_reg(False, 0, "N::Rd8(c, N::Base(c, %d), static_cast<uint16_t>(c.W(3) + c.B(0)), %s)" % (seg, t.bus()))
            insn.text = "trans [%s]" % S[seg]
        elif 0xE0 <= op < 0xE4:
            target = s8(self.imm8())
            target = (self.ip + target) & 0xFFFF
            if op == 0xE3:
                cond = "c.W(1) == 0"
            else:
                out.append("c.SetW(1, static_cast<uint16_t>(c.W(1) - 1));")
                cond = "c.W(1) != 0" + (" && !c.m_s.zf" if op == 0xE0 else " && c.m_s.zf" if op == 0xE1 else "")
            self.branch(target, cond)
            insn.text = "%s %04X" % (["dbnzne", "dbnze", "dbnz", "bcwz"][op - 0xE0], target)
        elif op in (0xE4, 0xE5, 0xE6, 0xE7) or 0xEC <= op < 0xF0:
            port = "0x%02X" % self.imm8() if op < 0xE8 else "c.W(2)"
            self.shared(op)
            out.append({0: "c.SetB(0, c.In8(%s));", 1: "c.SetW(0, c.In16(%s));", 2: "c.Out8(%s, c.B(0));", 3: "c.Out16(%s, c.W(0));"}[op & 3] % port)
            out.append("c.Finish(false);")
            insn.ends = ["(done)"]
            insn.text = "%s %s" % ("out" if op & 2 else "in", port)
        elif op in (0xE8, 0xE9, 0xEB):
            d = s8(self.imm8()) if op == 0xEB else self.imm16()
            target = (self.ip + d) & 0xFFFF
            if op == 0xE8:
                out.append("N::Push(c, 0x%04X, %s);" % (self.ip, t.bus()))
                insn.call = True
            self.jump_to(target)
            insn.text = "%s %04X" % ("call" if op == 0xE8 else "br", target)
        elif op == 0xF4:
            out += ["c.m_s.halted = 1;", t.end(), "VLEAVE(0x%04X);" % self.ip]
            insn.flow = "leave"
            insn.call = True
            insn.text = "halt"
        elif op in (0xF5, 0xF8, 0xF9, 0xFA, 0xFC, 0xFD):
            out.append({0xF5: "c.m_s.cf = !c.m_s.cf;", 0xF8: "c.m_s.cf = 0;", 0xF9: "c.m_s.cf = 1;", 0xFA: "c.m_s.ie = 0;",
                        0xFC: "c.m_s.df = 0;", 0xFD: "c.m_s.df = 1;"}[op])
            insn.text = {0xF5: "not1 cy", 0xF8: "clr1 cy", 0xF9: "set1 cy", 0xFA: "di", 0xFC: "clr1 dir", 0xFD: "set1 dir"}[op]
        elif op == 0xFB:
            out += ["c.m_s.ie = 1;", "c.m_s.shadow = 1;", t.end(), "VLEAVE(0x%04X);" % self.ip]
            insn.flow = "leave"
            insn.call = True
            insn.text = "ei"
        elif op in (0xF6, 0xF7):
            self.group_f6(op, word)
        elif op == 0xFE:
            self.modrm(op)
            if self.reg > 1:
                self.rare("fe /%d" % self.reg)
                return
            out.append("const uint32_t r = N::Step<false, %s>(c, %s);" % ("false" if self.reg else "true", self.get(False)))
            self.put(False, "r")
            insn.text = "%s %s" % ("dec" if self.reg else "inc", self.operand(False))
        elif op == 0xFF:
            self.group_ff()
        else:  # (62 BOUND, 63, 66, 67, D8 to DF, F0 LOCK, F1)
            if op == 0x62 or op in (0x63, 0x66, 0x67) or 0xD8 <= op < 0xE0:
                self.modrm(op)
            self.rare("%02X" % op)

    def branch(self, target, cond):
        insn, t = self.insn, self.t
        insn.flow = "cond"
        insn.target = target
        insn.cond = cond
        used, row = t.used, t.row
        insn.ends = [t.end()]
        t.used, t.row = used, row
        t.jump()
        insn.taken = ["N::Jump(c, 0x%04X, %s);" % (target, t.flush())]
        t.row = row

    def shift(self, op, word):
        out, t, insn = self.out, self.t, self.insn
        self.modrm(op)
        size = "true" if word else "false"
        out.append("const uint32_t v = %s;" % self.get(word))
        name = "%s %s" % (SHIFT[self.reg], self.operand(word))
        if op in (0xD0, 0xD1):
            out.append("const uint32_t r = c.ShiftRotate(%d, v, 1, %s);" % (self.reg, size))
            self.put(word, "r")
            insn.text = name + ",1"
            return
        if op < 0xD0:
            count = self.imm8()
            insn.text = "%s,%d" % (name, count)
            if not count:
                t.set([7])
                return
            out.append("const uint32_t r = c.ShiftRotate(%d, v, %d, %s);" % (self.reg, count, size))
            self.put(word, "r", " + %d" % count)
            if self.is_reg:
                insn.more = " + %d" % count
            return
        insn.text = name + ",cl"
        out.append("const unsigned count = c.B(1);")
        out.append("if (count) {")
        out.append("const uint32_t r = c.ShiftRotate(%d, v, count, %s);" % (self.reg, size))
        self.put(word, "r", " + count")
        out.append(t.end(" + count" if self.is_reg else ""))
        out.append("} else {")
        out.append("N::End(c, %d);" % (8 if self.is_reg else 12))
        out.append("}")
        insn.ends = ["(done)"]

    def group_f6(self, op, word):
        out, t, insn = self.out, self.t, self.insn
        self.modrm(op)
        size = 16 if word else 8
        name = self.operand(word)
        if self.reg < 2:
            out.append("const uint32_t a = %s;" % self.get(word))
            imm = self.imm16() if word else self.imm8()
            self.logic_flags(word, "a & 0x%X" % imm)
            insn.text = "test %s,%X" % (name, imm)
        elif self.reg == 2:
            out.append("const uint32_t r = ~static_cast<uint32_t>(%s);" % self.get(word))
            self.put(word, "r")
            insn.text = "not " + name
        elif self.reg == 3:
            out.append("const uint32_t r = c.Alu%d(5, 0, %s);" % (size, self.get(word)))
            self.put(word, "r")
            insn.text = "neg " + name
        elif self.reg == 4:
            out.append("const uint32_t r = static_cast<uint32_t>(c.%s(0)) * %s;" % ("W" if word else "B", self.get(word)))
            out.append("c.SetW(0, static_cast<uint16_t>(r));")
            if word:
                out.append("c.SetW(2, static_cast<uint16_t>(r >> 16));")
            out.append("c.m_s.cf = c.m_s.of = (r >> %d) != 0;" % size)
            insn.text = "mulu " + name
        elif self.reg == 5:
            kind = "int%d_t" % size
            reg = "c.%s(0)" % ("W" if word else "B")
            out.append("const uint32_t v = %s;" % self.get(word))
            out.append("const unsigned more = (v ^ %s) & 0x%X ? 4 : 0;" % (reg, 0x8000 if word else 0x80))
            out.append("const int32_t r = static_cast<int32_t>(static_cast<%s>(%s)) * static_cast<%s>(v);" % (kind, reg, kind))
            out.append("c.SetW(0, static_cast<uint16_t>(r));")
            if word:
                out.append("c.SetW(2, static_cast<uint16_t>(static_cast<uint32_t>(r) >> 16));")
            out.append("c.Alu%d(0, static_cast<uint%d_t>(r), static_cast<uint%d_t>(r));" % (size, size, size))
            out.append("c.m_s.cf = c.m_s.of = r != static_cast<%s>(r);" % kind)
            insn.more = " + more"
            insn.text = "mul " + name
        else:
            signed = "true" if self.reg == 7 else "false"
            self.shared(*t.key)
            out.append("V30::Rm m{};")
            if self.is_reg:
                out += ["m.isReg = true;", "m.rm = %d;" % self.rm]
            else:
                out += ["m.off = off;", "m.base = base;", "m.addr = (base + off) & 0xFFFFF;"]
            out.append("c.Div%d(m, %s);" % (size, signed))
            out.append("c.Finish(false);")
            insn.flow, insn.cond, insn.ends = "maybe", "c.m_jumped", ["(done)"]
            insn.text = "%s %s" % ("div" if self.reg == 7 else "divu", name)

    def group_ff(self):
        out, t, insn = self.out, self.t, self.insn
        self.modrm(0xFF)
        name = self.operand(True)
        if self.reg < 2:
            out.append("const uint32_t r = N::Step<true, %s>(c, %s);" % ("false" if self.reg else "true", self.get(True)))
            self.put(True, "r")
            insn.text = "%s %s" % ("dec" if self.reg else "inc", name)
        elif self.reg >= 6:
            if self.is_reg and self.rm == 4:
                out.append("N::Push(c, c.W(4) - 2u, %s);" % t.bus())
            else:
                out.append("const uint32_t v = %s;" % self.get(True))
                out.append("N::Push(c, v, %s);" % t.bus())
            insn.text = "push " + name
        else:
            out.append("const uint16_t to = static_cast<uint16_t>(%s);" % self.get(True))
            far = self.reg in (3, 5)
            if far:
                out.append("const uint16_t seg = %s;" % ("to" if self.is_reg else
                           "static_cast<uint16_t>(N::Rd16(c, base, static_cast<uint16_t>(off + 2), %s))" % t.bus()))
            if self.reg == 3:
                out.append("N::Push(c, c.Sg(1), %s);" % t.bus())
            if self.reg < 4:
                out.append("N::Push(c, 0x%04X, %s);" % (self.ip, t.bus()))
                insn.call = True
            if far:
                out.append("c.SetSg(1, seg);")
            insn.flow = "leave"
            self.leave()
            insn.text = "%s%s %s" % ("call" if self.reg < 4 else "br", "f" if far else "", name)

    def second(self):
        out, t, insn = self.out, self.t, self.insn
        out.append("N::Second(c);")
        op = self.byte()
        t.used = 1
        t.form(0x100 | op, 0, 0)
        if not (0x10 <= op < 0x20 or op in (0x28, 0x2A)):  # (the packed decimal strings, the bit fields, BRKEM)
            if op in (0x31, 0x33, 0x39, 0x3B):
                self.byte()  # (its ModR/M is a register's)
            if op in (0x39, 0x3B, 0xFF):
                self.byte()
            self.rare("0f %02X" % op)
            return
        self.modrm(0x100 | op)
        if op == 0x28:
            out += ["const uint32_t v = static_cast<uint32_t>(%s) << 4 | (c.B(0) & 0x0F);" % self.get(False),
                    "const uint8_t al = static_cast<uint8_t>(c.B(0) << 4 | (v >> 8 & 0x0F));"]
            self.put(False, "v")
            out.append("c.SetB(0, al);")
            insn.text = "rol4 " + self.operand(False)
            return
        if op == 0x2A:
            out += ["const uint32_t v = %s;" % self.get(False), "const uint32_t r = (c.B(0) & 0x0Fu) << 4 | v >> 4;"]
            self.put(False, "r")
            out.append("c.SetB(0, static_cast<uint8_t>(v));")
            insn.text = "ror4 " + self.operand(False)
            return
        word, kind = bool(op & 1), op >> 1 & 3
        out.append("%suint32_t v = %s;" % ("const " if not kind else "", self.get(word)))
        mask = 15 if word else 7
        if op >= 0x18:
            bit = "0x%Xu" % (1 << (self.imm8() & mask))
        else:
            out.append("const uint32_t bit = 1u << (c.B(1) & %d);" % mask)
            bit = "bit"
        insn.text = "%s %s,%s" % (["test1", "clr1", "set1", "not1"][kind], self.operand(word), bit)
        if kind == 0:
            self.logic_flags(word, "v & " + bit)
            return
        out.append("v %s %s;" % (["", "&= ~", "|=", "^="][kind], bit) if kind != 1 else "v &= ~%s;" % bit)
        self.put(word, "v")
