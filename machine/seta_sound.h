// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Seta's X1-010, the sound chip of its 68000 boards (machine/seta.h): 16 voices, each of samples from its ROM or of a
// wave of 128 bytes under an envelope of 128 (both in the chip's own 8 KB of RAM), a sample made every 512 clocks of the
// CPU's 16 MHz. What its registers mean is as MAME's x1_010.cpp has them (BSD-3-Clause; Luca Elia, Manbow-J).
#pragma once

#include <cstdint>
#include <vector>

namespace spelunk {

class Archive;

class SetaSound {
public:
    static constexpr uint64_t kClocks = 512; // (of the CPU's, to a sample)
    std::vector<uint8_t> samples;
    std::vector<int16_t> out; // the sound made: 16 bits, one channel (the board has one speaker)
    uint32_t SampleRate() const {
        return 31250;
    }
    bool held = false; // (run-ahead: all runs as ever, but no samples are kept)

    void Reset();
    void RunTo(uint64_t cpuCycles); // the samples due by then made
    // The chip is on the low byte of the CPU's words; the high bytes are RAM beside it
    uint16_t Read(uint32_t word) const {
        return static_cast<uint16_t>(m_high[word & 0x1FFF] << 8 | m_low[word & 0x1FFF]);
    }
    void Write(uint32_t word, uint16_t value);

    void Serialize(Archive &ar);
    template <typename Mix>
    void Hash(Mix &&mix) const {
        mix(m_low, sizeof m_low);
        mix(m_high, sizeof m_high);
        mix(m_at, sizeof m_at);
        mix(m_envelopeAt, sizeof m_envelopeAt);
    }
    uint64_t keysOn = 0; // (for the tools)
    int32_t peak = 0;

private:
    uint8_t m_low[0x2000] = {}, m_high[0x2000] = {};
    uint32_t m_at[16] = {}, m_envelopeAt[16] = {}; // how far each voice is into its sample or wave, and its envelope
    uint64_t m_made = 0;
};

} // namespace spelunk
