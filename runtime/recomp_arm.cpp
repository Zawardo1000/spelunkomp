// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// Running an ARM7: the loop around its translated code and the interpreter (runtime/native_arm.h). It does what Arm7::Run and
// RunThroughFiq do with Step, in the same order: an interrupt, an instruction, and the look at a branch backwards.
#include "native_arm.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>

namespace spelunk {

void Arm7Native::NotHere(Arm7 &c, uint32_t routine) {
    fprintf(stderr, "translated ARM routine %08X entered at %08X, where it has nothing\n", routine, c.m_next);
    abort();
}

void Arm7Program::Attach(Arm7 &cpu) {
    for (unsigned n = 0; n < 2; n++) {
        m_roms[n] = {};
        m_roms[n].base = cpu.code[n].base;
        if (kArmCode.entryCount) {
            m_roms[n].covered.assign(cpu.code[n].size, 0);
            m_roms[n].expected.assign(cpu.code[n].size, 0);
            m_roms[n].find.assign(cpu.code[n].size / 2 + 1, 0);
        }
    }
    auto where = [&](uint32_t address) -> Rom * {
        for (Rom &rom : m_roms) {
            if (address - rom.base < rom.covered.size()) {
                return &rom;
            }
        }
        return nullptr;
    };
    size_t n = 0;
    for (size_t r = 0; r < kArmCode.rangeCount; r++) {
        for (uint32_t at = kArmCode.ranges[r].start; at < kArmCode.ranges[r].end; at++, n++) {
            if (Rom *rom = where(at)) {
                rom->covered[at - rom->base] = 1;
                rom->expected[at - rom->base] = kArmCode.bytes[n];
            }
        }
    }
    for (size_t e = 0; e < kArmCode.entryCount; e++) {
        const uint32_t at = kArmCode.entries[e].address & ~1u;
        if (Rom *rom = where(at)) {
            rom->find[(at - rom->base) / 2] = static_cast<uint32_t>(e + 1);
        }
    }
    cpu.program = this;
    Changed(cpu);
}

void Arm7Program::Changed(const Arm7 &cpu) {
    for (unsigned n = 0; n < 2; n++) {
        m_roms[n].differ = 0;
        for (size_t at = 0; at < m_roms[n].covered.size(); at++) {
            m_roms[n].differ += m_roms[n].covered[at] && cpu.code[n].bytes[at] != m_roms[n].expected[at];
        }
    }
}

const char *Arm7Program::State() const {
    return !kArmCode.entryCount                      ? "none translated"
           : m_roms[0].differ || m_roms[1].differ ? "translated, but not what the ROMs hold"
           : mode == Mode::Native                 ? "translated, the ROMs hold it"
                                                  : "interpreted (asked for)";
}

ArmFn Arm7Program::Find(const Arm7 &cpu) const {
    for (const Rom &rom : m_roms) {
        const uint32_t at = cpu.m_next - rom.base;
        if (at < rom.covered.size() && !rom.differ) {
            const uint32_t found = rom.find[at / 2];
            return found && kArmCode.entries[found - 1].address == (cpu.m_next | (cpu.m_thumb ? 1u : 0u)) ? kArmCode.entries[found - 1].fn : nullptr;
        }
    }
    return nullptr;
}

// An interrupt taken, or an instruction, or as many as run translated. `until`: 0 where waits are not to be counted
void Arm7Program::One(Arm7 &c, uint64_t until) {
    const uint32_t at = c.m_next;
    const uint64_t from = c.cycles;
    if (!c.TakeInterrupt()) {
        if (const ArmFn fn = mode == Mode::Native && kArmCode.entryCount ? Find(c) : nullptr) {
            const uint64_t skipped = c.skipped;
            c.m_until = until;
            fn(c);
            nativeCycles += c.cycles - from - (c.skipped - skipped);
            return;
        }
        if (recording) {
            missing.insert(at | (c.m_thumb ? 1 : 0));
        }
        c.Step();
        interpretedCycles += c.cycles - from;
    }
    if (c.m_next <= at && until) {
        c.Looped(until);
    }
}

void Arm7Program::Run(Arm7 &c, uint64_t until) {
    while (c.cycles < until) {
        c.m_budget = until;
        One(c, until);
    }
}

void Arm7Program::RunThroughFiq(Arm7 &c, uint64_t limit) {
    while (c.cycles < limit && (c.m_fiq || c.m_mode == Arm7::kFiq)) {
        // (translated code leaves for this loop whenever the line or the mode changes)
        c.m_budget = limit;
        One(c, 0);
    }
}

bool Arm7Program::Record(const std::string &path) const {
    std::ofstream out(path, std::ios::app);
    char line[24];
    for (const uint32_t at : missing) {
        snprintf(line, sizeof line, "%08X%s\n", static_cast<unsigned>(at & ~1u), at & 1 ? " T" : "");
        out << line;
    }
    return static_cast<bool>(out);
}

} // namespace spelunk
