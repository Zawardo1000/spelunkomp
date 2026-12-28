// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The map, the link and the mix are as MAME's raiden.cpp and seibusound.cpp have them, the scrambling as sei80bu.cpp has it
// (BSD-3-Clause); the FM chips are ymfm's (BSD-3-Clause, Aaron Giles).
#include "seibuv30_sound.h"
#include "../runtime/native_z80.h"

#include "../runtime/state.h"
#include "../third_party/ymfm_opl.h"
#include "../third_party/ymfm_opm.h"

#include <algorithm>
#include <cstdlib>
#include <limits>

namespace spelunk {

namespace {
    constexpr uint64_t kNever = std::numeric_limits<uint64_t>::max();
    // The longest the Z80 runs before the chips are looked at (a timer it has just started is seen run out no later)
    constexpr uint64_t kSlice = 256;
    // The chips' time is counted in halves of a Z80 cycle: the OKI's samples are 132 microseconds apart, 472.5 cycles
    // (on the COP board, whose OKIs have 2 clocks to the Z80's 7, 462)
    constexpr uint64_t kHalves = 2;

    uint8_t Bit(unsigned v, unsigned n) {
        return v >> n & 1;
    }
    uint8_t Swap(uint8_t v, unsigned a, unsigned b) {
        const uint8_t differ = Bit(v, a) ^ Bit(v, b);
        return static_cast<uint8_t>(v ^ (differ << a | differ << b));
    }
    // The SEI80BU: a byte of the program as the Z80 gets it
    uint8_t Sei80bu(uint16_t a, uint8_t v, bool opcode) {
        auto on = [&](unsigned n) { return Bit(a, n) != 0; };
        v ^= on(9) && on(8) ? 0x80 : 0;
        v ^= on(11) && on(4) && on(1) ? 0x40 : 0;
        v ^= opcode && !on(13) && on(12) ? 0x20 : 0;
        v ^= opcode && !on(6) && on(1) ? 0x10 : 0;
        v ^= opcode && !on(12) && on(2) ? 0x08 : 0;
        v ^= on(11) && !on(8) && on(1) ? 0x04 : 0;
        v ^= on(13) && !on(6) && on(4) ? 0x02 : 0;
        v ^= !on(11) && on(9) && on(2) ? 0x01 : 0;
        v = on(13) && on(4) ? Swap(v, 1, 0) : v;
        v = on(8) && on(4) ? Swap(v, 3, 2) : v;
        v = opcode && on(12) && on(9) ? Swap(v, 5, 4) : v;
        return opcode && on(11) && !on(6) ? Swap(v, 7, 6) : v;
    }
} // namespace

struct SeibuV30Sound::Chip : public ymfm::ymfm_interface {
    std::unique_ptr<ymfm::ym3812> opl;
    std::unique_ptr<ymfm::ym2151> opm;
    const uint64_t kFmSample, kOkiSample;
    explicit Chip(Kind kind)
        : kFmSample((kind == Kind::Ym2151 ? 64 : 72) * kHalves)
        , kOkiSample(kind == Kind::Ym2151 ? 924 : 945) {
        if (kind == Kind::Ym2151) {
            opm = std::make_unique<ymfm::ym2151>(*this);
        } else {
            opl = std::make_unique<ymfm::ym3812>(*this);
        }
    }
    void Begin() {
        t = {};
        t.sampleAt = kFmSample;
        t.okiAt = kOkiSample;
        opm ? opm->reset() : opl->reset();
    }
    uint8_t Read(uint32_t which) {
        return opm ? opm->read(which) : opl->read(which);
    }
    void Write(uint32_t which, uint8_t value) {
        opm ? opm->write(which, value) : opl->write(which, value);
    }
    void SaveRestore(ymfm::ymfm_saved_state &state) {
        opm ? opm->save_restore(state) : opl->save_restore(state);
    }
    struct Times { // (kept in a save state; in halves of a Z80 cycle)
        uint64_t now = 0;
        uint64_t timerAt[2] = {kNever, kNever};
        uint64_t sampleAt = 0, okiAt = 0;
        int32_t okiBefore = 0, okiNow = 0; // the OKI's last two samples (the two OKIs' together)
        uint64_t busyUntil = 0;
        bool irq = false;
        uint8_t pad[7] = {};
    } t;

