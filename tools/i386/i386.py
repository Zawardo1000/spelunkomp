# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
"""Decodes a 386's instruction and writes it as C++ (runtime/native_i386.h's terms), for tools/i386/recompi386.py.

The code segment is a 32-bit one and the data segments are flat (runtime/native_i386.h says when the code runs). The operands and
the clocks are constants; the clocks are those of machine/i386_ops.cpp, which says where they are from. What is `rare` is left to
the interpreter: the segments FS and GS as operands, far transfers, the system instructions, LOCK, and what faults for certain.
"""

REG = {4: "eax ecx edx ebx esp ebp esi edi".split(), 2: "ax cx dx bx sp bp si di".split(), 1: "al cl dl bl ah ch dh bh".split()}
ALU = "add or adc sbb and sub xor cmp".split()
SHIFT = "rol ror rcl rcr shl shr sal sar".split()
CC = "o no b ae e ne be a s ns p np l ge le g".split()
SEG = "es cs ss ds fs gs".split()
SEGC = ["I386::" + s.upper() for s in SEG]


def signed(v, size):
    top = 1 << (size * 8 - 1)
    return (v & (top - 1)) - (v & top)


class Insn:
    def __init__(self, at):
        self.at, self.next, self.text, self.lines = at, at, "", []
        # next: runs on; cond: `cond` jumps to target; jump: always does; leave: goes where only the run knows (eip is set);
        # maybe: `cond` true, the code is left as it is; held: as next, but interrupts may be let in: left with eip set
        self.flow, self.cond, self.target, self.call, self.rare = "next", None, None, False, False
        self.jumps = None  # (what a jump through memory reads: the address without its index, for a switch's table)


