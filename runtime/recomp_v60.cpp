// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// Running a V60: the loop around its translated code and the interpreter (runtime/native_v60.h). It does what V60::Run
// (machine/ssv.cpp) does with the interpreter alone, in the same order: the hooks, an instruction, an interrupt.
#include "native_v60.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <zlib.h>

namespace spelunk {

namespace v60native {
    void NotHere(const v60_core &c, uint32_t routine) {
        fprintf(stderr, "translated V60 routine %08X entered at %08X, where it has nothing\n", routine, c.m_reg[32]);
        abort();
    }

    uint8_t SetF(v60_core &c, uint32_t condition) {
        Normal(c);
        const auto &f = c.m_flags;
        bool v = false;
        switch (condition >> 1 & 7) {
        case 0: v = f.OV; break;
        case 1: v = f.CY; break;
        case 2: v = f.Z; break;
        case 3: v = f.CY | f.Z; break;
        case 4: v = f.S; break;
        case 5: v = true; break;
        case 6: v = f.S ^ f.OV; break;
        default: v = (f.S ^ f.OV) | f.Z; break;
        }
        return v != ((condition & 1) != 0);
    }

    namespace {
        void Product(v60_core &c, uint64_t r, uint32_t &lo, uint32_t &hi) {
            lo = static_cast<uint32_t>(r);
            hi = static_cast<uint32_t>(r >> 32);
            c.m_flags.S = hi >> 31;
            c.m_flags.Z = r == 0;
        }
        void Quotient(v60_core &c, uint64_t q, uint64_t left, uint32_t &lo, uint32_t &hi) {
            lo = static_cast<uint32_t>(q);
            hi = static_cast<uint32_t>(left);
            c.m_flags.S = lo >> 31;
            c.m_flags.Z = lo == 0;
        }
    } // namespace
    void Mulx(v60_core &c, uint32_t s, uint32_t &lo, uint32_t &hi) {
        Product(c, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(lo)) * static_cast<int32_t>(s)), lo, hi);
    }
    // (the interpreter widens the first with its sign: kept so)
    void Mulux(v60_core &c, uint32_t s, uint32_t &lo, uint32_t &hi) {
        Product(c, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(lo))) * s, lo, hi);
    }
    // (by 0: a quotient of 0 and all of it left, as an ARM processor divides)
    void Divx(v60_core &c, uint32_t s, uint32_t &lo, uint32_t &hi) {
        const uint64_t v = static_cast<uint64_t>(hi) << 32 | lo;
        const int64_t by = static_cast<int32_t>(s);
        if (by == 0) {
            Quotient(c, 0, v, lo, hi);
        } else if (by == -1) {
            Quotient(c, 0 - v, 0, lo, hi);
        } else {
            Quotient(c, static_cast<uint64_t>(static_cast<int64_t>(v) / by), static_cast<uint64_t>(static_cast<int64_t>(v) % by), lo, hi);
        }
    }
    void Divux(v60_core &c, uint32_t s, uint32_t &lo, uint32_t &hi) {
        const uint64_t v = static_cast<uint64_t>(hi) << 32 | lo;
        Quotient(c, s ? v / s : 0, s ? v % s : v, lo, hi);
    }

    void PushM(v60_core &c, uint32_t list) {
        if (list & 1u << 31) {
            c.m_reg[31] -= 4;
            Wr<uint32_t>(c, c.m_reg[31], c.v60ReadPSW());
        }
        for (int r = 30; r >= 0; r--) {
            if (list & 1u << r) {
                Push(c, c.m_reg[r]);
            }
        }
    }
    void PopM(v60_core &c, uint32_t list) {
        for (int r = 0; r < 31; r++) {
            if (list & 1u << r) {
                c.m_reg[r] = Pop(c);
            }
        }
        if (list & 1u << 31) {
            c.v60WritePSW((c.v60ReadPSW() & 0xFFFF0000u) | Rd<uint16_t>(c, c.m_reg[31]));
            c.m_reg[31] += 4;
        }
    }
    void Reti(v60_core &c, uint32_t frame) {
        c.m_reg[32] = Pop(c);
        const uint32_t psw = Pop(c);
        c.m_reg[31] += frame;
        c.v60WritePSW(psw);
    }
} // namespace v60native

