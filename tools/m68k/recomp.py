#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp; from cps2recomp: https://github.com/tmcleroy/cps2recomp
"""Translates the game's 68000 program to C++.

  recomp.py --program work/<id>/program.bin --entries work/<id>/entries.txt --out work/<id>/gen

The program is the deciphered ROM (the port writes it: --dump-program). Starting from the reset vector and
the addresses in the entries file (places the game was seen to reach by computed jumps, interrupts and
returns; the port adds to it with --record-entries), every instruction that can be reached by fixed branches
and calls is decoded. The instructions are cut into blocks (a block starts wherever control can arrive) and
the blocks gathered into routines: a call's target starts one, and it takes in what its branches reach.
Each routine becomes a C++ function (runtime/native.h says how they are written).

Output: native_NNN.cpp (the routines), native_decl.h, native_table.cpp (which block is in which routine).
"""

import argparse
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import guess as guesser  # noqa: E402
import m68k  # noqa: E402

ACCESS_TIMES = False

ROUTINE_BLOCKS = 600      # a routine takes in at most this many blocks
STEPS_A_FILE = 400         # (instructions translated by themselves)
FILE_LINES = 12000        # about this many lines to a generated file


def find_tables(mem, insns, limit):
    """Jump tables the compiler's switch idiom leaves: 'move.w T(pc,dN.w),dM' followed by 'jmp T(pc,dM.w)' (or
    'jsr', a call by the table), the table of 16-bit offsets from T. The table runs up to the first place it sends to."""
    found = []
    for addr, insn in insns.items():
        if not (insn.flow == "jump" and insn.text.startswith("jmp $") or insn.flow == "calli" and insn.text.startswith("jsr $")) \
                or "(pc," not in insn.text:
            continue
        base = int(insn.text[5:insn.text.index("(")], 16)
        targets = []
        at = base
        end = limit
        while at + 2 <= end and len(targets) < 512:
            offset = (mem[at] << 8) | mem[at + 1]
            target = base + m68k.sext16(offset)
            if target & 1 or target < base or target >= limit or target - base > 0x4000:
                break
            targets.append(target)
            end = min(end, target)
            at += 2
        # (one entry is a table too when it sends to just after itself)
        if len(targets) >= 2 or targets == [base + 2]:
            found += targets
    return found


def first_rom(mem):
    """The end of the program's first ROM: where 1 MB or more of zeros begins, if a second ROM comes after them (Mazinger Z's board
    has one, with code in it, at D00000); else the program's end."""
    page = 0x1000
    empty = bytes(page)
    run = 0  # (where the zeros being looked at begin, by pages)
    for at in range(0, len(mem), page):
        if mem[at:at + page] != empty:
            if at - run >= 0x100000:
                return run
            run = at + page
    return len(mem)


def decode(mem, addr):
    """The instruction at addr, as m68k.decode has it; but a word of 0000 (ori.b #0,d0, which does nothing) is taken
    for empty memory, never code, and left to the interpreter. Without that a guess (guess.py) in the PGM's empty
    space between its BIOS and the game (0x20000-0xFFFFF) was followed through the whole of it: one routine of
    ori.b #0,d0, 48 MB of C++ that GCC takes hours to compile; zero padding in the games' own programs gave smaller
    ones in every game."""
    if mem[addr:addr + 2] == b"\0\0":
        insn = m68k.Insn(addr)
        insn.interp = True
        insn.flow = "stop"
        insn.uses = m68k.ALL
        insn.emit = None
        return insn
    return m68k.decode(mem, addr)


def discover(mem, entries, limit, tables=True, stop=()):
    """Decodes everything reachable. Returns (insns by address, block starts, call targets). Nothing is followed into
    the places in `stop` (but for the entries)."""
    insns = {}
    starts = set()
    calls = set()
    work = []
    stop = set(stop) - set(entries)

    def start(addr):
        if addr < limit and not addr & 1 and addr not in starts and addr not in stop:
            starts.add(addr)
            work.append(addr)

    for e in entries:
        start(e)
    seen_tables = set()
    while True:
        while work:
            addr = work.pop()
            while addr not in insns:  # (until it runs into code already decoded)
                insn = insns[addr] = decode(mem, addr)
                nxt = addr + insn.length
                if insn.flow in ("next", "cond", "dbcc"):
                    if insn.flow != "next":
                        start(insn.target)
                    if nxt >= limit:
                        start(nxt)
                        break
                    addr = nxt
                    continue
                if insn.flow == "branch":
                    start(insn.target)
                elif insn.flow == "call":
                    start(insn.target)
                    if insn.target < limit:
                        calls.add(insn.target)
                    start(nxt)
                elif insn.flow in ("calli", "end"):
                    start(nxt)
                break
        if not tables:
            break
        fresh = [t for t in find_tables(mem, insns, limit) if t not in seen_tables]
        if not fresh:
            break
        for t in fresh:
            seen_tables.add(t)
            start(t)
    return insns, starts, calls


