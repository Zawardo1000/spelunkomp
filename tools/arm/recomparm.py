#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
"""Translates the programs of a PGM cartridge's ARM7 to C++ (as tools/v25/recompv25.py does a V25's).

  recomparm.py --rom 0:work/<id>/arm_rom.bin --rom 8000000:work/<id>/arm_code.bin --entries work/<id>/entries_arm.txt \\
               --out work/<id>/gen [--list work/<id>/arm.lst]

A ROM is as the processor reads it (the headless runner's --dump-arm-program: the cartridge's through the table the program fills).
Starting from the reset and the interrupts' vectors, and from the entries file (places the runs reached that nothing fixed leads to:
the address, and T for Thumb; --record-arm-entries), every instruction that fixed branches lead to is taken, and the code is
written in routines of neighbours. What an instruction does is not written here: it is the interpreter's text, made with the
instruction as a constant (machine/arm7_core.h, runtime/native_arm.h). This file knows where an instruction goes on to.

Output: arm_NNN.cpp (the routines), arm_decl.h, arm_table.cpp.
"""

import argparse
import os

ROUTINE_INSNS = 250
FILE_LINES = 5000


class Insn:
    def __init__(self, address, thumb, op):
        self.address, self.thumb, self.op, self.size = address, thumb, op, 2 if thumb else 4
        self.next = address + self.size
        self.target, self.goes_on, self.leaves = None, True, False


def signed(v, bits):
    return (v ^ 1 << bits - 1) - (1 << bits - 1)


def decode_arm(at, op):
    i, cond, kind = Insn(at, False, op), op >> 28, op >> 25 & 7
    if cond == 15:
        return i  # (never done)
    rd = op >> 12 & 15
    if kind == 5:
        i.target = (at + 8 + (signed(op & 0xFFFFFF, 24) << 2)) & 0xFFFFFFFF
        i.goes_on = cond != 14 or bool(op & 1 << 24)
        return i
    if kind == 0 and op & 0x0FFFFFF0 == 0x012FFF10:
        i.leaves = True  # BX
    elif op & 0x0FC000F0 == 0x90 or op & 0x0F8000F0 == 0x00800090 or op & 0x0FB00FF0 == 0x01000090:
        pass  # (a multiplication, SWP)
    elif kind == 0 and op & 0x90 == 0x90 and op & 0x60:
        i.leaves = bool(op & 1 << 20) and rd == 15  # LDRH and its like
    elif kind in (0, 1):
        i.leaves = rd == 15 and not 8 <= (op >> 21 & 15) <= 11
        if op & 0x0FBF0FFF == 0x010F0000 or op & 0x0DB0F000 == 0x0120F000 and (kind == 1 or not op & 0xFF0):
            i.leaves = False  # (MRS, MSR; the interrupts are looked at by themselves)
    elif kind in (2, 3):
        i.leaves = op & 0x02000010 == 0x02000010 or bool(op & 1 << 20) and rd == 15
    elif kind == 4:
        i.leaves = bool(op & 1 << 20) and bool(op & 0x8000)
    else:
        i.leaves = True  # SWI, and what this processor has not
        return i
    if i.leaves and cond == 14:
        i.goes_on = False
    return i


