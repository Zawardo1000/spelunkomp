// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The CV1000's sound chip: a Yamaha YMZ770C. Eight playback channels of compressed samples ("phrases", in Yamaha's
// AMM format) from the two sound ROMs, with a volume and a pan each, and a sequencer of eight sequences: lists in the
// ROM of register writes and waits, which is how the games' music is played. One output (the board wires only the
// right channel).
//
// The chip's behaviour follows MAME's ymz770.cpp (BSD-3-Clause; R. Belmont and MetalliC): see THIRD_PARTY_NOTICES.md.
// The phrases are decoded by machine/amm_decoder.*.
#pragma once

#include "../runtime/state.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace spelunk {

class AmmDecoder;

class Ymz770 {
public:
    Ymz770();
    ~Ymz770();

    // The sound ROMs as the chip sees them (U23 then U24), set before Reset
    const uint8_t *rom = nullptr;
    uint32_t romSize = 0;
    void Reset();

    // A register written by the game (the board has already brought the chip up to the CPU's time)
    void WriteRegister(uint8_t reg, uint8_t value);
    // Makes samples up to `time` (in CPU cycles of `cpuHz`), into `out` (16-bit, one channel, at `sampleRate`)
    void RunTo(uint64_t cycles, uint64_t cpuHz);
    // Run-ahead: while set, the chip stands still (no samples, writes dropped): the frames run ahead are run again
    // for real, and heard then
    bool held = false;
    std::vector<int16_t> out;
    uint32_t sampleRate = 16000; // (the phrases say: it changes when one of another rate starts)
    bool rateChanged = false;

    // Playback only. No host files, settings or playback positions in a board state or its hashes.
    // The CV1000 games use channel 0 for the music and slot 0 to select its tune.
    int musicPercent = 100, effectsPercent = 100;
    using Replacement = std::function<const std::vector<int16_t> *(int)>;
    bool Replacing() const { return static_cast<bool>(m_replacement); }
    // A new library invalidates old references, including the ones kept for rollback.
    void SetReplacement(Replacement lookup) {
        m_replacement = std::move(lookup);
        m_music = {};
        for (auto &kept : m_keptMusic) {
            kept = {};
        }
    }
    static constexpr uint32_t kMusicRate = 32000;


    void Serialize(Archive &ar);
    // The decoders' filter history, which Serialize does not keep (a state file stays small, and a click is all it
    // costs there), kept and put back with the board's exact moments (Cv1000::KeepNow, PutBack): online play's rollback
    // and run-ahead's kept frames then make the same sound as the frames run once
    // (`which`: 0 to kKept - 1, the board's own count of kept moments: online play's two, run-ahead's and Early frame's)
    static constexpr int kKept = 4;
    void KeepDecoders(int which);
    void PutBackDecoders(int which);

private:
    struct Cursor {
        int tune = -1;
        uint64_t position = 0; // 32.32 samples, independent of changes of the chip's rate
        const std::vector<int16_t> *track = nullptr;
    };
    Replacement m_replacement;
    Cursor m_music, m_keptMusic[kKept];
    struct Channel {
        uint16_t phrase = 0;
        uint8_t volume2 = 0, latchVolume2 = 0, pan = 64, latchPan = 64, loop = 0;
        bool pending = false, playing = false, lastBlock = false;
        int remaining = 0, at = 0, tableIndex = 0, position = 0;
    };
public:
    // What is started, written to stderr with the frame it points at (finding which tune is which)
    const uint64_t *traceFrame = nullptr;
    // The number of the sequence a slot plays, or -1; and the phrase a channel plays (looped ones are the tunes), or -1
    int SequencePlaying(int slot) const {
        return m_sequences[slot & 7].playing ? m_sequences[slot & 7].number : -1;
    }
    int PhrasePlaying(int channel) const {
        return m_channels[channel & 15].playing ? m_channels[channel & 15].phrase : -1;
    }

private:
    struct Sequence {
        uint32_t delay = 0, offset = 0;
        uint16_t number = 0, timer = 0, stopChannels = 0;
        uint8_t loop = 0;
        bool playing = false;
    };
    Channel m_channels[16];
    std::unique_ptr<AmmDecoder> m_decoders[16];
    std::unique_ptr<AmmDecoder> m_keptDecoders[kKept][16];
    bool m_keptHas[kKept][16] = {};
    std::vector<int16_t> m_block[16];
    Sequence m_sequences[8];
    uint8_t m_mute = 0, m_volume = 0, m_boost = 0, m_clip = 0;
    // (the six standard rates' LCM, so any sample's CPU time is a whole number of 1/kPhaseScale cycles:
    // 16000*882, 22050*640, 24000*588, 32000*441, 44100*320, 48000*294)
    static constexpr uint64_t kPhaseScale = 14112000;
    uint64_t m_made = 0;          // samples made since m_madeFrom
    uint64_t m_madeFrom = 0;      // the CPU cycle the count began at (moved when the rate changes)
    uint32_t m_madeFromPhase = 0; // and its fraction of a cycle, in 1/kPhaseScale

    uint8_t Rom(uint32_t offset) const {
        return rom[offset % romSize];
    }
    uint32_t PhraseOffset(unsigned phrase) const {
        return (Rom(4 * phrase + 1) << 16) | (Rom(4 * phrase + 2) << 8) | Rom(4 * phrase + 3);
    }
    uint32_t SequenceOffset(unsigned number) const {
        return (Rom(4 * number + 0x401) << 16) | (Rom(4 * number + 0x402) << 8) | Rom(4 * number + 0x403);
    }
    void RunSequencer();
    int16_t Sample();
};

} // namespace spelunk
