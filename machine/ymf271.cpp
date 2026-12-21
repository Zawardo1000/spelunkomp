// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The Yamaha YMF271-F (machine/ymf271.h). The tables, the register decoding, the operator and the status bits follow
// MAME's ymf271.cpp (BSD-3-Clause, copyright-holders superctr and others; THIRD_PARTY_NOTICES.md); the figures that
// come from the datasheet are named where they are used.
#include "ymf271.h"

#include "../runtime/state.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace spelunk {

namespace {

// Register address low nibble -> group (FM banks and the utility registers) or slot (PCM bank). 3, 7, B and F are
// not used.
constexpr int8_t kFmTab[16] = {0, 1, 2, -1, 3, 4, 5, -1, 6, 7, 8, -1, 9, 10, 11, -1};
constexpr int8_t kPcmTab[16] = {0, 4, 8, -1, 12, 16, 20, -1, 24, 28, 32, -1, 36, 40, 44, -1};

// The sync modes (utility register 0x0n, bits 1:0)
enum { kSync4Op = 0, kSync2x2Op = 1, kSync3OpPcm = 2, kSyncPcm = 3 };
enum { kAttack = 0, kDecay1, kDecay2, kRelease, kOff };

// The envelope's increments (the OPM's pattern): nibble k of entry r is the increment of sub-step k at rate r
constexpr uint32_t kEgInc[64] = {
    0x00000000, 0x00000000, 0x10101010, 0x10101010, 0x10101010, 0x10111010, 0x11101110, 0x11111110, 0x10101010,
    0x10111010, 0x11101110, 0x11111110, 0x10101010, 0x10111010, 0x11101110, 0x11111110, 0x10101010, 0x10111010,
    0x11101110, 0x11111110, 0x10101010, 0x10111010, 0x11101110, 0x11111110, 0x10101010, 0x10111010, 0x11101110,
    0x11111110, 0x10101010, 0x10111010, 0x11101110, 0x11111110, 0x10101010, 0x10111010, 0x11101110, 0x11111110,
    0x10101010, 0x10111010, 0x11101110, 0x11111110, 0x10101010, 0x10111010, 0x11101110, 0x11111110, 0x10101010,
    0x10111010, 0x11101110, 0x11111110, 0x11111111, 0x21112111, 0x21212121, 0x22212221, 0x22222222, 0x42224222,
    0x42424242, 0x44424442, 0x44444444, 0x84448444, 0x84848484, 0x88848884, 0x88888888, 0x88888888, 0x88888888,
    0x88888888};

// Rate key scaling (datasheet table 2-6-7): [key code][KS]
constexpr uint8_t kRks[32][8] = {
    {0, 0, 0, 0, 0, 2, 4, 8},     {0, 0, 0, 0, 1, 3, 5, 9},     {0, 0, 0, 1, 2, 4, 6, 10},    {0, 0, 0, 1, 3, 5, 7, 11},
    {0, 0, 1, 2, 4, 6, 8, 12},    {0, 0, 1, 2, 5, 7, 9, 13},    {0, 0, 1, 3, 6, 8, 10, 14},   {0, 0, 1, 3, 7, 9, 11, 15},
    {0, 1, 2, 4, 8, 10, 12, 16},  {0, 1, 2, 4, 9, 11, 13, 17},  {0, 1, 2, 5, 10, 12, 14, 18}, {0, 1, 2, 5, 11, 13, 15, 19},
    {0, 1, 3, 6, 12, 14, 16, 20}, {0, 1, 3, 6, 13, 15, 17, 21}, {0, 1, 3, 7, 14, 16, 18, 22}, {0, 1, 3, 7, 15, 17, 19, 23},
    {0, 2, 4, 8, 16, 18, 20, 24}, {0, 2, 4, 8, 17, 19, 21, 25}, {0, 2, 4, 9, 18, 20, 22, 26}, {0, 2, 4, 9, 19, 21, 23, 27},
    {0, 2, 5, 10, 20, 22, 24, 28}, {0, 2, 5, 10, 21, 23, 25, 29}, {0, 2, 5, 11, 22, 24, 26, 30}, {0, 2, 5, 11, 23, 25, 27, 31},
    {0, 3, 6, 12, 24, 26, 28, 31}, {0, 3, 6, 12, 25, 27, 29, 31}, {0, 3, 6, 13, 26, 28, 30, 31}, {0, 3, 6, 13, 27, 29, 31, 31},
    {0, 3, 7, 14, 28, 30, 31, 31}, {0, 3, 7, 14, 29, 31, 31, 31}, {0, 3, 7, 15, 30, 31, 31, 31}, {0, 3, 7, 15, 31, 31, 31, 31}};

// Detune (datasheet table 2-6-5, the OPM's DT1): [key code][DT & 3], in 1/2^20 of the sample rate
constexpr uint8_t kDetune[32][4] = {
    {0, 0, 1, 2}, {0, 0, 1, 2}, {0, 0, 1, 2}, {0, 0, 1, 2},  {0, 1, 2, 2},  {0, 1, 2, 3},   {0, 1, 2, 3},   {0, 1, 2, 3},
    {0, 1, 2, 4}, {0, 1, 3, 4}, {0, 1, 3, 4}, {0, 1, 3, 5},  {0, 2, 4, 5},  {0, 2, 4, 6},   {0, 2, 4, 6},   {0, 2, 5, 7},
    {0, 2, 5, 8}, {0, 3, 6, 8}, {0, 3, 6, 9}, {0, 3, 7, 10}, {0, 4, 8, 11}, {0, 4, 8, 12},  {0, 4, 9, 13},  {0, 5, 10, 14},
    {0, 5, 11, 16}, {0, 6, 12, 17}, {0, 6, 13, 19}, {0, 7, 14, 20}, {0, 8, 16, 22}, {0, 8, 16, 22}, {0, 8, 16, 22}, {0, 8, 16, 22}};

// The modulation level of a modulated slot (its FB register): 0 = 16 pi, 1 = 8 pi, 2 = 4 pi, 3 = 2 pi, 4 = pi,
// 5 = 32 pi, 6 = 64 pi, 7 = 128 pi, as multipliers of the 14-bit modulator sum (>> 8) on the 10-bit phase
constexpr uint16_t kModLevel[8] = {128, 64, 32, 16, 8, 256, 512, 1024};

// The LFO's depth for pitch (datasheet table 2-6-3): the largest deviation is fnum * k / 1024
constexpr uint8_t kPmsK[8] = {0, 2, 3, 4, 6, 12, 24, 48};

// The algorithms: for each operator position of the voice, a mask of the positions that modulate it, a mask of the
// carriers, and the position whose output is fed back into position 0 (0: itself, 2: the loop of algorithms 1, 5, 7
// and 11). Positions: 4 operators S1..S4 = 0..3; 2 operators head, tail = 0, 1; 3 operators S1..S3 = 0..2.
struct AlgDef {
    uint8_t mods[4];
    uint8_t car, fbsrc;
};
constexpr AlgDef kAlg4[16] = {
    {{0, 0x4, 0x1, 0x2}, 0x8, 0}, // 0: S1>S3>S2>S4
    {{0, 0x4, 0x1, 0x2}, 0x8, 2}, // 1: same, feedback loop S1>S3
    {{0, 0x5, 0x0, 0x2}, 0x8, 0}, // 2: (S1+S3)>S2>S4
    {{0, 0x4, 0x0, 0x3}, 0x8, 0}, // 3: (S1 + S3>S2)>S4
    {{0, 0x0, 0x1, 0x6}, 0x8, 0}, // 4: (S1>S3 + S2)>S4
    {{0, 0x0, 0x1, 0x6}, 0x8, 2}, // 5: same, feedback loop S1>S3
    {{0, 0x0, 0x1, 0x2}, 0xc, 0}, // 6: S1>S3, S2>S4
    {{0, 0x0, 0x1, 0x2}, 0xc, 2}, // 7: same, feedback loop S1>S3
    {{0, 0x4, 0x0, 0x2}, 0x9, 0}, // 8: S1, S3>S2>S4
    {{0, 0x0, 0x0, 0x6}, 0x9, 0}, // 9: S1, (S3+S2)>S4
    {{0, 0x0, 0x1, 0x0}, 0xe, 0}, // 10: S1>S3, S2, S4
    {{0, 0x0, 0x1, 0x0}, 0xe, 2}, // 11: same, feedback loop S1>S3
    {{0, 0x1, 0x1, 0x1}, 0xe, 0}, // 12: S1>(S2,S3,S4)
    {{0, 0x4, 0x0, 0x0}, 0xb, 0}, // 13: S1, S3>S2, S4
    {{0, 0x0, 0x1, 0x2}, 0xd, 0}, // 14: S1, S1>S3, S2>S4
    {{0, 0x0, 0x0, 0x0}, 0xf, 0}  // 15: all carriers
};
constexpr AlgDef kAlg2[4] = {
    {{0, 0x1, 0, 0}, 0x2, 0}, // 0: A>B
    {{0, 0x1, 0, 0}, 0x2, 1}, // 1: A>B, feedback loop
    {{0, 0x0, 0, 0}, 0x3, 0}, // 2: A, B
    {{0, 0x1, 0, 0}, 0x3, 0}  // 3: A, A>B
};
constexpr AlgDef kAlg3[8] = {
    {{0, 0x4, 0x1, 0}, 0x2, 0}, // 0: S1>S3>S2
    {{0, 0x4, 0x1, 0}, 0x2, 2}, // 1: same, feedback loop
    {{0, 0x5, 0x0, 0}, 0x2, 0}, // 2: (S1+S3)>S2
    {{0, 0x4, 0x0, 0}, 0x3, 0}, // 3: S1, S3>S2
    {{0, 0x0, 0x1, 0}, 0x6, 0}, // 4: S1>S3, S2
    {{0, 0x0, 0x1, 0}, 0x6, 2}, // 5: same, feedback loop
    {{0, 0x0, 0x0, 0}, 0x7, 0}, // 6: S1, S2, S3
    {{0, 0x0, 0x1, 0}, 0x7, 0}  // 7: S1, S1>S3, S2
};
constexpr AlgDef kAlgSingle = {{0, 0, 0, 0}, 0x1, 0};

// The operator's log-sine and exponent tables (the OPM's)
struct Tables {
    uint16_t logsin[256], exp[256];
    Tables() {
        for (int i = 0; i < 256; i++) {
            logsin[i] = static_cast<uint16_t>(std::floor(-std::log(std::sin((i + 0.5) * std::numbers::pi / 512.0)) /
                                                             std::log(2.0) * 256.0 + 0.5));
            exp[i] = static_cast<uint16_t>(std::floor(std::pow(2.0, -(i + 1) / 256.0) * 2048.0 + 0.5));
        }
    }
};
const Tables &T() {
    static const Tables tables;
    return tables;
}

int EgRate(int rate2, int rks) {
    // rate2 = 2 * AR / D1R / D2R or 4 * RR; rate 0 stays 0 (never moves)
    if (rate2 == 0) {
        return 0;
    }
    rate2 += rks;
    return rate2 > 63 ? 63 : rate2;
}

// The LFO advances one of 128 steps every K samples (datasheet table 2-6-2): K = (32 - (n & 15)) << (14 - (n >> 4))
// for n < 240, 16 - (n & 15) from there
uint32_t LfoPeriod(uint8_t n) {
    if (n >= 240) {
        return 16u - (n & 15u);
    }
    return (32u - (n & 15u)) << (14 - (n >> 4));
}

// The LFO value for pitch, -128..127 (1 saw, 2 square, 3 triangle), 0 at key-on and rising first
int32_t LfoPm(uint8_t wave, uint8_t pos) {
    int32_t p = pos;
    switch (wave) {
    case 1:
        return ((p + 64) & 127) * 2 - 128;
    case 2:
        return p < 64 ? 127 : -128;
    case 3:
        if (p < 32) {
            return p * 4;
        }
        if (p < 96) {
            return 128 - (p - 32) * 4;
        }
        return (p - 96) * 4 - 128;
    default:
        return 0;
    }
}

// The LFO value for level (attenuation 0..127): every shape starts at full attenuation (the OPM's convention)
int32_t LfoAm(uint8_t wave, uint8_t pos) {
    int32_t p = pos;
    switch (wave) {
    case 1:
        return 127 - p;
    case 2:
        return p < 64 ? 127 : 0;
    case 3:
        return p < 64 ? 127 - p * 2 : (p - 64) * 2 + 1;
    default:
        return 0;
    }
}

// Phase increment per sample (2^32 = one cycle): f = fnum * 2^(block - 21) * MUL * fs, as the datasheet's
// f = 2 * fnum * 2^(block - 7) * MUL * fs / 2^15; detune is added in units of fs / 2^20 before the multiplier
uint32_t PhaseInc(uint16_t fnumReg, int blockS, uint8_t pms, uint8_t dtReg, uint8_t keycode, uint8_t mul,
                  int32_t lfoPm) {
    int sh = blockS + 11; // 3..18
    int64_t fnum = static_cast<int64_t>(fnumReg) << 7; // 7 fraction bits for the LFO
    if (lfoPm != 0) {
        fnum += (static_cast<int64_t>(fnumReg) * kPmsK[pms] * lfoPm) >> 10;
    }
    int64_t inc = (fnum << sh) >> 7;
    int64_t dt = static_cast<int64_t>(kDetune[keycode][dtReg & 3]) << 12;
    inc += (dtReg & 4) ? -dt : dt;
    if (inc < 0) {
        inc = 0;
    }
    if (mul == 0) {
        inc >>= 1;
    } else {
        inc *= mul;
    }
    return static_cast<uint32_t>(inc);
}

// Step of a PCM slot in source samples, 16 fraction bits: (fnum | 0x800) / 2048 * 2^block * MUL / 2^Fs, the same
// pitch generator as FM with the implied F-number bit 11 (block 0, fnum 0, MUL 1 plays a sample at its own rate)
uint32_t PcmStep(uint16_t fnumReg, int blockS, uint8_t pms, uint8_t dtReg, uint8_t keycode, uint8_t mul,
                 uint8_t fs, int32_t lfoPm) {
    int64_t base = (fnumReg & 0x7ff) | 0x800;
    int64_t fnum = base << 7;
    if (lfoPm != 0) {
        fnum += (base * kPmsK[pms] * lfoPm) >> 10;
    }
    int64_t inc = (fnum << 16) >> (18 - blockS);
    int64_t dt = static_cast<int64_t>(kDetune[keycode][dtReg & 3]) << 6;
    inc += (dtReg & 4) ? -dt : dt;
    if (inc < 0) {
        inc = 0;
    }
    if (mul == 0) {
        inc >>= 1;
    } else {
        inc *= mul;
    }
    inc >>= fs;
    return static_cast<uint32_t>(inc);
}

// A 14-bit sample times the envelope (10-bit attenuation, 64 = 6 dB)
int32_t EnvMul(int32_t v, uint32_t env) {
    return (v * static_cast<int32_t>(T().exp[(env & 63) << 2])) >> (11 + (env >> 6));
}

// The operator: 10-bit phase, waveform, 10-bit attenuation -> 14 bits. Waveforms 6 (linear) and 7 (PCM) are not here.
int32_t Operator(uint32_t phase, int wave, uint32_t env) {
    const Tables &t = T();
    uint32_t p = phase & 1023;
    uint32_t idx = p & 255, att, neg = 0;
    if (p & 256) {
        idx ^= 255;
    }
    switch (wave) {
    case 0: // sine
        att = t.logsin[idx];
        neg = p & 512;
        break;
    case 1: // +/- sin^2: twice the log-sine attenuation
        att = t.logsin[idx] << 1;
        neg = p & 512;
        break;
    case 2: // |sin|
        att = t.logsin[idx];
        break;
    case 3: // half sine
        if (p & 512) {
            return 0;
        }
        att = t.logsin[idx];
        break;
    case 4: // sin(2wt) on the first half
    case 5: // |sin(2wt)| on the first half
        if (p & 512) {
            return 0;
        }
        idx = (p << 1) & 255;
        if (p & 128) {
            idx ^= 255;
        }
        att = t.logsin[idx];
        if (wave == 4) {
            neg = p & 256;
        }
        break;
    default:
        return 0;
    }
    att += env << 2;
    if (att >= 4096) {
        return 0;
    }
    int32_t out = (t.exp[att & 255] << 2) >> (att >> 8);
    return neg ? -out : out;
}

// Channel level (the datasheet's attenuation of CH0-CH3): 1 or 0.75 times, halved L >> 1 times; 13 and up mute
int32_t Pan(int32_t v, uint8_t level) {
    if (level >= 13) {
        return 0;
    }
    if (level & 1) {
        v = (v * 3) >> 2;
    }
    return v >> (level >> 1);
}

} // namespace

