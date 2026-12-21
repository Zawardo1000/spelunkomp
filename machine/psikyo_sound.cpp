// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The maps, the clocks and the mix are as MAME's psikyo.cpp has them (BSD-3-Clause; Luca Elia, Olivier Galibert, Paul
// Priest); the chips are ymfm's (BSD-3-Clause, Aaron Giles).
#include "psikyo_sound.h"

#include "../runtime/native_z80.h"
#include "../runtime/state.h"
#include "../third_party/ymfm_opl.h"
#include "../third_party/ymfm_opn.h"

#include <algorithm>
#include <cstdlib>
#include <limits>

namespace spelunk {

namespace {
    constexpr uint64_t kNever = std::numeric_limits<uint64_t>::max();
    // The longest the Z80 runs before the chip is looked at (a timer it has just started is seen run out no later)
    constexpr uint64_t kSlice = 256;
} // namespace

struct PsikyoSound::Chip : public ymfm::ymfm_interface {
    std::unique_ptr<ymfm::ym2610> opnb;
    std::unique_ptr<ymfm::ymf278b> opl4;
    const std::vector<uint8_t> *a = nullptr, *b = nullptr;
    // The chip's time is counted in `fine` parts of the Z80's cycle, `scale` of them one of its own clocks: the
    // YM2610's 8 MHz is twice the Z80's 4 MHz or the same as its 8, the YMF278B's 33.8688 MHz 2646 / 625 of its 8
    uint64_t fine = 1, scale = 1, step = 144;

    struct Times { // (kept in a save state)
        uint64_t now = 0; // the time the timers and the busy flag are counted from (a port access, Run)
        uint64_t timerAt[2] = {kNever, kNever};
        uint64_t busyUntil = 0;
        uint64_t sampleAt = 0;
        bool irq = false;
        uint8_t pad[7] = {};
    } t;

    void ymfm_set_timer(uint32_t tnum, int32_t duration) override {
        t.timerAt[tnum] = duration < 0 ? kNever : t.now + static_cast<uint64_t>(duration) * scale;
    }
    void ymfm_set_busy_end(uint32_t clocks) override {
        t.busyUntil = t.now + clocks * scale;
    }
    bool ymfm_is_busy() override {
        return t.now < t.busyUntil;
    }
    void ymfm_update_irq(bool asserted) override {
        t.irq = asserted;
    }
    uint8_t ymfm_external_read(ymfm::access_class type, uint32_t address) override {
        const std::vector<uint8_t> *from = type == ymfm::ACCESS_ADPCM_B ? b : type == ymfm::ACCESS_IO ? nullptr : a;
        return from && address < from->size() ? (*from)[address] : 0;
    }
    uint64_t NextTimer() const {
        return std::min(t.timerAt[0], t.timerAt[1]);
    }
    // Everything due up to `to`: timers run out, samples made (while held too: the chip says when a sample has ended)
    void Run(uint64_t to, PsikyoSound &side) {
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
            // (one speaker, every output of the chip into it: whole, but 0.55 of the YM2610's on Gunbird's board)
            int32_t mix = 0;
            if (opl4) {
                ymfm::ymf278b::output_data sample;
                opl4->generate(&sample);
                for (int32_t v : sample.data) {
                    mix += v;
                }
            } else {
                ymfm::ym2610::output_data sample;
                opnb->generate(&sample);
                mix = sample.data[0] + sample.data[1] + sample.data[2];
                if (side.m_kind == Kind::Sh302c) {
                    mix = mix * 55 / 100;
                }
            }
            if (!side.held) {
                side.out.push_back(static_cast<int16_t>(std::clamp(mix, -32768, 32767)));
                side.peak = std::max(side.peak, std::abs(mix));
            }
            t.sampleAt += step;
        }
        t.now = to;
    }
};

PsikyoSound::PsikyoSound()
    : z80(*this)
    , m(std::make_unique<Chip>()) {}

PsikyoSound::~PsikyoSound() = default;

