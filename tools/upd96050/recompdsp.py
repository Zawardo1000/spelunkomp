#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
"""Translates the program of Seta's ST010 (a uPD96050 DSP) to C++.

  recompdsp.py --program work/<id>/dsp.bin [--entries work/<id>/entries_dsp.txt] --out work/<id>/gen [--list work/<id>/dsp.lst]

The program is the headless runner's --dump-dsp: 16,384 instructions of 24 bits, each in 4 bytes (the last unused). From its start,
and from the entries file (places the runs reached that nothing fixed leads to, --record-dsp-entries), every instruction that its
jumps and calls lead to is written as C++, as the interpreter does it (third_party/upd96050.cpp). How the code is entered and left:
runtime/native_dsp.h.

Output: dsp_NNN.cpp (the routines), dsp_decl.h, dsp_table.cpp.
"""

import argparse
import os
import zlib

ROUTINE_INSNS = 250
FILE_LINES = 6000

SOURCE = ["d.regs.trb", "static_cast<uint16_t>(d.regs.a)", "static_cast<uint16_t>(d.regs.b)", "d.regs.tr", "d.regs.dp", "d.regs.rp", "N::Rom(d)",
          "static_cast<uint16_t>(0x8000 - d.regs.flaga.s1)", "d.regs.dr", "d.regs.dr", "static_cast<uint16_t>(static_cast<unsigned>(d.regs.sr))", "d.regs.si",
          "N::Reversed(d.regs.si)", "static_cast<uint16_t>(d.regs.k)", "static_cast<uint16_t>(d.regs.l)", "N::Ram(d, d.regs.dp)"]
SOURCE_NAMES = ["trb", "a", "b", "tr", "dp", "rp", "ro", "sgn", "dr", "drnf", "sr", "sim", "sil", "k", "l", "mem"]
TARGET_NAMES = ["non", "a", "b", "tr", "dp", "rp", "dr", "sr", "sol", "som", "k", "klr", "klm", "l", "trb", "mem"]
ALU = ["nop", "or", "and", "xor", "sub", "add", "sbb", "adc", "dec", "inc", "cmp", "shr1", "shl1", "shl2", "shl4", "xchg"]
# The jumps on a condition: what is looked at (the jump's low bits: 0 when it is not so, 2 when it is)
TESTS = {0x080: "flaga.c", 0x084: "flagb.c", 0x088: "flaga.z", 0x08C: "flagb.z", 0x090: "flaga.ov0", 0x094: "flagb.ov0", 0x098: "flaga.ov1", 0x09C: "flagb.ov1",
         0x0A0: "flaga.s0", 0x0A4: "flagb.s0", 0x0A8: "flaga.s1", 0x0AC: "flagb.s1", 0x0B4: "siack", 0x0B8: "soack", 0x0BC: "sr.rqm"}
LOW = {0x0B0: "(d.regs.dp & 15) == 0", 0x0B1: "(d.regs.dp & 15) != 0", 0x0B2: "(d.regs.dp & 15) == 15", 0x0B3: "(d.regs.dp & 15) != 15"}


class Insn:
    def __init__(self, next_):
        self.next, self.lines, self.text = next_, [], ""
        self.flow, self.cond, self.target, self.call = "next", None, None, False


def signed(v):
    return "static_cast<int16_t>(%s)" % v


def load(lines, dst, v):
    """`v` (C++, a variable or a constant) to a register"""
    lines.append("d.regs.idb = %s;" % v)
    if dst in (1, 2):
        lines.append("d.regs.%s = %s;" % ("ab"[dst - 1], signed(v)))
    elif dst in (3, 4, 5, 14):
        lines.append("d.regs.%s = %s;" % ({3: "tr", 4: "dp", 5: "rp", 14: "trb"}[dst], v))
    elif dst == 6:
        lines += ["d.regs.dr = %s;" % v, "d.regs.sr.rqm = 1;"]
    elif dst == 7:
        lines.append("N::Status(d, %s);" % v)
    elif dst in (8, 9):
        lines.append("d.regs.so = %s;" % (v if dst == 9 else "N::Reversed(%s)" % v))
    elif dst == 10:
        lines += ["d.regs.k = %s;" % signed(v), "N::Product(d);"]
    elif dst == 11:
        lines += ["d.regs.k = %s;" % signed(v), "d.regs.l = %s;" % signed("N::Rom(d)"), "N::Product(d);"]
    elif dst == 12:
        lines += ["d.regs.l = %s;" % signed(v), "d.regs.k = %s;" % signed("N::Ram(d, d.regs.dp | 0x40)"), "N::Product(d);"]
    elif dst == 13:
        lines += ["d.regs.l = %s;" % signed(v), "N::Product(d);"]
    elif dst == 15:
        lines.append("N::Ram(d, d.regs.dp) = %s;" % v)