class Decoder:
    def __init__(self, fetch, at):
        self.fetch, self.at, self.i = fetch, at, Insn(at)

    def byte(self):
        v = self.fetch(self.at)
        self.at += 1
        if self.at - self.i.at > 15:
            self.i.rare = True
        return v

    def imm(self, size):
        return sum(self.byte() << (8 * n) for n in range(size))

    def reg(self, n, size):
        return "c.m_s.r[%d]" % n if size == 4 else "c.GetReg(%d, %d)" % (n, size)

    def put(self, n, size, v):
        self.do("c.m_s.r[%d] = %s;" % (n, v) if size == 4 else "c.SetRegSz(%d, %d, %s);" % (n, size, v))

    def do(self, line):
        self.i.lines.append(line)

    def clk(self, n):
        self.do("c.cycles += %s;" % n)

    def modrm(self):
        self.m = self.byte()
        self.mod, self.field, self.rm = self.m >> 6, self.m >> 3 & 7, self.m & 7
        self.isreg = self.mod == 3
        self.ea = self.eatext = None
        if self.isreg:
            return
        parts, names, disp, table = [], [], 0, False
        if self.addr32:
            if self.rm == 4:
                sib = self.byte()
                scale, index, base = sib >> 6, sib >> 3 & 7, sib & 7
                bare = base == 5 and self.mod == 0
                if index == 4:  # (no index: the chip scales the base)
                    if not bare:
                        parts.append("(c.m_s.r[%d] << %d)" % (base, scale) if scale else "c.m_s.r[%d]" % base)
                        names.append(REG[4][base] + ("*%d" % (1 << scale) if scale else ""))
                else:
                    if not bare:
                        parts.append("c.m_s.r[%d]" % base)
                        names.append(REG[4][base])
                    parts.append("(c.m_s.r[%d] << %d)" % (index, scale) if scale else "c.m_s.r[%d]" % index)
                    names.append(REG[4][index] + "*%d" % (1 << scale))
                    table = bare and scale == 2
                    self.index = index
                if bare:
                    disp = self.imm(4)
            elif self.rm == 5 and self.mod == 0:
                disp = self.imm(4)
            else:
                parts.append("c.m_s.r[%d]" % self.rm)
                names.append(REG[4][self.rm])
            if self.mod == 1:
                disp = signed(self.byte(), 1) & 0xFFFFFFFF
            elif self.mod == 2:
                disp = self.imm(4)
            if disp or not parts:
                parts.append("0x%Xu" % disp)
                names.append("%X" % disp)
            self.ea = " + ".join(parts)
            self.ea = "(%s)" % self.ea if len(parts) > 1 else self.ea
            if table:
                self.i.jumps = (disp, self.index)
        else:
            parts = [[3, 6], [3, 7], [5, 6], [5, 7], [6], [7], [5], [3]][self.rm]
            if self.rm == 6 and self.mod == 0:
                parts, disp = [], self.imm(2)
            elif self.mod == 1:
                disp = signed(self.byte(), 1) & 0xFFFF
            elif self.mod == 2:
                disp = self.imm(2)
            self.ea = "((%s) & 0xFFFFu)" % " + ".join(["c.m_s.r[%d]" % r for r in parts] + ["0x%Xu" % disp])
            names = [REG[2][r] for r in parts] + ["%X" % disp]
        self.eatext = "[%s%s]" % (SEG[self.seg] + ":" if self.seg is not None else "", "+".join(names))
        if self.seg in (4, 5):
            self.i.rare = True

    def rmtext(self, size):
        return REG[size][self.rm] if self.isreg else self.eatext

    def load(self, size, name="v"):
        """The r/m operand's value in `name`, and its address kept in `a`"""
        if self.isreg:
            self.do("const uint32_t %s = %s;" % (name, self.reg(self.rm, size)))
        else:
            self.do("const uint32_t a = %s;" % self.ea)
            self.do("const uint32_t %s = N::Rd<%d>(c, a);" % (name, size))

    def store(self, size, v, known=True):
        if self.isreg:
            self.put(self.rm, size, v)
        else:
            if self.seg == 1:
                self.i.rare = True  # (a code segment is not written)
            self.do("N::Wr<%d>(c, %s, %s);" % (size, "a" if known else self.ea, v))

    def shared(self, clocks=None):
        self.do("N::Shared(c, 0x%Xu, 0x%Xu, %s, %s);" % (self.i.at, self.at, str(self.op32).lower(), str(self.addr32).lower()))

    def operand(self):
        self.do("N::Operand(c, 0x%02X, %s);" % (self.m, "0" if self.isreg else self.ea))

    def rare(self, text):
        self.i.rare, self.i.flow = True, "leave"
        self.i.text = text

    def relative(self, size):
        """A jump's or call's target (a 16-bit operand cuts it to 16 bits)"""
        d = signed(self.imm(size), size)
        return (self.at + d) & (0xFFFFFFFF if self.op32 else 0xFFFF)

    def decode(self):
        i = self.i
        self.op32 = self.addr32 = True
        self.seg, rep, lock = None, 0, False
        while True:
            op = self.byte()
            if op in (0x26, 0x2E, 0x36, 0x3E):
                self.seg = (op >> 3) & 3
            elif op in (0x64, 0x65):
                self.seg = op - 0x60
            elif op == 0x66:
                self.op32 = False
            elif op == 0x67:
                self.addr32 = False
            elif op == 0xF0:
                lock = True
            elif op in (0xF2, 0xF3):
                rep = op
            else:
                break
            if i.rare:
                break
        if lock or i.rare:
            self.rare("lock" if lock else "too long")
        else:
            self.one(op, rep)
        i.next = self.at
        if i.rare:
            i.lines, i.target, i.call, i.cond, i.jumps = [], None, False, None, None
            i.flow = "leave"
        elif i.flow == "jump" and i.target is None:
            i.flow = "leave"
        return i

    def one(self, op, rep):
        i, V = self.i, 4 if self.op32 else 2
        size = V if op & 1 else 1
        if op == 0x0F:
            return self.two(self.byte())
        if op < 0x40 and op & 7 < 6:
            alu, form = op >> 3, op & 7
            if form < 4:
                self.modrm()
                self.load(size)
                mine = self.reg(self.field, size)
                if form < 2:
                    i.text = "%s %s,%s" % (ALU[alu], self.rmtext(size), REG[size][self.field])
                    self.do("const uint32_t r = c.Alu(%d, v, %s, %d);" % (alu, mine, size))
                    if alu != 7:
                        self.store(size, "r")
                    self.clk(2 if self.isreg else 5 if alu == 7 else 7)
                else:
                    i.text = "%s %s,%s" % (ALU[alu], REG[size][self.field], self.rmtext(size))
                    self.do("const uint32_t r = c.Alu(%d, %s, v, %d);" % (alu, mine, size))
                    if alu != 7:
                        self.put(self.field, size, "r")
                    self.clk(2 if self.isreg else 6)
            else:
                imm = self.imm(size)
                i.text = "%s %s,%X" % (ALU[alu], REG[size][0], imm)
                self.do("const uint32_t r = c.Alu(%d, %s, 0x%Xu, %d);" % (alu, self.reg(0, size), imm, size))
                if alu != 7:
                    self.put(0, size, "r")
                self.clk(2)
        elif op in (0x06, 0x0E, 0x16, 0x1E):
            i.text = "push " + SEG[op >> 3]
            self.do("N::Push<%d>(c, c.m_s.seg[%s].sel);" % (V, SEGC[op >> 3]))
            self.clk(2)
        elif op in (0x07, 0x17, 0x1F):
            self.popseg(op >> 3, 21)
        elif op in (0x27, 0x2F, 0x37, 0x3F):
            i.text = {0x27: "daa", 0x2F: "das", 0x37: "aaa", 0x3F: "aas"}[op]
            self.do("c.%s(%s);" % ("Daa" if op < 0x30 else "Aaa", "true" if op & 8 else "false"))
            self.clk(4)
        elif op < 0x50:
            n = op & 7
            i.text = "%s %s" % ("dec" if op & 8 else "inc", REG[V][n])
            self.put(n, V, "c.%s(%s, %d)" % ("Dec" if op & 8 else "Inc", self.reg(n, V), V))
            self.clk(2)
        elif op < 0x58:
            i.text = "push " + REG[V][op & 7]
            self.do("N::Push<%d>(c, %s);" % (V, self.reg(op & 7, V)))
            self.clk(2)
        elif op < 0x60:
            i.text = "pop " + REG[V][op & 7]
            self.do("const uint32_t v = N::Pop<%d>(c);" % V)
            self.put(op & 7, V, "v")
            self.clk(4)
        elif op in (0x60, 0x61):
            i.text = "popa" if op & 1 else "pusha"
            self.shared()
            self.do("c.%s();" % ("Popa" if op & 1 else "Pusha"))
            self.clk(24 if op & 1 else 18)
        elif op == 0x62:
            self.modrm()
            self.rare("bound")
        elif op == 0x63:
            self.modrm()
            self.rare("arpl")
        elif op in (0x68, 0x6A):
            v = self.imm(V) if op == 0x68 else signed(self.byte(), 1) & (1 << V * 8) - 1
            i.text = "push %X" % v
            self.do("N::Push<%d>(c, 0x%Xu);" % (V, v))
            self.clk(2)
        elif op in (0x69, 0x6B):
            self.modrm()
            self.load(V)
            imm = self.imm(V) if op == 0x69 else signed(self.byte(), 1) & (1 << V * 8) - 1
            i.text = "imul %s,%s,%X" % (REG[V][self.field], self.rmtext(V), imm)
            bits = max(3, (~imm & (1 << V * 8) - 1 if imm >> (V * 8 - 1) else imm).bit_length())
            self.put(self.field, V, "c.Imul3(v, 0x%Xu, %d)" % (imm, V))
            self.clk(6 + bits + (0 if self.isreg else 3))
        elif op in (0x6C, 0x6D, 0x6E, 0x6F) or 0xA4 <= op < 0xA8 or 0xAA <= op < 0xB0:
            name = {0x6C: "ins", 0x6E: "outs", 0xA4: "movs", 0xA6: "cmps", 0xAA: "stos", 0xAC: "lods", 0xAE: "scas"}[op & 0xFE]
            i.text = "%s%s%s" % ({0: "", 0xF2: "repne ", 0xF3: "rep "}[rep], name, {1: "b", 2: "w", 4: "d"}[size])
            if self.seg in (4, 5):
                i.rare = True
            call = "N::String(c, 0x%02X, 0x%Xu, 0x%Xu, %s, %s, 0x%02X, %d)" % (op, i.at, self.at, str(self.op32).lower(), str(self.addr32).lower(), rep, -1 if self.seg is None else self.seg)
            if rep:
                i.flow, i.cond = "maybe", call
            else:
                self.do(call + ";")
        elif op < 0x80:
            i.target = self.relative(1)
            self.jcc(op & 15)
        elif op < 0x84:
            self.modrm()
            self.load(size)
            imm = signed(self.byte(), 1) & (1 << size * 8) - 1 if op == 0x83 else self.imm(size)
            i.text = "%s %s,%X" % (ALU[self.field], self.rmtext(size), imm)
            self.do("const uint32_t r = c.Alu(%d, v, 0x%Xu, %d);" % (self.field, imm, size))
            if self.field != 7:
                self.store(size, "r")
            self.clk(2 if self.isreg else 5 if self.field == 7 else 7)
        elif op < 0x86:
            self.modrm()
            self.load(size)
            i.text = "test %s,%s" % (self.rmtext(size), REG[size][self.field])
            self.do("c.Alu(4, v, %s, %d);" % (self.reg(self.field, size), size))
            self.clk(2 if self.isreg else 5)
        elif op < 0x88:
            self.modrm()
            i.text = "xchg %s,%s" % (self.rmtext(size), REG[size][self.field])
            self.load(size)
            self.do("const uint32_t b = %s;" % self.reg(self.field, size))
            self.store(size, "b")
            self.put(self.field, size, "v")
            self.clk(3 if self.isreg else 5)
        elif op < 0x8A:
            self.modrm()
            i.text = "mov %s,%s" % (self.rmtext(size), REG[size][self.field])
            self.store(size, self.reg(self.field, size), False)
            self.clk(2)
        elif op < 0x8C:
            self.modrm()
            i.text = "mov %s,%s" % (REG[size][self.field], self.rmtext(size))
            self.load(size)
            self.put(self.field, size, "v")
            self.clk(2 if self.isreg else 4)
        elif op == 0x8C:
            self.modrm()
            if self.field > 5:
                return self.rare("mov sreg ?")
            i.text = "mov %s,%s" % (self.rmtext(V if self.isreg else 2), SEG[self.field])
            self.store(V if self.isreg else 2, "c.m_s.seg[%s].sel" % SEGC[self.field], False)
            self.clk(2)
        elif op == 0x8D:
            self.modrm()
            i.rare = self.isreg  # (an address alone: FS and GS are nothing to it)
            i.text = "lea %s,%s" % (REG[V][self.field], self.rmtext(V))
            if not self.isreg:
                self.put(self.field, V, self.ea)
            self.clk(2)
        elif op == 0x8E:
            self.modrm()
            if self.field > 5 or self.field == 1:
                return self.rare("mov sreg ?")
            i.text = "mov %s,%s" % (SEG[self.field], self.rmtext(2))
            self.load(2)
            self.shared()
            self.do("c.LoadSeg(%s, static_cast<uint16_t>(v));" % SEGC[self.field])
            if self.field == 2:
                self.do("c.m_s.shadow = 1;")
            self.clk(18 if self.isreg else 19)
            i.flow = "held"
        elif op == 0x8F:
            self.modrm()
            if self.field:
                return self.rare("pop ?")
            i.text = "pop " + self.rmtext(V)
            self.do("const uint32_t v = N::Pop<%d>(c);" % V)
            self.store(V, "v", False)
            self.clk(4 if self.isreg else 5)
        elif op == 0x90:
            i.text = "nop"
            self.clk(3)
        elif op < 0x98:
            n = op & 7
            i.text = "xchg %s,%s" % (REG[V][0], REG[V][n])
            self.do("const uint32_t x = %s, y = %s;" % (self.reg(0, V), self.reg(n, V)))
            self.put(0, V, "y")
            self.put(n, V, "x")
            self.clk(3)
        elif op == 0x98:
            i.text = "cwde" if self.op32 else "cbw"
            self.put(0, V, "static_cast<uint32_t>(static_cast<int32_t>(static_cast<int%d_t>(c.m_s.r[0])))" % (V * 4))
            self.clk(3)
        elif op == 0x99:
            i.text = "cdq" if self.op32 else "cwd"
            self.put(2, V, "c.m_s.r[0] & 0x%Xu ? 0x%Xu : 0" % (1 << (V * 8 - 1), (1 << V * 8) - 1))
            self.clk(2)
        elif op in (0x9A, 0xEA):
            self.imm(V + 2)
            self.rare("call far" if op == 0x9A else "jmp far")
        elif op == 0x9C:
            i.text = "pushf"
            self.do("N::Push<%d>(c, c.m_s.eflags & 0xFFFFu);" % V)
            self.clk(4)
        elif op == 0x9D:
            i.text = "popf"
            self.do("const uint32_t v = N::Pop<%d>(c);" % V)
            self.do("c.m_s.eflags = (c.m_s.eflags & ~0x7FD5u) | (v & 0x7FD5u) | 2;")
            self.clk(5)
            i.flow = "held"
        elif op == 0x9E:
            i.text = "sahf"
            self.do("c.m_s.eflags = (c.m_s.eflags & ~0xD5u) | (c.m_s.r[0] >> 8 & 0xD5);")
            self.clk(3)
        elif op == 0x9F:
            i.text = "lahf"
            self.put(4, 1, "(c.m_s.eflags & 0xD5) | 2")
            self.clk(2)
        elif 0xA0 <= op < 0xA4:
            at = self.imm(4 if self.addr32 else 2)
            if self.seg in (4, 5) or (self.seg == 1 and op > 0xA1):
                i.rare = True
            if op < 0xA2:
                i.text = "mov %s,[%X]" % (REG[size][0], at)
                self.do("const uint32_t v = N::Rd<%d>(c, 0x%Xu);" % (size, at))
                self.put(0, size, "v")
                self.clk(4)
            else:
                i.text = "mov [%X],%s" % (at, REG[size][0])
                self.do("N::Wr<%d>(c, 0x%Xu, %s);" % (size, at, self.reg(0, size)))
                self.clk(2)
        elif op in (0xA8, 0xA9):
            imm = self.imm(size)
            i.text = "test %s,%X" % (REG[size][0], imm)
            self.do("c.Alu(4, %s, 0x%Xu, %d);" % (self.reg(0, size), imm, size))
            self.clk(2)
        elif 0xB0 <= op < 0xC0:
            s = 1 if op < 0xB8 else V
            imm = self.imm(s)
            i.text = "mov %s,%X" % (REG[s][op & 7], imm)
            self.put(op & 7, s, "0x%Xu" % imm)
            self.clk(2)
        elif op in (0xC0, 0xC1) or 0xD0 <= op < 0xD4:
            self.modrm()
            self.load(size)
            count = self.byte() if op < 0xD0 else 1
            i.text = "%s %s,%s" % (SHIFT[self.field], self.rmtext(size), "cl" if op > 0xD1 else "%X" % count)
            if op > 0xD1:
                self.do("const uint32_t n = c.m_s.r[1] & 31;")
                self.do("const uint32_t r = c.Shift(%d, v, n, %d);" % (self.field, size))
                self.do("if (n) {")
                self.store(size, "r")
                self.do("}")
            elif count & 31:
                self.do("const uint32_t r = c.Shift(%d, v, %d, %d);" % (self.field, count & 31, size))
                self.store(size, "r")
            self.clk(3 if self.isreg else 7)
        elif op in (0xC2, 0xC3):
            extra = self.imm(2) if op == 0xC2 else 0
            i.text = "ret" + (" %X" % extra if extra else "")
            self.do("c.m_s.eip = N::Pop<%d>(c);" % V)
            if extra:
                self.do("c.m_s.r[4] += 0x%Xu;" % extra)
            self.clk(11)
            i.flow = "leave"
        elif op in (0xC4, 0xC5):
            self.modrm()
            self.rare("les" if op == 0xC4 else "lds")
        elif op in (0xC6, 0xC7):
            self.modrm()
            if self.field:
                return self.rare("mov ?")
            imm = self.imm(size)
            i.text = "mov %s,%X" % (self.rmtext(size), imm)
            self.store(size, "0x%Xu" % imm, False)
            self.clk(2)
        elif op == 0xC8:
            alloc, level = self.imm(2), self.byte() & 31
            if level:
                return self.rare("enter %X,%d" % (alloc, level))
            i.text = "enter %X,0" % alloc
            self.do("N::Push<%d>(c, c.m_s.r[5]);" % V)
            self.put(5, V, "c.m_s.r[4]")
            self.do("c.m_s.r[4] -= 0x%Xu;" % alloc)
            self.clk(10)
        elif op == 0xC9:
            i.text = "leave"
            self.do("c.m_s.r[4] = c.m_s.r[5];")
            self.do("const uint32_t v = N::Pop<%d>(c);" % V)
            self.put(5, V, "v")
            self.clk(4)
        elif op in (0xCA, 0xCB):
            self.rare("retf")
        elif op == 0xCF:
            i.text = "iret"
            self.shared()
            self.do("c.Iret();")
            i.flow = "leave"
        elif op == 0xD4:
            if not self.byte():
                i.rare = True
            base = self.fetch(self.at - 1)
            i.text = "aam %X" % base
            self.do("const uint32_t al = c.m_s.r[0] & 0xFF;")
            self.put(0, 2, "al / 0x%Xu << 8 | al %% 0x%Xu" % (base or 1, base or 1))
            self.do("c.SetSzp(al %% 0x%Xu, 1);" % (base or 1))
            self.do("c.m_s.eflags &= ~0x811u;")
            self.clk(17)
        elif op == 0xD5:
            base = self.byte()
            i.text = "aad %X" % base
            self.do("const uint32_t al = ((c.m_s.r[0] >> 8 & 0xFF) * 0x%Xu + (c.m_s.r[0] & 0xFF)) & 0xFF;" % base)
            self.put(0, 2, "al")
            self.do("c.SetSzp(al, 1);")
            self.do("c.m_s.eflags &= ~0x811u;")
            self.clk(19)
        elif op == 0xD7:
            if self.seg in (4, 5):
                i.rare = True
            i.text = "xlat"
            self.do("const uint32_t v = N::Rd<1>(c, (c.m_s.r[3] + (c.m_s.r[0] & 0xFF)) & 0x%Xu);" % (0xFFFFFFFF if self.addr32 else 0xFFFF))
            self.put(0, 1, "v")
            self.clk(5)
        elif 0xE0 <= op < 0xE4:
            i.target = self.relative(1)
            s = 4 if self.addr32 else 2
            i.text = "%s %X" % (["loopne", "loope", "loop", "jcxz"][op & 3], i.target)
            i.flow = "cond"
            if op == 0xE3:
                self.do("const bool take = %s == 0;" % self.reg(1, s))
                self.clk("take ? 10 : 5")
            else:
                self.put(1, s, "%s - 1" % self.reg(1, s))
                self.do("const bool take = %s != 0%s;" % (self.reg(1, s), ["&& !(c.m_s.eflags & I386::kZF)", "&& (c.m_s.eflags & I386::kZF)", ""][op & 3]))
                self.clk(12)
            i.cond = "take"
        elif op in (0xE4, 0xE5, 0xEC, 0xED, 0xE6, 0xE7, 0xEE, 0xEF):
            port = "static_cast<uint16_t>(c.m_s.r[2])" if op & 8 else "0x%X" % self.byte()
            if op & 2:
                i.text = "out"
                self.do("c.m_bus.Out%d(%s, static_cast<uint%d_t>(c.m_s.r[0]));" % (size * 8, port, size * 8))
                self.clk(11 if op & 8 else 10)
            else:
                i.text = "in"
                self.put(0, size, "c.m_bus.In%d(%s)" % (size * 8, port))
                self.clk(13 if op & 8 else 12)
        elif op == 0xE8:
            i.target = self.relative(V)
            i.text = "call %X" % i.target
            self.do("N::Push<%d>(c, 0x%Xu);" % (V, self.at))
            self.clk(8)
            i.flow, i.call = "jump", True
        elif op in (0xE9, 0xEB):
            i.target = self.relative(V if op == 0xE9 else 1)
            i.text = "jmp %X" % i.target
            self.clk(8)
            i.flow = "jump"
        elif op == 0xF4:
            i.text = "hlt"
            self.do("c.m_s.halted = 1;")
            self.do("c.m_s.eip = 0x%Xu;" % self.at)
            self.clk(5)
            i.flow, i.call = "leave", True
        elif op in (0xF5, 0xF8, 0xF9, 0xFA, 0xFC, 0xFD):
            i.text = {0xF5: "cmc", 0xF8: "clc", 0xF9: "stc", 0xFA: "cli", 0xFC: "cld", 0xFD: "std"}[op]
            self.do("c.m_s.eflags %s;" % {0xF5: "^= I386::kCF", 0xF8: "&= ~I386::kCF", 0xF9: "|= I386::kCF", 0xFA: "&= ~I386::kIF",
                                          0xFC: "&= ~I386::kDF", 0xFD: "|= I386::kDF"}[op])
            self.clk(3 if op == 0xFA else 2)
        elif op == 0xFB:
            i.text = "sti"
            self.do("c.m_s.eflags |= I386::kIF;")
            self.do("c.m_s.shadow = 1;")
            self.clk(3)
            i.flow = "held"
        elif op in (0xF6, 0xF7):
            self.unary(size)
        elif op in (0xFE, 0xFF):
            self.group5(op, size, V)
        else:
            if op in (0xCD,):
                self.byte()
            self.rare("? %02X" % op)

    def jcc(self, cc):
        self.i.text = "j%s %X" % (CC[cc], self.i.target)
        self.do("const bool take = c.Condition(%d);" % cc)
        self.clk("take ? 8 : 3")
        self.i.flow, self.i.cond = "cond", "take"

    def popseg(self, seg, clocks):
        self.i.text = "pop " + SEG[seg]
        self.shared()
        self.do("c.PopSeg(%s);" % SEGC[seg])
        if seg == 2:
            self.do("c.m_s.shadow = 1;")
        self.clk(clocks)
        self.i.flow = "held"

    def unary(self, size):
        i = self.i
        self.modrm()
        name = ["test", "test", "not", "neg", "mul", "imul", "div", "idiv"][self.field]
        i.text = "%s %s" % (name, self.rmtext(size))
        more = 0 if self.isreg else 3
        self.load(size)
        if self.field < 2:
            imm = self.imm(size)
            i.text += ",%X" % imm
            self.do("c.Alu(4, v, 0x%Xu, %d);" % (imm, size))
            self.clk(2 if self.isreg else 5)
        elif self.field == 2:
            self.store(size, "~v & 0x%Xu" % ((1 << size * 8) - 1))
            self.clk(2 if self.isreg else 6)
        elif self.field == 3:
            self.do("const uint32_t r = c.Alu(5, 0, v, %d);" % size)
            self.store(size, "r")
            self.clk(2 if self.isreg else 6)
        elif self.field < 6:
            sign = "true" if self.field == 5 else "false"
            self.do("c.Mul(v, %d, %s);" % (size, sign))
            self.clk("%d + i386core::SignificantBits(v, %d, %s)" % (6 + more, size, sign))
        else:
            self.shared()
            self.do("c.Div(v, %d, %s);" % (size, "true" if self.field == 7 else "false"))
            self.clk({1: 14, 2: 22, 4: 38}[size] + (5 if self.field == 7 else 0) + more)

    def group5(self, op, size, V):
        i = self.i
        self.modrm()
        if self.field > 6 or (op == 0xFE and self.field > 1):
            return self.rare("? FF")
        if self.field in (3, 5):
            return self.rare("call far []" if self.field == 3 else "jmp far []")
        jumps, i.jumps = i.jumps, None
        s = size if self.field < 2 else V
        i.text = "%s %s" % (["inc", "dec", "call", "", "jmp", "", "push"][self.field], self.rmtext(s))
        self.load(s)
        if self.field < 2:
            self.do("const uint32_t r = c.%s(v, %d);" % (["Inc", "Dec"][self.field], s))
            self.store(s, "r")
            self.clk(2 if self.isreg else 6)
        elif self.field == 6:
            self.do("N::Push<%d>(c, v);" % V)
            self.clk(2 if self.isreg else 5)
        else:
            if self.field == 2:
                self.do("N::Push<%d>(c, 0x%Xu);" % (V, self.at))
                i.call = True
            self.do("c.m_s.eip = v;")
            self.clk(8 if self.isreg else 11)
            i.flow, i.jumps = "leave", jumps if V == 4 else None

    def two(self, op):
        i, V = self.i, 4 if self.op32 else 2
        if 0x80 <= op < 0x90:
            i.target = self.relative(V)
            self.jcc(op & 15)
        elif 0x90 <= op < 0xA0:
            self.modrm()
            i.text = "set%s %s" % (CC[op & 15], self.rmtext(1))
            self.store(1, "c.Condition(%d) ? 1 : 0" % (op & 15), False)
            self.clk(4 if self.isreg else 5)
        elif op in (0xA0, 0xA8):
            seg = 4 if op == 0xA0 else 5
            i.text = "push " + SEG[seg]
            self.do("N::Push<%d>(c, c.m_s.seg[%s].sel);" % (V, SEGC[seg]))
            self.clk(2)
        elif op in (0xA1, 0xA9):
            self.popseg(4 if op == 0xA1 else 5, 22)
        elif op in (0xA3, 0xAB, 0xB3, 0xBB, 0xBA):
            self.modrm()
            kind = self.field - 4 if op == 0xBA else {0xA3: 0, 0xAB: 1, 0xB3: 2, 0xBB: 3}[op]
            if kind < 0:
                return self.rare("bt ?")
            bit = "0x%Xu" % self.byte() if op == 0xBA else self.reg(self.field, V)
            i.text = "%s %s,%s" % (["bt", "bts", "btr", "btc"][kind], self.rmtext(V), bit[:-1] if op == 0xBA else REG[V][self.field])
            if kind and self.seg == 1:
                i.rare = True
            self.shared()
            self.operand()
            self.do("c.BitTest(%d, %s, %s);" % (kind, bit, "true" if op == 0xBA else "false"))
            memory = (6 if kind == 0 else 8) if op == 0xBA else (12 if kind == 0 else 13)
            self.clk((3 if kind == 0 else 6) if self.isreg else memory)
        elif op in (0xA4, 0xA5, 0xAC, 0xAD):
            self.modrm()
            i.text = "%s %s,%s" % ("shrd" if op >= 0xAC else "shld", self.rmtext(V), REG[V][self.field])
            self.load(V)
            self.do("const uint32_t n = %s;" % ("c.m_s.r[1] & 31" if op & 1 else "%d" % (self.byte() & 31)))
            self.do("const uint32_t r = c.DoubleShift(%s, v, %s, n, %d);" % ("true" if op >= 0xAC else "false", self.reg(self.field, V), V))
            self.do("if (n) {")
            self.store(V, "r")
            self.do("}")
            self.clk(3 if self.isreg else 7)
        elif op == 0xAF:
            self.modrm()
            i.text = "imul %s,%s" % (REG[V][self.field], self.rmtext(V))
            self.load(V)
            self.put(self.field, V, "c.Imul3(%s, v, %d)" % (self.reg(self.field, V), V))
            self.clk("%d + i386core::SignificantBits(v, %d, true)" % (6 if self.isreg else 9, V))
        elif op in (0xB6, 0xB7, 0xBE, 0xBF):
            self.modrm()
            s = 2 if op & 1 else 1
            i.text = "%s %s,%s" % ("movsx" if op > 0xB7 else "movzx", REG[V][self.field], self.rmtext(s))
            self.load(s)
            self.put(self.field, V, "static_cast<uint32_t>(i386core::SignExtend(v, %d))" % s if op > 0xB7 else "v")
            self.clk(3 if self.isreg else 6)
        elif op in (0xBC, 0xBD):
            self.modrm()
            i.text = "%s %s,%s" % ("bsr" if op & 1 else "bsf", REG[V][self.field], self.rmtext(V))
            self.load(V)
            self.do("const uint32_t r = N::Scan(c, %s, v, %s, %d);" % ("true" if op & 1 else "false", self.reg(self.field, V), V))
            self.put(self.field, V, "r")
        else:
            if op in (0x00, 0x01, 0x02, 0x03, 0xB2, 0xB4, 0xB5, 0x20, 0x21, 0x22, 0x23, 0x24, 0x26):
                self.modrm()
            self.rare("0F %02X" % op)
