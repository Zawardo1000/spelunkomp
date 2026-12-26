// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Face's LINDA board (linda.h): the memory map, the ports, the watchdog and the frame. The picture is linda_video.cpp.
#include "linda.h"

#include "../runtime/state.h"

#include <algorithm>

namespace spelunk {

Linda::Linda()
    : cpu(*this)
    , ram(0x10000, 0)
    , m_palette(0x1800, 0)
    , m_sprites(0x8000, 0)
    , m_taken(kListWords, 0)
    , m_dots(kWidth * kHeight, 0)
    , m_ranks(kWidth * kHeight, 0)
    , m_picture(kWidth * kHeight, 0xFF000000u) {
    for (std::vector<uint16_t> &layer : m_layers) {
        layer.assign(0x1000, 0);
    }
    cpu.ram = ram.data();
    cpu.ramBase = 0x100000;
    cpu.ramSize = 0x10000;
}

void Linda::Reset() {
    std::fill(ram.begin(), ram.end(), 0);
    for (std::vector<uint16_t> *memory : {&m_palette, &m_layers[0], &m_layers[1], &m_sprites, &m_taken}) {
        std::fill(memory->begin(), memory->end(), uint16_t{0});
    }
    std::memset(m_scroll, 0, sizeof m_scroll);
    std::memset(m_view, 0, sizeof m_view);
    m_blankIrq = m_spritesWritten = spritesWritten = false;
    m_heard = 0;
    cpu.rom = program.data();
    cpu.romSize = static_cast<uint32_t>(program.size());
    cpu.cycles = 0;
    cpu.Reset(true);
    frame = 0;
    pictures = 0;
    sound.Reset();
    UpdateIrq(0);
}

// --- memory ---

// The word of the video's memory at an address, or none. An 038 has 2,048 words of tiles, then 1,024 of its lines' own
// scroll, then as many it does not look at
uint16_t *Linda::Video(uint32_t address) {
    const uint32_t word = (address & 0xFFFF) >> 1;
    switch (address >> 16) {
    case 0x20:
    case 0x30: return (address & 0xFFFF) < 6 ? &m_scroll[(address >> 20) - 2][word] : nullptr;
    case 0x40:
    case 0x50: return word < 0x1000 ? &m_layers[(address >> 20) - 4][word] : nullptr;
    case 0x60: return word < 0x1800 ? &m_palette[word] : nullptr;
    case 0x70: return &m_sprites[word];
    case 0xB0: return word < 8 ? &m_view[word] : nullptr;
    default: return nullptr;
    }
}

uint16_t Linda::Read16(uint32_t address) {
    address &= 0xFFFFFE;
    if (address + 1 < program.size()) {
        return static_cast<uint16_t>((program[address] << 8) | program[address + 1]);
    }
    if ((address >> 16) == 0x10) {
        return static_cast<uint16_t>((ram[address & 0xFFFF] << 8) | ram[(address & 0xFFFF) + 1]);
    }
    const uint16_t *word = Video(address);
    return word ? *word : ReadPort(address);
}

uint8_t Linda::Read8(uint32_t address) {
    return static_cast<uint8_t>(Read16(address) >> (address & 1 ? 0 : 8));
}

uint16_t Linda::Fetch16(uint32_t address) {
    return Read16(address);
}

void Linda::Write16(uint32_t address, uint16_t value) {
    address &= 0xFFFFFE;
    if ((address >> 16) == 0x10) {
        ram[address & 0xFFFF] = static_cast<uint8_t>(value >> 8);
        ram[(address & 0xFFFF) + 1] = static_cast<uint8_t>(value);
    } else if (uint16_t *word = Video(address)) {
        *word = value;
        m_spritesWritten = m_spritesWritten || (address >> 16) == 0x70;
    } else if (address == 0xC00000) {
        sound.RunTo(cpu.WriteTime());
        sound.Command(static_cast<uint8_t>(value));
    } else if (address == 0xB00018) {
        Heard();
    }
}

void Linda::Write8(uint32_t address, uint8_t value) {
    address &= 0xFFFFFF;
    if ((address >> 16) == 0x10) {
        ram[address & 0xFFFF] = value;
    } else if (uint16_t *word = Video(address & ~1u)) {
        *word = static_cast<uint16_t>(address & 1 ? (*word & 0xFF00) | value : (*word & 0x00FF) | value << 8);
        m_spritesWritten = m_spritesWritten || (address >> 16) == 0x70;
    } else {
        Write16(address, static_cast<uint16_t>(value * 0x101));
    }
}

// --- the ports ---

uint16_t Linda::ReadPort(uint32_t address) {
    const uint32_t system = this->system | systemHeld;
    auto player = [&](int n) {
        if (onInputRead && !sideRun) {
            onInputRead(onInputReadContext);
        }
        const uint32_t in = inputs[n];
        uint32_t held = 0;
        held |= in & kInUp ? 0x01 : 0;
        held |= in & kInDown ? 0x02 : 0;
        held |= in & kInLeft ? 0x04 : 0;
        held |= in & kInRight ? 0x08 : 0;
        held |= in & kInButton1 ? 0x10 : 0;
        held |= system & (n ? kSysStart2 : kSysStart1) ? 0x80 : 0;
        held |= system & (n ? kSysCoin2 : kSysCoin1) ? 0x100 : 0;
        if (n) {
            held |= system & kSysService ? 0x200 : 0;
        } else {
            held |= 0x800; // (always low, or the program does not start)
        }
        return static_cast<uint16_t>(~held);
    };
    switch (address) {
    case 0x800000: return player(0);
    case 0x800002: return player(1);
    case 0xA00000: return dips[0];
    case 0xA00002: return dips[1] & (system & kSysTest ? 0x7FFF : 0xFFFF);
    case 0xB0001E:
        if (!sideRun) {
            Heard();
        }
        return 0x0C00; // (what the game waits for as it starts)
    case 0xC00000:
        if (sideRun) {
            sideReadUnsure = true; // (the sound side is brought up to now by the real read)
            return 0;
        }
        sound.RunTo(cpu.cycles);
        return sound.Answer();
    default: return 0;
    }
}

// --- the frame ---

void Linda::RunTo(uint64_t until, bool exact) {
    while (cpu.cycles < until) {
        const uint64_t late = m_heard + kWatchdogCycles;
        cpu.Run(std::min(until, std::max(late, cpu.cycles + 1)), mode, exact || late < until);
        if (cpu.cycles >= m_heard + kWatchdogCycles) {
            // (the CPUs and the sound chip begin again; every RAM is left as it is)
            const uint64_t now = cpu.cycles;
            sound.RunTo(now);
            sound.Restart();
            cpu.Reset(true);
            cpu.cycles = now;
            m_blankIrq = false;
            UpdateIrq(now);
            Heard();
        }
    }
    sound.RunTo(until);
}

void Linda::RunFrame() {
    const uint64_t start = FrameStart(frame), end = FrameStart(frame + 1);
    m_spritesWritten = false;
    m_blankIrq = true;
    UpdateIrq(start);
    for (unsigned step = 1; step <= kSoundSteps; step++) {
        RunTo(start + (end - start) * step / kSoundSteps, step == kSoundSteps);
    }
    if (oneFrameLess) {
        TakeSprites(m_taken);
    }
    if (!noPicture) {
        tap ? Compose<true>(m_taken) : Compose<false>(m_taken);
    }
    TakeSprites(m_taken);
    spritesWritten = m_spritesWritten;
    pictures += spritesWritten;
    frame++;
}

// --- what is kept ---

namespace {
    struct Mixer {
        uint64_t h = 0xCBF29CE484222325ull;
        void operator()(const void *p, size_t size) {
            const uint8_t *bytes = static_cast<const uint8_t *>(p);
            for (size_t i = 0; i < size; i++) {
                h = (h ^ bytes[i]) * 0x100000001B3ull;
            }
        }
    };
} // namespace

uint64_t Linda::StateHashPart(uint32_t part, uint32_t parts) const {
    Mixer mix;
    const size_t from = ram.size() * part / parts, to = ram.size() * (part + 1) / parts;
    mix(ram.data() + from, to - from);
    if (part == 0) {
        mix(cpu.d, sizeof cpu.d);
        mix(cpu.a, sizeof cpu.a);
        mix(&cpu.pc, sizeof cpu.pc);
        mix(&cpu.cycles, sizeof cpu.cycles);
    }
    return mix.h;
}

uint64_t Linda::StateHash() const {
    Mixer mix;
    mix(ram.data(), ram.size());
    for (const std::vector<uint16_t> *memory : {&m_palette, &m_layers[0], &m_layers[1], &m_sprites}) {
        mix(memory->data(), memory->size() * 2);
    }
    mix(m_scroll, sizeof m_scroll);
    mix(m_view, sizeof m_view);
    mix(cpu.d, sizeof cpu.d);
    mix(cpu.a, sizeof cpu.a);
    mix(&cpu.pc, sizeof cpu.pc);
    const uint16_t sr = cpu.SR();
    mix(&sr, sizeof sr);
    mix(&cpu.cycles, sizeof cpu.cycles);
    sound.Hash(mix);
    return mix.h;
}

void Linda::Serialize(Archive &ar) {
    ar.Mark(0x4C494E44);
    cpu.Serialize(ar);
    ar.Vec(ram);
    ar.Vec(m_palette);
    ar.Vec(m_layers[0]);
    ar.Vec(m_layers[1]);
    ar.Vec(m_sprites);
    ar.Vec(m_taken);
    ar.Pod(m_scroll);
    ar.Pod(m_view);
    ar.Pod(m_heard);
    ar.Pod(m_blankIrq);
    ar.Pod(m_spritesWritten);
    sound.Serialize(ar);
    ar.Pod(dips);
    ar.Pod(frame);
    ar.Pod(pictures);
    ar.Pod(systemHeld);
    ar.Pod(featureWords);
    if (!ar.Saving()) {
        cpu.ram = ram.data();
    }
}

void Linda::KeepNow(bool exact, int which) {
    m_kept[which].clear();
    Archive ar(m_kept[which], true);
    Serialize(ar);
    ar.Pod(inputs);
    ar.Pod(system);
    sound.held = !exact;
}
void Linda::PutBack(int which) {
    sound.held = false;
    Archive ar(m_kept[which], false);
    Serialize(ar);
    ar.Pod(inputs);
    ar.Pod(system);
}
void Linda::SetAside(Aside &to) {
    to.state.clear();
    Archive ar(to.state, true);
    Serialize(ar);
    ar.Pod(inputs);
    ar.Pod(system);
    to.picture = m_picture;
}
void Linda::Trade(Aside &with, bool hold) {
    m_traded.clear();
    {
        Archive out(m_traded, true);
        Serialize(out);
        out.Pod(inputs);
        out.Pod(system);
    }
    Archive in(with.state, false);
    Serialize(in);
    in.Pod(inputs);
    in.Pod(system);
    with.state.swap(m_traded);
    m_picture.swap(with.picture);
    sound.held = hold;
}

} // namespace spelunk
