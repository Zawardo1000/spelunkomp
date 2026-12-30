// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// What a V30's translated code is written in terms of (tools/v30/recompv30.py writes the code), and the tables that say
// where it is.
//
// An instruction is decoded when the code is made: its operands, and its clocks (machine/v30_times.h's), are constants. What
// it does and how the queue and the bus pass the time are the interpreter's own pieces (machine/v30_core.h), so the bytes
// are taken, the reads and writes made and the next instruction begun on the clocks the interpreter has them on.
//
// Every instruction is a place the code can be entered at and left from: the time is looked at after each, as the interpreter
// does, so two CPUs in step and an interrupt land on the same instruction. The code is entered from a loop
// (runtime/recomp_v30.cpp) that takes the interrupts, goes on with a repeat stopped part of the way, and gives the
// interpreter what has no translation: code no run has reached yet, code in RAM, a few rare instructions, and the
// stretch around a game's hook.
#pragma once

#include "../machine/v30_core.h"

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace spelunk {

using V30Fn = void (*)(V30 &);

struct V30Entry {
    uint32_t at;    // the instruction's address (20 bits), and the bank above it
    uint16_t ps;    // the segment it was reached in (the same place under another one is other code: IP is not the same)
    uint32_t block; // the stretch it is in: hooks are looked for at the start of each
    V30Fn fn;
};
struct V30Code {
    const V30Entry *entries;
    size_t entryCount;
    uint32_t blockCount;
    uint32_t crc, size; // of the program it was made from: it runs only for that one
};
// The translated code of a board's V30s, in order (generated; empty where there is none)
extern const V30Code kV30Code[2];

class V30Program {
public:
    // From now on `cpu` runs on the translated code of the board's V30 number `which`, if it was made from this program
    void Attach(V30 &cpu, unsigned which, const uint8_t *program, size_t size);
    enum class Mode { Interpreter, Native };
    Mode mode = Mode::Native;
    bool Has() const { // (there is translated code, and it is this program's)
        return m_has;
    }
    const char *State() const;
    // For the tools: the instructions the interpreter ran (all of them, in its mode), and where they were
    uint64_t interpreted = 0;
    bool recording = false;
    std::set<uint64_t> missing; // (bank, PS and IP, 16 bits each)
    // ... added to a file of such places, one a line: "<which> BANK:PS:IP" in hex (tools/translatev30.sh)
    bool Record(const std::string &path) const;

private:
    unsigned m_which = 0;
    bool m_has = false, m_made = false;
    std::vector<uint32_t> m_slots; // (a hash table of the entries: the number + 1, 0 none)
    uint32_t m_mask = 0;
    std::vector<uint8_t> m_hooked; // by block
    const V30Entry *Find(const V30 &cpu) const;
    void Hooks(V30 &cpu);
    static void Run(V30 &cpu, uint64_t until);
    void RunCode(V30 &cpu, uint64_t until);
    friend bool V30Hooked(const V30 &cpu, uint32_t block);
};
inline bool V30Hooked(const V30 &cpu, uint32_t block) {
    return cpu.m_program->m_hooked[block] != 0;
}

namespace v30native {
    [[noreturn]] void NotHere(V30 &c, uint32_t routine);

    // The opcode's byte, or a prefix's; the second one of 0F; the ModR/M one; another, `gap` clocks after the last event
    inline void Op(V30 &c) {
        c.TakeByte(c.cycles);
        c.cycles = c.m_t.at + 2;
    }
    inline void Second(V30 &c) {
        c.TakeByte(c.m_t.at + 2);
    }
    inline void ModRm(V30 &c) {
        c.TakeByte(c.m_t.at + 1);
    }
    inline void Byte(V30 &c, unsigned gap, bool poll) {
        c.TakeByte(c.m_t.at + gap, poll);
    }
    // The bus cycle of a read or a write (V30::Bus with its clocks given). True: a word at an odd address, two cycles
    inline bool Bus(V30 &c, uint32_t address, bool word, unsigned gap, unsigned last) {
        const uint64_t ask = c.m_t.at + gap;
        if (last != 15) {
            c.FillQueue(ask - std::min<uint64_t>(ask, last));
        }
        const bool odd = word && (address & 1);
        c.m_t.at = c.BusAt(ask) + (odd ? 4 : 0);
        c.m_t.busFree = c.m_t.at + 4;
        return odd;
    }
    inline uint32_t Rd8(V30 &c, uint32_t base, uint16_t off, unsigned gap, unsigned last) {
        const uint32_t a = (base + off) & 0xFFFFF;
        Bus(c, a, false, gap, last);
        return c.m_bus.Read8(a);
    }
    inline void Wr8(V30 &c, uint32_t base, uint16_t off, uint32_t v, unsigned gap, unsigned last) {
        const uint32_t a = (base + off) & 0xFFFFF;
        Bus(c, a, false, gap, last);
        c.m_bus.Write8(a, static_cast<uint8_t>(v));
    }
    uint32_t RdOdd(V30 &c, uint32_t base, uint16_t off);
    void WrOdd(V30 &c, uint32_t base, uint16_t off, uint32_t v);
    inline uint32_t Rd16(V30 &c, uint32_t base, uint16_t off, unsigned gap, unsigned last) {
        const uint32_t a = (base + off) & 0xFFFFF;
        if (Bus(c, a, true, gap, last)) {
            return RdOdd(c, base, off);
        }
        return c.m_bus.Read16(a);
    }
    inline void Wr16(V30 &c, uint32_t base, uint16_t off, uint32_t v, unsigned gap, unsigned last) {
        const uint32_t a = (base + off) & 0xFFFFF;
        if (Bus(c, a, true, gap, last)) {
            WrOdd(c, base, off, v);
            return;
        }
        c.m_bus.Write16(a, static_cast<uint16_t>(v));
    }
    inline uint32_t Base(V30 &c, int seg) {
        return static_cast<uint32_t>(c.m_s.seg[seg]) << 4;
    }
    inline void Push(V30 &c, uint32_t v, unsigned gap, unsigned last) {
        c.m_s.w[V30::SP] = static_cast<uint16_t>(c.m_s.w[V30::SP] - 2);
        Wr16(c, Base(c, V30::SS), c.m_s.w[V30::SP], v, gap, last);
    }
    inline uint16_t Pop(V30 &c, unsigned gap, unsigned last) {
        const uint32_t v = Rd16(c, Base(c, V30::SS), c.m_s.w[V30::SP], gap, last);
        c.m_s.w[V30::SP] = static_cast<uint16_t>(c.m_s.w[V30::SP] + 2);
        return static_cast<uint16_t>(v);
    }
    // The instruction's end: the next one's first byte, or a jump's new place (V30::Finish, V30::Flush)
    inline void End(V30 &c, unsigned gap) {
        c.cycles = c.m_t.at + gap;
    }
    void Jump(V30 &c, uint16_t ip, unsigned gap, unsigned last);
    // INC and DEC
    template <bool kWord, bool kInc>
    inline uint32_t Step(V30 &c, uint32_t v) {
        const uint32_t r = kInc ? v + 1 : v - 1;
        c.m_s.of = v == (kWord ? (kInc ? 0x7FFFu : 0x8000u) : (kInc ? 0x7Fu : 0x80u));
        c.m_s.af = ((r ^ v ^ 1) & 0x10) != 0;
        if (kWord) {
            c.SetSzp16(r);
        } else {
            c.SetSzp8(r);
        }
        return r;
    }
    // The interpreter's own pieces for the rest of an instruction (the divisions, the strings, the interrupts, the ports):
    // set as it has them after the operands' bytes, `used` of the form's clocks gone by
    inline void Shared(V30 &c, uint16_t next, unsigned form, unsigned group, unsigned mode, unsigned used) {
        c.m_s.ip = next;
        c.m_more = 0;
        c.m_jumped = c.m_irqStop = false;
        c.m_gap = used;
        c.Form(form, group, mode);
    }
} // namespace v30native

} // namespace spelunk

// An instruction, a place the code is entered at (`c.m_s.ip` is set only as it is left)
#define VINSN(label, address)                                                                                          \
    label:                                                                                                             \
    c.m_startIp = address;
// A stretch's start: a hook in it leaves the whole of it to the interpreter, which looks for hooks
#define VBLOCK(number, address)                                                                                        \
    if (c.m_hookBits && spelunk::V30Hooked(c, number)) [[unlikely]] {                                                  \
        c.m_s.ip = address;                                                                                            \
        return;                                                                                                        \
    }
#define VLEAVE(address)                                                                                                \
    do {                                                                                                               \
        c.m_s.ip = address;                                                                                            \
        return;                                                                                                        \
    } while (0)
// After each instruction: the time, as the interpreter's loop looks at it
#define VNEXT(address)                                                                                                 \
    if (c.cycles >= c.m_limit) {                                                                                       \
        c.m_s.ip = address;                                                                                            \
        return;                                                                                                        \
    }
#define VGOTO(label, address)                                                                                          \
    do {                                                                                                               \
        VNEXT(address)                                                                                                 \
        goto label;                                                                                                    \
    } while (0)