void V60Program::Attach(V60 &cpu, const uint8_t *program, size_t size) {
    const V60Code &code = kV60Code;
    m_has = code.entryCount && code.size == size && code.crc == static_cast<uint32_t>(crc32(0, program, static_cast<uInt>(size)));
    if (m_has && m_places.empty()) {
        m_first = code.entries[0].at & 0xFFFFFF;
        m_places.assign((code.entries[code.entryCount - 1].at & 0xFFFFFF) - m_first + 1, 0);
        for (size_t n = 0; n < code.entryCount; n++) {
            m_places[(code.entries[n].at & 0xFFFFFF) - m_first] = static_cast<uint32_t>(n + 1);
        }
    }
    m_hooked.assign(code.blockCount + 1, 0);
    hooksNew = true;
    cpu.code = this;
}

const char *V60Program::State() const {
    return !kV60Code.entryCount ? "none translated" : !m_has ? "translated, but not this program" : mode == Mode::Native ? "translated" : "interpreted (asked for)";
}

// The stretches with a hook in them (a hook's address is the board's 24 bits)
void V60Program::Hooks(const V60 &cpu) {
    hooksNew = false;
    std::fill(m_hooked.begin(), m_hooked.end(), 0);
    if (!m_has) {
        return;
    }
    for (const V60::HookEntry &hook : cpu.m_hooks) {
        const uint32_t at = hook.pc - m_first;
        if (at < m_places.size() && m_places[at]) {
            m_hooked[kV60Code.entries[m_places[at] - 1].block] = 1;
        }
    }
}

void V60Program::Run(V60 &cpu, int cycles) {
    if (hooksNew) {
        Hooks(cpu);
    }
    const bool native = m_has && mode == Mode::Native;
    v60_core &c = *cpu.core;
    c.m_icount += cycles;
    if (c.m_irq_line != CLEAR_LINE) {
        c.v60_try_irq();
    }
    while (c.m_icount > 0) {
        const uint32_t pc = c.m_reg[32];
        if (native) {
            const uint32_t at = (pc & 0xFFFFFF) - m_first;
            const uint32_t number = at < m_places.size() ? m_places[at] : 0;
            if (number && kV60Code.entries[number - 1].at == pc && !m_hooked[kV60Code.entries[number - 1].block]) {
                const int before = c.m_icount;
                kV60Code.entries[number - 1].fn(c, m_hooked.data());
                cpu.instructions += static_cast<uint64_t>((before - c.m_icount) / 8);
                if (c.m_irq_line != CLEAR_LINE) {
                    c.v60_try_irq();
                }
                continue;
            }
        }
        if (cpu.m_hookBits >> (pc & 63) & 1) {
            cpu.RunHooks(pc & 0xFFFFFF);
            if ((c.m_reg[32] & 0xFFFFFF) != (pc & 0xFFFFFF)) {
                continue; // (moved on: the instruction there is not run)
            }
        }
        interpreted++;
        if (recording) {
            missing.insert(pc);
        }
        c.m_icount -= 8;
        c.exec1();
        cpu.instructions++;
        if (c.m_irq_line != CLEAR_LINE) {
            c.v60_try_irq();
        }
    }
}

bool V60Program::Record(const std::string &path) const {
    std::ofstream out(path, std::ios::app);
    char line[16];
    for (const uint32_t at : missing) {
        snprintf(line, sizeof line, "%08X\n", at);
        out << line;
    }
    return static_cast<bool>(out);
}

} // namespace spelunk
