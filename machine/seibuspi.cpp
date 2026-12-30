// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Seibu's SPI board (seibuspi.h): the memory map, the controls, the DMAs into the video chips, the DS2404, the frame.
// As MAME's seibuspi.cpp, seibuspi_v.cpp, seibu_crtc.cpp and ds2404.cpp describe them (BSD-3-Clause; Ville Linde, hap,
// Nicola Salmoria, Angelo Salese, Aaron Giles): see THIRD_PARTY_NOTICES.md. The picture is seibuspi_video.cpp.
#include "seibuspi.h"

#include "../runtime/state.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace spelunk {

namespace {
    constexpr uint32_t kRamSize = 0x40000;
    constexpr uint64_t kSlice = 2048; // (MAME's quantum is 12 kHz: about 2,083 of the 386's cycles)

    uint32_t Le32(const uint8_t *p) {
        return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
               (static_cast<uint32_t>(p[3]) << 24);
    }
    uint32_t Pal5(uint32_t v) {
        v &= 31;
        return (v << 3) | (v >> 2);
    }
    uint32_t PenColour(uint32_t c) {
        return (Pal5(c >> 0) << 16) | (Pal5(c >> 5) << 8) | Pal5(c >> 10);
    }
} // namespace

SeibuSpi::SeibuSpi()
    : cpu(*this)
    , program(0x200000, 0)
    , pcm(0xA00000, 0)
    , chars(0x30000, 0xFF)
    , tiles(0x600000, 0xFF)
    , sprites(0xC00000, 0)
    , ram(kRamSize, 0)
    , m_tileRam(0x1000, 0)
    , m_paletteRam(0xC00, 0)
    , m_spriteRam(0x400, 0)
    , m_pens(6144, 0) {
    m_picture.assign(kWidth * kHeight, 0);
    m_spriteLine.assign(kWidth * kHeight, 0xFFFF);
    // The alpha table: which palette entries blend (a preliminary guess of MAME's, from the games' look)
    auto on = [&](size_t from, size_t count) { std::fill_n(m_alpha + from, count, true); };
    on(0x730, 0x10);
    on(0x780, 0x20);
    on(0xFC0, 0x40);
    on(0x1200 + 0x160, 0x20);
    on(0x1200 + 0x1B0, 0x10);
    on(0x1200 + 0x1F0, 0x10);
    on(0x1400 + 0x1B0, 0x10);
    on(0x1400 + 0x1F0, 0x10);
    on(0x1600 + 0x170, 0x10);
    on(0x1600 + 0x1F0, 0x10);
}

SeibuSpi::~SeibuSpi() = default;

void SeibuSpi::Reset() {
    std::fill(ram.begin(), ram.end(), 0);
    std::fill(m_tileRam.begin(), m_tileRam.end(), 0);
    std::fill(m_paletteRam.begin(), m_paletteRam.end(), 0);
    std::fill(m_spriteRam.begin(), m_spriteRam.end(), 0);
    std::fill(m_pens.begin(), m_pens.end(), 0);
    std::memset(m_crtc, 0, sizeof m_crtc);
    m_dmaLength = m_dmaAddress = 0;
    m_rf2Bank = 0;
    m_layerBank = m_layerEnable = 0;
    m_rowScroll = false;
    SetLayerOffsets();
    m_spriteDma = false;
    // (the clock starts at 1 January 2000, the board's own count being seconds since 1995: a fixed time, so a run is
    // the same each time)
    m_rtcBase = 157766400ull * 256;
    std::memset(m_ds.state, 0, sizeof m_ds.state);
    m_ds.ptr = 0;
    std::memset(m_ds.scratch, 0, sizeof m_ds.scratch);
    m_ds.address = 0;
    m_ds.offset = m_ds.endOffset = m_ds.a1 = m_ds.a2 = 0;
    m_irqPending = 0;
    m_fore13 = m_fore14 = m_midl14 = m_back14 = 0;
    sound.coins = 0;
    sound.Reset();
    cpu.Reset();
    // (the program's last four bytes have the region, which a setting changes: runtime/seibuspi_region.h)
    cpuCode.Attach(cpu, program.data(), program.size() - 4, ram.data(), ram.size());
    cpu.cycles = 0;
    cpu.SetIrq(0, false);
    frame = 0;
    pictures = 0;
}

