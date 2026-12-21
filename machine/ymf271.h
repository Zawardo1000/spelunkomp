// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The Yamaha YMF271-F "OPX": 48 operator slots in 12 groups of four, each an FM operator with an envelope, a low
// frequency oscillator and eight waveforms, or (the first slot of groups 0, 4 and 8 of each bank, that is slots
// 0, 4, 8 .. 44) a player of PCM from external memory, 8 bits or packed 12 bits, with loops. A group's sync register
// joins its four slots as one 4-operator voice (16 algorithms), two 2-operator voices, a 3-operator voice and a PCM
// slot, or four independent slots. Each slot is panned over four outputs (CH0-CH3) and may be sent to four more
// (CH4-CH7). Two timers (A, B) raise an interrupt. It is the sound chip of Seibu's SPI board (Raiden Fighters), at
// 16.9344 MHz, which gives 44,100 Hz.
//
// The chip is written from the YMF271 datasheet and application manual's facts (the slot and group layout, register
// map, algorithms, LFO and key-scaling tables, the 12-bit PCM packing, timer periods and status bits) and MAME's
// ymf271.cpp (BSD-3-Clause, copyright-holders superctr and others), which this follows closely in: the register
// decoding and the sync broadcast, the connection tables of the algorithms, the envelope's increment pattern and
// rate key-scaling tables, the detune table, the LFO shapes, the operator's log-sine and exponent tables, the pitch
// of PCM, and what status reads clear. See THIRD_PARTY_NOTICES.md.
//
// The board calls Write and Read as the CPU does, and Render for as many samples as the CPU's time has gone by (the
// timers count samples, so the board must bring the chip up to the CPU's time before reading its status). Sample
// ROM is read through `rom` or `readByte`, and the chip's external write port through `writeByte`.
#pragma once

#include <cstdint>
#include <functional>

namespace spelunk {

class Archive;

class Ymf271 {
public:
    static constexpr int kSlots = 48;
    static constexpr int kGroups = 12;
    // The chip's crystal on the SPI board; the sample rate is the clock / 384
    uint32_t clock = 16934400;
    uint32_t SampleRate() const {
        return clock / 384;
    }

    // The sample memory (23-bit addresses): the ROM as one array (bytes past romSize read as 0), or, if set, a
    // function (the board's own memory map), which is used in place of it
    const uint8_t *rom = nullptr;
    uint32_t romSize = 0;
    std::function<uint8_t(uint32_t)> readByte;
    // The external write port (utility registers 0x14-0x17: the board's sample RAM)
    std::function<void(uint32_t, uint8_t)> writeByte;
    // The interrupt line, called when it changes
    std::function<void(bool)> irqHandler;

    void Reset();

    // The chip's 16 addresses (offset & 15): even ones latch a register address, odd ones write its value, as
    // 0/1 FM bank 1 (S1), 2/3 bank 2, 4/5 bank 3, 6/7 bank 4, 8/9 PCM attributes, C/D utility
    void Write(unsigned offset, uint8_t value);
    // offset 0 and 1: the status (timer flags, the PCM end flags; reading clears the end flags), 2: external memory.
    // changeNothing: a read that is not the CPU's (a debugger's) clears nothing
    uint8_t Read(unsigned offset, bool changeNothing = false);
    // The interrupt line: a timer whose interrupt is enabled has run out and its flag is not yet cleared
    bool Irq() const {
        return m_irqState != 0;
    }
    // Samples until a timer's interrupt next goes up (if its interrupt is enabled and the line is not yet up), or
    // ~0 if none; nothing written to the chip meanwhile
    uint64_t SamplesToIrq() const;

    // One sample of the eight outputs (CH0-CH7), each 16 bits (a carrier at full level is 8192 on 14 bits)
    void Step(int32_t outputs[8]);
    // `frames` stereo samples (left, right interleaved) into `out`: left is CH0, right is CH1 (the board routes DO1
    // as MAME's seibuspi does; CH2-CH7 are not heard)
    void Render(int16_t *out, size_t frames);
    // Samples up to `cycles` of a CPU at `cpuHz` since reset, stereo into `out` (appended)
    void RunTo(uint64_t cycles, uint64_t cpuHz);
    std::function<void(const int16_t *, size_t)> sink; // RunTo's samples go here, if set (frames, interleaved)