def decode(at, op):
    i = Insn((at + 1) & 0xFFFF)
    kind = op >> 22
    if kind < 2:
        p, alu, b = op >> 20 & 3, op >> 16 & 15, op >> 15 & 1
        dpl, high, rp, src, dst = op >> 13 & 3, op >> 9 & 15, op >> 8 & 1, op >> 4 & 15, op & 15
        i.lines.append("const uint16_t v = %s;" % SOURCE[src])
        if src == 8:
            i.lines.append("d.regs.sr.rqm = 1;")
        if alu:
            what = ["N::Ram(d, d.regs.dp)", "v", "static_cast<uint16_t>(d.regs.m)", "static_cast<uint16_t>(d.regs.n)"][p]
            i.lines.append("N::Alu<%d>(d.regs.%s, d.regs.flag%s, %s, d.regs.flag%s.c);" % (alu, "ab"[b], "ab"[b], what, "ba"[b]))
        load(i.lines, dst, "v")
        if dst != 4:
            if dpl:
                i.lines.append("d.regs.dp = %s;" % ["", "(d.regs.dp & 0xF0) + ((d.regs.dp + 1) & 15)", "(d.regs.dp & 0xF0) + ((d.regs.dp - 1) & 15)", "d.regs.dp & 0xF0"][dpl])
            if high:
                i.lines.append("d.regs.dp ^= 0x%X;" % (high << 4))
        if rp and dst != 5:
            i.lines.append("d.regs.rp--;")
        i.text = "%s %s.%s,%s  mov %s,%s%s%s%s" % (("op", "rt")[kind], ALU[alu], "ab"[b], ["ram", "idb", "m", "n"][p], TARGET_NAMES[dst], SOURCE_NAMES[src],
                                                  ["", " dpinc", " dpdec", " dpclr"][dpl], " m%X" % high if high else "", " rpdec" if rp else "")
        if kind == 1:
            i.lines.append("d.regs.pc = N::Return(d);")
            i.flow = "leave"
    elif kind == 2:
        how, near = op >> 13 & 0x1FF, (op & 3) << 11 | (op >> 2 & 0x7FF)
        i.target = (i.next & 0x2000) | near
        if how == 0:
            i.lines.append("d.regs.pc = d.regs.so;")
            i.flow, i.text = "leave", "jmpso"
        elif how in LOW:
            i.flow, i.cond, i.text = "cond", LOW[how], "jp (%s) %04X" % (LOW[how].replace("d.regs.", ""), i.target)
        elif how & ~2 in TESTS:
            test = TESTS[how & ~2]
            i.flow, i.cond, i.text = "cond", ("" if how & 2 else "!") + "d.regs." + test, "jp (%s%s) %04X" % ("" if how & 2 else "!", test, i.target)
        elif how in (0x100, 0x101, 0x140, 0x141):
            i.target = (how & 1) << 13 | near
            i.flow, i.call = "jump", how >= 0x140
            i.text = "%s %04X" % ("call" if i.call else "jmp", i.target)
            if i.call:
                i.lines.append("N::Call(d, 0x%X);" % i.next)
        else:
            i.text = "jp ?"  # (no such jump: the interpreter goes on)
    else:
        v = op >> 6 & 0xFFFF
        load(i.lines, op & 15, "uint16_t{0x%X}" % v)
        i.text = "ld %s,%04X" % (TARGET_NAMES[op & 15], v)
    return i


def discover(ops, entries):
    insns, work = {}, list(entries)
    while work:
        at = work.pop()
        while at < len(ops) and at not in insns:
            insn = insns[at] = decode(at, ops[at])
            if insn.flow in ("cond", "jump"):
                work.append(insn.target)
            if insn.call:
                work.append(insn.next)
            if insn.flow in ("jump", "leave"):
                break
            at = insn.next
    return insns