uint8_t SeibuSpi::IrqAcknowledge() {
    cpu.SetIrq(0, false); // (the vertical blank's interrupt is held until the CPU takes it)
    return 0x20;
}

void SeibuSpi::SoundCatchUp() {
    sound.RunTo(cpu.cycles);
}

// ---------------------------------------------------------------------------------------------------------
// The frame

void SeibuSpi::RunFrame() {
    sound.coins = static_cast<uint8_t>(((system & kSysCoin1) ? 1 : 0) | ((system & kSysCoin2) ? 2 : 0));
    auto run = [&](uint64_t until) {
        while (cpu.cycles < until) {
            cpu.RunTo(std::min(until, cpu.cycles + kSlice));
            sound.RunTo(cpu.cycles);
        }
    };
    run(frame * kFrameCycles + kBlankCycles);
    if (!noPicture) {
        Draw();
    }
    pictures += m_spriteDma ? 1 : 0;
    m_spriteDma = false;
    cpu.SetIrq(0, true);
    run((frame + 1) * kFrameCycles);
    frame++;
    // (the chip's two channels as one: this port's sound is mono)
    const std::vector<int16_t> &chip = sound.out;
    for (size_t i = 0; i + 1 < chip.size(); i += 2) {
        soundOut.push_back(static_cast<int16_t>((static_cast<int32_t>(chip[i]) + chip[i + 1]) / 2));
    }
    sound.out.clear();
}

// ---------------------------------------------------------------------------------------------------------
// The bus

uint8_t SeibuSpi::RegRead8(uint32_t a) {
    if (a < 0x440) {
        if (a >= 0x400) {
            const uint16_t w = m_crtc[(a - 0x400) >> 1];
            return static_cast<uint8_t>(w >> ((a & 1) * 8));
        }
        return ram[a];
    }
    if (a >= 0x600 && a < 0x610) {
        if (a == 0x600) {
            return 0x01; // (the status: the game waits for it)
        }
        if (a >= 0x604 && a < 0x608 && onInputRead) {
            onInputRead(onInputReadContext); // (the port's controls, read as the game reads them)
        }
        if (a >= 0x604 && a < 0x608) {
            uint32_t v = 0xFFFFFFFFu;
            v &= ~(inputs[0] & 0x7F);
            v &= ~((inputs[1] & 0x7F) << 8);
            v &= ~0x8000u; // (the flip screen switch: normal)
            return static_cast<uint8_t>(v >> ((a & 3) * 8));
        }
        if (a >= 0x608 && a < 0x60C) {
            return 0xFF;
        }
        if (a >= 0x60C) {
            uint32_t v = 0xFFFFFFFFu;
            v &= ~((system & kSysStart1) ? 1u : 0u);
            v &= ~((system & kSysStart2) ? 2u : 0u);
            v &= ~((system & kSysTest) ? 4u : 0u);
            v &= ~((system & kSysService) ? 8u : 0u);
            return static_cast<uint8_t>(v >> ((a & 3) * 8));
        }
        return ram[a];
    }
    if (a == 0x680 || a == 0x684) {
        SoundCatchUp();
        return sound.MainRead(a);
    }
    if (a == 0x6DC) {
        return DsDataRead();
    }
    if (a == 0x6DD) {
        return 0;
    }
    return ram[a];
}

