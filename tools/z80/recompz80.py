#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp; from cps2recomp: https://github.com/tmcleroy/cps2recomp
"""Translates a PGM game's Z80 sound driver to C++ (as tools/m68k/recomp.py does the 68000 program).

  recompz80.py --program work/<id>/z80.bin --entries work/<id>/entries_z80.txt --out work/<id>/gen

The program is the Z80's 64 KB of RAM with the driver the 68000 put there (the headless runner's --dump-z80); or, on
a board whose Z80 has a ROM (Mazinger Z, Air Gallet), its 64 KB with the ROM in it, and --limit 4000: only the 16 KB
that are always there are translated (the rest is a bank at a time: the interpreter runs what is in it).
Starting from the reset, the interrupt addresses (38h, the NMI's 66h) and the entries file (the targets of computed
jumps and of the mode 2 interrupt's vectors, noted by the runner with --record-z80-entries), every instruction that
fixed jumps and calls lead to is decoded, cut into blocks and gathered into routines. The table keeps the bytes each
block was made from: the code runs only while the RAM holds them (runtime/native_z80.h).

Output: z80_NNN.cpp (the routines), z80_decl.h, z80_table.cpp (in the folder the 68000's code is in).
"""

import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import z80  # noqa: E402

LIMIT = 0x10000
PREFIX = "zfn_"
ROUTINE_BLOCKS = 400
FILE_LINES = 12000


EVERY = False # (every instruction a place the code can be entered at: --every)


def discover(mem, entries, ops=None):
    insns, starts, calls, work = {}, set(), set(), []

    def start(addr):
        if addr < LIMIT and addr not in starts:
            starts.add(addr)
            work.append(addr)

    for e in entries:
        start(e)
    while work:
        addr = work.pop()
        while addr not in insns and addr < LIMIT:
            insn = insns[addr] = z80.decode(mem, addr, ops)
            nxt = addr + insn.length
            flow = insn.flow
            if flow in ("cond", "djnz", "branch"):
                start(insn.target)
            elif flow in ("call", "ccall"):
                start(insn.target)
                if insn.target < LIMIT:
                    calls.add(insn.target)
                start(nxt)
            elif flow == "end":
                start(nxt)
            elif flow == "repeat":
                starts.add(addr)  # (it goes round by coming back to its own start)
            if flow in ("branch", "call", "return", "jump", "stop", "end"):
                break
            addr = nxt
    if EVERY:
        starts.update(insns)
    return insns, starts, calls


class Block:
    def __init__(self, addr):
        self.addr = addr
        self.insns = []
        self.end = addr
        self.succ = []
        self.routine = None


def make_blocks(insns, starts):
    blocks = {}
    for s in sorted(starts):
        if s not in insns:
            continue
        block = Block(s)
        addr = s
        while True:
            insn = insns[addr]
            block.insns.append(insn)
            nxt = addr + insn.length
            block.end = nxt
            if insn.flow in ("cond", "djnz", "branch"):
                block.succ.append(insn.target)
            if insn.flow in ("branch", "return", "jump", "stop"):
                break
            if insn.flow in ("call", "end") or nxt in starts or nxt not in insns:
                block.succ.append(nxt)
                break
            addr = nxt
        blocks[s] = block
    return blocks


def make_routines(blocks, first, rest):
    routines = []
    pending = list(first) + list(rest)
    done = set()
    for head in first:
        if head in blocks:
            blocks[head].routine = head
    i = 0
    while i < len(pending):
        head = pending[i]
        i += 1
        if head not in blocks or head in done:
            continue
        done.add(head)
        if blocks[head].routine is None:
            blocks[head].routine = head
        elif blocks[head].routine != head:
            continue
        members, work = [head], [head]
        while work:
            for s in blocks[work.pop()].succ:
                target = blocks.get(s)
                if target is None or target.routine is not None:
                    continue
                if len(members) >= ROUTINE_BLOCKS:
                    target.routine = s
                    pending.append(s)
                    continue
                target.routine = head
                members.append(s)
                work.append(s)
        routines.append((head, sorted(members)))
    return routines


