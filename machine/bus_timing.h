// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// What the CV1000's memory costs the SH-3: the board's slowdown (docs/SLOWDOWN.md). The SH7709S runs a five-stage
// pipeline out of one 16 KB cache that holds both code and data; whatever the cache does not hold the bus state
// controller fetches from the SDRAM, the program flash or the board's devices at their own speed, and the CPU waits.
// A busy frame of these games touches more than the cache holds, and takes longer than the screen's.
//
// The rules are the SH7709S hardware manual's (Renesas REJ09B0081: the cache, section 5; the bus state controller,
// section 10) and the SH-3 software manual's (the pipeline, section 10), with the numbers of cycles each case takes
// measured on HyperSquid3 ("HS3", ika-musume, BSD-2-Clause: a near cycle-accurate SH7709S in SystemVerilog) set up as
// the CV1000 sets its bus, and then fitted to a real board: buffi's CV1000 benchmark run on an Ibara PCB, where the
// board is slower than the manual and HS3 in a few places (each such rule says so where it is; docs/SLOWDOWN.md has
// both comparisons). Written afresh for this port by someone who had read MAME's sh7709s.cpp, which an earlier model
// here followed; none of its code is left.
//
// The port runs instructions at their plain count (one cycle each, plus the few that take more), and this model adds,
// at each data access an instruction makes and at each branch taken, what the hardware spends that the plain count
// does not:
//   - the code run since the last such event: its cache lines looked up (a line not held is fetched like data), the
//     fetches of instruction pairs that lose the cache's single port to data accesses and the multiplier, a load's
//     result used by the next instruction (a cycle), the multiplier's work waited for, and the bubble a conditional
//     branch taken leaves;
//   - the access itself: a hit costs nothing more, a miss fills its line (a dirty line it pushes out going to the
//     write-back buffer), an uncached access or a write-through write goes out to the bus, and the bus does one thing
//     at a time.
// The code between two events runs straight on (every branch taken is an event), so the path is found by walking on
// from the last event, and kept, for the loops that take it again, until the CPU or the DMA writes over that code
// (Sh3Paths). Everything else it keeps is plain data (it is part of save states and run-ahead), and it reads the
// instructions it walks from main RAM, so the interpreter and translated code, which call it at the same points, are
// charged alike.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <vector>

#define SPELUNK_TIMING_HOT __attribute__((always_inline)) inline
#define SPELUNK_TIMING_COLD __attribute__((noinline))

namespace spelunk {

struct Sh3Paths;

// A timing event of the translated code (a data access, or its last branch taken) whose path is known when the
// translations are installed: the block's event before it, or the block entered by a branch, says where the path starts.
// tools/translate.py writes `from`, `insn` and `kind`; Sh3Timing::Ready works out the rest from the block's bytes, with
// the model's own path finding. A block runs only while RAM holds its bytes, so what is worked out from them holds
struct TimingSite {
    enum : uint8_t { kAccess, kSlotAccess, kBranch, kSlotDone }; // (kSlotDone: a branch whose slot made an access)
    static constexpr uint32_t kNever = 0xFFFFFFFEu; // (`from`: a site that is not ready, so never the model's)
    uint32_t from;
    uint32_t insn;
    uint8_t kind;
    uint8_t lines = 0;  // (the code lines after the first)
    uint16_t steps = 0; // (its place in Sh3Timing::s_steps)
    // (the model's fields of these names as an access leaves them, in the model's order: written in one go)
    int8_t load = -1;   // (lastLoad)
    int8_t load2 = -1;  // (nextLoad)
    uint8_t slot = 0;   // (inSlot: the access is made, in the plain count, before its branch's cycle)
    uint8_t own = 0;    // (kSlotDone: the branch's cycles, from its slot's end to its target's decode)
};
static_assert(sizeof(TimingSite) == 16);

struct Sh3Timing {
    // --- the bus state controller's and the cache's registers, as the game sets them (the values at power-on). The
    // SDRAM's costs below are for the MCR every CV1000 game sets; WCR1's idle cycles between areas are not modelled ---
    uint16_t bcr2 = 0x3FF0, wcr1 = 0x3FF3, wcr2 = 0xFFFF, mcr = 0;
    uint32_t ccr = 0;

    // --- the cache: 256 sets of 4 ways of 16-byte lines, code and data together (manual 5.1) ---
    static constexpr uint32_t kSets = 256, kWays = 4, kLineBytes = 16;
    struct Way {
        uint32_t line; // the physical address >> 4, the set's bits included; kNoLine when empty
        uint8_t dirty;
    };
    static constexpr uint32_t kNoLine = 0xFFFFFFFFu;
    Way ways[kSets][kWays];
    // Each set's ways from the most recently used to the least (the manual's six LRU bits say the same: with all six
    // clear, after a flush, way 3 is the one replaced first)
    uint8_t order[kSets][kWays];

    // --- the bus: when it can take the next access ---
    uint64_t sdramFree = 0;   // the SDRAM engine done with what it was given (a posted write, a line fill)
    uint64_t postedDone = 0;  // a posted write's end, as another posted write sees it
    uint64_t otherFree = 0;   // when an access to another area can go out after a posted write

    // --- the pipeline ---
    uint32_t lastInsn = 0;   // the instruction that made the last data access (0: none, or a branch since)
    uint64_t lastTime = 0;   // and the cycle it was done at
    uint32_t from = 0;       // where the code run since the last access or taken branch starts (bit 0: jumped to)
    uint32_t lastFetchLine = kNoLine;
    uint64_t nextDecode = 0; // when the pipeline decodes the instruction at `from`
    uint64_t mmEnd = 0;      // the multiplier's last cycle of work (manual 10.2.4)
    int8_t lastLoad = -1;    // the register the last access loaded (-1: none)
    int8_t nextLoad = -1;
    uint8_t inSlot = 0;      // it was a delay slot's
    uint8_t own = 1;         // its instruction's own cycles
    // The cycles of the last 64 in which the cache's port was used (by a data access or an instruction pair's fetch):
    // bit i is cycle portBase + i
    uint64_t portBase = 0, portMask = 0;

    Sh3Timing() {
        Reset();
    }
    // (the paths' memo, Sh3Paths, is kept apart from this: it is not part of the state)
    void Reset() {
        bcr2 = 0x3FF0;
        wcr1 = 0x3FF3;
        wcr2 = 0xFFFF;
        mcr = 0;
        ccr = 0;
        Flush();
        sdramFree = postedDone = otherFree = 0;
        lastInsn = 0;
        lastTime = 0;
        from = 0;
        lastFetchLine = kNoLine;
        nextDecode = 0;
        mmEnd = 0;
        lastLoad = -1;
        portBase = portMask = 0;
    }
    // CCR's CF bit: every line thrown away (dirty ones are not written back), the use order back to its start
    void Flush() {
        for (uint32_t s = 0; s < kSets; s++) {
            for (uint32_t w = 0; w < kWays; w++) {
                ways[s][w] = {kNoLine, 0};
                order[s][w] = static_cast<uint8_t>(w);
            }
        }
        lastFetchLine = kNoLine;
    }

    // --- costs, in CPU cycles (the bus runs at half the CPU's clock), measured on HS3 with the CV1000's settings
    // (CAS latency 2, RAS to CAS 2, auto-precharge) ---
    static constexpr uint32_t kFillClean = 18;      // a line read in from the SDRAM, until the CPU has its word
    static constexpr uint32_t kFillDirty = 36;      // the same with a dirty line written back first (the flash)
    static constexpr uint32_t kAllocClean = 20;     // a write that misses: the line read in, then written
    static constexpr uint32_t kWriteBack = 18;      // a dirty line written back from the write-back buffer
    static constexpr uint32_t kSdramRead = 12;      // one word read past the cache
    static constexpr uint32_t kPostedWrite = 2;     // one word written past the cache: the CPU goes on...
    static constexpr uint32_t kPostedBusy = 14;     // ...and the next write waits this long from its start,
    static constexpr uint32_t kPostedReadAfter = 12; // a read of the SDRAM this long,
    static constexpr uint32_t kPostedOtherAfter = 7; // an access to another area this long
    static constexpr uint32_t kHeldWrite = 10;      // an uncached write: until its command is out (the board)
    static constexpr uint32_t kSingleAfter = 10;    // the SDRAM busy this much longer after an uncached access (the board)
    static constexpr uint32_t kToBuffer = 4;        // a dirty line moved to the write-back buffer (manual 5.3.4)
    static constexpr uint32_t kSdramSingleBus = 5;  // a word to or from the SDRAM, in bus cycles (DMA)
    static constexpr uint32_t kOnChipBsc = 2;       // the bus state controller's and the cache's registers
    static constexpr uint32_t kOnChip = 3;          // the other on-chip registers, through the peripheral bus
    static constexpr uint32_t kUncachedFetch = 1;   // an instruction pair fetched past the cache, beyond the read
    static constexpr uint32_t kFlushCost = 256;     // CCR.CF: the cache walks its 256 sets

    // --- the address space (manual 3.1, 10.1) ---
    static uint32_t Physical(uint32_t a) {
        return a & 0x1FFFFFFFu;
    }
    static uint32_t Region(uint32_t a) { // (P0/U0 0-3, P1 4, P2 5, P3 6, P4 7)
        return a >> 29;
    }
    static bool Cached(uint32_t a) {
        return Region(a) != 5 && Region(a) != 7 && Area(a) != 1;
    }
    static uint32_t Area(uint32_t a) {
        return Physical(a) >> 26;
    }
    // Copy-back or write-through for a cached address: P1 by CCR.CB, the others by CCR.WT (manual 5.2.2)
    bool WriteThrough(uint32_t a) const {
        return Region(a) == 4 ? !(ccr & 4) : (ccr & 2) != 0;
    }
    // The bus width of an area in bytes (BCR2; area 0's is set by the board's mode pins: 16 bits on the CV1000)
    uint32_t Width(uint32_t area) const {
        if (area == 0) {
            return 2;
        }
        const uint32_t field = (bcr2 >> (area * 2)) & 3;
        return field == 1 ? 1 : field == 2 ? 2 : 4;
    }
    // The wait states of an ordinary area's access (WCR2: three bits an area, but two for area 2)
    uint32_t Waits(uint32_t area) const {
        static const uint8_t kThreeBits[8] = {0, 1, 2, 3, 4, 6, 8, 10};
        switch (area) {
        case 0: return kThreeBits[wcr2 & 7];
        case 2: return (wcr2 >> 3) & 3;
        case 4: return kThreeBits[(wcr2 >> 7) & 7];
        case 5: return kThreeBits[(wcr2 >> 10) & 7];
        case 6: return kThreeBits[(wcr2 >> 13) & 7];
        default: return 0;
        }
    }
    // An ordinary area's access of `bytes` (or a line, 16): T1, the waits, T2 for each beat of the bus's width, two
    // CPU cycles a bus cycle; and the cycles to send the access out and have its answer back
    uint32_t OrdinaryCost(uint32_t area, uint32_t bytes) const {
        const uint32_t width = Width(area);
        const uint32_t beats = bytes > width ? bytes / width : 1;
        const uint32_t dispatch = bytes == kLineBytes ? 4 : area == 0 ? 2 : 3;
        return beats * 2 * (2 + Waits(area)) + dispatch;
    }