uint8_t SeibuSpi::Read8(uint32_t a) {
    if (a < kRamSize) {
        return IsRegisterArea(a) ? RegRead8(a) : ram[a];
    }
    if (a >= 0xFFE00000u) {
        return program[a - 0xFFE00000u];
    }
    if (a >= 0x200000 && a < 0x400000) {
        return program[a - 0x200000];
    }
    if (a >= 0xA00000 && a < 0x1400000) {
        return pcm[a - 0xA00000];
    }
    return 0;
}

uint16_t SeibuSpi::Read16(uint32_t a) {
    if (a < kRamSize - 1 && !(a + 1 >= 0x400 && a < 0x700)) {
        return static_cast<uint16_t>(ram[a] | (ram[a + 1] << 8));
    }
    if (a >= 0xFFE00000u && a < 0xFFFFFFFFu) {
        return static_cast<uint16_t>(program[a - 0xFFE00000u] | (program[a - 0xFFE00000u + 1] << 8));
    }
    if (a >= 0x200000 && a < 0x3FFFFF) {
        return static_cast<uint16_t>(program[a - 0x200000] | (program[a - 0x200000 + 1] << 8));
    }
    return static_cast<uint16_t>(Read8(a) | (Read8(a + 1) << 8));
}

uint32_t SeibuSpi::Read32(uint32_t a) {
    if (a < kRamSize - 3 && !(a + 3 >= 0x400 && a < 0x700)) {
        return Le32(&ram[a]);
    }
    if (a >= 0xFFE00000u && a < 0xFFFFFFFDu) {
        return Le32(&program[a - 0xFFE00000u]);
    }
    if (a >= 0x200000 && a < 0x3FFFFD) {
        return Le32(&program[a - 0x200000]);
    }
    return Read16(a) | (static_cast<uint32_t>(Read16(a + 2)) << 16);
}

void SeibuSpi::CrtcWrite(unsigned w, uint16_t value) {
    m_crtc[w] = value;
    switch (w * 2) {
    case 0x1A:
        m_layerBank = value;
        m_rowScroll = (value & 0x8000) != 0;
        SetLayerOffsets();
        break;
    case 0x1C:
        m_layerEnable = value;
        break;
    default:
        break;
    }
}

void SeibuSpi::SetLayerOffsets() {
    if (m_rowScroll) {
        m_foreOffset = 0x1000 / 4;
        m_midlOffset = 0x2000 / 4;
        m_textOffset = 0x3000 / 4;
    } else {
        m_foreOffset = 0x1000 / 4 / 2;
        m_midlOffset = 0x2000 / 4 / 2;
        m_textOffset = 0x3000 / 4 / 2;
    }
    m_fore13 = (m_layerBank << 2) & 0x2000;
    m_back14 = (static_cast<uint32_t>(m_rf2Bank) << 14) & 0x4000;
    m_midl14 = (static_cast<uint32_t>(m_rf2Bank) << 13) & 0x4000;
    m_fore14 = (static_cast<uint32_t>(m_rf2Bank) << 12) & 0x4000;
}

void SeibuSpi::TilemapDma() {
    uint32_t index = (m_dmaAddress / 4) & (kRamSize / 4 - 1);
    auto next = [&]() {
        const uint32_t v = Le32(&ram[(index & (kRamSize / 4 - 1)) * 4]);
        index++;
        return v;
    };
    for (uint32_t i = 0; i < 0x200; i++) { // the back layer
        m_tileRam[i] = next();
    }
    if (m_rowScroll) {
        for (uint32_t i = 0; i < 0x200; i++) {
            m_tileRam[0x200 + i] = next();
        }
    }
    for (uint32_t i = 0; i < 0x200; i++) { // the fore layer
        m_tileRam[i + m_foreOffset] = next();
    }
    if (m_rowScroll) {
        for (uint32_t i = 0; i < 0x200; i++) {
            m_tileRam[0xA00 + i] = next();
        }
    }
    for (uint32_t i = 0; i < 0x200; i++) { // the middle layer
        m_tileRam[i + m_midlOffset] = next();
    }
    if (m_rowScroll) {
        for (uint32_t i = 0; i < 0x200; i++) {
            m_tileRam[0x600 + i] = next();
        }
    }
    for (uint32_t i = 0; i < 0x400; i++) { // the text layer
        m_tileRam[i + m_textOffset] = next();
    }
}