    // (for tests and tracing) a slot's envelope: its attenuation (0 loudest .. 1023) and state (0 attack, 1 decay 1,
    // 2 decay 2, 3 release, 4 off)
    int Attenuation(int slot) const {
        return m_slots[slot].egAtt;
    }
    int EnvelopeState(int slot) const {
        return m_slots[slot].egState;
    }

    void Serialize(Archive &ar);

private:
    struct Slot {
        // registers (decoded)
        uint8_t kon = 0, extEn = 0, extOut = 0, lfoFreq = 0, ams = 0, pms = 0, lfoWave = 0, dt = 0, mul = 0, tl = 0;
        uint8_t ks = 0, ar = 0, d1r = 0, d2r = 0, d1l = 0, rr = 0;
        uint16_t fnum = 0;
        uint8_t block = 0, fnumLatch = 0, accon = 0, fb = 0, wave = 0, alg = 0;
        uint8_t chLevel[4] = {};
        // PCM attributes (kept by the slots 0, 4, 8 .. 44)
        uint32_t pcmStart = 0, pcmEnd = 0, pcmLoop = 0;
        uint8_t pcmAltLoop = 0, pcmFs = 0, pcm12 = 0, pcmSrcNote = 0, pcmSrcB = 0;
        // running state
        int8_t blockS = 0;
        uint8_t keycode = 0, egState = 4;
        int32_t egAtt = 0x3ff;
        uint32_t phase = 0;
        int32_t out = 0, acc = 0, fbHist[2] = {};
        uint32_t lfoCnt = 0;
        uint8_t lfoPos = 0;
        uint32_t pcmPos = 0, pcmFrac = 0;
        uint8_t pcmEnded = 0;
        // the connections of the group's algorithm (rebuilt when the sync or algorithm changes)
        uint8_t cNmod = 0, cMod[3] = {}, cFbHead = 0;
        int8_t cFbTarget = -1;
        uint8_t cCarrier = 0;
    };
    struct Group {
        uint8_t sync = 0, pfm = 0, dirty = 1;
    };
    struct Alg {
        uint8_t mods[4];
        uint8_t car, fbsrc;
    };

    uint8_t Rom(uint32_t at) const {
        if (readByte) {
            return readByte(at & 0x7FFFFF);
        }
        at &= 0x7FFFFF;
        return at < romSize ? rom[at] : 0;
    }
    bool IsKeyOnSlot(int bank, int group) const;
    int VoiceSlots(int bank, int group, int *slots) const;
    static void UpdateKeycode(Slot &s, int slotNumber);
    void KeyOn(int slotNumber);
    void KeyOff(int slotNumber);
    void WriteSlotRegister(int slotNumber, int reg, uint8_t data);
    void WriteFm(int bank, uint8_t address, uint8_t data);
    void WritePcm(uint8_t address, uint8_t data);
    void WriteUtil(uint8_t address, uint8_t data);
    void UpdateIrq();
    void Connect(const Alg &alg, const int *slots, int n);
    void RebuildGroup(int g);
    void EgTick(Slot &s);
    void TickTimers();
    int32_t PcmWord(const Slot &s, uint32_t pos) const;
    int32_t PcmSample(Slot &s, int slotNumber, int32_t lfoPm);

    Slot m_slots[kSlots];
    Group m_groups[kGroups];
    uint8_t m_regsMain[16] = {};
    uint16_t m_timerA = 0;
    uint8_t m_timerB = 0, m_timerCtrl = 0, m_status = 0;
    uint16_t m_endStatus = 0;
    uint8_t m_irqState = 0;
    // The timers count in samples: left until the flag goes up (0: not running)
    uint32_t m_timerALeft = 0, m_timerBLeft = 0;
    uint32_t m_extAddress = 0;
    uint8_t m_extRw = 0, m_extReadLatch = 0;
    uint32_t m_egCnt = 0;
    uint8_t m_egPhase = 0;
    uint64_t m_made = 0; // samples made by RunTo since reset
};

} // namespace spelunk
