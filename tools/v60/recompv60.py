#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
"""Translates the program of a board's V60 to C++ (as tools/v30/recompv30.py does a V30's).

  recompv60.py --program work/<id>/program.bin --base c00000 --entries work/<id>/entries_v60.txt --out work/<id>/gen \\
               [--list work/<id>/v60.lst]

The program is the headless runner's --dump-program (4 MB, what is past the ROM's end is the ROM again), which the board has from
`base` to the end of its 24-bit addresses. Starting from the entries file (places the runs reached that nothing fixed leads to,
--record-v60-entries, all 32 bits of each), every instruction that fixed jumps and calls lead to is decoded (tools/v60/v60.py),
as is what the tables of routines a jump goes through hold, and the code is written in routines of neighbouring instructions. How the code is entered and left: runtime/native_v60.h.

Output: v60_NNN.cpp (the routines), v60_decl.h, v60_table.cpp.
"""

import argparse
import os
import re
import sys
import zlib

sys.path[:0] = [os.path.dirname(os.path.abspath(__file__)), os.path.dirname(os.path.dirname(os.path.abspath(__file__)))]
import v60  # noqa: E402
from routine_guesses import Guesses  # noqa: E402

ROUTINE_INSNS = 250
FILE_LINES = 6000


def table(insn, before, insns):
    """Where the table is that a jump takes its place from: jsr [T[r1]], or mov.w T(r1),r2 a little before jsr [r2]"""
    m = re.match(r"^(?:jmp|jsr) \[([0-9A-F]+)\[\w+\]\]$", insn.text)
    if m:
        return int(m[1], 16)
    m = re.match(r"^(?:jmp|jsr) \[(\w+)\]$", insn.text)
    place = insn.at
    for _ in range(12 if m else 0):
        place = before.get(place)
        if place is None:
            return None
        load = re.match(r"^mov\.w ([0-9A-F]+)(?:\(\w+\)|\[\w+\]),%s$" % m[1], insns[place].text)
        if load:
            return int(load[1], 16)
        if insns[place].text.endswith("," + m[1]):
            return None
    return None


def discover(mem, base, entries):
    """address -> Insn, and the places a stretch starts at"""
    insns, starts, work, before, looked = {}, set(), [], {}, set()

    def fetch(at):
        if at & 0xFFFFFF < base:
            raise IndexError
        return mem[((at & 0xFFFFFF) - base) % len(mem)]

    def start(at):
        if at not in starts and at & 0xFFFFFF >= base:
            starts.add(at)
            work.append(at)

    def word(at):
        return sum(fetch(at + n) << 8 * n for n in range(4))

    def code(at):
        """Whether what is there looks like instructions"""
        if not base <= at <= 0xFFFFFF:
            return False
        for _ in range(6):
            try:
                insn = v60.Decoder(fetch, at).decode()
            except IndexError:
                return False
            if insn.rare or insn.text in ("halt", "clrtlba", "brk"):
                return False
            if insn.flow in ("jump", "leave"):
                return True
            at = insn.next
        return True

    def places(at):
        """What a table of routines holds: as far as each word is the place of something that looks like code"""
        for n in range(512 if base <= at & 0xFFFFFF < 0xFFF000 else 0):
            if at + 4 * n in insns or not code(word(at + 4 * n)):
                return
            start(word(at + 4 * n))

    for e in entries:
        start(e)
    guesses = Guesses(mem[:0x1000000 - base], base, lambda at: v60.Decoder(fetch, at).decode(), (b"\xcd", b"\x00"),
                      lambda insn: insn.text in ("halt", "clrtlba", "brk"), 0xFFFFFF, 0xFF000000)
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
                if insns[at].flow == "leave" and not insns[at].rare:
                    where = table(insns[at], before, insns)
                    if where is not None:
                        places(where)
            continue
        at = work.pop()
        while at not in insns:
            try:
                insn = v60.Decoder(fetch, at).decode()
            except IndexError:
                break
            insns[at] = insn
            if insn.rare:
                break
            if insn.target is not None:
                start(insn.target)
            if insn.flow not in ("jump", "leave") or insn.call:
                before[insn.next] = at
            if insn.call or insn.flow == "cond":
                start(insn.next)
                break
            if insn.flow in ("jump", "leave"):
                break
            at = insn.next
    return insns, starts


def routines_of(insns):
    """Neighbours together: a jump between two of one routine needs no look in the table"""
    routines, current, last = [], [], None
    for at in sorted((k for k in insns if not insns[k].rare), key=lambda a: a & 0xFFFFFF):
        if current and (len(current) >= ROUTINE_INSNS or not 0 <= at - last <= 0x200):
            routines.append(current)
            current = []
        current.append(at)
        last = at
    if current:
        routines.append(current)
    return routines


