// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// What memory costs the SH-2 of Psikyo's boards: the board's slowdown (docs/PSIKYOSH.md). The SH7604 runs its
// instructions out of a 4 KB cache that holds code and data; what it does not hold comes from the program ROM (a slow
// 32-bit bus), the main RAM (fast-page DRAM) or the board's chips (16 and 8 bits wide), and the CPU waits. How long is
// set by the game itself, which programs the bus state controller for its board as it starts.
//
// The rules are the SH7604 hardware manual's (Hitachi ADE-602-085: the bus state controller, section 7; the cache,
// section 8), and the pipeline's are from the author's other SH-2 ports, where they were fitted to jotego's SH7604
// model (jtcores, GPL-3.0-or-later; no code of it is here):
// - The pipeline is in order and stops whole while its memory waits. Fetches are of a long (two instructions), asked
//   for two instructions ahead (just after a jump: one); data accesses are a cycle after their instruction starts. A
//   cycle is lost when the instruction before accessed memory and this one's fetch falls due with it, or when the one
//   before loaded a register this one reads.
// - The cache: 64 entries of 4 ways of 16 bytes. A hit is a cycle; a read miss fills the line, and the pipeline waits
//   for all of it. Writes go through to the bus.
// - The bus does one thing at a time. An ordinary access is 2 states and its area's waits for each piece of the area's
//   width. Main RAM as DRAM: precharge, RAS, then the CAS cycles; a line is filled in page mode. A read holds the
//   pipeline to its end, a write only until its bus cycle begins (the controller's one write buffer). Idle cycles go
//   between a read and an access to another area or a write. Refresh takes the bus at its interval.
//
// Not modelled: the board's own WAIT (its chips' answer times past the programmed waits), and DMA (no game here uses it).
// There has been no board to measure against: docs/PSIKYOSH.md.
//
// It is called where the SH-3's is (bus_timing.h): at each data access and each branch taken, by the interpreter and by
// translated code alike, and walks the code run since the last event. All it keeps is plain data, in save states.
#pragma once

#include <algorithm>
#include <cstdint>

namespace spelunk {

struct Sh2Timing {
    // The bus state controller's and the cache's registers, as the game sets them (the values at power-on)
    uint16_t bcr1 = 0x03F0, bcr2 = 0x00FC, wcr = 0xAAFF, mcr = 0, rtcsr = 0, rtcor = 0;
    uint8_t ccr = 0;
    uint8_t lru[64] = {};
    uint32_t tags[64][4] = {}; // (address bits 28-10, and bit 31: valid)
    // Times, in the CPU's cycles
    int64_t cacheFree = 0, busFree = 0; // when each is done with what it was given
    int64_t next = 0;                   // when the instruction at `from` can start
    int64_t ma = 0;                     // when the instruction's next data access is
    uint32_t from = 0;                  // the first instruction not yet walked
    uint32_t lastFetch = kNowhere;      // the instruction last begun (to tell a jump from the next one)
    int8_t loaded = -1;                 // the register the instruction before loaded
    uint8_t memoryBefore = 0;           // the instruction before accessed memory
    uint8_t readWaited = 0;             // ... a read that waited (the fetch was made while it did)
    int8_t readArea = -1;               // the bus's last access was a read, of this area

    static constexpr uint32_t kNowhere = 0xFFFFFFFFu;
    static constexpr uint8_t kCacheOn = 0x01, kNoFetches = 0x02, kNoData = 0x04, kTwoWays = 0x08, kPurge = 0x10;

    // --- what an instruction reads, loads, and whether it uses memory (or the multiplier's registers) ---
    struct Op {
        uint32_t reads = 0; // (a mask, bit 16 PR)
        int8_t loads = -1;
        bool memory = false, shortBranch = false; // (bra and bsr: no fetch clash)
        uint8_t cycles = 1;                       // its own (SH3::s_cycles)
    };
    static Op table[0x10000];
    static void MakeTable(const uint8_t *cycles);

    void SetCcr(uint8_t v) {
        if (v & kPurge) {
            for (auto &entry : tags) {
                std::fill(entry, entry + 4, 0u);
            }
            std::fill(lru, lru + 64, uint8_t(0));
        }
        ccr = static_cast<uint8_t>(v & ~kPurge);
    }

    // (For SH3::LoopTurn, the games' waits: lines brought into the cache, and the bus's last accesses: when
    // each could begin before the refresh had its say, and whether the refresh met it. Not state: of the one board that runs)
    static inline uint32_t fills = 0, began = 0;
    static inline int64_t beganAt[8] = {};
    static inline bool beganMet[8] = {};
    int64_t RefreshInterval() const { // (0: none)
        static constexpr uint16_t kClock[8] = {0, 4, 16, 64, 256, 1024, 2048, 4096};
        return (mcr & 0x0C) == 0x08 && (rtcsr & 0x38) ? static_cast<int64_t>(kClock[(rtcsr >> 3) & 7]) * std::max<int64_t>(rtcor, 16) : 0;
    }
    int64_t RefreshLength() const {
        return 4 + (mcr >> 15 & 1) + (mcr >> 11 & 3);
    }

