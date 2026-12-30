// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// Running a V30: the loop around its translated code and the interpreter (runtime/native_v30.h). It does what V30::RunTo
// does with Step, in the same order: a repeat gone on with, a halt, the interrupt, then an instruction.
#include "native_v30.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <zlib.h>

namespace spelunk {

namespace {
    uint32_t Mix(uint32_t at, uint16_t ps) {
        const uint32_t h = (at ^ static_cast<uint32_t>(ps) << 15) * 0x9E3779B1u;
        return h ^ h >> 15;
    }
} // namespace

namespace v30native {
    void NotHere(V30 &c, uint32_t routine) {
        fprintf(stderr, "translated V30 routine %06X entered at %04X:%04X, where it has nothing\n", routine, c.m_s.seg[V30::PS], c.m_s.ip);
        abort();
    }
    // (a word at an odd address: its bytes four clocks apart, the second wrapping in its segment)
    uint32_t RdOdd(V30 &c, uint32_t base, uint16_t off) {
        c.m_t.at -= 4;
        const uint32_t low = c.m_bus.Read8((base + off) & 0xFFFFF);
        c.m_t.at += 4;
        return low | static_cast<uint32_t>(c.m_bus.Read8((base + static_cast<uint16_t>(off + 1)) & 0xFFFFF)) << 8;
    }
    void WrOdd(V30 &c, uint32_t base, uint16_t off, uint32_t v) {
        c.m_t.at -= 4;
        c.m_bus.Write8((base + off) & 0xFFFFF, static_cast<uint8_t>(v));
        c.m_t.at += 4;
        c.m_bus.Write8((base + static_cast<uint16_t>(off + 1)) & 0xFFFFF, static_cast<uint8_t>(v >> 8));
    }
    void Jump(V30 &c, uint16_t ip, unsigned gap, unsigned last) {
        const uint64_t ask = c.m_t.at + gap;
        if (last != 15) {
            c.FillQueue(ask - std::min<uint64_t>(ask, last));
        }
        const uint64_t t = std::max(ask, c.m_t.busFree);
        c.m_t.head = c.m_t.count = 0;
        c.m_t.fetch = ip;
        c.m_t.space = t - std::min<uint64_t>(t, v30::kRoom);
        c.StartFetchAt(t);
        c.cycles = t + v30::kReady;
    }
} // namespace v30native

void V30Program::Attach(V30 &cpu, unsigned which, const uint8_t *program, size_t size) {
    m_which = which;
    const V30Code &code = kV30Code[which];
    m_made = code.entryCount != 0;
    m_has = m_made && code.size == size && code.crc == static_cast<uint32_t>(crc32(0, program, static_cast<uInt>(size)));
    if (m_has && m_slots.empty()) {
        size_t slots = 1024;
        while (slots < code.entryCount * 2) {
            slots *= 2;
        }
        m_mask = static_cast<uint32_t>(slots - 1);
        m_slots.assign(slots, 0);
        for (size_t n = 0; n < code.entryCount; n++) {
            uint32_t slot = Mix(code.entries[n].at, code.entries[n].ps) & m_mask;
            while (m_slots[slot]) {
                slot = (slot + 1) & m_mask;
            }
            m_slots[slot] = static_cast<uint32_t>(n + 1);
        }
    }
    m_hooked.assign(code.blockCount + 1, 0);
    cpu.m_hooksNew = true;
    cpu.m_program = this;
    cpu.m_runner = Run;
}

const char *V30Program::State() const {
    return !m_made ? "none translated" : !m_has ? "translated, but not this program" : mode == Mode::Native ? "translated" : "interpreted (asked for)";
}

const V30Entry *V30Program::Find(const V30 &cpu) const {
    const V30Code &code = kV30Code[m_which];
    const uint16_t ps = cpu.m_s.seg[V30::PS];
    const uint32_t pc = ((static_cast<uint32_t>(ps) << 4) + cpu.m_s.ip) & 0xFFFFF;
    // (a place that is always there is under bank 0: tried second, as only a board with banks has another)
    for (uint32_t bank = cpu.m_bank;; bank = 0) {
        const uint32_t at = pc | bank << 20;
        for (uint32_t slot = Mix(at, ps) & m_mask; m_slots[slot]; slot = (slot + 1) & m_mask) {
            const V30Entry &entry = code.entries[m_slots[slot] - 1];
            if (entry.at == at && entry.ps == ps) {
                return &entry;
            }
        }
        if (!bank) {
            return nullptr;
        }
    }
}

// The stretches with a hook in them
void V30Program::Hooks(V30 &cpu) {
    cpu.m_hooksNew = false;
    std::fill(m_hooked.begin(), m_hooked.end(), 0);
    if (!m_has) {
        return;
    }
    const V30Code &code = kV30Code[m_which];
    for (const V30::HookEntry &hook : cpu.m_hooks) {
        for (size_t n = 0; n < code.entryCount; n++) {
            if ((code.entries[n].at & 0xFFFFF) == hook.pc) {
                m_hooked[code.entries[n].block] = 1;
            }
        }
    }
}

void V30Program::Run(V30 &cpu, uint64_t until) {
    cpu.m_program->RunCode(cpu, until);
}

void V30Program::RunCode(V30 &c, uint64_t until) {
    if (c.m_hooksNew) {
        Hooks(c);
    }
    const bool native = m_has && mode == Mode::Native;
    c.m_until = until;
    while (c.cycles < until) {
        if (c.m_s.repOp) {
            c.Step(); // (the rest of a repeat already begun)
            continue;
        }
        if (c.m_s.halted) {
            if (!c.m_s.irq) {
                c.Idle(until);
                break;
            }
            // (as Step: HALT ends for one that is masked too)
            c.cycles = std::max(c.cycles, c.m_s.irqAt + v30::kIrqLead + 1);
            c.m_s.halted = 0;
        }
        if (c.m_s.ie && !c.m_s.shadow && c.Asked(c.cycles)) {
            c.Step(); // (the interrupt)
            continue;
        }
        if (native && !c.m_s.tf) {
            const V30Entry *entry = Find(c);
            if (entry && !m_hooked[entry->block]) {
                c.m_s.shadow = 0;
                c.m_limit = c.m_s.irq && c.m_s.ie ? std::min(until, c.m_s.irqAt + v30::kIrqLead) : until;
                entry->fn(c);
                continue;
            }
        }
        interpreted++;
        if (recording) {
            missing.insert(static_cast<uint64_t>(c.m_bank) << 32 | static_cast<uint32_t>(c.m_s.seg[V30::PS]) << 16 | c.m_s.ip);
        }
        c.Step();
    }
    c.m_until = ~uint64_t{0};
}

bool V30Program::Record(const std::string &path) const {
    std::ofstream out(path, std::ios::app);
    char line[40];
    for (const uint64_t at : missing) {
        snprintf(line, sizeof line, "%u %X:%04X:%04X\n", m_which, static_cast<unsigned>(at >> 32), static_cast<unsigned>(at >> 16 & 0xFFFF),
                 static_cast<unsigned>(at & 0xFFFF));
        out << line;
    }
    return static_cast<bool>(out);
}

} // namespace spelunk
