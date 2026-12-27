#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
"""Translates the program of a board's 386 to C++ (as tools/v30/recompv30.py does a V30's).

  recompi386.py --program work/<id>/program.bin --base 200000 [--leave-out 4] --entries work/<id>/entries_i386.txt \\
                --out work/<id>/gen [--list work/<id>/i386.lst]

The program is the headless runner's --dump-program, at `base` for the 386; its last `leave-out` bytes are not in the checksum
(Seibu's SPI board: the region, which a setting changes). Starting from the entries file (places the runs reached that nothing
fixed leads to, --record-i386-entries), every instruction that fixed jumps and calls lead to is decoded (tools/i386/i386.py), and
the code is written in routines of neighbouring instructions. A switch's table is read (a jump through memory by a register that
was compared with a number just before), and so are tables of routines' addresses (Guesses). How the code is entered and left: runtime/native_i386.h.

Output: i386_NNN.cpp (the routines), i386_decl.h, i386_table.cpp.
"""

import argparse
import os
import re
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import i386  # noqa: E402

ROUTINE_INSNS = 250
FILE_LINES = 6000


def table(insn, before, insns, word):
    """The places a switch's jump can go to"""
    if not insn.jumps:
        return []
    at, reg = insn.jumps
    name, place = i386.REG[4][reg], insn.at
    for _ in range(8):
        place = before.get(place)
        if place is None:
            return []
        m = re.match(r"^cmp %s,([0-9A-F]+)$" % name, insns[place].text)
        if m:
            count = int(m[1], 16) + 1
            return [word(at + 4 * n) for n in range(count)] if count <= 512 else []
    return []


class Guesses:
    """Places that look like routines nothing fixed leads to: an address among an instruction's constants, one in a table of addresses, and
    what follows the end of code known. A wrong guess only makes code that never runs (what runs is made from the same bytes wherever it
    is entered), so a place is taken when it reads as code up to a jump or a return."""

    def __init__(self, mem, base, fetch):
        self.mem, self.base, self.fetch, self.tried = mem, base, fetch, set()
        self.read, self.tables = set(), {}

    def ok(self, at, insns, inside):
        if at in self.tried:
            return False
        self.tried.add(at)
        if at in insns or at in inside:
            return False
        for _ in range(300):
            try:
                insn = i386.Decoder(self.fetch, at).decode()
            except IndexError:
                return False
            if insn.rare or self.mem[at - self.base:at - self.base + 2] == b"\0\0":
                return False
            if insn.target is not None and not self.base <= insn.target < self.base + len(self.mem):
                return False
            if insn.flow in ("jump", "leave") and not insn.call:
                return True
            at = insn.next
            if at in insns:
                return True
            if at in inside:
                return False
        return False

    def more(self, insns):
        """New places, from the instructions found so far"""
        low, high = min(insns), max(insns)
        inside = {k for at in insns for k in range(at + 1, insns[at].next)}
        found = []

        def look(at):
            # (a record whose code comes after two numbers, a small one and 0: Seibu's stage scripts)
            head = self.mem[max(0, at - self.base):max(0, at - self.base) + 8]
            if len(head) == 8 and head[0] and not any(head[1:]):
                at += 8
            if low <= at <= high and self.ok(at, insns, inside):
                found.append(at)
        if not self.tables:
            # (the addresses that stand beside another address, whatever they are aligned to)
            for lane in range(4):
                words = [int.from_bytes(self.mem[n:n + 4], "little") for n in range(lane, len(self.mem) - 3, 4)]
                near = [self.base <= w < self.base + len(self.mem) for w in words]
                for n, w in enumerate(words):
                    if near[n] and any(near[k] for k in (n - 2, n - 1, n + 1, n + 2) if 0 <= k < len(words)):
                        self.tables.setdefault(w, self.base + lane + 4 * n)
        for at in sorted(insns):
            if at in self.read:
                continue
            self.read.add(at)
            insn = insns[at]
            code = self.mem[at - self.base:insn.next - self.base]
            for n in range(1, len(code) - 3):
                look(int.from_bytes(code[n:n + 4], "little"))
            if insn.flow in ("jump", "leave") and insn.next not in insns:
                after = insn.next
                while after <= high:
                    pad = next((p for p in (b"\x8b\xc0", b"\x90", b"\x8d\x40\x00", b"\xcc", b"\x00") if self.mem.startswith(p, after - self.base)), None)
                    if pad is None:
                        break
                    after += len(pad)
                look(after)
        for at in sorted(self.tables):
            look(at)
        return found


def discover(mem, base, entries):
    """address -> Insn, and the places a stretch starts at"""
    insns, starts, work, before, looked = {}, set(), [], {}, set()

    def fetch(at):
        if not base <= at < base + len(mem):
            raise IndexError
        return mem[at - base]

    def word(at):
        return int.from_bytes(mem[at - base:at - base + 4], "little") if base <= at <= base + len(mem) - 4 else 0

    def start(at):
        if at not in starts and base <= at < base + len(mem):
            starts.add(at)
            work.append(at)

    for e in entries:
        start(e)
    guesses = Guesses(mem, base, fetch)
    while True:
        if not work and len(looked) == len(insns):
            # (nothing fixed is left: what looks like a routine)
            for at in guesses.more(insns):
                start(at)
            if not work:
                break
        if not work:
            for at in [k for k in insns if k not in looked]:
                looked.add(at)
                for target in table(insns[at], before, insns, word):
                    start(target)
            continue
        at = work.pop()
        while at not in insns:
            try:
                insn = i386.Decoder(fetch, at).decode()
            except IndexError:
                break
            insns[at] = insn
            if insn.target is not None:
                start(insn.target)
            if insn.flow not in ("jump", "leave") or insn.call:
                before[insn.next] = at
            if insn.call or insn.flow in ("cond", "maybe", "held"):
                start(insn.next)
                break
            if insn.flow in ("jump", "leave"):
                break
            at = insn.next
    return insns, starts