def routines_of(insns):
    routines, current = [], []
    for at in sorted(insns):
        if current and (len(current) >= ROUTINE_INSNS or at - current[-1] > 0x40):
            routines.append(current)
            current = []
        current.append(at)
    if current:
        routines.append(current)
    return routines


def emit(out, name, members, insns):
    inside = set(members)

    def go(target):
        return "DGOTO(L_%X, 0x%X);" % (target, target) if target in inside else "DLEAVE(0x%X);" % target
    out.append("void %s(necdsp_core &d) {" % name)
    out.append("    switch (d.regs.pc) {")
    out += ["    case 0x%X: goto L_%X;" % (at, at) for at in members]
    out += ["    default: N::NotHere(d, 0x%X);" % members[0], "    }"]
    for n, at in enumerate(members):
        insn = insns[at]
        out += ["    // %04X  %s" % (at, insn.text), "    L_%X:" % at, "    {"]
        out += ["        " + line for line in insn.lines]
        if insn.flow == "cond":
            out += ["        if (%s) {" % insn.cond, "            " + go(insn.target), "        }"]
        elif insn.flow == "jump":
            out.append("        " + go(insn.target))
        elif insn.flow == "leave":
            out += ["        --d.m_icount;", "        return;"]
        out.append("    }")
        if insn.flow in ("jump", "leave"):
            continue
        if (members[n + 1] if n + 1 < len(members) else None) == insn.next:
            out.append("    DNEXT(0x%X)" % insn.next)
        else:
            out.append("    " + go(insn.next))
    out += ["}", ""]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--program", required=True)
    ap.add_argument("--entries", default=None)
    ap.add_argument("--out", required=True)
    ap.add_argument("--list", default=None)
    args = ap.parse_args()
    mem = open(args.program, "rb").read()
    ops = [int.from_bytes(mem[4 * n:4 * n + 3], "big") for n in range(0x4000)]
    entries = {0}
    if args.entries and os.path.exists(args.entries):
        entries |= {int(line, 16) for line in open(args.entries) if line.strip()}
    insns = discover(ops, sorted(entries))
    os.makedirs(args.out, exist_ok=True)
    written = set()

    def write(name, text):
        path = os.path.join(args.out, name)
        written.add(name)
        if not os.path.exists(path) or open(path).read() != text:
            with open(path, "w") as f:
                f.write(text)

    note = "// Generated by tools/upd96050/recompdsp.py from the chip's program. Not for the repository."
    header = [note, '#include "native_dsp.h"', '#include "dsp_decl.h"', "", "using namespace spelunk;", "namespace N = spelunk::dspnative;", ""]
    decl, files, current, where = [note, "#pragma once", '#include "native_dsp.h"', ""], [], list(header), {}
    for members in routines_of(insns):
        name = "dspfn_%X" % members[0]
        decl.append("void %s(necdsp_core &d);" % name)
        emit(current, name, members, insns)
        where.update({at: name for at in members})
        if len(current) > FILE_LINES:
            files.append(current)
            current = list(header)
    if len(current) > len(header):
        files.append(current)
    for n, lines in enumerate(files):
        write("dsp_%03d.cpp" % n, "\n".join(lines) + "\n")
    write("dsp_decl.h", "\n".join(decl) + "\n")
    write("dsp_table.cpp", "\n".join([note, '#include "native_dsp.h"', '#include "dsp_decl.h"', "", "namespace spelunk {", "", "static const DspFn kEntries[0x4000] = {"] +
                                     ["    %s," % where.get(at, "nullptr") for at in range(0x4000)] +
                                     ["};", "", "const DspCode kDspCode = {kEntries, 0x%08Xu, %d};" % (zlib.crc32(mem), len(mem)), "", "} // namespace spelunk"]) + "\n")
    for name in os.listdir(args.out):
        if name.startswith("dsp_") and name not in written:
            os.remove(os.path.join(args.out, name))
    print("recompdsp: %d entries -> %d instructions" % (len(entries), len(insns)))
    if args.list:
        with open(args.list, "w") as f:
            f.write("".join("%04X  %s\n" % (at, insns[at].text) for at in sorted(insns)))


if __name__ == "__main__":
    main()