    // --- the cache's own bookkeeping ---
    // (the way moved to the front, the ones before it each one place back: done on the four bytes at once, as the
    // model asks it at every access)
    SPELUNK_TIMING_HOT void Touch(uint32_t set, uint32_t way) {
        if (order[set][0] == way) {
            return; // (already the most recent: most lookups, a loop's lines)
        }
        uint32_t o;
        std::memcpy(&o, order[set], 4);
        const uint32_t x = o ^ (way * 0x01010101u); // (a zero byte where `way` is: the only one)
        const uint32_t at = static_cast<uint32_t>(__builtin_ctz((x - 0x01010101u) & ~x & 0x80808080u)) & ~7u;
        const uint64_t below = (1ull << at) - 1, above = ~((1ull << (at + 8)) - 1);
        o = static_cast<uint32_t>((o & above) | ((o & below) << 8) | way);
        std::memcpy(order[set], &o, 4);
    }
    // The way that holds `line`, or -1
    SPELUNK_TIMING_HOT int Find(uint32_t line) const {
        const Way *set = ways[line % kSets];
        const uint32_t hits = (set[0].line == line) | (set[1].line == line) << 1 | (set[2].line == line) << 2 |
                              (set[3].line == line) << 3;
        return hits ? __builtin_ctz(hits) : -1;
    }
    // Brings `line` in (the least recently used way replaced): true if that way held a dirty line
    bool Allocate(uint32_t line, bool dirty) {
        const uint32_t set = line % kSets;
        const uint32_t way = order[set][kWays - 1];
        Way &w = ways[set][way];
        const bool pushedDirty = w.line != kNoLine && w.dirty;
        w.line = line;
        w.dirty = dirty ? 1 : 0;
        Touch(set, way);
        return pushedDirty;
    }

    // --- the bus ---
    // A line filled from the SDRAM (or the flash) for an access at cycle `t`: the cycles until the CPU has its word
    SPELUNK_TIMING_COLD uint32_t Fill(uint32_t a, uint64_t t, bool write) {
        const uint32_t line = Physical(a) / kLineBytes;
        const bool pushedDirty = Allocate(line, write && !WriteThrough(a));
        uint64_t start = t > sdramFree ? t : sdramFree;
        if (Area(a) != 3) {
            start = t > otherFree ? t : otherFree;
            const uint32_t cost = OrdinaryCost(Area(a), kLineBytes) + (pushedDirty ? kFillDirty - kFillClean : 0);
            otherFree = start + cost;
            return static_cast<uint32_t>(start - t) + cost;
        }
        // (a dirty line pushed out is moved to the write-back buffer first, a longword a cycle, and the fill goes
        // before its write-back: the CPU has its word as from a clean line, those cycles later, and the line is
        // written back after the fill, the SDRAM busy meanwhile; manual 5.3.4, 5.3.5)
        const uint32_t cost = (write ? kAllocClean : kFillClean) + (pushedDirty ? kToBuffer : 0);
        sdramFree = start + cost + (pushedDirty ? kWriteBack : 0);
        return static_cast<uint32_t>(start - t) + cost;
    }
    // A write that goes out to the SDRAM past the cache (uncached, or write-through), posted
    uint32_t PostedWrite(uint64_t t) {
        const uint64_t start = t > postedDone ? t : postedDone;
        postedDone = start + kPostedBusy;
        sdramFree = start + kPostedReadAfter;
        otherFree = start + kPostedOtherAfter;
        return static_cast<uint32_t>(start - t) + kPostedWrite;
    }
    // An uncached write to the SDRAM (P2, or P0 with the cache off): not posted. The CPU waits for the SDRAM to be
    // free and for the write's command to go out; the SDRAM is then busy with it (the write, its recovery and the
    // precharge) for kSingleBusy. Only a write-through write is posted. (Measured on the board with buffi's
    // benchmark, docs/SLOWDOWN.md: the lists the CPU writes through P2.)
    uint32_t HeldWrite(uint64_t t) {
        uint64_t start = t > postedDone ? t : postedDone;
        start = start > sdramFree ? start : sdramFree;
        postedDone = start + kPostedBusy + kSingleAfter;
        sdramFree = start + kPostedBusy + kSingleAfter;
        otherFree = start + kPostedOtherAfter;
        return static_cast<uint32_t>(start - t) + kHeldWrite;
    }
    // A read or write past the cache, not posted
    uint32_t Single(uint32_t a, uint32_t bytes, bool write, uint64_t t) {
        const uint32_t area = Area(a);
        if (Region(a) == 7 || area == 1) {
            return Region(a) == 7 && a >= 0xFFFFFF50u ? kOnChipBsc : kOnChip;
        }
        if (area == 3) {
            if (write) {
                return HeldWrite(t);
            }
            const uint64_t start = t > sdramFree ? t : sdramFree;
            sdramFree = start + kSdramRead + kSingleAfter;
            return static_cast<uint32_t>(start - t) + kSdramRead;
        }
        const uint64_t start = t > otherFree ? t : otherFree;
        const uint32_t cost = OrdinaryCost(area, bytes);
        otherFree = start + cost;
        return static_cast<uint32_t>(start - t) + cost;
    }

    // A DMA transfer of `bytes` (the DMA controller's, past the cache): the bus cycles of its read and its write, the
    // CPU held off the bus meanwhile
    uint32_t DmaTransfer(uint32_t from, uint32_t to, uint32_t bytes) const {
        return 2 * (DmaBusCycles(from, bytes) + DmaBusCycles(to, bytes));
    }
    uint32_t DmaBusCycles(uint32_t a, uint32_t bytes) const {
        const uint32_t area = Area(a);
        if (area == 3) {
            return kSdramSingleBus;
        }
        const uint32_t width = Width(area);
        return (bytes > width ? bytes / width : 1) * (2 + Waits(area));
    }

    // --- the pipeline: the cache's one port, shared by data accesses and the instruction fetches ---
    bool PortBusy(uint64_t cycle) const {
        const uint64_t d = cycle - portBase; // (before portBase: a large number, not busy)
        return d < 64 && (portMask >> d & 1);
    }
    // The first cycle from `cycle` on in which the port is free
    uint64_t PortFree(uint64_t cycle) const {
        const uint64_t d = cycle - portBase;
        if (d >= 64) {
            return cycle;
        }
        // (the cycles past the 64 kept are free)
        const uint64_t free = ~portMask >> d | (d ? ~0ull << (64 - d) : 0);
        return free ? cycle + static_cast<uint64_t>(__builtin_ctzll(free)) : portBase + 64;
    }
    void PortTake(uint64_t cycle) {
        if (cycle < portBase) {
            return; // (older than anything still asked about)
        }
        const uint64_t d = cycle - portBase;
        const uint64_t shift = d >= 64 ? d - 63 : 0;
        portMask = (shift >= 64 ? 0 : portMask >> shift) | 1ull << (d - shift);
        portBase += shift;
    }

    uint64_t PortTurn(uint64_t decode) { // (a data access's turn at it)
        if (PortBusy(decode)) {
            decode++;
        }
        PortTake(decode);
        return decode;
    }

