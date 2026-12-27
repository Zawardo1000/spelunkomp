// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// Translated code for Seta's ST010, a uPD96050 DSP with a program of its own (tools/upd96050/recompdsp.py writes the code).
//
// An instruction is decoded when the code is made. What it does is the interpreter's own, told again here a piece at a time
// (third_party/upd96050.*, MAME's, BSD-3-Clause, R. Belmont and byuu: THIRD_PARTY_NOTICES.md); tests/dsp_native_test.sh runs both side
// by side. Every instruction is a place the code can be entered at and left from, and the count of them is looked at after each, as
// the interpreter does. An address in the data RAM is taken in its 2,048 words, and the stack's pointer in its 16.
#pragma once

#include "../third_party/upd96050.h"

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>

namespace spelunk {

using DspFn = void (*)(necdsp_core &d);
struct DspCode {
    const DspFn *entries; // (one for each of the 16,384 places, null where nothing is translated)
    uint32_t crc, size;   // of the program it was made from: it runs only for that one
};
// The translated code of a board's DSP (generated; empty where there is none)
extern const DspCode kDspCode;

class DspProgram {
public:
    // The program the DSP has; its code runs only if it was made from it
    void Attach(const uint8_t *program, size_t size);
    enum class Mode { Interpreter, Native };
    Mode mode = Mode::Native;
    bool Has() const {
        return m_has;
    }
    const char *State() const;
    // For the tools: the instructions run, those of them the interpreter ran, and where they were
    uint64_t instructions = 0, interpreted = 0;
    bool recording = false;
    std::set<uint32_t> missing;
    bool Record(const std::string &path) const;
    // As necdsp_core::run, on both
    void Run(necdsp_core &d, int cycles);

private:
    bool m_has = false;
};

namespace dspnative {
    [[noreturn]] void NotHere(const necdsp_core &d, uint32_t routine);

    inline uint16_t &Ram(necdsp_core &d, uint32_t a) {
        return d.dataRAM[a & 0x7FF];
    }
    inline uint16_t Rom(const necdsp_core &d) {
        const uint8_t *p = &d.m_datarom[(d.regs.rp & 0x7FF) * 2];
        return static_cast<uint16_t>(p[0] << 8 | p[1]);
    }
    inline uint16_t Reversed(uint16_t v) {
        uint16_t r = 0;
        for (int n = 0; n < 16; n++) {
            r = static_cast<uint16_t>(r << 1 | (v >> n & 1));
        }
        return r;
    }
    // The multiplier's result, after K or L is set
    inline void Product(necdsp_core &d) {
        const int32_t r = static_cast<int32_t>(d.regs.k) * d.regs.l;
        d.regs.m = static_cast<int16_t>(r >> 15);
        d.regs.n = static_cast<int16_t>(static_cast<uint32_t>(r) << 1);
    }
    inline void Status(necdsp_core &d, uint16_t v) {
        d.regs.sr = (d.regs.sr & 0x907Cu) | (v & ~0x907Cu);
    }
    // One of the 15 sums, on an accumulator and its flags. `carry`: the other accumulator's
    template <unsigned kAlu>
    inline void Alu(int16_t &accumulator, necdsp_core::Flag &flag, uint16_t p, bool carry) {
        const uint16_t q = static_cast<uint16_t>(accumulator);
        const unsigned c = carry;
        if constexpr (kAlu == 8 || kAlu == 9) {
            p = 1;
        }
        const uint16_t r = static_cast<uint16_t>(kAlu == 1    ? q | p
                                                 : kAlu == 2  ? q & p
                                                 : kAlu == 3  ? q ^ p
                                                 : kAlu == 4  ? q - p
                                                 : kAlu == 5  ? q + p
                                                 : kAlu == 6  ? q - p - c
                                                 : kAlu == 7  ? q + p + c
                                                 : kAlu == 8  ? q - 1
                                                 : kAlu == 9  ? q + 1
                                                 : kAlu == 10 ? ~q
                                                 : kAlu == 11 ? q >> 1 | (q & 0x8000)
                                                 : kAlu == 12 ? q << 1 | c
                                                 : kAlu == 13 ? q << 2 | 3
                                                 : kAlu == 14 ? q << 4 | 15
                                                              : q << 8 | q >> 8);
        flag.s0 = (r & 0x8000) != 0;
        flag.z = r == 0;
        if (!flag.ov1) {
            flag.s1 = flag.s0;
        }
        if constexpr (kAlu >= 4 && kAlu <= 9) {
            if constexpr (kAlu & 1) {
                flag.ov0 = ((q ^ r) & ~(q ^ p) & 0x8000) != 0;
                flag.c = r < q;
            } else {
                flag.ov0 = ((q ^ r) & (q ^ p) & 0x8000) != 0;
                flag.c = r > q;
            }
            flag.ov1 = (flag.ov0 && flag.ov1) ? flag.s1 == flag.s0 : (flag.ov0 || flag.ov1);
        } else {
            flag.c = kAlu == 11 ? q & 1 : kAlu == 12 ? q >> 15 : 0;
            flag.ov0 = flag.ov1 = false;
        }
        accumulator = static_cast<int16_t>(r);
    }
    inline void Call(necdsp_core &d, uint16_t back) {
        d.regs.stack[d.regs.sp & 15] = back;
        d.regs.sp = (d.regs.sp + 1) & 15;
    }
    inline uint16_t Return(necdsp_core &d) {
        d.regs.sp = (d.regs.sp - 1) & 15;
        return d.regs.stack[d.regs.sp];
    }
} // namespace dspnative

} // namespace spelunk

// After each instruction: the count of them
#define DNEXT(address)                                                                                                 \
    if (--d.m_icount <= 0) {                                                                                           \
        d.regs.pc = address;                                                                                           \
        return;                                                                                                        \
    }
#define DLEAVE(address)                                                                                                \
    do {                                                                                                               \
        --d.m_icount;                                                                                                  \
        d.regs.pc = address;                                                                                           \
        return;                                                                                                        \
    } while (0)
#define DGOTO(label, address)                                                                                          \
    do {                                                                                                               \
        DNEXT(address)                                                                                                 \
        goto label;                                                                                                    \
    } while (0)
