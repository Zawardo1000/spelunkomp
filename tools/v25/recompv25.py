#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
"""Translates the program of a board's V25 to C++ (as tools/v30/recompv30.py does a V30's).

  recompv25.py --program work/<id>/v25.bin [--opcodes nitro|ts001turbo] --entries work/<id>/entries_v25.txt \\
               --out work/<id>/gen [--list work/<id>/v25.lst]

The program is the RAM the 68000 has copied it into (the headless runner's --dump-z80). `opcodes`: the table the chip puts its
opcodes through (third_party/toaplan_v25_tables.h): they are put through it here, so the code made is of the program unscrambled.
Starting from the entries file (places the runs reached that nothing fixed leads to: PS:IP, and the bytes there as it ran,
--record-v25-entries), every instruction that fixed jumps and calls lead to is taken, and the code is written in routines of neighbours. What an
instruction does is not written here: it is the interpreter's text, made with the instruction's bytes as constants
(machine/v25_core.h, runtime/native_v25.h). This file knows how long an instruction is and where it goes on to.

Places whose bytes are not the program's were in the RAM before it (as the board starts): that code is made too, from the bytes noted,
as a second set.

Output: v25_NNN.cpp (the routines), v25_decl.h, v25_table.cpp.
"""

import argparse
import os
import re

ROUTINE_INSNS = 250
FILE_LINES = 6000
SEGMENTS = {0x26: 0, 0x2E: 1, 0x36: 2, 0x3E: 3}  # (DS1, PS, SS, DS0: V25::SegReg)
REPEATS = {0xF2: 2, 0xF3: 3, 0x64: 4, 0x65: 5}
STRINGS = {0x6C, 0x6D, 0x6E, 0x6F, 0xA4, 0xA5, 0xA6, 0xA7, 0xAA, 0xAB, 0xAC, 0xAD, 0xAE, 0xAF}
# (after these the loop around the code looks at the interrupts, the mode, the segment: each may have changed)
LEAVE = {0x9A, 0xC2, 0xC3, 0xCA, 0xCB, 0xCC, 0xCD, 0xCF, 0xEA, 0xF4, 0x0F91, 0x0F2D, 0x0F94, 0x0F9E}
LOOK = {0x07, 0x17, 0x1F, 0x8E, 0x9D, 0xFB, 0x0F92}
WITH_OPERAND = set(range(0x84, 0x90)) | set(range(0xD8, 0xE0)) | \
    {0x62, 0x66, 0x67, 0x69, 0x6B, 0x80, 0x81, 0x82, 0x83, 0xC0, 0xC1, 0xC4, 0xC5, 0xC6, 0xC7, 0xD0, 0xD1, 0xD2, 0xD3, 0xF6, 0xF7, 0xFE, 0xFF} | \
    {op for op in range(0x40) if op & 7 < 4} | {0x0F28, 0x0F2A} | set(range(0x0F10, 0x0F20))
MORE = {0x69: 2, 0x6B: 1, 0x80: 1, 0x81: 2, 0x82: 1, 0x83: 1, 0xC0: 1, 0xC1: 1, 0xC6: 1, 0xC7: 2, 0x68: 2, 0x6A: 1, 0xA8: 1, 0xA9: 2, 0xC2: 2, 0xCA: 2,
        0xCD: 1, 0xD4: 1, 0xD5: 1, 0xE8: 2, 0xE9: 2, 0xEB: 1, 0x9A: 4, 0xEA: 4, 0xC8: 3, 0x0F2D: 1, 0x0F94: 1, 0x0F95: 1, 0x0F31: 1, 0x0F33: 1,
        0x0F39: 2, 0x0F3B: 2, 0x0F9C: 3, 0x0FFF: 1}
