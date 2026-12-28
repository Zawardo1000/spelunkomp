// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// What a 386's translated code is written in terms of (tools/i386/recompi386.py writes the code), and the table that says where it
// is.
//
// An instruction is decoded when the code is made: its operands and its clocks are constants. What it does is the interpreter's
// own (machine/i386_core.h, and for the longer ones the same functions of machine/i386_ops.cpp).
//
// The code is made for a program as these games run theirs: protected mode, and flat, the four usual segments from 0 on, over
// 4 MB at least (Seibu's SPI games' are 4 MB: the RAM and the program). Then an address is an offset. An access past a segment's end,
// which the chip refuses with a fault, is simply made here: a program that did it would not get far on the board either
// (tools/checki386.sh would show it). With any other segments the interpreter runs.
//
// Every instruction is a place the code can be entered at and left from: the time is looked at after each, as the interpreter
// does, so a slice ends and an interrupt comes at the same instruction. The code is entered from a loop
// (runtime/recomp_i386.cpp) that takes the interrupts and gives the interpreter what has no translation.
#pragma once

#include "../machine/i386_core.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <set>
#include <string>
#include <vector>

namespace spelunk {

using I386Fn = void (*)(I386 &);

struct I386Entry {
    uint32_t at;    // the instruction's address
    uint32_t block; // the stretch it is in: hooks are looked for at the start of each
    I386Fn fn;
};
// A stretch of the program that the program itself copies to RAM and runs there: code made for where it runs, good only while the RAM
// holds that stretch
struct I386Copy {
    uint32_t at, from, size; // (its address in RAM; where in the program it is from)
};
struct I386Code {
    const I386Entry *entries; // (in order of address)
    size_t entryCount;
    uint32_t blockCount;
    uint32_t crc, size; // of the program it was made from: it runs only for that one
    const I386Copy *copies;
    size_t copyCount;
};
// The translated code of a board's 386 (generated; empty where there is none)
extern const I386Code kI386Code;

class I386Program {
public:
    // From now on `cpu` runs on the translated code, if it was made from this program. (`size`: what of the program is the same for
    // every player; a byte a setting changes is left out; `ram`: the board's, from address 0)
    void Attach(I386 &cpu, const uint8_t *program, size_t size, const uint8_t *ram = nullptr, size_t ramSize = 0);
    enum class Mode { Interpreter, Native };
    Mode mode = Mode::Native;
    bool Has() const { // (there is translated code, and it is this program's)
        return m_has;
    }
    const char *State() const;
    // For the tools: the instructions the interpreter ran (all of them, in its mode), and where they were
    uint64_t interpreted = 0;
    bool recording = false;
    std::set<uint32_t> missing;
    // ... added to a file of such places, one a line, in hex (tools/translatei386.sh)
    bool Record(const std::string &path) const;

private:
    bool m_has = false;
    std::vector<uint32_t> m_places; // (by address from the first entry's on: the entry's number + 1, 0 none)
    uint32_t m_first = 0;
    struct Copy {
        uint32_t at = 0;
        std::vector<uint32_t> places; // (as m_places, by address from `at` on)
        const uint8_t *ram = nullptr, *program = nullptr;
    };
    std::vector<Copy> m_copies;
    // The number + 1 of the entry at an address, 0 if there is none, or the RAM does not hold what the code was made from. (Looked at
    // as the code is entered: a copy that writes over itself as it runs would not be seen. None does)
    uint32_t Find(uint32_t eip) const {
        const uint32_t at = eip - m_first;
        if (at < m_places.size()) {
            return m_places[at];
        }
        for (const Copy &copy : m_copies) {
            if (eip - copy.at < copy.places.size()) {
                return memcmp(copy.ram, copy.program, copy.places.size()) ? 0 : copy.places[eip - copy.at];
            }
        }
        return 0;
    }
    std::vector<uint8_t> m_hooked;  // by block
    void Hooks(I386 &cpu);
    static void Run(I386 &cpu, uint64_t until);
    void RunCode(I386 &cpu, uint64_t until);
    friend bool I386Hooked(const I386 &cpu, uint32_t block);
};
inline bool I386Hooked(const I386 &cpu, uint32_t block) {
    return cpu.m_program->m_hooked[block] != 0;
}

namespace i386native {
    [[noreturn]] void NotHere(I386 &c, uint32_t routine);

