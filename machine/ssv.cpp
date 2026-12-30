// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Seta's SSV board (machine/ssv.h): the V60's bus, the interrupts, the frame, the sound's timing and the state. The
// memory map, the interrupts and the frame's timing are as Japhei's Storm Blade port (its hw/sbhw.c, hw/glue.cpp and
// hw/sbref.cpp) has them, after MAME's ssv.cpp (BSD-3-Clause; Luca Elia and others): see THIRD_PARTY_NOTICES.md.
#include "ssv.h"

#include "../runtime/native_dsp.h"
#include "../runtime/native_v60.h"
#include "../runtime/state.h"
#include "../third_party/es5506.h"
#include "../third_party/upd96050.h"
#include "../third_party/v60/v60_core.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace spelunk {

namespace {
    // (the V60 core's bus is plain functions: the board being run is this one)
    Ssv *g_bus = nullptr;
    u8 BusRead8(u32 a) { return g_bus->Read8(a); }
    u16 BusRead16(u32 a) { return g_bus->Read16(a); }
    u32 BusRead32(u32 a) { return g_bus->Read32(a); }
    void BusWrite8(u32 a, u8 v) { g_bus->Write8(a, v); }
    void BusWrite16(u32 a, u16 v) { g_bus->Write16(a, v); }
    void BusWrite32(u32 a, u32 v) { g_bus->Write32(a, v); }
    v60_mem g_program = {BusRead8, BusRead16, BusRead32, BusWrite8, BusWrite16, BusWrite32};
    // (the V60's I/O space: nothing there on this board)
    u8 IoNone8(u32) { return 0; }
    u16 IoNone16(u32) { return 0; }
    u32 IoNone32(u32) { return 0; }
    void IoNoneW8(u32, u8) {}
    void IoNoneW16(u32, u16) {}
    void IoNoneW32(u32, u32) {}
    v60_mem g_io = {IoNone8, IoNone16, IoNone32, IoNoneW8, IoNoneW16, IoNoneW32};

    uint16_t Le16(const uint8_t *p) {
        return static_cast<uint16_t>(p[0] | p[1] << 8);
    }
    void PutLe16(uint8_t *p, uint16_t v) {
        p[0] = static_cast<uint8_t>(v);
        p[1] = static_cast<uint8_t>(v >> 8);
    }
    constexpr int kChipMost = 4000; // (a frame's samples at the chip's rate, at most)
} // namespace

// ---------------------------------------------------------------------------------------------------------
// The V60

void V60::SetHook(uint32_t pc, Hook fn, void *context) {
    pc &= 0xFFFFFF;
    for (HookEntry &h : m_hooks) {
        if (h.pc == pc) {
            h.fn = fn;
            h.context = context;
            return;
        }
    }
    m_hooks.push_back({pc, fn, context});
    m_hookBits |= 1ull << (pc & 63);
    if (code) {
        code->hooksNew = true;
    }
}

void V60::ClearHooks() {
    m_hooks.clear();
    m_hookBits = 0;
    if (code) {
        code->hooksNew = true;
    }
}

uint32_t V60::Pc() const {
    return core->m_reg[32] & 0xFFFFFF;
}

void V60::SetPc(uint32_t pc) {
    core->m_reg[32] = pc;
}

uint32_t V60::Reg(int r) const {
    return core->m_reg[r];
}

void V60::SetReg(int r, uint32_t value) {
    core->m_reg[r] = value;
}

void V60::RunHooks(uint32_t pc) {
    for (const HookEntry &h : m_hooks) {
        if (h.pc == pc) {
            h.fn(*this, h.context);
            return;
        }
    }
}

// As v60_core::run, with the hooks: each instruction 8 cycles (MAME's measure), an interrupt taken after any
void V60::Run(int cycles) {
    if (code) {
        code->Run(*this, cycles);
        return;
    }
    v60_core &c = *core;
    c.m_icount += cycles;
    if (c.m_irq_line != CLEAR_LINE) {
        c.v60_try_irq();
    }
    while (c.m_icount > 0) {
        if (m_hookBits) {
            const uint32_t pc = c.m_reg[32] & 0xFFFFFF;
            if (m_hookBits >> (pc & 63) & 1) {
                RunHooks(pc);
                if ((c.m_reg[32] & 0xFFFFFF) != pc) {
                    continue; // (moved on: the instruction there is not run)
                }
            }
        }
        c.m_icount -= 8;
        c.exec1();
        instructions++;
        if (c.m_irq_line != CLEAR_LINE) {
            c.v60_try_irq();
        }
    }
}

