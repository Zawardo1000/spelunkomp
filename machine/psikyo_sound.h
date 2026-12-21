// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The sound side of Psikyo's first boards (machine/psikyo.h): a Z80 with 128 KB of program, its upper half seen 32 KB at
// a time, a latch the 68EC020 writes a byte into, which raises the Z80's NMI until the Z80 acknowledges it, and a Yamaha
// chip whose timers are the Z80's interrupt:
//
//   SH201B (Samurai Aces):           Z80 at 4 MHz, YM2610 at 8 MHz
//   SH302C (Gunbird):                Z80 at 8 MHz, YM2610 at 8 MHz
//   SH404 (Strikers 1945, Tengai):   Z80 at 8 MHz, YMF278B at 33.8688 MHz
//
// Everything is timed in the Z80's cycles. The board brings this side up to the CPU's time at fixed steps of the frame,
// and whenever the CPU writes to the latch or reads whether it waits.
//
// The chips are ymfm's (third_party/ymfm*: BSD-3-Clause, Aaron Giles). The maps, the clocks and the mix are as MAME's
// psikyo.cpp has them (BSD-3-Clause; Luca Elia, Olivier Galibert, Paul Priest): see THIRD_PARTY_NOTICES.md.
#pragma once

#include "z80.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace spelunk {

class Archive;

class PsikyoSound : public Z80Bus {
public:
    enum class Kind { Sh201b, Sh302c, Sh404 };

    PsikyoSound();
    ~PsikyoSound() override;

    Z80 z80;
    Z80::Mode z80Mode = Z80::Mode::Interpreter;
    std::vector<uint8_t> rom;             // the Z80's program
    std::vector<uint8_t> samples;         // the YM2610's ADPCM-A samples, or the YMF278B's
    std::vector<uint8_t> samplesB;        // the YM2610's ADPCM-B samples (none: the same ROM as the others)
    // The sound made: 16 bits, one channel, as many a second as the chip makes
    std::vector<int16_t> out;
    uint32_t SampleRate() const {
        return m_kind == Kind::Sh404 ? 44100 : 55556; // (33.8688 MHz / 768; 8 MHz / 144)
    }
    // Run-ahead: everything runs as ever (the CPU reads this side's answers), but no samples are kept
    bool held = false;

    // After the ROMs are loaded: which board, and the Z80 started
    void Reset(Kind kind);
    // Brings the Z80 and the chip up to the CPU's time (its 16 MHz cycles since reset)
    void RunTo(uint64_t cpuCycles);
    // A byte from the CPU: the latch, and the Z80's NMI if the last one has been acknowledged
    void Command(uint8_t value);
    bool CommandWaits() const {
        return m_latch.pending != 0;
    }

    void Serialize(Archive &ar);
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
        mix(&m_latch, sizeof m_latch);
    }
    // (for the tools) the Z80's memory as it sees it now, 64 KB; the commands taken, the writes to the chip and its
    // loudest sample
    void Image(std::vector<uint8_t> &image);
    uint64_t commands = 0, chipWrites = 0;
    int32_t peak = 0;

    // Z80Bus
    uint8_t Read(uint16_t address) override;
    void Write(uint16_t address, uint8_t value) override;
    uint8_t In(uint16_t port) override;
    void Out(uint16_t port, uint8_t value) override;

private:
    struct Chip;
    std::unique_ptr<Chip> m;
    Kind m_kind = Kind::Sh302c;
    std::vector<uint8_t> m_ram; // 2 KB at 7800 (SH201B); 512 bytes at 8000
    struct Latch {
        uint8_t value = 0, pending = 0, bank = 0, pad = 0;
    } m_latch;
    unsigned RamStart() const {
        return m_kind == Kind::Sh201b ? 0x7800 : 0x8000;
    }
    void ChipNow();
};

} // namespace spelunk