    void ymfm_set_timer(uint32_t tnum, int32_t duration) override {
        t.timerAt[tnum] = duration < 0 ? kNever : t.now + static_cast<uint64_t>(duration) * kHalves;
    }
    void ymfm_set_busy_end(uint32_t clocks) override {
        t.busyUntil = t.now + clocks * kHalves;
    }
    bool ymfm_is_busy() override {
        return t.now < t.busyUntil;
    }
    void ymfm_update_irq(bool asserted) override {
        t.irq = asserted;
    }
    uint64_t NextTimer() const {
        return std::min(t.timerAt[0], t.timerAt[1]);
    }
    void Run(uint64_t to, SeibuV30Sound &side) {
        for (;;) {
            const uint64_t at = std::min({NextTimer(), t.sampleAt, t.okiAt});
            if (at > to) {
                break;
            }
            t.now = at;
            if (NextTimer() == at) {
                // (the chip restarts the timer: it counts from here, so its period stays exact)
                const uint32_t which = t.timerAt[0] == at ? 0 : 1;
                t.timerAt[which] = kNever;
                m_engine->engine_timer_expired(which);
                continue;
            }
            if (t.okiAt == at) {
                t.okiBefore = t.okiNow;
                t.okiNow = side.m_oki.Step(0) + (opm ? side.m_oki.Step(1) : 0);
                t.okiAt += kOkiSample;
                continue;
            }
            t.sampleAt += kFmSample;
            int32_t fm = 0;
            if (opm) { // (its two sides together, at half)
                ymfm::ym2151::output_data sample;
                opm->generate(&sample);
                fm = (sample.data[0] + sample.data[1]) / 2;
            } else {
                ymfm::ym3812::output_data sample;
                opl->generate(&sample);
                fm = sample.data[0];
            }
            if (side.held) {
                continue;
            }
            // (the OKI's 12 bits made 16, at three quarters, or the two at two fifths each; between its samples, along the line from one to the next)
            const int64_t into = static_cast<int64_t>(kOkiSample - (t.okiAt - at));
            const int64_t span = static_cast<int64_t>(kOkiSample), change = t.okiNow - t.okiBefore;
            const int64_t oki = opm ? (t.okiBefore * 32 + change * 32 * into / span) / 5 : t.okiBefore * 12 + change * 12 * into / span;
            const int32_t mix = fm + static_cast<int32_t>(oki);
            side.out.push_back(static_cast<int16_t>(std::clamp(mix, -32768, 32767)));
            side.peak = std::max(side.peak, std::abs(mix));
        }
        t.now = to;
    }
};

SeibuV30Sound::SeibuV30Sound(Kind kind)
    : z80(*this)
    , m_kind(kind)
    , m(std::make_unique<Chip>(kind))
    , m_ram(0x800, 0) {
    z80.acknowledge = Acknowledge;
    z80.acknowledgeContext = this;
}

SeibuV30Sound::~SeibuV30Sound() = default;

void SeibuV30Sound::Unscramble() {
    rom.resize(0x10000, 0xFF);
    for (unsigned bank = 0; bank < 2; bank++) {
        m_opcodes[bank].resize(0x10000);
        m_data[bank].resize(0x10000);
        for (unsigned a = 0; a < 0x10000; a++) {
            // (from 8000: the ROM's second half, or its first again)
            const uint8_t v = rom[a < 0x8000 || !bank ? a : a - 0x8000];
            const bool plain = m_kind == Kind::Ym2151;
            m_opcodes[bank][a] = plain ? v : Sei80bu(static_cast<uint16_t>(a), v, true);
            m_data[bank][a] = plain ? v : Sei80bu(static_cast<uint16_t>(a), v, false);
        }
    }
}

void SeibuV30Sound::Reset() {
    Unscramble();
    m->Begin();
    std::fill(m_ram.begin(), m_ram.end(), 0);
    m_link = {};
    m_oki.rom[0] = samples.data();
    m_oki.romSize[0] = static_cast<uint32_t>(samples.size());
    m_oki.rom[1] = samples2.data();
    m_oki.romSize[1] = static_cast<uint32_t>(samples2.size());
    m_oki.halves = true;
    m_oki.Reset();
    m_oki.SetHalves(0, 0, 1);
    m_oki.SetHalves(1, 0, 1);
    z80.Reset();
    z80.cycles = 0;
    z80.codeDiffers = Z80CodeDiffers(m_data[0].data());
    UpdateLine();
    out.clear();
    commands = chipWrites = 0;
    peak = 0;
}

void SeibuV30Sound::RunTo(uint64_t cpuCycles) {
    // (14.318181 MHz / 4 of 10 MHz, or of 16)
    const uint64_t to = m_kind == Kind::Ym2151 ? cpuCycles * 315 / 1408 : cpuCycles * 63 / 176;
    while (z80.cycles < to) {
        const uint64_t timer = m->NextTimer() == kNever ? kNever : (m->NextTimer() + kHalves - 1) / kHalves;
        const uint64_t slice = std::max(z80.cycles + 1, std::min({to, timer, z80.cycles + kSlice}));
        z80.Run(slice, z80Mode);
        ChipNow();
    }
}

void SeibuV30Sound::ChipNow() {
    m->Run(z80.cycles * kHalves, *this);
    UpdateLine();
}

// --- the interrupts ---

void SeibuV30Sound::UpdateLine() {
    z80.SetInterruptLine((m_link.called && !m_link.inCall) || (m->t.irq && !m_link.inTimer));
}

uint8_t SeibuV30Sound::Acknowledge(void *context) {
    SeibuV30Sound &side = *static_cast<SeibuV30Sound *>(context);
    uint8_t instruction = 0;
    if (side.m_link.called && !side.m_link.inCall) {
        side.m_link.inCall = 1;
        side.m_link.called = 0;
        instruction = 0xDF; // RST 18h
    } else if (side.m->t.irq && !side.m_link.inTimer) {
        side.m_link.inTimer = 1;
        instruction = 0xD7; // RST 10h
    }
    side.UpdateLine();
    return instruction;
}

// --- the link ---

uint8_t SeibuV30Sound::LinkRead(unsigned which) {
    switch (which) {
    case 2:
    case 3: return m_link.toMain[which - 2];
    case 5: return m_link.mainAsks;
    default: return 0xFF;
    }
}

void SeibuV30Sound::LinkWrite(unsigned which, uint8_t value) {
    switch (which) {
    case 0:
    case 1: m_link.toZ80[which] = value; break;
    case 4:
        m_link.called = 1;
        commands++;
        UpdateLine();
        break;
    case 2:
    case 6:
        m_link.z80Answers = 0;
        m_link.mainAsks = 1;
        break;
    default: break;
    }
}

// --- the Z80's side ---

uint8_t SeibuV30Sound::ReadOpcode(uint16_t address) {
    return address < 0x2000 || address >= 0x8000 ? m_opcodes[m_link.bank][address] : Read(address);
}

uint8_t SeibuV30Sound::Read(uint16_t address) {
    if (address < 0x2000 || address >= 0x8000) {
        return m_data[m_link.bank][address];
    }
    if (address < 0x2800) {
        return m_ram[address - 0x2000];
    }
    switch (address) {
    case 0x4008:
    case 0x4009: ChipNow(); return m->Read(address & 1);
    case 0x4010:
    case 0x4011: return m_link.toZ80[address & 1];
    case 0x4012: return m_link.z80Answers;
    case 0x4013: return m_kind == Kind::Ym2151 ? static_cast<uint8_t>(~coins) : coins;
    case 0x6000: ChipNow(); return m_oki.Read(0);
    case 0x6002: ChipNow(); return m_kind == Kind::Ym2151 ? m_oki.Read(1) : 0xFF;
    default: return 0xFF;
    }
}

void SeibuV30Sound::Write(uint16_t address, uint8_t value) {
    if (address >= 0x2000 && address < 0x2800) {
        m_ram[address - 0x2000] = value;
        return;
    }
    switch (address) {
    case 0x4000:
        m_link.mainAsks = 0;
        m_link.z80Answers = 1;
        break;
    case 0x4001:
    case 0x4003:
        m_link.inCall = 0;
        UpdateLine();
        break;
    case 0x4002:
        m_link.inTimer = 0;
        UpdateLine();
        break;
    case 0x4007:
    case 0x401A: // (each board's own address for it)
        if ((address == 0x401A) == (m_kind == Kind::Ym2151)) {
            m_link.bank = value & 1;
        }
        break;
    case 0x4008:
    case 0x4009:
        ChipNow();
        m->Write(address & 1, value);
        chipWrites++;
        UpdateLine();
        break;
    case 0x4018:
    case 0x4019: m_link.toMain[address & 1] = value; break;
    case 0x6000:
        ChipNow();
        m_oki.Write(0, value);
        break;
    case 0x6002:
        if (m_kind == Kind::Ym2151) {
            ChipNow();
            m_oki.Write(1, value);
        }
        break;
    default: break;
    }
}

void SeibuV30Sound::Serialize(Archive &ar) {
    ar.Mark(0x53563353);
    z80.Serialize(ar);
    ar.Vec(m_ram);
    ar.Pod(m_link);
    std::vector<uint8_t> chip;
    if (ar.Saving()) {
        ymfm::ymfm_saved_state state(chip, true);
        m->SaveRestore(state);
    }
    ar.Vec(chip);
    if (!ar.Saving() && ar.Ok()) {
        ymfm::ymfm_saved_state state(chip, false);
        m->SaveRestore(state);
    }
    ar.Pod(m->t);
    m_oki.Serialize(ar);
    ar.Pod(coins);
    if (!ar.Saving()) {
        m_ram.resize(0x800);
        UpdateLine();
    }
}

} // namespace spelunk