    // One instruction of the code between two events (a data access, a taken branch)
    struct Step {
        uint32_t address;
        uint8_t fetch;   // (its pair is fetched here: the first of a longword, or where a branch went)
        uint8_t advance; // (the cycles to the next one's decode: its own, and a taken branch's bubble)
        uint8_t flags;   // (what it asks of the multiplier: kMa1 ...)
    };
    // The multiplier (SH-3 software manual 10.2.4, 10.4.2): its instructions' MA stages take the cache's port like a
    // data access does (they contend with the fetches), and the multiplier then works on for two cycles (MULS.W,
    // MULU.W) or three (MUL.L, DMULS.L, DMULU.L, MAC.W, MAC.L) whatever the pipeline does. An instruction that reads
    // MACH or MACL (STS, STS.L) has its MA held until a cycle after that work ends; one that writes them or starts the
    // multiplier again (LDS, LDS.L, CLRMAC, another multiply) until it ends.
    enum : uint8_t {
        kMa1 = 1,       // one MA stage of its own (not a data access)
        kMa2 = 2,       // two (MUL.L, DMULS.L, DMULU.L)
        kMul2 = 4,      // starts the multiplier: two cycles
        kMul3 = 8,      // three
        kMacRead = 16,  // reads MACH/MACL
        kMacWait = 32,  // waits for the multiplier to finish
        kUses = 64,     // reads the register the instruction before it took from MACH/MACL (STS: a load's wait)
    };
    static uint8_t MultiplierFlags(uint16_t op) {
        switch (op & 0xF00F) {
        case 0x200E: case 0x200F: return kMa1 | kMul2 | kMacWait;          // mulu.w, muls.w
        case 0x0007: case 0x3005: case 0x300D: return kMa2 | kMul3 | kMacWait; // mul.l, dmulu.l, dmuls.l
        case 0x000F: case 0x400F: return kMul3 | kMacWait;                 // mac.l, mac.w (their MAs are reads)
        default: break;
        }
        switch (op & 0xF0FF) {
        case 0x000A: case 0x001A: return kMa1 | kMacRead;                  // sts mach/macl
        case 0x4002: case 0x4012: return kMacRead;                         // sts.l mach/macl (a write)
        case 0x400A: case 0x401A: return kMa1 | kMacWait;                  // lds mach/macl
        case 0x4006: case 0x4016: return kMacWait;                         // lds.l mach/macl (a read)
        default: break;
        }
        return op == 0x0028 ? kMa1 | kMacWait : 0;                         // clrmac
    }
    static constexpr uint32_t kMmShort = 3, kMmLong = 4; // (the multiplier's cycles: MULS.W, MULU.W; the others)
    static constexpr uint32_t kPathMax = 2 * 64 + 8;
    struct PathInfo {
        uint16_t count;         // (a kept path's: its pipeline's place in s_steps, once asked for, or kNoSteps...)
        uint8_t known;
        int8_t lastLoad, load;  // (the register the last access loaded; the one this access loads)
        uint8_t useStall;       // (the path's first instruction uses that register: the cycles it waits)
        uint8_t slot;           // (this access is in a delay slot: 1, a conditional branch's: 2, the CPU says)
        uint8_t own;            // (this access's instruction's own cycles)
    };
    // The plain cycles of each instruction (SH3::s_cycles: the count the CPU keeps)
    static inline const uint8_t *opCycles = nullptr;
    static uint8_t Cycles(uint16_t op) {
        return opCycles ? opCycles[op] : 1;
    }
    // The path from `from` to `insn` (an access's instruction, or a taken branch's: `branch`). Every taken branch is
    // an event of its own (Branch), so the code between two events runs straight on: through conditional branches
    // not taken, to `insn`. Not reached so (the first event, or code the board ran for the CPU): the straight run
    // before `insn`, back to the last branch, up to a few instructions.
    template <typename Code>
    static void FindPath(uint32_t start, uint32_t insn, bool branch, Code code, Step *path, uint32_t &count, bool &known) {
        count = 0;
        known = false;
        bool jumped = (start & 1) != 0;
        if (start != 0) {
            uint32_t p = start & ~1u;
            for (uint32_t n = 0; n < 2 * kWalk; n++) {
                if (p == insn) {
                    known = true;
                    break;
                }
                const uint16_t op = code(p);
                const Branch kind = BranchKind(op);
                if (kind == Branch::Delayed && p + 2 == insn) {
                    path[count++] = {p, FetchAt(p, jumped), 1, 0}; // (the access is its slot)
                    jumped = false;
                    known = true;
                    break;
                }
                if (kind == Branch::Delayed || op == 0) {
                    break; // (a branch taken that was not seen)
                }
                path[count++] = {p, FetchAt(p, jumped), Cycles(op), MultiplierFlags(op)};
                jumped = false;
                p += 2;
            }
            if (known) {
                path[count++] = {insn, FetchAt(insn, jumped), 1,
                                 MultiplierFlags(code(insn))};
            }
        }
        if (!known) {
            FallBack(insn, code, path, count);
        }
        // (STS MACH/MACL, Rn is a load: the next instruction reading Rn waits a cycle, manual 10.4.4 (14))
        for (uint32_t i = 0; i + 1 < count; i++) {
            const uint16_t op = code(path[i].address);
            if ((op & 0xF0EF) == 0x000A && path[i + 1].address == path[i].address + 2 &&
                Reads(code(path[i + 1].address), (op >> 8) & 15)) {
                path[i + 1].flags |= kUses;
            }
        }
        (void)branch;
    }
    template <typename Code>
    static void FallBack(uint32_t insn, Code code, Step *path, uint32_t &count) {
        {
            uint32_t first = insn;
            for (uint32_t n = 0; n < kBackWalk && first >= 2; n++) {
                const uint16_t op = code(first - 2);
                if (op == 0 || BranchKind(op) != Branch::None || IsDelayed(code(first - 4))) {
                    break;
                }
                first -= 2;
            }
            count = 0;
            for (uint32_t a = first; a <= insn; a += 2) {
                const uint16_t op = code(a);
                path[count++] = {a, static_cast<uint8_t>(a % 4 == 0 || a == first), Cycles(op), MultiplierFlags(op)};
            }
        }
    }
    // Whether the instruction at `p` has its pair fetched: the first of a longword (1), or a taken branch's target
    // (2), which is fetched once the branch is decided, two cycles before its decode (the others three: the bubble
    // after a taken branch is that cycle; HS3's early target fetch, docs/HS3_Core_Hardware.md)
    static uint8_t FetchAt(uint32_t p, bool jumped) {
        return jumped ? 2 : p % 4 == 0 ? 1 : 0;
    }
    // A taken branch's cycles, from its decode to its target's (the plain count's and the pipeline's bubble), put on
    // the path's last step: the branch's, or its slot's (whose own cycles `slotCycles` are counted in)
    static uint8_t TakenAdvance(uint16_t op, uint32_t slotCycles) {
        switch (BranchKind(op)) {
        case Branch::If: return 3;                                         // bt, bf: 3 cycles taken
        case Branch::DelayedIf: return static_cast<uint8_t>(slotCycles + 1); // bt/s, bf/s: 2, and the slot's
        case Branch::Delayed: return static_cast<uint8_t>(slotCycles + Cycles(op) - 1);
        default: return Cycles(op); // (an exception, a sleep: what the plain count says)
        }
    }

