// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The sound side of the boards Cave's hardware had before the YMZ280B (1994 to 1996): a Z80 with a program ROM of its
// own (16 KB always there, the rest a 16 KB bank at a time), an FM chip whose timers are the Z80's interrupt, and one
// or two OKI MSM6295s (machine/okim6295.h) whose sample ROMs it pages in halves of 128 KB.
//
//   Mazinger Z (1994):  Z80 at 4 MHz, YM2203 at 4 MHz, one OKI at 1.056 MHz
//   Air Gallet (1996):  Z80 at 8 MHz, YM2151 at 4 MHz, two OKIs at 2.112 MHz   (Sailor Moon's board)
//   Hotdog Storm (1996): Z80 at 4 MHz, YM2203 at 4 MHz, one OKI at 2 MHz
//   Battle Garegga (1996, Raizing's Toaplan 2 board: machine/toaplan2.h): Z80 at 4 MHz, YM2151 at 4 MHz, one OKI at
//     2 MHz whose ROM is paged in 64 KB banks as an NMK112 pages it (a GAL on this board). The chips are in the
//     Z80's memory, not on its ports; the 68000 writes a byte into a latch, which raises the Z80's interrupt until
//     the Z80 acknowledges it, and the two share the Z80's 8 KB of RAM (machine/toaplan2.h)
//   Sorcer Striker (1993, the same board, Mahoudai kind): Z80 at 4 MHz, YM2151 at 3.375 MHz, one OKI at 1 MHz whose
//     256 KB is not paged. No latch: the two talk through the shared RAM alone, and the Z80's interrupt is the
//     YM2151's timers. The Z80 waits while the YM2151 is busy, as the Raizing FPGA core has it
//   Armed Police Batrider (1998, the same board, Batrider kind): Z80 at 5.33 MHz, YM2151 at 4 MHz, two OKIs at
//     3.2 MHz, both paged as an NMK112 pages them, each its own 1 MB. The chips are on the Z80's ports. No shared RAM:
//     the 68000 writes two latches, each write raising the Z80's NMI and holding the 68000 until the Z80 answers (its
//     write to port 46); the Z80 writes two latches back, and raises the 68000's interrupt (level 4) through port 44
//   Battle Bakraid (1999, the same board, Bakraid kind): Batrider's Z80 and latches, a YMZ280B (machine/ymz280b.h) in
//     place of the YM2151 and the OKIs, 16 KB of RAM, and an interrupt every 12,000 of the Z80's cycles, held until
//     taken. The 68000 is held until the Z80 writes an answer (port 40 or 42), not until it acknowledges the NMI
//
// The 68000 writes a 16-bit command into a latch, which raises the Z80's NMI; the Z80 answers with bytes the 68000
// reads back in the order they were written (32 are kept, as MAME keeps them: the two sides talk closely).
//
// Everything is timed in the Z80's cycles: the FM chip's timers and samples, the OKIs' samples (500 cycles apart on
// both boards) and the output, one channel at 44,100 a second. The board brings this side up to the 68000's time at
// fixed steps of the frame and whenever the 68000 writes to it, never when it reads (machine/cave68k.h).
//
// The FM chips are ymfm's (third_party/ymfm*: BSD-3-Clause, Aaron Giles). The ports, the clocks, the latches and the
// mix are as MAME's cave.cpp has them (BSD-3-Clause, Luca Elia): see THIRD_PARTY_NOTICES.md.
#pragma once

#include "eeprom93c46.h"
#include "okim6295.h"
#include "../runtime/native_v25.h"
#include "v25.h"
#include "ymz280b.h"
#include "z80.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace spelunk {

class Archive;

class CaveZ80 : public Z80Bus {
public:
    enum class Kind { Mazinger, AirGallet, Hotdogst, Garegga, Mahoudai, Batrider, Bakraid, Batsugun, Vfive, Truxton2, Fixeight, Dogyuun };
    // (the boards whose sound is on a V25: Batsugun's, V-Five's, FixEight's, Dogyuun's)
    static bool IsV25(Kind kind) {
        return kind == Kind::Batsugun || kind == Kind::Vfive || kind == Kind::Fixeight || kind == Kind::Dogyuun;
    }
    // (Truxton II's board: no sound CPU; the 68000 drives the YM2151 and OKI directly)
    static bool IsDirect(Kind kind) {
        return kind == Kind::Truxton2;
    }
    // (their V25's clock: Batsugun's and FixEight's 16 MHz, Dogyuun's 12.5, V-Five's 10, each the board's 68000's own)
    static uint64_t V25Hz(Kind kind) {
        return kind == Kind::Vfive ? 10000000 : kind == Kind::Dogyuun ? 12500000 : 16000000;
    }

    CaveZ80();
    ~CaveZ80() override;

