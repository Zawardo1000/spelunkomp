// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// Running a 386: the loop around its translated code and the interpreter (runtime/native_i386.h). It does what I386::RunTo does
// with Step, in the same order: an interrupt, a halt, a repeat gone on with, then an instruction.
#include "native_i386.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <zlib.h>

namespace spelunk {

namespace {
    // The segments the code was made for
    constexpr uint32_t kReach = 0x3FFFFF;
    bool Flat(const I386::State &s) {
        const uint8_t data = I386::kSegUsable | I386::kSegRead | I386::kSegWrite, code = I386::kSegUsable | I386::kSegRead | I386::kSegBig;
        for (const int seg : {I386::DS, I386::ES, I386::SS}) {
            if (s.seg[seg].base || s.seg[seg].limit < kReach || (s.seg[seg].flags & (data | I386::kSegExpandDown)) != data) {
                return false;
            }
        }
        return (s.cr[0] & 1) && !s.seg[I386::CS].base && s.seg[I386::CS].limit >= kReach && (s.seg[I386::CS].flags & code) == code &&
               (s.seg[I386::SS].flags & I386::kSegBig);
    }
} // namespace

namespace i386native {
    void NotHere(I386 &c, uint32_t routine) {
        fprintf(stderr, "translated 386 routine %08X entered at %08X, where it has nothing\n", routine, c.m_s.eip);
        abort();
    }

    bool String(I386 &c, uint8_t opcode, uint32_t at, uint32_t next, bool op32, bool addr32, int rep, int seg) {
        for (;;) {
            Shared(c, at, next, op32, addr32);
            c.m_rep = rep;
            c.m_segOverride = seg;
            c.StringOp(opcode);
            if (!c.m_s.repCont) {
                return false;
            }
            if (c.cycles >= c.m_limit) {
                return true;
            }
        }
    }

    // (as I386::ExecuteOp0F: a source of 0 leaves the register, and takes the clocks of every bit)
    uint32_t Scan(I386 &c, bool reverse, uint32_t v, uint32_t old, unsigned size) {
        const unsigned start = reverse ? 9 : 11, bits = size * 8;
        c.SetFlag(I386::kZF, v == 0);
        if (v == 0) {
            c.Clk(start + 3 * bits);
            return old;
        }
        unsigned n = reverse ? bits - 1 : 0;
        while (!((v >> n) & 1)) {
            n += reverse ? -1 : 1;
        }
        c.Clk(start + 3 * (reverse ? bits - 1 - n : n));
        return n;
    }
} // namespace i386native

void I386Program::Attach(I386 &cpu, const uint8_t *program, size_t size, const uint8_t *ram, size_t ramSize) {
    const I386Code &code = kI386Code;
    m_has = code.entryCount && code.size == size && code.crc == static_cast<uint32_t>(crc32(0, program, static_cast<uInt>(size)));
    if (m_has && m_places.empty()) {
        // (the copies' entries first, then the program's: RAM is below it)
        size_t n = 0;
        for (size_t k = 0; k < code.copyCount; k++) {
            const I386Copy &from = code.copies[k];
            Copy copy;
            copy.at = from.at;
            copy.places.assign(from.size, 0);
            copy.program = program + from.from;
            for (; n < code.entryCount && code.entries[n].at - from.at < from.size; n++) {
                copy.places[code.entries[n].at - from.at] = static_cast<uint32_t>(n + 1);
            }
            if (ram && from.at + from.size <= ramSize) {
                copy.ram = ram + from.at;
                m_copies.push_back(std::move(copy));
            }
        }
        if (n < code.entryCount) {
            m_first = code.entries[n].at;
            m_places.assign(code.entries[code.entryCount - 1].at - m_first + 1, 0);
        }
        for (; n < code.entryCount; n++) {
            m_places[code.entries[n].at - m_first] = static_cast<uint32_t>(n + 1);
        }
    }
    m_hooked.assign(code.blockCount + 1, 0);
    cpu.m_hooksNew = true;
    cpu.m_program = this;
    cpu.m_runner = Run;
}

const char *I386Program::State() const {
    return !kI386Code.entryCount ? "none translated" : !m_has ? "translated, but not this program" : mode == Mode::Native ? "translated" : "interpreted (asked for)";
}

// The stretches with a hook in them
void I386Program::Hooks(I386 &cpu) {
    cpu.m_hooksNew = false;
    std::fill(m_hooked.begin(), m_hooked.end(), 0);
    if (!m_has) {
        return;
    }
    for (const I386::HookEntry &hook : cpu.m_hooks) {
        const uint32_t at = hook.eip - m_first;
        if (at < m_places.size() && m_places[at]) {
            m_hooked[kI386Code.entries[m_places[at] - 1].block] = 1;
        }
    }
}

void I386Program::Run(I386 &cpu, uint64_t until) {
    cpu.m_program->RunCode(cpu, until);
}

void I386Program::RunCode(I386 &c, uint64_t until) {
    if (c.m_hooksNew) {
        Hooks(c);
    }
    const bool native = m_has && mode == Mode::Native;
    I386::State &s = c.m_s;
    while (c.cycles < until) {
        if (s.nmiPending || s.shutdown || s.repCont || (s.irqLine && (s.eflags & I386::kIF) && !s.shadow)) {
            c.Step(); // (an interrupt, or the rest of a repeat already begun)
            continue;
        }
        if (s.halted) {
            c.cycles = until; // (nothing ends it before the board says so)
            break;
        }
        if (native) {
            const uint32_t number = Find(s.eip);
            if (number && Flat(s)) {
                const I386Entry &entry = kI386Code.entries[number - 1];
                if (!m_hooked[entry.block]) {
                    // (held off for one more instruction: just that one is run)
                    c.m_limit = s.shadow ? 0 : until;
                    s.shadow = 0;
                    try {
                        entry.fn(c);
                    } catch (const I386::Fault &f) {
                        c.TakeFault(f); // (as Step)
                        s.repCont = 0;
                        s.shadow = 0;
                        c.Clk(40);
                    }
                    continue;
                }
            }
        }
        interpreted++;
        if (recording) {
            missing.insert(s.eip);
        }
        c.Step();
    }
}

bool I386Program::Record(const std::string &path) const {
    std::ofstream out(path, std::ios::app);
    char line[16];
    for (const uint32_t at : missing) {
        snprintf(line, sizeof line, "%08X\n", at);
        out << line;
    }
    return static_cast<bool>(out);
}

} // namespace spelunk