    // The code run since the last event, up to `insn`, and (for an access) this access's turn at the cache's port:
    // what they cost beyond the instructions' own cycles, at cycle `now`. `code` reads an instruction from main RAM (0
    // where there is none).
    //
    // The path's lines are looked up (or, past the cache, its instruction pairs read). Then the pipeline is stepped
    // along it from where the last event left it: an instruction pair (a longword: the second instruction comes with
    // the first) is fetched three cycles before its first is decoded, through the one port the data accesses and the
    // multiplier's MA stages also use, which they have first; a load's result used by the next instruction holds that
    // one a cycle; the multiplier holds what reads it; a taken branch leaves its bubbles. Where the pipeline is later
    // than the plain count, the difference is the cost
    template <typename Code>
    SPELUNK_TIMING_HOT uint32_t Stream(Sh3Paths &paths, uint32_t insn, bool branch, bool cpuSlot, uint64_t now, Code code);
    template <typename Code>
    SPELUNK_TIMING_COLD uint32_t StreamNew(Sh3Paths &paths, uint32_t insn, bool branch, bool cpuSlot, uint64_t now, Code code);
    // The path made ready to run, once, when it is found (and kept with it): the lines its code is fetched from (or,
    // past the cache, its instruction pairs), in order, and the pipeline's steps that depend on the time (a fetch at
    // the cache's port, the multiplier), with the cycles between them added up. Running it does what stepping the path
    // does, step by step, with the same result
    struct Plan {
        // (each line looked up, or past the cache each pair read: its address, bit 0 set for a pair past the cache)
        uint32_t fetch[kPathMax];
        // (a fetch at the port, `lead` cycles before its decode; or the multiplier's flags: after `add` cycles more)
        struct Op {
            uint16_t add;
            uint8_t kind; // (0: a fetch, `arg` its lead; 1: the multiplier, `arg` its flags)
            uint8_t arg;
        } op[2 * kPathMax];
        uint32_t fetches = 0, ops = 0;
        uint32_t tail = 0; // (the cycles after the last of them, to the decode of the path's last step or its target's)
        uint32_t span = 0; // (the cycles from the first step's decode to the last's, for a path not known)
    };
    template <typename Code>
    static void PlanPath(uint32_t from, uint32_t insn, bool branch, int8_t lastLoad, Code code, PathInfo &info, Plan &plan);
    // The translated code's events (TimingSite): their paths worked out for each state of the port (MakeSteps), shared
    // by the sites whose paths go alike (a few hundred in a game)
    struct alignas(64) Steps {
        uint64_t to[8];
    };
    static constexpr uint32_t kStepsMax = 4096;
    static constexpr uint16_t kStepsUnasked = 0xFFFF;
    // A site whose path asks the multiplier, or is too long for the steps: its plan, kept, and walked at each event (its
    // `steps` is kStepsMax plus the plan's place here)
    struct SitePlan {
        std::vector<Plan::Op> op;
        uint32_t tail;
        PathInfo info;
    };
    static inline std::vector<SitePlan> s_sitePlans;
    static constexpr uint32_t kSitePlansMax = 0xF000 - kStepsMax;
    // The event at such a site, up to the access itself (Stream's answer, by the plan)
    uint32_t SiteStream(const TimingSite &site, bool branch, uint64_t now) {
        const SitePlan &plan = s_sitePlans[site.steps - kStepsMax];
        uint32_t extra = SiteFetch(site, now);
        const uint64_t decode = Walk(nullptr, 0, plan.op.data(), static_cast<uint32_t>(plan.op.size()), plan.tail, 0, true, now, extra);
        return branch ? (decode > now + extra ? static_cast<uint32_t>(decode - now) : extra)
                      : AfterPath(plan.info, PortTurn(decode), true, now, extra);
    }
    static inline Steps s_steps[kStepsMax];
    static inline uint32_t s_stepsKept = 0;
    static bool MakeSteps(const Plan::Op *op, uint32_t ops, uint32_t tail, bool branch, Steps &steps);
    // (made and kept: their place in s_steps, or kStepsMax where they are not to be had)
    static uint32_t KeepSteps(const Plan::Op *op, uint32_t ops, uint32_t tail, bool branch);
    template <typename Code>
    static void Ready(TimingSite &site, uint32_t block, Code code);
    // Which case of a site's steps the port is in, or 8 and more: the port is taken past the next decode (the
    // multiplier's work), the model is not on the site's path, or the site has no steps
    SPELUNK_TIMING_HOT uint64_t SiteCase(const TimingSite &site) const {
        return from != site.from || site.steps >= kStepsMax ? 8 : PortCase();
    }
    SPELUNK_TIMING_HOT uint64_t PortCase() const {
        const uint64_t d = nextDecode - 3 - portBase;
        return d < 64 ? portMask >> d : 0;
    }
    // A site's code lines looked up, and filled where they are not held: the cycles
    SPELUNK_TIMING_HOT uint32_t SiteFetch(const TimingSite &site, uint64_t now) {
        uint32_t extra = 0;
        uint32_t line = Physical(site.from) / kLineBytes;
        if (line != lastFetchLine) [[unlikely]] {
            extra = FetchLine(line * kLineBytes, now);
        }
        for (uint32_t i = site.lines; i != 0; i--) {
            line++;
            extra += FetchLine(line * kLineBytes, now + extra);
        }
        return extra;
    }
    // The pipeline moved on over a path by its steps, as Walk and an access's PortTurn move it: where it ends
    SPELUNK_TIMING_HOT uint64_t Pipeline(uint32_t steps, uint64_t port) {
        const uint64_t to = s_steps[steps].to[port], start = nextDecode - 3, took = to >> 6;
        if (took != 0) [[likely]] {
            // (PortTake, for all of them: the last 64 cycles up to the latest taken are kept)
            const uint64_t last = start + 63 - static_cast<uint64_t>(__builtin_clzll(took));
            const uint64_t shift = last > portBase + 63 ? last - 63 - portBase : 0;
            portMask = shift < 64 ? portMask >> shift : 0;
            portBase += shift;
            portMask |= took << (start - portBase);
        }
        return nextDecode + (to & 63);
    }
    // The model as an access at a site leaves it, done at cycle `t`
    SPELUNK_TIMING_HOT void SiteAfter(const TimingSite &site, uint64_t t) {
        static_assert(offsetof(Sh3Timing, nextLoad) == offsetof(Sh3Timing, lastLoad) + 1 &&
                      offsetof(Sh3Timing, inSlot) == offsetof(Sh3Timing, lastLoad) + 2 &&
                      offsetof(Sh3Timing, own) == offsetof(Sh3Timing, lastLoad) + 3 &&
                      offsetof(TimingSite, own) == offsetof(TimingSite, load) + 3);
        std::memcpy(reinterpret_cast<uint8_t *>(this) + offsetof(Sh3Timing, lastLoad),
                    reinterpret_cast<const uint8_t *>(&site) + offsetof(TimingSite, load), 4);
        lastInsn = site.insn;
        lastTime = t;
        from = site.insn + 2;
        nextDecode = t + site.slot + site.own;
    }
    static bool Links(uint16_t op) { // (bsr, jsr, bsrf)
        return (op & 0xF000) == 0xB000 || (op & 0xF0FF) == 0x400B || (op & 0xF0FF) == 0x0003;
    }
    static void MakePlan(const Step *path, const PathInfo &info, bool target, Plan &plan) {
        const uint32_t count = info.count;
        plan.fetches = plan.ops = plan.span = 0;
        uint32_t lineBefore = kNoLine;
        for (uint32_t i = 0; i < count; i++) {
            const uint32_t a = path[i].address;
            if (Cached(a)) {
                if (Physical(a) / kLineBytes != lineBefore) {
                    lineBefore = Physical(a) / kLineBytes;
                    plan.fetch[plan.fetches++] = a & ~1u;
                }
            } else if (path[i].fetch) {
                plan.fetch[plan.fetches++] = (a & ~3u) | 1u;
            }
        }
        if (!info.known) {
            for (uint32_t i = 0; i + 1 < count; i++) {
                plan.span += path[i].advance;
            }
        }
        uint32_t pending = 0;
        for (uint32_t i = 0; i < count; i++) {
            const Step &s = path[i];
            if (s.fetch && Cached(s.address)) {
                plan.op[plan.ops++] = {static_cast<uint16_t>(pending), 0, static_cast<uint8_t>(s.fetch == 2 ? 2 : 3)};
                pending = 0;
            }
            if (i == 0) {
                pending += info.useStall;
            }
            if (s.flags & kUses) {
                pending++;
            }
            if (s.flags & ~kUses) { // (kUses alone asks nothing of the multiplier)
                plan.op[plan.ops++] = {static_cast<uint16_t>(pending), 1, s.flags};
                pending = 0;
            }
            if (i + 1 < count || target) {
                pending += s.advance;
            }
        }
        plan.tail = pending;
    }
    // The fetches and the pipeline over a path's plan: the decode of its last step (or, for a branch, of its target)
    SPELUNK_TIMING_HOT uint32_t Run(const uint32_t *fetch, uint32_t fetches, const Plan::Op *op, uint32_t ops,
                                    uint32_t tail, uint32_t span, const PathInfo &info, bool branch, bool cpuSlot,
                                    uint64_t now);
    SPELUNK_TIMING_HOT uint32_t AfterPath(const PathInfo &info, uint64_t decode, bool cpuSlot, uint64_t now, uint32_t extra);
    // (a path's code: its lines, or past the cache its pairs)
    SPELUNK_TIMING_HOT void FetchCode(const uint32_t *fetch, uint32_t fetches, uint64_t now, uint32_t &extra) {
        for (uint32_t i = 0; i < fetches; i++) {
            const uint32_t a = fetch[i];
            if (!(a & 1)) {
                extra += FetchLine(a, now + extra);
            } else {
                extra += Single(a & ~1u, 4, false, now + extra) + kUncachedFetch;
            }
        }
    }
    SPELUNK_TIMING_HOT uint64_t Walk(const uint32_t *fetch, uint32_t fetches, const Plan::Op *op, uint32_t ops,
                                     uint32_t tail, uint32_t span, bool known, uint64_t now, uint32_t &extra) {
        FetchCode(fetch, fetches, now, extra);
        // (the pipeline, stepped: where it is not known, the path is taken to end at the plain count)
        uint64_t decode = nextDecode;
        if (!known) {
            decode = now > nextDecode + span ? now - span : nextDecode;
        }
        for (uint32_t i = 0; i < ops; i++) {
            decode += op[i].add;
            if (op[i].kind == 0) {
                if (decode >= 3) {
                    const uint32_t lead = op[i].arg;
                    const uint64_t slot = PortFree(decode - lead);
                    PortTake(slot);
                    if (slot + lead > decode) {
                        decode = slot + lead;
                    }
                }
            } else [[unlikely]] {
                decode = Multiplier(op[i].arg, decode);
            }
        }
        return decode + tail;
    }
    SPELUNK_TIMING_COLD uint64_t Multiplier(uint8_t flags, uint64_t decode) {
        if (flags & kMacRead) {
            decode = decode > mmEnd + 1 ? decode : mmEnd + 1;
        } else if (flags & kMacWait) {
            decode = decode > mmEnd ? decode : mmEnd;
        }
        for (uint32_t k = 0; k < (flags & 3u); k++) {
            if (PortBusy(decode + k)) {
                decode++;
            }
            PortTake(decode + k);
        }
        if (flags & (kMul2 | kMul3)) {
            // (the multiplier's work: a cycle longer than the manual's two or three, and the multiply's MA stage holds
            // the cache's port until it is done, so no instruction is fetched meanwhile; fitted on the board's CPU
            // INTEGER and RAMP CPU LOGIC, docs/SLOWDOWN.md)
            const uint32_t ma = (flags & 3u) ? (flags & 3u) : 2; // (MAC.W, MAC.L: their two reads)
            mmEnd = decode + ma - 1 + ((flags & kMul3) ? kMmLong : kMmShort);
            for (uint64_t c = decode + ma; c <= mmEnd; c++) {
                PortTake(c);
            }
        }
        return decode;
    }
    static constexpr uint32_t kWalk = 64;
    static constexpr uint32_t kBackWalk = 4; // (where the path is not known: the instructions before the event)
    enum class Branch { None, If, DelayedIf, Delayed };
    static Branch BranchKind(uint16_t op) {
        switch (op & 0xFF00) {
        case 0x8900: case 0x8B00: return Branch::If;        // bt, bf
        case 0x8D00: case 0x8F00: return Branch::DelayedIf; // bt/s, bf/s
        default: break;
        }
        if ((op & 0xE000) == 0xA000 || op == 0x000B || op == 0x002B) {
            return Branch::Delayed; // bra, bsr, rts, rte
        }
        switch (op & 0xF0FF) {
        case 0x402B: case 0x400B: case 0x0023: case 0x0003: return Branch::Delayed; // jmp, jsr, braf, bsrf
        default: return Branch::None;
        }
    }
    static bool IsDelayed(uint16_t op) {
        const Branch kind = BranchKind(op);
        return kind == Branch::Delayed || kind == Branch::DelayedIf;
    }
    // An instruction line's lookup (a line not held is filled like data)
    SPELUNK_TIMING_HOT uint32_t FetchLine(uint32_t a, uint64_t t) { // (a cached address: a plan's)
        const uint32_t line = Physical(a) / kLineBytes;
        if (line == lastFetchLine) {
            return 0;
        }
        lastFetchLine = line;
        if (const int w = Find(line); w >= 0) {
            Touch(line % kSets, static_cast<uint32_t>(w));
            return 0;
        }
        return Fill(a, t, false);
    }

    // PR, as a register the last event wrote late: loaded from memory (LDS.L @Rm+,PR), or written by a call (JSR,
    // BSR, BSRF) as it goes. An instruction that reads PR next (RTS, STS PR) waits for it. The SH-3 software manual
    // says so of LDS.L to PR (table 10.2, figure 10.52: contention if the next instruction uses PR) without the cycles;
    // the cycles, and the call's case, are HS3's (int_pipe.sv holds a PR reader in ID until the write has left WB: 3
    // cycles after LDS.L, 1 at a call's target). Fitted nowhere: the board's CPU DIVIDE (GCC's __udivsi3, which saves
    // PR first thing and returns with LDS.L then RTS) comes nearer with them, and no other test moves past 1%.
    static constexpr int kPrLoaded = 16, kPrLinked = 17;
    static uint8_t UseWait(int loaded) {
        return loaded == kPrLoaded ? 3 : 1;
    }
    // A load whose result the next instruction reads waits a cycle for it (SH-3 software manual, 10.2): the register
    // a load writes (-1: not a load into a general register)
    static int LoadTarget(uint16_t op) {
        const int n = (op >> 8) & 15, low = op & 15;
        if ((op & 0xF0FF) == 0x4026) {
            return kPrLoaded; // lds.l @rm+,pr
        }
        switch (op >> 12) {
        case 0x0: return low >= 0xC && low <= 0xE ? n : -1;           // mov.x @(r0,rm),rn
        case 0x5: case 0x9: case 0xD: return n;                       // mov.l @(disp,rm),rn; pc-relative
        case 0x6: return low <= 2 || (low >= 4 && low <= 6) ? n : -1; // mov.x @rm,rn; @rm+,rn
        case 0x8: return n == 4 || n == 5 ? 0 : -1;                   // mov.x @(disp,rm),r0
        case 0xC: return n >= 4 && n <= 6 ? 0 : -1;                   // mov.x @(disp,gbr),r0
        default: return -1;
        }
    }
    // Whether an instruction reads general register `r`
    static bool Reads(uint16_t op, int r) {
        if (r >= kPrLoaded) { // (PR: rts, sts pr,rn, sts.l pr,@-rn)
            return op == 0x000B || (op & 0xF0FF) == 0x002A || (op & 0xF0FF) == 0x4022;
        }
        const int n = (op >> 8) & 15, m = (op >> 4) & 15, low = op & 15;
        switch (op >> 12) {
        case 0x0:
            if (low >= 4 && low <= 6) {
                return r == n || r == m || r == 0; // mov.x rm,@(r0,rn)
            }
            if (low == 7 || low == 0xF) {
                return r == n || r == m; // mul.l, mac.l
            }
            if (low >= 0xC && low <= 0xE) {
                return r == m || r == 0; // mov.x @(r0,rm),rn
            }
            return ((op & 0xFF) == 0x03 || (op & 0xFF) == 0x23 || (op & 0xFF) == 0x83) && r == n; // bsrf, braf, pref
        case 0x1: case 0x2: case 0x3: return r == n || r == m;
        case 0x4:
            if (low == 0xC || low == 0xD || low == 0xF) {
                return r == n || r == m; // shad, shld, mac.w
            }
            return r == n;
        case 0x5: case 0x6: return r == m;
        case 0x7: return r == n;
        case 0x8:
            if (n <= 1) {
                return r == 0 || r == m; // mov.x r0,@(disp,rm)
            }
            return n == 4 || n == 5 ? r == m : n == 8 && r == 0; // mov.x @(disp,rm),r0; cmp/eq #imm,r0
        case 0xC: return (n <= 2 || n >= 8) && r == 0;
        default: return false;
        }
    }