    Z80 z80;
    // How the Z80 is run: its translated code where there is some (runtime/native_z80.h), or the interpreter alone
    Z80::Mode z80Mode = Z80::Mode::Interpreter;
    std::vector<uint8_t> rom; // the Z80's program
    OkiPair oki;              // (its ROMs set by the board)
    Ymz280b ymz;              // (Battle Bakraid's: its ROM set by the board)
    // The sound made: 16 bits, one channel, 44,100 a second
    std::vector<int16_t> out;
    static constexpr uint32_t sampleRate = 44100;
    // Run-ahead: everything runs as ever (the 68000 reads this side's answers), but no samples are made
    bool held = false;

    // After the ROMs are loaded: which board, and the Z80 started (`cpuCycles`: the 68000's time, when the board is
    // reset by its watchdog and not at power on)
    void Reset(Kind kind, uint64_t cpuCycles = 0);
    // The Z80's cycles in a second, and how many of the 68000's cycles (16 MHz; the V25 boards' their own) one is
    uint64_t Hz() const {
        return IsV25(m_kind) ? V25Hz(m_kind) : IsDirect(m_kind) ? 16000000 : m_kind == Kind::AirGallet ? 8000000 : Batrider() ? 5333333 : 4000000;
    }
    // (the V25 and direct boards' 68000 runs at the same clock: one each)
    unsigned CpuCyclesPerCycle() const {
        return IsV25(m_kind) || IsDirect(m_kind) ? 1 : m_kind == Kind::AirGallet ? 2 : Batrider() ? 3 : 4;
    }
    // (Batsugun's board) the DIP switches the V25 reads at its ports (the board's: SW1, SW2, the region jumpers)
    const uint16_t *dips = nullptr;
    const uint32_t *system = nullptr; // (and the test switch, one of SW1's: kSysTest)
    // (FixEight's board) the player inputs the V25 reads in memory and the 93C46 EEPROM on its P0 port
    const uint32_t *inputs = nullptr;
    Eeprom93c46 *eeprom = nullptr;
    // (Batsugun's board) the V25 held in reset (bit 5 of the 68000's 20001D, 0), or let go and begun from its reset at
    // the 68000's time `cpuCycles`
    void HoldV25(bool hold, uint64_t cpuCycles);
    // Brings the Z80 and the chips up to the 68000's time (its cycles since reset)
    void RunTo(uint64_t cpuCycles);
    // (Truxton II's board: the 68000 drives the YM2151 and OKI directly)
    uint8_t DirectYmRead(uint8_t port, uint64_t cpuCycles, bool sideRun);
    void DirectYmWrite(uint8_t port, uint8_t value, uint64_t cpuCycles);
    uint8_t DirectOkiRead(uint64_t cpuCycles, bool sideRun);
    void DirectOkiWrite(uint8_t value, uint64_t cpuCycles);

    // --- the 68000's side ---
    // A command written: the latch, and the Z80's NMI if the last one has been read
    void Command(uint16_t value);
    // The Z80's answers: whether one waits, and the oldest (`ahead` further on; none there: 0xFF). Take removes it
    bool AnswerWaits(unsigned ahead = 0) const {
        return ahead < m_latches.count;
    }
    uint8_t Answer(unsigned ahead = 0) const {
        return AnswerWaits(ahead) ? m_latches.answers[(m_latches.first + ahead) & 31] : 0xFF;
    }
    void TakeAnswer();
    // (Battle Garegga's board) whether the latched byte waits to be acknowledged, and when the Z80 did (its cycles:
    // the acknowledging write, near the end of its 13-cycle LD (E00C),A)
    bool CommandWaits() const {
        return m_latches.pending != 0;
    }
    uint64_t AcknowledgedAt() const {
        return m_acknowledgedAt;
    }
    // (Armed Police Batrider's board) the 68000's latches: a byte written to latch 0 or 1 (and the NMI raised, the 68000
    // held until the Z80 answers: `nmi`), the Z80's two answers, and whether it has asked for the 68000's interrupt
    // since this was last asked (its time then, in the Z80's cycles)
    void BatriderLatch(int which, uint8_t value, bool nmi);
    // (Battle Bakraid's board) a byte to latch 0 or 1, the NMI raised; true if the 68000 is held until the Z80
    // answers (BakraidHolding): as the core has it, while neither answer has been written since its latch
    bool BakraidLatch(int which, uint8_t value);
    bool BakraidHolding() const {
        return m_holding;
    }
    uint64_t AnsweredAt() const {
        return m_acknowledgedAt;
    }
    uint8_t BatriderAnswer(int which) const {
        return m_latches.answers[which & 1];
    }
    bool TakeSoundIrq(uint64_t &at) {
        if (!m_soundIrq) {
            return false;
        }
        at = m_soundIrqAt;
        m_soundIrq = false;
        return true;
    }
    // (Battle Garegga's board) the Z80's RAM, which the 68000 reads and writes too (8 KB, at the Z80's C000)
    uint8_t *SharedRam() {
        return m_ram.data();
    }
    // (the V25 boards') a byte of the RAM the two share, which the V25's program is in, written by either
    void WriteSharedV25(uint32_t at, uint8_t value) {
        const uint8_t was = m_ram[at];
        m_ram[at] = value;
        v25Code.Written(*m_v25, at, was, value);
    }
    // The V25's translated code (runtime/native_v25.h)
    V25Program v25Code;
    bool HasV25() const {
        return m_v25 != nullptr;
    }
    // (Kingdom Grandprix's board) which 256 KB half of the OKI's ROM it sees
    void SetOkiHalf(unsigned half) {
        for (int bank = 0; bank < 4; bank++) {
            oki.SetBank(bank, static_cast<uint8_t>(half * 4 + bank));
        }
    }

