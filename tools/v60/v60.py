# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
"""Decodes a V60's instructions, and writes each as C++ (for recompv60.py).

What each does is as the interpreter has it (third_party/v60, MAME's V60: THIRD_PARTY_NOTICES.md), its operands taken in the same
order; the values and the flags are worked out by runtime/native_v60.h. What is left to the interpreter (`rare`): the tasks, the
traps, the I/O space, the strings, the bit fields, the decimal and floating-point instructions, and the operands the interpreter
refuses."""

T = {0: "uint8_t", 1: "uint16_t", 2: "uint32_t"}
SIZE = {0: 1, 1: 2, 2: 4, 3: 8}


class Rare(Exception):
    pass


class Insn:
    def __init__(self, at):
        self.at = at
        self.next = None      # the instruction after
        self.lines = []       # its C++
        self.text = ""
        self.flow = "next"    # next, cond (a branch that may be taken), jump (always, to `target`), leave (the pc is set)
        self.cond = None
        self.target = None
        self.call = False     # the instruction after is come back to
        self.rare = False
        self.writes = False   # it can bring an interrupt
        self.table = None     # a jump through a table: where the table is


class Operand:
    """A place: a register, an address (in C++), or a value. `written`: the address when it is only written to, if that is another"""
    written = table = None

    def __init__(self, length, text, reg=None, address=None, value=None, before=(), after=(), fixed=None):
        self.length, self.text, self.reg, self.address, self.value = length, text, reg, address, value
        self.before, self.after, self.fixed = list(before), list(after), fixed


def s8(v):
    return v - 0x100 if v & 0x80 else v


def s16(v):
    return v - 0x10000 if v & 0x8000 else v


def hexed(v):
    return "0x%Xu" % (v & 0xFFFFFFFF)


def r(n):
    return "c.m_reg[%d]" % n


def plus(what, v):
    return what if v & 0xFFFFFFFF == 0 else "%s + %s" % (what, hexed(v))


NAMES = {29: "ap", 30: "fp", 31: "sp"}


def name(n):
    return NAMES.get(n, "r%d" % n)


BRANCH = ["c.m_flags.OV", "c.m_flags.CY", "c.m_flags.Z", "(c.m_flags.CY | c.m_flags.Z)", "c.m_flags.S", None,
          "(c.m_flags.S ^ c.m_flags.OV)", "((c.m_flags.S ^ c.m_flags.OV) | c.m_flags.Z)"]
BRANCH_NAMES = ["bv", "bnv", "bl", "bnl", "be", "bne", "bnh", "bh", "bn", "bp", "br", "?", "blt", "bge", "ble", "bgt"]

# opcode -> name, dim: d = f(d, s), the first operand's dim if it is another
TWO = {}
for base, title in ((0x80, "add"), (0x88, "or"), (0x90, "addc"), (0x98, "subc"), (0xA0, "and"), (0xA8, "sub"), (0xB0, "xor"),
                    (0x81, "mul"), (0x91, "mulu"), (0xA1, "div"), (0xB1, "divu"), (0x50, "rem"), (0x51, "remu")):
    for dim in range(3):
        TWO[base + 2 * dim] = (title, dim, dim)
for base, title in ((0x89, "rot"), (0x99, "rotc"), (0xA9, "shl"), (0xB9, "sha")):
    for dim in range(3):
        TWO[base + 2 * dim] = (title, dim, 0)
for op, title in ((0x97, "set1"), (0xA7, "clr1"), (0xB7, "not1")):
    TWO[op] = (title, 2, 2)
# opcode -> name, the first's dim, the second's, the value written (from a)
MOVE = {
    0x08: ("rvbit", 0, 0, "N::ReverseBits(a)"), 0x09: ("mov", 0, 0, "a"), 0x0A: ("movs", 0, 1, "static_cast<int8_t>(a)"), 0x0B: ("movz", 0, 1, "a"),
    0x0C: ("movs", 0, 2, "static_cast<int8_t>(a)"), 0x0D: ("movz", 0, 2, "a"), 0x19: ("movt", 1, 0, "N::Cut<uint8_t>(c, static_cast<uint16_t>(a))"),
    0x1B: ("mov", 1, 1, "a"), 0x1C: ("movs", 1, 2, "static_cast<int16_t>(a)"), 0x1D: ("movz", 1, 2, "a"),
    0x29: ("movt", 2, 0, "N::Cut<uint8_t>(c, a)"), 0x2B: ("movt", 2, 1, "N::Cut<uint16_t>(c, a)"), 0x2C: ("rvbyt", 2, 2, "N::ReverseBytes(a)"),
    0x2D: ("mov", 2, 2, "a"), 0x47: ("setf", 0, 0, "N::SetF(c, a)"),
}
for dim in range(3):
    MOVE[0x38 + 2 * dim] = ("not", dim, dim, "N::Not<%s>(c, static_cast<%s>(a))" % (T[dim], T[dim]))
    MOVE[0x39 + 2 * dim] = ("neg", dim, dim, "N::Neg<%s>(c, static_cast<%s>(a))" % (T[dim], T[dim]))
