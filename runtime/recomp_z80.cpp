// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp; from cps2recomp: https://github.com/tmcleroy/cps2recomp
//
// Running the PGM's Z80: the loop around the sound driver's translated code and the interpreter (Z80::Run with a
// mode). It does what Z80::Step does, in the same order, so a run on translated code and one on the interpreter go
// the same way cycle for cycle (tools/checkz80.sh): interrupts are looked at where the interpreter looks, which in
// translated code can only matter after an instruction that leaves it (native_z80.h).
#include "native_z80.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <set>
#include <string>

namespace spelunk {

namespace {
    struct Tables {
        Z80Fn fn[0x10000] = {};
        uint8_t covered[0x10000] = {};
        uint8_t expected[0x10000] = {};
        explicit Tables(const Z80Code &code) {
            for (size_t n = 0; n < code.entryCount; n++) {
                fn[code.entries[n].address] = code.entries[n].fn;
            }
            size_t at = 0;
            for (size_t n = 0; n < code.rangeCount; n++) {
                for (unsigned a = code.ranges[n].start; a < code.ranges[n].end; a++) {
                    covered[a] = 1;
                    expected[a] = code.bytes[at++];
                }
            }
        }
    };
    const Tables *const *GetTables() {
        static const Tables *const tables[2] = {new Tables(kZ80Code), new Tables(kZ80Before)};
        return tables;
    }
} // namespace

bool HasZ80Code() {
    return kZ80Code.entryCount != 0;
}

void Z80CodeLooked(Z80 &z80, const uint8_t *ram) {
    const Tables *const *tables = GetTables();
    z80.codeDiffers[0] = !kZ80Code.entryCount;
    z80.codeDiffers[1] = !kZ80Before.entryCount;
    for (unsigned n = 0; n < 2; n++) {
        for (unsigned a = 0; a < 0x10000; a++) {
            z80.codeDiffers[n] += tables[n]->covered[a] && ram[a] != tables[n]->expected[a];
        }
    }
}

void Z80CodeWritten(Z80 &z80, uint16_t address, uint8_t was, uint8_t value) {
    const Tables *const *tables = GetTables();
    if (was == value) {
        return;
    }
    for (unsigned n = 0; n < 2; n++) {
        const Tables &t = *tables[n];
        if (t.covered[address]) [[unlikely]] {
            z80.codeDiffers[n] += (value != t.expected[address]);
            z80.codeDiffers[n] -= (was != t.expected[address]);
            z80.budget = 0; // (translated code running leaves after this instruction)
        }
    }
}

namespace z80native {
    void NotHere(Z80 &c, uint16_t routine) {
        fprintf(stderr, "translated sound routine %04X entered at %04X, where it has no block\n", routine, c.pc);
        abort();
    }
} // namespace z80native

void Z80::Record(uint16_t address) {
    const bool before = codeDiffers[0] && !codeDiffers[1];
    std::vector<uint16_t> &entries = before ? newBefore : newEntries;
    if (recording && !GetTables()[before]->fn[address]) {
        entries.push_back(address);
        if (entries.size() > 100000) {
            std::sort(entries.begin(), entries.end());
            entries.erase(std::unique(entries.begin(), entries.end()), entries.end());
        }
    }
}

bool Z80::WriteEntries(const char *path) const {
    std::set<std::string> lines;
    std::ifstream in(path);
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line[0] != '#') {
            lines.insert(line);
        }
    }
    char line[16];
    for (const uint16_t e : newEntries) {
        snprintf(line, sizeof line, "%04X", e);
        lines.insert(line);
    }
    for (const uint16_t e : newBefore) {
        snprintf(line, sizeof line, "B %04X", e);
        lines.insert(line);
    }
    std::ofstream out(path);
    out << "# Places the Z80's code was seen to reach in ways the translator cannot follow\n";
    for (const std::string &l : lines) {
        out << l << '\n';
    }
    return static_cast<bool>(out);
}

void Z80::Run(uint64_t until, Mode runMode) {
    if (runMode == Mode::Interpreter && !recording) {
        Run(until);
        return;
    }
    const Tables *const *tables = GetTables();
    while (cycles < until) {
        // (Step's order: the interrupt, the instruction after EI, a halt, then the instruction)
        m_cycles = 0;
        if (const unsigned taken = TakeInterrupt()) {
            cycles += taken;
            interruptCycles += taken; // (the CPU's own time to take it, with no instruction in it: the same either way)
            Record(pc);
            continue;
        }
        const bool afterEI = m_afterEI;
        m_afterEI = false;
        if (halted) {
            cycles += 4;
            continue;
        }
        if (runMode == Mode::Native && HoldsCode()) {
            if (const Z80Fn fn = tables[codeDiffers[0] ? 1 : 0]->fn[pc]) {
                const uint64_t from = cycles;
                // (after EI, one instruction: the interrupt is looked at again after it)
                budget = afterEI ? cycles + 1 : until;
                depth = 0;
                fn(*this);
                nativeCycles += cycles - from;
                if (cycles < budget) {
                    Record(pc); // (where it left to: not where time ran out, which can be any instruction)
                }
                continue;
            }
        }
        const uint64_t from = cycles;
        m_jumped = false;
        BumpRefresh();
        Execute(FetchOpcode(), 0);
        cycles += m_cycles;
        interpretedCycles += cycles - from;
        if (m_jumped) {
            Record(pc);
        }
    }
}

} // namespace spelunk