MORE.update({op: 1 for op in list(range(0x70, 0x80)) + list(range(0xB0, 0xB8)) + list(range(0xE0, 0xE8)) + list(range(0x0F18, 0x0F20))})
MORE.update({op: 2 for op in list(range(0xA0, 0xA4)) + list(range(0xB8, 0xC0))})
MORE.update({op: 1 for op in range(0x40) if op & 7 == 4})
MORE.update({op: 2 for op in range(0x40) if op & 7 == 5})


class Insn:
    pass


def decode(fetch, ip, opcodes):
    """The instruction at `ip` (fetch(ip): a byte): what is needed to write it; None where the interpreter is to have it"""
    i = Insn()
    i.ip, i.segment, i.clocks, i.repeat, at = ip, -1, 0, 0, ip
    while True:
        op = opcodes[fetch(at)]
        at += 1
        if op in SEGMENTS:
            i.segment = SEGMENTS[op]
            i.clocks += 2
        elif op in REPEATS:
            i.repeat = REPEATS[op]
        else:
            break
        if at - ip > 6:
            return None
    i.prefixes = at - ip - 1
    start = at
    if op == 0x0F:
        op = 0x0F00 | fetch(at)
        at += 1
    # (LOCK, and the two that call a vector in the other mode, 63 and F1, are the interpreter's)
    if op in (0xF0, 0x63, 0xF1):
        return None
    i.op, reg = op, 0
    if op in WITH_OPERAND:
        operand = fetch(at)
        at += 1
        mod, reg, rm = operand >> 6, operand >> 3 & 7, operand & 7
        at += 2 if mod == 2 or (mod == 0 and rm == 6) else 1 if mod == 1 else 0
    at += MORE.get(op, 0)
    if op in (0xF6, 0xF7) and reg < 2:
        at += op - 0xF5
    i.next = at & 0xFFFF
    i.code = [fetch(k) for k in range(start, at)]
    i.size = at - ip
    i.target, i.flow = None, "next"

    def ahead(size):
        v = int.from_bytes(bytes(i.code[-size:]), "little")
        return (at + (v ^ 1 << 8 * size - 1) - (1 << 8 * size - 1)) & 0xFFFF
    if 0x70 <= op < 0x80 or 0xE0 <= op < 0xE4 or op == 0x0F9C:
        i.flow, i.target = "cond", ahead(1)
    elif op in (0xE9, 0xEB):
        i.flow, i.target = "jump", ahead(op == 0xE9 and 2 or 1)
    elif op == 0xE8:
        i.flow, i.target = "jump", ahead(2)
    elif op in LEAVE or (op == 0xFF and 2 <= reg < 6):
        i.flow = "leave"
    elif op in LOOK:
        i.flow = "look"
    # (what follows is code too: a call's return, an interrupt's end)
    i.goes_on = i.flow in ("next", "cond", "look") or op in (0xE8, 0x9A, 0xCC, 0xCD, 0xF4, 0x0F2D, 0x0F94, 0x0F9E) or (op == 0xFF and reg in (2, 3))
    return i


def discover(mem, opcodes, entries, alone=False):
    """(PS << 4 & the RAM's size, ip) -> Insn, and those left to the interpreter; `alone`: only the entries"""
    insns, rare, work = {}, set(), list(entries)
    while work:
        base, ip = work.pop()
        if (base, ip) in insns or (base, ip) in rare:
            continue

        def fetch(at):
            return mem[(base + (at & 0xFFFF)) % len(mem)]
        insn = decode(fetch, ip, opcodes)
        if insn is None or ip + insn.size > 0x10000 or (base + ip) % len(mem) + insn.size > len(mem):
            rare.add((base, ip))
            continue
        insns[base, ip] = insn
        if alone:
            continue
        if insn.target is not None:
            work.append((base, insn.target))
        if insn.goes_on:
            work.append((base, insn.next))
    return insns, rare