SUFFIX = "bhwd"


class Decoder:
    def __init__(self, fetch, at):
        self.fetch, self.i = fetch, Insn(at)

    def b(self, a):
        return self.fetch(a)

    def h(self, a):
        return self.fetch(a) | self.fetch(a + 1) << 8

    def w(self, a):
        return self.h(a) | self.h(a + 2) << 16

    def out(self, *lines):
        self.i.lines += lines

    def disp(self, a, kind):
        """A displacement (kind 0, 1, 2: 8, 16, 32 bits) and its length"""
        return (s8(self.b(a)), 1) if kind == 0 else (s16(self.h(a)), 2) if kind == 1 else (self.w(a), 4)

    def operand(self, a, m, dim):
        """The operand whose bytes are at `a`"""
        pc, size = self.i.at, SIZE[dim]
        mod = self.b(a)
        n, mode = mod & 31, mod >> 5

        def mem(length, text, base, extra=0, index=None, deferred=False, second=0, direct=False):
            # (base: a register's number, None for a fixed address)
            address = hexed(extra) if base is None else plus(r(base), extra)
            fixed = extra & 0xFFFFFFFF if base is None and not deferred and index is None else None
            if deferred:
                address = plus("N::Rd<uint32_t>(c, %s)" % address, second)
            unscaled = "%s + %s" % (address, r(index)) if index is not None else None
            if index is not None:
                address += " + %s%s" % (r(index), " * %d" % size if size > 1 else "")
            o = Operand(length, text, address=address, fixed=fixed)
            if index is not None and base is None and not deferred:
                o.table = extra & 0xFFFFFFFF
            if deferred and direct:
                o.written = unscaled  # (the interpreter does not scale the index of this one when it writes: kept so)
            return o
        if m:
            if mode < 3:
                d1, k = self.disp(a + 1, mode)
                d2, _ = self.disp(a + 1 + k, mode)
                return mem(1 + 2 * k, "%X[%X[%s]]" % (d2 & 0xFFFFFFFF, d1 & 0xFFFFFFFF, name(n)), n, d1, deferred=True, second=d2)
            if mode == 3:
                return Operand(1, name(n), reg=n)
            if mode == 4:
                return Operand(1, "[%s+]" % name(n), address=r(n), after=["%s += %d;" % (r(n), size)])
            if mode == 5:
                return Operand(1, "[-%s]" % name(n), address=r(n), before=["%s -= %d;" % (r(n), size)])
            if mode == 7:
                raise Rare
            mod2 = self.b(a + 1)
            base, mode2 = mod2 & 31, mod2 >> 5
            if mode2 == 3:
                return mem(2, "[%s](%s)" % (name(base), name(n)), base, index=n)
            if mode2 < 7:
                d, k = self.disp(a + 2, mode2 & 3)
                return mem(2 + k, ("[%X[%s]](%s)" if mode2 >= 4 else "%X[%s](%s)") % (d & 0xFFFFFFFF, name(base), name(n)), base, d, index=n, deferred=mode2 >= 4)
            if not mod2 & 0x10 or mod2 & 4:
                raise Rare
            deferred, kind = bool(mod2 & 8), mod2 & 3
            if kind == 3:
                where, k = self.w(a + 2), 4
            else:
                d, k = self.disp(a + 2, kind)
                where = pc + d
            return mem(2 + k, ("[%X](%s)" if deferred else "%X(%s)") % (where & 0xFFFFFFFF, name(n)), None, where, index=n, deferred=deferred, direct=kind == 3)
        if mode < 3:
            d, k = self.disp(a + 1, mode)
            return mem(1 + k, "%X[%s]" % (d & 0xFFFFFFFF, name(n)), n, d)
        if mode == 3:
            return mem(1, "[%s]" % name(n), n)
        if mode < 7:
            d, k = self.disp(a + 1, mode - 4)
            return mem(1 + k, "[%X[%s]]" % (d & 0xFFFFFFFF, name(n)), n, d, deferred=True)
        if n < 16:
            return Operand(1, "#%X" % n, value=n)
        if n == 20:
            if dim == 3:
                raise Rare
            v = self.b(a + 1) if dim == 0 else self.h(a + 1) if dim == 1 else self.w(a + 1)
            return Operand(1 + size, "#%X" % v, value=v)
        if n in (16, 17, 18, 24, 25, 26):
            d, k = self.disp(a + 1, n & 3)
            return mem(1 + k, ("[%X]" if n >= 24 else "%X") % ((pc + d) & 0xFFFFFFFF), None, pc + d, deferred=n >= 24)
        if n in (19, 27):
            where = self.w(a + 1)
            return mem(5, ("[%X]" if n == 27 else "%X") % where, None, where, deferred=n == 27)
        if 28 <= n < 31:
            d1, k = self.disp(a + 1, n - 28)
            d2, _ = self.disp(a + 1 + k, n - 28)
            return mem(1 + 2 * k, "%X[%X]" % (d2 & 0xFFFFFFFF, (pc + d1) & 0xFFFFFFFF), None, pc + d1, deferred=True, second=d2)
        raise Rare

    # What is done with one: its value in `to`; its address in `to` (for what is then read and written); a value put in it
    def value(self, o, dim, to):
        if o.value is not None:
            self.out("const uint32_t %s = %s;" % (to, hexed(o.value)))
        elif o.reg is not None:
            self.out("const uint32_t %s = %s;" % (to, r(o.reg) if dim == 2 else "static_cast<%s>(%s)" % (T[dim], r(o.reg))))
        else:
            if dim > 2:
                raise Rare
            self.out(*o.before)
            self.out("const uint32_t %s = N::Rd<%s>(c, %s);" % (to, T[dim], o.address))
            self.out(*o.after)

    def place(self, o, to):
        if o.value is not None:
            raise Rare
        if o.reg is None:
            self.out(*o.before)
            self.out("const uint32_t %s = %s;" % (to, o.address))
            self.out(*o.after)

    def load(self, o, dim, where):
        if o.reg is not None:
            return r(o.reg) if dim == 2 else "static_cast<%s>(%s)" % (T[dim], r(o.reg))
        return "static_cast<%s>(N::Rd<%s>(c, %s))" % (T[dim], T[dim], where)

    def store(self, o, dim, where, value):
        if o.reg is not None:
            self.out("N::Reg<%s>(%s, %s);" % (T[dim], r(o.reg), value))
        else:
            self.out("N::Wr<%s>(c, %s, %s);" % (T[dim], where, value))
            self.i.writes = True

    def put(self, o, dim, value):
        if o.value is not None:
            raise Rare
        if o.reg is None:
            self.out(*o.before)
        self.store(o, dim, o.written or o.address, value)
        if o.reg is None:
            self.out(*o.after)

    def pair(self, dim1, dim2):
        """The two operands of formats I and II, and whether the second is taken first (a register, before the first's address)"""
        at = self.i.at
        flags = self.b(at + 1)
        low = Operand(0, name(flags & 31), reg=flags & 31)
        if flags & 0x80:
            one = self.operand(at + 2, flags & 0x40, dim1)
            two = self.operand(at + 2 + one.length, flags & 0x20, dim2)
            first = False
        elif flags & 0x20:
            one, two, first = self.operand(at + 2, flags & 0x40, dim1), low, True
        else:
            one, two, first = low, self.operand(at + 2, flags & 0x40, dim2), False
        self.i.next = at + 2 + one.length + two.length
        return one, two, first

    def decode(self):
        try:
            self.instruction()
        except Rare:
            self.i.rare = True
            self.i.flow = "leave"
            self.i.lines, self.i.target, self.i.call, self.i.table = [], None, False, None
            self.i.text = "%02X ?" % self.b(self.i.at)
        return self.i

    def instruction(self):
        i, at = self.i, self.i.at
        op = self.b(at)
        if op in TWO:
            title, dim, dim1 = TWO[op]
            one, two, _ = self.pair(dim1, dim)
            self.value(one, dim1, "a")
            self.place(two, "p")
            fn, t = title.capitalize(), T[dim]
            d = self.load(two, dim, "p")
            if title in ("set1", "clr1", "not1"):
                self.out("const uint32_t v = N::%s(c, %s, a);" % (fn, d))
            elif title in ("rot", "rotc", "shl", "sha"):
                self.out("const %s v = N::%s<%s>(c, %s, a);" % (t, fn, t, d))
            else:
                self.out("const %s v = N::%s<%s>(c, %s, static_cast<%s>(a));" % (t, fn, t, d, t))
            self.store(two, dim, "p", "v")
            i.text = "%s.%s %s,%s" % (title, SUFFIX[dim], one.text, two.text)
        elif op in MOVE:
            title, dim1, dim, value = MOVE[op]
            one, two, _ = self.pair(dim1, dim)
            self.value(one, dim1, "a")
            if value != "a" or dim != 2:
                self.out("const %s v = static_cast<%s>(%s);" % (T[dim], T[dim], value))
                value = "v"
            self.put(two, dim, value)
            i.text = "%s.%s %s,%s" % (title, SUFFIX[dim1] + (SUFFIX[dim] if dim != dim1 else ""), one.text, two.text)
        elif op in (0x40, 0x42, 0x44):  # movea
            one, two, _ = self.pair((op & 7) >> 1, 2)
            if one.reg is not None:
                raise Rare
            self.place(one, "a")
            self.put(two, 2, "a")
            i.text = "movea.%s %s,%s" % (SUFFIX[(op & 7) >> 1], one.text, two.text)
        elif op in (0xB8, 0xBA, 0xBC, 0x87):  # cmp, test1
            dim = 2 if op == 0x87 else (op & 7) >> 1
            one, two, first = self.pair(dim, dim)
            for o, to in ((two, "b"), (one, "a")) if first else ((one, "a"), (two, "b")):
                self.value(o, dim, to)
            self.out("N::Bit(c, b, a);" if op == 0x87 else "N::Sub<%s>(c, static_cast<%s>(b), static_cast<%s>(a));" % (T[dim], T[dim], T[dim]))
            i.text = "%s.%s %s,%s" % ("test1" if op == 0x87 else "cmp", SUFFIX[dim], one.text, two.text)
        elif op in (0x41, 0x43, 0x45):  # xch
            dim = (op & 7) >> 1
            one, two, _ = self.pair(dim, dim)
            self.place(one, "p")
            self.place(two, "q")
            self.out("const %s a = %s;" % (T[dim], self.load(one, dim, "p")), "const %s b = %s;" % (T[dim], self.load(two, dim, "q")))
            self.store(one, dim, "p", "b")
            self.store(two, dim, "q", "a")
            i.text = "xch.%s %s,%s" % (SUFFIX[dim], one.text, two.text)
        elif op == 0x3F:  # mov.d
            one, two, _ = self.pair(3, 3)
            if one.reg == 31 or two.reg == 31:
                raise Rare
            self.place(one, "p")
            self.place(two, "q")
            if one.reg is not None:
                self.out("const uint32_t a = %s, b = %s;" % (r(one.reg), r(one.reg + 1)))
            else:
                self.out("const uint32_t a = N::Rd<uint32_t>(c, p);", "const uint32_t b = N::Rd<uint32_t>(c, p + 4);")
            self.double(two, "q", "a", "b")
            i.text = "mov.d %s,%s" % (one.text, two.text)
        elif op in (0x86, 0x96, 0xA6, 0xB6):  # mulx, mulux, divx, divux
            title = {0x86: "mulx", 0x96: "mulux", 0xA6: "divx", 0xB6: "divux"}[op]
            one, two, _ = self.pair(2, 3)
            if two.reg == 31:
                raise Rare
            self.value(one, 2, "a")
            self.place(two, "q")
            self.out("uint32_t lo = %s, hi = 0;" % self.load(two, 2, "q"))
            if op & 0x20:
                self.out("hi = %s;" % (r(two.reg + 1) if two.reg is not None else "N::Rd<uint32_t>(c, q + 4)"))
            self.out("N::%s(c, a, lo, hi);" % title.capitalize())
            self.double(two, "q", "lo", "hi")
            i.text = "%s %s,%s" % (title, one.text, two.text)
        elif op == 0x02:  # stpr
            one, two, _ = self.pair(2, 2)
            if one.value is None or one.value > 28:
                raise Rare
            self.out("const uint32_t v = %s;" % r(one.value + 36))
            self.put(two, 2, "v")
            i.text = "stpr %s,%s" % (one.text, two.text)
        elif op == 0x12:  # ldpr
            one, two, first = self.pair(2, 2)
            if two.value is None or two.value > 28:
                raise Rare
            immediate = self.b(at + 1) & 0x80 and self.b(at + 2) == 0xF4
            if one.value is not None:
                if not immediate:
                    raise Rare
                self.out("%s = %s;" % (r(two.value + 36), hexed(one.value)))
            else:
                self.place(one, "a")
                self.out("%s = %s;" % (r(two.value + 36), "a" if one.reg is None else r(one.reg)))
            i.text = "ldpr %s,%s" % (one.text, two.text)
        elif op in (0x13, 0x4A):  # updpsw
            one, two, first = self.pair(2, 2)
            for o, to in ((two, "b"), (one, "a")) if first else ((one, "a"), (two, "b")):
                self.value(o, 2, to)
            mask = 0xFFFFFF if op == 0x13 else 0xFFFF
            self.out("c.v60WritePSW((c.v60ReadPSW() & ~(b & 0x%Xu)) | (a & b & 0x%Xu));" % (mask, mask))
            i.writes = True
            i.text = "updpsw.%s %s,%s" % ("w" if op == 0x13 else "h", one.text, two.text)
        elif op == 0x49:  # call
            one, two, _ = self.pair(0, 2)
            if one.reg is not None or two.reg is not None:
                raise Rare
            self.place(one, "p")
            self.place(two, "q")
            self.out("N::Push(c, c.m_reg[29]);", "c.m_reg[29] = q;", "N::Push(c, %s);" % hexed(i.next))
            i.writes = i.call = True
            self.go(one, "p")
            i.text = "call %s,%s" % (one.text, two.text)
        elif op == 0x48:  # bsr
            i.next = at + 3
            self.out("N::Push(c, %s);" % hexed(i.next))
            i.flow, i.call, i.writes, i.target = "jump", True, True, (at + s16(self.h(at + 1))) & 0xFFFFFFFF
            i.text = "bsr %X" % i.target
        elif 0x60 <= op < 0x80 and op & 15 != 11:
            wide, kind = op >= 0x70, op & 15
            i.next = at + (3 if wide else 2)
            i.target = (at + (s16(self.h(at + 1)) if wide else s8(self.b(at + 1)))) & 0xFFFFFFFF
            i.text = "%s %X" % (BRANCH_NAMES[kind], i.target)
            if kind == 10:
                i.flow = "jump"
            else:
                if kind >= 12:
                    self.out("N::Normal(c);")
                i.flow, i.cond = "cond", ("!" if kind & 1 else "") + BRANCH[kind >> 1]
        elif op in (0xC6, 0xC7):  # db.., tb
            which = self.b(at + 1)
            n, kind = which & 31, which >> 5
            i.next = at + 4
            i.target = (at + s16(self.h(at + 2))) & 0xFFFFFFFF
            i.flow = "cond"
            if op == 0xC7 and kind == 5:
                i.cond, i.text = "%s == 0" % r(n), "tb %s,%X" % (name(n), i.target)
            else:
                self.out("%s--;" % r(n))
                i.cond = "%s != 0" % r(n)
                if kind != 5:
                    if kind >= 6:
                        self.out("N::Normal(c);")
                    i.cond += " && %s%s" % ("!" if op == 0xC7 else "", BRANCH[kind])
                i.text = "d%s %s,%X" % (BRANCH_NAMES[2 * kind + (op == 0xC7 and kind != 5)], name(n), i.target)
        elif op in (0x00, 0x10, 0xC8, 0xCD):  # (halt, clrtlba and brk do nothing in the interpreter either)
            i.next, i.text = at + 1, {0: "halt", 0x10: "clrtlba", 0xC8: "brk", 0xCD: "nop"}[op]
        elif op == 0xCA:
            i.next = at + 1
            self.out("c.m_reg[32] = N::Pop(c);")
            i.flow, i.text = "leave", "rsr"
        elif op == 0xCC:
            i.next = at + 1
            self.out("c.m_reg[31] = c.m_reg[30];", "c.m_reg[30] = N::Pop(c);")
            i.text = "dispose"
        elif op >= 0xD0:
            self.single(op)
        else:
            raise Rare

    def double(self, o, where, lo, hi):
        if o.reg is not None:
            self.out("%s = %s;" % (r(o.reg), lo), "%s = %s;" % (r(o.reg + 1), hi))
        else:
            self.out("N::Wr<uint32_t>(c, %s, %s);" % (where, lo), "N::Wr<uint32_t>(c, %s + 4, %s);" % (where, hi))
            self.i.writes = True

    def go(self, o, where):
        if o.fixed is not None:
            self.i.flow, self.i.target = "jump", o.fixed
        else:
            self.out("c.m_reg[32] = %s;" % where)
            self.i.flow = "leave"
            self.i.table = o.table

    def single(self, op):
        i, at = self.i, self.i.at
        kind = op & ~1
        dim = {0xD0: 0, 0xD2: 1, 0xD4: 2, 0xD6: 0, 0xD8: 0, 0xDA: 1, 0xDC: 2, 0xDE: 2, 0xE0: 0, 0xE2: 2, 0xE4: 2, 0xE6: 2, 0xE8: 0, 0xEA: 1,
               0xEC: 2, 0xEE: 2, 0xF0: 0, 0xF2: 1, 0xF4: 2, 0xF6: 2, 0xFA: 1}.get(kind)
        if dim is None:
            raise Rare
        o = self.operand(at + 1, op & 1, dim)
        i.next = at + 1 + o.length
        if kind in (0xD0, 0xD2, 0xD4, 0xD8, 0xDA, 0xDC):
            fn = "Sub" if kind < 0xD8 else "Add"
            self.place(o, "p")
            self.out("const %s v = N::%s<%s>(c, %s, 1);" % (T[dim], fn, T[dim], self.load(o, dim, "p")))
            self.store(o, dim, "p", "v")
            i.text = "%s.%s %s" % ("dec" if fn == "Sub" else "inc", SUFFIX[dim], o.text)
        elif kind in (0xD6, 0xE8):
            if o.reg is not None:
                raise Rare
            self.place(o, "p")
            if kind == 0xE8:
                self.out("N::Push(c, %s);" % hexed(i.next))
                i.call = i.writes = True
            self.go(o, "p")
            i.text = "%s %s" % ("jmp" if kind == 0xD6 else "jsr", o.text)
        elif kind == 0xDE:
            self.value(o, dim, "a")
            self.out("N::Push(c, c.m_reg[30]);", "c.m_reg[30] = c.m_reg[31];", "c.m_reg[31] -= a;")
            i.writes, i.text = True, "prepare %s" % o.text
        elif kind == 0xE0:
            self.place(o, "p")
            self.out("N::Sub<uint8_t>(c, %s, 0xFF);" % self.load(o, 0, "p"))
            self.store(o, 0, "p", "uint8_t{0xFF}")
            i.text = "tasi %s" % o.text
        elif kind == 0xE2:
            self.value(o, dim, "a")
            self.out("c.m_reg[32] = N::Pop(c);", "c.m_reg[29] = N::Pop(c);", "c.m_reg[31] += a;")
            i.flow, i.text = "leave", "ret %s" % o.text
        elif kind in (0xE4, 0xEC):
            self.value(o, dim, "a")
            self.out("N::%s(c, a);" % ("PopM" if kind == 0xE4 else "PushM"))
            i.writes, i.text = True, "%s %s" % ("popm" if kind == 0xE4 else "pushm", o.text)
        elif kind == 0xE6:
            self.out("const uint32_t v = N::Pop(c);")
            self.put(o, 2, "v")
            i.text = "pop %s" % o.text
        elif kind == 0xEE:
            self.value(o, dim, "a")
            self.out("N::Push(c, a);")
            i.writes, i.text = True, "push %s" % o.text
        elif kind in (0xEA, 0xFA):
            self.value(o, dim, "a")
            self.out("N::Reti(c, a);")
            i.flow, i.text = "leave", "%s %s" % ("retiu" if kind == 0xEA else "retis", o.text)
        elif kind == 0xF6:
            self.out("const uint32_t v = c.v60ReadPSW();")
            self.put(o, 2, "v")
            i.text = "getpsw %s" % o.text
        else:
            self.value(o, dim, "a")
            self.out("N::Test<%s>(c, static_cast<%s>(a));" % (T[dim], T[dim]))
            i.text = "test.%s %s" % (SUFFIX[dim], o.text)