    void Serialize(Archive &ar);
    // (for a hash of the board: what this side holds that decides what it does next)
    template <typename Mix>
    void Hash(Mix &&mix) const {
        mix(m_ram.data(), m_ram.size());
        mix(&z80.pc, sizeof z80.pc);
        mix(z80.r, sizeof z80.r);
        mix(&z80.f, sizeof z80.f);
        mix(&z80.sp, sizeof z80.sp);
        mix(&z80.ix, sizeof z80.ix);
        mix(&z80.iy, sizeof z80.iy);
        mix(&z80.cycles, sizeof z80.cycles);
        mix(&m_latches, sizeof m_latches);
        if (m_v25) {
            mix(&m_v25->clocks, sizeof m_v25->clocks);
            mix(&m_v25Held, sizeof m_v25Held);
        }
    }
    // (for the tools) the Z80's memory as it sees it now, 64 KB; and how many commands and answers there have been
    void Image(std::vector<uint8_t> &image);
    uint64_t commands = 0, answers = 0;
    // (and the Z80's writes to the FM chip and to the OKIs, with the loudest sample each has made: before the mix)
    uint64_t fmWrites = 0, okiWrites = 0;
    int32_t fmPeak = 0, okiPeak = 0;

    // Z80Bus
    uint8_t Read(uint16_t address) override;
    void Write(uint16_t address, uint8_t value) override;
    uint8_t In(uint16_t port) override;
    void Out(uint16_t port, uint8_t value) override;

private:
    struct Chips;
    std::unique_ptr<Chips> m;
    Kind m_kind = Kind::Mazinger;
    // (Battle Bakraid's: the answers written since the 68000's latches, the 68000 held, and the Z80's next interrupt)
    uint8_t m_acks = 3;
    bool m_holding = false;
    int m_holdingOn = 0;
    uint64_t m_nextTick = 0;
    static constexpr uint64_t kBakraidTick = 12000;
    bool Batrider() const {
        return m_kind == Kind::Batrider || m_kind == Kind::Bakraid;
    }
    void Lines() {
        if (m_kind != Kind::Bakraid) {
            z80.SetInterruptLine(IrqLine());
        }
    }
    void BakraidRunTo(uint64_t to);
    void BakraidChip();
    uint8_t BakraidIn(uint8_t port);
    void BakraidOut(uint8_t port, uint8_t value);
    uint64_t m_acknowledgedAt = 0;
    bool m_soundIrq = false;
    uint64_t m_soundIrqAt = 0;
    std::vector<uint8_t> m_ram; // 8 KB (Mazinger Z: 2 KB at C000 and 2 KB at F800)
    struct Latches {
        uint16_t command = 0;
        uint8_t pending = 0; // (the command has not been read: the NMI line is up)
        uint8_t bank = 0;
        uint8_t answers[32] = {};
        uint8_t first = 0, count = 0;
        uint8_t pad[2] = {};
    } m_latches;
    int RamAt(uint16_t address) const;
    bool IrqLine() const;
    // (Raizing's boards: Battle Garegga's, and Sorcer Striker's, which MAME calls Mahou Daisakusen's)
    bool Raizing() const {
        return m_kind == Kind::Garegga || m_kind == Kind::Mahoudai;
    }
    uint8_t BatriderIn(uint8_t port);
    void SoundIrq();
    void BatriderOut(uint8_t port, uint8_t value);
    uint8_t GareggaRead(uint16_t address);
    void GareggaWrite(uint16_t address, uint8_t value);
    // (Batsugun's board: the V25, its memory and ports as the board wires them)
    struct V25Side : V25Bus {
        CaveZ80 &side;
        explicit V25Side(CaveZ80 &side) : side(side) {}
        uint8_t Read8(uint32_t address) override;
        void Write8(uint32_t address, uint8_t value) override;
        uint8_t ReadPort(int which) override;
        void WritePort(int which, uint8_t value) override;
    };
    V25Side m_v25Bus{*this};
    std::unique_ptr<V25> m_v25;
    bool m_v25Held = true;
    void BatsugunRunTo(uint64_t to);
};

} // namespace spelunk