void SeibuSpi::PaletteDma() {
    const uint32_t count = std::min<uint32_t>((m_dmaLength + 1) * 2 / 4, 0xC00);
    const uint32_t from = (m_dmaAddress / 4) & (kRamSize / 4 - 1);
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t c = Le32(&ram[((from + i) & (kRamSize / 4 - 1)) * 4]);
        if (m_paletteRam[i] != c) {
            m_paletteRam[i] = c;
            m_pens[i * 2] = PenColour(c);
            m_pens[i * 2 + 1] = PenColour(c >> 16);
        }
    }
}

void SeibuSpi::SpriteDma() {
    const uint32_t from = (m_dmaAddress / 4) & (kRamSize / 4 - 1);
    for (uint32_t i = 0; i < 0x400; i++) {
        m_spriteRam[i] = Le32(&ram[((from + i) & (kRamSize / 4 - 1)) * 4]);
    }
    m_spriteDma = true;
}

// A write to the dword at `a` (aligned, in 0x400 to 0x6FF) of the bytes `mask` has, `value` in their lanes
void SeibuSpi::RegWrite(uint32_t a, uint32_t value, uint32_t mask) {
    auto toRam = [&](uint32_t m) {
        for (unsigned lane = 0; lane < 4; lane++) {
            if (m & (0xFFu << (lane * 8))) {
                ram[a + lane] = static_cast<uint8_t>(value >> (lane * 8));
            }
        }
    };
    auto merge = [&](uint32_t old) { return (old & ~mask) | (value & mask); };
    if (a < 0x440) {
        if (a < 0x400) {
            toRam(mask);
            return;
        }
        const unsigned w = (a - 0x400) >> 1;
        for (unsigned half = 0; half < 2; half++) {
            const uint32_t m = (mask >> (half * 16)) & 0xFFFF;
            if (m) {
                const uint16_t old = m_crtc[w + half];
                CrtcWrite(w + half, static_cast<uint16_t>((old & ~m) | ((value >> (half * 16)) & m)));
            }
        }
        return;
    }
    switch (a) {
    case 0x480:
        TilemapDma();
        return;
    case 0x484:
        PaletteDma();
        return;
    case 0x490:
        m_dmaLength = merge(m_dmaLength);
        return;
    case 0x494:
        m_dmaAddress = merge(m_dmaAddress);
        return;
    case 0x498:
    case 0x524:
    case 0x528:
    case 0x530:
    case 0x534:
    case 0x53C:
    case 0x600:
        return;
    case 0x54C: // (the RISE chips' sprite key: the ROMs are unscrambled as the set is loaded)
        if (spriteChip == SpriteChip::Sei252) {
            toRam(mask);
        }
        return;
    case 0x560:
        if (spriteChip != SpriteChip::Sei252 && (mask & 0xFFFF0000u)) {
            SpriteDma();
            mask &= 0xFFFFu;
        }
        toRam(mask);
        return;
    case 0x50C:
        if (spriteChip != SpriteChip::Sei252) {
            toRam(mask);
            return;
        }
        if (mask & 0xFFFF0000u) {
            SpriteDma();
        }
        toRam(mask & 0xFFFFu);
        return;
    case 0x680:
        if (mask & 0xFF) {
            SoundCatchUp();
            sound.MainWrite(0x680, static_cast<uint8_t>(value));
        }
        toRam(mask & ~0xFFu);
        return;
    case 0x688:
        if (mask & 0xFF) {
            SoundCatchUp();
            sound.MainWrite(0x688, static_cast<uint8_t>(value));
        }
        toRam(mask & ~0xFFu);
        return;
    case 0x68C:
        if (mask & 0xFF) {
            SoundCatchUp();
            sound.MainWrite(0x68C, static_cast<uint8_t>(value));
        }
        if (mask & 0xFF0000u) {
            m_rf2Bank = static_cast<uint8_t>(value >> 16);
            SetLayerOffsets();
        }
        toRam(mask & 0xFF00u);
        toRam(mask & 0xFF000000u);
        return;
    case 0x6D0:
        if (mask & 0xFF) {
            DsReset();
        }
        toRam(mask & ~0xFFu);
        return;
    case 0x6D4:
        if (mask & 0xFF) {
            DsDataWrite(static_cast<uint8_t>(value));
        }
        toRam(mask & ~0xFFu);
        return;
    case 0x6D8:
        if (mask & 0xFF) {
            DsClock();
        }
        toRam(mask & ~0xFFu);
        return;
    default:
        toRam(mask);
        return;
    }
}