// ---------------------------------------------------------------------------------------------------------
// The board

Ssv::Ssv()
    : program(0x400000)
    , gfx(0x1800000)
    , sound0(0x400000)
    , sound1(0x400000)
    , ram(0x10000)
    , m_sprites(0x40000)
    , m_palette(0x20000)
    , m_ram16(0x20000)
    , m_nvram(0x1000)
    , m_chip(2 + 2 * (kChipMost + 100))
    , m_indices(static_cast<size_t>(kWidth) * kHeight)
    , m_picture(static_cast<size_t>(kWidth) * kHeight, 0xFF000000u) {
    m_core = std::make_unique<v60_core>(&g_program, &g_io);
    cpu.core = m_core.get();
    m_core->irq_ack = [this] { return IrqVector(); };
}

Ssv::~Ssv() {
    if (g_bus == this) {
        g_bus = nullptr;
    }
}

void Ssv::Reset() {
    ram.assign(ramSize, 0);
    std::fill(m_sprites.begin(), m_sprites.end(), 0);
    std::fill(m_palette.begin(), m_palette.end(), 0);
    std::fill(m_ram16.begin(), m_ram16.end(), 0);
    std::fill(m_nvram.begin(), m_nvram.end(), 0);
    std::memset(m_scroll, 0, sizeof m_scroll);
    std::memset(m_irqVectors, 0, sizeof m_irqVectors);
    m_requested = m_enabled = 0;
    m_line = 0;
    m_hblank = false;
    m_cycleCarry = 0;
    m_random = 0x12345678;
    m_spritesWritten = false;
    frame = 0;
    pictures = 0;
    soundOut.clear();
    // (the chips made anew, as at power on)
    m_es = std::make_unique<es5506_core>(sound0.data(), static_cast<u32>(sound0.size()), 16000000, 1);
    m_es->m_rom1 = sound1.data();
    m_dsp = dspProgram.size() >= 0x10000 && dspData.size() >= 0x1000 ? std::make_unique<necdsp_core>(dspProgram.data(), dspData.data())
                                                                     : nullptr;
    // (what their constructors leave as it was in memory cleared: the gaps in the voices' records and the DSP's stack are saved in a
    // state too, and two runs' states are to be the same)
    for (auto &voice : m_es->m_voice) {
        const u32 control = voice.control, left = voice.lvol, right = voice.rvol;
        const u8 index = voice.index;
        std::memset(static_cast<void *>(&voice), 0, sizeof voice);
        voice.control = control;
        voice.lvol = left;
        voice.rvol = right;
        voice.index = index;
    }
    if (m_dsp) {
        std::memset(static_cast<void *>(&m_dsp->regs), 0, sizeof m_dsp->regs);
    }
    std::fill(m_chip.begin(), m_chip.end(), 0);
    m_chipMade = 0;
    m_chipPos = 0;
    m_core = std::make_unique<v60_core>(&g_program, &g_io);
    cpu.core = m_core.get();
    m_core->irq_ack = [this] { return IrqVector(); };
    g_bus = this;
    m_core->reset(0xFFFFFFF0);
    if (!cpuCode) {
        cpuCode = std::make_unique<V60Program>();
        dspCode = std::make_unique<DspProgram>();
    }
    cpuCode->Attach(cpu, program.data(), program.size());
    dspCode->Attach(dspProgram.data(), dspProgram.size());
    std::fill(m_picture.begin(), m_picture.end(), 0xFF000000u);
}

uint8_t *Ssv::Direct(uint32_t a) {
    if (a < ramSize) {
        return &ram[a];
    }
    if (a >= romBase) {
        return &program[(a - romBase) & 0x3FFFFF];
    }
    if (a >= 0x100000 && a < 0x140000) {
        return &m_sprites[a - 0x100000];
    }
    if (a >= 0x140000 && a < 0x160000) {
        return &m_palette[a - 0x140000];
    }
    if (a >= 0x160000 && a < 0x180000) {
        return &m_ram16[a - 0x160000];
    }
    if (a >= 0x580000 && a < 0x580800) {
        return &m_nvram[a - 0x580000];
    }
    return nullptr;
}