// ---- groups and voices ----

bool Ymf271::IsKeyOnSlot(int bank, int group) const {
    switch (m_groups[group].sync) {
    case kSync4Op:
        return bank == 0;
    case kSync2x2Op:
        return bank == 0 || bank == 1;
    case kSync3OpPcm:
        return bank == 0 || bank == 3;
    default:
        return true;
    }
}

// The slots that form the voice keyed by (bank, group); 0 if it is not a key-on slot
int Ymf271::VoiceSlots(int bank, int group, int *slots) const {
    switch (m_groups[group].sync) {
    case kSync4Op:
        if (bank != 0) {
            return 0;
        }
        slots[0] = group;
        slots[1] = group + 12;
        slots[2] = group + 24;
        slots[3] = group + 36;
        return 4;
    case kSync2x2Op:
        if (bank == 0) {
            slots[0] = group;
            slots[1] = group + 24;
            return 2;
        }
        if (bank == 1) {
            slots[0] = group + 12;
            slots[1] = group + 36;
            return 2;
        }
        return 0;
    case kSync3OpPcm:
        if (bank == 0) {
            slots[0] = group;
            slots[1] = group + 12;
            slots[2] = group + 24;
            return 3;
        }
        if (bank == 3) {
            slots[0] = group + 36;
            return 1;
        }
        return 0;
    default:
        slots[0] = 12 * bank + group;
        return 1;
    }
}