void SeibuSpi::Write8(uint32_t a, uint8_t v) {
    if (a >= kRamSize) {
        return;
    }
    if (!IsRegisterArea(a)) {
        ram[a] = v;
        return;
    }
    const unsigned shift = (a & 3) * 8;
    RegWrite(a & ~3u, static_cast<uint32_t>(v) << shift, 0xFFu << shift);
}

void SeibuSpi::Write16(uint32_t a, uint16_t v) {
    if (a < kRamSize - 1 && !(a + 1 >= 0x400 && a < 0x700)) {
        ram[a] = static_cast<uint8_t>(v);
        ram[a + 1] = static_cast<uint8_t>(v >> 8);
        return;
    }
    if ((a & 3) <= 2 && a < kRamSize) {
        const unsigned shift = (a & 3) * 8;
        RegWrite(a & ~3u, static_cast<uint32_t>(v) << shift, 0xFFFFu << shift);
        return;
    }
    Write8(a, static_cast<uint8_t>(v));
    Write8(a + 1, static_cast<uint8_t>(v >> 8));
}

void SeibuSpi::Write32(uint32_t a, uint32_t v) {
    if (a < kRamSize - 3 && !(a + 3 >= 0x400 && a < 0x700)) {
        ram[a] = static_cast<uint8_t>(v);
        ram[a + 1] = static_cast<uint8_t>(v >> 8);
        ram[a + 2] = static_cast<uint8_t>(v >> 16);
        ram[a + 3] = static_cast<uint8_t>(v >> 24);
        return;
    }
    if ((a & 3) == 0 && a < kRamSize) {
        RegWrite(a, v, 0xFFFFFFFFu);
        return;
    }
    Write16(a, static_cast<uint16_t>(v));
    Write16(a + 2, static_cast<uint16_t>(v >> 16));
}

// ---------------------------------------------------------------------------------------------------------
// The DS2404 (the clock and RAM chip) behind its parallel interface

void SeibuSpi::DsReset() {
    m_ds.state[0] = Ds2404::Idle;
    m_ds.ptr = 0;
}

uint8_t SeibuSpi::DsReadMemory() const {
    const uint16_t a = m_ds.address;
    if (a < 0x200) {
        return m_ds.sram[a];
    }
    if (a >= 0x202 && a <= 0x206) {
        const uint64_t ticks = m_rtcBase + cpu.cycles * 256 / kCpuHz;
        return static_cast<uint8_t>(ticks >> (8 * (a - 0x202)));
    }
    return 0;
}

void SeibuSpi::DsWriteMemory(uint8_t value) {
    if (m_ds.address < 0x200) {
        if (m_ds.sram[m_ds.address] != value) {
            m_ds.sram[m_ds.address] = value;
            nvramChanged = true;
        }
    }
}

void SeibuSpi::DsRomCommand(uint8_t cmd) {
    if (cmd == 0xCC) { // skip ROM
        m_ds.state[0] = Ds2404::Command;
        m_ds.ptr = 0;
    }
}