def emit(out, name, members, insns, starts, blocks):
    inside = set(members)
    out.append("void %s(v60_core &c, const uint8_t *hooked) {" % name)
    out.append("    switch (c.m_reg[32]) {")
    out += ["    case 0x%Xu: goto L_%X;" % (at, at) for at in members]
    out.append("    default: N::NotHere(c, 0x%Xu);" % members[0])
    out.append("    }")
    for n, at in enumerate(members):
        insn = insns[at]
        w = "W" if insn.writes else ""

        def go(target):
            return "VGOTO%s(L_%X, 0x%Xu, 0x%Xu);" % (w, target, at, target) if target in inside else "VLEAVE(0x%Xu, 0x%Xu);" % (at, target)
        out.append("    // %X  %s" % (at, insn.text))
        out.append("    L_%X:" % at)
        if at in starts:
            out.append("    VBLOCK(%d, 0x%Xu)" % (blocks[at], at))
        out.append("    {")
        out += ["        " + line for line in insn.lines]
        if insn.flow == "cond":
            out += ["        if (%s) {" % insn.cond, "            " + go(insn.target), "        }"]
        elif insn.flow == "jump":
            out.append("        " + go(insn.target))
        elif insn.flow == "leave":
            out.append("        VLEAVE(0x%Xu, c.m_reg[32]);" % at)
        out.append("    }")
        if insn.flow in ("jump", "leave"):
            continue
        out.append("    VNEXT%s(0x%Xu, 0x%Xu)" % (w, at, insn.next))
        if (members[n + 1] if n + 1 < len(members) else None) != insn.next:
            out.append("    " + ("goto L_%X;" % insn.next if insn.next in inside else "{ c.m_PPC = 0x%Xu; c.m_reg[32] = 0x%Xu; return; }" % (at, insn.next)))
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
        before = insn.next if insn.flow in ("next", "cond") else None
    return blocks, number + 1


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--program", required=True)
    ap.add_argument("--base", type=lambda v: int(v, 16), default=0)
    ap.add_argument("--entries", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--list", default=None)
    args = ap.parse_args()

    mem = open(args.program, "rb").read()
    entries = {int(line.split("#")[0], 16) for line in open(args.entries) if line.split("#")[0].strip()}
    insns, starts = discover(mem, args.base, sorted(entries))
    # (the same place under two addresses, the board's 24 bits the same: the first is kept)
    seen = {}
    for at in sorted(insns, key=lambda a: (insns[a].rare, a)):
        if seen.setdefault(at & 0xFFFFFF, at) != at:
            del insns[at]
    blocks, count = block_numbers(insns, starts)
    os.makedirs(args.out, exist_ok=True)
    written = set()

    def write(name, text):
        path = os.path.join(args.out, name)
        written.add(name)
        if not os.path.exists(path) or open(path).read() != text:
            with open(path, "w") as f:
                f.write(text)

    note = "// Generated by tools/v60/recompv60.py from the game's program. Not for the repository."
    header = [note, '#include "native_v60.h"', '#include "v60_decl.h"', "", "using namespace spelunk;", "namespace N = spelunk::v60native;", ""]
    decl, places, files, current = [note, "#pragma once", '#include "native_v60.h"', ""], [], [], list(header)
    for members in routines_of(insns):
        name = "v60fn_%X" % members[0]
        decl.append("void %s(v60_core &c, const uint8_t *hooked);" % name)
        emit(current, name, members, insns, starts, blocks)
        places += ["    {0x%X, %d, %s}," % (at, blocks[at], name) for at in members]
        if len(current) > FILE_LINES:
            files.append(current)
            current = list(header)
    if len(current) > len(header):
        files.append(current)
    for n, lines in enumerate(files):
        write("v60_%03d.cpp" % n, "\n".join(lines) + "\n")
    write("v60_decl.h", "\n".join(decl) + "\n")
    text = [note, '#include "native_v60.h"', '#include "v60_decl.h"', "", "namespace spelunk {", ""]
    if places:
        text += ["static const V60Entry kEntries[] = {"] + places + ["};", ""]
    text += ["const V60Code kV60Code = {%s, %d, %d, 0x%08Xu, %d};" % ("kEntries" if places else "nullptr", len(places), count, zlib.crc32(mem), len(mem)),
             "", "} // namespace spelunk"]
    write("v60_table.cpp", "\n".join(text) + "\n")
    for name in os.listdir(args.out):
        if name.startswith("v60_") and name not in written:
            os.remove(os.path.join(args.out, name))
    rare = [at for at in sorted(insns) if insns[at].rare]
    print("recompv60: %d entries -> %d instructions in %d blocks; %d left to the interpreter" % (len(entries), len(insns), count, len(rare)))
    if args.list:
        with open(args.list, "w") as f:
            f.write("".join("%s%06X  %s%s\n" % (">" if at in starts else " ", at, insns[at].text, "   ; interpreter" if insns[at].rare else "")
                            for at in sorted(insns)))


if __name__ == "__main__":
    main()