// The key code (datasheet 2-9): 5 bits, the octave from Block and N4N3 from the F-number. For PCM it is the source's
// (4 SrcB + SrcNote) plus the playing pitch's (4 Block + N4N3 with 11-bit thresholds 0x100/0x300/0x500).
void Ymf271::UpdateKeycode(Slot &s, int slotNumber) {
    int n43, kc;
    if (s.wave == 7 && (slotNumber & 3) == 0) {
        uint16_t fn = s.fnum & 0x7ff;
        n43 = fn < 0x100 ? 0 : fn < 0x300 ? 1 : fn < 0x500 ? 2 : 3;
        kc = s.pcmSrcB * 4 + s.pcmSrcNote + (s.block & 7) * 4 + n43;
    } else {
        n43 = s.fnum < 0x780 ? 0 : s.fnum < 0x900 ? 1 : s.fnum < 0xa80 ? 2 : 3;
        // (a negative block clamps the octave at 0, as MAME has it)
        kc = (s.blockS < 0 ? 0 : (s.block & 7) * 4) + n43;
    }
    s.keycode = static_cast<uint8_t>(kc & 31);
}

void Ymf271::KeyOn(int slotNumber) {
    Slot &s = m_slots[slotNumber];
    s.egState = kAttack;
    s.phase = 0;
    // The attenuation goes on from where it was; the fastest attack jumps to 0 dB (table 2-6-8)
    if (EgRate(s.ar * 2, kRks[s.keycode][s.ks]) >= 63) {
        s.egAtt = 0;
    }
    s.lfoCnt = 0;
    s.lfoPos = 0;
    s.pcmPos = 0;
    s.pcmFrac = 0;
    s.pcmEnded = 0;
    s.acc = 0;
    if ((slotNumber & 3) == 0) {
        m_endStatus &= static_cast<uint16_t>(~(1 << (slotNumber >> 2)));
    }
}

