// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// What a V60's translated code is written in terms of (tools/v60/recompv60.py writes the code), and the table that says where it
// is.
//
// An instruction is decoded when the code is made: its operands' places and its length are constants. What the arithmetic does to
// a value and the flags is the interpreter's own, told again here for an operand at a time (third_party/v60, MAME's V60, BSD-3-Clause,
// Farfetch'd and R. Belmont: THIRD_PARTY_NOTICES.md), and tests/v60_native_test.sh runs every form of both side by side.
//
// Every instruction is a place the code can be entered at and left from: the time is looked at after each, as the interpreter
// does (8 cycles an instruction), and an interrupt after each that can bring one, so both come at the same instruction. The code is
// entered from a loop (runtime/recomp_v60.cpp) that takes the interrupts and gives the interpreter what has no translation.
#pragma once

#include "../machine/ssv.h"
#include "../third_party/v60/v60_core.h"

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <type_traits>
#include <vector>

namespace spelunk {

using V60Fn = void (*)(v60_core &c, const uint8_t *hooked);

struct V60Entry {
    uint32_t at;    // the instruction's address, all 32 bits (the board has 24 of them)
    uint32_t block; // the stretch it is in: hooks are looked for at the start of each
    V60Fn fn;
};
struct V60Code {
    const V60Entry *entries; // (in order of the address's low 24 bits, one for each)
    size_t entryCount;
    uint32_t blockCount;
    uint32_t crc, size; // of the program it was made from: it runs only for that one
};
// The translated code of a board's V60 (generated; empty where there is none)
extern const V60Code kV60Code;

class V60Program {
public:
    // From now on `cpu` runs on the translated code, if it was made from this program
    void Attach(V60 &cpu, const uint8_t *program, size_t size);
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
    // ... added to a file of such places, one a line, in hex (tools/translatev60.sh)
    bool Record(const std::string &path) const;
    // As V60::Run, on both
    void Run(V60 &cpu, int cycles);
    // (the V60's hooks have changed)
    bool hooksNew = true;

private:
    bool m_has = false;
    std::vector<uint32_t> m_places; // (by the address's 24 bits from the first entry's on: the entry's number + 1, 0 none)
    uint32_t m_first = 0;
    std::vector<uint8_t> m_hooked;  // by block
    void Hooks(const V60 &cpu);
};

namespace v60native {
    [[noreturn]] void NotHere(const v60_core &c, uint32_t routine);

    template <class T>
    inline uint32_t Rd(v60_core &c, uint32_t a) {
        return sizeof(T) == 1 ? c.m_program->rb(a) : sizeof(T) == 2 ? c.m_program->rw(a) : c.m_program->rd(a);
    }
    template <class T>
    inline void Wr(v60_core &c, uint32_t a, T v) {
        if constexpr (sizeof(T) == 1) {
            c.m_program->wb(a, v);
        } else if constexpr (sizeof(T) == 2) {
            c.m_program->ww(a, v);
        } else {
            c.m_program->wd(a, v);
        }
    }
    // A register's low part set, the rest left
    template <class T>
    inline void Reg(uint32_t &r, T v) {
        if constexpr (sizeof(T) == 4) {
            r = v;
        } else {
            r = (r & ~static_cast<uint32_t>(static_cast<T>(~T{0}))) | v;
        }
    }
    inline void Push(v60_core &c, uint32_t v) {
        c.m_reg[31] -= 4;
        Wr<uint32_t>(c, c.m_reg[31], v);
    }
    inline uint32_t Pop(v60_core &c) {
        const uint32_t v = Rd<uint32_t>(c, c.m_reg[31]);
        c.m_reg[31] += 4;
        return v;
    }
    // An interrupt waiting that would be taken now (v60_core::v60_try_irq)
    inline bool Irq(const v60_core &c) {
        return c.m_irq_line != CLEAR_LINE && (c.m_reg[33] & 1u << 18);
    }

    template <class T>
    constexpr unsigned kBits = sizeof(T) * 8;
    template <class T>
    constexpr uint32_t kSign = 1u << (kBits<T> - 1);

