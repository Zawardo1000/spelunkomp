// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The map, the link and the mix are as MAME's taito_f2.cpp and taitosnd.cpp have them (BSD-3-Clause; David Graves,
// Bryan McPhail, Nicola Salmoria and others); the chip is ymfm's (BSD-3-Clause, Aaron Giles).
#include "taitof2_sound.h"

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

struct TaitoF2Sound::Chip : public ymfm::ymfm_interface {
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
    void Run(uint64_t to, TaitoF2Sound &side) {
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
            // (one speaker: the FM's and the samples' two sides together, and the SSG at three quarters)
            const int32_t mix = (sample.data[0] + sample.data[1]) / 2 + sample.data[2] * 3 / 4;
            if (!side.held) {
                side.out.push_back(static_cast<int16_t>(std::clamp(mix, -32768, 32767)));
                side.peak = std::max(side.peak, std::abs(mix));
            }
            t.sampleAt += kSample;
        }
        t.now = to;
    }
};

TaitoF2Sound::TaitoF2Sound()
    : z80(*this)
    , m(std::make_unique<Chip>())
    , m_ram(0x2000, 0) {
    m->samples = &samples;
    m->opnb.set_fidelity(ymfm::OPN_FIDELITY_MED); // (a sample every 144 clocks, as the chip's own DAC)
}

TaitoF2Sound::~TaitoF2Sound() = default;

void TaitoF2Sound::Reset() {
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

void TaitoF2Sound::RunTo(uint64_t cpuCycles) {
    const uint64_t to = cpuCycles / 3;
    while (z80.cycles < to) {
        const uint64_t timer = m->NextTimer() == kNever ? kNever : (m->NextTimer() + kChipClocks - 1) / kChipClocks;
        const uint64_t slice = std::max(z80.cycles + 1, std::min({to, timer, z80.cycles + kSlice}));
        if (m_link.stopped) {
            z80.cycles = slice;
        } else {
            z80.Run(slice, z80Mode);
        }
        m->Run(z80.cycles * kChipClocks, *this);
        z80.SetInterruptLine(m->t.irq);
    }
}

// --- the link ---

void TaitoF2Sound::UpdateNmi() {
    const uint8_t line = m_link.nmiOn && (m_link.status & 3);
    if (line && !m_link.nmiLine) {
        z80.Nmi();
    }
    m_link.nmiLine = line;
}

void TaitoF2Sound::LinkWrite(uint8_t value) {
    value &= 15;
    if (m_link.mainIndex < 4) {
        m_link.toZ80[m_link.mainIndex] = value;
        if (m_link.mainIndex & 1) { // (the byte's second nibble)
            m_link.status |= m_link.mainIndex == 1 ? 1 : 2;
            commands++;
            UpdateNmi();
        }
        m_link.mainIndex++;
    } else if (m_link.mainIndex == 4) {
        // (the Z80 held in reset, and let go)
        if (m_link.stopped && !value) {
            const uint64_t now = z80.cycles;
            z80.Reset();
            z80.cycles = now;
        }
        m_link.stopped = value != 0;
    }
}

uint8_t TaitoF2Sound::LinkRead() {
    if (m_link.mainIndex == 4) {
        return m_link.status;
    }
    if (m_link.mainIndex > 4) {
        return 0;
    }
    if (m_link.mainIndex & 1) {
        m_link.status &= m_link.mainIndex == 1 ? ~4 : ~8;
    }
    return m_link.toMain[m_link.mainIndex++];
}

// --- the Z80's side ---

uint8_t TaitoF2Sound::Read(uint16_t address) {
    if (address < 0x8000) {
        const uint32_t at = address < 0x4000 ? address : (m_link.bank & 3u) * 0x4000u + (address - 0x4000u);
        return at < rom.size() ? rom[at] : 0xFF;
    }
    if (address >= 0xC000 && address < 0xE000) {
        return m_ram[address - 0xC000];
    }
    if (address >= 0xE000 && address < 0xE004) {
        ChipNow();
        const uint8_t value = m->opnb.read(address & 3);
        z80.SetInterruptLine(m->t.irq);
        return value;
    }
    if (address == 0xE201) {
        if (m_link.z80Index == 4) {
            return m_link.status;
        }
        if (m_link.z80Index > 4) {
            return 0;
        }
        const uint8_t value = m_link.toZ80[m_link.z80Index];
        if (m_link.z80Index & 1) {
            m_link.status &= m_link.z80Index == 1 ? ~1 : ~2;
            UpdateNmi();
        }
        m_link.z80Index++;
        return value;
    }
    return 0;
}

void TaitoF2Sound::Write(uint16_t address, uint8_t value) {
    if (address >= 0xC000 && address < 0xE000) {
        const uint8_t was = m_ram[address - 0xC000];
        m_ram[address - 0xC000] = value;
        Z80CodeWritten(z80, address, was, value);
    } else if (address >= 0xE000 && address < 0xE004) {
        ChipNow();
        m->opnb.write(address & 3, value);
        chipWrites++;
        z80.SetInterruptLine(m->t.irq);
    } else if (address == 0xE200) {
        m_link.z80Index = value & 15;
    } else if (address == 0xE201) {
        if (m_link.z80Index < 4) {
            m_link.toMain[m_link.z80Index] = value & 15;
            if (m_link.z80Index & 1) {
                m_link.status |= m_link.z80Index == 1 ? 4 : 8;
            }
            m_link.z80Index++;
        } else if (m_link.z80Index == 5 || m_link.z80Index == 6) {
            m_link.nmiOn = m_link.z80Index == 6;
            UpdateNmi();
        }
    } else if (address == 0xF200) {
        m_link.bank = value & 7;
    }
}

// The chip brought up to the Z80's time now, for an access
void TaitoF2Sound::ChipNow() {
    m->Run(z80.cycles * kChipClocks, *this);
}

void TaitoF2Sound::Image(std::vector<uint8_t> &image) {
    image.assign(0x10000, 0xFF);
    for (unsigned a = 0; a < 0xE000; a++) {
        image[a] = Read(static_cast<uint16_t>(a));
    }
}

void TaitoF2Sound::Serialize(Archive &ar) {
    ar.Mark(0x54465A38);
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