void Ymf271::KeyOff(int slotNumber) {
    Slot &s = m_slots[slotNumber];
    if (s.egState != kOff) {
        s.egState = kRelease;
    }
}

// ---- registers ----

void Ymf271::WriteSlotRegister(int slotNumber, int reg, uint8_t data) {
    Slot &s = m_slots[slotNumber];
    switch (reg) {
    case 0x0:
        s.extEn = (data >> 7) & 1;
        s.extOut = (data >> 3) & 0xf;
        s.kon = data & 1;
        // every KON=1 write retriggers (games write it onto keyed slots for note repeats)
        if (data & 1) {
            KeyOn(slotNumber);
        } else {
            KeyOff(slotNumber);
        }
        break;
    case 0x1:
        s.lfoFreq = data;
        break;
    case 0x2:
        s.lfoWave = data & 3;
        s.pms = (data >> 3) & 7;
        s.ams = (data >> 6) & 3;
        break;
    case 0x3:
        s.mul = data & 0xf;
        s.dt = (data >> 4) & 7;
        break;
    case 0x4:
        s.tl = data & 0x7f;
        break;
    case 0x5:
        s.ar = data & 0x1f;
        s.ks = (data >> 5) & 7;
        break;
    case 0x6:
        s.d1r = data & 0x1f;
        break;
    case 0x7:
        s.d2r = data & 0x1f;
        break;
    case 0x8:
        s.rr = data & 0xf;
        s.d1l = (data >> 4) & 0xf;
        break;
    case 0x9: // F-number low commits the latched block and F-number high (the datasheet: write those first)
        s.fnum = static_cast<uint16_t>(((s.fnumLatch & 0x0f) << 8) | data);
        s.block = s.fnumLatch >> 4;
        s.blockS = static_cast<int8_t>((s.block ^ 8) - 8);
        UpdateKeycode(s, slotNumber);
        break;
    case 0xa:
        s.fnumLatch = data;
        break;
    case 0xb:
        s.wave = data & 7;
        s.fb = (data >> 4) & 7;
        s.accon = (data >> 7) & 1;
        UpdateKeycode(s, slotNumber);
        break;
    case 0xc:
        s.alg = data & 0xf;
        m_groups[slotNumber % 12].dirty = 1;
        break;
    case 0xd:
        s.chLevel[0] = data >> 4;
        s.chLevel[1] = data & 0xf;
        break;
    case 0xe:
        s.chLevel[2] = data >> 4;
        s.chLevel[3] = data & 0xf;
        break;
    default:
        break;
    }
}

