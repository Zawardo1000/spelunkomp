#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
"""Translates the program of a board's V30s to C++ (as tools/m68k/recomp.py does a 68000's).

  recompv30.py --board seibuv30|seibucop|seibucop_dx --program work/<id>/program.bin --entries work/<id>/entries_v30.txt \\
               --out work/<id>/gen [--list work/<id>/v30.lst]

The program is the headless runner's --dump-program. Starting from the reset and from the entries file (places the runs reached
that nothing fixed leads to: computed jumps but for the switches', whose tables are read, the interrupts' vectors, --record-v30-entries), every instruction that fixed
jumps and calls lead to is decoded (tools/v30/v30.py), and the code is written in routines of neighbouring instructions.
Which of them are entered, left and hooked: runtime/native_v30.h.

Output: v30_NNN.cpp (the routines), v30_decl.h, v30_table.cpp.
"""

import argparse
import os
import re
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import v30  # noqa: E402

ROUTINE_INSNS = 250
FILE_LINES = 6000


class Program:
    """What one V30 sees of its ROM: `where(bank, address)` is a place in `mem`, or None. `window`: where the banks are"""

    def __init__(self, mem, where, window=(0, 0)):
        self.mem, self.where, self.window = mem, where, window

    def banked(self, address):
        return self.window[0] <= address < self.window[1]


def programs(board, mem):
    if board == "seibuv30":
        def main(bank, a):
            return a - 0xA0000 if a >= 0xA0000 else None

        def sub(bank, a):
            return a - 0xC0000 if a >= 0xC0000 else None
        return [Program(mem[:0x60000], main), Program(mem[0x60000:0xA0000], sub)]
    if board == "seibucop":
        def cop(bank, a):
            return None if a < 0x20000 else a - 0x20000 if bank and a < 0x40000 else a
        return [Program(mem, cop, (0x20000, 0x40000))]
    if board == "seibucop_dx":
        def dx(bank, a):
            return None if a < 0x20000 else a if a >= 0x30000 else 0x100000 + bank * 0x10000 + (a & 0xFFFF)
        return [Program(mem, dx, (0x20000, 0x30000))]
    if board == "flat":  # (tests/v30_native_test.cpp: 1 MB as it is)
        return [Program(mem, lambda bank, a: a)]
    sys.exit("recompv30: no board " + board)


class Outside(Exception):
    pass


CMP = re.compile(r"^cmp (\w\w),([0-9A-F]+)$")
JUMP = re.compile(r"^(?:br|call) \[ps:(\w\w)\+([0-9A-F]{4})\]$")


