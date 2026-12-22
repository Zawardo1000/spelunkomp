// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The sound side of Taito's F2 board (machine/taitof2.h): a Z80 at 4 MHz with 64 KB of program (its first 16 KB always
// there, and 16 KB of it at a time at 4000) and 8 KB of RAM, a YM2610 at 8 MHz whose timers are the Z80's interrupt, and
// a TC0140SYT between it and the 68000: two bytes each way, passed a nibble at a time, the 68000's raising the Z80's NMI
// when the Z80 lets them.
//
// Everything is timed in the Z80's cycles. The board brings this side up to the CPU's time at fixed steps of the frame,
// and whenever the CPU uses the link.
//
// The chip is ymfm's (third_party/ymfm*: BSD-3-Clause, Aaron Giles). The map, the link and the mix are as MAME's
// taito_f2.cpp and taitosnd.cpp have them (BSD-3-Clause): see THIRD_PARTY_NOTICES.md.
#pragma once

#include "z80.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace spelunk {

class Archive;

class TaitoF2Sound : public Z80Bus {
public:
    TaitoF2Sound();
    ~TaitoF2Sound() override;

    Z80 z80;
    Z80::Mode z80Mode = Z80::Mode::Interpreter;
    std::vector<uint8_t> rom;     // the Z80's program
    std::vector<uint8_t> samples; // the YM2610's, ADPCM-A's and ADPCM-B's alike
    // The sound made: 16 bits, one channel, as many a second as the chip makes
    std::vector<int16_t> out;
    uint32_t SampleRate() const {
        return 55556; // (8 MHz / 144)
    }
    // Run-ahead: everything runs as ever (the CPU reads this side's answers), but no samples are kept
    bool held = false;

    // After the ROMs are loaded: the Z80 started
    void Reset();
    // Brings the Z80 and the chip up to the CPU's time (its 12 MHz cycles since reset)
    void RunTo(uint64_t cpuCycles);
    // The 68000's side of the link: which nibble (or the status, 4), then the nibble
    void LinkIndex(uint8_t value) {
        m_link.mainIndex = value & 15;
    }
    void LinkWrite(uint8_t value);
    uint8_t LinkRead();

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
        mix(&m_link, sizeof m_link);
    }
    // (for the tools) the Z80's memory as it sees it now, 64 KB; the bytes sent to it, the writes to the chip and its
    // loudest sample
    void Image(std::vector<uint8_t> &image);
    uint64_t commands = 0, chipWrites = 0;
    int32_t peak = 0;

    // Z80Bus
    uint8_t Read(uint16_t address) override;
    void Write(uint16_t address, uint8_t value) override;
    bool ChangesMapping(uint16_t address) override {
        return address == 0xF200;
    }
    uint32_t Mapping() override {
        return m_link.bank;
    }
    void SetMapping(uint32_t mapping) override {
        m_link.bank = static_cast<uint8_t>(mapping);
    }

private:
    struct Chip;
    std::unique_ptr<Chip> m;
    std::vector<uint8_t> m_ram;
    struct Link {
        uint8_t toZ80[4] = {}, toMain[4] = {}; // (a nibble each)
        uint8_t mainIndex = 0, z80Index = 0;
        uint8_t status = 0; // (bits 0 and 1: a byte waits for the Z80; 2 and 3: for the 68000)
        uint8_t nmiOn = 0, nmiLine = 0, stopped = 0, bank = 0, pad = 0;
    } m_link;
    void UpdateNmi();
    void ChipNow();
};

} // namespace spelunk