// FM register: bank 0..3 (S1..S4), address = register << 4 | group nibble
void Ymf271::WriteFm(int bank, uint8_t address, uint8_t data) {
    int group = kFmTab[address & 0xf];
    int reg = address >> 4;
    if (group < 0) {
        return;
    }
    // Enable / external out / key on, F-number, block, algorithm and the channel levels, written to a key-on slot,
    // go to every slot of its voice
    bool broadcast = reg == 0x0 || reg == 0x9 || reg == 0xa || reg == 0xc || reg == 0xd || reg == 0xe;
    if (broadcast && IsKeyOnSlot(bank, group) && m_groups[group].sync != kSyncPcm) {
        int slots[4];
        int n = VoiceSlots(bank, group, slots);
        for (int i = 0; i < n; i++) {
            WriteSlotRegister(slots[i], reg, data);
        }
    } else {
        WriteSlotRegister(12 * bank + group, reg, data);
    }
}

// PCM attributes (bank 5)
void Ymf271::WritePcm(uint8_t address, uint8_t data) {
    int slotNumber = kPcmTab[address & 0xf];
    if (slotNumber < 0) {
        return;
    }
    Slot &s = m_slots[slotNumber];
    switch (address >> 4) {
    case 0x0:
        s.pcmStart = (s.pcmStart & 0xffff00) | data;
        break;
    case 0x1:
        s.pcmStart = (s.pcmStart & 0xff00ff) | (static_cast<uint32_t>(data) << 8);
        break;
    case 0x2:
        s.pcmStart = (s.pcmStart & 0x00ffff) | (static_cast<uint32_t>(data & 0x7f) << 16);
        s.pcmAltLoop = data >> 7;
        break;
    case 0x3:
        s.pcmEnd = (s.pcmEnd & 0xffff00) | data;
        break;
    case 0x4:
        s.pcmEnd = (s.pcmEnd & 0xff00ff) | (static_cast<uint32_t>(data) << 8);
        break;
    case 0x5:
        s.pcmEnd = (s.pcmEnd & 0x00ffff) | (static_cast<uint32_t>(data & 0x7f) << 16);
        break;
    case 0x6:
        s.pcmLoop = (s.pcmLoop & 0xffff00) | data;
        break;
    case 0x7:
        s.pcmLoop = (s.pcmLoop & 0xff00ff) | (static_cast<uint32_t>(data) << 8);
        break;
    case 0x8:
        s.pcmLoop = (s.pcmLoop & 0x00ffff) | (static_cast<uint32_t>(data & 0x7f) << 16);
        break;
    case 0x9:
        s.pcmFs = data & 3;
        s.pcm12 = (data >> 2) & 1;
        s.pcmSrcNote = (data >> 3) & 3;
        s.pcmSrcB = (data >> 5) & 7;
        UpdateKeycode(s, slotNumber);
        break;
    default:
        break;
    }
}

void Ymf271::UpdateIrq() {
    if (irqHandler) {
        irqHandler(m_irqState != 0);
    }
}

// Utility registers (bank 6): sync, timers, external memory, test
void Ymf271::WriteUtil(uint8_t address, uint8_t data) {
    if ((address & 0xf0) == 0x00) {
        int group = kFmTab[address & 0xf];
        if (group < 0) {
            return;
        }
        m_groups[group].sync = data & 3;
        m_groups[group].pfm = data >> 7;
        m_groups[group].dirty = 1;
        return;
    }
    switch (address) {
    case 0x10: // timer A's high 8 bits (as MAME and the Seibu games have it; the manual says the low 8)
        m_timerA = static_cast<uint16_t>((m_timerA & 0x003) | (data << 2));
        break;
    case 0x11: // its low 2 bits
        m_timerA = static_cast<uint16_t>((m_timerA & 0x3fc) | (data & 0x03));
        break;
    case 0x12:
        m_timerB = data;
        break;
    case 0x13:
        // bit 0/1 load timer A/B, 2/3 let its interrupt through, 4/5 clear its flag. A timer is (re)loaded when its
        // load bit rises; clearing the bit does not stop it (only the interrupt is gated)
        if (~m_timerCtrl & data & 1) {
            m_timerALeft = 1024u - m_timerA;
        }
        if (~m_timerCtrl & data & 2) {
            m_timerBLeft = 16u * (256u - m_timerB);
        }
        if (data & 0x10) {
            m_status &= ~0x01;
            m_irqState &= ~0x01;
        }
        if (data & 0x20) {
            m_status &= ~0x02;
            m_irqState &= ~0x02;
        }
        m_timerCtrl = data;
        UpdateIrq();
        break;
    case 0x14:
        m_extAddress = (m_extAddress & 0xffff00) | data;
        break;
    case 0x15:
        m_extAddress = (m_extAddress & 0xff00ff) | (static_cast<uint32_t>(data) << 8);
        break;
    case 0x16:
        m_extAddress = (m_extAddress & 0x00ffff) | (static_cast<uint32_t>(data & 0x7f) << 16);
        m_extRw = data >> 7;
        if (m_extRw) { // read direction: the first byte is latched
            m_extReadLatch = Rom(m_extAddress);
        }
        break;
    case 0x17: // a write to external memory: the address goes up before the write (MAME's reading of the old core)
        m_extAddress = (m_extAddress + 1) & 0x7fffff;
        if (!m_extRw && writeByte) {
            writeByte(m_extAddress, data);
        }
        break;
    default: // 0x20-0x22: test registers
        break;
    }
}

