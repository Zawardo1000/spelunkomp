#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
#
# Makes machine/v30_times.h, the V30's clocks, from recordings of the chip: Martin Donlon's nuV30 (github.com/wickerwaka/nuV30,
# tests/v30/v0.1: 500 runs of each instruction form on a real uPD70116C-8, a line for each clock). Only times are taken.
#
#   tools/v30test/times.py FOLDER > machine/v30_times.h
#
# For each form and way of addressing: the fewest clocks seen between one event and the next (a byte taken from the queue, a
# bus cycle begun, the next instruction's first byte). Waiting for the queue or the bus only adds to them, and the core
# (machine/v30.cpp) works those out. What a shift's count or a product's signs add is taken off here and put back there.
import collections, glob, gzip, json, os, sys

PREFIXES = {0x26, 0x2E, 0x36, 0x3E, 0xF2, 0xF3, 0x64, 0x65, 0xF0}
IMMEDIATE = {0x69: 2, 0x6B: 1, 0x80: 1, 0x81: 2, 0x82: 1, 0x83: 1, 0xC0: 1, 0xC1: 1, 0xC6: 1, 0xC7: 2}
# (always jump)
JUMPS = {0x9A, 0xC2, 0xC3, 0xCA, 0xCB, 0xCC, 0xCD, 0xCF, 0xE8, 0xE9, 0xEA, 0xEB}
R16 = ["ax", "cx", "dx", "bx", "sp", "bp", "si", "di"]


def has_modrm(op):
    if op >= 0x100:
        return op not in (0x120, 0x122, 0x126)
    return (op < 0x40 and (op & 7) < 4) or op in (0x62, 0x63, 0x66, 0x67, 0x69, 0x6B, 0xC0, 0xC1, 0xC4, 0xC5, 0xC6, 0xC7,
                                                  0xF6, 0xF7, 0xFE, 0xFF) or 0x80 <= op <= 0x8F or 0xD0 <= op <= 0xD3 or 0xD8 <= op <= 0xDF


def signed(v, bits):
    return v - (1 << bits) if v >> (bits - 1) & 1 else v


def extra(op, reg, code, i, regs):
    """The clocks the operands add (machine/v30.cpp puts them back); None: not known here (the operand is in memory)"""
    modrm = code[i + 1] if len(code) > i + 1 else 0
    register = modrm >> 6 == 3
    if op in (0xC0, 0xC1):
        return code[-1] if code[-1] else None
    if op in (0xD2, 0xD3):
        return regs["cx"] & 255 or None
    if (op in (0xF6, 0xF7) and reg in (5, 7)) or op in (0x69, 0x6B):
        wide = op != 0xF6
        if not register:
            return 0  # (the fewest seen is with nothing added)
        r = modrm & 7
        v = signed(regs[R16[r]], 16) if wide else signed(regs[R16[r & 3]] >> (8 if r > 3 else 0) & 255, 8)
        if reg == 7 and op in (0xF6, 0xF7):
            return 3 if signed(regs["dx" if wide else "ax"], 16) < 0 else 0
        a = signed(code[-2] | code[-1] << 8, 16) if op == 0x69 else signed(code[-1], 8) if op == 0x6B else \
            signed(regs["ax"], 16) if wide else signed(regs["ax"] & 255, 8)
        return 4 if (a < 0) != (v < 0) else 0
    return 0


