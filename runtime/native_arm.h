// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// What an ARM7's translated code is written in terms of (tools/arm/recomparm.py writes the code), and what runs it.
//
// What an instruction does is the interpreter's own text (machine/arm7_core.h), made here with the instruction as a constant: what
// kind it is, its registers, its shift and its clocks are known as the code is compiled.
//
// The processor has two ROMs: the chip's own and the cartridge's, which it reads through a table it fills itself as it starts. So the
// code comes with the bytes it was made from, each ROM's apart, and a ROM's code runs only while it reads as those (Written).
//
// Every instruction is a place the code can be entered at. After each the time is looked at (Arm7::m_budget), as the interpreter
// looks, and a branch backwards is looked at for a loop that only waits, as there (Arm7::Looped).
#pragma once

#include "../machine/arm7_core.h"

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace spelunk {

using ArmFn = void (*)(Arm7 &);

struct ArmEntry {
    uint32_t address; // (its low bit: Thumb)
    ArmFn fn;
};
struct ArmRange {
    uint32_t start, end;
};
struct ArmCode {
    const ArmEntry *entries;
    size_t entryCount;
    const ArmRange *ranges; // (the code's, in the processor's addresses)
    size_t rangeCount;
    const uint8_t *bytes; // (each range's bytes in turn, as they were when the code was made)
};
// The translated code of a board's ARM (generated; empty where there is none)
extern const ArmCode kArmCode;

// The loop around the translated code and the interpreter, one an ARM
class Arm7Program {
public:
    enum class Mode { Interpreter, Native };
    Mode mode = Mode::Native;
    // The programs are what cpu.code says
    void Attach(Arm7 &cpu);
    // All of them may have changed
    void Changed(const Arm7 &cpu);
    // A byte of ROM `which` (of cpu.code) reads as another now
    void Written(Arm7 &cpu, unsigned which, size_t at, uint8_t was, uint8_t value) {
        const Rom &rom = m_roms[which];
        if (at >= rom.covered.size() || !rom.covered[at] || was == value) {
            return;
        }
        m_roms[which].differ += value != rom.expected[at];
        m_roms[which].differ -= was != rom.expected[at];
        cpu.m_budget = 0;
    }
    void Run(Arm7 &cpu, uint64_t until);
    void RunThroughFiq(Arm7 &cpu, uint64_t limit);
    const char *State() const;
    // (for the tools: cycles run each way, the waits counted in neither, and the places the interpreter had to run)
    uint64_t nativeCycles = 0, interpretedCycles = 0;
    bool recording = false;
    std::set<uint32_t> missing; // (the low bit: Thumb)
    bool Record(const std::string &path) const;

private:
    struct Rom {
        uint32_t base = 0, differ = 0;       // (bytes that are not the ones the code was made from)
        std::vector<uint8_t> covered, expected;
        std::vector<uint32_t> find;          // half the place in it -> an entry's number + 1
    } m_roms[2];
    ArmFn Find(const Arm7 &cpu) const;
    void One(Arm7 &cpu, uint64_t until);
};

struct Arm7Native {
    static uint32_t Next(const Arm7 &c) {
        return c.m_next;
    }
    // Whether the time is up before the next instruction
    static bool Up(const Arm7 &c) {
        return c.cycles >= c.m_budget;
    }
    static bool IsThumb(const Arm7 &c) {
        return c.m_thumb;
    }
    // (m_next is the instruction's own address as these are reached)
    ARM_INLINE static void Thumb(Arm7 &c, uint32_t at, uint32_t op) {
        c.steps++;
        c.m_next = at + 2;
        c.r[15] = at + 4;
        c.ThumbOp(op);
    }
    ARM_INLINE static void Arm(Arm7 &c, uint32_t at, uint32_t op) {
        c.steps++;
        c.m_next = at + 4;
        c.r[15] = at + 8;
        if ((op >> 28) != 14 && !c.Condition(op >> 28)) {
            c.cycles += 1;
            return;
        }
        c.Arm(op);
    }
    // An instruction at `at` that may have gone backwards
    static void Went(Arm7 &c, uint32_t at) {
        if (c.m_next <= at && c.m_until) {
            c.Looped(c.m_until);
        }
    }
    [[noreturn]] static void NotHere(Arm7 &c, uint32_t routine);
};

} // namespace spelunk

#define ARMAT(label)                                                                                                   \
    label:                                                                                                             \
    if (Arm7Native::Up(c)) {                                                                                           \
        return;                                                                                                        \
    }
// (a branch to a place known, taken: gone on with there, or left for)
#define ARMIF(at, target, label)                                                                                       \
    if (Arm7Native::Next(c) == target) {                                                                               \
        if (target <= at) {                                                                                            \
            Arm7Native::Went(c, at);                                                                                   \
        }                                                                                                              \
        goto label;                                                                                                    \
    }
// (anywhere but the next instruction: the loop around the code goes on there)
#define ARMOUT(at, next, thumb)                                                                                        \
    if (Arm7Native::Next(c) != next || Arm7Native::IsThumb(c) != thumb) {                                              \
        Arm7Native::Went(c, at);                                                                                       \
        return;                                                                                                        \
    }
