# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
"""Finds routines that nothing fixed leads to, for the translators of processors with 32-bit addresses (tools/i386/recompi386.py,
tools/v60/recompv60.py): an address among an instruction's constants, one in a table of addresses, and what follows the end of
code known. A wrong guess only makes code that never runs (what does run is made from the same bytes wherever it is entered), so a
place is taken when it reads as code up to a jump or a return."""


class Guesses:
    """decode(at) -> Insn (IndexError outside the program); pads: the bytes between routines; refuse(insn): what no routine has"""

    def __init__(self, mem, base, decode, pads, refuse=lambda insn: False, mask=0xFFFFFFFF, high=0):
        self.mem, self.base, self.decode, self.pads, self.refuse = mem, base, decode, pads, refuse
        self.mask, self.high = mask, high  # (an address's bits that count, and what else those above may be than 0)
        self.tried, self.read, self.tables = set(), set(), None

    def program(self, at):
        return at & ~self.mask & 0xFFFFFFFF in (0, self.high) and self.base <= at & self.mask < self.base + len(self.mem)

    def ok(self, at, known, inside):
        if at & self.mask in self.tried:
            return False
        self.tried.add(at & self.mask)
        if at & self.mask in known or at & self.mask in inside:
            return False
        for _ in range(300):
            place = (at & self.mask) - self.base
            if self.mem[place:place + 2] == b"\0\0":
                return False
            try:
                insn = self.decode(at)
            except IndexError:
                return False
            if insn.rare or self.refuse(insn) or (insn.target is not None and not self.program(insn.target)):
                return False
            if insn.flow in ("jump", "leave") and not insn.call:
                return True
            at = insn.next
            if at & self.mask in known:
                return True
            if at & self.mask in inside:
                return False
        return False

    def more(self, insns):
        """New places, from the instructions found so far"""
        if not insns:
            return []
        known = {at & self.mask for at in insns}
        low, high = min(known), max(known)
        inside = {k & self.mask for at in insns if not insns[at].rare for k in range(at + 1, insns[at].next)}
        found = []

        def look(at):
            if not self.program(at):
                return
            # (a record whose code comes after two numbers, a small one and 0: Seibu's stage scripts)
            place = (at & self.mask) - self.base
            head = self.mem[place:place + 8]
            if len(head) == 8 and head[0] and not any(head[1:]):
                at += 8
            if low <= at & self.mask <= high and self.ok(at, known, inside):
                found.append(at)

        def words(lane, step):
            return [int.from_bytes(self.mem[n:n + 4], "little") for n in range(lane, len(self.mem) - 3, step)]
        if self.tables is None:
            # (the addresses that stand beside another address, whatever they are aligned to)
            self.tables = set()
            for lane in range(4):
                lot = words(lane, 4)
                near = [self.program(w) for w in lot]
                self.tables |= {w for n, w in enumerate(lot) if near[n] and any(near[max(0, n - 2):n] + near[n + 1:n + 3])}
        for at in sorted(insns):
            if at in self.read:
                continue
            self.read.add(at)
            insn = insns[at]
            if insn.rare:
                continue
            place = (at & self.mask) - self.base
            code = self.mem[place:place + insn.next - at]
            for n in range(1, len(code) - 3):
                look(int.from_bytes(code[n:n + 4], "little"))
            if insn.flow in ("jump", "leave") and insn.next & self.mask not in known:
                after = insn.next
                if self.mem.startswith(code * 16, (after & self.mask) - self.base):
                    continue  # (the same again and again: what fills the space, not routines)
                while after & self.mask <= high:
                    pad = next((p for p in self.pads if self.mem.startswith(p, (after & self.mask) - self.base)), None)
                    if pad is None:
                        break
                    after += len(pad)
                look(after)
        for at in sorted(self.tables):
            look(at)
        return found
