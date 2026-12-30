// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Seta's 68000 boards (seta.h): the memory maps, the ports, the timer and the frame. The picture is seta_video.cpp.
#include "seta.h"

#include "../runtime/state.h"

#include <algorithm>

namespace spelunk {

Seta::Seta()
    : cpu(*this)
    , ram(0x10000, 0)
    , m_palette(0x8000, 0)
    , m_sprites(0xA000, 0)
    , m_dots(static_cast<size_t>(kWidth) * kHeight, 0)
    , m_picture(static_cast<size_t>(kWidth) * kHeight, 0xFF000000u) {
    for (std::vector<uint16_t> &layer : m_layers) {
        layer.assign(0x8000, 0);
    }
    cpu.ram = ram.data();
    cpu.ramSize = 0x10000;
}

void Seta::Reset() {
    std::fill(ram.begin(), ram.end(), 0);
    for (std::vector<uint16_t> *memory : {&m_palette, &m_layers[0], &m_layers[1]}) {
        std::fill(memory->begin(), memory->end(), uint16_t{0});
    }
    std::fill(m_sprites.begin(), m_sprites.end(), uint16_t{0xFFFF});
    std::fill(std::begin(m_heights), std::end(m_heights), uint8_t{0xFF});
    std::fill(std::begin(m_spriteControl), std::end(m_spriteControl), uint8_t{0xFF});
    std::memset(m_scroll, 0, sizeof m_scroll);
    m_spare = 0;
    m_order = m_lastShot = 0;
    std::fill(std::begin(m_irq), std::end(m_irq), false);
    m_spritesWritten = spritesWritten = m_turned = m_ownTurn = false;
    m_taken = {};
    m_timer = {};
    m_lines = 0;
    cpu.ramBase = map == Map::Daioh ? 0x100000 : 0x200000;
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

uint16_t Seta::Read16(uint32_t address) {
    address &= 0xFFFFFE;
    if (address + 1 < program.size()) {
        return static_cast<uint16_t>((program[address] << 8) | program[address + 1]);
    }
    if (address - cpu.ramBase < 0x10000) {
        return static_cast<uint16_t>((ram[address & 0xFFFF] << 8) | ram[(address & 0xFFFF) + 1]);
    }
    const uint32_t word = (address & 0xFFFF) >> 1;
    switch (address >> 16) {
    case 0x40:
    case 0x50:
    case 0x60: return ReadPort(address);
    case 0x70: return m_palette[word];
    case 0x80:
    case 0x88: return m_layers[address >> 19 & 1][word];
    case 0x90:
    case 0x98: return word < 3 ? m_scroll[address >> 19 & 1][word] : 0;
    case 0xA0: return word < 0x300 ? m_heights[word] : word < 0x304 ? m_spriteControl[word - 0x300] : 0;
    case 0xA8: return word ? 0 : m_spare;
    case 0xB0:
    case 0xB1: return (address & 0x1FFFF) < 0x14000 ? m_sprites[(address & 0x1FFFF) >> 1] : 0;
    default: break;
    }
    if (map == Map::MadShark && (address >> 16) == 0xC0) {
        return address < 0xC00008 ? ReadTimer(word) : 0;
    }
    if ((address >> 16) == (map == Map::Daioh ? 0xC0u : 0xD0u) && word < 0x2000) {
        if (sideRun) {
            sideReadUnsure = true; // (a voice may have ended since: the chip is brought up to now by the real read)
        } else {
            sound.RunTo(cpu.cycles);
        }
        return sound.Read(word);
    }
    return 0;
}

uint8_t Seta::Read8(uint32_t address) {
    return static_cast<uint8_t>(Read16(address) >> (address & 1 ? 0 : 8));
}

uint16_t Seta::Fetch16(uint32_t address) {
    return Read16(address);
}

// A write to anything but work RAM: the bytes `mask` covers
void Seta::WriteVideo(uint32_t address, uint16_t value, uint16_t mask) {
    const uint32_t word = (address & 0xFFFF) >> 1;
    auto put = [&](uint16_t &into) { into = static_cast<uint16_t>((into & ~mask) | (value & mask)); };
    const bool low = mask & 0xFF;
    switch (address >> 16) {
    case 0x50:
    case 0x60:
        if (low) {
            WritePort(address, static_cast<uint8_t>(value));
        }
        return;
    case 0x70: {
        // (the lines the beam has passed keep the colours they had)
        if (((m_palette[word] ^ value) & mask) && word >= 0x200 && word < 0x800) {
            const uint64_t now = cpu.WriteTime(), start = FrameStart(frame);
            DrawLinesTo(now > start ? static_cast<int>((now - start) / kLineCycles) - static_cast<int>(kLines - kFirstLine) - kTop + 1 : 0);
        }
        put(m_palette[word]);
        return;
    }
    case 0x80:
    case 0x88: put(m_layers[address >> 19 & 1][word]); return;
    case 0x90:
    case 0x98:
        if (word < 3) {
            put(m_scroll[address >> 19 & 1][word]);
        }
        return;
    case 0xA0:
        if (low && word < 0x300) {
            m_heights[word] = static_cast<uint8_t>(value);
            m_spritesWritten = true;
        } else if (low && word < 0x304) {
            uint8_t &reg = m_spriteControl[word - 0x300];
            if (word == 0x301 && (value & 0x20) && ((reg ^ value) & 0x40)) {
                m_turned = m_ownTurn = true;
            } else if (word == 0x301 && !(value & 0x20)) {
                m_ownTurn = false;
            }
            reg = static_cast<uint8_t>(value);
        }
        return;
    case 0xA8:
        if (!word) {
            put(m_spare);
        }
        return;
    case 0xB0:
    case 0xB1:
        if ((address & 0x1FFFF) < 0x14000) {
            put(m_sprites[(address & 0x1FFFF) >> 1]);
        }
        return;
    default: break;
    }
    if (map == Map::MadShark && (address >> 16) == 0xC0) {
        if (low && address < 0xC00008) {
            WriteTimer(word, static_cast<uint8_t>(value));
        }
    } else if ((address >> 16) == (map == Map::Daioh ? 0xC0u : 0xD0u) && word < 0x2000) {
        sound.RunTo(cpu.WriteTime());
        sound.Write(word, value); // (the chip takes the bus's whole word, a byte written or two)
    }
}

void Seta::Write16(uint32_t address, uint16_t value) {
    address &= 0xFFFFFE;
    if (address - cpu.ramBase < 0x10000) {
        ram[address & 0xFFFF] = static_cast<uint8_t>(value >> 8);
        ram[(address & 0xFFFF) + 1] = static_cast<uint8_t>(value);
        return;
    }
    WriteVideo(address, value, 0xFFFF);
}

void Seta::Write8(uint32_t address, uint8_t value) {
    address &= 0xFFFFFF;
    if (address - cpu.ramBase < 0x10000) {
        ram[address & 0xFFFF] = value;
        return;
    }
    // (the 68000 puts a byte written on both halves of the bus)
    WriteVideo(address & ~1u, static_cast<uint16_t>(value * 0x101), address & 1 ? 0x00FF : 0xFF00);
}

// --- the ports ---

uint8_t Seta::ReadPort(uint32_t address) {
    const uint32_t system = this->system | systemHeld;
    auto player = [&](int n) {
        if (onInputRead && !sideRun) {
            onInputRead(onInputReadContext);
        }
        const uint32_t in = inputs[n];
        uint32_t held = 0;
        held |= in & kInLeft ? 0x01 : 0;
        held |= in & kInRight ? 0x02 : 0;
        held |= in & kInUp ? 0x04 : 0;
        held |= in & kInDown ? 0x08 : 0;
        held |= in & kInButton1 ? 0x10 : 0;
        held |= in & kInButton2 ? 0x20 : 0;
        held |= in & kInButton3 && map == Map::Daioh ? 0x40 : 0; // (Mad Shark has two buttons, and its makers' switches a use for this one)
        held |= system & (n ? kSysStart2 : kSysStart1) ? 0x80 : 0;
        return static_cast<uint8_t>(~held);
    };
    auto coins = [&] {
        uint32_t held = dips[1] & 1 ? 0 : 0x80;
        held |= system & kSysCoin1 ? 0x01 : 0;
        held |= system & kSysCoin2 ? 0x02 : 0;
        held |= system & kSysService ? 0x04 : 0;
        return static_cast<uint8_t>(~held);
    };
    if (map == Map::Daioh) {
        switch (address) {
        case 0x400000: return player(0);
        case 0x400002: return player(1);
        case 0x400004: return coins();
        case 0x500006: {
            // Buttons 4 to 6, the bombs of the three shots. Here the fourth is the bomb of the shot last held (a
            // player's lowest, where there are more): m_lastShot has a pair of bits for each, seen to once a frame
            uint32_t held = 0;
            for (int n = 0; n < 2; n++) {
                held |= inputs[n] & kInButton4 ? 1u << ((m_lastShot >> (n * 2) & 3) + 3 * n) : 0;
            }
            return static_cast<uint8_t>(~held);
        }
        case 0x600000: return static_cast<uint8_t>(dips[0] >> 8) & (system & kSysTest ? 0xFD : 0xFF);
        case 0x600002: return static_cast<uint8_t>(dips[0]);
        default: return 0;
        }
    }
    switch (address) {
    case 0x500000: return player(0);
    case 0x500002: return player(1);
    case 0x500004: return coins();
    case 0x500008: return static_cast<uint8_t>(dips[0] >> 8);
    case 0x50000A: return static_cast<uint8_t>(dips[0]) & (system & kSysTest ? 0x7F : 0xFF);
    default: return 0;
    }
}

void Seta::WritePort(uint32_t address, uint8_t value) {
    // (the coins' counters and locks, at the word before the layers' order, do nothing here)
    if (address == (map == Map::Daioh ? 0x500002u : 0x600002u)) {
        m_order = value;
    } else if (map == Map::MadShark && (address == 0x600004 || address == 0x600006)) {
        m_irq[address == 0x600004 ? 0 : 1] = false;
        UpdateIrq(cpu.WriteTime());
    }
}

// --- the interrupts and the timer ---

void Seta::UpdateIrq(uint64_t at) {
    const uint8_t first = map == Map::Daioh ? 1 : 2, second = map == Map::Daioh ? 2 : 4;
    cpu.SetInterruptLevel(m_irq[1] ? second : m_irq[0] ? first : 0, at);
}

void Seta::InterruptAck(unsigned level) {
    if (map == Map::Daioh) { // (Mad Shark's are held until the game writes that it has them: WritePort)
        m_irq[level == 2 ? 1 : 0] = false;
        UpdateIrq(cpu.cycles);
    }
}

// The counter is loaded at the count after its last byte is written; its output falls and rises again once in `count` counts
// (in modes 2 and 3; in mode 0 it rises once). The other two counters have no clock
void Seta::WriteTimer(unsigned reg, uint8_t value) {
    if (reg == 3) {
        const unsigned access = value >> 4 & 3;
        if (value >> 6 == 0 && access) {
            m_timer = {};
            m_timer.access = static_cast<uint8_t>(access);
            m_timer.mode = static_cast<uint8_t>(value >> 1 & (value & 4 ? 3 : 7));
        }
        return;
    }
    if (reg != 0) {
        return;
    }
    if (m_timer.access == 3 && !m_timer.wroteLow) {
        m_timer.low = value;
        m_timer.wroteLow = 1;
        return;
    }
    m_timer.wroteLow = 0;
    const uint32_t count = m_timer.access == 3 ? static_cast<uint32_t>(value << 8 | m_timer.low) : m_timer.access == 2 ? static_cast<uint32_t>(value << 8) : value;
    const bool running = m_timer.count && m_timer.riseAt != kNever && m_timer.mode;
    m_timer.count = count ? count : 0x10000;
    if (!running) { // (running, the new count is taken as the old one ends)
        m_timer.riseAt = (cpu.WriteTime() / kCountCycles + 1 + m_timer.count) * kCountCycles;
        if (!sideRun) {
            cpu.StopAt(m_timer.riseAt); // (its interrupt there, though this run was to go on past it)
        }
    }
}

uint8_t Seta::ReadTimer(unsigned reg) {
    if (reg != 0 || !m_timer.count || m_timer.riseAt == kNever) {
        return 0;
    }
    const uint64_t left = m_timer.riseAt > cpu.cycles ? (m_timer.riseAt - cpu.cycles) / kCountCycles : 0;
    const uint32_t value = static_cast<uint32_t>(m_timer.mode == 3 ? left * 2 % m_timer.count & ~1u : left);
    if (sideRun) {
        sideReadUnsure = true;
        return 0;
    }
    const bool high = m_timer.access == 2 || (m_timer.access == 3 && m_timer.readLow);
    m_timer.readLow = m_timer.access == 3 && !m_timer.readLow;
    return static_cast<uint8_t>(value >> (high ? 8 : 0));
}

void Seta::TimerRose() {
    const uint64_t at = m_timer.riseAt;
    m_timer.riseAt = m_timer.mode == 2 || m_timer.mode == 3 ? at + m_timer.count * kCountCycles : kNever;
    m_irq[1] = true;
    UpdateIrq(at);
}

// --- the frame ---

// The CPU run to `until`, the timer's interrupts where they fall
void Seta::RunTo(uint64_t until, bool exact) {
    while (cpu.cycles < until || m_timer.riseAt <= until) {
        const uint64_t to = std::min(until, m_timer.riseAt);
        cpu.Run(to, mode, exact || m_timer.riseAt <= to + cpu.exactTail); // (nor past an interrupt soon after this run)
        while (m_timer.riseAt <= cpu.cycles) {
            TimerRose();
        }
    }
    sound.RunTo(until);
}

void Seta::RunFrame() {
    const uint64_t start = FrameStart(frame);
    auto lineAt = [&](unsigned line) { return start + uint64_t{(line + kLines - kFirstLine) % kLines} * kLineCycles; };
    for (int n = 0; n < 2; n++) {
        for (int shot = 2; shot >= 0; shot--) {
            if (inputs[n] & (kInButton1 << shot)) {
                m_lastShot = static_cast<uint8_t>((m_lastShot & ~(3 << (n * 2))) | shot << (n * 2));
            }
        }
    }
    spritesWritten = false;
    m_spritesWritten = false;
    m_lines = 0;
    m_irq[0] = true;
    UpdateIrq(start);

    constexpr unsigned kBlankLine = kTop + kHeight, kSpritesLine = kLines - 5, kMiddleLine = 112;
    if (kBlankLine != kFirstLine) {
        RunTo(lineAt(kBlankLine), true);
    }
    TakeLayers();
    RunTo(lineAt(kSpritesLine), true);
    TakeSprites();
    if (!noPicture) {
        tap ? Compose<true>() : Compose<false>();
    }
    // (in steps, for a timer started in one of them to be seen no later)
    constexpr unsigned kStep = 8;
    for (unsigned line = kStep; line <= kFirstLine; line += kStep) {
        RunTo(lineAt(line - 1) + kLineCycles, line == kMiddleLine || line == kFirstLine);
        if (line == kMiddleLine && map == Map::Daioh) {
            m_irq[1] = true;
            UpdateIrq(lineAt(line));
        }
    }
    DrawLinesTo(kHeight);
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

uint64_t Seta::StateHashPart(uint32_t part, uint32_t parts) const {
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

uint64_t Seta::StateHash() const {
    Mixer mix;
    mix(ram.data(), ram.size());
    for (const std::vector<uint16_t> *memory : {&m_palette, &m_layers[0], &m_layers[1], &m_sprites}) {
        mix(memory->data(), memory->size() * 2);
    }
    mix(m_heights, sizeof m_heights);
    mix(m_spriteControl, sizeof m_spriteControl);
    mix(m_scroll, sizeof m_scroll);
    mix(&m_order, sizeof m_order);
    mix(&m_taken, sizeof m_taken);
    mix(&m_timer, sizeof m_timer);
    mix(cpu.d, sizeof cpu.d);
    mix(cpu.a, sizeof cpu.a);
    mix(&cpu.pc, sizeof cpu.pc);
    const uint16_t sr = cpu.SR();
    mix(&sr, sizeof sr);
    mix(&cpu.cycles, sizeof cpu.cycles);
    sound.Hash(mix);
    return mix.h;
}

void Seta::Serialize(Archive &ar) {
    ar.Mark(0x53455441);
    cpu.Serialize(ar);
    ar.Vec(ram);
    ar.Vec(m_palette);
    ar.Vec(m_layers[0]);
    ar.Vec(m_layers[1]);
    ar.Vec(m_sprites);
    ar.Pod(m_heights);
    ar.Pod(m_spriteControl);
    ar.Pod(m_scroll);
    ar.Pod(m_spare);
    ar.Pod(m_order);
    ar.Pod(m_lastShot);
    ar.Pod(m_irq);
    ar.Pod(m_spritesWritten);
    ar.Pod(m_turned);
    ar.Pod(m_ownTurn);
    ar.Pod(m_taken);
    ar.Pod(m_timer);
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

void Seta::KeepNow(bool exact, int which) {
    m_kept[which].clear();
    Archive ar(m_kept[which], true);
    Serialize(ar);
    ar.Pod(inputs);
    ar.Pod(system);
    sound.held = !exact;
}
void Seta::PutBack(int which) {
    sound.held = false;
    Archive ar(m_kept[which], false);
    Serialize(ar);
    ar.Pod(inputs);
    ar.Pod(system);
}
void Seta::SetAside(Aside &to) {
    to.state.clear();
    Archive ar(to.state, true);
    Serialize(ar);
    ar.Pod(inputs);
    ar.Pod(system);
    to.picture = m_picture;
}
void Seta::Trade(Aside &with, bool hold) {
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
