// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// Running the ST010: the loop around its translated code and the interpreter (runtime/native_dsp.h)
#include "native_dsp.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <zlib.h>

namespace spelunk {

void dspnative::NotHere(const necdsp_core &d, uint32_t routine) {
    fprintf(stderr, "translated DSP routine %04X entered at %04X, where it has nothing\n", routine, d.regs.pc);
    abort();
}

void DspProgram::Attach(const uint8_t *program, size_t size) {
    m_has = kDspCode.entries && kDspCode.size == size && kDspCode.crc == static_cast<uint32_t>(crc32(0, program, static_cast<uInt>(size)));
}

const char *DspProgram::State() const {
    return !kDspCode.entries ? "none translated" : !m_has ? "translated, but not this program" : mode == Mode::Native ? "translated" : "interpreted (asked for)";
}

void DspProgram::Run(necdsp_core &d, int cycles) {
    const bool native = m_has && mode == Mode::Native;
    d.m_icount += cycles;
    do {
        const int before = d.m_icount;
        const uint16_t pc = d.regs.pc;
        if (native && !d.m_irq_firing && pc < 0x4000 && kDspCode.entries[pc]) {
            kDspCode.entries[pc](d);
            instructions += static_cast<uint64_t>(before - d.m_icount);
            continue;
        }
        if (recording) {
            missing.insert(pc);
        }
        // (just the one)
        d.m_icount = 1;
        d.execute_run();
        d.m_icount = before - 1;
        instructions++;
        interpreted++;
    } while (d.m_icount > 0);
}

bool DspProgram::Record(const std::string &path) const {
    std::ofstream out(path, std::ios::app);
    char line[16];
    for (const uint32_t at : missing) {
        snprintf(line, sizeof line, "%04X\n", at);
        out << line;
    }
    return static_cast<bool>(out);
}

} // namespace spelunk