    // The access itself, at cycle `t`: the cache looked up, a line filled, or the bus asked
    SPELUNK_TIMING_HOT uint32_t Data(uint32_t address, uint32_t bytes, bool write, uint64_t t) {
        if (!Cached(address)) {
            return Single(address, bytes, write, t);
        }
        const uint32_t line = Physical(address) / kLineBytes;
        const int w = Find(line);
        if (w >= 0) {
            Touch(line % kSets, static_cast<uint32_t>(w));
            if (write) {
                if (WriteThrough(address)) {
                    return PostedWrite(t);
                }
                ways[line % kSets][w].dirty = 1;
            }
            return 0;
        }
        if (write && WriteThrough(address)) {
            return Area(address) == 3 ? PostedWrite(t) : Single(address, bytes, true, t); // (no line kept)
        }
        return Fill(address, t, write);
    }

    // --- what the CPU calls ---
    // A data access of `bytes` at `address` by the instruction at `insn`, at cycle `now`: the cycles it costs beyond
    // the instruction's own. `code(address)` reads an instruction from main RAM; `cpuSlot`: the instruction is run as
    // a delay slot (the CPU knows whether a conditional delayed branch before it was taken)
    template <typename Code>
    SPELUNK_TIMING_HOT uint32_t Access(Sh3Paths &paths, uint32_t insn, uint32_t address, uint32_t bytes, bool write, bool cpuSlot, uint64_t now, Code code);
    // A branch taken (or any instruction that set the PC: an exception, a sleep) by the instruction at `branch`, its
    // delay slot run and the plain count at `now`: the cycles the code since the last event and the branch cost
    // beyond the plain count. The next event's path starts at `target`
    template <typename Code>
    SPELUNK_TIMING_HOT uint32_t Taken(Sh3Paths &paths, uint32_t branch, uint32_t target, uint64_t now, Code code);
    // The same for the translated code's events, where the model is on the site's path (SiteOn)
    bool SiteOn(const TimingSite &site) const {
        return from == site.from && (site.steps >= kStepsMax || PortCase() < 8);
    }
    SPELUNK_TIMING_HOT uint32_t SiteAccess(Sh3Paths &paths, const TimingSite &site, uint32_t address, uint32_t bytes, bool write, uint64_t now);
    SPELUNK_TIMING_HOT uint32_t SiteTaken(const TimingSite &site, uint32_t target, uint64_t now);
    // The site's events that ask nothing of the bus, which most are: the code's lines and the data's held by the cache.
    // False: this one is not so, and nothing but the use order of lines it looked up has changed (they are looked up
    // again, in the same order, by what is run instead). `extra` is what SiteAccess and SiteTaken would give
    SPELUNK_TIMING_HOT bool SiteAccessHeld(Sh3Paths &paths, const TimingSite &site, uint32_t address, uint32_t bytes, bool write, uint64_t now, uint32_t &extra);
    SPELUNK_TIMING_HOT bool SiteTakenHeld(const TimingSite &site, uint32_t target, uint64_t now, uint32_t &extra);
    // A line held, now its set's most recent: its way; or null
    SPELUNK_TIMING_HOT Way *Held(uint32_t line) {
        const uint32_t set = line % kSets;
        Way *const recent = &ways[set][order[set][0]];
        if (recent->line == line) {
            return recent;
        }
        const int w = Find(line);
        if (w < 0) {
            return nullptr;
        }
        Touch(set, static_cast<uint32_t>(w));
        return &ways[set][w];
    }
    SPELUNK_TIMING_HOT bool SiteLinesHeld(const TimingSite &site) {
        uint32_t line = Physical(site.from) / kLineBytes;
        if (line != lastFetchLine && !Held(line)) {
            return false;
        }
        for (uint32_t i = site.lines; i != 0; i--) {
            line++;
            // (not asked against lastFetchLine: the line before it is the last fetched by now. A loop that goes over a
            // line's end and back comes to the same second line every turn, and uses it anew)
            if (!Held(line)) {
                return false;
            }
        }
        lastFetchLine = line;
        return true;
    }
    // An interrupt taken: the pipeline starts again at `target`
    void Redirect(uint32_t target, uint64_t now) {
        from = target | 1;
        lastInsn = 0;
        lastTime = now;
        nextDecode = now;
        lastLoad = -1;
    }
    // A write to the cache's address array (F0000000 on, manual 5.3.3; the games' flush loop): with the A bit, the
    // entry holding that address has its V and U bits written (a dirty line whose U is cleared is written back);
    // without it, the entry named by way and set is written whole (a dirty line it held written back first). The
    // cycles it costs
    uint32_t ArrayWrite(uint32_t offset, uint32_t data, uint64_t now) {
        const uint32_t set = (offset >> 4) & (kSets - 1);
        const bool associative = (offset & 8) != 0;
        const uint32_t named = (((data >> 10) & 0x7FFFF) << 6) | (set & 0x3F);
        const int way = associative ? Find(named) : static_cast<int>((offset >> 12) & 3);
        if (way < 0) {
            return 0;
        }
        Way &w = ways[set][way];
        uint32_t cost = 0;
        if (w.line != kNoLine && w.dirty && (!associative || !(data & 2))) {
            // (through the write-back buffer: the CPU waits for it to be free and moves the line in, then goes on
            // while the line is written back)
            const uint64_t start = now > sdramFree ? now : sdramFree;
            cost = static_cast<uint32_t>(start - now) + kToBuffer;
            sdramFree = start + kToBuffer + kWriteBack;
            w.dirty = 0;
        }
        if (!associative) {
            w.line = named;
        }
        if (!(data & 1)) {
            w.line = kNoLine;
        }
        w.dirty = w.line != kNoLine && (data & 2) ? 1 : 0;
        return cost;
    }