void SeibuSpi::DsCommand(uint8_t cmd) {
    using S = Ds2404;
    uint8_t *s = m_ds.state;
    switch (cmd) {
    case 0x0F: // write scratchpad
        s[0] = S::Address1;
        s[1] = S::Address2;
        s[2] = S::InitCommand;
        s[3] = S::WriteScratch;
        m_ds.ptr = 0;
        break;
    case 0x55: // copy scratchpad
        s[0] = S::Address1;
        s[1] = S::Address2;
        s[2] = S::Offset;
        s[3] = S::InitCommand;
        s[4] = S::CopyScratch;
        m_ds.ptr = 0;
        break;
    case 0xF0: // read memory
        s[0] = S::Address1;
        s[1] = S::Address2;
        s[2] = S::InitCommand;
        s[3] = S::ReadMemory;
        m_ds.ptr = 0;
        break;
    default:
        break;
    }
}

uint8_t SeibuSpi::DsDataRead() {
    switch (m_ds.state[m_ds.ptr]) {
    case Ds2404::ReadMemory:
        return DsReadMemory();
    case Ds2404::ReadScratch:
        if (m_ds.offset < 0x20) {
            return m_ds.scratch[m_ds.offset++];
        }
        return 0;
    default:
        return 0;
    }
}

void SeibuSpi::DsDataWrite(uint8_t data) {
    using S = Ds2404;
    switch (m_ds.state[m_ds.ptr]) {
    case S::Idle:
        DsRomCommand(data);
        break;
    case S::Command:
        DsCommand(data);
        break;
    case S::Address1:
        m_ds.a1 = data;
        m_ds.ptr++;
        break;
    case S::Address2:
        m_ds.a2 = data;
        m_ds.ptr++;
        break;
    case S::Offset:
        m_ds.endOffset = data;
        m_ds.ptr++;
        break;
    case S::WriteScratch:
        if (m_ds.offset < 0x20) {
            m_ds.scratch[m_ds.offset++] = data;
        }
        break;
    default:
        break;
    }
    if (m_ds.state[m_ds.ptr] == S::InitCommand) {
        const uint16_t address = static_cast<uint16_t>((m_ds.a2 << 8) | m_ds.a1);
        switch (m_ds.state[m_ds.ptr + 1]) {
        case S::ReadMemory:
            m_ds.address = static_cast<uint16_t>(address - 1);
            break;
        case S::WriteScratch:
        case S::ReadScratch:
            m_ds.address = address;
            m_ds.offset = address & 0x1F;
            break;
        case S::CopyScratch:
            m_ds.address = address;
            for (unsigned i = 0; i <= m_ds.endOffset && i < 0x20; i++) {
                DsWriteMemory(m_ds.scratch[i]);
                m_ds.address++;
            }
            break;
        default:
            break;
        }
        m_ds.ptr++;
    }
}

void SeibuSpi::DsClock() {
    if (m_ds.state[m_ds.ptr] == Ds2404::ReadMemory) {
        m_ds.address++;
    }
}

// ---------------------------------------------------------------------------------------------------------
// State

uint64_t SeibuSpi::StateHash() const {
    uint64_t h = 1469598103934665603ull;
    auto add = [&](const void *data, size_t n) {
        const uint8_t *p = static_cast<const uint8_t *>(data);
        for (size_t i = 0; i < n; i++) {
            h = (h ^ p[i]) * 1099511628211ull;
        }
    };
    add(ram.data(), ram.size());
    add(m_paletteRam.data(), m_paletteRam.size() * 4);
    add(m_tileRam.data(), m_tileRam.size() * 4);
    add(m_spriteRam.data(), m_spriteRam.size() * 4);
    add(m_crtc, sizeof m_crtc);
    for (int r = 0; r < 8; r++) {
        const uint32_t v = cpu.Reg(r);
        add(&v, 4);
    }
    const uint32_t eip = cpu.Eip();
    add(&eip, 4);
    sound.Hash(add);
    return h;
}