uint16_t Ssv::IoRead(uint32_t a) {
    if (a >= 0x1C0000 && a < 0x1C0080) {
        if (a < 0x1C0002) {
            // (the status: the vertical blank, the horizontal)
            return static_cast<uint16_t>((m_line >= kVisible ? 0x3000 : 0) | (m_hblank ? 0x0800 : 0));
        }
        return m_scroll[(a - 0x1C0000) >> 1];
    }
    // the controls (low when on): start, button 3, 2, 1, right, left, down, up; the coins, the service, the test
    auto player = [&](int p) {
        const uint32_t in = inputs[p];
        const uint32_t start = system & (p ? kSysStart2 : kSysStart1);
        uint16_t v = 0xFF;
        v &= static_cast<uint16_t>(~((start ? 0x01 : 0) | (in & kInButton3 ? 0x02 : 0) | (in & kInButton2 ? 0x04 : 0) |
                                     (in & kInButton1 ? 0x08 : 0) | (in & kInRight ? 0x10 : 0) | (in & kInLeft ? 0x20 : 0) |
                                     (in & kInDown ? 0x40 : 0) | (in & kInUp ? 0x80 : 0)));
        return v;
    };
    switch (a) {
    case 0x210002: return dips[0] & ~dipsOn[0];
    case 0x210004: return dips[1] & ~dipsOn[1];
    case 0x210008:
        if (onInputRead) {
            onInputRead(onInputReadContext);
        }
        return player(0);
    case 0x21000A: return player(1);
    case 0x21000C:
        return static_cast<uint16_t>(0xFF & ~((system & kSysCoin1 ? 0x01 : 0) | (system & kSysCoin2 ? 0x02 : 0) |
                                             (system & kSysService ? 0x04 : 0) | (system & kSysTest ? 0x10 : 0)));
    case 0x21000E: return 0;
    case 0x210000: return 0; // (the watchdog)
    case 0x480000: return m_dsp ? m_dsp->snesdsp_read(true) : 0;
    case 0x510000:
    case 0x520000:
        // (a random number: kept with the board, so that a run is the same each time)
        m_random = m_random * 1103515245u + 12345u;
        return static_cast<uint16_t>(m_random >> 16);
    default: break;
    }
    if (a >= 0x300000 && a < 0x300080) {
        SoundCatchUp();
        return m_es->read((a - 0x300000) >> 1);
    }
    if (a >= 0x482000 && a < 0x483000) {
        if (!m_dsp) {
            return 0;
        }
        const uint32_t off = (a - 0x482000) >> 1;
        const uint16_t t = m_dsp->dataram_r(static_cast<u16>((off >> 1) & 0x7FF));
        return (off & 1) ? t >> 8 : t & 0xFF;
    }
    if (m_unmapped < 40 && getenv("SPELUNK_SSV_UNMAPPED")) {
        m_unmapped++;
        fprintf(stderr, "ssv: unmapped read %06X\n", a);
    }
    return 0;
}