void PsikyoSound::Reset(Kind kind) {
    m_kind = kind;
    m->opnb.reset();
    m->opl4.reset();
    m->t = {};
    m->a = &samples;
    m->b = samplesB.empty() ? &samples : &samplesB;
    if (kind == Kind::Sh404) {
        m->opl4 = std::make_unique<ymfm::ymf278b>(*m);
        m->opl4->reset();
        m->fine = 2646;
        m->scale = 625;
        m->step = 768 * m->scale;
    } else {
        m->opnb = std::make_unique<ymfm::ym2610>(*m);
        m->opnb->set_fidelity(ymfm::OPN_FIDELITY_MED); // (a sample every 144 clocks, as the chip's own DAC)
        m->opnb->reset();
        m->fine = kind == Kind::Sh201b ? 2 : 1;
        m->scale = 1;
        m->step = 144;
    }
    m->t.sampleAt = m->step;
    m_ram.assign(kind == Kind::Sh201b ? 0x800 : 0x200, 0);
    m_latch = {};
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

void PsikyoSound::RunTo(uint64_t cpuCycles) {
    const uint64_t to = cpuCycles / (m_kind == Kind::Sh201b ? 4 : 2);
    while (z80.cycles < to) {
        const uint64_t timer = m->NextTimer() == kNever ? kNever : (m->NextTimer() + m->fine - 1) / m->fine;
        const uint64_t slice = std::max(z80.cycles + 1, std::min({to, timer, z80.cycles + kSlice}));
        z80.Run(slice, z80Mode);
        m->Run(z80.cycles * m->fine, *this);
        z80.SetInterruptLine(m->t.irq);
    }
}

void PsikyoSound::Command(uint8_t value) {
    m_latch.value = value;
    if (!m_latch.pending) { // (the line goes up once: the Z80 takes an edge)
        m_latch.pending = 1;
        z80.Nmi();
    }
    commands++;
}

// --- the Z80's side ---

uint8_t PsikyoSound::Read(uint16_t address) {
    const unsigned ram = address - RamStart();
    if (ram < m_ram.size()) {
        return m_ram[ram];
    }
    uint32_t at = address;
    if (address >= 0x8000) {
        // (SH201B's bank is the 32 KB of the ROM it names; the later boards' starts 200h into it, where the RAM ends)
        at = m_latch.bank * 0x8000u + (address - 0x8000u);
    }
    return at < rom.size() ? rom[at] : 0xFF;
}

void PsikyoSound::Write(uint16_t address, uint8_t value) {
    const unsigned at = address - RamStart();
    if (at < m_ram.size()) {
        const uint8_t was = m_ram[at];
        m_ram[at] = value;
        Z80CodeWritten(z80, address, was, value);
    }
}

// The chip brought up to the Z80's time now, for an access
void PsikyoSound::ChipNow() {
    m->Run(z80.cycles * m->fine, *this);
}

uint8_t PsikyoSound::In(uint16_t port) {
    port &= 0xFF;
    const unsigned chip = m_kind == Kind::Sh404 ? port - 0x08 : m_kind == Kind::Sh302c ? port - 0x04 : port;
    if (chip < (m_kind == Kind::Sh404 ? 6u : 4u)) {
        ChipNow();
        const uint8_t value = m->opl4 ? m->opl4->read(chip) : m->opnb->read(chip);
        z80.SetInterruptLine(m->t.irq);
        return value;
    }
    if (port == (m_kind == Kind::Sh404 ? 0x10 : 0x08)) {
        return m_latch.value;
    }
    return 0; // (as MAME: nothing there)
}

void PsikyoSound::Out(uint16_t port, uint8_t value) {
    port &= 0xFF;
    const unsigned chip = m_kind == Kind::Sh404 ? port - 0x08 : m_kind == Kind::Sh302c ? port - 0x04 : port;
    if (chip < (m_kind == Kind::Sh404 ? 6u : 4u)) {
        ChipNow();
        if (m->opl4) {
            m->opl4->write(chip, value);
        } else {
            m->opnb->write(chip, value);
        }
        chipWrites++;
        z80.SetInterruptLine(m->t.irq);
    } else if (port == (m_kind == Kind::Sh201b ? 0x04 : 0x00)) {
        m_latch.bank = m_kind == Kind::Sh201b ? value & 3 : (value >> 4) & 3;
    } else if (port == (m_kind == Kind::Sh404 ? 0x18 : 0x0C)) {
        m_latch.pending = 0;
    }
}

void PsikyoSound::Image(std::vector<uint8_t> &image) {
    image.resize(0x10000);
    for (unsigned a = 0; a < 0x10000; a++) {
        image[a] = Read(static_cast<uint16_t>(a));
    }
}

void PsikyoSound::Serialize(Archive &ar) {
    ar.Mark(0x50535A38);
    z80.Serialize(ar);
    ar.Vec(m_ram);
    ar.Pod(m_latch);
    std::vector<uint8_t> chip;
    auto keep = [&](bool saving) {
        ymfm::ymfm_saved_state state(chip, saving);
        if (m->opl4) {
            m->opl4->save_restore(state);
        } else if (m->opnb) {
            m->opnb->save_restore(state);
        }
    };
    if (ar.Saving()) {
        keep(true);
    }
    ar.Vec(chip);
    if (!ar.Saving() && ar.Ok()) {
        keep(false);
    }
    ar.Pod(m->t);
}

} // namespace spelunk
