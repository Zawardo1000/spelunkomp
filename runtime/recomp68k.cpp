// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp; from cps2recomp: https://github.com/tmcleroy/cps2recomp
//
// Running the 68000: the loop around translated code and the interpreter (M68K::Run).
//
// Time and interrupts are looked at only where a block starts (or at any instruction that has no
// translation). The interpreter can be run the same way (Mode::Blocks), and then does exactly what the
// translated code does, cycle for cycle: that is what translated code is checked against.
#include "native68k.h"

#include "../machine/m68k_execute.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>

namespace spelunk {

namespace {
    // By address / 2: the routine a block starting there is in; whether a block starts there; whether the
    // instruction there is inside a translated block
    struct Tables {
        std::vector<NativeFn> fn;
        std::vector<const NativeEntry *> entry;
        std::vector<NativeFn> step; // (the instruction there by itself)
        std::vector<uint8_t> covered;
        // Addresses below `limit` are in the tables, and so are those from `farBase` to before `farEnd`, after them: a second
        // ROM's, far above the first (Mazinger Z's), without the empty space between them
        uint32_t limit = 0, farBase = 0, farEnd = 0;
        static constexpr uint32_t kFar = 0x100000; // (this much without a block or an instruction: the space between two ROMs)
        // Where the address is in the tables; the last place, where nothing is, for one that is not in them
        size_t Place(uint32_t pc) const {
            if (pc & 1) {
                return fn.size() - 1;
            }
            if (pc < limit) {
                return pc / 2;
            }
            return pc >= farBase && pc < farEnd ? (limit + (pc - farBase)) / 2 : fn.size() - 1;
        }
        Tables() {
            std::vector<std::pair<uint32_t, uint32_t>> parts;
            for (size_t n = 0; n < kNativeCode.rangeCount; n++) {
                parts.push_back({kNativeCode.ranges[n].start, kNativeCode.ranges[n].end});
            }
            for (size_t n = 0; n < kNativeCode.entryCount; n++) {
                parts.push_back({kNativeCode.entries[n].address, kNativeCode.entries[n].address + 2});
            }
            for (size_t n = 0; n < kNativeCode.stepCount; n++) {
                parts.push_back({kNativeCode.steps[n].address, kNativeCode.steps[n].address + 2});
            }
            std::sort(parts.begin(), parts.end());
            for (const auto &[start, end] : parts) {
                if (!farEnd && start < limit + kFar) {
                    limit = std::max(limit, end);
                } else {
                    farBase = farEnd ? farBase : start;
                    farEnd = std::max(farEnd, end);
                }
            }
            limit = (limit + 1) & ~1u;
            const size_t places = (limit + (farEnd - farBase)) / 2 + 2; // (the last one stays empty)
            fn.assign(places, nullptr);
            step.assign(places, nullptr);
            for (size_t n = 0; n < kNativeCode.stepCount; n++) {
                step[Place(kNativeCode.steps[n].address)] = kNativeCode.steps[n].fn;
            }
            covered.assign(places, 0);
            entry.assign(places, nullptr);
            for (size_t n = 0; n < kNativeCode.entryCount; n++) {
                fn[Place(kNativeCode.entries[n].address)] = kNativeCode.entries[n].fn;
                entry[Place(kNativeCode.entries[n].address)] = &kNativeCode.entries[n];
            }
            for (size_t n = 0; n < kNativeCode.rangeCount; n++) {
                for (uint32_t at = kNativeCode.ranges[n].start; at < kNativeCode.ranges[n].end; at += 2) {
                    covered[Place(at)] = 1;
                }
            }
        }
        NativeFn At(uint32_t pc) const {
            return fn[Place(pc)];
        }
        NativeFn Step(uint32_t pc) const {
            return step[Place(pc)];
        }
        // The block at the CPU's place, if it is sure to end before `until`: it takes less time than is left, and all it reads
        // and writes is work RAM and (reads) the program, which translated code reaches without the board: nothing there
        // holds the CPU or moves an interrupt's line
        const NativeEntry *Sure(const M68K &c, uint64_t until) const {
            const NativeEntry *e = entry[Place(c.pc)];
            if (!e || !e->sure.most || c.cycles + e->sure.most * (1 + c.busWait) >= until) {
                return nullptr;
            }
            const auto &sure = e->sure;
            auto held = [&](uint32_t low, uint32_t high, bool program) {
                return (low >= c.ramBase && high <= c.ramBase + c.ramSize) || (program && high <= c.romSize);
            };
            if ((sure.writeHigh && !held(sure.writeLow, sure.writeHigh, false)) || (sure.readHigh && !held(sure.readLow, sure.readHigh, true))) {
                return nullptr;
            }
            for (unsigned n = 0, left = sure.reads | sure.writes | sure.far; left; n++, left >>= 1) {
                const uint32_t at = c.a[n] & 0xFFFFFF, more = (sure.far >> n & 1) ? 0x8000 + 128 : 0;
                const uint32_t below = (n == 7 ? sure.stackBelow : sure.below) + more, above = (n == 7 ? sure.stackAbove : sure.above) + more;
                if ((left & 1) && (at < below || !held(at - below, at + above, !(sure.writes >> n & 1)))) {
                    return nullptr;
                }
            }
            return e;
        }
        // Inside a block, not at its start: time is not looked at here
        bool Inside(uint32_t pc) const {
            const size_t place = Place(pc);
            return covered[place] && !fn[place];
        }
    };
    const Tables &GetTables() {
        static const Tables tables;
        return tables;
    }