def emit(out, name, members, insns):
    inside = {ip for _, ip in members}
    out.append("void %s(V25 &c) {" % name)
    out.append("    switch (V25Native::Ip(c)) {")
    out += ["    case 0x%X: goto L_%X;" % (ip, ip) for _, ip in members]
    out.append("    default: V25Native::NotHere(c, 0x%X);" % members[0][1])
    out.append("    }")
    for n, key in enumerate(members):
        i = insns[key]
        out.append("    V25AT(L_%X)" % i.ip)
        value = "0x%Xull" % int.from_bytes(bytes(i.code), "little")
        if i.prefixes or i.op in STRINGS:
            out.append("    V25Native::Prefixed<0x%X>(c, 0x%X, %s, %d, %d, %d, %d);" % (i.op, i.ip, value, i.prefixes, i.segment, i.clocks, i.repeat))
        else:
            out.append("    V25Native::Do<0x%X>(c, 0x%X, %s);" % (i.op, i.ip, value))
        if i.flow == "cond" and i.target != i.next:
            out.append("    V25IF(0x%X, L_%X)" % (i.target, i.target) if i.target in inside else "    V25OUT(0x%X)" % i.target)
        after = i.target if i.flow == "jump" else i.next if i.flow in ("next", "cond") else None
        follows = members[n + 1][1] if n + 1 < len(members) else None
        if after is None or after not in inside:
            out.append("    return;")
        elif after != follows:
            out.append("    goto L_%X;" % after)
    out += ["}", ""]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--program", required=True)
    ap.add_argument("--opcodes", default=None)
    ap.add_argument("--entries", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--list", default=None)
    args = ap.parse_args()

    mem = open(args.program, "rb").read()
    opcodes = list(range(256))
    if args.opcodes:
        here = os.path.dirname(os.path.abspath(__file__))
        text = open(os.path.join(here, "../../third_party/toaplan_v25_tables.h")).read()
        text = re.search(r"%s_decryption_table\[256\] = \{(.*?)\};" % args.opcodes, text, re.S)[1]
        opcodes = [int(v, 16) for v in re.findall(r"0x([0-9a-fA-F]{2})", re.sub(r"/\*.*?\*/", "", text))]
        assert len(opcodes) == 256
    entries, kept = set(), {}
    for line in open(args.entries):
        words = line.split("#")[0].split()
        if words:
            ps, ip = (int(v, 16) for v in words[0].split(":"))
            entries.add(((ps << 4) % len(mem), ip))
            kept.setdefault(((ps << 4) % len(mem), ip), set()).update(words[1:])

    def there(key):
        insn = decode(lambda at: mem[(key[0] + (at & 0xFFFF)) % len(mem)], key[1], opcodes)
        size = min(8, insn.size if insn else 2)
        now = bytes(mem[(key[0] + key[1] + n) % len(mem)] for n in range(size))
        return not kept[key] or any(bytes.fromhex(b)[:size] == now for b in kept[key])
    gone = {key for key in entries if not there(key)}
    before = bytearray(mem)
    for key in sorted(gone):
        code = bytes.fromhex(sorted(kept[key])[0])
        before[(key[0] + key[1]) % len(mem):(key[0] + key[1]) % len(mem) + 8] = code[:len(mem) - (key[0] + key[1]) % len(mem)]
    for key in sorted(gone):  # (again, each its own bytes alone: the eight noted may run on into what was changed since)
        insn = decode(lambda at: before[(key[0] + (at & 0xFFFF)) % len(mem)], key[1], opcodes)
        at, code = (key[0] + key[1]) % len(mem), bytes.fromhex(sorted(kept[key])[0])
        size = min(8, insn.size if insn else 2, len(mem) - at)
        before[at:at + size] = code[:size]
    os.makedirs(args.out, exist_ok=True)
    written = set()

    def write(name, text):
        path = os.path.join(args.out, name)
        written.add(name)
        if not os.path.exists(path) or open(path).read() != text:
            with open(path, "w") as f:
                f.write(text)

    note = "// Generated by tools/v25/recompv25.py from the game's program. Not for the repository."
    header = [note, '#include "native_v25.h"', '#include "v25_decl.h"', "", "using namespace spelunk;", ""]
    decl, tables, codes, files, lines, listing = [note, "#pragma once", '#include "native_v25.h"', ""], [], [], [], list(header), []
    for number, (image, places_in, alone) in enumerate(((mem, entries - gone, False), (bytes(before), gone, True))):
        insns, rare = discover(image, opcodes, sorted(places_in), alone)
        # (a place in the RAM under two program counters: the first is kept)
        places, taken = {}, {}
        for key in sorted(insns):
            at = (key[0] + key[1]) % len(image)
            if taken.setdefault(at, key) == key:
                places[key] = at
        insns = {key: insns[key] for key in places}
        order, routines, current = sorted(insns), [], []
        for key in order:
            if current and (len(current) >= ROUTINE_INSNS or key[0] != current[-1][0] or key[1] - current[-1][1] > 0x100):
                routines.append(current)
                current = []
            current.append(key)
        if current:
            routines.append(current)
        table = []
        for members in routines:
            name = "v25fn%s_%05X_%04X" % ((number or "",) + members[0])
            decl.append("void %s(spelunk::V25 &c);" % name)
            emit(lines, name, members, insns)
            table += ["    {0x%X, 0x%X, %s}," % (places[key], key[1], name) for key in members]
            if len(lines) > FILE_LINES:
                files.append(lines)
                lines = list(header)
        covered = sorted({places[key] + k for key in insns for k in range(insns[key].size)})
        ranges = []
        for at in covered:
            if ranges and ranges[-1][1] == at:
                ranges[-1][1] = at + 1
            else:
                ranges.append([at, at + 1])
        data = [image[at] for at in covered]
        print("recompv25: %s%d entries -> %d instructions (%d bytes) in %d routines; %d left to the interpreter" %
              ("in the RAM before the program: " if number else "", len(places_in), len(insns), len(covered), len(routines), len(rare)))
        listing += ["%05X %04X  %s%s%s\n" % (key[0], key[1], "".join("%02X " % b for b in ([insns[key].op >> 8] if insns[key].op > 255 else [insns[key].op]) + insns[key].code),
                    "(%d prefixes) " % insns[key].prefixes if insns[key].prefixes else "",
                    "-> %04X" % insns[key].target if insns[key].target is not None else insns[key].flow if insns[key].flow != "next" else "") for key in order]
        listing += ["%05X %04X  left to the interpreter\n" % key for key in sorted(rare)] + ["\n"]
        if insns:
            tables += ["static const V25Entry kEntries%d[] = {" % number] + table + ["};", "static const V25Range kRanges%d[] = {" % number] + \
                ["    {0x%X, 0x%X}," % tuple(r) for r in ranges] + ["};", "static const uint8_t kBytes%d[] = {" % number] + \
                ["    " + " ".join("0x%02X," % b for b in data[n:n + 24]) for n in range(0, len(data), 24)] + ["};"]
            codes.append("{kEntries%d, %d, kRanges%d, %d, kBytes%d, 0x%X}" % (number, len(table), number, len(ranges), number, len(image)))
    if len(lines) > len(header):
        files.append(lines)
    for n, lines in enumerate(files):
        write("v25_%03d.cpp" % n, "\n".join(lines) + "\n")
    write("v25_decl.h", "\n".join(decl) + "\n")
    write("v25_table.cpp", "\n".join([note, '#include "native_v25.h"', '#include "v25_decl.h"', "", "namespace spelunk {", ""] + tables +
          ["const V25Code kV25Codes[] = {%s};" % (", ".join(codes) or "{}"), "const size_t kV25CodeCount = %d;" % len(codes), "", "} // namespace spelunk"]) + "\n")
    for name in os.listdir(args.out):
        if name.startswith("v25_") and name not in written:
            os.remove(os.path.join(args.out, name))
    if args.list:
        with open(args.list, "w") as f:
            f.write("".join(listing))


if __name__ == "__main__":
    main()
