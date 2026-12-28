// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// What a V25's translated code is written in terms of (tools/v25/recompv25.py writes the code), and what runs it.
//
// What an instruction does is the interpreter's own text (machine/v25_core.h), made here with the instruction's bytes as constants: its
// opcode (through the chip's table where it has one, so the translated code is of the program unscrambled), its operands and its
// clocks are known as the code is compiled.
//
// The program is not in a ROM: the 68000 copies it into the RAM it shares with the V25. So the code comes with the bytes it was made
// from, and runs only while the RAM holds exactly those (V25Program::Written); otherwise the interpreter runs what is there.
//
// Every instruction is a place the code can be entered at. After each the time is looked at (V25::m_budget), as the interpreter
// looks: so a slice ends, a timer runs out and an interrupt comes between the same two instructions. What lets an interrupt in
// (EI, POP PSW, the ends of interrupts, the interrupt controller's registers) leaves the code, for V25Program::Run to look.
#pragma once

#include "../machine/v25_core.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace spelunk {

using V25Fn = void (*)(V25 &);

struct V25Entry {
    uint32_t at; // the place in the RAM
    uint16_t ip; // the program counter it is reached with
    V25Fn fn;
};
struct V25Range {
    uint32_t start, end;
};
struct V25Code {
    const V25Entry *entries;
    size_t entryCount;
    const V25Range *ranges; // (of the RAM: the code's)
    size_t rangeCount;
    const uint8_t *bytes;   // (each range's bytes in turn, as they were when the code was made)
    uint32_t size;          // of the RAM
};
// The translated code of a board's V25 (generated; none where there is none): the game's program, and what was in the RAM before it
// (V-Five's V25 runs a short one as the board starts)
extern const V25Code kV25Codes[];
extern const size_t kV25CodeCount;

// The loop around the translated code and the interpreter, one a V25
class V25Program {
public:
    enum class Mode { Interpreter, Native };
    Mode mode = Mode::Native;
    // The V25's program is in `ram`, which the V25 has from 80000 up, again and again
    void Attach(V25 &cpu, const uint8_t *ram, size_t size);
    // All of the RAM may have changed (a reset, a state loaded)
    void Changed();
    // A byte of it did
    void Written(V25 &cpu, uint32_t at, uint8_t was, uint8_t value) {
        if (m_covered.empty() || !m_covered[at] || was == value) [[likely]] {
            return;
        }
        for (Set &set : m_sets) {
            if (set.covered[at]) {
                set.differ += value != set.expected[at];
                set.differ -= was != set.expected[at];
            }
        }
        cpu.m_budget = 0;
    }
    void Run(V25 &cpu, uint64_t until);
    const char *State() const;
    // (for the tools: clocks run each way, and the places the interpreter had to run)
    uint64_t nativeCycles = 0, interpretedCycles = 0;
    bool recording = false;
    std::map<uint32_t, uint64_t> missing; // PS << 16 | IP -> the eight bytes there as it ran (the RAM may be used for something else later)
    bool Record(const std::string &path) const;

private:
    const uint8_t *m_ram = nullptr;
    size_t m_size = 0;
    struct Set {
        const V25Code *code;
        uint32_t differ; // bytes that are not the ones the code was made from
        std::vector<uint8_t> covered, expected;
        std::vector<uint32_t> find; // the RAM's place -> an entry's number + 1
    };
    std::vector<Set> m_sets;
    std::vector<uint8_t> m_covered; // (by any of them)
    V25Fn Find(uint32_t at, uint16_t ip) const {
        for (const Set &set : m_sets) {
            if (!set.differ && set.find[at] && set.code->entries[set.find[at] - 1].ip == ip) {
                return set.code->entries[set.find[at] - 1].fn;
            }
        }
        return nullptr;
    }
};

struct V25Native {
    // The bytes of an instruction known as the code is made, the first the lowest
    struct Fetch {
        uint64_t bytes;
        V25_INLINE uint8_t F8(V25 &c) {
            const uint8_t v = static_cast<uint8_t>(bytes);
            bytes >>= 8;
            c.m_s.ip++;
            return v;
        }
        V25_INLINE uint16_t F16(V25 &c) {
            const uint8_t lo = F8(c);
            return static_cast<uint16_t>(lo | F8(c) << 8);
        }
    };
    static uint16_t Ip(const V25 &c) {
        return c.m_s.ip;
    }
    // Whether the time is up before the next instruction
    static bool Up(const V25 &c) {
        return c.cycles >= c.m_budget;
    }
    // An instruction with no prefix. OP: its opcode, 0Fxx for the ones of two bytes; `first`: its opcode's bytes are in `bytes` no
    // more, but for the second of 0Fxx
    template <int OP>
    V25_INLINE static void Do(V25 &c, uint16_t at, uint64_t bytes) {
        c.m_s.lastSync = c.cycles;
        c.m_s.prevIp = at;
        c.m_s.ip = static_cast<uint16_t>(at + 1);
        Fetch f{bytes};
        c.ExecuteOp<OP>(f, 0, 0);
    }
    // One with prefixes: `count` of them, the segment they choose or -1 (`clocks`: two for each), and what repeats it
    template <int OP>
    V25_INLINE static void Prefixed(V25 &c, uint16_t at, uint64_t bytes, unsigned count, int segment, unsigned clocks, int repeat) {
        c.m_s.lastSync = c.cycles;
        c.m_s.prevIp = c.m_startIp = at;
        c.m_irqStop = false;
        c.m_s.ip = static_cast<uint16_t>(at + count + 1);
        c.Clk(clocks);
        c.m_segOverride = segment;
        Fetch f{bytes};
        c.ExecuteOp<OP>(f, 0, repeat);
        c.m_segOverride = -1;
    }
    [[noreturn]] static void NotHere(V25 &c, unsigned routine);
};

} // namespace spelunk

// (the program counter is the instruction's own as this is reached)
#define V25AT(label)                                                                                                   \
    label:                                                                                                             \
    if (V25Native::Up(c)) {                                                                                            \
        return;                                                                                                        \
    }
#define V25IF(target, label)                                                                                           \
    if (V25Native::Ip(c) == target) {                                                                                  \
        goto label;                                                                                                    \
    }
#define V25OUT(target)                                                                                                 \
    if (V25Native::Ip(c) == target) {                                                                                  \
        return;                                                                                                        \
    }