    template <class T>
    inline void Sz(v60_core &c, T v) {
        c.m_flags.Z = v == 0;
        c.m_flags.S = (v & kSign<T>) != 0;
    }
    // (the branches and what else asks for the signed conditions leave the flags as 0 or 1)
    inline void Normal(v60_core &c) {
        c.m_flags.S = c.m_flags.S ? 1 : 0;
        c.m_flags.OV = c.m_flags.OV ? 1 : 0;
        c.m_flags.Z = c.m_flags.Z ? 1 : 0;
        c.m_flags.CY = c.m_flags.CY ? 1 : 0;
    }
    template <class T>
    inline T Add(v60_core &c, T d, T s) {
        const uint64_t r = static_cast<uint64_t>(d) + s;
        c.m_flags.CY = r >> kBits<T> & 1;
        c.m_flags.OV = ((r ^ s) & (r ^ d) & kSign<T>) != 0;
        Sz<T>(c, static_cast<T>(r));
        return static_cast<T>(r);
    }
    template <class T>
    inline T Sub(v60_core &c, T d, T s) {
        const uint64_t r = static_cast<uint64_t>(d) - s;
        c.m_flags.CY = r >> kBits<T> & 1;
        c.m_flags.OV = ((d ^ s) & (d ^ r) & kSign<T>) != 0;
        Sz<T>(c, static_cast<T>(r));
        return static_cast<T>(r);
    }
    template <class T>
    inline T Addc(v60_core &c, T d, T s) {
        return Add<T>(c, d, static_cast<T>(s + (c.m_flags.CY ? 1 : 0)));
    }
    template <class T>
    inline T Subc(v60_core &c, T d, T s) {
        return Sub<T>(c, d, static_cast<T>(s + (c.m_flags.CY ? 1 : 0)));
    }
    template <class T>
    inline T Logic(v60_core &c, T v) {
        c.m_flags.OV = 0;
        Sz<T>(c, v);
        return v;
    }
    template <class T>
    inline T And(v60_core &c, T d, T s) {
        return Logic<T>(c, d & s);
    }
    template <class T>
    inline T Or(v60_core &c, T d, T s) {
        return Logic<T>(c, d | s);
    }
    template <class T>
    inline T Xor(v60_core &c, T d, T s) {
        return Logic<T>(c, d ^ s);
    }
    template <class T>
    inline T Not(v60_core &c, T s) {
        return Logic<T>(c, static_cast<T>(~s));
    }
    template <class T>
    inline T Neg(v60_core &c, T s) {
        const T v = Sub<T>(c, 0, s);
        c.m_flags.CY = v ? 1 : 0;
        return v;
    }
    template <class T>
    inline void Test(v60_core &c, T v) {
        Sz<T>(c, v);
        c.m_flags.CY = c.m_flags.OV = 0;
    }
    template <class T>
    inline T Mul(v60_core &c, T d, T s) {
        using S = std::make_signed_t<T>;
        const int64_t wide = static_cast<int64_t>(static_cast<S>(d)) * static_cast<S>(s);
        // (the byte and half products are kept in 32 bits)
        const uint64_t r = sizeof(T) == 4 ? static_cast<uint64_t>(wide) : static_cast<uint32_t>(wide);
        c.m_flags.OV = r >> kBits<T> != 0;
        Sz<T>(c, static_cast<T>(r));
        return static_cast<T>(r);
    }
    template <class T>
    inline T Mulu(v60_core &c, T d, T s) {
        const uint64_t r = static_cast<uint64_t>(d) * s;
        c.m_flags.OV = r >> kBits<T> != 0;
        Sz<T>(c, static_cast<T>(r));
        return static_cast<T>(r);
    }
    template <class T>
    inline T Div(v60_core &c, T d, T s) {
        using S = std::make_signed_t<T>;
        const bool over = d == static_cast<T>(kSign<T>) && s == static_cast<T>(~T{0});
        if (s && !over) {
            d = static_cast<T>(static_cast<S>(d) / static_cast<S>(s));
        }
        Logic<T>(c, d);
        c.m_flags.OV = over;
        return d;
    }
    template <class T>
    inline T Divu(v60_core &c, T d, T s) {
        return Logic<T>(c, s ? static_cast<T>(d / s) : d);
    }
    template <class T>
    inline T Rem(v60_core &c, T d, T s) {
        using S = std::make_signed_t<T>;
        // (by -1: nothing left, the smallest number too)
        return Logic<T>(c, !s ? d : s == static_cast<T>(~T{0}) ? T{0} : static_cast<T>(static_cast<S>(d) % static_cast<S>(s)));
    }
    template <class T>
    inline T Remu(v60_core &c, T d, T s) {
        return Logic<T>(c, s ? static_cast<T>(d % s) : d);
    }
    // The shifts by a count of -128 to 127: a count past the word's size is taken modulo 32 (modulo 64 for the carry of a word's
    // left shift), as the interpreter's own shifts come out on the machines this is built for
    template <class T>
    inline T Shl(v60_core &c, T d, uint32_t by) {
        const int count = static_cast<int8_t>(by);
        c.m_flags.OV = 0;
        if (count > 0) {
            const uint64_t t = sizeof(T) == 4 ? static_cast<uint64_t>(d) << (count & 63) : static_cast<uint32_t>(d) << (count & 31);
            c.m_flags.CY = t >> kBits<T> & 1;
            d = static_cast<T>(static_cast<uint32_t>(d) << (count & 31));
        } else if (count == 0) {
            c.m_flags.CY = 0;
        } else {
            const uint64_t t = sizeof(T) == 4 ? static_cast<uint64_t>(d) >> ((-count - 1) & 63) : static_cast<uint32_t>(d) >> ((-count - 1) & 31);
            c.m_flags.CY = t & 1;
            d = static_cast<T>(static_cast<uint32_t>(d) >> (-count & 31));
        }
        Sz<T>(c, d);
        return d;
    }
    template <class T>
    inline T Sha(v60_core &c, T d, uint32_t by) {
        constexpr int kSize = static_cast<int>(kBits<T>);
        int count = static_cast<int8_t>(by);
        const uint32_t v = d;
        if (count == 0) {
            c.m_flags.CY = c.m_flags.OV = 0;
        } else if (count > 0) {
            uint32_t mask = count == 32 ? 0xFFFFFFFFu : (1u << (count & 31)) - 1;
            mask <<= (kSize - count) & 31;
            c.m_flags.OV = v >> (kSize - 1) & 1 ? (v & mask) != mask : (v & mask) != 0;
            c.m_flags.CY = v >> ((kSize - count) & 31) & 1;
            d = count >= kSize ? T{0} : static_cast<T>(v << count);
        } else if (count == -128) {
            // (the interpreter's count is a byte: 128 the other way is still -128, a shift by 0)
            c.m_flags.OV = 0;
            c.m_flags.CY = v >> 31 & 1;
        } else {
            count = -count;
            c.m_flags.OV = 0;
            c.m_flags.CY = v >> ((count - 1) & 31) & 1;
            d = count >= kSize ? static_cast<T>(v & kSign<T> ? ~T{0} : T{0}) : static_cast<T>(static_cast<std::make_signed_t<T>>(d) >> count);
        }
        Sz<T>(c, d);
        return d;
    }
    template <class T>
    inline T Rot(v60_core &c, T d, uint32_t by) {
        int count = static_cast<int8_t>(by);
        if (count > 0) {
            for (; count; count--) {
                d = static_cast<T>(d << 1 | d >> (kBits<T> - 1));
            }
            c.m_flags.CY = d & 1;
        } else if (count == -128) {
            // (the interpreter's count is a byte: 128 the other way is still -128, and nothing is turned)
            c.m_flags.CY = (d & kSign<T>) != 0;
        } else if (count < 0) {
            for (; count; count++) {
                d = static_cast<T>(d >> 1 | d << (kBits<T> - 1));
            }
            c.m_flags.CY = (d & kSign<T>) != 0;
        } else {
            c.m_flags.CY = 0;
        }
        return Logic<T>(c, d);
    }
    template <class T>
    inline T Rotc(v60_core &c, T d, uint32_t by) {
        int count = static_cast<int8_t>(by);
        Normal(c);
        uint8_t carry = count ? c.m_flags.CY : 0;
        for (; count > 0; count--) {
            const uint8_t in = carry;
            carry = (d & kSign<T>) != 0;
            d = static_cast<T>(d << 1 | in);
        }
        for (; count < 0 && count != -128; count++) {
            const uint8_t in = carry;
            carry = d & 1;
            d = static_cast<T>(d >> 1 | static_cast<uint32_t>(in) << (kBits<T> - 1));
        }
        c.m_flags.CY = carry;
        return Logic<T>(c, d);
    }
    inline uint32_t Bit(v60_core &c, uint32_t v, uint32_t bit) { // (TEST1 and its like; the bit's mask back)
        const uint32_t mask = 1u << (bit & 31);
        c.m_flags.CY = (v & mask) != 0;
        c.m_flags.Z = !c.m_flags.CY;
        return mask;
    }
    inline uint32_t Set1(v60_core &c, uint32_t v, uint32_t bit) {
        return v | Bit(c, v, bit);
    }
    inline uint32_t Clr1(v60_core &c, uint32_t v, uint32_t bit) {
        return v & ~Bit(c, v, bit);
    }
    inline uint32_t Not1(v60_core &c, uint32_t v, uint32_t bit) {
        return v ^ Bit(c, v, bit);
    }
    // MOVT: a value cut short, the overflow set if that lost something
    template <class T, class F>
    inline T Cut(v60_core &c, F v) {
        const T r = static_cast<T>(v);
        c.m_flags.OV = static_cast<F>(static_cast<std::make_signed_t<T>>(r)) != v;
        return r;
    }
    uint8_t SetF(v60_core &c, uint32_t condition);
    inline uint8_t ReverseBits(uint32_t v) {
        uint8_t r = 0;
        for (int n = 0; n < 8; n++) {
            r = static_cast<uint8_t>(r << 1 | (v >> n & 1));
        }
        return r;
    }
    inline uint32_t ReverseBytes(uint32_t v) {
        return v << 24 | (v & 0xFF00) << 8 | (v >> 8 & 0xFF00) | v >> 24;
    }
    // The double word products and quotients: the low (or the quotient) in `lo`, the high (or what is left) in `hi`
    void Mulx(v60_core &c, uint32_t s, uint32_t &lo, uint32_t &hi);
    void Mulux(v60_core &c, uint32_t s, uint32_t &lo, uint32_t &hi);
    void Divx(v60_core &c, uint32_t s, uint32_t &lo, uint32_t &hi);
    void Divux(v60_core &c, uint32_t s, uint32_t &lo, uint32_t &hi);
    void PushM(v60_core &c, uint32_t list);
    void PopM(v60_core &c, uint32_t list);
    // RETIU and RETIS
    void Reti(v60_core &c, uint32_t frame);
} // namespace v60native

} // namespace spelunk