void Ymf271::Write(unsigned offset, uint8_t data) {
    offset &= 0xf;
    m_regsMain[offset] = data;
    switch (offset) {
    case 0x1:
        WriteFm(0, m_regsMain[0x0], data);
        break;
    case 0x3:
        WriteFm(1, m_regsMain[0x2], data);
        break;
    case 0x5:
        WriteFm(2, m_regsMain[0x4], data);
        break;
    case 0x7:
        WriteFm(3, m_regsMain[0x6], data);
        break;
    case 0x9:
        WritePcm(m_regsMain[0x8], data);
        break;
    case 0xd:
        WriteUtil(m_regsMain[0xc], data);
        break;
    default: // even offsets latch an address; B and F are not used
        break;
    }
}

uint8_t Ymf271::Read(unsigned offset, bool changeNothing) {
    offset &= 0xf;
    switch (offset) {
    case 0x0: {
        // d0 timer A, d1 timer B, d3 End0, d4 End12, d5 End24, d6 End36 (the PCM slots' end flags: bit i of
        // m_endStatus is slot 4i), d7 busy (never set)
        uint16_t e = m_endStatus;
        uint8_t ret = (m_status & 0x83) | static_cast<uint8_t>((e & 1) << 3 | ((e >> 3) & 1) << 4 | ((e >> 6) & 1) << 5 |
                                                                ((e >> 9) & 1) << 6);
        // reading clears the end flags (a driver frees the channel when it sees one)
        if (!changeNothing) {
            m_endStatus &= static_cast<uint16_t>(~0x0249);
        }
        return ret;
    }
    case 0x1: {
        // d0 End4, d1 End16, d2 End28, d3 End40, d4 End8, d5 End20, d6 End32, d7 End44
        uint16_t e = m_endStatus;
        uint8_t ret = static_cast<uint8_t>(((e >> 1) & 1) | ((e >> 4) & 1) << 1 | ((e >> 7) & 1) << 2 |
                                           ((e >> 10) & 1) << 3 | ((e >> 2) & 1) << 4 | ((e >> 5) & 1) << 5 |
                                           ((e >> 8) & 1) << 6 | ((e >> 11) & 1) << 7);
        if (!changeNothing) {
            m_endStatus &= static_cast<uint16_t>(~0x0db6);
        }
        return ret;
    }
    case 0x2: {
        if (!m_extRw) {
            return 0xff;
        }
        uint8_t ret = m_extReadLatch;
        if (!changeNothing) {
            m_extAddress = (m_extAddress + 1) & 0x7fffff;
            m_extReadLatch = Rom(m_extAddress);
        }
        return ret;
    }
    default:
        return 0xff;
    }
}

// ---- timers ----

// One sample has gone by. Timer A runs 1024 - A samples (384 clocks each), timer B 16 * (256 - B).
void Ymf271::TickTimers() {
    if (m_timerALeft && --m_timerALeft == 0) {
        m_status |= 1;
        if (m_timerCtrl & 4) {
            m_irqState |= 1;
            UpdateIrq();
        }
        m_timerALeft = 1024u - m_timerA;
    }
    if (m_timerBLeft && --m_timerBLeft == 0) {
        m_status |= 2;
        if (m_timerCtrl & 8) {
            m_irqState |= 2;
            UpdateIrq();
        }
        m_timerBLeft = 16u * (256u - m_timerB);
    }
}

uint64_t Ymf271::SamplesToIrq() const {
    if (m_irqState) {
        return ~0ull;
    }
    uint64_t best = ~0ull;
    if (m_timerALeft && (m_timerCtrl & 4)) {
        best = m_timerALeft;
    }
    if (m_timerBLeft && (m_timerCtrl & 8) && m_timerBLeft < best) {
        best = m_timerBLeft;
    }
    return best;
}

// ---- synthesis ----

void Ymf271::Connect(const Alg &alg, const int *slots, int n) {
    for (int p = 0; p < n; p++) {
        Slot &s = m_slots[slots[p]];
        s.cNmod = 0;
        for (int q = 0; q < n; q++) {
            if ((alg.mods[p] >> q) & 1) {
                s.cMod[s.cNmod++] = static_cast<uint8_t>(slots[q]);
            }
        }
        s.cCarrier = (alg.car >> p) & 1;
        // the head takes the feedback input; its history is written by position fbsrc (itself, or S3 in the loops)
        s.cFbHead = p == 0;
        s.cFbTarget = p == alg.fbsrc ? static_cast<int8_t>(slots[0]) : -1;
    }
}

void Ymf271::RebuildGroup(int g) {
    auto def = [](const AlgDef &d) {
        Alg a;
        for (int i = 0; i < 4; i++) {
            a.mods[i] = d.mods[i];
        }
        a.car = d.car;
        a.fbsrc = d.fbsrc;
        return a;
    };
    int slots[4];
    m_groups[g].dirty = 0;
    switch (m_groups[g].sync) {
    case kSync4Op:
        slots[0] = g;
        slots[1] = g + 12;
        slots[2] = g + 24;
        slots[3] = g + 36;
        Connect(def(kAlg4[m_slots[g].alg & 15]), slots, 4);
        break;
    case kSync2x2Op:
        slots[0] = g;
        slots[1] = g + 24;
        Connect(def(kAlg2[m_slots[g].alg & 3]), slots, 2);
        slots[0] = g + 12;
        slots[1] = g + 36;
        Connect(def(kAlg2[m_slots[g + 12].alg & 3]), slots, 2);
        break;
    case kSync3OpPcm:
        slots[0] = g;
        slots[1] = g + 12;
        slots[2] = g + 24;
        Connect(def(kAlg3[m_slots[g].alg & 7]), slots, 3);
        slots[0] = g + 36;
        Connect(def(kAlgSingle), slots, 1);
        break;
    default:
        for (int b = 0; b < 4; b++) {
            slots[0] = g + 12 * b;
            Connect(def(kAlgSingle), slots, 1);
        }
        break;
    }
}

