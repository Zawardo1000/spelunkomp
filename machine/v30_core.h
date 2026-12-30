// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// What the V30's instructions are made of, inline: the queue and the bus's clocks, the flags and the ALU. The interpreter
// (machine/v30.cpp) and translated code (runtime/native_v30.h) both use these, so the two cannot differ in them.
#pragma once

#include "v30.h"

#include <algorithm>

namespace spelunk {

namespace v30 {
    // The bus's clocks (tools/v30test fits them: see there)
#ifndef V30_TUNE
#define V30_TUNE constexpr
#endif
    V30_TUNE int kReady = 5; // a fetch's beginning to its bytes' being ready
    V30_TUNE int kRoom = 2;  // room for a word to the fetch's beginning
    V30_TUNE int kReserve = 2; // no fetch begins later than this before a read or a write
    V30_TUNE int kIdle = 2; // a cycle's end to the next one's beginning, if that one did not follow at once
    constexpr unsigned kIrqLead = 3; // an interrupt is taken after an instruction if it was asked for this long before its end
    inline bool Parity8(uint32_t v) {
        v &= 0xFF;
        v ^= v >> 4;
        v ^= v >> 2;
        v ^= v >> 1;
        return !(v & 1);
    }
} // namespace v30

// When a cycle asked for at `ask` begins: at once after one that ends there or later, or two clocks after its end or more
inline uint64_t V30::BusAt(uint64_t ask) const {
    return ask <= m_t.busFree ? m_t.busFree : std::max(ask, m_t.busFree + v30::kIdle);
}

inline uint64_t V30::NextFetch() const {
    return BusAt(m_t.space + v30::kRoom);
}

// Every fetch that begins by `to`
inline void V30::FillQueue(uint64_t to) {
    while (m_t.count <= 4) {
        const uint64_t t = NextFetch();
        if (t > to) {
            return;
        }
        StartFetchAt(t);
    }
}

inline void V30::StartFetchAt(uint64_t t) {
    const unsigned n = m_t.fetch & 1 ? 1 : 2;
    for (unsigned i = 0; i < n; i++) {
        m_t.ready[(m_t.head + m_t.count++) & 7] = t + v30::kReady;
    }
    m_t.fetch = (m_t.fetch + n) & 0xFFFF;
    m_t.busFree = t + 4;
}

// (`poll`: a wait for a byte is in steps of two clocks)
inline void V30::TakeByte(uint64_t soonest, bool poll) {
    FillQueue(soonest);
    if (!m_t.count) {
        StartFetchAt(NextFetch());
    }
    const uint64_t ready = m_t.ready[m_t.head];
    m_t.at = std::max(soonest, ready);
    if (poll && ready > soonest && ((ready - soonest) & 1)) {
        m_t.at++;
    }
    FillQueue(m_t.at);
    m_t.head = (m_t.head + 1) & 7;
    if (m_t.count-- == 5) {
        m_t.space = m_t.at;
    }
}

inline bool V30::Asked(uint64_t at) const {
    return m_s.irq && at >= m_s.irqAt + v30::kIrqLead;
}

inline uint32_t V30::Lin(int seg, uint16_t off) const {
    if (m_segOverride >= 0 && seg != DS1) {
        seg = m_segOverride;
    }
    return ((static_cast<uint32_t>(m_s.seg[seg]) << 4) + off) & 0xFFFFF;
}

inline void V30::SetSzp8(uint32_t r) {
    m_s.sf = (r >> 7) & 1;
    m_s.zf = (r & 0xFF) == 0;
    m_s.pf = v30::Parity8(r);
}

inline void V30::SetSzp16(uint32_t r) {
    m_s.sf = (r >> 15) & 1;
    m_s.zf = (r & 0xFFFF) == 0;
    m_s.pf = v30::Parity8(r);
}

inline uint32_t V30::Alu8(int op, uint32_t d, uint32_t s) {
    uint32_t r = 0;
    switch (op) {
    case 0:
    case 2: {
        const uint32_t c = (op == 2) ? m_s.cf : 0;
        r = d + s + c;
        m_s.cf = (r >> 8) & 1;
        m_s.of = ((r ^ s) & (r ^ d) & 0x80) != 0;
        m_s.af = ((r ^ s ^ d) & 0x10) != 0;
        break;
    }
    case 3:
    case 5:
    case 7: {
        const uint32_t c = (op == 3) ? m_s.cf : 0;
        r = d - s - c;
        m_s.cf = (r >> 8) & 1;
        m_s.of = ((d ^ s) & (d ^ r) & 0x80) != 0;
        m_s.af = ((r ^ s ^ d) & 0x10) != 0;
        break;
    }
    case 1:
        r = d | s;
        m_s.cf = m_s.of = m_s.af = 0;
        break;
    case 4:
        r = d & s;
        m_s.cf = m_s.of = m_s.af = 0;
        break;
    default:
        r = d ^ s;
        m_s.cf = m_s.of = m_s.af = 0;
        break;
    }
    SetSzp8(r);
    return r & 0xFF;
}

inline uint32_t V30::Alu16(int op, uint32_t d, uint32_t s) {
    uint32_t r = 0;
    switch (op) {
    case 0:
    case 2: {
        const uint32_t c = (op == 2) ? m_s.cf : 0;
        r = d + s + c;
        m_s.cf = (r >> 16) & 1;
        m_s.of = ((r ^ s) & (r ^ d) & 0x8000) != 0;
        m_s.af = ((r ^ s ^ d) & 0x10) != 0;
        break;
    }
    case 3:
    case 5:
    case 7: {
        const uint32_t c = (op == 3) ? m_s.cf : 0;
        r = d - s - c;
        m_s.cf = (r >> 16) & 1;
        m_s.of = ((d ^ s) & (d ^ r) & 0x8000) != 0;
        m_s.af = ((r ^ s ^ d) & 0x10) != 0;
        break;
    }
    case 1:
        r = d | s;
        m_s.cf = m_s.of = m_s.af = 0;
        break;
    case 4:
        r = d & s;
        m_s.cf = m_s.of = m_s.af = 0;
        break;
    default:
        r = d ^ s;
        m_s.cf = m_s.of = m_s.af = 0;
        break;
    }
    SetSzp16(r);
    return r & 0xFFFF;
}

inline uint32_t V30::ShiftRotate(int op, uint32_t v, unsigned count, bool word) {
    const uint32_t sign = word ? 0x8000 : 0x80;
    const uint32_t mask = word ? 0xFFFF : 0xFF;
    for (unsigned i = 0; i < count; i++) {
        const uint32_t before = v;
        const uint32_t carry = m_s.cf;
        switch (op) {
        case 0:
            m_s.cf = (v & sign) != 0;
            v = (v << 1) | m_s.cf;
            break;
        case 1:
            m_s.cf = v & 1;
            v = (v >> 1) | (m_s.cf ? sign : 0);
            break;
        case 2:
            m_s.cf = (v & sign) != 0;
            v = (v << 1) | carry;
            break;
        case 3:
            m_s.cf = v & 1;
            v = (v >> 1) | (carry ? sign : 0);
            break;
        case 4:
        case 6:
            m_s.cf = (v & sign) != 0;
            v <<= 1;
            break;
        case 5:
            m_s.cf = v & 1;
            v >>= 1;
            break;
        default:
            m_s.cf = v & 1;
            v = (v >> 1) | (v & sign);
            break;
        }
        v &= mask;
        m_s.of = (op == 7) ? 0 : (((before ^ v) & sign) != 0);
    }
    if (count && op >= 4) {
        m_s.af = 0;
        if (word) {
            SetSzp16(v);
        } else {
            SetSzp8(v);
        }
    }
    return v;
}

inline bool V30::Condition(int cc) const {
    bool r = false;
    switch (cc >> 1) {
    case 0: r = m_s.of; break;
    case 1: r = m_s.cf; break;
    case 2: r = m_s.zf; break;
    case 3: r = m_s.cf || m_s.zf; break;
    case 4: r = m_s.sf; break;
    case 5: r = m_s.pf; break;
    case 6: r = m_s.sf != m_s.of; break;
    default: r = m_s.zf || (m_s.sf != m_s.of); break;
    }
    return (cc & 1) ? !r : r;
}

} // namespace spelunk
