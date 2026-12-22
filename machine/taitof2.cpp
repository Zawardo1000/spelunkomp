// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Taito's F2 board (taitof2.h): the memory map, the ports, the chips' waits and the frame. The picture is
// taitof2_video.cpp. docs/TAITOF2.md says where each time comes from.
#include "taitof2.h"

#include "../runtime/state.h"

#include <algorithm>

namespace spelunk {

TaitoF2::TaitoF2()
    : cpu(*this)
    , ram(0x10000, 0)
    , m_palette(0x1000, 0)
    , m_layers(0x8000, 0)
    , m_sprites(0x8000, 0)
    , m_reading(kListed)
    , m_shown(kListed)
    , m_picture(kWidth * kHeight, 0xFF000000u)
    , m_layerDots(kWidth * kHeight, 0) {
    cpu.ram = ram.data();
    cpu.ramBase = 0x100000;
    cpu.ramSize = 0x10000;
    cpu.accessWait = AccessWait;
    cpu.accessWaitBoard = this;
    cpu.clearReads = true;
}

void TaitoF2::Reset() {
    std::fill(ram.begin(), ram.end(), 0);
    for (std::vector<uint16_t> *memory : {&m_palette, &m_layers, &m_sprites}) {
        std::fill(memory->begin(), memory->end(), 0);
    }
    std::fill(std::begin(m_scroll), std::end(m_scroll), 0);
    std::fill(std::begin(m_mix), std::end(m_mix), 0);
    std::fill(m_reading.begin(), m_reading.end(), Sprite{});
    std::fill(m_shown.begin(), m_shown.end(), Sprite{});
    m_reader = {};
    m_read = 0;
    m_flip[0] = m_flip[1] = 0;
    m_coins = 0;
    m_blankIrq = m_placedIrq = m_spritesWritten = spritesWritten = false;
    m_lines = 0;
    m_spritesDrawn = false;
    cpu.rom = program.data();
    cpu.romSize = static_cast<uint32_t>(program.size());
    cpu.cycles = 0;
    cpu.Reset(true);
    frame = 0;
    pictures = 0;
    sound.Reset();
    UpdateIrq(0);
}

// --- the video chips' waits ---

// The 68000 looks for a chip's answer two and a half cycles into a bus cycle, then again each cycle; its address is out
// one cycle in, and its data strobes for a write two. Work RAM, the program, the ports and the TC0100SCN's registers
// answer in time. The times here are fitted to the core running (docs/TAITOF2.md)
uint32_t TaitoF2::AccessWait(const void *, uint32_t address, uint64_t cycles, bool write) {
    if (address < 0x200000 || address >= 0x910000) {
        return 0;
    }
    // (in 12,000ths of a tick: a cycle is 13,343 of them. A quarter: the board's crystal, four to a tick)
    constexpr uint64_t kTick = kCpuKHz, kCycle = kTickKHz, kQuarter = kTick / 4;
    const uint64_t begun = cycles * kCycle, looked = begun + kCycle * 5 / 2;
    uint64_t answered;
    if (address >= 0x900000) {
        // The sprites: the CPU is let in once a pixel, and not while the sprite chip has them (from the blank until every
        // sprite is placed, then 36 ticks of each 256, as an entry is read)
        constexpr uint64_t kPixel = 8, kFrame = kFrameTicks * 4, kPlaced = kPlacedTicks * 4; // (quarters)
        const uint64_t asked = (begun + kCycle + kQuarter / 2 - 1) / kQuarter; // (half a quarter late is in time)
        uint64_t in = (asked + kPixel - 7) / kPixel * kPixel + 6;
        const uint64_t into = in % kFrame;
        if (into >= 4 && into < kPlaced) {
            in += kPlaced + 2 - into;
        } else if (into >= kPlaced && into < kPlaced + kListed * 1024u) {
            const uint64_t entry = (into - kPlaced) % 1024;
            if (entry >= 8 && entry < 144) {
                in += 146 - entry;
            }
        }
        answered = in * kQuarter + kQuarter * 36 / 5;
    } else if (address >= 0x800000 && address < 0x810000) {
        // The layers' RAM: the CPU has one pixel's time in every eight, the seventh of each (the line and the frame are
        // whole eights, so always the same ones); its answer reaches the CPU a third of a tick after it, and it has to be
        // asked for a little before it begins
        constexpr uint64_t kEight = 16 * kTick, kSlot = 10 * kTick;
        const uint64_t asked = begun + kCycle * (write ? 2 : 1);
        constexpr uint64_t kLast = kSlot - kQuarter * 8 / 5;
        const uint64_t slot = asked < kLast ? 0 : (asked - kLast) / kEight + 1;
        answered = slot * kEight + kSlot + 2 * kTick + kTick / 3;
    } else if (address < 0x202000) {
        return write ? 1 : 0; // the palette: a read is answered in time, a write one cycle late
    } else {
        return 0;
    }
    return answered <= looked ? 0 : static_cast<uint32_t>((answered - looked + kCycle - 1) / kCycle);
}

// --- memory ---

uint16_t TaitoF2::Read16(uint32_t address) {
    address &= 0xFFFFFE;
    if (address + 1 < program.size()) {
        return static_cast<uint16_t>((program[address] << 8) | program[address + 1]);
    }
    switch (address >> 16) {
    case 0x10: return static_cast<uint16_t>((ram[address & 0xFFFF] << 8) | ram[(address & 0xFFFF) + 1]);
    case 0x20: return address < 0x202000 ? m_palette[(address >> 1) & 0xFFF] : 0;
    case 0x30: return static_cast<uint16_t>(ReadPort(address) * 0x101);
    case 0x32: return static_cast<uint16_t>(ReadPort(address) << 8);
    case 0x80: return m_layers[(address >> 1) & 0x7FFF];
    case 0x82: return m_scroll[(address >> 1) & 7];
    case 0x90: return m_sprites[(address >> 1) & 0x7FFF];
    default: return 0;
    }
}

uint8_t TaitoF2::Read8(uint32_t address) {
    if ((address & 0xFF0001) == 0x320001) {
        return 0; // (the sound link is on the high byte alone: a read of the low one is not its)
    }
    return static_cast<uint8_t>(Read16(address) >> (address & 1 ? 0 : 8));
}

uint16_t TaitoF2::Fetch16(uint32_t address) {
    return Read16(address);
}

// A write to the video's memory: what the beam and the sprite chip have already passed is drawn and read first
void TaitoF2::WriteVideo(uint32_t address, uint16_t value, uint16_t mask) {
    uint16_t *word = nullptr;
    switch (address >> 16) {
    case 0x20: word = address < 0x202000 ? &m_palette[(address >> 1) & 0xFFF] : nullptr; break;
    case 0x80: word = &m_layers[(address >> 1) & 0x7FFF]; break;
    case 0x82: word = &m_scroll[(address >> 1) & 7]; break;
    case 0x90: word = &m_sprites[(address >> 1) & 0x7FFF]; break;
    default: return;
    }
    if (!word) {
        return;
    }
    const uint16_t now = static_cast<uint16_t>((*word & ~mask) | (value & mask));
    const bool isSprites = (address >> 16) == 0x90;
    m_spritesWritten = m_spritesWritten || isSprites;
    if (now == *word) {
        return;
    }
    const uint64_t tick = TickNow();
    if (isSprites) {
        ReadSprites(tick);
    } else {
        DrawLinesTo(static_cast<int>(tick / kLineTicks) - static_cast<int>(kBlankLines) + 1);
    }
    *word = now;
}

void TaitoF2::Write16(uint32_t address, uint16_t value) {
    address &= 0xFFFFFE;
    switch (address >> 16) {
    case 0x10:
        ram[address & 0xFFFF] = static_cast<uint8_t>(value >> 8);
        ram[(address & 0xFFFF) + 1] = static_cast<uint8_t>(value);
        break;
    case 0x30:
    case 0xB0: WritePort(address, static_cast<uint8_t>(value)); break;
    case 0x32: WritePort(address, static_cast<uint8_t>(value >> 8)); break;
    default: WriteVideo(address, value, 0xFFFF); break;
    }
}

void TaitoF2::Write8(uint32_t address, uint8_t value) {
    address &= 0xFFFFFF;
    switch (address >> 16) {
    case 0x10: ram[address & 0xFFFF] = value; break;
    case 0x30: WritePort(address & ~1u, value); break;
    case 0x32:
        if (!(address & 1)) {
            WritePort(address, value);
        }
        break;
    case 0xB0:
        if (address & 1) {
            WritePort(address & ~1u, value);
        }
        break;
    default: WriteVideo(address & ~1u, static_cast<uint16_t>(value * 0x101), address & 1 ? 0x00FF : 0xFF00); break;
    }
}

// --- the ports ---

uint8_t TaitoF2::ReadPort(uint32_t address) {
    if ((address >> 16) == 0x32) {
        if (!(address & 2)) {
            return 0;
        }
        if (sideRun) {
            sideReadUnsure = true; // (a read moves the link on, and the sound side with it)
            return 0;
        }
        sound.RunTo(cpu.cycles);
        return sound.LinkRead();
    }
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
        held |= in & kInButton2 ? 0x20 : 0;
        held |= in & kInButton3 ? 0x40 : 0;
        held |= system & (n ? kSysStart2 : kSysStart1) ? 0x80 : 0;
        return static_cast<uint8_t>(~held);
    };
    // (Gun Frontier's board has the TC0510NIO's words crossed in pairs)
    switch (((address >> 1) & 7) ^ 1) {
    case 0: return static_cast<uint8_t>(dips[0] >> 8) & (system & kSysTest ? 0xFB : 0xFF); // (the test switch is SW1's third)
    case 1: return static_cast<uint8_t>(dips[0]);
    case 2: return player(0);
    case 3: return player(1);
    case 4: return m_coins;
    case 7: {
        uint32_t held = 0;
        held |= system & kSysService ? 0x02 : 0;
        held |= system & kSysCoin1 ? 0x04 : 0;
        held |= system & kSysCoin2 ? 0x08 : 0;
        return static_cast<uint8_t>(~held);
    }
    default: return 0xFF;
    }
}