def emit_routine(out, head, members, blocks, mem):
    def label(addr):
        return "L_%04X" % addr

    def inside(addr):
        return addr in blocks and blocks[addr].routine == head

    def go(addr):
        return "ZGOTO(%s, 0x%04X);" % (label(addr), addr) if inside(addr) else "ZLEAVE(0x%04X);" % addr

    def call(target, nxt):
        block = blocks.get(target)
        if block is None or not inside(nxt):
            return "ZLEAVE(0x%04X);" % target
        return "ZCALL(%s%04X, 0x%04X, %s, 0x%04X);" % (PREFIX, block.routine, target, label(nxt), nxt)

    out.append("void %s%04X(Z80 &c) {" % (PREFIX, head))
    out.append("    switch (c.pc) {")
    for addr in members:
        out.append("    case 0x%04X: goto %s;" % (addr, label(addr)))
    out.append("    default: spelunk::z80native::NotHere(c, 0x%04X);" % head)
    out.append("    }")
    for index, addr in enumerate(members):
        block = blocks[addr]
        out.append("    ZBLOCK(%s, 0x%04X)" % (label(addr), addr))
        ended = False
        for insn in block.insns:
            nxt = insn.addr + insn.length
            raw = " ".join("%02X" % mem[a] for a in range(insn.addr, nxt))
            out.append("    // %04X: %-20s %s" % (insn.addr, insn.text, raw))
            if insn.interp:
                out.append("    c.Interpret(0x%04X);" % insn.addr)
                out.append("    return;")
                ended = True
                continue
            out.append("    {")
            out.append("        c.BumpRefresh(%d);" % insn.refresh)
            for line in insn.lines:
                out.append("        " + line)
            flow = insn.flow
            if flow == "next":
                out.append("        c.cycles += %d;" % insn.cycles)
            elif flow == "cond":
                out.append("        if (%s) {" % insn.cond)
                out.append("            c.cycles += %d;" % insn.taken)
                out.append("            %s" % go(insn.target))
                out.append("        }")
                out.append("        c.cycles += %d;" % insn.cycles)
            elif flow == "djnz":
                out.append("        if (--c.r[0]) {")
                out.append("            c.cycles += %d;" % insn.taken)
                out.append("            %s" % go(insn.target))
                out.append("        }")
                out.append("        c.cycles += %d;" % insn.cycles)
            elif flow == "repeat":
                out.append("        if (again) {")
                out.append("            c.cycles += %d;" % insn.taken)
                out.append("            %s" % go(insn.addr))
                out.append("        }")
                out.append("        c.cycles += %d;" % insn.cycles)
            elif flow == "cret":
                out.append("        if (%s) {" % insn.cond)
                out.append("            const uint16_t to = c.Pop();")
                out.append("            c.cycles += %d;" % insn.taken)
                out.append("            ZLEAVE(to);")
                out.append("        }")
                out.append("        c.cycles += %d;" % insn.cycles)
            elif flow == "ccall":
                out.append("        if (%s) {" % insn.cond)
                out.append("            c.Push(0x%04X);" % nxt)
                out.append("            c.cycles += %d;" % insn.taken)
                out.append("            %s" % call(insn.target, nxt))
                out.append("        }")
                out.append("        c.cycles += %d;" % insn.cycles)
            elif flow == "branch":
                out.append("        c.cycles += %d;" % insn.cycles)
                out.append("        %s" % go(insn.target))
                ended = True
            elif flow == "call":
                out.append("        c.Push(0x%04X);" % nxt)
                out.append("        c.cycles += %d;" % insn.cycles)
                out.append("        %s" % call(insn.target, nxt))
                ended = True
            elif flow in ("return", "jump"):
                out.append("        c.cycles += %d;" % insn.cycles)
                out.append("        ZLEAVE(to);")
                ended = True
            elif flow == "end":
                out.append("        c.cycles += %d;" % insn.cycles)
                out.append("        ZLEAVE(0x%04X);" % nxt)
                ended = True
            out.append("    }")
            if not ended:
                out.append("    ZNEXT(0x%04X)" % nxt)
        if not ended:
            nxt = block.end
            following = members[index + 1] if index + 1 < len(members) else None
            if nxt == following and inside(nxt):
                out.append("    ZFALL(0x%04X);" % nxt)
            else:
                out.append("    %s" % go(nxt))
    out.append("}")
    out.append("")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--program", required=True)
    ap.add_argument("--entries", default=None)
    ap.add_argument("--out", required=True)
    ap.add_argument("--list", default=None)
    ap.add_argument("--opcodes", default=None, help="the program as opcode reads see it, where they decipher it another way")
    ap.add_argument("--limit", default=None, help="the end of the code translated (hex); default: all 64 KB")
    ap.add_argument("--before", default=None, help="the program there is before the game's own, where one is: 64 KB as --program; its entries have a B before them")
    ap.add_argument("--every", action="store_true", help="the code can be entered at every instruction (a Z80 run in short slices)")
    args = ap.parse_args()
    global EVERY, PREFIX
    EVERY = args.every
    if args.limit:
        global LIMIT
        LIMIT = int(args.limit, 16)

    places = {"": [], "B": []}
    if args.entries and os.path.exists(args.entries):
        for line in open(args.entries):
            words = line.split("#")[0].split()
            if words:
                places["B" if words[0] == "B" else ""].append(int(words[-1], 16))
    sets = [(args.program, args.opcodes, places[""], "", "kZ80Code")]
    if args.before:
        sets.append((args.before, None, places["B"], "before_", "kZ80Before"))

    os.makedirs(args.out, exist_ok=True)
    written = set()

    def write(name, text):
        path = os.path.join(args.out, name)
        written.add(name)
        if not os.path.exists(path) or open(path).read() != text:
            with open(path, "w") as f:
                f.write(text)

    header = ["// Generated by tools/z80/recompz80.py from the game's sound driver. Not for the repository.",
              '#include "native_z80.h"', '#include "z80_decl.h"', "", "using namespace spelunk;", ""]
    decl = ["// Generated by tools/z80/recompz80.py", "#pragma once", '#include "native_z80.h"', ""]
    table = ["// Generated by tools/z80/recompz80.py", '#include "native_z80.h"', '#include "z80_decl.h"', "", "namespace spelunk {", ""]
    files, current, listing = [], list(header), []
    for program, opcodes, places, more, code in sets:
        PREFIX = "zfn_" + more
        mem = open(program, "rb").read()
        ops = open(opcodes, "rb").read() if opcodes else mem
        entries = [0x0000, 0x0038, 0x0066] + places  # reset; the interrupt (mode 1); the NMI
        entries = [e for e in dict.fromkeys(entries) if e < LIMIT]
        insns, starts, calls = discover(mem, entries, ops)
        blocks = make_blocks(insns, starts)
        first = [0] + sorted(calls - {0})
        routines = make_routines(blocks, first, [e for e in entries if e not in calls] + sorted(starts))
        for head, members in routines:
            emit_routine(current, head, members, blocks, mem)
            if len(current) > FILE_LINES:
                files.append(current)
                current = list(header)
        decl += ["void %s%04X(spelunk::Z80 &c);" % (PREFIX, head) for head, _ in routines]
        name = code[1:]
        table.append("static const Z80Entry %sEntries[] = {" % name)
        table += ["    {0x%04X, %s%04X}," % (a, PREFIX, blocks[a].routine) for a in sorted(blocks)]
        table += ["};", "", "static const Z80Range %sRanges[] = {" % name]
        table += ["    {0x%04X, 0x%04X}," % (a, blocks[a].end) for a in sorted(blocks)]
        table += ["};", "", "// (the bytes each range was made from, in turn)", "static const uint8_t %sBytes[] = {" % name]
        table += ["    " + ", ".join("0x%02X" % mem[x] for x in range(a, blocks[a].end)) + "," for a in sorted(blocks)]
        table += ["};", "const Z80Code %s = {%sEntries, sizeof(%sEntries) / sizeof(%sEntries[0]), %sRanges," % (code, name, name, name, name),
                  "    sizeof(%sRanges) / sizeof(%sRanges[0]), %sBytes};" % (name, name, name), ""]
        if more:
            listing.append("before the game's own program:\n")
        for addr in sorted(insns):
            insn = insns[addr]
            listing.append("%s%04X  %s%s\n" % (">" if addr in starts else " ", addr, insn.text, "   ; interpreter" if insn.interp else ""))
        print("recompz80: %s%d entries -> %d instructions (%d bytes) in %d blocks, %d routines; %d left to the interpreter"
              % ("before the game's program: " if more else "", len(entries), len(insns), sum(i.length for i in insns.values()), len(blocks), len(routines),
                 sum(1 for i in insns.values() if i.interp)))
    if not args.before:
        table += ["const Z80Code kZ80Before = {nullptr, 0, nullptr, 0, nullptr};", ""]
    table.append("} // namespace spelunk")
    if len(current) > len(header):
        files.append(current)
    for n, lines in enumerate(files):
        write("z80_%03d.cpp" % n, "\n".join(lines) + "\n")
    write("z80_decl.h", "\n".join(decl) + "\n")
    write("z80_table.cpp", "\n".join(table) + "\n")
    for name in os.listdir(args.out):
        if name.startswith("z80_") and name not in written:
            os.remove(os.path.join(args.out, name))
    if args.list:
        with open(args.list, "w") as f:
            f.write("".join(listing))


if __name__ == "__main__":
    main()