def table(insns, before, key, word):
    """Where the jump at `key` can go, when it is a switch's: "br [ps:ix+T]" after "cmp ix,N" (N places, from T on) or after a search
    of a list of values, "mov ix,4N", "sub ix,4", "cmp aw,[ps:ix+T-2]" (a value and a place, N times). `word(at)`: the segment's"""
    m = JUMP.match(insns[key].text)
    if not m:
        return []
    reg, at = m[1], int(m[2], 16)
    texts, place = [], key
    for _ in range(9):
        place = before.get(place)
        if place is None:
            break
        texts.append(insns[place].text)
    search = any(re.match(r"^cmp aw,\[ps:%s\+%04X\]$" % (reg, at - 2), t) for t in texts[:3])
    for t in texts:
        size = re.match(r"^mov %s,([0-9A-F]+)$" % reg, t) if search else CMP.match(t)
        if size and not search and size[1] != reg:
            continue
        if size:
            n = int(size[size.lastindex], 16)
            n, step = (n // 4, 4) if search else (n + 1, 2)
            if not 0 < n <= 256:
                return []
            places = [word((at + i * step) & 0xFFFF) for i in range(n)]
            # (N or N - 1 is the last one, as the branch after the compare has it: a place that is before the table's end and after
            # its start is none, and neither is what follows the first target)
            first = min([p for p in places if p is not None and p > at], default=0x10000)
            return [p for i, p in enumerate(places) if p is not None and at + i * step < first]
    return []


def discover(program, entries):
    """(bank, ps, ip) -> Insn, and the places a block starts at"""
    insns, starts, work, before = {}, set(), [], {}

    def linear(ps, ip):
        return ((ps << 4) + ip) & 0xFFFFF

    def start(bank, ps, ip):
        a = linear(ps, ip)
        key = (bank if program.banked(a) else 0, ps, ip)
        # (from outside the banks into them, which one is on show is not known: the runs say)
        if program.banked(a) and bank is None:
            return
        if key not in starts and program.where(key[0], a) is not None:
            starts.add(key)
            work.append(key)

    for e in entries:
        start(*e)
    looked = set()
    while work or len(looked) < len(insns):
        if not work:
            # (all that is known followed: the switches' tables, now that what comes before each jump is decoded)
            for key in [k for k in insns if k not in looked]:
                looked.add(key)
                bank, ps, ip = key

                def word(at):
                    places = [program.where(bank, linear(ps, (at + n) & 0xFFFF)) for n in (0, 1)]
                    return None if None in places or max(places) >= len(program.mem) else program.mem[places[0]] | program.mem[places[1]] << 8
                for target in table(insns, before, key, word):
                    start(bank if program.banked(linear(ps, ip)) else None, ps, target)
            continue
        key = work.pop()
        bank, ps, ip = key
        while key not in insns:
            here = program.banked(linear(ps, ip))

            def fetch(at):
                a = linear(ps, at)
                place = program.where(bank, a)
                if place is None or place >= len(program.mem) or program.banked(a) != here:
                    raise Outside
                return program.mem[place]
            try:
                insn = v30.Decoder(fetch, ip).decode()
            except Outside:
                break
            insns[key] = insn
            to = bank if here else None  # (the bank known where this code is)
            if insn.target is not None:
                start(to, ps, insn.target)
            if insn.far:
                start(to, *insn.far)
            nxt = insn.next
            if insn.flow != "jump" and insn.flow != "leave" or insn.call:
                before[bank, ps, nxt] = key
            if insn.call or insn.rare or insn.flow in ("cond", "maybe"):
                start(to, ps, nxt)
                break
            if insn.flow in ("jump", "leave"):
                break
            if program.banked(linear(ps, nxt)) != here:
                start(to, ps, nxt)
                break
            ip = nxt
            key = (bank, ps, ip)
    return insns, starts


def routines_of(insns):
    """Neighbours together: a jump between two of one routine needs no look in the tables"""
    routines, current, last = [], [], None
    for key in sorted(k for k in insns if not insns[k].rare):
        if current and (key[:2] != last[:2] or len(current) >= ROUTINE_INSNS or key[2] - last[2] > 0x200):
            routines.append(current)
            current = []
        current.append(key)
        last = key
    if current:
        routines.append(current)
    return routines


def emit(out, name, members, insns, starts, blocks, program):
    inside = set(members)
    out.append("void %s(V30 &c) {" % name)
    out.append("    switch (c.m_s.ip) {")
    for key in members:
        out.append("    case 0x%04X: goto L_%04X;" % (key[2], key[2]))
    out.append("    default: N::NotHere(c, 0x%05X);" % (((members[0][1] << 4) + members[0][2]) & 0xFFFFF))
    out.append("    }")
    for n, key in enumerate(members):
        bank, ps, ip = key
        insn = insns[key]

        def go(target):
            to = (bank, ps, target)
            return "VGOTO(L_%04X, 0x%04X);" % (target, target) if to in inside else "VLEAVE(0x%04X);" % target
        out.append("    // %04X:%04X  %s" % (ps, ip, insn.text))
        out.append("    VINSN(L_%04X, 0x%04X)" % (ip, ip))
        if key in starts:
            out.append("    VBLOCK(%d, 0x%04X)" % (blocks[key], ip))
        out.append("    {")
        out += ["        " + line for line in insn.lines]
        if insn.flow == "cond":
            out.append("        if (%s) {" % insn.cond)
            out += ["            " + line for line in insn.taken]
            out.append("            " + go(insn.target))
            out.append("        }")
            out += ["        " + line for line in insn.ends]
        elif insn.flow == "maybe":
            out += ["        if (%s) {" % insn.cond, "            return;", "        }"]
        elif insn.flow == "jump":
            out.append("        " + go(insn.target))
        elif insn.flow == "shadow":
            out.append("        c.m_s.shadow = 1;")
        out.append("    }")
        if insn.flow in ("jump", "leave"):
            continue
        out.append("    VNEXT(0x%04X)" % insn.next)
        if insn.flow == "shadow":
            out.append("    c.m_s.shadow = 0;")
        following = members[n + 1] if n + 1 < len(members) else None
        if following != (bank, ps, insn.next):
            out.append("    " + ("goto L_%04X;" % insn.next if (bank, ps, insn.next) in inside else "VLEAVE(0x%04X);" % insn.next))
    out.append("}")
    out.append("")


def block_numbers(insns, starts, first):
    """The stretch each instruction is in: from a start to the next one, or to where the code does not run on"""
    blocks, number, before = {}, first - 1, None
    for key in sorted(insns):
        if insns[key].rare:
            before = None
            continue
        if key in starts or before != key:
            number += 1
            starts.add(key)
        blocks[key] = number
        insn = insns[key]
        before = (key[0], key[1], insn.next) if insn.flow in ("next", "shadow", "cond", "maybe") else None
    return blocks, number + 1


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--board", required=True)
    ap.add_argument("--program", required=True)
    ap.add_argument("--entries", default=None)
    ap.add_argument("--out", required=True)
    ap.add_argument("--list", default=None)
    args = ap.parse_args()

    mem = open(args.program, "rb").read()
    cpus = programs(args.board, mem)
    entries = [{(0, 0xFFFF, 0)} for _ in cpus]
    if args.entries and os.path.exists(args.entries):
        for line in open(args.entries):
            line = line.split("#")[0].split()
            if line:
                bank, ps, ip = (int(x, 16) for x in line[1].split(":"))
                entries[int(line[0])].add((bank, ps, ip))

    os.makedirs(args.out, exist_ok=True)
    written = set()

    def write(name, text):
        path = os.path.join(args.out, name)
        written.add(name)
        if not os.path.exists(path) or open(path).read() != text:
            with open(path, "w") as f:
                f.write(text)

    note = "// Generated by tools/v30/recompv30.py from the game's program. Not for the repository."
    header = [note, '#include "native_v30.h"', '#include "v30_decl.h"', "", "using namespace spelunk;", "namespace N = spelunk::v30native;", ""]
    decl = [note, "#pragma once", '#include "native_v30.h"', ""]
    tables, codes, listing, files, current = [], [], [], [], list(header)
    for which, program in enumerate(cpus):
        insns, starts = discover(program, sorted(entries[which]))
        blocks, count = block_numbers(insns, starts, 0)
        table = []
        for members in routines_of(insns):
            bank, ps, ip = members[0]
            name = "v30fn%d_%X_%04X_%04X" % (which, bank, ps, ip)
            decl.append("void %s(spelunk::V30 &c);" % name)
            emit(current, name, members, insns, starts, blocks, program)
            table += ["    {0x%06X, 0x%04X, %d, %s}," % (k[0] << 20 | (((k[1] << 4) + k[2]) & 0xFFFFF), k[1], blocks[k], name) for k in members]
            if len(current) > FILE_LINES:
                files.append(current)
                current = list(header)
        tables += ["static const V30Entry kEntries%d[] = {" % which] + table + ["};", ""]
        codes.append("    {kEntries%d, sizeof(kEntries%d) / sizeof(kEntries%d[0]), %d, 0x%08Xu, %d}," %
                     (which, which, which, count, zlib.crc32(program.mem), len(program.mem)))
        rare = sorted(k for k in insns if insns[k].rare)
        listing.append("; V30 number %d" % which)
        listing += ["%s%X:%04X:%04X  %s%s" % (">" if k in starts else " ", *k, insns[k].text, "   ; interpreter" if insns[k].rare else "") for k in sorted(insns)]
        print("recompv30: V30 %d: %d entries -> %d instructions in %d blocks; %d left to the interpreter" %
              (which, len(entries[which]), len(insns), count, len(rare)))
    if len(current) > len(header):
        files.append(current)
    while len(codes) < 2:
        codes.append("    {nullptr, 0, 0, 0, 0},")
    for n, lines in enumerate(files):
        write("v30_%03d.cpp" % n, "\n".join(lines) + "\n")
    write("v30_decl.h", "\n".join(decl) + "\n")
    write("v30_table.cpp", "\n".join([note, '#include "native_v30.h"', '#include "v30_decl.h"', "", "namespace spelunk {", ""] + tables +
                                     ["const V30Code kV30Code[2] = {"] + codes + ["};", "", "} // namespace spelunk"]) + "\n")
    for name in os.listdir(args.out):
        if name.startswith("v30_") and name not in written:
            os.remove(os.path.join(args.out, name))
    if args.list:
        with open(args.list, "w") as f:
            f.write("\n".join(listing) + "\n")


if __name__ == "__main__":
    main()
