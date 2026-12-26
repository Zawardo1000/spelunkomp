// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The map, the link and the mix are as MAME's mcatadv.cpp has them (BSD-3-Clause; Paul Priest, David Haywood); the chip
// is ymfm's (BSD-3-Clause, Aaron Giles).
#include "linda_sound.h"

#include "../runtime/native_z80.h"
#include "../runtime/state.h"
#include "../third_party/ymfm_opn.h"

#include <algorithm>
#include <cstdlib>
#include <limits>

namespace spelunk {

namespace {
    constexpr uint64_t kNever = std::numeric_limits<uint64_t>::max();
    // The longest the Z80 runs before the chip is looked at (a timer it has just started is seen run out no later)
    constexpr uint64_t kSlice = 256;
    constexpr uint64_t kChipClocks = 2; // (of the YM2610's in a Z80 cycle)
    constexpr uint64_t kSample = 144;
} // namespace

struct LindaSound::Chip : public ymfm::ymfm_interface {
    ymfm::ym2610 opnb{*this};
    const std::vector<uint8_t> *samples = nullptr;

    struct Times { // (kept in a save state; in the chip's clocks)
        uint64_t now = 0; // the time the timers and the busy flag are counted from (a port access, Run)
        uint64_t timerAt[2] = {kNever, kNever};
        uint64_t busyUntil = 0;
        uint64_t sampleAt = kSample;
        bool irq = false;
        uint8_t pad[7] = {};
    } t;

    void ymfm_set_timer(uint32_t tnum, int32_t duration) override {
        t.timerAt[tnum] = duration < 0 ? kNever : t.now + static_cast<uint64_t>(duration);
    }
    void ymfm_set_busy_end(uint32_t clocks) override {
        t.busyUntil = t.now + clocks;
    }
    bool ymfm_is_busy() override {
        return t.now < t.busyUntil;
    }
    void ymfm_update_irq(bool asserted) override {
        t.irq = asserted;
    }
    uint8_t ymfm_external_read(ymfm::access_class type, uint32_t address) override {
        return type != ymfm::ACCESS_IO && address < samples->size() ? (*samples)[address] : 0;
    }
    uint64_t NextTimer() const {
        return std::min(t.timerAt[0], t.timerAt[1]);
    }
    // Everything due up to `to`: timers run out, samples made (while held too: the chip says when a sample has ended)
    void Run(uint64_t to, LindaSound &side) {
        for (;;) {
            const uint64_t at = std::min(NextTimer(), t.sampleAt);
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
            ymfm::ym2610::output_data sample;
            opnb.generate(&sample);
            // (one speaker: the FM's and the samples' two sides together, and the SSG at three fifths)
            const int32_t mix = (sample.data[0] + sample.data[1]) / 2 + sample.data[2] * 3 / 5;
            if (!side.held) {
                side.out.push_back(static_cast<int16_t>(std::clamp(mix, -32768, 32767)));
                side.peak = std::max(side.peak, std::abs(mix));
            }
            t.sampleAt += kSample;
        }
        t.now = to;
    }
};

LindaSound::LindaSound()
    : z80(*this)
    , m(std::make_unique<Chip>())
    , m_ram(0x2000, 0) {
    m->samples = &samples;
    m->opnb.set_fidelity(ymfm::OPN_FIDELITY_MED); // (a sample every 144 clocks, as the chip's own DAC)
}

LindaSound::~LindaSound() = default;

void LindaSound::Reset() {
    m->t = {};
    m->opnb.reset();
    std::fill(m_ram.begin(), m_ram.end(), 0);
    m_link = {};
    z80.Reset();
    z80.cycles = 0;
    z80.SetInterruptLine(false);
    std::vector<uint8_t> image;
    Image(image);
    z80.codeDiffers = Z80CodeDiffers(image.data());
    out.clear();
    commands = chipWrites = 0;
    peak = 0;
}

void LindaSound::RunTo(uint64_t cpuCycles) {
    const uint64_t to = cpuCycles / 4;
    while (z80.cycles < to) {
        const uint64_t timer = m->NextTimer() == kNever ? kNever : (m->NextTimer() + kChipClocks - 1) / kChipClocks;
        const uint64_t slice = std::max(z80.cycles + 1, std::min({to, timer, z80.cycles + kSlice}));
        z80.Run(slice, z80Mode);
        m->Run(z80.cycles * kChipClocks, *this);
        z80.SetInterruptLine(m->t.irq);
    }
}

void LindaSound::Restart() {
    const uint64_t now = z80.cycles;
    z80.Reset();
    z80.cycles = now;
    ChipNow();
    m->t.timerAt[0] = m->t.timerAt[1] = kNever;
    m->opnb.reset();
    z80.SetInterruptLine(m->t.irq);
    m_link.waiting = 0;
}

void LindaSound::Command(uint8_t value) {
    m_link.toZ80 = value;
    commands++;
    if (!m_link.waiting) {
        m_link.waiting = 1;
        z80.Nmi();
    }
}

// --- the Z80's side ---

uint8_t LindaSound::Read(uint16_t address) {
    if (address < 0xC000) {
        const uint32_t at = address < 0x8000 ? address : (m_link.bank & 15u) * 0x4000u + (address - 0x8000u);
        return at < rom.size() ? rom[at] : 0xFF;
    }
    return address < 0xE000 ? m_ram[address - 0xC000] : 0;
}

void LindaSound::Write(uint16_t address, uint8_t value) {
    if (address >= 0xC000 && address < 0xE000) {
        const uint8_t was = m_ram[address - 0xC000];
        m_ram[address - 0xC000] = value;
        Z80CodeWritten(z80, address, was, value);
    }
}

uint8_t LindaSound::In(uint16_t port) {
    port &= 0xFF;
    if (port >= 4 && port < 8) {
        ChipNow();
        const uint8_t value = m->opnb.read(port & 3);
        z80.SetInterruptLine(m->t.irq);
        return value;
    }
    if (port == 0x80) {
        m_link.waiting = 0;
        return m_link.toZ80;
    }
    return 0;
}

void LindaSound::Out(uint16_t port, uint8_t value) {
    port &= 0xFF;
    if (port < 4) {
        ChipNow();
        m->opnb.write(port, value);
        chipWrites++;
        z80.SetInterruptLine(m->t.irq);
    } else if (port == 0x40) {
        m_link.bank = value;
    } else if (port == 0x80) {
        m_link.toMain = value;
    }
}

// The chip brought up to the Z80's time now, for an access
void LindaSound::ChipNow() {
    m->Run(z80.cycles * kChipClocks, *this);
}

void LindaSound::Image(std::vector<uint8_t> &image) {
    image.assign(0x10000, 0xFF);
    for (unsigned a = 0; a < 0xE000; a++) {
        image[a] = Read(static_cast<uint16_t>(a));
    }
}

void LindaSound::Serialize(Archive &ar) {
    ar.Mark(0x4C4E5A38);
    z80.Serialize(ar);
    ar.Vec(m_ram);
    ar.Pod(m_link);
    std::vector<uint8_t> chip;
    if (ar.Saving()) {
        ymfm::ymfm_saved_state state(chip, true);
        m->opnb.save_restore(state);
    }
    ar.Vec(chip);
    if (!ar.Saving() && ar.Ok()) {
        ymfm::ymfm_saved_state state(chip, false);
        m->opnb.save_restore(state);
    }
    ar.Pod(m->t);
}

} // namespace spelunk