def decode_thumb(at, op, before):
    i = Insn(at, True, op)
    top = op >> 11
    if op >> 12 == 13:
        cond = op >> 8 & 15
        if cond >= 14:
            i.leaves = True  # SWI, undefined
            i.goes_on = cond == 15
        else:
            i.target = at + 4 + (signed(op & 0xFF, 8) << 1)
    elif top == 0b11100:
        i.target, i.goes_on = at + 4 + (signed(op & 0x7FF, 11) << 1), False
    elif top == 0b11111:
        if before is not None and before >> 11 == 0b11110:
            i.target = (at + 2 + (signed(before & 0x7FF, 11) << 12) + ((op & 0x7FF) << 1)) & 0xFFFFFFFF
        i.leaves = True
    elif top == 0b11101:
        i.leaves, i.goes_on = True, False
    elif op & 0xFC00 == 0x4400:
        to, what = op & 7 | op >> 4 & 8, op >> 8 & 3
        i.leaves = what == 3 or what != 1 and to == 15
        i.goes_on = not i.leaves
    elif op & 0xFF00 == 0xBD00:
        i.leaves, i.goes_on = True, False  # POP with the PC
    elif op >> 12 == 0xB and op & 0x0F00 and op & 0x0600 != 0x0400:
        i.leaves, i.goes_on = True, False  # (undefined)
    return i


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--rom", action="append", required=True)
    ap.add_argument("--entries", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--list", default=None)
    args = ap.parse_args()

    roms = []
    for rom in args.rom:
        base, path = rom.split(":", 1)
        roms.append((int(base, 16), open(path, "rb").read()))

    def fetch(at, size):
        for base, data in roms:
            if base <= at and at + size <= base + len(data):
                return int.from_bytes(data[at - base:at - base + size], "little")
        return None

    work = [(4 * n, False) for n in range(8) if n != 5]
    for line in open(args.entries):
        words = line.split("#")[0].split()
        if words:
            work.append((int(words[0], 16), len(words) > 1))
    entries, outside, insns = len(work), set(), {}
    while work:
        at, thumb = work.pop()
        if at in insns:
            continue
        op = fetch(at, 2 if thumb else 4)
        if op is None:
            outside.add(at)
            continue
        i = insns[at] = decode_thumb(at, op, fetch(at - 2, 2)) if thumb else decode_arm(at, op)
        if i.target is not None:
            work.append((i.target, thumb))
        if i.goes_on:
            work.append((i.next, thumb))

    routines, current = [], []
    for at in sorted(insns):
        if current and (len(current) >= ROUTINE_INSNS or at - current[-1] > 0x200 or insns[at].thumb != insns[current[-1]].thumb):
            routines.append(current)
            current = []
        current.append(at)
    if current:
        routines.append(current)

    os.makedirs(args.out, exist_ok=True)
    written = set()

    def write(name, text):
        path = os.path.join(args.out, name)
        written.add(name)
        if not os.path.exists(path) or open(path).read() != text:
            with open(path, "w") as f:
                f.write(text)

    note = "// Generated by tools/arm/recomparm.py from the game's programs. Not for the repository."
    header = [note, '#include "native_arm.h"', '#include "arm_decl.h"', "", "using namespace spelunk;", ""]
    decl, table, files, out = [note, "#pragma once", '#include "native_arm.h"', ""], [], [], list(header)
    for members in routines:
        inside, name = set(members), "armfn_%08X" % members[0]
        decl.append("void %s(spelunk::Arm7 &c);" % name)
        out += ["void %s(Arm7 &c) {" % name, "    switch (Arm7Native::Next(c)) {"]
        out += ["    case 0x%X: goto L_%X;" % (at, at) for at in members]
        out += ["    default: Arm7Native::NotHere(c, 0x%X);" % members[0], "    }"]
        for n, at in enumerate(members):
            i = insns[at]
            thumb = "true" if i.thumb else "false"
            out += ["    ARMAT(L_%X)" % at, "    Arm7Native::%s(c, 0x%Xu, 0x%Xu);" % ("Thumb" if i.thumb else "Arm", at, i.op)]
            if i.target is not None and i.target in inside and i.target != i.next:
                out.append("    ARMIF(0x%Xu, 0x%Xu, L_%X)" % (at, i.target, i.target))
            if i.target is not None or i.leaves:
                out.append("    ARMOUT(0x%Xu, 0x%Xu, %s)" % (at, i.next, thumb))
            if i.next not in inside:
                out.append("    return;")
            elif n + 1 == len(members) or members[n + 1] != i.next:
                out.append("    goto L_%X;" % i.next)
        out += ["}", ""]
        table += ["    {0x%X, %s}," % (at | insns[at].thumb, name) for at in members]
        if len(out) > FILE_LINES:
            files.append(out)
            out = list(header)
    if len(out) > len(header):
        files.append(out)
    for n, lines in enumerate(files):
        write("arm_%03d.cpp" % n, "\n".join(lines) + "\n")
    write("arm_decl.h", "\n".join(decl) + "\n")
    covered = sorted({at + k for at, i in insns.items() for k in range(i.size)})
    ranges = []
    for at in covered:
        if ranges and ranges[-1][1] == at:
            ranges[-1][1] = at + 1
        else:
            ranges.append([at, at + 1])
    data = [fetch(at, 1) for at in covered]
    write("arm_table.cpp", "\n".join(
        [note, '#include "native_arm.h"', '#include "arm_decl.h"', "", "namespace spelunk {", "", "static const ArmEntry kEntries[] = {"] + table +
        ["};", "static const ArmRange kRanges[] = {"] + ["    {0x%X, 0x%X}," % tuple(r) for r in ranges] + ["};", "static const uint8_t kBytes[] = {"] +
        ["    " + " ".join("0x%02X," % b for b in data[n:n + 24]) for n in range(0, len(data), 24)] +
        ["};", "const ArmCode kArmCode = {kEntries, %d, kRanges, %d, kBytes};" % (len(table), len(ranges)), "", "} // namespace spelunk"]) + "\n")
    for name in os.listdir(args.out):
        if name.startswith("arm_") and name not in written:
            os.remove(os.path.join(args.out, name))
    print("recomparm: %d entries -> %d instructions (%d of them Thumb, %d bytes) in %d routines; %d places outside the ROMs" %
          (entries, len(insns), sum(i.thumb for i in insns.values()), len(covered), len(routines), len(outside)))
    if args.list:
        with open(args.list, "w") as f:
            f.write("".join("%08X  %0*X%s%s\n" % (at, i.size * 2, i.op, "  -> %08X" % i.target if i.target is not None else "  leaves" if i.leaves else "",
                                                   "" if i.goes_on else "  .") for at, i in sorted(insns.items())))


if __name__ == "__main__":
    main()