void Ssv::IoWrite(uint32_t a, uint16_t v, uint16_t mask) {
    if (a >= 0x1C0000 && a < 0x1C0080) {
        uint16_t &r = m_scroll[(a - 0x1C0000) >> 1];
        r = static_cast<uint16_t>((r & ~mask) | (v & mask));
        return;
    }
    if (a >= 0x230000 && a < 0x230072) {
        uint16_t &r = m_irqVectors[(a - 0x230000) >> 1];
        r = static_cast<uint16_t>((r & ~mask) | (v & mask));
        return;
    }
    if (a >= 0x240000 && a < 0x240072) {
        m_requested &= ~(1u << (((a - 0x240000) & 0x70) >> 4));
        IrqUpdate();
        return;
    }
    if (a == 0x260000) {
        m_enabled = (m_enabled & ~mask) | (v & mask);
        IrqUpdate();
        return;
    }
    if (a >= 0x300000 && a < 0x300080) {
        if (mask & 0xFF) {
            SoundCatchUp();
            m_es->write((a - 0x300000) >> 1, static_cast<u8>(v));
        }
        return;
    }
    if (a == 0x480000) {
        if (m_dsp) {
            m_dsp->snesdsp_write(true, static_cast<u8>(v));
        }
        return;
    }
    if (a >= 0x482000 && a < 0x483000) {
        if (!(mask & 0xFF) || !m_dsp) {
            return;
        }
        const uint32_t off = (a - 0x482000) >> 1;
        const u16 at = static_cast<u16>((off >> 1) & 0x7FF);
        uint16_t t = m_dsp->dataram_r(at);
        t = (off & 1) ? static_cast<uint16_t>((t & 0xFF) | (v & 0xFF) << 8) : static_cast<uint16_t>((t & 0xFF00) | (v & 0xFF));
        m_dsp->dataram_w(at, t);
        return;
    }
    // (the coin lockout and counters, and what the board leaves unconnected)
    if (a == 0x21000E || a == 0x210010 || a == 0x210002 || a == 0x210000 || (a >= 0x400000 && a < 0x480000) ||
        (a >= 0x483000 && a < 0x486000) || a == 0x500000) {
        return;
    }
    if (m_unmapped < 40 && getenv("SPELUNK_SSV_UNMAPPED")) {
        m_unmapped++;
        fprintf(stderr, "ssv: unmapped write %06X <- %04X\n", a, v);
    }
}

uint8_t Ssv::Read8(uint32_t a) {
    a &= 0xFFFFFF;
    if (uint8_t *p = Direct(a)) {
        return *p;
    }
    const uint16_t w = IoRead(a & ~1u);
    return static_cast<uint8_t>((a & 1) ? w >> 8 : w);
}

uint16_t Ssv::Read16(uint32_t a) {
    a &= 0xFFFFFF;
    if (a & 1) {
        return static_cast<uint16_t>(Read8(a) | Read8(a + 1) << 8);
    }
    if (uint8_t *p = Direct(a)) {
        return Le16(p);
    }
    return IoRead(a);
}

uint32_t Ssv::Read32(uint32_t a) {
    return Read16(a) | static_cast<uint32_t>(Read16(a + 2)) << 16;
}

void Ssv::Write8(uint32_t a, uint8_t v) {
    a &= 0xFFFFFF;
    if (a >= romBase) {
        return;
    }
    if (a <= watchHi && a >= watchLo) {
        fprintf(stderr, "write frame %llu pc %06X [%05X] = %02X\n", static_cast<unsigned long long>(frame), cpu.Pc(), a, v);
    }
    if (uint8_t *p = Direct(a)) {
        *p = v;
        if (a >= 0x100000 && a < 0x140000) {
            m_spritesWritten = true;
        }
        return;
    }
    IoWrite(a & ~1u, static_cast<uint16_t>((a & 1) ? v << 8 : v), (a & 1) ? 0xFF00 : 0x00FF);
}

void Ssv::Write16(uint32_t a, uint16_t v) {
    a &= 0xFFFFFF;
    if (a & 1) {
        Write8(a, static_cast<uint8_t>(v));
        Write8(a + 1, static_cast<uint8_t>(v >> 8));
        return;
    }
    if (a >= romBase) {
        return;
    }
    if (watchHi >= watchLo && a + 1 >= watchLo && a <= watchHi) {
        fprintf(stderr, "write frame %llu pc %06X [%05X] = %04X\n", static_cast<unsigned long long>(frame), cpu.Pc(), a, v);
    }
    if (uint8_t *p = Direct(a)) {
        PutLe16(p, v);
        if (a >= 0x100000 && a < 0x140000) {
            m_spritesWritten = true;
        }
        return;
    }
    IoWrite(a, v, 0xFFFF);
}

void Ssv::Write32(uint32_t a, uint32_t v) {
    Write16(a, static_cast<uint16_t>(v));
    Write16(a + 2, static_cast<uint16_t>(v >> 16));
}

int Ssv::IrqVector() const {
    for (int i = 0; i <= 7; i++) {
        if (m_requested & (1u << i)) {
            return m_irqVectors[i * 8] & 7;
        }
    }
    return 0;
}

