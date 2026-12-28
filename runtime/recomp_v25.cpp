// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// Running a V25: the loop around its translated code and the interpreter (runtime/native_v25.h). It does what V25::RunTo does with
// Step, in the same order: asleep, the timers, an interrupt, then an instruction.
#include "native_v25.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>

namespace spelunk {

void V25Native::NotHere(V25 &c, unsigned routine) {
    fprintf(stderr, "translated V25 routine %04X entered at %04X, where it has nothing\n", routine, c.m_s.ip);
    abort();
}

void V25Program::Attach(V25 &cpu, const uint8_t *ram, size_t size) {
    m_ram = ram;
    m_size = size;
    if (kV25Code.entryCount && kV25Code.size == size && m_covered.empty()) {
        m_covered.assign(size, 0);
        m_expected.assign(size, 0);
        size_t n = 0;
        for (size_t r = 0; r < kV25Code.rangeCount; r++) {
            for (uint32_t at = kV25Code.ranges[r].start; at < kV25Code.ranges[r].end; at++) {
                m_covered[at] = 1;
                m_expected[at] = kV25Code.bytes[n++];
            }
        }
        m_find.assign(size, 0);
        for (size_t e = 0; e < kV25Code.entryCount; e++) {
            m_find[kV25Code.entries[e].at] = static_cast<uint32_t>(e + 1);
        }
    }
    cpu.program = this;
    Changed();
}

void V25Program::Changed() {
    m_differ = m_covered.empty() ? 1 : 0;
    for (size_t at = 0; at < m_covered.size(); at++) {
        m_differ += m_covered[at] && m_ram[at] != m_expected[at];
    }
}

const char *V25Program::State() const {
    return !kV25Code.entryCount ? "none translated" : m_differ ? "translated, but not what the RAM holds" : mode == Mode::Native ? "translated, the RAM holds it" : "interpreted (asked for)";
}

void V25Program::Run(V25 &c, uint64_t until) {
    while (c.cycles < until) {
        if (c.Asleep(until)) {
            continue;
        }
        if (mode == Mode::Native && !m_differ && !c.m_s.tf && c.m_s.md == c.StartMode()) {
            c.Catchup();
            const uint32_t pc = ((static_cast<uint32_t>(c.Sg(V25::PS)) << 4) + c.m_s.ip) & 0xFFFFF;
            const uint32_t found = pc >= 0x80000 ? m_find[pc % m_size] : 0;
            if (found && kV25Code.entries[found - 1].ip == c.m_s.ip) {
                uint32_t source;
                unsigned priority, vector;
                const bool asked = !c.m_s.shadow && ((c.m_s.request & c.m_s.unmasked & V25::kNmi) || (c.m_s.ie && c.Acceptable(source, priority, vector)));
                if (!asked) {
                    const uint64_t from = c.cycles;
                    if (c.m_s.shadow) {
                        // (one instruction, then the interrupts are looked at again)
                        c.m_s.shadow--;
                        c.m_budget = c.cycles + 1;
                    } else {
                        c.m_budget = std::min(until, c.NextEvent());
                    }
                    kV25Code.entries[found - 1].fn(c);
                    nativeCycles += c.cycles - from;
                    continue;
                }
            }
        }
        const uint64_t from = c.cycles;
        c.Catchup();
        if (c.TakeInterrupt()) {
            continue; // (the chip's own work: neither's)
        }
        if (recording) {
            const uint32_t pc = (static_cast<uint32_t>(c.Sg(V25::PS)) << 4) + c.m_s.ip;
            uint64_t bytes = 0;
            for (unsigned n = 0; n < 8; n++) {
                bytes = bytes << 8 | m_ram[(pc + n) % m_size];
            }
            missing.emplace(static_cast<uint32_t>(c.Sg(V25::PS)) << 16 | c.m_s.ip, bytes);
        }
        c.Step();
        interpretedCycles += c.cycles - from;
    }
}

bool V25Program::Record(const std::string &path) const {
    std::ofstream out(path, std::ios::app);
    char line[40];
    for (const auto &[at, bytes] : missing) {
        snprintf(line, sizeof line, "%04X:%04X %016llX\n", static_cast<unsigned>(at >> 16), static_cast<unsigned>(at & 0xFFFF), static_cast<unsigned long long>(bytes));
        out << line;
    }
    return static_cast<bool>(out);
}

} // namespace spelunk