    struct Hook {
        uint32_t address;
        const char *name;
        HookFn fn;
    };
    std::vector<Hook> g_hooks;
    std::vector<uint16_t> g_hooked; // by address / 2: the hook's number + 1
    bool g_hooksChecked = false;

    // Translated code only stops by at the hooks the translator knew of
    void CheckHooks() {
        g_hooksChecked = true;
        for (const Hook &hook : g_hooks) {
            bool known = false;
            for (size_t n = 0; n < kNativeCode.hookCount; n++) {
                known = known || kNativeCode.hooks[n] == hook.address;
            }
            if (!known && GetTables().At(hook.address)) {
                fprintf(stderr, "the hook %s at %06X was added after the game's code was translated: translate again\n", hook.name, hook.address);
                exit(1);
            }
            if (!known && GetTables().Inside(hook.address)) {
                fprintf(stderr, "the hook %s is at %06X, which is not where a block starts\n", hook.name, hook.address);
                exit(1);
            }
        }
    }
} // namespace

namespace native {
    void NotHere(M68K &c, uint32_t routine) {
        fprintf(stderr, "translated routine %06X entered at %06X, where it has no block\n", routine, c.pc);
        abort();
    }
} // namespace native

void AddHook(uint32_t address, const char *name, HookFn fn) {
    g_hooks.push_back({address, name, fn});
    if (g_hooked.size() <= address / 2) {
        g_hooked.resize(address / 2 + 1, 0);
    }
    g_hooked[address / 2] = static_cast<uint16_t>(g_hooks.size());
    g_hooksChecked = false;
}

void ClearHooks() {
    g_hooks.clear();
    g_hooked.clear();
}

bool RunHook(M68K &c, uint32_t address) {
    if (address / 2 >= g_hooked.size() || (address & 1) || !g_hooked[address / 2]) {
        return false;
    }
#ifdef SPELUNK_CHECK68K
    if (check::side) {
        return false; // (the run loop has asked the hook already)
    }
#endif
    c.pc = address; // (translated code does not keep it as it goes: a hook sees where it is)
    return g_hooks[g_hooked[address / 2] - 1].fn(c);
}

// The game's routine at `address`, called from C++: run until it returns to a place that is nowhere
void M68K::CallGuest(uint32_t address) {
    constexpr uint32_t kNowhere = 0x00FEDCBA & ~1u;
    const Tables &tables = GetTables();
    const uint64_t keptBudget = budget;
    const unsigned keptDepth = depth;
    budget = ~0ull;
    Push32(kNowhere);
    pc = address;
    for (uint64_t n = 0; pc != kNowhere; n++) {
        if (n > 50000000) {
            fprintf(stderr, "the game's routine at %06X, called from C++, did not come back (it must not wait for anything)\n", address);
            exit(1);
        }
        if (!g_hooked.empty() && RunHook(*this, pc)) {
            continue;
        }
#ifndef SPELUNK_CHECK68K
        if (const NativeFn fn = tables.At(pc)) {
            depth = 0;
            fn(*this);
            continue;
        }
#else
        (void)tables;
#endif
        m_cycles = 0;
        ExecuteOne();
        cycles += m_cycles;
    }
    budget = keptBudget;
    depth = keptDepth;
}

bool HasNativeCode() {
    return kNativeCode.entryCount != 0;
}

void M68K::Record(uint32_t address) {
    if (recording && InProgram(address) && !(address & 1) && !GetTables().At(address)) {
        newEntries.push_back(address);
        if (newEntries.size() > 100000) {
            // (kept small: the same places come again and again)
            std::sort(newEntries.begin(), newEntries.end());
            newEntries.erase(std::unique(newEntries.begin(), newEntries.end()), newEntries.end());
        }
    }
}

void M68K::RecordStep(uint32_t address) {
    if (recording && !is020 && InProgram(address) && !(address & 1)) {
        newEntries.push_back(address | kStepPlace);
        if (newEntries.size() > 100000) {
            std::sort(newEntries.begin(), newEntries.end());
            newEntries.erase(std::unique(newEntries.begin(), newEntries.end()), newEntries.end());
        }
    }
}

namespace native {
    uint32_t BusRead8(M68K &c, uint32_t address) {
        c.DataWait(address, false);
        return c.bus.Read8(address);
    }
    uint32_t BusRead16(M68K &c, uint32_t address) {
        c.DataWait(address, false);
        return c.bus.Read16(address);
    }
    void BusWrite8(M68K &c, uint32_t address, uint32_t value) {
        c.DataWait(address, true);
        c.bus.Write8(address, static_cast<uint8_t>(value));
    }
    void BusWrite16(M68K &c, uint32_t address, uint32_t value) {
        c.DataWait(address, true);
        c.bus.Write16(address, static_cast<uint16_t>(value));
    }
} // namespace native

void M68K::Run(uint64_t until, Mode mode, bool exact) {
    const Tables &tables = GetTables();
    budget = until;
    m_stopAt = ~uint64_t{0};
    // (the interpreter stops by anywhere: a development trace may hook what it likes there)
    if (!g_hooksChecked && mode == Mode::Native) {
        CheckHooks();
    }
    if (mode == Mode::Check) {
        RunChecked(until, exact);
        return;
    }
    for (;;) {
        // (an interrupt can only have become takable since the last look where the loop is come back to:
        // the lines change between runs, and instructions that change the mask end their block and leave
        // their routine)
        if (TakeInterrupt()) {
            cycles += InterruptTime();
            Record(pc);
        }
        if (m_stopAt < until) {
            until = m_stopAt;
            exact = true;
        }
        budget = until;
        if (cycles >= until) {
            return;
        }
        if (stopped) {
            cycles = until;
            return;
        }
        // An instruction at a time where each one's time counts: the last stretch of an exact run, and while an
        // interrupt waits for an instruction's last prefetch (the interpreter and translated code alike)
        const bool single = (exact && cycles + exactTail >= until) || InterruptWaiting();
        if (keepHistory) {
            Remember(pc);
        }
        if (mode == Mode::Native && !single) {
            if (const NativeFn fn = tables.At(pc)) {
                depth = 0;
                if (exact) {
                    budget = until > exactTail ? until - exactTail : 0;
                }
                fn(*this);  // (which stops by at hooks itself)
                Record(pc); // (where translated code came out, if no block starts there)
                m_lastTail = 4;
                continue;
            }
        }
        // (but for a block that is sure to end before `until`: translated code there too)
        if (mode == Mode::Native && single && !InterruptWaiting()) {
            if (const NativeEntry *e = tables.Sure(*this, until)) {
                budget = cycles + 1; // (this block alone, and no call out of it)
                depth = native::kMaxDepth;
                e->fn(*this);
                Record(pc);
                m_lastTail = 4;
                continue;
            }
        }
        if (!g_hooked.empty() && RunHook(*this, pc)) {
            m_lastTail = 4;
            continue;
        }
        // One instruction, translated by itself where it is, else by the interpreter; on through the rest of a block when
        // inside one
        do {
            if (keepHistory) {
                Remember(pc);
            }
            if (const NativeFn step = mode == Mode::Native ? tables.Step(pc) : nullptr) {
                step(*this);
            } else {
                m_cycles = 0;
                m_jumped = false;
                if (mode == Mode::Native) {
                    RecordStep(pc);
                }
                ExecuteOne();
                cycles += m_cycles;
                interpreted++;
            }
            if (m_jumped) {
                Record(pc); // (a computed jump, a return, an exception: a place the translator should start from)
            }
        } while (mode != Mode::Interpreter && !single && !stopped && !Returned() && tables.Inside(pc));
        if (mode != Mode::Interpreter && !single) {
            m_lastTail = 4; // (as after translated code, which does not tell)
        }
    }
}

#ifndef SPELUNK_CHECK68K
void M68K::RunChecked(uint64_t, bool) {
    fprintf(stderr, "this build cannot check translated code (build with -DCHECK68K=ON)\n");
    exit(1);
}
uint64_t BlocksChecked() {
    return 0;
}
uint64_t BlocksUnsure() {
    return 0;
}
void SetCheckContinue(bool) {}
uint64_t BlocksMismatched() {
    return 0;
}
const std::vector<CheckMismatch> &CheckMismatches() {
    static const std::vector<CheckMismatch> none;
    return none;
}
#else

namespace {
    struct Access {
        uint32_t address;
        uint8_t size;
        uint32_t value;
        bool operator==(const Access &) const = default;
    };
    std::vector<Access> g_nativeWrites, g_interpreterWrites;
    // The side run read a chip it had written to (its writes are only noted, so what it read is not what the chip
    // would say): the block is run but not compared
    bool g_sideUnsure = false;
    uint64_t g_blocksUnsure = 0;
    uint64_t g_blocksChecked = 0;
    uint64_t g_sureBlocks = 0; // (of them, those in the last stretch before an interrupt)
    bool g_sureRun = false;    // (one of those runs: all it reads and writes must be work RAM or, read, the program)
    void HeldToRam(const M68K &c, uint32_t address, unsigned size, bool write) {
        const uint32_t end = address + M68K::kBytes[size];
        if (g_sureRun && !(address >= c.ramBase && end <= c.ramBase + c.ramSize) && (write || end > c.romSize)) {
            fprintf(stderr, "a block sure to stay in work RAM just before an interrupt %s %06X, near %06X\n", write ? "wrote" : "read", address, c.pc);
            _Exit(3);
        }
    }
    // (--json: every block that differed, and whether the check keeps going after one)
    std::vector<CheckMismatch> g_mismatches;
    bool g_checkContinue = false;