    // --- the light model (docs/SLOWDOWN.md, "Light"): the same cache and bus as above, the same state, but the
    // pipeline is not stepped. The code run since the last event is taken as the straight run of addresses from
    // `from` to the event's instruction: its lines are looked up (no instruction is read to find them), a load's result
    // used by the first of them waits as above, and in place of the port's, the fetches' and the multiplier's cycles an
    // average fitted to the full model is added, by the run's length and its multiplier instructions (LiteRun). Its
    // counts are not the full model's; it is for machines too slow for that one. It adds nothing to the state ---
    static constexpr uint32_t kLiteSpan = 4 * kLineBytes; // (a run longer than this: only the event's own line)
    // The extra cycles for a run of `n` instructions (the event's included) ending in an access (kind 0) or a branch
    // taken of each Branch kind (1 + kind), in 256ths, fitted to the full model (tools/litefit.py): a + b n
    // (fitted 2026-12-08 on 1,800 frames from the bosses of SaiDaiOuJou, Muchi Muchi Pork, Deathsmiles and Akai Katana's
    // stage 1: SPELUNK_LITE_FIT and SPELUNK_LITE_MUL replace them, for a new fit)
    static inline int32_t liteA[5] = {60, 0, 265, 311, 76}, liteB[5] = {19, 0, 42, 30, 23};
    // (the fraction is dithered by the instruction's address: the same at every turn of a loop, and right on average
    // over the many places a frame runs)
    static uint32_t LiteFudge(uint32_t kind, uint32_t n, uint32_t insn) {
        const int32_t v = liteA[kind] + liteB[kind] * static_cast<int32_t>(n) + static_cast<int32_t>((insn * 0x9E3779B1u) >> 24);
        return v > 0 ? static_cast<uint32_t>(v) >> 8 : 0;
    }
    static uint32_t LiteFastFudge(uint32_t kind, uint32_t insn) {
        const int32_t v = liteFastA[kind] + static_cast<int32_t>((insn * 0x9E3779B1u) >> 24);
        return v > 0 ? static_cast<uint32_t>(v) >> 8 : 0;
    }
    uint32_t LiteStart(uint32_t to) const {
        const uint32_t start = from & ~1u;
        return start == 0 || to < start || to - start > kLiteSpan ? to : start;
    }
    // The run's code from `start` to `to`, fetched: its lines looked up and filled (past the cache: its pairs read)
    SPELUNK_TIMING_HOT uint32_t LiteCode(uint32_t start, uint32_t to, uint64_t t) {
        const uint32_t last = Physical(to) / kLineBytes;
        if (last == lastFetchLine && Physical(start) / kLineBytes == last) [[likely]] {
            return 0; // (still in the line fetched last: most events)
        }
        if (!Cached(to)) [[unlikely]] {
            uint32_t cost = 0;
            for (uint32_t p = start & ~3u; p <= to; p += 4) {
                cost += Single(to, 4, false, t + cost) + kUncachedFetch;
            }
            return cost;
        }
        uint32_t cost = 0;
        for (uint32_t line = Physical(start) / kLineBytes; line <= last; line++) {
            if (line == lastFetchLine) {
                continue;
            }
            lastFetchLine = line;
            if (const int w = Find(line); w >= 0) {
                Touch(line % kSets, static_cast<uint32_t>(w));
            } else {
                cost += Fill(line * kLineBytes, t + cost, false);
            }
        }
        return cost;
    }
    // (the multiplier's instructions in the run: each holds the cache's port and makes what reads MACH/MACL wait, an
    // average fitted to the full model, liteMul, in 256ths)
    static inline int32_t liteMul = 700;
    // (each instruction's part in it, worked out once for all 65,536: bit 7 a multiplier's instruction, bits 0-4 the
    // register it loads, plus one (LoadTarget); and the registers it reads, a bit each, PR's bit 16 (Reads))
    static inline uint8_t liteOp[65536];
    static inline uint32_t liteReads[65536];
    static void LiteTables() {
        for (uint32_t op = 0; op < 65536; op++) {
            const int load = LoadTarget(static_cast<uint16_t>(op));
            liteOp[op] = static_cast<uint8_t>((MultiplierFlags(static_cast<uint16_t>(op)) ? 0x80 : 0) | (load + 1));
            uint32_t mask = 0;
            for (int r = 0; r < 16; r++) {
                mask |= Reads(static_cast<uint16_t>(op), r) ? 1u << r : 0;
            }
            mask |= Reads(static_cast<uint16_t>(op), kPrLoaded) ? 1u << 16 : 0;
            liteReads[op] = mask;
        }
    }
    static int LiteLoad(uint16_t op) {
        return (liteOp[op] & 0x1F) - 1;
    }
    // Faster still (liteFast, SPELUNK_LITE_FAST): the code's lines, the load's wait and the multiplier left to the
    // average too, so nothing but the data's line is looked up and no instruction is read. Its own fit (liteFastA, B)
    static inline bool liteFast = false;
    static inline int32_t liteFastA[5] = {101, 0, 457, 276, 114}, liteFastB[5] = {81, 0, 76, 98, 81}; // (fitted as liteA)
    template <typename Code>
    SPELUNK_TIMING_HOT uint32_t LiteRun(uint32_t to, uint32_t kind, uint64_t now, Code code) {
        const uint32_t start = LiteStart(to);
        if (liteFast) {
            liteN = (to - start) / 2 + 1;
            liteM = 0;
            // (code run past the cache, as the games' cache flush is, still read a pair at a time: rare, and not average)
            const uint32_t uncached = Cached(to) ? 0 : LiteCode(start, to, now);
            const int32_t v = liteFastA[kind] + liteFastB[kind] * static_cast<int32_t>(liteN) +
                              static_cast<int32_t>((to * 0x9E3779B1u) >> 24);
            return uncached + (v > 0 ? static_cast<uint32_t>(v) >> 8 : 0);
        }
        uint32_t extra = LiteCode(start, to, now);
        const uint16_t first = code(start);
        if (lastLoad >= 0 && (liteReads[first] >> (lastLoad >= kPrLoaded ? 16 : lastLoad) & 1)) {
            extra += UseWait(lastLoad);
        }
        liteN = (to - start) / 2 + 1;
        uint32_t muls = liteOp[first] >> 7;
        for (uint32_t p = start + 2; p <= to; p += 2) {
            muls += liteOp[code(p)] >> 7;
        }
        liteM = muls;
        const int32_t v = liteA[kind] + liteB[kind] * static_cast<int32_t>(liteN) + liteMul * static_cast<int32_t>(muls) +
                          static_cast<int32_t>((to * 0x9E3779B1u) >> 24);
        return extra + (v > 0 ? static_cast<uint32_t>(v) >> 8 : 0);
    }
    // (the last run's length and multiplier instructions: for tools/litefit.py's counts. Static, not the state's: the
    // state is saved as it lies in memory, ar.Pod, and keeps its layout)
    static inline uint32_t liteN = 0, liteM = 0;
    template <typename Code>
    SPELUNK_TIMING_HOT uint32_t AccessLite(uint32_t insn, uint32_t address, uint32_t bytes, bool write, uint64_t now, Code code) {
        uint32_t extra = 0;
        const bool streamed = insn != lastInsn || now != lastTime;
        if (streamed) {
            extra += LiteRun(insn, 0, now, code);
        } else {
            liteN = liteM = 0;
        }
        const uint64_t t = now + extra;
        if (!Cached(address)) {
            extra += Single(address, bytes, write, t);
        } else {
            const uint32_t line = Physical(address) / kLineBytes;
            const uint32_t set = line % kSets;
            Way &recent = ways[set][order[set][0]];
            if (recent.line == line && !(write && WriteThrough(address))) [[likely]] {
                recent.dirty |= write; // (its set's most recent way already: no lookup, no reordering)
            } else if (const int w = Find(line); w >= 0) {
                Touch(set, static_cast<uint32_t>(w));
                if (write) {
                    if (WriteThrough(address)) {
                        extra += PostedWrite(now + extra);
                    } else {
                        ways[set][w].dirty = 1;
                    }
                }
            } else if (write && WriteThrough(address)) {
                extra += Area(address) == 3 ? PostedWrite(t) : Single(address, bytes, true, t);
            } else {
                extra += Fill(address, t, write);
            }
        }
        lastInsn = insn;
        lastTime = now + extra;
        from = insn + 2;
        lastLoad = write || liteFast ? -1 : static_cast<int8_t>(LiteLoad(code(insn)));
        return extra;
    }
    template <typename Code>
    SPELUNK_TIMING_HOT uint32_t TakenLite(uint32_t branch, uint32_t target, uint64_t now, Code code) {
        const uint16_t op = code(branch);
        const uint32_t kind = 1 + static_cast<uint32_t>(BranchKind(op));
        uint32_t extra = 0;
        if (lastInsn == branch + 2 && from == branch + 4) {
            liteN = liteM = 0; // (its slot made the last access: the run was counted then)
            extra = liteFast ? LiteFastFudge(kind, branch) : LiteFudge(kind, 0, branch);
        } else {
            extra = LiteRun(IsDelayed(op) ? branch + 2 : branch, kind, now, code);
        }
        from = target | 1;
        lastInsn = 0;
        lastTime = now + extra;
        lastLoad = (op & 0xF000) == 0xB000 || (op & 0xF0FF) == 0x400B || (op & 0xF0FF) == 0x0003 ? kPrLinked : -1;
        return extra;
    }
};

// The paths Sh3Timing::Stream has found, kept: a loop takes the same path every turn, and finding it is most of the
// model's time. A path depends on the code under it alone, so one found before is the same while that code is not
// written; which paths are kept changes no count. So this is not part of the state (a state loaded forgets them),
// and each block of main RAM a path read keeps the time of its last write, which a kept path checks.
struct Sh3Paths {
    static constexpr uint32_t kMemoSteps = 16, kMemoBlocks = 4, kHotSteps = 2;
    static constexpr uint32_t kBlockShift = 7, kRamBytes = 0x01000000u;
    // (the SH3's main RAM, as the walk reads it: elsewhere is read as 0, which no write changes)
    static bool IsRam(uint32_t a) {
        return (a & 0x1F000000u) == 0x0C000000u && a < 0xE0000000u;
    }
    static uint32_t Block(uint32_t a) {
        return (a & (kRamBytes - 1)) >> kBlockShift;
    }
    // A memo is one cache line, the two of a set side by side: a plan of up to kHotSteps fetches and ops is in it;
    // a longer one is in the cold pool, at the place its fetch[0] names
    struct alignas(64) Memo {
        uint32_t from, to, stamp;
        uint32_t generation; // (kept while it is the table's: Forget starts a new one)
        Sh3Timing::PathInfo info;
        uint8_t blocks;
        uint8_t fetches, ops;
        uint8_t recent; // (way 0's: the set's place used last)
        uint16_t tail, span;
        uint32_t block[kMemoBlocks];
        uint32_t fetch[kHotSteps];
        Sh3Timing::Plan::Op op[kHotSteps];
    };
    static_assert(sizeof(Memo) == 64, "a memo is one cache line");
    static bool Long(uint32_t fetches, uint32_t ops) {
        return fetches > kHotSteps || ops > kHotSteps;
    }
    struct Cold {
        uint32_t fetch[kMemoSteps];
        Sh3Timing::Plan::Op op[2 * kMemoSteps];
    };
    // The blocks of RAM a path being found reads (more than kMemoBlocks: it is not kept)
    struct Watching {
        uint32_t block[kMemoBlocks];
        uint32_t blocks = 0;
        bool tooMany = false;
        void Read(uint32_t a) {
            if (!IsRam(a)) {
                return;
            }
            const uint32_t b = Block(a);
            for (uint32_t i = 0; i < blocks; i++) {
                if (block[i] == b) {
                    return;
                }
            }
            if (blocks == kMemoBlocks) {
                tooMany = true;
                return;
            }
            block[blocks++] = b;
        }
    };
    // (the table's size: places for 2^bits paths, 32,768 (2 MB of lines) unless SPELUNK_MEMO_BITS says 13 or 14:
    // finding a path is mostly waiting on its line, and a larger table finds more of them)
    static uint32_t Bits() {
        const char *e = std::getenv("SPELUNK_MEMO_BITS");
        const int b = e != nullptr ? std::atoi(e) : 15;
        return b >= 13 && b <= 15 ? static_cast<uint32_t>(b) : 15;
    }
    uint32_t bits = Bits();
    std::vector<Memo> memos = std::vector<Memo>(size_t{1} << bits);
    // (the long plans: as many as memos hold one now, each memo with a long plan keeping its own; one given up goes to
    // `spare` for the next)
    std::vector<Cold> cold;
    std::vector<uint32_t> spare;
    std::vector<uint32_t> written = std::vector<uint32_t>(kRamBytes >> kBlockShift); // (each block's last write)
    uint32_t clock = 1;
    uint32_t generation = 1; // (the kept paths': a memo of another is not kept)
    // (each place's successor: the place of the path found or kept after it, last time. The next event's path is
    // most often the one that followed last time (a loop's), so its place is tried first and its line fetched ahead,
    // while the CPU runs the code between: a guess only, checked as the table is, so it changes no path found)
    static constexpr uint32_t kNoPlace = 0xFFFFFFFFu;
    std::vector<uint16_t> next = std::vector<uint16_t>(size_t{1} << bits);
    uint32_t last = kNoPlace;