def rows(folder):
    table = {}
    for path in sorted(glob.glob(os.path.join(folder, "*.json.gz"))):
        name = os.path.basename(path)[:-8]
        if name.split(".")[0] in ("HLT", "IE0", "INT", "NMI", "POLL", "26", "2E", "36", "3E") or name[:2] in ("F2", "F3", "64", "65") and len(name) == 4:
            continue
        for case in json.load(gzip.open(path)):
            clocks, code, regs = case["cycles"], case["bytes"], case["initial"]["regs"]
            after = {**regs, **case["final"]["regs"]}
            i = 0
            op = code[0]
            if op == 0x0F:
                i, op = 1, 0x100 | code[1]
            modrm = has_modrm(op)
            group = int(name.split(".")[1]) if "." in name else 0
            mode = 0
            ea_end = len(code) - 1
            if modrm:
                m = code[i + 1]
                mod, rm = m >> 6, m & 7
                mode = 4 if mod == 3 else 1 if mod == 0 and rm == 6 else 0 if mod == 0 else mod + 1
                immediate = IMMEDIATE.get(op, 1 if 0x118 <= op <= 0x11F or op in (0x139, 0x13B) else 0)
                if op in (0xF6, 0xF7) and group < 2:
                    immediate = 1 + (op & 1)
                ea_end = len(code) - 1 - immediate
            pops = [t for t, r in enumerate(clocks) if r[9] in ("F", "S")][:len(code)]
            begun = []
            for t, r in enumerate(clocks):
                if r[8] == "T1":
                    kind = clocks[t - 1][7] if t else r[7]
                    begun.append((t, kind if kind != "PASV" else r[7], r[1]))
            reach = [b for b in begun if b[1] != "CODE"]
            if any(b[2] == a[2] + 1 and a[1] == b[1] for a, b in zip(reach, reach[1:])):
                continue  # (a word at an odd address: two bus cycles)
            taken = after["ip"] != (regs["ip"] + len(code)) & 0xFFFF or after["cs"] != regs["cs"]
            # (the string instructions, INS, EXT, PREPARE and the packed decimals are timed in the core)
            more = extra(op, group, code, i, regs)
            if more is None:
                continue
            if op in JUMPS:
                taken = True
            events = sorted([(t, 0) for t in pops[1:]] + [(t, 1) for t, _, _ in reach])
            if taken:
                target = ((after["cs"] << 4) + after["ip"]) & 0xFFFFF
                first = [t for t, kind, address in begun if kind == "CODE" and address == target and t > events[-1][0]] if events else []
                if not first:
                    continue
                events.append((first[-1] if op == 0xEB else first[0], 1))
            else:
                events.append((len(clocks) - 1, 0))
            row = table.setdefault((op, group, mode, int(taken)), {}).setdefault(tuple(kind for _, kind in events), [])
            shift = op in (0xC0, 0xC1, 0xD2, 0xD3)
            before = pops[0]
            starts = [t for t, _, _ in begun]
            seen = []
            for n, (t, kind) in enumerate(events):
                # (what the operands add comes before a shift's or a rotate's write, or at the end)
                late = more if n == (len(events) - (2 if shift and len(reach) == 2 else 1)) else 0
                previous = max([x for x in starts if x < t], default=-9)
                seen.append((t - before - late, kind, previous + 4 == t, previous - before - late))
                before = t
            row.append(seen)
    return table


def event(seen):
    """(clocks, last) of one event over its runs: machine/v30_times.h says what they are"""
    clocks = max(0, min(t for t, _, _, _ in seen))
    if not seen[0][1]:
        # (a byte asked for after two clocks is looked for every two; a wait of one is a form that looks every clock)
        return clocks, int(clocks == 2 and any(t == 3 for t, _, _, _ in seen))
    # (a cycle that is not a fetch is an event itself: only what began after the last event counts)
    last = min([clocks - previous for _, _, _, previous in seen if previous > 0], default=15 if len(seen) > 30 else 2)
    return clocks, max(0, min(15, last))


def main():
    table = rows(sys.argv[1])
    print("""// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Made by tools/v30test/times.py: not edited by hand. The V30's clocks between the events of each instruction, measured on a
// uPD70116C-8 (the recordings are Martin Donlon's, github.com/wickerwaka/nuV30; the times alone are here).
//
// {opcode (0F xx: 1xx), ModR/M register field (the groups; 8: any), addressing (0: [r], 1: [disp16], 2: [r+disp8],
// 3: [r+disp16], 4: a register), jumped, how many events come after the first byte, {clocks to each from the one before it},
// {for each bus cycle, how many clocks before it the last fetch may begin (15: none does); for each byte, 1: it is looked for
// every clock, not every two}}. The last event is the next instruction's first byte, or after a jump the new place's first fetch.
// clang-format off""")
    out = {}
    for key, orders in table.items():
        runs = max(orders.values(), key=len)  # (the order seen most)
        out[key] = [event([r[n] for r in runs]) for n in range(len(runs[0]))]
    for op in sorted({key[0] for key in out}):
        groups = [{key[2:]: row for key, row in out.items() if key[:2] == (op, g)} for g in range(8)]
        same = all(g == groups[0] for g in groups if g)
        for g in range(8) if not same else [0]:
            for (mode, taken), row in sorted(groups[g].items()):
                print("{0x%03X,%d,%d,%d,%d,{%s},{%s}}," % (op, 8 if same else g, mode, taken, len(row), ",".join(
                    str(r[0]) for r in row), ",".join(str(r[1]) for r in row)))


main()