    uint32_t RawRead(M68K &c, uint32_t address, unsigned size) {
        if (native::kOddWords && size && (address & 1)) {
            uint32_t value = 0;
            for (uint32_t i = 0; i < M68K::kBytes[size]; i++) {
                value = (value << 8) | c.bus.Read8((address + i) & 0xFFFFFF);
            }
            return value;
        }
        switch (size) {
        case 0: return c.bus.Read8(address & 0xFFFFFF);
        case 1: return c.bus.Read16(address & 0xFFFFFE);
        default: {
            const uint32_t high = c.bus.Read16(address & 0xFFFFFE);
            return (high << 16) | c.bus.Read16((address + 2) & 0xFFFFFE);
        }
        }
    }

    // The bytes of the side run's own writes that cover a read
    uint32_t Overlay(M68K &c, uint32_t address, unsigned size, uint32_t value) {
        const uint32_t bytes = M68K::kBytes[size];
        for (const Access &w : g_nativeWrites) {
            const uint32_t wBytes = M68K::kBytes[w.size];
            for (uint32_t i = 0; i < bytes; i++) {
                const uint32_t at = (address + i) & 0xFFFFFF;
                const uint32_t offset = (at - w.address) & 0xFFFFFF;
                if (offset < wBytes) {
                    const uint32_t byte = (w.value >> ((wBytes - 1 - offset) * 8)) & 0xFF;
                    const unsigned shift = (bytes - 1 - i) * 8;
                    value = (value & ~(0xFFu << shift)) | (byte << shift);
                }
            }
        }
        return value;
    }
} // namespace

namespace native {
    uint32_t CheckRead(M68K &c, uint32_t address, unsigned size) {
        address &= size == 0 ? 0xFFFFFF : kWordMask;
        HeldToRam(c, address, size, false);
        const uint32_t value = RawRead(c, address, size);
        if (c.bus.sideReadUnsure) {
            c.bus.sideReadUnsure = false;
            g_sideUnsure = true;
        }
        if (g_nativeWrites.empty()) {
            return value;
        }
        if (!c.bus.IsMemory(address)) {
            for (const Access &w : g_nativeWrites) {
                g_sideUnsure = g_sideUnsure || c.bus.SameChip(w.address, address);
            }
            return value;
        }
        return Overlay(c, address, size, value);
    }
    void CheckWrite(M68K &c, uint32_t address, unsigned size, uint32_t value) {
        address &= size == 0 ? 0xFFFFFF : kWordMask;
        HeldToRam(c, address, size, true);
        if (kOddWords && size && (address & 1)) { // (a byte at a time, as the interpreter)
            for (uint32_t i = 0; i < M68K::kBytes[size]; i++) {
                CheckWrite(c, address + i, 0, value >> ((M68K::kBytes[size] - 1 - i) * 8));
            }
            return;
        }
        g_nativeWrites.push_back({address, static_cast<uint8_t>(size), value & M68K::kMask[size]});
    }
    uint32_t WaitedCheckRead(M68K &c, uint32_t address, unsigned size) {
        c.DataWait(address, false);
        if (size == 2) {
            c.accessInto += 4;
            c.DataWait(address + 2, false);
        }
        return CheckRead(c, address, size);
    }
    void WaitedCheckWrite(M68K &c, uint32_t address, unsigned size, uint32_t value) {
        c.DataWait(address, true);
        if (size == 2) {
            c.accessInto += 4;
            c.DataWait(address + 2, true);
        }
        CheckWrite(c, address, size, value);
    }
} // namespace native

// The check's two hooks in the interpreter's memory access (m68k.cpp): during the side run the interpreter
// (doing a rare instruction for translated code) reads and writes as translated code does; during the real
// run its writes are noted as well as done
namespace check {
    bool side = false, noting = false;
    void Note(uint32_t address, unsigned size, uint32_t value) {
        if (size == 2) {
            g_interpreterWrites.push_back({address & 0xFFFFFE, 1, value >> 16});
            g_interpreterWrites.push_back({(address + 2) & 0xFFFFFE, 1, value & 0xFFFF});
        } else {
            g_interpreterWrites.push_back({address & (size == 0 ? 0xFFFFFFu : 0xFFFFFEu), static_cast<uint8_t>(size), value & M68K::kMask[size]});
        }
    }
} // namespace check

uint64_t BlocksChecked() {
    return g_blocksChecked;
}

uint64_t BlocksUnsure() {
    return g_blocksUnsure;
}

void SetCheckContinue(bool on) {
    g_checkContinue = on;
}

uint64_t BlocksMismatched() {
    return static_cast<uint64_t>(g_mismatches.size());
}

const std::vector<CheckMismatch> &CheckMismatches() {
    return g_mismatches;
}

void M68K::RunChecked(uint64_t until, bool exact) {
    const Tables &tables = GetTables();
    struct Regs {
        uint32_t d[8], a[8], otherSP, pc;
        bool c, v, z, n, x, supervisor, trace, stopped;
        uint8_t mask;
        uint64_t cycles;
        bool operator==(const Regs &) const = default;
    };
    auto save = [&]() {
        Regs r;
        memcpy(r.d, d, sizeof(d));
        memcpy(r.a, a, sizeof(a));
        r.otherSP = otherSP;
        r.pc = pc;
        r.c = flagC, r.v = flagV, r.z = flagZ, r.n = flagN, r.x = flagX;
        r.supervisor = supervisor, r.trace = trace, r.stopped = stopped;
        r.mask = interruptMask;
        r.cycles = cycles;
        return r;
    };
    auto load = [&](const Regs &r) {
        memcpy(d, r.d, sizeof(d));
        memcpy(a, r.a, sizeof(a));
        otherSP = r.otherSP;
        pc = r.pc;
        flagC = r.c, flagV = r.v, flagZ = r.z, flagN = r.n, flagX = r.x;
        supervisor = r.supervisor, trace = r.trace, stopped = r.stopped;
        interruptMask = r.mask;
        cycles = r.cycles;
    };
    for (;;) {
        if (TakeInterrupt()) {
            cycles += InterruptTime();
        }
        if (m_stopAt < until) {
            until = m_stopAt;
            exact = true;
        }
        budget = until; // (a line raised by the last block's writes has been looked at)
        if (cycles >= until) {
            return;
        }
        if (stopped) {
            cycles = until;
            return;
        }
        const bool single = (exact && cycles + exactTail >= until) || InterruptWaiting(); // (as Run)
        if (!g_hooked.empty() && RunHook(*this, pc)) {
            m_lastTail = 4;
            continue;
        }
        // (the last stretch: a block Run would do translated there must end in the time it was said to take, before `until`,
        // with no interrupt come up in it. Its translation is compared where the block runs elsewhere, as here)
        const NativeEntry *sure = single && !InterruptWaiting() ? tables.Sure(*this, until) : nullptr;
        const NativeFn fn = sure ? sure->fn : single ? tables.Step(pc) : tables.At(pc);
        const uint32_t tailBefore = m_lastTail;
        uint32_t nativeTail = 0;
        Regs before = save(), native;
        if (fn) {
            // The translated block on the side: its writes go to a list, nothing else changes
            g_nativeWrites.clear();
            g_sideUnsure = false;
            depth = 0;
            bus.sideRun = true;
            bus.sideRuns++;
            check::side = true;
            g_sureRun = sure != nullptr;
            fn(*this);
            check::side = false;
            g_sureRun = false;
            bus.sideRun = false;
            nativeTail = m_lastTail;
            m_lastTail = tailBefore;
            native = save();
            load(before);
        }
        g_interpreterWrites.clear();
        check::noting = true;
        const uint64_t heldBefore = boardHeld;
        // (a computed jump ends the block, also when it goes to a place inside another that no run has seen entered there)
        do {
            m_cycles = 0;
            m_jumped = false;
            ExecuteOne();
            cycles += m_cycles;
        } while ((!single || sure) && !stopped && !m_jumped && !Returned() && tables.Inside(pc));
        if (sure) {
            if (!g_sureBlocks++) {
                atexit([] {
                    fprintf(stderr, "%llu blocks just before an interrupt, all ended in time\n", static_cast<unsigned long long>(g_sureBlocks));
                });
            }
            if (cycles >= until || cycles - before.cycles > sure->sure.most * (1 + busWait) || InterruptWaiting() || boardHeld != heldBefore) {
                fprintf(stderr, "block %06X was sure to end before an interrupt, and did not: %llu cycles (%u at most), %lld to the interrupt\n",
                        before.pc, static_cast<unsigned long long>(cycles - before.cycles), sure->sure.most,
                        static_cast<long long>(until - before.cycles));
                _Exit(3);
            }
        }
        if (!single || sure) {
            m_lastTail = 4;
        }
        check::noting = false;
        if (!fn) {
            continue;
        }
        if (g_sideUnsure) {
            g_blocksUnsure++;
            continue;
        }
        g_blocksChecked++;
        if (single && !sure && nativeTail != m_lastTail) {
            fprintf(stderr, "the instruction at %06X looks at the interrupt lines %u cycles before its end, translated %u\n", before.pc,
                    m_lastTail, nativeTail);
            _Exit(3);
        }
        // (the interpreter writes a long word as two words; put the translated code's the same way)
        std::vector<Access> split;
        for (const Access &w : g_nativeWrites) {
            if (w.size == 2) {
                split.push_back({w.address, 1, w.value >> 16});
                split.push_back({(w.address + 2) & 0xFFFFFE, 1, w.value & 0xFFFF});
            } else {
                split.push_back(w);
            }
        }
        const Regs after = save();
        native.cycles += boardHeld - heldBefore;
        if (!(native == after) || split != g_interpreterWrites) {
            fprintf(stderr, "translated block at %06X differs from the interpreter (after %llu blocks checked)\n", before.pc,
                    static_cast<unsigned long long>(g_blocksChecked));
            auto show = [](const char *name, const Regs &r) {
                fprintf(stderr, "  %-12s pc %06X cycles +%llu  ccr %c%c%c%c%c mask %d%s\n", name, r.pc, static_cast<unsigned long long>(r.cycles),
                        r.x ? 'X' : '-', r.n ? 'N' : '-', r.z ? 'Z' : '-', r.v ? 'V' : '-', r.c ? 'C' : '-', r.mask, r.stopped ? " stopped" : "");
                fprintf(stderr, "    d");
                for (uint32_t v : r.d) {
                    fprintf(stderr, " %08X", v);
                }
                fprintf(stderr, "\n    a");
                for (uint32_t v : r.a) {
                    fprintf(stderr, " %08X", v);
                }
                fprintf(stderr, "\n");
            };
            Regs b = before, n = native, i = after;
            n.cycles -= before.cycles;
            i.cycles -= before.cycles;
            b.cycles = 0;
            auto toCheck = [](const Regs &r) {
                CheckRegs out;
                memcpy(out.d, r.d, sizeof(out.d));
                memcpy(out.a, r.a, sizeof(out.a));
                out.otherSP = r.otherSP;
                out.pc = r.pc;
                out.c = r.c, out.v = r.v, out.z = r.z, out.n = r.n, out.x = r.x;
                out.supervisor = r.supervisor, out.trace = r.trace, out.stopped = r.stopped;
                out.mask = r.mask;
                out.cycles = r.cycles;
                return out;
            };
            auto toCheckWrites = [](const std::vector<Access> &writes) {
                std::vector<CheckWrite> out;
                out.reserve(writes.size());
                for (const Access &w : writes) {
                    out.push_back(CheckWrite{w.address, w.value, w.size});
                }
                return out;
            };
            CheckMismatch mismatch;
            mismatch.index = g_blocksChecked;
            mismatch.pc = before.pc;
            mismatch.before = toCheck(b);
            mismatch.expected = toCheck(i);
            mismatch.got = toCheck(n);
            mismatch.expectedWrites = toCheckWrites(g_interpreterWrites);
            mismatch.gotWrites = toCheckWrites(split);
            // (the first field that differs, in a fixed order; writes when the registers and flags agree)
            mismatch.firstDifference = [&]() -> std::string {
                for (int r = 0; r < 8; r++) {
                    if (mismatch.expected.d[r] != mismatch.got.d[r]) return "d" + std::to_string(r);
                }
                for (int r = 0; r < 8; r++) {
                    if (mismatch.expected.a[r] != mismatch.got.a[r]) return "a" + std::to_string(r);
                }
                if (mismatch.expected.otherSP != mismatch.got.otherSP) return "otherSP";
                if (mismatch.expected.pc != mismatch.got.pc) return "pc";
                if (mismatch.expected.c != mismatch.got.c) return "c";
                if (mismatch.expected.v != mismatch.got.v) return "v";
                if (mismatch.expected.z != mismatch.got.z) return "z";
                if (mismatch.expected.n != mismatch.got.n) return "n";
                if (mismatch.expected.x != mismatch.got.x) return "x";
                if (mismatch.expected.supervisor != mismatch.got.supervisor) return "supervisor";
                if (mismatch.expected.trace != mismatch.got.trace) return "trace";
                if (mismatch.expected.stopped != mismatch.got.stopped) return "stopped";
                if (mismatch.expected.mask != mismatch.got.mask) return "mask";
                if (mismatch.expected.cycles != mismatch.got.cycles) return "cycles";
                if (mismatch.expectedWrites.size() != mismatch.gotWrites.size()) return "writes";
                for (size_t k = 0; k < mismatch.expectedWrites.size(); k++) {
                    const CheckWrite &e = mismatch.expectedWrites[k], &w = mismatch.gotWrites[k];
                    if (e.address != w.address || e.size != w.size || e.value != w.value) return "writes";
                }
                return "unknown";
            }();
            g_mismatches.push_back(std::move(mismatch));
            show("before", b);
            show("interpreter", i);
            show("translated", n);
            auto list = [](const char *name, const std::vector<Access> &writes) {
                fprintf(stderr, "  %s writes:", name);
                for (const Access &w : writes) {
                    fprintf(stderr, " %06X.%c=%X", w.address, "bwl"[w.size], w.value);
                }
                fprintf(stderr, "\n");
            };
            list("interpreter", g_interpreterWrites);
            list("translated", split);
            if (!g_checkContinue) {
                exit(3);
            }
        }
    }
}
#endif

} // namespace spelunk