def routines_of(insns):
    """Neighbours together: a jump between two of one routine needs no look in the table"""
    routines, current, last = [], [], None
    for at in sorted(k for k in insns if not insns[k].rare):
        if current and (len(current) >= ROUTINE_INSNS or at - last > 0x200):
            routines.append(current)
            current = []
        current.append(at)
        last = at
    if current:
        routines.append(current)
    return routines


def emit(out, name, members, insns, starts, blocks):
    inside = set(members)

    def go(target):
        return "IGOTO(L_%X, 0x%Xu);" % (target, target) if target in inside else "ILEAVE(0x%Xu);" % target
    out.append("void %s(I386 &c) {" % name)
    out.append("    switch (c.m_s.eip) {")
    out += ["    case 0x%Xu: goto L_%X;" % (at, at) for at in members]
    out.append("    default: N::NotHere(c, 0x%Xu);" % members[0])
    out.append("    }")
    for n, at in enumerate(members):
        insn = insns[at]
        out.append("    // %X  %s" % (at, insn.text))
        out.append("    L_%X:" % at)
        if at in starts:
            out.append("    IBLOCK(%d, 0x%Xu)" % (blocks[at], at))
        out.append("    {")
        out += ["        " + line for line in insn.lines]
        if insn.flow == "cond":
            out += ["        if (%s) {" % insn.cond, "            " + go(insn.target), "        }"]
        elif insn.flow == "maybe":
            out += ["        if (%s) {" % insn.cond, "            return;", "        }"]
        elif insn.flow == "jump":
            out.append("        " + go(insn.target))
        elif insn.flow == "held":
            out.append("        ILEAVE(0x%Xu);" % insn.next)
        elif insn.flow == "leave":
            out.append("        return;")
        out.append("    }")
        if insn.flow in ("jump", "leave", "held"):
            continue
        out.append("    INEXT(0x%Xu)" % insn.next)
        if (members[n + 1] if n + 1 < len(members) else None) != insn.next:
            out.append("    " + ("goto L_%X;" % insn.next if insn.next in inside else "ILEAVE(0x%Xu);" % insn.next))
    out += ["}", ""]


def block_numbers(insns, starts):
    """The stretch each instruction is in: from a start to the next one, or to where the code does not run on"""
    blocks, number, before = {}, -1, None
    for at in sorted(insns):
        insn = insns[at]
        if insn.rare:
            before = None
            continue
        if at in starts or before != at:
            number += 1
            starts.add(at)
        blocks[at] = number
        before = insn.next if insn.flow in ("next", "cond", "maybe") else None
    return blocks, number + 1


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--program", required=True)
    ap.add_argument("--base", type=lambda v: int(v, 16), default=0)
    ap.add_argument("--leave-out", type=int, default=0)
    ap.add_argument("--entries", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--list", default=None)
    args = ap.parse_args()

    mem = open(args.program, "rb").read()
    entries = {int(line.split("#")[0], 16) for line in open(args.entries) if line.split("#")[0].strip()}
    insns, starts = discover(mem, args.base, sorted(entries))
    blocks, count = block_numbers(insns, starts)
    os.makedirs(args.out, exist_ok=True)
    written = set()

    def write(name, text):
        path = os.path.join(args.out, name)
        written.add(name)
        if not os.path.exists(path) or open(path).read() != text:
            with open(path, "w") as f:
                f.write(text)

    note = "// Generated by tools/i386/recompi386.py from the game's program. Not for the repository."
    header = [note, '#include "native_i386.h"', '#include "i386_decl.h"', "", "using namespace spelunk;", "namespace N = spelunk::i386native;", ""]
    decl, places, files, current = [note, "#pragma once", '#include "native_i386.h"', ""], [], [], list(header)
    for members in routines_of(insns):
        name = "i386fn_%X" % members[0]
        decl.append("void %s(spelunk::I386 &c);" % name)
        emit(current, name, members, insns, starts, blocks)
        places += ["    {0x%X, %d, %s}," % (at, blocks[at], name) for at in members]
        if len(current) > FILE_LINES:
            files.append(current)
            current = list(header)
    if len(current) > len(header):
        files.append(current)
    for n, lines in enumerate(files):
        write("i386_%03d.cpp" % n, "\n".join(lines) + "\n")
    write("i386_decl.h", "\n".join(decl) + "\n")
    size = len(mem) - args.leave_out
    text = [note, '#include "native_i386.h"', '#include "i386_decl.h"', "", "namespace spelunk {", ""]
    if places:
        text += ["static const I386Entry kEntries[] = {"] + places + ["};", ""]
    text += ["const I386Code kI386Code = {%s, %d, %d, 0x%08Xu, %d};" % ("kEntries" if places else "nullptr", len(places), count, zlib.crc32(mem[:size]), size),
             "", "} // namespace spelunk"]
    write("i386_table.cpp", "\n".join(text) + "\n")
    for name in os.listdir(args.out):
        if name.startswith("i386_") and name not in written:
            os.remove(os.path.join(args.out, name))
    rare = [at for at in sorted(insns) if insns[at].rare]
    print("recompi386: %d entries -> %d instructions in %d blocks; %d left to the interpreter" % (len(entries), len(insns), count, len(rare)))
    if args.list:
        with open(args.list, "w") as f:
            f.write("".join("%s%06X  %s%s\n" % (">" if at in starts else " ", at, insns[at].text, "   ; interpreter" if insns[at].rare else "")
                            for at in sorted(insns)))


if __name__ == "__main__":
    main()