    template <unsigned kSize>
    inline uint32_t Rd(I386 &c, uint32_t a) {
        return kSize == 1 ? c.m_bus.Read8(a) : kSize == 2 ? c.m_bus.Read16(a) : c.m_bus.Read32(a);
    }
    template <unsigned kSize>
    inline void Wr(I386 &c, uint32_t a, uint32_t v) {
        if (kSize == 1) {
            c.m_bus.Write8(a, static_cast<uint8_t>(v));
        } else if (kSize == 2) {
            c.m_bus.Write16(a, static_cast<uint16_t>(v));
        } else {
            c.m_bus.Write32(a, v);
        }
    }
    template <unsigned kSize>
    inline void Push(I386 &c, uint32_t v) {
        const uint32_t sp = c.m_s.r[I386::ESP] - kSize;
        Wr<kSize>(c, sp, v);
        c.m_s.r[I386::ESP] = sp;
    }
    template <unsigned kSize>
    inline uint32_t Pop(I386 &c) {
        const uint32_t v = Rd<kSize>(c, c.m_s.r[I386::ESP]);
        c.m_s.r[I386::ESP] += kSize;
        return v;
    }
    // For what can fault or is long: the interpreter's own piece, set as I386::Step and Execute have it when it is called. `next`:
    // the instruction after, which is where the bytes of this one have been read to
    inline void Shared(I386 &c, uint32_t at, uint32_t next, bool op32, bool addr32) {
        for (int r = 0; r < 8; r++) {
            c.m_savedR[r] = c.m_s.r[r];
        }
        c.m_savedFlags = c.m_s.eflags;
        c.m_startEip = at;
        c.m_s.eip = next;
        c.m_op32 = op32;
        c.m_addr32 = addr32;
        c.m_segOverride = -1;
        c.m_rep = 0;
        c.m_lock = false;
    }
    // ... and the ModR/M operand, a register or an address
    inline void Operand(I386 &c, uint8_t modrm, uint32_t address) {
        c.m_modrm = modrm;
        c.m_rmIsReg = modrm >= 0xC0;
        c.m_eaOff = address;
        c.m_eaSeg = I386::DS;
    }
    // A string instruction. True: a repeat was left part of the way, for the time is up
    bool String(I386 &c, uint8_t opcode, uint32_t at, uint32_t next, bool op32, bool addr32, int rep, int seg);
    // BSF and BSR
    uint32_t Scan(I386 &c, bool reverse, uint32_t v, uint32_t old, unsigned size);
} // namespace i386native

} // namespace spelunk

// A stretch's start: a hook in it leaves the whole of it to the interpreter, which looks for hooks
#define IBLOCK(number, address)                                                                                        \
    if (c.m_hookBits && spelunk::I386Hooked(c, number)) [[unlikely]] {                                                 \
        c.m_s.eip = address;                                                                                           \
        return;                                                                                                        \
    }
#define ILEAVE(address)                                                                                                \
    do {                                                                                                               \
        c.m_s.eip = address;                                                                                           \
        return;                                                                                                        \
    } while (0)
// After each instruction: the time, as the interpreter's loop looks at it
#define INEXT(address)                                                                                                 \
    if (c.cycles >= c.m_limit) {                                                                                       \
        c.m_s.eip = address;                                                                                           \
        return;                                                                                                        \
    }
#define IGOTO(label, address)                                                                                          \
    do {                                                                                                               \
        INEXT(address)                                                                                                 \
        goto label;                                                                                                    \
    } while (0)