    // --- the bus ---
    static unsigned Area(uint32_t a) {
        return (a >> 25) & 3;
    }
    bool Dram(unsigned area) const {
        return area == 3 && (bcr1 & 7) == 2;
    }
    unsigned Width(unsigned area) const { // (bytes)
        if (area == 0) {
            return 4; // (the mode pins: the program is two 16-bit EPROMs side by side)
        }
        const unsigned size = (bcr2 >> (area * 2)) & 3;
        return size == 1 ? 1 : size == 2 ? 2 : 4;
    }
    // The access of `pieces` long words (4: a line's fill) or of `bytes` asked for at `asked`: when it begins; `takes`:
    // the states from there to its end
    int64_t Begin(uint32_t a, unsigned bytes, unsigned longs, bool write, int64_t asked, int64_t &takes) {
        const unsigned area = Area(a), waits = (wcr >> (area * 2)) & 3;
        int64_t at = std::max(asked, busFree);
        if (Dram(area)) {
            // (Tp, Tpw, Tr, Trw, then Tc1, the waits and Tc2 for each piece; Tp overlaps the end of an access before)
            const unsigned width = mcr & 0x40 ? 4 : 2, pieces = longs > 1 ? longs * 4 / width : bytes > width ? bytes / width : 1;
            const unsigned row = 2 + (mcr >> 15 & 1) + (mcr >> 14 & 1), column = 2 + waits;
            takes = mcr & 0x400 ? row + pieces * column : pieces * (row + column) - (pieces - 1);
            if (asked < busFree) {
                at = std::max(asked, busFree - 1);
            }
        } else {
            const unsigned width = Width(area), pieces = (longs > 1 ? longs * 4 : std::max(bytes, width)) / width;
            // (the long wait: area 0's AnLW, area 1's, or areas 2 and 3's AHLW)
            const unsigned shift = area == 0 ? 4 : area == 1 ? 6 : 8;
            takes = pieces * (2 + (waits < 3 ? waits : 3 + ((bcr1 >> shift) & 3)));
        }
        if (readArea >= 0 && (write || static_cast<unsigned>(readArea) != area)) {
            at = std::max<int64_t>(at, busFree + std::max<int64_t>((wcr >> (8 + readArea * 2)) & 3, write));
            // (a write just after a read: one idle cycle at the least)
        }
        const unsigned slot = began++ & 7;
        beganAt[slot] = at;
        beganMet[slot] = false;
        // The refresh: the bus taken at each interval (the count on from power-on), for its precharge, RAS and end
        if ((mcr & 0x0C) == 0x08 && (rtcsr & 0x38)) {
            static constexpr uint16_t kClock[8] = {0, 4, 16, 64, 256, 1024, 2048, 4096};
            const int64_t interval = static_cast<int64_t>(kClock[(rtcsr >> 3) & 7]) * std::max<int64_t>(rtcor, 16);
            const int64_t length = 4 + (mcr >> 15 & 1) + (mcr >> 11 & 3), into = at % interval;
            if (into < length) {
                at += length - into;
                beganMet[slot] = true;
            }
        }
        readArea = write ? int8_t(-1) : static_cast<int8_t>(area);
        busFree = at + takes;
        return at;
    }

    // --- the cache ---
    enum class Place : uint8_t { Hit, Fill, Bus, Chip };
    static uint8_t Used(int way, uint8_t bits) {
        switch (way) {
        case 0: return static_cast<uint8_t>(bits & 0x07);
        case 1: return static_cast<uint8_t>((bits & 0x19) | 0x20);
        case 2: return static_cast<uint8_t>((bits & 0x2A) | 0x14);
        default: return static_cast<uint8_t>(bits | 0x0B);
        }
    }
    static uint32_t Tag(uint32_t a) {
        return ((a >> 10) & 0x7FFFF) | 0x80000000u;
    }
    Place Look(uint32_t a, bool fetch) {
        const unsigned space = a >> 29;
        if (space >= 2) {
            return Place::Chip; // (the purge space, the cache's own arrays, the on-chip registers)
        }
        if (space == 1 || !(ccr & kCacheOn)) {
            return Place::Bus;
        }
        const unsigned entry = (a >> 4) & 63;
        const uint32_t tag = Tag(a);
        uint32_t *ways = tags[entry];
        uint8_t &bits = lru[entry];
        const bool two = (ccr & kTwoWays) != 0;
        for (int way = two ? 2 : 0; way < 4; way++) {
            if (ways[way] == tag) {
                bits = Used(way, bits);
                return Place::Hit;
            }
        }
        if (ccr & (fetch ? kNoFetches : kNoData)) {
            return Place::Bus; // (not filled; a line already there is still used)
        }
        const int way = two                      ? ((bits & 1) ? 2 : 3)
                        : (bits & 0x38) == 0x38 ? 0
                        : (bits & 0x26) == 0x06 ? 1
                        : (bits & 0x15) == 0x01 ? 2
                        : (bits & 0x0B) == 0    ? 3
                                                : 0;
        fills++;
        ways[way] = tag;
        bits = Used(way, bits);
        return Place::Fill;
    }

