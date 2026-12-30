// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The X1-010 (seta_sound.h). A voice's eight registers, from 8 times its number: 0 its state (bit 0 on, 1 a wave and not
// a sample, 2 the envelope once and not again and again, 7 half speed), 1 a sample's volume (left, right) or which wave, 2
// and 3 the speed, 4 a sample's start or the envelope's speed, 5 a sample's end or which envelope.
#include "seta_sound.h"

#include "../runtime/state.h"

#include <algorithm>
#include <cstdlib>

namespace spelunk {

namespace {
    constexpr int kVolume = 546; // (MAME's scale of the volume's 15 steps, over 256)
    constexpr uint8_t kOn = 1, kWave = 2, kOnce = 4, kHalf = 0x80;
} // namespace

void SetaSound::Reset() {
    std::fill(std::begin(m_low), std::end(m_low), uint8_t{0});
    std::fill(std::begin(m_high), std::end(m_high), uint8_t{0});
    std::fill(std::begin(m_at), std::end(m_at), 0u);
    std::fill(std::begin(m_envelopeAt), std::end(m_envelopeAt), 0u);
    m_made = 0;
    keysOn = 0;
    peak = 0;
    out.clear();
}

void SetaSound::Write(uint32_t word, uint16_t value) {
    word &= 0x1FFF;
    const uint8_t low = static_cast<uint8_t>(value);
    if (word < 0x80 && (word & 7) == 0 && !(m_low[word] & kOn) && (low & kOn)) {
        m_at[word >> 3] = m_envelopeAt[word >> 3] = 0;
        keysOn++;
    }
    m_low[word] = low;
    m_high[word] = static_cast<uint8_t>(value >> 8);
}

void SetaSound::RunTo(uint64_t cpuCycles) {
    for (const uint64_t due = cpuCycles / kClocks; m_made < due; m_made++) {
        int32_t sum = 0;
        for (unsigned voice = 0; voice < 16; voice++) {
            uint8_t *reg = &m_low[voice * 8];
            if (!(reg[0] & kOn)) {
                continue;
            }
            const unsigned half = reg[0] & kHalf ? 1 : 0;
            int volumes, data;
            if (!(reg[0] & kWave)) {
                const uint32_t at = (static_cast<uint32_t>(reg[4]) << 12) + (m_at[voice] >> 4);
                if (at >= (0x100u - reg[5]) << 12) {
                    reg[0] &= static_cast<uint8_t>(~kOn);
                    continue;
                }
                data = at < samples.size() ? static_cast<int8_t>(samples[at]) : 0;
                volumes = (reg[1] >> 4) + (reg[1] & 15);
                const uint32_t speed = reg[2] >> half;
                m_at[voice] += speed ? speed : 4;
            } else {
                const uint32_t into = m_envelopeAt[voice] >> 10;
                if ((reg[0] & kOnce) && into >= 0x80) {
                    reg[0] &= static_cast<uint8_t>(~kOn);
                    continue;
                }
                const uint8_t volume = m_low[(reg[5] * 0x80u + (into & 0x7F)) & 0x1FFF];
                data = static_cast<int8_t>(m_low[(0x1000u + reg[1] * 0x80u + ((m_at[voice] >> 10) & 0x7F)) & 0x1FFF]);
                volumes = (volume >> 4) + (volume & 15);
                m_at[voice] += static_cast<uint32_t>(reg[3] << 8 | reg[2]) >> half;
                m_envelopeAt[voice] += reg[4];
            }
            sum += data * volumes * kVolume;
        }
        if (!held) {
            const int32_t mixed = sum / 512; // (both sides into the one speaker, at half each)
            peak = std::max(peak, std::abs(mixed));
            out.push_back(static_cast<int16_t>(std::clamp(mixed, -32768, 32767)));
        }
    }
}

void SetaSound::Serialize(Archive &ar) {
    ar.Mark(0x58313031);
    ar.Pod(m_low);
    ar.Pod(m_high);
    ar.Pod(m_at);
    ar.Pod(m_envelopeAt);
    ar.Pod(m_made);
}

} // namespace spelunk
