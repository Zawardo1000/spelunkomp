// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The sound side of Seibu's V30 boards. The two-V30 board's (machine/seibuv30.h): a Z80 at 3.58 MHz with 2 KB of RAM, its program scrambled
// by a SEI80BU (one way for an instruction's bytes and another for the rest), a YM3812 at the same clock, an OKI M6295 at
// 1 MHz, and the link to the main CPU: two bytes each way, a flag each way for "there is something", and an interrupt.
// The coin switches are the Z80's to read. The COP board's (machine/seibucop.h) is the same but for a program that is not
// scrambled, a YM2151 in the YM3812's place and two OKIs, at 1.0227 MHz.
//
// The two interrupts are RST instructions put on the bus: 18h the main CPU's (first), 10h the FM chip's timers'. Each is
// held off from its acknowledgement until the Z80 says it is done with it.
//
// The FM chips are ymfm's (third_party/ymfm*: BSD-3-Clause, Aaron Giles). The map, the link and the mix are as MAME's raiden.cpp,
// raiden2.cpp and seibusound.cpp have them (BSD-3-Clause; Oliver Bergmann, Bryan McPhail, Randy Mongenel, R. Belmont and others), the
// scrambling as sei80bu.cpp has it: see THIRD_PARTY_NOTICES.md.
#pragma once

#include "okim6295.h"
#include "z80.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace spelunk {

class Archive;

class SeibuV30Sound : public Z80Bus {
public:
    enum class Kind { Ym3812, Ym2151 }; // (the two-V30 board's; the COP board's)
    explicit SeibuV30Sound(Kind kind = Kind::Ym3812);
    ~SeibuV30Sound() override;

    Z80 z80;
    Z80::Mode z80Mode = Z80::Mode::Native;
    // The Z80's 64 KB as it reads them, or as it reads an instruction's bytes (the two-V30 board's are scrambled another way)
    std::vector<uint8_t> Image(bool opcodes) const {
        return opcodes ? m_opcodes[0] : m_data[0];
    }
    std::vector<uint8_t> rom;     // the Z80's program as the ROM has it (64 KB)
    std::vector<uint8_t> samples; // the OKI's
    std::vector<uint8_t> samples2; // the second OKI's
    // The sound made: 16 bits, one channel, as many a second as the FM chip makes (3.579545 MHz / 72, or / 64)
    std::vector<int16_t> out;
    uint32_t SampleRate() const {
        return m_kind == Kind::Ym2151 ? 55930 : 49716;
    }
    // Run-ahead: everything runs as ever, but no samples are kept
    bool held = false;
    uint8_t coins = 0; // the switches held (bits 0 and 1), as the Z80 reads them

    void Reset(); // (after the ROMs are loaded)
    // Brings the Z80 and the chips up to the main CPU's time (its cycles since reset: 10 MHz, or 16)
    void RunTo(uint64_t cpuCycles);
    // The main CPU's side of the link: a register of 7
    uint8_t LinkRead(unsigned which);
    void LinkWrite(unsigned which, uint8_t value);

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
    // The Z80's RAM (2000 to 27FF), for a game's features: what its program is playing
    const std::vector<uint8_t> &Ram() const {
        return m_ram;
    }
    // (for the tools)
    uint64_t commands = 0, chipWrites = 0;
    int32_t peak = 0;

    // Z80Bus
    uint8_t Read(uint16_t address) override;
    uint8_t ReadOpcode(uint16_t address) override;
    void Write(uint16_t address, uint8_t value) override;

private:
    const Kind m_kind;
    struct Chip;
    std::unique_ptr<Chip> m;
    OkiPair m_oki;
    std::vector<uint8_t> m_ram;
    std::vector<uint8_t> m_opcodes[2], m_data[2]; // the 64 KB unscrambled, with each bank at 8000
    struct Link {
        uint8_t toZ80[2] = {}, toMain[2] = {};
        uint8_t mainAsks = 0, z80Answers = 0; // (something for the Z80; something for the main CPU)
        uint8_t called = 0, inCall = 0;       // the main CPU's interrupt: asked for; being answered
        uint8_t inTimer = 0;                  // the FM chip's: being answered
        uint8_t bank = 0, pad[6] = {};
    } m_link;
    void Unscramble();
    void UpdateLine();
    static uint8_t Acknowledge(void *context);
    void ChipNow();
};

} // namespace spelunk