// One envelope clock (every second sample) for one slot
void Ymf271::EgTick(Slot &s) {
    if (s.egState == kOff) {
        return;
    }
    // state changes are looked at first (the OPM's order)
    if (s.egState == kAttack && s.egAtt <= 0) {
        s.egAtt = 0;
        s.egState = kDecay1;
    }
    if (s.egState == kDecay1) {
        int d1l = s.d1l == 15 ? (31 << 5) : (s.d1l << 5);
        if (s.egAtt >= d1l) {
            s.egState = kDecay2;
        }
    }
    int rks = kRks[s.keycode][s.ks];
    int rate;
    switch (s.egState) {
    case kAttack:
        rate = EgRate(s.ar * 2, rks);
        break;
    case kDecay1:
        rate = EgRate(s.d1r * 2, rks);
        break;
    case kDecay2:
        rate = EgRate(s.d2r * 2, rks);
        break;
    default:
        rate = EgRate(s.rr * 4, rks);
        break;
    }
    int idx;
    if (rate < 48) {
        int shift = 11 - (rate >> 2);
        if (m_egCnt & ((1u << shift) - 1)) {
            return;
        }
        idx = (m_egCnt >> shift) & 7;
    } else {
        idx = m_egCnt & 7;
    }
    int inc = (kEgInc[rate] >> (idx * 4)) & 15;
    if (inc == 0) {
        return;
    }
    if (s.egState == kAttack) {
        s.egAtt += ((~s.egAtt) * inc) >> 4;
        if (s.egAtt <= 0) {
            s.egAtt = 0;
            s.egState = kDecay1;
        }
    } else {
        s.egAtt += inc;
        if (s.egAtt >= 0x3ff) {
            s.egAtt = 0x3ff;
            if (s.egState == kRelease) {
                s.egState = kOff;
            }
        }
    }
}

// A 12-bit word of a PCM slot: 8-bit data is the upper byte; 12-bit data is packed 3 bytes to 2 words: b0 = word 0
// bits 11..4, b1 = word 1 bits 3..0 (high nibble) and word 0 bits 3..0 (low nibble), b2 = word 1 bits 11..4
int32_t Ymf271::PcmWord(const Slot &s, uint32_t pos) const {
    if (!s.pcm12) {
        return static_cast<int8_t>(Rom((s.pcmStart + pos) & 0x7fffff)) * 16;
    }
    uint32_t addr = (s.pcmStart + (pos >> 1) * 3) & 0x7fffff;
    int32_t v;
    if (pos & 1) {
        v = (Rom(addr + 2) << 4) | (Rom(addr + 1) >> 4);
    } else {
        v = (Rom(addr) << 4) | (Rom(addr + 1) & 0x0f);
    }
    return ((v & 0xfff) ^ 0x800) - 0x800;
}

// The sample at the current position, linearly interpolated to 14 bits; then the position moves on. Positions run
// over [0, End): reaching End wraps by End - Loop, and the End flag is raised once per key-on.
int32_t Ymf271::PcmSample(Slot &s, int slotNumber, int32_t lfoPm) {
    int32_t a = PcmWord(s, s.pcmPos);
    int32_t b = PcmWord(s, s.pcmPos + 1);
    int32_t frac = static_cast<int32_t>(s.pcmFrac >> 8);
    int32_t out = (a * (256 - frac) + b * frac) >> 6;
    uint32_t step = PcmStep(s.fnum, s.blockS, s.pms, s.dt, s.keycode, s.mul, s.pcmFs, lfoPm);
    s.pcmFrac += step;
    s.pcmPos += s.pcmFrac >> 16;
    s.pcmFrac &= 0xffff;
    if (s.pcmPos >= s.pcmEnd) {
        if (s.pcmEnd > s.pcmLoop) {
            uint32_t len = s.pcmEnd - s.pcmLoop;
            s.pcmPos = s.pcmLoop + (s.pcmPos - s.pcmEnd) % len;
        } else {
            s.pcmPos = s.pcmLoop;
        }
        if (!s.pcmEnded) {
            s.pcmEnded = 1;
            m_endStatus |= static_cast<uint16_t>(1 << (slotNumber >> 2));
        }
    }
    return out;
}