    Sh3Paths() {
        for (Memo &m : memos) {
            m.generation = 0;
        }
    }
    void Forget() {
        if (++generation == 0) {
            for (Memo &m : memos) {
                m.generation = 0;
            }
            generation = 1;
        }
    }
    // Main RAM put back as it was when `keptClock` and `keptGeneration` were read (run-ahead's frames, online play's
    // rollback): a block written since then holds other bytes now, so a path over one is found again; the others are
    // the same bytes, and their paths are kept. (A Forget meanwhile, as at a clock's wrap, leaves the times written
    // no longer comparable: then every path is found again)
    void PutBack(uint32_t keptClock, uint32_t keptGeneration) {
        if (generation != keptGeneration || clock == 0xFFFFFFFFu) {
            Forget();
            return;
        }
        const uint32_t now = ++clock;
        for (uint32_t &w : written) {
            if (w > keptClock) {
                w = now;
            }
        }
    }
    // A write the CPU makes: a path over it is found again
    void Written(uint32_t a, uint32_t bytes) {
        if (!IsRam(a)) {
            return;
        }
        if (++clock == 0) {
            Forget();
            std::fill(written.begin(), written.end(), 0);
            clock = 1;
        }
        written[Block(a)] = clock;
        written[Block(a + bytes - 1)] = clock;
    }
    // (two places for each path, in a set of the table: the one used less recently is replaced)
    uint32_t Set(uint32_t from, uint32_t to, int8_t lastLoad) const {
        const uint32_t h = from * 0x9E3779B1u + to * 0x85EBCA77u + static_cast<uint32_t>(lastLoad + 1) * 0xC2B2AE3Du;
        return (h ^ h >> 15) * 0x2C1B3C6Du >> (32 - bits + 1);
    }
    bool Holds(const Memo &m, uint32_t from, uint32_t to, int8_t lastLoad) const {
        return m.generation == generation && m.from == from && m.to == to && m.info.lastLoad == lastLoad;
    }
    Memo *Find(uint32_t from, uint32_t to, int8_t lastLoad) { // (from's bit 0: jumped to; to's: a branch)
        // (a path is kept only in its own set, and in one place of it: where it is held, the guess and the set agree)
        uint32_t at = last != kNoPlace ? next[last] : 0;
        if (last == kNoPlace || !Holds(memos[at], from, to, lastLoad)) {
            at = 2 * Set(from, to, lastLoad);
            if (!Holds(memos[at], from, to, lastLoad)) {
                if (!Holds(memos[at + 1], from, to, lastLoad)) {
                    last = kNoPlace;
                    return nullptr;
                }
                at++;
            }
        }
        Memo &first = memos[at & ~1u];
        if (first.recent != (at & 1)) {
            first.recent = static_cast<uint8_t>(at & 1);
        }
        Memo *m = &memos[at];
        for (uint32_t i = 0; i < m->blocks; i++) {
            if (written[m->block[i]] > m->stamp) {
                last = kNoPlace;
                return nullptr;
            }
        }
        Follow(at);
        return m;
    }
    void Follow(uint32_t at) {
        if (last != kNoPlace) {
            next[last] = static_cast<uint16_t>(at);
        }
        last = at;
        __builtin_prefetch(&memos[next[at]]);
    }
    // (a found memo's plan)
    const uint32_t *Fetches(const Memo *m) const {
        return Long(m->fetches, m->ops) ? cold[m->fetch[0]].fetch : m->fetch;
    }
    const Sh3Timing::Plan::Op *Ops(const Memo *m) const {
        return Long(m->fetches, m->ops) ? cold[m->fetch[0]].op : m->op;
    }
    void Keep(uint32_t from, uint32_t to, const Sh3Timing::PathInfo &info, const Sh3Timing::Plan &plan, const Watching &watching) {
        if (info.count > kMemoSteps || watching.tooMany || plan.tail > 0xFFFF || plan.span > 0xFFFF) {
            last = kNoPlace;
            return;
        }
        const uint32_t set = Set(from, to, info.lastLoad);
        Memo *const pair = &memos[2 * set];
        const uint32_t way = Holds(pair[0], from, to, info.lastLoad)   ? 0
                             : Holds(pair[1], from, to, info.lastLoad) ? 1
                                                                       : 1u - pair[0].recent;
        pair[0].recent = static_cast<uint8_t>(way);
        Follow(2 * set + way);
        Memo &m = pair[way];
        // (its cold plan, if it had one, kept for a long plan or given up: a memo's fields stay as they were until
        // Keep writes them, a Forget only changing the table's generation)
        const bool wasLong = Long(m.fetches, m.ops), isLong = Long(plan.fetches, plan.ops);
        uint32_t slot = wasLong ? m.fetch[0] : 0;
        if (isLong && !wasLong) {
            if (!spare.empty()) {
                slot = spare.back();
                spare.pop_back();
            } else {
                slot = static_cast<uint32_t>(cold.size());
                cold.emplace_back();
            }
        } else if (wasLong && !isLong) {
            spare.push_back(slot);
        }
        m.generation = generation;
        m.from = from;
        m.to = to;
        m.stamp = clock;
        m.info = info;
        m.info.count = Sh3Timing::kStepsUnasked;
        m.blocks = static_cast<uint8_t>(watching.blocks);
        std::memcpy(m.block, watching.block, sizeof m.block);
        m.fetches = static_cast<uint8_t>(plan.fetches);
        m.ops = static_cast<uint8_t>(plan.ops);
        m.tail = static_cast<uint16_t>(plan.tail);
        m.span = static_cast<uint16_t>(plan.span);
        if (isLong) {
            m.fetch[0] = slot;
            std::memcpy(cold[slot].fetch, plan.fetch, plan.fetches * sizeof plan.fetch[0]);
            std::memcpy(cold[slot].op, plan.op, plan.ops * sizeof plan.op[0]);
        } else {
            std::memcpy(m.fetch, plan.fetch, plan.fetches * sizeof plan.fetch[0]);
            std::memcpy(m.op, plan.op, plan.ops * sizeof plan.op[0]);
        }
    }
};

template <typename Code>
inline uint32_t Sh3Timing::Stream(Sh3Paths &paths, uint32_t insn, bool branch, bool cpuSlot, uint64_t now, Code code) {
    // (the path depends on the code alone: a path found before, its code not written since, is the same)
    if (Sh3Paths::Memo *memo = paths.Find(from, insn | (branch ? 1u : 0u), lastLoad)) {
        if (memo->info.count == kStepsUnasked) [[unlikely]] {
            memo->info.count = static_cast<uint16_t>(
                memo->info.known ? KeepSteps(paths.Ops(memo), memo->ops, memo->tail, branch) : kStepsMax);
        }
        if (const uint64_t port = PortCase(); memo->info.count < kStepsMax && port < 8) [[likely]] {
            // (the path's pipeline worked out whole, as a site's)
            uint32_t extra = 0;
            FetchCode(paths.Fetches(memo), memo->fetches, now, extra);
            const uint64_t decode = Pipeline(memo->info.count, port);
            return branch ? (decode > now + extra ? static_cast<uint32_t>(decode - now) : extra)
                          : AfterPath(memo->info, decode, cpuSlot, now, extra);
        }
        return Run(paths.Fetches(memo), memo->fetches, paths.Ops(memo), memo->ops, memo->tail, memo->span, memo->info, branch, cpuSlot, now);
    }
    return StreamNew(paths, insn, branch, cpuSlot, now, code);
}
// (a path not kept: found)
template <typename Code>
uint32_t Sh3Timing::StreamNew(Sh3Paths &paths, uint32_t insn, bool branch, bool cpuSlot, uint64_t now, Code code) {
    Sh3Paths::Watching watching;
    PathInfo info{};
    Plan plan;
    PlanPath(from, insn, branch, lastLoad, [&](uint32_t a) -> uint16_t {
        watching.Read(a);
        return code(a);
    }, info, plan);
    paths.Keep(from, insn | (branch ? 1u : 0u), info, plan, watching);
    return Run(plan.fetch, plan.fetches, plan.op, plan.ops, plan.tail, plan.span, info, branch, cpuSlot, now);
}
// (the path from `from` to `insn`, and its plan: from the code alone, which `watched` reads)
template <typename Code>
void Sh3Timing::PlanPath(uint32_t from, uint32_t insn, bool branch, int8_t lastLoad, Code watched, PathInfo &info, Plan &plan) {
    Step path[kPathMax];
    uint32_t count = 0;
    bool known = false;
    FindPath(from, insn, branch, watched, path, count, known);
    if (branch) {
        // (the branch's own cycles and its bubble, after its slot where it has one)
        const uint16_t op = watched(insn);
        if (IsDelayed(op)) {
            const uint16_t slotOp = watched(insn + 2);
            path[count - 1].advance = 1;
            path[count++] = {insn + 2, static_cast<uint8_t>((insn + 2) % 4 == 0), TakenAdvance(op, Cycles(slotOp)),
                             MultiplierFlags(slotOp)};
        } else {
            path[count - 1].advance = TakenAdvance(op, 0);
        }
    }
    info.count = static_cast<uint16_t>(count);
    info.known = known;
    info.lastLoad = lastLoad;
    info.useStall = lastLoad >= 0 && Reads(watched(path[0].address), lastLoad) ? UseWait(lastLoad) : 0;
    if (!branch) {
        const Branch before = path[count - 1].address == insn && count >= 2 && path[count - 2].address == insn - 2
                                  ? BranchKind(watched(insn - 2))
                                  : known ? Branch::None : BranchKind(watched(insn - 2));
        info.slot = before == Branch::Delayed ? 1 : before == Branch::DelayedIf ? 2 : 0;
        info.load = static_cast<int8_t>(LoadTarget(watched(insn)));
        info.own = Cycles(watched(insn));
    }
    MakePlan(path, info, branch, plan);
}

// --- the translated code's own events (TimingSite) ---
// The pipeline over a path, worked out whole. What it does depends on the time in one way: which of the three cycles
// before the first decode have the cache's port taken (a fetch asks for the port from three cycles before its decode,
// and nothing before a decode takes a cycle after it, but for the multiplier's work). So for each of those eight
// cases, Walk and Run themselves are run once, and what they do is kept: bits 0-5 the cycles from the first decode to
// the path's end (an access's turn at the port included), bits 6 up the cycles whose port they took, from three before
// the first decode. False: not to be had so (the multiplier is asked, or the path is too long), and the site is left
// to the paths' memo
inline bool Sh3Timing::MakeSteps(const Plan::Op *op, uint32_t ops, uint32_t tail, bool branch, Steps &steps) {
    static thread_local Sh3Timing scratch;
    for (uint32_t i = 0; i < ops; i++) {
        if (op[i].kind != 0) {
            return false;
        }
    }
    for (uint32_t taken = 0; taken < 8; taken++) {
        constexpr uint64_t kStart = 4096;
        scratch.nextDecode = kStart;
        scratch.portBase = kStart - 3;
        scratch.portMask = taken;
        uint32_t extra = 0;
        uint64_t decode = scratch.Walk(nullptr, 0, op, ops, tail, 0, true, kStart, extra);
        if (!branch) {
            decode = scratch.PortTurn(decode);
        }
        const uint64_t took = scratch.portMask & ~static_cast<uint64_t>(taken);
        if (decode - kStart > 60 || scratch.portBase != kStart - 3 || took >> 58) {
            return false;
        }
        steps.to[taken] = took << 6 | (decode - kStart);
    }
    return true;
}
inline uint32_t Sh3Timing::KeepSteps(const Plan::Op *op, uint32_t ops, uint32_t tail, bool branch) {
    static std::mutex lock;
    static std::map<std::array<uint64_t, 8>, uint32_t> places;
    Steps steps;
    if (!MakeSteps(op, ops, tail, branch, steps)) {
        return kStepsMax;
    }
    std::array<uint64_t, 8> key;
    std::memcpy(key.data(), steps.to, sizeof steps.to);
    std::lock_guard<std::mutex> hold(lock);
    const auto it = places.find(key);
    if (it != places.end()) {
        return it->second;
    }
    if (s_stepsKept == kStepsMax) {
        return kStepsMax;
    }
    s_steps[s_stepsKept] = steps;
    places[key] = s_stepsKept;
    return s_stepsKept++;
}
template <typename Code>
void Sh3Timing::Ready(TimingSite &site, uint32_t block, Code code) {
    const uint32_t start = site.from;
    site.from = TimingSite::kNever;
    const uint16_t op = code(site.insn);
    const bool branch = site.kind >= TimingSite::kBranch;
    if (branch) {
        site.load = Links(op) ? kPrLinked : -1;
    } else {
        site.load = site.load2 = static_cast<int8_t>(LoadTarget(op));
        site.own = Cycles(op);
    }
    if (site.kind == TimingSite::kSlotDone) {
        const uint32_t slotCycles = Cycles(code(site.insn + 2));
        site.own = static_cast<uint8_t>(TakenAdvance(op, slotCycles) - slotCycles);
        site.from = start;
        return;
    }
    // (the register the access before loaded; a block entered: none, or PR by a call, which matters to what reads it)
    int8_t loaded = -1;
    if (!(start & 1)) {
        loaded = static_cast<int8_t>(LoadTarget(code(start - 2)));
    } else if (Reads(code(block), kPrLinked)) {
        return;
    }
    PathInfo info{};
    static Plan plan;
    PlanPath(start, site.insn, branch, loaded, code, info, plan);
    const uint32_t first = Physical(start) / kLineBytes;
    if (!info.known || plan.fetches == 0) {
        return;
    }
    for (uint32_t i = 0; i < plan.fetches; i++) {
        if ((plan.fetch[i] & 1) || Physical(plan.fetch[i]) / kLineBytes != first + i) {
            return;
        }
    }
    const uint32_t at = KeepSteps(plan.op, plan.ops, plan.tail, branch);
    if (at == kStepsMax) {
        if (s_sitePlans.size() == kSitePlansMax) {
            return;
        }
        site.steps = static_cast<uint16_t>(kStepsMax + s_sitePlans.size());
        s_sitePlans.push_back({std::vector<Plan::Op>(plan.op, plan.op + plan.ops), plan.tail, info});
    } else {
        site.steps = static_cast<uint16_t>(at);
    }
    site.lines = static_cast<uint8_t>(plan.fetches - 1);
    site.slot = info.slot == 1 || (info.slot == 2 && site.kind == TimingSite::kSlotAccess) ? 1 : 0;
    site.from = start;
}

// (what Sh3Timing::Access, Taken, Stream and Walk do is said where they are declared)
SPELUNK_TIMING_HOT uint32_t Sh3Timing::Run(const uint32_t *fetch, uint32_t fetches, const Plan::Op *op, uint32_t ops,
                                                   uint32_t tail, uint32_t span, const PathInfo &info, bool branch,
                                                   bool cpuSlot, uint64_t now) {
    uint32_t extra = 0;
    uint64_t decode = Walk(fetch, fetches, op, ops, tail, span, info.known, now, extra);
    if (branch) {
        if (decode > now + extra) {
            extra = static_cast<uint32_t>(decode - now);
        }
        return extra;
    }
    return AfterPath(info, PortTurn(decode), cpuSlot, now, extra);
}
SPELUNK_TIMING_HOT uint32_t Sh3Timing::AfterPath(const PathInfo &info, uint64_t decode, bool cpuSlot, uint64_t now, uint32_t extra) {
    // (an access in a delay slot is made, in the plain count, before its branch's own cycle)
    const uint32_t slot = info.slot == 1 || (info.slot == 2 && cpuSlot) ? 1 : 0;
    if (decode > now + slot + extra) {
        extra = static_cast<uint32_t>(decode - now - slot);
    }
    inSlot = static_cast<uint8_t>(slot);
    nextLoad = info.load;
    own = info.own;
    return extra;
}

template <typename Code>
inline uint32_t Sh3Timing::Access(Sh3Paths &paths, uint32_t insn, uint32_t address, uint32_t bytes, bool write, bool cpuSlot, uint64_t now, Code code) {
    uint32_t extra = 0;
    const bool streamed = insn != lastInsn || now != lastTime; // (not the same instruction's second access)
    if (streamed) {
        extra += Stream(paths, insn, false, cpuSlot, now, code);
    }
    extra += Data(address, bytes, write, now + extra);
    if (write) {
        paths.Written(address, bytes);
    }
    lastInsn = insn;
    lastTime = now + extra;
    from = insn + 2;
    lastLoad = write ? -1 : streamed ? nextLoad : static_cast<int8_t>(LoadTarget(code(insn)));
    nextDecode = now + inSlot + extra + own;
    return extra;
}

template <typename Code>
inline uint32_t Sh3Timing::Taken(Sh3Paths &paths, uint32_t branch, uint32_t target, uint64_t now, Code code) {
    uint32_t extra = 0;
    if (lastInsn == branch + 2 && from == branch + 4) {
        // (its slot made the last access: the branch was stepped on the way to it. The target's fetch then meets the
        // slot's MA at the cache's port and waits a cycle, SH-3 software manual 10.2.1: the port's count does that at
        // the next event; HS3 and the board agree, docs/SLOWDOWN.md)
        const uint16_t op = code(branch);
        const uint32_t slotCycles = Cycles(code(branch + 2));
        const uint64_t decode = nextDecode + TakenAdvance(op, slotCycles) - slotCycles;
        extra = decode > now ? static_cast<uint32_t>(decode - now) : 0;
    } else {
        extra = Stream(paths, branch, true, false, now, code);
    }
    from = target | 1;
    lastInsn = 0;
    lastTime = now + extra;
    nextDecode = now + extra;
    const uint16_t op = code(branch);
    lastLoad = Links(op) ? kPrLinked : -1;
    return extra;
}

inline uint32_t Sh3Timing::SiteAccess(Sh3Paths &paths, const TimingSite &site, uint32_t address, uint32_t bytes, bool write, uint64_t now) {
    uint32_t extra;
    const uint64_t port = PortCase();
    if (site.steps < kStepsMax && port < 8) {
        extra = SiteFetch(site, now);
        const uint64_t decode = Pipeline(site.steps, port);
        if (decode > now + site.slot + extra) {
            extra = static_cast<uint32_t>(decode - now - site.slot);
        }
    } else {
        extra = SiteStream(site, false, now);
    }
    extra += Data(address, bytes, write, now + extra);
    if (write) {
        paths.Written(address, bytes);
    }
    SiteAfter(site, now + extra);
    return extra;
}
inline uint32_t Sh3Timing::SiteTaken(const TimingSite &site, uint32_t target, uint64_t now) {
    uint32_t extra;
    const uint64_t port = PortCase();
    if (site.steps < kStepsMax && port < 8) {
        extra = SiteFetch(site, now);
        const uint64_t decode = Pipeline(site.steps, port);
        if (decode > now + extra) {
            extra = static_cast<uint32_t>(decode - now);
        }
    } else {
        extra = SiteStream(site, true, now);
    }
    from = target | 1;
    lastInsn = 0;
    lastTime = nextDecode = now + extra;
    lastLoad = site.load;
    return extra;
}
inline bool Sh3Timing::SiteAccessHeld(Sh3Paths &paths, const TimingSite &site, uint32_t address, uint32_t bytes, bool write, uint64_t now, uint32_t &extra) {
    const uint64_t port = SiteCase(site);
    // (main RAM through P0 or P1, the cached regions; anything else is run whole)
    if (port >= 8 || (address & 0x7C000000u) != 0x0C000000u || (write && WriteThrough(address))) {
        return false;
    }
    // (the data's line looked up after the code's, whose use order it may share)
    const uint32_t fetched = lastFetchLine;
    if (!SiteLinesHeld(site)) {
        return false;
    }
    Way *const w = Held(Physical(address) / kLineBytes);
    if (!w) {
        lastFetchLine = fetched;
        return false;
    }
    if (write) {
        w->dirty = 1;
        paths.Written(address, bytes);
    }
    const uint64_t decode = Pipeline(site.steps, port), plain = now + site.slot;
    extra = decode > plain ? static_cast<uint32_t>(decode - plain) : 0;
    SiteAfter(site, now + extra);
    return true;
}
inline bool Sh3Timing::SiteTakenHeld(const TimingSite &site, uint32_t target, uint64_t now, uint32_t &extra) {
    uint64_t decode;
    if (site.kind == TimingSite::kSlotDone) {
        if (from != site.from) [[unlikely]] {
            return false;
        }
        decode = nextDecode + site.own;
    } else {
        const uint64_t port = SiteCase(site);
        if (port >= 8 || !SiteLinesHeld(site)) [[unlikely]] {
            return false;
        }
        decode = Pipeline(site.steps, port);
    }
    extra = decode > now ? static_cast<uint32_t>(decode - now) : 0;
    from = target | 1;
    lastInsn = 0;
    lastTime = nextDecode = now + extra;
    lastLoad = site.load;
    return true;
}

} // namespace spelunk