void Ssv::IrqUpdate() {
    m_core->m_irq_line = (m_requested & m_enabled) ? ASSERT_LINE : CLEAR_LINE;
}

void Ssv::LineEvent(int line) {
    m_line = line;
    if (line == 0 && line0Irq) {
        m_requested |= 1u << 1; // (Ultra X Weapons and Twin Eagle II: an interrupt at line 0)
        IrqUpdate();
    }
    if (line == kVisible) {
        m_requested |= 1u << 3; // (the vertical blank)
        IrqUpdate();
    }
}

void Ssv::RunCpu(int cycles) {
    g_bus = this;
    cpu.Run(cycles);
}

void Ssv::RunFrame() {
    g_bus = this;
    m_spritesWritten = false;
    const double perLine = kCpuHz / kFrameHz / kLines;
    for (int line = 0; line < kLines; line++) {
        if (line == kVisible && !noPicture) {
            Draw();
        }
        LineEvent(line);
        m_cycleCarry += perLine;
        const int cycles = static_cast<int>(m_cycleCarry);
        m_cycleCarry -= cycles;
        // (the line's visible part, then its horizontal blank: 352 of 454 pixels)
        const int visible = cycles * 352 / 454;
        m_hblank = false;
        RunCpu(visible);
        m_hblank = true;
        RunCpu(cycles - visible);
        if (m_dsp) {
            dspCode->Run(*m_dsp, 634);
        }
    }
    SoundFrame();
    if (m_spritesWritten) {
        pictures++;
    }
    frame++;
}

// ---------------------------------------------------------------------------------------------------------
// The sound

void Ssv::SoundCatchUp() {
    const double perFrame = m_es->sample_rate() / kFrameHz;
    const int target = std::min(static_cast<int>(m_chipPos + perFrame * (m_line / static_cast<double>(kLines))), kChipMost);
    if (target > m_chipMade) {
        m_es->generate(&m_chip[2 + 2 * static_cast<size_t>(m_chipMade)], target - m_chipMade);
        m_chipMade = target;
    }
}

void Ssv::SoundFrame() {
    // (this frame's share of 44.1 kHz)
    const int n44 = static_cast<int>(44100.0 * static_cast<double>(frame + 1) / kFrameHz) -
                    static_cast<int>(44100.0 * static_cast<double>(frame) / kFrameHz);
    const double step = m_es->sample_rate() / 44100.0;
    const double need = m_chipPos + step * n44;
    int n = std::min(static_cast<int>(need), kChipMost);
    if (n > m_chipMade) {
        m_es->generate(&m_chip[2 + 2 * static_cast<size_t>(m_chipMade)], n - m_chipMade);
        m_chipMade = n;
    }
    for (int i = 0; i < n44; i++) {
        const double p = m_chipPos + step * i;
        int k = static_cast<int>(p);
        double f = p - k;
        if (k >= n) {
            k = n - 1;
            f = 1;
        }
        const double l = m_chip[2 * k] + (m_chip[2 * k + 2] - m_chip[2 * k]) * f;
        const double r = m_chip[2 * k + 1] + (m_chip[2 * k + 3] - m_chip[2 * k + 1]) * f;
        // (MAME sends the ES5506 to the speakers at 0.1; the two sides made one)
        const double mono = (l + r) * 0.05;
        soundOut.push_back(static_cast<int16_t>(std::clamp(mono, -32768.0, 32767.0)));
    }
    // (the frame's last sample is the next frame's "before"; samples made past it move to the next frame's start)
    m_chip[0] = m_chip[2 * static_cast<size_t>(n)];
    m_chip[1] = m_chip[2 * static_cast<size_t>(n) + 1];
    const int extra = std::max(m_chipMade - n, 0);
    if (extra > 0) {
        std::memmove(&m_chip[2], &m_chip[2 + 2 * static_cast<size_t>(n)], static_cast<size_t>(extra) * 2 * sizeof(int32_t));
    }
    m_chipMade = extra;
    m_chipPos = need - n;
}

// ---------------------------------------------------------------------------------------------------------
// The state