void Ymf271::Step(int32_t outputs[8]) {
    int32_t acc[8] = {};
    for (int g = 0; g < kGroups; g++) {
        if (m_groups[g].dirty) {
            RebuildGroup(g);
        }
    }
    // the envelope runs at half the sample rate
    const bool egClock = m_egPhase != 0;
    m_egPhase ^= 1;
    if (egClock) {
        m_egCnt++;
    }
    // slots in the chip's order: a modulator with a lower slot number is taken from this sample, a higher from the last
    for (int n = 0; n < kSlots; n++) {
        Slot &s = m_slots[n];
        if (egClock) {
            EgTick(s);
        }
        if (s.lfoWave != 0 && ++s.lfoCnt >= LfoPeriod(s.lfoFreq)) {
            s.lfoCnt = 0;
            s.lfoPos = (s.lfoPos + 1) & 127;
        }
        if (s.egState == kOff) {
            s.out = 0;
            s.acc = 0;
            continue;
        }
        // modulation input in 10-bit phase units
        int32_t mod;
        if (s.cFbHead) {
            // the OPM's feedback on the mean of the last two outputs (also the S3 loop of algorithms 1, 5, 7, 11)
            int fb = s.fb & 7;
            mod = fb ? ((s.fbHist[0] + s.fbHist[1]) >> (10 - fb)) : 0;
        } else {
            int32_t sum = 0;
            for (int k = 0; k < s.cNmod; k++) {
                sum += m_slots[s.cMod[k]].out;
            }
            mod = (sum * kModLevel[s.fb]) >> 8;
        }
        uint32_t env = static_cast<uint32_t>(s.egAtt) + (static_cast<uint32_t>(s.tl) << 3);
        if (s.ams && s.lfoWave) {
            // AMS: at most 63 / 126 / 252 units of 0.09375 dB
            int32_t am = LfoAm(s.lfoWave, s.lfoPos);
            env += s.ams == 1 ? (am >> 1) : s.ams == 2 ? am : (am << 1);
        }
        if (env > 0x3ff) {
            env = 0x3ff;
        }
        const int32_t pm = (s.pms && s.lfoWave) ? LfoPm(s.lfoWave, s.lfoPos) : 0;
        int32_t out;
        if (s.wave == 7) {
            // external PCM: only slots 0, 4 .. 44 can fetch it; elsewhere wave 7 is silent
            out = (n & 3) == 0 ? EnvMul(PcmSample(s, n, pm), env) : 0;
        } else if (s.wave == 6) {
            // the "linear" waveform: a level of half scale plus the modulation input as a ramp (scaled by MUL, 0 = 1/2,
            // wrapping at 9 bits and stretched to 15)
            int32_t mm = s.mul ? mod * static_cast<int32_t>(s.mul) : (mod >> 1);
            int32_t lin = 8192 + ((mm << 6) & 32767);
            out = EnvMul(lin, env);
            s.phase += PhaseInc(s.fnum, s.blockS, s.pms, s.dt, s.keycode, s.mul, pm);
        } else {
            out = Operator((s.phase >> 22) + mod, s.wave, env);
            s.phase += PhaseInc(s.fnum, s.blockS, s.pms, s.dt, s.keycode, s.mul, pm);
        }
        if (s.accon) {
            // "Acc On": the output is a running sum saturating at the 14-bit range, cleared at key-on and when the
            // envelope ends; a sustained tone rails into a square (the "distorted" basses and drums)
            s.acc += out;
            s.acc = std::clamp(s.acc, -8192, 8191);
            out = s.acc;
        }
        s.out = out;
        if (s.cFbTarget >= 0) {
            Slot &t = m_slots[s.cFbTarget];
            t.fbHist[1] = t.fbHist[0];
            t.fbHist[0] = out;
        }
        if (s.cCarrier) {
            for (int c = 0; c < 4; c++) {
                acc[c] += Pan(out, s.chLevel[c]);
            }
            // CH4-CH7 (EXT1, EXT2): EN enables them, EXT Out is a mask of the channels it goes to, at full level
            if (s.extEn) {
                for (int c = 0; c < 4; c++) {
                    if ((s.extOut >> c) & 1) {
                        acc[4 + c] += out;
                    }
                }
            }
        }
    }
    TickTimers();
    // (MAME scales the sum by 32768 into its float stream: a 16-bit sample is the sum itself)
    for (int c = 0; c < 8; c++) {
        outputs[c] = std::clamp(acc[c], -32768, 32767);
    }
}

void Ymf271::Render(int16_t *out, size_t frames) {
    int32_t o[8];
    for (size_t i = 0; i < frames; i++) {
        Step(o);
        out[2 * i] = static_cast<int16_t>(o[0]);
        out[2 * i + 1] = static_cast<int16_t>(o[1]);
    }
}

void Ymf271::RunTo(uint64_t cycles, uint64_t cpuHz) {
    // samples due by `cycles`: cycles / cpuHz seconds at clock / 384
    uint64_t due = static_cast<uint64_t>(static_cast<unsigned __int128>(cycles) * clock / 384 / cpuHz);
    while (m_made < due) {
        int16_t buf[2 * 256];
        size_t n = static_cast<size_t>(std::min<uint64_t>(256, due - m_made));
        Render(buf, n);
        m_made += n;
        if (sink) {
            sink(buf, n);
        }
    }
}

// ---- lifecycle ----

void Ymf271::Reset() {
    for (Slot &s : m_slots) {
        s = Slot();
    }
    for (Group &g : m_groups) {
        g = Group();
    }
    m_egCnt = 0;
    m_egPhase = 0;
    std::fill(std::begin(m_regsMain), std::end(m_regsMain), 0);
    m_timerA = 0;
    m_timerB = 0;
    m_timerCtrl = 0;
    m_status = 0;
    m_endStatus = 0;
    m_irqState = 0;
    m_timerALeft = 0;
    m_timerBLeft = 0;
    m_extAddress = 0;
    m_extRw = 0;
    m_extReadLatch = 0;
    m_made = 0;
    UpdateIrq();
}

void Ymf271::Serialize(Archive &ar) {
    ar.Mark(0x594D4632); // "YMF2"
    ar.Pod(m_slots);
    ar.Pod(m_groups);
    ar.Pod(m_regsMain);
    ar.Pod(m_timerA);
    ar.Pod(m_timerB);
    ar.Pod(m_timerCtrl);
    ar.Pod(m_status);
    ar.Pod(m_endStatus);
    ar.Pod(m_irqState);
    ar.Pod(m_timerALeft);
    ar.Pod(m_timerBLeft);
    ar.Pod(m_extAddress);
    ar.Pod(m_extRw);
    ar.Pod(m_extReadLatch);
    ar.Pod(m_egCnt);
    ar.Pod(m_egPhase);
    ar.Pod(m_made);
}

} // namespace spelunk
