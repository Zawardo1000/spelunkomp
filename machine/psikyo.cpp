// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Psikyo's 68EC020 boards (psikyo.h): the memory map, the ports, the PIC's answers and the frame. The picture is
// psikyo_video.cpp. As MAME's psikyo.cpp has them (BSD-3-Clause; Luca Elia, Olivier Galibert, Paul Priest).
#include "psikyo.h"

#include "../runtime/state.h"

#include <algorithm>

namespace spelunk {

Psikyo::Psikyo()
    : cpu(*this)
    , ram(0x20000, 0)
    , m_sprites(0x2000, 0)
    , m_latched(0x2000, 0)
    , m_palette(0x2000, 0)
    , m_layers(0x4000, 0)
    , m_registers(0x4000, 0)
    , m_picture(kWidth * kHeight, 0xFF000000u)
    , m_priority(kWidth * kHeight, 0) {
    cpu.is020 = true;
    cpu.ram = ram.data();
    cpu.ramBase = 0xFE0000;
    cpu.ramSize = 0x20000;
    cpu.irqSync = 0; // (an interrupt is looked for between instructions: the 68EC020's own sampling is not modelled)
}

bool Psikyo::SetBoard(const std::string &name, const std::vector<uint8_t> &table) {
    if (name == "sh201b") {
        m_kind = Kind::Sh201b;
    } else if (name == "sh302c") {
        m_kind = Kind::Sh302c;
    } else if (name == "sh404") {
        m_kind = Kind::Sh404;
    } else {
        return false;
    }
    m_picTable = table;
    return true;
}

void Psikyo::Reset() {
    for (std::vector<uint8_t> *memory : {&ram, &m_sprites, &m_latched, &m_palette, &m_layers, &m_registers}) {
        std::fill(memory->begin(), memory->end(), 0);
    }
    cpu.rom = program.data();
    cpu.romSize = static_cast<uint32_t>(program.size());
    cpu.cycles = 0;
    cpu.Reset(true);
    m_irq = m_spritesWritten = spritesWritten = false;
    m_pic = {};
    m_tileBank[0] = 0;
    m_tileBank[1] = m_kind == Kind::Sh201b ? 1 : 0;
    frame = 0;
    pictures = 0;
    sound.Reset(m_kind == Kind::Sh201b ? PsikyoSound::Kind::Sh201b : m_kind == Kind::Sh302c ? PsikyoSound::Kind::Sh302c : PsikyoSound::Kind::Sh404);
    UpdateIrq(0);
}

// --- memory ---

std::vector<uint8_t> *Psikyo::Memory(uint32_t address, uint32_t &offset) {
    if (address >= 0xFE0000) {
        offset = address - 0xFE0000;
        return &ram;
    }
    if (address >= 0x400000 && address < 0x402000) {
        offset = address - 0x400000;
        return &m_sprites;
    }
    if (address >= 0x600000 && address < 0x602000) {
        offset = address - 0x600000;
        return &m_palette;
    }
    if (address >= 0x800000 && address < 0x804000) {
        offset = address - 0x800000;
        return &m_layers;
    }
    if (address >= 0x804000 && address < 0x808000) {
        offset = address - 0x804000;
        return &m_registers;
    }
    return nullptr;
}

uint8_t Psikyo::Read8(uint32_t address) {
    address &= 0xFFFFFF;
    if (address < program.size()) {
        return program[address];
    }
    uint32_t at;
    if (const std::vector<uint8_t> *memory = Memory(address, at)) {
        return (*memory)[at];
    }
    if (address >= 0xC00000 && address < 0xC0000C) {
        if (address == 0xC00008 && m_kind == Kind::Sh404) {
            return m_pic.latching | 0x08;
        }
        return static_cast<uint8_t>(ReadPort((address >> 2) & 3) >> ((3 - (address & 3)) * 8));
    }
    return 0;
}

uint16_t Psikyo::Read16(uint32_t address) {
    address &= 0xFFFFFE;
    uint32_t at;
    if (const std::vector<uint8_t> *memory = Memory(address, at)) {
        return static_cast<uint16_t>(((*memory)[at] << 8) | (*memory)[at + 1]);
    }
    if (address >= 0xC00000 && address < 0xC00008) { // (a word at once: a port's reading has effects)
        return static_cast<uint16_t>(ReadPort((address >> 2) & 3) >> (address & 2 ? 0 : 16));
    }
    return static_cast<uint16_t>((Read8(address) << 8) | Read8(address + 1));
}

uint16_t Psikyo::Fetch16(uint32_t address) {
    address &= 0xFFFFFE;
    if (address + 1 < program.size()) {
        return static_cast<uint16_t>((program[address] << 8) | program[address + 1]);
    }
    return Read16(address);
}

void Psikyo::Write8(uint32_t address, uint8_t value) {
    address &= 0xFFFFFF;
    uint32_t at;
    if (std::vector<uint8_t> *memory = Memory(address, at)) {
        (*memory)[at] = value;
        m_spritesWritten = m_spritesWritten || memory == &m_sprites;
    } else if ((address & 0xFFFFE0) == 0xC00000) {
        WritePort(address, value);
    }
}

void Psikyo::Write16(uint32_t address, uint16_t value) {
    Write8(address & 0xFFFFFE, static_cast<uint8_t>(value >> 8));
    Write8(address | 1, static_cast<uint8_t>(value));
}

// --- the ports ---

// Whether the Z80 has yet to acknowledge the last byte, as it is at the CPU's time now
bool Psikyo::SoundWaits() {
    if (sideRun) {
        sideReadUnsure = true; // (the block checker's side run must not move the sound side on)
        return false;
    }
    sound.RunTo(cpu.cycles);
    return sound.CommandWaits();
}

void Psikyo::SoundCommand(uint8_t value) {
    sound.RunTo(cpu.cycles);
    sound.Command(value);
}

uint32_t Psikyo::ReadPort(unsigned which) {
    const uint32_t system = this->system | systemHeld;
    // The coins, the service switches and the Z80's line (everything pulls its bit down, but the last, up)
    auto coins = [&]() {
        uint32_t held = 0x7B;
        held &= system & kSysCoin1 ? ~0x01u : ~0u;
        held &= system & kSysCoin2 ? ~0x02u : ~0u;
        held &= system & kSysService ? ~0x10u : ~0u;
        held &= system & kSysTest ? ~0x20u : ~0u;
        return held | (SoundWaits() ? 0x80 : 0);
    };
    const uint32_t blank = InBlank(cpu.cycles) ? 0 : 1;
    switch (which) {
    case 0: {
        if (onInputRead && !sideRun) {
            onInputRead(onInputReadContext);
        }
        auto player = [&](int n) {
            const uint32_t in = inputs[n];
            uint32_t held = 0;
            held |= in & kInUp ? 0x80 : 0;
            held |= in & kInDown ? 0x40 : 0;
            held |= in & kInRight ? 0x20 : 0;
            held |= in & kInLeft ? 0x10 : 0;
            held |= in & kInButton1 ? 0x08 : 0;
            held |= in & kInButton2 ? 0x04 : 0;
            held |= in & kInButton3 ? 0x02 : 0;
            held |= system & (n ? kSysStart2 : kSysStart1) ? 0x01 : 0;
            return held ^ 0xFF;
        };
        uint32_t low = 0xFFFF;
        if (m_kind != Kind::Sh201b) {
            low = 0xFF00 | coins();
            if (m_kind == Kind::Sh404) {
                // (a bit from the PIC the games wait to see change: up and down by turns)
                low |= m_pic.status ? 0x04 : 0;
                if (sideRun) {
                    sideReadUnsure = true;
                } else {
                    m_pic.status ^= 1;
                }
            }
        }
        return (player(0) << 24) | (player(1) << 16) | low;
    }
    case 1: {
        uint32_t low = dips[1];
        if (m_kind != Kind::Sh201b) {
            low = (low & 0xFF7F) | (blank << 7);
        }
        if (m_kind == Kind::Sh404) {
            low = (low & 0x000F) | (static_cast<uint32_t>(PicData()) << 8) | (m_pic.banks & 0xF0);
        }
        // The test switch: SW2's eighth, "test mode", which the games look at once, after the RAM check at power-on. (The
        // JAMMA edge's own, in coins(), is only shown by their I/O check)
        const uint32_t high = dips[0] & (system & kSysTest ? 0xFF7Fu : 0xFFFFu);
        return (high << 16) | low;
    }
    case 2:
        if (m_kind == Kind::Sh201b) {
            return 0xFF00FFFE | (coins() << 16) | blank;
        }
        return 0;
    default: return 0;
    }
}

void Psikyo::WritePort(uint32_t address, uint8_t value) {
    const uint32_t port = address & 0x1F;
    if (port == (m_kind == Kind::Sh404 ? 0x11u : 0x13u)) {
        SoundCommand(value);
        return;
    }
    if (m_kind != Kind::Sh404) {
        return;
    }
    switch (port) {
    case 0x06: m_pic.inLatch = value; break;
    case 0x07:
        m_pic.banks = value;
        m_tileBank[1] = (value >> 6) & 3;
        m_tileBank[0] = (value >> 4) & 3;
        break;
    case 0x08: m_pic.control = value; break;
    case 0x09: m_pic.direction = value; break;
    case 0x0B: PicCommand(value); break;
    default: break;
    }
}

// What SH404's PIC does with a command: a table's byte read by its index, and a handshake
void Psikyo::PicCommand(uint8_t value) {
    switch (value | (m_pic.direction ? 0x100 : 0)) {
    case 0x11C:
        m_pic.latching = 5;
        m_pic.index = m_pic.inLatch;
        break;
    case 0x013:
        m_pic.latching = 1;
        if (!m_picTable.empty()) {
            m_pic.latch1 = m_pic.index < m_picTable.size() ? m_picTable[m_pic.index] : 0;
        }
        break;
    case 0x113:
        m_pic.mode = m_pic.inLatch;
        m_pic.latching &= ~1;
        if (m_pic.mode == 1) {
            m_pic.latch2 = 0x55;
        } else {
            m_pic.latching |= 2;
        }
        m_pic.latching &= ~4;
        m_pic.latch1 = m_pic.inLatch;
        break;
    case 0x010:
    case 0x110: m_pic.latching |= 4; break;
    default: break;
    }
}

uint8_t Psikyo::PicData() {
    const uint8_t taken = m_pic.control & 16 ? 4 : 1;
    const uint8_t value = m_pic.latching & taken ? 0xFF : taken == 4 ? m_pic.latch1 : m_pic.latch2;
    if (!sideRun) {
        m_pic.latching |= taken;
    } else if (!(m_pic.latching & taken)) {
        sideReadUnsure = true;
    }
    return value;
}

// --- the frame ---

void Psikyo::RunFrame() {
    const uint64_t start = FrameStart(frame), cyclesInFrame = FrameStart(frame + 1) - start;
    cpu.Run(start, mode, true); // (exact to the interrupt: where the board raises it)
    sound.RunTo(start);
    spritesWritten = m_spritesWritten;
    pictures += spritesWritten;
    m_spritesWritten = false;
    if (!oneFrameLess) {
        LatchSprites();
    }
    m_irq = true;
    UpdateIrq(start);
    for (unsigned step = 1; step <= kSoundSteps; step++) {
        const uint64_t to = start + cyclesInFrame * step / kSoundSteps;
        cpu.Run(to, mode, step == kSoundSteps);
        sound.RunTo(to);
    }
    if (oneFrameLess) {
        LatchSprites();
    }
    if (!noPicture) {
        Redraw();
    }
    frame++;
}

// --- what is kept ---

uint64_t Psikyo::StateHashPart(uint32_t part, uint32_t parts) const {
    uint64_t h = 0xCBF29CE484222325ull;
    auto mix = [&](const void *p, size_t size) {
        const uint8_t *bytes = static_cast<const uint8_t *>(p);
        for (size_t i = 0; i < size; i++) {
            h = (h ^ bytes[i]) * 0x100000001B3ull;
        }
    };
    const size_t from = ram.size() * part / parts, to = ram.size() * (part + 1) / parts;
    mix(ram.data() + from, to - from);
    if (part == 0) {
        mix(cpu.d, sizeof cpu.d);
        mix(cpu.a, sizeof cpu.a);
        mix(&cpu.pc, sizeof cpu.pc);
        mix(&cpu.cycles, sizeof cpu.cycles);
    }
    return h;
}

uint64_t Psikyo::StateHash() const {
    uint64_t h = 0xCBF29CE484222325ull;
    auto mix = [&](const void *p, size_t size) {
        const uint8_t *bytes = static_cast<const uint8_t *>(p);
        for (size_t i = 0; i < size; i++) {
            h = (h ^ bytes[i]) * 0x100000001B3ull;
        }
    };
    for (const std::vector<uint8_t> *memory : {&ram, &m_sprites, &m_palette, &m_layers, &m_registers}) {
        mix(memory->data(), memory->size());
    }
    mix(cpu.d, sizeof cpu.d);
    mix(cpu.a, sizeof cpu.a);
    mix(&cpu.pc, sizeof cpu.pc);
    const uint16_t sr = cpu.SR();
    mix(&sr, sizeof sr);
    mix(&cpu.cycles, sizeof cpu.cycles);
    mix(&m_pic, sizeof m_pic);
    sound.Hash(mix);
    return h;
}

void Psikyo::Serialize(Archive &ar) {
    ar.Mark(0x50533638);
    cpu.Serialize(ar);
    ar.Vec(ram);
    ar.Vec(m_sprites);
    ar.Vec(m_latched);
    ar.Vec(m_palette);
    ar.Vec(m_layers);
    ar.Vec(m_registers);
    sound.Serialize(ar);
    ar.Pod(dips);
    ar.Pod(m_pic);
    ar.Pod(m_tileBank);
    ar.Pod(m_irq);
    ar.Pod(m_spritesWritten);
    ar.Pod(frame);
    ar.Pod(pictures);
    ar.Pod(systemHeld);
    ar.Pod(featureWords);
    if (!ar.Saving()) {
        cpu.ram = ram.data();
    }
}

void Psikyo::KeepNow(bool exact, int which) {
    m_kept[which].clear();
    Archive ar(m_kept[which], true);
    Serialize(ar);
    ar.Pod(inputs);
    ar.Pod(system);
    sound.held = !exact;
}
void Psikyo::PutBack(int which) {
    sound.held = false;
    Archive ar(m_kept[which], false);
    Serialize(ar);
    ar.Pod(inputs);
    ar.Pod(system);
}
void Psikyo::SetAside(Aside &to) {
    to.state.clear();
    Archive ar(to.state, true);
    Serialize(ar);
    ar.Pod(inputs);
    ar.Pod(system);
    to.picture = m_picture;
}
void Psikyo::Trade(Aside &with, bool hold) {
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