uint64_t SeibuSpi::StateHashPart(uint32_t part, uint32_t parts) const {
    uint64_t h = 0xCBF29CE484222325ull;
    const size_t words = ram.size() / 8;
    for (size_t i = words * part / parts * 8; i < words * (part + 1) / parts * 8; i += 8) {
        uint64_t v;
        std::memcpy(&v, &ram[i], 8);
        h = (h ^ v) * 0x100000001B3ull;
    }
    if (part == 0) {
        for (int r = 0; r < 8; r++) {
            h = (h ^ cpu.Reg(r)) * 0x100000001B3ull;
        }
        h = (h ^ cpu.Eip()) * 0x100000001B3ull;
        h = (h ^ cpu.cycles) * 0x100000001B3ull;
    }
    return h;
}

void SeibuSpi::Serialize(Archive &ar) {
    ar.Mark(0x53504953);
    cpu.Serialize(ar);
    ar.Vec(ram);
    ar.Vec(m_tileRam);
    ar.Vec(m_paletteRam);
    ar.Vec(m_spriteRam);
    ar.Vec(m_pens);
    ar.Pod(m_crtc);
    ar.Pod(m_dmaLength);
    ar.Pod(m_dmaAddress);
    ar.Pod(m_rf2Bank);
    ar.Pod(m_layerBank);
    ar.Pod(m_layerEnable);
    ar.Pod(m_rowScroll);
    ar.Pod(m_spriteDma);
    ar.Pod(m_ds);
    ar.Pod(frame);
    ar.Pod(pictures);
    sound.Serialize(ar);
    if (!ar.Saving()) {
        SetLayerOffsets();
    }
}

void SeibuSpi::KeepNow(bool, int which) {
    m_kept[which].clear();
    Archive ar(m_kept[which], true);
    Serialize(ar);
}

void SeibuSpi::PutBack(int which, bool) {
    if (m_kept[which].empty()) {
        return;
    }
    Archive ar(m_kept[which], false);
    Serialize(ar);
}

void SeibuSpi::SetAside(Aside &to) {
    to.state.clear();
    Archive ar(to.state, true);
    Serialize(ar);
}

void SeibuSpi::Trade(Aside &with, bool) {
    std::vector<uint8_t> now;
    {
        Archive ar(now, true);
        Serialize(ar);
    }
    if (!with.state.empty()) {
        Archive ar(with.state, false);
        Serialize(ar);
    }
    with.state.swap(now);
}

bool SeibuSpi::EnsureFlash() {
    // (the update's result is the same for one game's set: made once a process, as a copy for each board made after)
    static std::vector<uint8_t> done;
    if (sound.flashReady) {
        return true;
    }
    if (!done.empty() && sound.PutFlashImage(done)) {
        return true;
    }
    const uint8_t jumper = sound.jumper;
    const bool hidden = noPicture;
    std::vector<uint8_t> nvram(m_ds.sram, m_ds.sram + kNvramSize);
    Reset();
    sound.jumper = 3;
    noPicture = true;
    // (finished when the flash has been written to a good deal and then not for a while: the screen says "UPDATE COMPLETED")
    uint64_t last = 0;
    uint32_t quiet = 0;
    bool finished = false;
    for (uint32_t i = 0; i < 40000 && !finished; i++) {
        RunFrame();
        quiet = sound.flashWrites == last ? quiet + 1 : 0;
        last = sound.flashWrites;
        finished = sound.flashWrites > 100000 && quiet >= 600;
    }
    noPicture = hidden;
    done = sound.FlashImage();
    Reset();
    sound.jumper = jumper;
    sound.flashWrites = 0;
    std::copy(nvram.begin(), nvram.end(), m_ds.sram);
    nvramChanged = false;
    if (!finished) {
        return false;
    }
    sound.flashReady = true;
    return true;
}

} // namespace spelunk