class Block:
    def __init__(self, addr):
        self.addr = addr
        self.insns = []
        self.end = addr
        self.succ = []       # blocks control goes to within a routine (branches, running on, after a call)
        self.routine = None


def longest(insn):
    """The most cycles the instruction can take, without the board's waits for data"""
    total = 4 * (insn.length // 2 + 1) + max(insn.taken, insn.not_taken, insn.expired if insn.flow == "dbcc" else 0)
    count = None
    for line in insn.emit(True) if insn.emit and not insn.interp else []:
        fixed = re.search(r"\bcount = (\d+);", line)
        count = int(fixed.group(1)) if fixed else count
        if "c.cycles += " in line:
            time = line.split("c.cycles += ")[1].rstrip("; }")
            shift = re.fullmatch(r"(\d+) \+ 2 \* count", time)
            if time.isdigit():
                total += int(time)
            elif shift and count is not None:
                total += int(shift.group(1)) + 2 * count
            else:
                total += 200  # (a shift's, a multiplication's, a division's: by the values)
    return total if not insn.interp else 200


ACCESS = re.compile(r"\b([RWNP])(8|16|32)\(c, ([^,()]*)")
ANY_ACCESS = re.compile(r"\b(?:[RWNP](?:8|16|32)|Bus\w+|Push\w*|Pop\w*)\(")
SURE_MOST = 2000     # (a block that can take longer is not looked at)


def surely(block, hooks):
    """What the run must know to do the block just before an interrupt (NativeEntry): the most cycles it can take, and all it
    reads and writes: [most, the address registers it reads near, those it writes near,
    those it reads up to 32 KB from, how far below and above them, the same for the stack's (a7), the lowest and
    highest fixed address read, and written]. None: not known (an address of another kind, an instruction left to the interpreter)."""
    most, reads, writes, fixed = 0, 0, 0, [0, 0, 0, 0]
    reach = {False: [0, 4], True: [0, 4]}  # (below and above the registers, and a7)
    # How far the block's pushes, pops and the like can have moved each register so far, down and up (each move taken as one
    # that may or may not have been done)
    drift = {str(n): [0, 0] for n in range(8)}
    far = 0         # (the registers read at a word's index from: up to 32 KB either way)
    held = {}       # (those the block gives a fixed address)
    moved = set()  # (the registers given another address in the block)
    for insn in block.insns:
        if insn.interp or insn.addr in hooks:
            return None
        most += longest(insn)
        names = {}
        lines = m68k.no_access_times(insn.emit(True)) if insn.emit else []
        if insn.flow == "call":
            writes, reach[True][0] = writes | 1 << 7, max(reach[True][0], 4 - drift["7"][0])  # (the return address: emit_routine's)
        for line in lines:
            named = re.search(r"\b(\w+) = ([^;]*);", line)
            if named:
                names[named.group(1)] = named.group(2).strip()
            changes = re.findall(r"c\.a\[(\w+)\] (=|\+=|-=|\S=) ([^;]*);", line)
            for register, how, by in changes:
                small = re.fullmatch(r"(0x[0-9A-Fa-f]+|\d+)u?", by)
                if register in drift and how in ("+=", "-=") and small and int(small.group(1), 0) <= 128:
                    step = int(small.group(1), 0) * (1 if how == "+=" else -1)
                    drift[register][step > 0] += step
            found = ACCESS.findall(line)
            if len(found) != len(ANY_ACCESS.findall(line)):
                return None
            for kind, bits, where in found:
                where = names.get(where.strip(), where.strip())
                write = kind == "W"
                number = re.fullmatch(r"(0x[0-9A-Fa-f]+|\d+)u?", where)
                table = re.fullmatch(r"c\.a\[(\d)\] \+ S16\(c\.[da]\[\d\]\)(?: \+ (0x[0-9A-Fa-f]+|\d+)u?)?", where)
                register = re.fullmatch(r"c\.a\[(\d)\](?: ([+-]) (0x[0-9A-Fa-f]+|\d+)u?)?", where)
                if table and not write and int(table.group(2) or "0", 0) < 128 and (table.group(1) in held or table.group(1) not in moved):
                    if table.group(1) in held:
                        low, high = held[table.group(1)] - 0x8000, held[table.group(1)] + 0x8000 + 132
                        if low < 0:
                            return None
                        fixed[0] = min(fixed[0], low) if fixed[1] else low
                        fixed[1] = max(fixed[1], high)
                    else:
                        down, up = drift[table.group(1)]
                        reach[table.group(1) == "7"][0] = max(reach[table.group(1) == "7"][0], -down)
                        reach[table.group(1) == "7"][1] = max(reach[table.group(1) == "7"][1], 4 + up)
                        far |= 1 << int(table.group(1))
                elif number:
                    at, n = int(number.group(1), 0) & 0xFFFFFF, 2 if write else 0
                    fixed[n] = min(fixed[n], at) if fixed[n + 1] else at
                    fixed[n + 1] = max(fixed[n + 1], at + int(bits) // 8)
                elif register and register.group(1) not in moved:
                    by, span = int(register.group(3) or "0", 0), reach[register.group(1) == "7"]
                    by = -by if register.group(2) == "-" else by
                    down, up = drift[register.group(1)]
                    span[0], span[1] = max(span[0], -by - down), max(span[1], by + 4 + up)
                    if write:
                        writes |= 1 << int(register.group(1))
                    else:
                        reads |= 1 << int(register.group(1))
                else:
                    return None
            for register, how, by in changes:
                small = re.fullmatch(r"(0x[0-9A-Fa-f]+|\d+)u?", by)
                held.pop(register, None)
                if how == "=" and small:
                    held[register] = int(small.group(1), 0) & 0xFFFFFF
                if how not in ("+=", "-=") or not small or int(small.group(1), 0) > 128:
                    moved.add(register)
            if re.search(r"\b(for|while)\b", line) and ("c.a[" in line or ANY_ACCESS.search(line)):
                return None
            if re.search(r"c\.a\[[^\]\d]", line) or "&c.a" in line or "Set16(c.a" in line:
                return None
    near = reach[False] + reach[True]
    return [most, reads, writes, far] + near + fixed if most < SURE_MOST and max(near) < 0x10000 else None


def ends_block(insn, ends):
    """Whether the instruction writes to one of the fixed addresses `ends` ([(first, last)...])."""
    if not ends or not insn.emit:
        return False
    text = "\n".join(m68k.no_access_times(insn.emit(True)))
    names = dict(re.findall(r"\b(\w+) = ([^;]*);", text))
    for kind, bits, where in ACCESS.findall(text):
        number = re.fullmatch(r"(0x[0-9A-Fa-f]+|\d+)u?", names.get(where.strip(), where).strip())
        if kind == "W" and number:
            at = int(number.group(1), 0) & 0xFFFFFF
            if any(at <= last and at + int(bits) // 8 > first for first, last in ends):
                return True
    return False


def cut(insns, starts, most, ends=()):
    """More places for a block to start at, so that none takes more than about `most` cycles (0: every instruction).
    The run's last stretch before an interrupt is the interpreter's (M68K::Run) and must be longer than any block.
    `ends`: the addresses a write to which can raise an interrupt while it lasts (game.cfg's block_ends): the block ends
    with it, so that the interrupt is taken after it, not at the end of what followed."""
    more = set()
    for s in starts:
        if s not in insns:
            continue
        addr, spent = s, 0
        while addr in insns:
            insn = insns[addr]
            time = longest(insn)
            if addr != s and addr in starts:
                break
            if spent and spent + time > most:
                more.add(addr)
                spent = 0
            spent += time
            if insn.flow == "next" and addr + insn.length in insns and ends_block(insn, ends):
                more.add(addr + insn.length)
                spent = 0
            if insn.flow not in ("next", "cond", "dbcc"):
                break
            addr += insn.length
    return starts | more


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
            if insn.flow in ("cond", "dbcc"):
                block.succ.append(insn.target)
            if insn.flow in ("next", "cond", "dbcc"):
                if nxt in starts or nxt not in insns:
                    block.succ.append(nxt)
                    break
                addr = nxt
                continue
            if insn.flow == "branch":
                block.succ.append(insn.target)
            elif insn.flow in ("call", "calli", "end"):
                block.succ.append(nxt)
            break
        blocks[s] = block
    return blocks


def make_routines(blocks, first, rest, counted):
    """Each block goes to one routine. first: the addresses that start routines whatever reaches them (call
    targets); rest: the other places control arrives, which start one only if no routine took them in."""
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
        members = [head]
        size = 1  # (without the blocks that only cut a longer one: `cut`)
        work = [head]
        while work:
            block = blocks[work.pop()]
            for s in block.succ:
                target = blocks.get(s)
                if target is None or target.routine is not None:
                    continue
                if size >= ROUTINE_BLOCKS and s in counted:
                    # (too big: what is left starts a routine of its own)
                    target.routine = s
                    pending.append(s)
                    continue
                target.routine = head
                members.append(s)
                size += s in counted
                work.append(s)
        routines.append((head, sorted(members)))
    return routines


def liveness(block):
    """For each instruction of the block, whether the flags it sets are wanted. At the block's end and at
    every way out of it all flags are (the state must be whole wherever the routine can be left)."""
    live = m68k.ALL
    wanted = [True] * len(block.insns)
    for n in range(len(block.insns) - 1, -1, -1):
        insn = block.insns[n]
        if insn.flow != "next" or insn.interp:
            live = m68k.ALL
        wanted[n] = bool(insn.defs & live)
        live = (live & ~insn.kills) | insn.uses
        if insn.interp:
            live = m68k.ALL
    return wanted



def directly(insn, mem, nxt):
    """C++ for the few instructions the translator has no emitter for but that need no interpreter: traps,
    the return from an exception, a constant moved to the status register. None for any other."""
    if not insn.interp or insn.text == "?" or m68k.CPU020:
        return None  # (the 68EC020's exceptions are longer: the interpreter's)
    op = (mem[insn.addr] << 8) | mem[insn.addr + 1]
    # (rte and move to sr are privileged: in user mode the interpreter takes the privilege violation)
    if op == 0x4E73:  # rte
        return ["if (!c.supervisor) {", "    c.Interpret(0x%Xu);" % insn.addr, "    return;", "}",
                "c.ReturnFromException();", "c.cycles += 20;"]
    if op >> 12 in (0xA, 0xF):  # lines 1010 and 1111: the exception, the instruction's own address stacked
        return ["c.LineException(%d, 0x%Xu);" % (10 if op >> 12 == 0xA else 11, insn.addr), "c.cycles += 34;"]
    if op & 0xFFF0 == 0x4E40:  # trap #n
        # (34 cycles, as the interpreter and the 68000's manual have them: Battle Garegga's were the first traps met)
        return ["c.Trap(%d, 0x%Xu);" % (op & 15, nxt), "c.cycles += 34;"]
    if op == 0x46FC:  # move #value,sr
        value = (mem[insn.addr + 2] << 8) | mem[insn.addr + 3]
        return ["if (!c.supervisor) {", "    c.Interpret(0x%Xu);" % insn.addr, "    return;", "}",
                "c.pc = 0x%Xu;" % nxt, "c.MoveToSR(0x%04X);" % value, "c.cycles += 16;"]
    return None

def by_itself(insn, mem):
    """The instruction as translated by itself (M68K::OneKnown, m68k_execute.h): its address and its words."""
    return "M68K::OneKnown<0x%X, %s>" % (insn.addr, ", ".join(
        "0x%04X" % ((mem[a] << 8) | mem[a + 1]) for a in range(insn.addr, insn.addr + insn.length, 2)))


def emit_routine(out, head, members, blocks, mem, hooks=(), watches=()):
    def label(addr):
        return "L_%06X" % addr

    def inside(addr):
        return addr in blocks and blocks[addr].routine == head

    def go(addr):
        """Control to the block at addr"""
        if inside(addr):
            return "GOTO(%s, 0x%Xu);" % (label(addr), addr)
        return "LEAVE(0x%Xu);" % addr

    out.append("void fn_%06X(M68K &c) {" % head)
    out.append("    switch (c.pc) {")
    for addr in members:
        out.append("    case 0x%X: goto %s;" % (addr, label(addr)))
    out.append("    default: spelunk::native::NotHere(c, 0x%Xu);" % head)
    out.append("    }")
    for index, addr in enumerate(members):
        block = blocks[addr]
        out.append("    BLOCK(%s, 0x%Xu)" % (label(addr), addr))
        if addr in hooks:
            out.append("    HOOK(0x%Xu)" % addr)
        # (the board's bus waits, when the machine counts them: one a word of each instruction, as the interpreter's
        # fetches have them, and a word more where a one-word instruction goes elsewhere, as the 68000 then fetches
        # two words there (M68K::RefillWait); added up over the instructions that run on, and charged before one that
        # may go elsewhere, and at the block's end; the instructions left to the interpreter count their own)
        fetched = 0
        wanted = liveness(block)
        ended = False
        for n, insn in enumerate(block.insns):
            nxt = insn.addr + insn.length
            words = " ".join("%04X" % ((mem[a] << 8) | mem[a + 1]) for a in range(insn.addr, nxt, 2))
            out.append("    // %06X: %-22s %s" % (insn.addr, insn.text, words))
            if insn.addr in watches and not insn.interp:
                out.append("    WATCH(0x%Xu)" % insn.addr)  # (one the interpreter does tells it itself)
            if not (insn.interp and not directly(insn, mem, nxt)):
                jumps = insn.flow in ("branch", "call", "jump", "calli", "return")
                fetched += insn.length // 2 + (1 if jumps and insn.length == 2 else 0)
            if fetched and (insn.flow != "next" or insn.interp):
                out.append("    c.cycles += c.busWait * %du;" % fetched)
                fetched = 0
            if insn.interp:
                # (the block ends here either way, as it does for the interpreter)
                direct = directly(insn, mem, nxt)
                if direct:
                    out.extend("    " + line for line in direct)
                    if insn.length == 2:  # (a trap or rte that went elsewhere: the refetch, as the interpreter has it)
                        out.append("    if (c.pc != 0x%Xu) {" % nxt)
                        out.append("        c.cycles += c.busWait;")
                        out.append("    }")
                else:
                    out.append("    c.Interpret(0x%Xu);" % insn.addr if insn.text == "?" or m68k.CPU020 else "    %s(c);" % by_itself(insn, mem))
                if insn.flow in ("stop", "end"):
                    out.append("    return;")
                    ended = True
                else:
                    out.append("    if (c.pc != 0x%Xu) {" % nxt)
                    out.append("        return;")
                    out.append("    }")
                continue
            lines = insn.emit(wanted[n])
            lines = m68k.access_times(lines, insn.length, insn.text.startswith("move.")) if ACCESS_TIMES else m68k.no_access_times(lines)
            if insn.flow == "cond":
                out.append("    if (%s) {" % insn.cond)
                out.append("        c.cycles += %d;" % insn.taken)
                if insn.length == 2:
                    out.append("        c.cycles += c.busWait;")
                out.append("        %s" % go(insn.target))
                out.append("    }")
                out.append("    c.cycles += %d;" % insn.not_taken)
                continue
            if insn.flow == "dbcc":
                r = insn.reg
                out.append("    if (%s) {" % insn.cond)
                out.append("        c.cycles += %d;" % insn.held)
                out.append("    } else {")
                out.append("        const uint32_t count = (c.d[%d] - 1) & 0xFFFF;" % r)
                out.append("        Set16(c.d[%d], count);" % r)
                out.append("        if (count != 0xFFFF) {")
                out.append("            c.cycles += %d;" % insn.taken)
                out.append("            %s" % go(insn.target))
                out.append("        }")
                out.append("        c.cycles += %d;" % insn.expired)
                out.append("    }")
                continue
            out.append("    {")
            for line in lines:
                out.append("        " + line)
            if insn.flow == "branch":
                out.append("        %s" % go(insn.target))
                ended = True
            elif insn.flow == "call":
                target = blocks.get(insn.target)
                if target is None:
                    out.append("        LEAVE(0x%Xu);" % insn.target)
                elif inside(nxt):
                    out.append("        CALL(fn_%06X, 0x%Xu, %s, 0x%Xu);" % (target.routine, insn.target, label(nxt), nxt))
                else:
                    out.append("        CALL_AWAY(fn_%06X, 0x%Xu);" % (target.routine, insn.target))
                ended = True
            elif insn.flow in ("jump", "calli", "return"):
                out.append("        LEAVE(to);")
                ended = True
            out.append("    }")
        if fetched:
            out.append("    c.cycles += c.busWait * %du;" % fetched)
        if not ended:
            nxt = block.end
            following = members[index + 1] if index + 1 < len(members) else None
            if nxt == following and inside(nxt):
                out.append("    FALL(0x%Xu);" % nxt)
            else:
                out.append("    %s" % go(nxt))
    out.append("}")
    out.append("")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--program", required=True)
    ap.add_argument("--entries", default=None)
    ap.add_argument("--out", required=True)
    ap.add_argument("--limit", default=None, help="the end of the code (hex); default: the whole program")
    ap.add_argument("--no-tables", action="store_true", help="do not look for jump tables")
    ap.add_argument("--guess", default=None,
                    help="also translate code found by looking at the program (guess.py); the guesses are kept in this file")
    ap.add_argument("--data", default=None, help="the program as data (the port writes it beside the program)")
    ap.add_argument("--list", default=None, help="write the disassembly of everything decoded here")
    ap.add_argument("--hook-sources", default=None,
                    help="the game's sources (folders, with %s between): translated code stops by for a hook wherever they say "
                         "AddHook(0x...) or AddRewrite(0x...)" % os.pathsep)
    ap.add_argument("--hooks", default=None,
                    help="more places translated code stops by for a hook (files of them, hex, one a line, with %s between)" % os.pathsep)
    ap.add_argument("--watches", default=None,
                    help="instructions with a watch (lift.h, AddWatch): told before they run, with no block started there "
                         "(files of them, hex, one a line, with %s between)" % os.pathsep)
    ap.add_argument("--places", default=None,
                    help="for sources shared with another game: the list of where the places they name as At(0x...) are in "
                         "this one (a game's family.h: {0x..., 0x...} pairs)")
    ap.add_argument("--access-times", action="store_true",
                    help="tell the board where in each instruction its data accesses fall (M68K::At: a board whose "
                         "waits depend on the time of the bus cycle, the PGM's)")
    ap.add_argument("--cut", type=int, default=200, help="cut the blocks so that none takes more than about this many cycles")
    args = ap.parse_args()
    global ACCESS_TIMES
    ACCESS_TIMES = args.access_times
    block_ends = []
    # (on by itself for a game on the PGM or Taito's F2: its game.cfg beside the hook sources says so)
    for folder in (args.hook_sources or "").split(os.pathsep):
        cfg = os.path.join(os.path.dirname(os.path.normpath(folder)), "game.cfg") if folder else ""
        if cfg and os.path.exists(cfg) and any(line.split("=")[0].strip() == "hardware" and line.split("=", 1)[1].strip() in ("pgm", "taitof2")
                                               for line in open(cfg) if "=" in line):
            ACCESS_TIMES = True

            m68k.CLEAR_READS = any(line.split("=", 1)[1].strip() == "taitof2" for line in open(cfg) if "=" in line)

        # (block_ends = FIRST-LAST...: see cut)
        for line in open(cfg) if cfg and os.path.exists(cfg) else ():
            if line.split("=")[0].strip() == "block_ends":
                block_ends += [tuple(int(a, 16) for a in span.split("-")) for span in line.split("=", 1)[1].split()]

        # (and a 68EC020's program for a game on Psikyo's first boards)
        if cfg and os.path.exists(cfg) and any(line.split("=")[0].strip() == "hardware" and line.split("=", 1)[1].strip() == "psikyo"
                                               for line in open(cfg) if "=" in line):
            m68k.CPU020 = True

    mem = open(args.program, "rb").read()
    limit = int(args.limit, 16) if args.limit else len(mem)
    reset = int.from_bytes(mem[4:8], "big") & 0xFFFFFF
    entries = [reset]
    steps = set()  # (instructions wanted by themselves too: M68K::kStepPlace)
    if args.entries and os.path.exists(args.entries):
        for line in open(args.entries):
            line = line.split("#")[0].strip()
            if line:
                value = int(line, 16)
                if value & 0x80000000:
                    steps.add(value & 0xFFFFFF)
                else:
                    entries.append(value)
    hooks = set()
    folders = [d for d in (args.hook_sources or "").split(os.pathsep) if d and os.path.isdir(d)]
    if folders:
        # AddHook(0x1234, ...), AddRewrite(kName, ...) or HookAt(0x1234), with "kName = 0x1234" somewhere in the sources;
        # a place may be At(0x1234): where that place of the game the sources were written for is in this one
        places = {}
        if args.places and os.path.exists(args.places):
            # (the list is between the lines "places: begin" and "places: end"; none: the sources' own game)
            text = open(args.places).read()
            if "places: begin" in text and "places: end" in text:
                text = text.split("places: begin", 1)[1].split("places: end", 1)[0]
                places = {int(a, 16): int(b, 16) for a, b in
                          re.findall(r"\{\s*0x([0-9A-Fa-f]+),\s*0x([0-9A-Fa-f]+)\s*\}", text)}

        def at(wrapped, value):
            if not wrapped or not places:
                return value
            if value not in places:
                sys.exit("recomp: the sources name At(0x%06X), and %s does not say where that is" % (value, args.places))
            return places[value]
        texts = [open(os.path.join(d, name)).read() for d in folders for name in sorted(os.listdir(d))
                 if name.endswith((".cpp", ".h"))]
        names = {}
        if args.places and os.path.exists(args.places):
            # (a game's family.h may name places of its own, written as they are: hooks the sources make there)
            names.update((n, int(v, 0)) for n, v in
                         re.findall(r"\b(k\w+)\s*=\s*(0x[0-9A-Fa-f]+|\d+)\b", open(args.places).read()))
        for text in texts:
            names.update((n, at(w, int(v, 16))) for n, w, v in
                         re.findall(r"\b(k\w+)\s*=\s*(?:\w+::)?(At\(\s*)?0x([0-9A-Fa-f]+)", text))
        for text in texts:
            for wrapped, where in re.findall(r"(?:Add(?:Hook|Rewrite)|HookAt)\(\s*(?:HookAt\(\s*)?(?:\w+::)?(At\(\s*)?(0x[0-9A-Fa-f]+|k\w+)",
                                             text):
                if where.startswith("0x"):
                    hooks.add(at(wrapped, int(where, 16)))
                elif where in names:
                    hooks.add(names[where])
                else:
                    sys.exit("recomp: the sources hook %s, and nothing says where that is" % where)
    for path in (args.hooks or "").split(os.pathsep):
        if path and os.path.exists(path):
            hooks |= {int(line, 16) for line in open(path).read().split()}
    hooks = sorted(hooks - {0})  # (0: a place the game does not have, lift.h's kNoPlace)
    watches = set()
    for path in (args.watches or "").split(os.pathsep):
        if path and os.path.exists(path):
            watches |= {int(line, 16) for line in open(path).read().split()}
    entries += hooks  # (a hook's place is a place to translate from)
    entries = [e for e in dict.fromkeys(entries) if e < limit and not e & 1]

    insns, starts, calls = discover(mem, entries, limit, not args.no_tables)
    seen = len(insns)
    guessed = []
    if args.guess:
        # (guessing takes a minute or two, so the guesses are kept, and made again when the entries change)
        import hashlib
        key = hashlib.sha1(("%d " % limit + " ".join("%X" % e for e in sorted(entries))).encode()).hexdigest()
        lines = open(args.guess).read().split() if os.path.exists(args.guess) else []
        if lines and lines[0] == key:
            guessed = [int(v, 16) for v in lines[1:]]
        else:
            data = open(args.data, "rb").read() if args.data and os.path.exists(args.data) else mem
            low_end = min(limit, first_rom(mem))  # (no guesses in a second ROM: the runs' places there, and what they reach)
            code_end = max((a for a in insns if a < low_end), default=low_end) + 0x100
            guessed = guesser.guess(mem, data, insns, 0x400, min(low_end, code_end))
            with open(args.guess, "w") as f:
                f.write(key + "\n" + "".join("%06X\n" % g for g in guessed))
        insns, starts, calls = discover(mem, entries + guessed, limit, not args.no_tables)
    natural = set(starts)
    starts = cut(insns, natural, args.cut, block_ends)
    blocks = make_blocks(insns, starts)
    # Routines start at the reset entry and at call targets; then at whatever else nothing took in
    first = [reset] + sorted(calls - {reset})
    routines = make_routines(blocks, first, [e for e in entries + guessed if e not in calls] + sorted(starts), natural)
    leftover = [b.addr for b in blocks.values() if b.routine is None]
    assert not leftover, leftover[:8]

    os.makedirs(args.out, exist_ok=True)
    written = set()

    def write(name, text):
        path = os.path.join(args.out, name)
        written.add(name)
        if not os.path.exists(path) or open(path).read() != text:
            with open(path, "w") as f:
                f.write(text)

    header = ['// Generated by spelunkomp/tools/m68k/recomp.py from the game\'s program. Not for the repository.',
              '#include "m68k_execute.h"', '#include "native68k.h"', '#include "native_decl.h"', "",
              "using namespace spelunk;", "using namespace spelunk::native;", ""]
    files = []
    current = list(header)
    for head, members in routines:
        emit_routine(current, head, members, blocks, mem, set(hooks), watches)
        if len(current) > FILE_LINES:
            files.append(current)
            current = list(header)
    if len(current) > len(header):
        files.append(current)
    for n, lines in enumerate(files):
        write("native_%03d.cpp" % n, "\n".join(lines) + "\n")

    decl = ["// Generated by spelunkomp/tools/m68k/recomp.py", "#pragma once", '#include "native68k.h"', ""]
    decl += ["void fn_%06X(spelunk::M68K &c);" % head for head, _ in routines]
    # The instructions a run was at just before or after an interrupt, and the rest of their blocks: each by itself too
    alone = [] if m68k.CPU020 else sorted({i.addr for b in blocks.values() if any(i.addr in steps for i in b.insns) for i in b.insns if i.text != "?"})
    decl += ["void one_%06X(spelunk::M68K &c);" % a for a in alone]
    write("native_decl.h", "\n".join(decl) + "\n")

    for n in range(0, len(alone), STEPS_A_FILE):
        lines = ['// Generated by spelunkomp/tools/m68k/recomp.py from the game\'s program. Not for the repository.',
                 '#include "m68k_execute.h"', '#include "native_decl.h"', "", "using namespace spelunk;", ""]
        for a in alone[n:n + STEPS_A_FILE]:
            lines += ["// %06X: %s" % (a, insns[a].text), "void one_%06X(M68K &c) {" % a, "    %s(c);" % by_itself(insns[a], mem), "}"]
        write("native_step_%03d.cpp" % (n // STEPS_A_FILE), "\n".join(lines) + "\n")

    table = ["// Generated by spelunkomp/tools/m68k/recomp.py (blocks cut)", '#include "native68k.h"', '#include "native_decl.h"', "",
             "namespace spelunk {", "", "static const NativeEntry kEntries[] = {"]
    known = 0
    for addr in sorted(blocks):
        sure = surely(blocks[addr], set(hooks))
        known += sure is not None
        table.append("    {0x%X, fn_%06X%s}," % (addr, blocks[addr].routine, ", {%s}" % ", ".join("0x%X" % v for v in sure) if sure else ""))
    table += ["};", "", "static const NativeRange kRanges[] = {"]
    for addr in sorted(blocks):
        table.append("    {0x%X, 0x%X}," % (addr, blocks[addr].end))
    table += ["};", "", "static const NativeStep kSteps[] = {"] + ["    {0x%X, one_%06X}," % (a, a) for a in alone] + ["    {0, nullptr}"]
    table += ["};", "", "static const uint32_t kHooks[] = {" + "".join("0x%X, " % h for h in hooks) + "0};", "",
              "const NativeCode kNativeCode = {kEntries, sizeof(kEntries) / sizeof(kEntries[0]), kRanges,",
              "                                sizeof(kRanges) / sizeof(kRanges[0]), kHooks, %d, kSteps, %d};" % (len(hooks), len(alone)), "",
              "} // namespace spelunk"]
    write("native_table.cpp", "\n".join(table) + "\n")

    for name in os.listdir(args.out):
        if name.startswith("native_") and name not in written:
            os.remove(os.path.join(args.out, name))

    if args.list:
        with open(args.list, "w") as f:
            for addr in sorted(insns):
                insn = insns[addr]
                mark = ">" if addr in starts else " "
                f.write("%s%06X  %s%s\n" % (mark, addr, insn.text, "   ; interpreter" if insn.interp else ""))

    count = len(insns)
    by_interp = sum(1 for i in insns.values() if i.interp and not directly(i, mem, i.addr + i.length))
    not_code = sum(1 for i in insns.values() if i.interp and i.text == "?")
    size = sum(i.length for i in insns.values())
    print("recomp: %d entries -> %d instructions (%d bytes) in %d blocks, %d routines, %d files; %d left to the interpreter%s"
          % (len(entries), count, size, len(blocks), len(routines), len(files), by_interp,
             " (%d of them not instructions: data a guess took for code)" % not_code if not_code else ""))
    print("        %d blocks can run just before an interrupt; %d instructions there by themselves" % (known, len(alone)))
    if args.guess:
        print("        of those, %d instructions from %d guessed entries" % (count - seen, len(guessed)))


if __name__ == "__main__":
    main()