    // --- the pipeline ---
    // The instruction `op` at `pc`, which could start at `t`: the cycles it starts later
    uint32_t Start(uint16_t op, uint32_t pc, int64_t t) {
        int64_t stall = 0;
        const bool follows = pc == lastFetch + 2;
        lastFetch = pc;
        if ((pc & 2) == 0 || !follows) {
            const int64_t asked = std::max(follows ? t - 2 : t - 1, cacheFree);
            const uint32_t a = pc & ~3u;
            const Place place = Look(a, true);
            int64_t done = asked + 1;
            if (place == Place::Fill || place == Place::Bus) {
                int64_t takes;
                const int64_t at = Begin(a, 4, place == Place::Fill ? 4 : 1, false, asked, takes);
                done = cacheFree = at + takes;
            }
            stall = std::max<int64_t>(0, done - t);
        }
        const Op &o = table[op];
        if ((memoryBefore && !readWaited && !(pc & 2) && !o.shortBranch) || (loaded >= 0 && (o.reads >> loaded & 1))) {
            stall++;
        }
        memoryBefore = o.memory;
        loaded = o.loads;
        readWaited = 0;
        ma = t + stall + 1;
        return static_cast<uint32_t>(stall);
    }
    // The code from `from` to `insn`, which follow each other: the cycles they waited
    template <typename Code> uint32_t Walk(uint32_t insn, Code code) {
        uint32_t stalls = 0;
        if (insn - from > 0x4000) {
            from = insn; // (the port moved the CPU itself: a hook)
        }
        for (; from <= insn; from += 2) {
            const uint16_t op = code(from);
            const uint32_t stall = Start(op, from, next);
            stalls += stall;
            next += stall + table[op].cycles;
        }
        return stalls;
    }
    uint32_t Data(uint32_t a, unsigned bytes, bool write) {
        int64_t stall = 0;
        if (write) {
            const unsigned space = a >> 29;
            if (space == 2) {
                for (uint32_t &way : tags[(a >> 4) & 63]) { // (the purge space: that address's line, thrown away)
                    way = way == Tag(a) ? 0 : way;
                }
            }
            if (space >= 2) {
                ma++;
                return 0;
            }
            // (2 cycles from being asked for to the bus, at the soonest; then the pipeline goes on)
            int64_t takes;
            const int64_t at = Begin(a, bytes, 1, true, std::max(ma, cacheFree) + 2, takes);
            stall = at - ma;
            ma = at + 1;
        } else {
            const Place place = Look(a, false);
            if (place == Place::Chip) {
                ma++;
                return 0;
            }
            int64_t done = std::max(ma, cacheFree) + 1;
            if (place != Place::Hit) {
                int64_t takes;
                const int64_t at = Begin(a, bytes, place == Place::Fill ? 4 : 1, false, done - 1, takes);
                done = cacheFree = at + takes;
            }
            stall = done - (ma + 1);
            readWaited = stall > 0 || readWaited;
            ma = done;
        }
        next += stall;
        return static_cast<uint32_t>(stall);
    }

    // --- the events: each gives the cycles waited since the last ---
    // The data access the instruction at `insn` makes
    template <typename Code> uint32_t Access(uint32_t insn, uint32_t a, unsigned bytes, bool write, Code code) {
        const uint32_t stalls = insn + 2 == from ? 0 : Walk(insn, code); // (its second access: already begun)
        return stalls + Data(a, bytes, write);
    }
    // The branch at `branch` taken to `target`, it and its slot counted by `now`
    template <typename Code> uint32_t Taken(uint32_t branch, uint32_t target, uint64_t now, bool slot, Code code) {
        const uint32_t last = branch + (slot ? 2 : 0);
        const uint32_t stalls = from == last + 2 ? 0 : Walk(last, code);
        Jump(target, now + stalls);
        return stalls;
    }
    void Jump(uint32_t target, uint64_t now) {
        from = target;
        next = static_cast<int64_t>(now);
        lastFetch = kNowhere;
    }
    // An interrupt at `pc`, the next instruction: what ran before it walked (its own accesses come next, Data)
    template <typename Code> uint32_t Interrupt(uint32_t pc, uint64_t now, Code code) {
        const uint32_t stalls = pc != from && pc - from <= 0x4000 ? Walk(pc - 2, code) : 0;
        next = static_cast<int64_t>(now + stalls);
        ma = next + 1;
        memoryBefore = 0;
        loaded = -1;
        return stalls;
    }
};

} // namespace spelunk