void TaitoF2::WritePort(uint32_t address, uint8_t value) {
    switch (address >> 16) {
    case 0x30:
        if ((((address >> 1) & 7) ^ 1) == 4) {
            m_coins = value;
        }
        break;
    case 0x32:
        sound.RunTo(cpu.cycles);
        if (address & 2) {
            sound.LinkWrite(value);
        } else {
            sound.LinkIndex(value);
        }
        break;
    default: { // the TC0360PRI
        uint8_t &reg = m_mix[(address >> 1) & 15];
        if (reg != value) {
            DrawLinesTo(static_cast<int>(TickNow() / kLineTicks) - static_cast<int>(kBlankLines) + 1);
            reg = value;
        }
        break;
    }
    }
}

// --- the frame ---

void TaitoF2::RunFrame() {
    const uint64_t start = FrameStart(frame), placed = CycleOf(frame * kFrameTicks + kPlacedTicks), end = FrameStart(frame + 1);
    cpu.exactTail = 4096; // (the layers' waits can make a block this long)
    cpu.Run(start, mode, true); // (exact to the interrupt: where the board raises it)
    sound.RunTo(start);
    spritesWritten = m_spritesWritten;
    pictures += spritesWritten;
    m_spritesWritten = false;
    m_lines = 0;
    m_spritesDrawn = false;
    m_reading.swap(m_shown);
    m_flip[1] = m_flip[0];
    m_read = 0;
    PlaceSprites();
    m_blankIrq = true;
    UpdateIrq(start);
    // (an instruction at a time: one that asks for the sprites now is held until the chip is done with them, and the
    // interrupt comes just then)
    cpu.exactTail = placed - start;
    cpu.Run(placed, mode, true);
    cpu.exactTail = 4096;
    m_placedIrq = true;
    UpdateIrq(placed);
    for (unsigned step = 1; step <= kSoundSteps; step++) {
        const uint64_t to = start + (end - start) * step / kSoundSteps;
        if (to > placed) {
            cpu.Run(to, mode, step == kSoundSteps);
        }
        sound.RunTo(to);
    }
    ReadSprites(kFrameTicks);
    DrawLinesTo(kHeight);
    if (oneFrameLess && !noPicture) {
        DrawSprites(m_reading);
        for (int y = 0; y < kHeight; y++) {
            MixLine(y);
        }
    }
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

uint64_t TaitoF2::StateHashPart(uint32_t part, uint32_t parts) const {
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

uint64_t TaitoF2::StateHash() const {
    Mixer mix;
    mix(ram.data(), ram.size());
    for (const std::vector<uint16_t> *memory : {&m_palette, &m_layers, &m_sprites}) {
        mix(memory->data(), memory->size() * 2);
    }
    mix(m_scroll, sizeof m_scroll);
    mix(m_mix, sizeof m_mix);
    mix(&m_reader, sizeof m_reader);
    mix(m_reading.data(), m_reading.size() * sizeof(Sprite));
    mix(cpu.d, sizeof cpu.d);
    mix(cpu.a, sizeof cpu.a);
    mix(&cpu.pc, sizeof cpu.pc);
    const uint16_t sr = cpu.SR();
    mix(&sr, sizeof sr);
    mix(&cpu.cycles, sizeof cpu.cycles);
    sound.Hash(mix);
    return mix.h;
}

void TaitoF2::Serialize(Archive &ar) {
    ar.Mark(0x54463232);
    cpu.Serialize(ar);
    ar.Vec(ram);
    ar.Vec(m_palette);
    ar.Vec(m_layers);
    ar.Vec(m_sprites);
    ar.Pod(m_scroll);
    ar.Pod(m_mix);
    ar.Pod(m_coins);
    ar.Pod(m_reader);
    ar.Vec(m_reading);
    ar.Vec(m_shown);
    ar.Pod(m_flip);
    sound.Serialize(ar);
    ar.Pod(dips);
    ar.Pod(m_blankIrq);
    ar.Pod(m_placedIrq);
    ar.Pod(m_spritesWritten);
    ar.Pod(frame);
    ar.Pod(pictures);
    ar.Pod(systemHeld);
    ar.Pod(featureWords);
    if (!ar.Saving()) {
        cpu.ram = ram.data();
        m_reading.resize(kListed);
        m_shown.resize(kListed);
        m_spritesDrawn = false;
    }
}

void TaitoF2::KeepNow(bool exact, int which) {
    m_kept[which].clear();
    Archive ar(m_kept[which], true);
    Serialize(ar);
    ar.Pod(inputs);
    ar.Pod(system);
    sound.held = !exact;
}
void TaitoF2::PutBack(int which) {
    sound.held = false;
    Archive ar(m_kept[which], false);
    Serialize(ar);
    ar.Pod(inputs);
    ar.Pod(system);
}
void TaitoF2::SetAside(Aside &to) {
    to.state.clear();
    Archive ar(to.state, true);
    Serialize(ar);
    ar.Pod(inputs);
    ar.Pod(system);
    to.picture = m_picture;
}
void TaitoF2::Trade(Aside &with, bool hold) {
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