uint64_t Ssv::StateHash() const {
    uint64_t h = 1469598103934665603ull;
    auto add = [&](const void *data, size_t n) {
        const uint8_t *p = static_cast<const uint8_t *>(data);
        for (size_t i = 0; i < n; i++) {
            h = (h ^ p[i]) * 1099511628211ull;
        }
    };
    add(ram.data(), ram.size());
    add(m_sprites.data(), m_sprites.size());
    add(m_palette.data(), m_palette.size());
    add(m_scroll, sizeof m_scroll);
    add(m_core->m_reg, sizeof m_core->m_reg);
    add(&m_core->m_flags, sizeof m_core->m_flags);
    for (int v = 0; v < 32; v++) {
        add(&m_es->m_voice[v].accum, sizeof m_es->m_voice[v].accum);
        add(&m_es->m_voice[v].control, sizeof m_es->m_voice[v].control);
    }
    return h;
}

uint64_t Ssv::StateHashPart(uint32_t part, uint32_t parts) const {
    uint64_t h = 0xCBF29CE484222325ull;
    const size_t words = ram.size() / 8;
    for (size_t i = words * part / parts * 8; i < words * (part + 1) / parts * 8; i += 8) {
        uint64_t v;
        std::memcpy(&v, &ram[i], 8);
        h = (h ^ v) * 0x100000001B3ull;
    }
    if (part == 0) {
        for (int r = 0; r < 34; r++) {
            h = (h ^ m_core->m_reg[r]) * 0x100000001B3ull;
        }
    }
    return h;
}

void Ssv::Serialize(Archive &ar) {
    ar.Mark(0x53535631); // "SSV1"
    // the V60: its registers and what lasts between its instructions
    v60_core &c = *m_core;
    ar.Pod(c.m_reg);
    ar.Pod(c.m_flags);
    ar.Pod(c.m_icount);
    ar.Pod(c.m_PPC);
    ar.Pod(c.m_irq_line);
    ar.Pod(c.m_nmi_line);
    ar.Pod(c.m_stall_io);
    ar.Pod(cpu.instructions);
    // the board
    ar.Vec(ram);
    ar.Vec(m_sprites);
    ar.Vec(m_palette);
    ar.Vec(m_ram16);
    ar.Vec(m_nvram);
    ar.Pod(m_scroll);
    ar.Pod(m_irqVectors);
    ar.Pod(m_requested);
    ar.Pod(m_enabled);
    ar.Pod(m_line);
    ar.Pod(m_hblank);
    ar.Pod(m_cycleCarry);
    ar.Pod(m_random);
    ar.Pod(dips);
    ar.Pod(frame);
    ar.Pod(pictures);
    // the ES5506: its voices and registers, and the samples made ahead of the frame
    es5506_core &e = *m_es;
    ar.Pod(e.m_voice);
    ar.Pod(e.m_current_page);
    ar.Pod(e.m_active_voices);
    ar.Pod(e.m_mode);
    ar.Pod(e.m_irqv);
    ar.Pod(e.m_voice_index);
    ar.Pod(e.m_write_latch);
    ar.Pod(e.m_read_latch);
    ar.Pod(e.m_wst);
    ar.Pod(e.m_wend);
    ar.Pod(e.m_lrend);
    ar.Pod(e.irq_line);
    ar.Pod(e.m_sample_rate);
    ar.Vec(m_chip);
    ar.Pod(m_chipMade);
    ar.Pod(m_chipPos);
    // the ST010
    bool dsp = m_dsp != nullptr;
    ar.Pod(dsp);
    if (dsp && m_dsp) {
        ar.Pod(m_dsp->dataRAM);
        ar.Pod(m_dsp->regs);
        ar.Pod(m_dsp->m_irq);
        ar.Pod(m_dsp->m_irq_firing);
        ar.Pod(m_dsp->m_icount);
    }
}

void Ssv::KeepNow(bool, int which) {
    m_kept[which].clear();
    Archive ar(m_kept[which], true);
    Serialize(ar);
}

void Ssv::PutBack(int which, bool) {
    if (m_kept[which].empty()) {
        return;
    }
    Archive ar(m_kept[which], false);
    Serialize(ar);
}

void Ssv::SetAside(Aside &to) {
    to.state.clear();
    Archive ar(to.state, true);
    Serialize(ar);
}

void Ssv::Trade(Aside &with, bool) {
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

} // namespace spelunk
