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
    if (m_covered.empty()) {
        for (size_t s = 0; s < kV25CodeCount; s++) {
            const V25Code &code = kV25Codes[s];
            if (!code.entryCount || code.size != size) {
                continue;
            }
            m_covered.resize(size);
            Set set{&code, 0, std::vector<uint8_t>(size), std::vector<uint8_t>(size), std::vector<uint32_t>(size)};
            size_t n = 0;
            for (size_t r = 0; r < code.rangeCount; r++) {
                for (uint32_t at = code.ranges[r].start; at < code.ranges[r].end; at++) {
                    m_covered[at] = set.covered[at] = 1;
                    set.expected[at] = code.bytes[n++];
                }
            }
            for (size_t e = 0; e < code.entryCount; e++) {
                set.find[code.entries[e].at] = static_cast<uint32_t>(e + 1);
            }
            m_sets.push_back(std::move(set));
        }
    }
    cpu.program = this;
    Changed();
}

void V25Program::Changed() {
    for (Set &set : m_sets) {
        set.differ = 0;
        for (size_t at = 0; at < m_size; at++) {
            set.differ += set.covered[at] && m_ram[at] != set.expected[at];
        }
    }
}

const char *V25Program::State() const {
    bool there = false;
    for (const Set &set : m_sets) {
        there = there || !set.differ;
    }
    return m_sets.empty() ? "none translated" : !there ? "translated, but not what the RAM holds" : mode == Mode::Native ? "translated, the RAM holds it" : "interpreted (asked for)";
}

void V25Program::Run(V25 &c, uint64_t until) {
    while (c.cycles < until) {
        if (c.Asleep(until)) {
            continue;
        }
        if (mode == Mode::Native && !c.m_s.tf && c.m_s.md == c.StartMode()) {
            c.Catchup();
            const uint32_t pc = ((static_cast<uint32_t>(c.Sg(V25::PS)) << 4) + c.m_s.ip) & 0xFFFFF;
            const V25Fn fn = pc >= 0x80000 && !m_sets.empty() ? Find(pc % m_size, c.m_s.ip) : nullptr;
            if (fn) {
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
                    fn(c);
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