// A stretch's start: a hook in it leaves the whole of it to the interpreter, which looks for hooks
#define VBLOCK(number, address)                                                                                        \
    if (hooked[number]) [[unlikely]] {                                                                                 \
        c.m_reg[32] = address;                                                                                         \
        return;                                                                                                        \
    }
#define VLEAVE(at, address)                                                                                            \
    do {                                                                                                               \
        c.m_icount -= 8;                                                                                               \
        c.m_PPC = at;                                                                                                  \
        c.m_reg[32] = address;                                                                                         \
        return;                                                                                                        \
    } while (0)
// After each instruction, 8 cycles: the time, as the interpreter's loop looks at it
#define VNEXT(at, address)                                                                                             \
    if ((c.m_icount -= 8) <= 0) {                                                                                      \
        c.m_PPC = at;                                                                                                  \
        c.m_reg[32] = address;                                                                                         \
        return;                                                                                                        \
    }
// ... and after one that writes, which can bring an interrupt
#define VNEXTW(at, address)                                                                                            \
    if ((c.m_icount -= 8) <= 0 || N::Irq(c)) {                                                                         \
        c.m_PPC = at;                                                                                                  \
        c.m_reg[32] = address;                                                                                         \
        return;                                                                                                        \
    }
#define VGOTO(label, at, address)                                                                                      \
    do {                                                                                                               \
        VNEXT(at, address)                                                                                             \
        goto label;                                                                                                    \
    } while (0)
#define VGOTOW(label, at, address)                                                                                     \
    do {                                                                                                               \
        VNEXTW(at, address)                                                                                            \
        goto label;                                                                                                    \
    } while (0)
