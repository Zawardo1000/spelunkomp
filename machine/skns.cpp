// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Kaneko's Super Kaneko Nova System board (skns.h): the memory map, HIT collision/protection chip, MSM6242 RTC,
// interrupts, YMZ280B sound and save states. The video and RLE sprite engine are in skns_video.cpp.
#include "skns.h"

#include "../runtime/state.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace spelunk {

namespace {
constexpr uint64_t kInt15Period = Skns::kCpuHz / 500; // 2 ms (57,272 cycles)
constexpr uint64_t kInt11Period = Skns::kCpuHz / 125; // 8 ms (229,088 cycles)
constexpr uint64_t kInt9Period = 1824;                // XTAL / 1824

uint32_t GetBig(const uint8_t *p, unsigned size) {
    uint32_t v = 0;
    for (unsigned i = 0; i < size; i++) {
        v = (v << 8) | p[i];
    }
    return v;
}

void PutBig(uint8_t *p, uint32_t v, unsigned size) {
    for (unsigned i = 0; i < size; i++) {
        p[i] = static_cast<uint8_t>(v >> ((size - 1 - i) * 8));
    }
}

uint32_t ReadWordArray(const uint32_t *arr, uint32_t byteOffset, unsigned size) {
    const uint32_t w = arr[byteOffset >> 2];
    const unsigned shift = (4 - size - (byteOffset & 3)) * 8;
    const uint32_t mask = size == 4 ? 0xFFFFFFFFu : ((1u << (size * 8)) - 1u);
    return (w >> shift) & mask;
}

void WriteWordArray(uint32_t *arr, uint32_t byteOffset, uint32_t value, unsigned size) {
    uint32_t &w = arr[byteOffset >> 2];
    if (size == 4) {
        w = value;
        return;
    }
    const unsigned shift = (4 - size - (byteOffset & 3)) * 8;
    const uint32_t mask = ((1u << (size * 8)) - 1u) << shift;
    w = (w & ~mask) | ((value << shift) & mask);
}

void HitCalcOrig(uint16_t p, uint16_t s, uint16_t org, uint16_t &l, uint16_t &r) {
    switch (org & 3) {
    case 0:
        l = p;
        r = static_cast<uint16_t>(p + s);
        break;
    case 1:
        l = static_cast<uint16_t>(p - s / 2);
        r = static_cast<uint16_t>(l + s);
        break;
    case 2:
        l = static_cast<uint16_t>(p - s);
        r = p;
        break;
    case 3:
        l = static_cast<uint16_t>(p - s);
        r = static_cast<uint16_t>(p + s);
        break;
    }
}

void HitCalcAxis(uint16_t x1p, uint16_t x1s, uint16_t x2p, uint16_t x2s, uint16_t org,
                 uint16_t &x1_p1, uint16_t &x1_p2, uint16_t &x2_p1, uint16_t &x2_p2,
                 int16_t &x_in, uint16_t &x1tox2) {
    uint16_t x1l = 0, x1r = 0, x2l = 0, x2r = 0;
    HitCalcOrig(x1p, x1s, org, x1l, x1r);
    HitCalcOrig(x2p, x2s, org >> 8, x2l, x2r);
    x1tox2 = static_cast<uint16_t>(x2p - x1p);
    x1_p1 = x1p;
    x2_p1 = x2p;
    x1_p2 = x1r;
    x2_p2 = x2l;
    x_in = static_cast<int16_t>(x1r - x2l);
}
} // namespace

Skns::Skns()
    : bios(0x80000, 0)
    , program(0x200000, 0)
    , ram(SH3::kRamSize, 0)
    , nvram(0x2000, 0xFF)
    , soundRom(0x400000, 0)
    , spriteram(0x1000, 0)
    , tilemapRam{std::vector<uint32_t>(0x1000, 0), std::vector<uint32_t>(0x1000, 0)}
    , v3slcRam(0x2000, 0)
    , paletteRam(0x8000, 0)
    , v3tRam(0x10000, 0)
    , m_clut(0x8000, 0)
    , m_spriteBitmap{std::vector<uint16_t>(512 * 512, 0), std::vector<uint16_t>(512 * 512, 0)}
    , m_decodeBuf(0x10000, 0)
    , m_bgLower(kWidth * kHeight, 0)
    , m_bgHigher(kWidth * kHeight, 0)
    , m_bgFlagsLower(kWidth * kHeight, 0)
    , m_bgFlagsHigher(kWidth * kHeight, 0)
    , m_picture(kWidth * kHeight, 0xFF000000u) {
    cpu.bus = this;
    cpu.ram = ram.data();
    cpu.program = program.data();
}

Skns::~Skns() = default;

void Skns::Reset() {
    std::fill(ram.begin(), ram.end(), 0);
    std::fill(spriteram.begin(), spriteram.end(), 0);
    spcRegs.fill(0);
    v3Regs.fill(0);
    std::fill(tilemapRam[0].begin(), tilemapRam[0].end(), 0);
    std::fill(tilemapRam[1].begin(), tilemapRam[1].end(), 0);
    std::fill(v3slcRam.begin(), v3slcRam.end(), 0);
    palRegs.fill(0);
    std::fill(paletteRam.begin(), paletteRam.end(), 0);
    std::fill(v3tRam.begin(), v3tRam.end(), 0);
    if (tiles1.size() >= 0x40000) {
        std::fill(tiles1.begin(), tiles1.begin() + 0x40000, 0);
    }
    std::fill(m_clut.begin(), m_clut.end(), 0);
    std::fill(m_spriteBitmap[0].begin(), m_spriteBitmap[0].end(), 0);
    std::fill(m_spriteBitmap[1].begin(), m_spriteBitmap[1].end(), 0);
    m_spriteBuf = 0;
    std::fill(m_picture.begin(), m_picture.end(), 0xFF000000u);

    m_useSpcBright = m_useV3Bright = true;
    m_brightSpcB = m_brightSpcG = m_brightSpcR = 0;
    m_brightSpcBTrans = m_brightSpcGTrans = m_brightSpcRTrans = 0;
    m_brightV3B = m_brightV3G = m_brightV3R = 0;
    m_brightV3BTrans = m_brightV3GTrans = m_brightV3RTrans = 0;
    m_spcChanged = m_v3Changed = m_paletteUpdated = false;
    m_altEnableBg = m_altEnableSprites = true;

    m_hit = Hit{};
    m_hit.disconnect = (region == 'A') ? 0 : 1;

    m_rtcRegs[0] = 0;
    m_rtcRegs[1] = 0;
    m_rtcRegs[2] = 4;

    ymz.rom = soundRom.data();
    ymz.romSize = static_cast<uint32_t>(soundRom.size());
    ymz.Reset();

    m_irqPending = 0;
    m_nextInt15 = kInt15Period;
    m_nextInt11 = kInt11Period;
    m_nextInt9 = kInt9Period;
    m_spriteTouched = false;
    frame = 0;
    pictures = 0;

    cpu.cycles = 0;
    cpu.Reset();
    cpu.sh2.onExternalAck = &Skns::OnExternalAck;
    cpu.sh2.onExternalAckContext = this;
    UpdateIrq();
}

void Skns::RaiseIrq(unsigned level) {
    m_irqPending |= (1u << level);
    UpdateIrq();
}

void Skns::UpdateIrq() {
    uint32_t level = 0;
    if (m_irqPending) {
        for (int l = 15; l >= 1; l--) {
            if (m_irqPending & (1u << l)) {
                level = static_cast<uint32_t>(l);
                break;
            }
        }
    }
    cpu.SetExternalLevel(level);
}

void Skns::OnExternalAck(void *context, uint32 level) {
    auto *self = static_cast<Skns *>(context);
    self->m_irqPending &= ~(1u << level);
    self->UpdateIrq();
}

// ---------------------------------------------------------------------------------------------------------
// Frame execution

void Skns::RunFrame() {
    const uint64_t frameStart = frame * kFrameCycles;
    const uint64_t vblankAt = frameStart + (kFrameCycles * 240) / 262;
    const uint64_t frameEnd = (frame + 1) * kFrameCycles;

    // Scanline 0: SPC interrupt (level 1)
    RaiseIrq(1);

    bool vblankDone = false;
    while (cpu.cycles < frameEnd) {
        uint64_t next = frameEnd;
        if (!vblankDone && vblankAt < next) {
            next = vblankAt;
        }
        next = std::min({next, m_nextInt15, m_nextInt11, m_nextInt9});
        if (next > cpu.cycles) {
            cpu.Run(next);
        }
        if (cpu.cycles >= m_nextInt9) {
            m_nextInt9 += kInt9Period;
            RaiseIrq(9);
        }
        if (cpu.cycles >= m_nextInt15) {
            m_nextInt15 += kInt15Period;
            RaiseIrq(15);
        }
        if (cpu.cycles >= m_nextInt11) {
            m_nextInt11 += kInt11Period;
            RaiseIrq(11);
        }
        if (!vblankDone && cpu.cycles >= vblankAt) {
            vblankDone = true;
            // Screen VBlank: latch/draw sprites to double buffer, compose picture, raise VBlank IRQ (level 5)
            DrawSprites();
            if (!noPicture) {
                Draw();
            }
            pictures += m_spriteTouched ? 1 : 0;
            m_spriteTouched = false;
            RaiseIrq(5);
        }
    }
    ymz.RunTo(cpu.cycles, kCpuHz);
    frame++;
}

void Skns::Picture(uint32_t *out) const {
    std::memcpy(out, m_picture.data(), m_picture.size() * sizeof(uint32_t));
}

// ---------------------------------------------------------------------------------------------------------
// HIT collision & region protection chip

void Skns::HitRecalc() {
    Hit &h = m_hit;
    HitCalcAxis(h.x1p, h.x1s, h.x2p, h.x2s, h.org, h.x1_p1, h.x1_p2, h.x2_p1, h.x2_p2, h.x_in, h.x1tox2);
    HitCalcAxis(h.y1p, h.y1s, h.y2p, h.y2s, h.org, h.y1_p1, h.y1_p2, h.y2_p1, h.y2_p2, h.y_in, h.y1toy2);
    HitCalcAxis(h.z1p, h.z1s, h.z2p, h.z2s, h.org, h.z1_p1, h.z1_p2, h.z2_p1, h.z2_p2, h.z_in, h.z1toz2);

    const bool x_in = h.x_in >= 0;
    const bool y_in = h.y_in >= 0;
    const bool z_in = h.z_in >= 0;

    h.flag = 0;
    h.flag |= h.y2p > h.y1p ? 0x8000 : h.y2p == h.y1p ? 0x4000 : 0x2000;
    h.flag |= y_in ? 0 : 0x1000;
    h.flag |= h.x2p > h.x1p ? 0x0800 : h.x2p == h.x1p ? 0x0400 : 0x0200;
    h.flag |= x_in ? 0 : 0x0100;
    h.flag |= h.z2p > h.z1p ? 0x0080 : h.z2p == h.z1p ? 0x0040 : 0x0020;
    h.flag |= z_in ? 0 : 0x0010;
    h.flag |= (x_in && y_in && z_in) ? 8 : 0;
    h.flag |= (z_in && x_in) ? 4 : 0;
    h.flag |= (y_in && z_in) ? 2 : 0;
    h.flag |= (x_in && y_in) ? 1 : 0;
}

void Skns::HitWrite(uint32_t offset, uint32_t data) {
    Hit &h = m_hit;
    switch (offset & 0xFCu) {
    case 0x00: case 0x28: h.x1p = static_cast<uint16_t>(data); break;
    case 0x08: case 0x30: h.y1p = static_cast<uint16_t>(data); break;
    case 0x38: case 0x50: h.z1p = static_cast<uint16_t>(data); break;
    case 0x04: case 0x2C: h.x1s = static_cast<uint16_t>(data); break;
    case 0x0C: case 0x34: h.y1s = static_cast<uint16_t>(data); break;
    case 0x3C: case 0x54: h.z1s = static_cast<uint16_t>(data); break;
    case 0x10: case 0x58: h.x2p = static_cast<uint16_t>(data); break;
    case 0x18: case 0x60: h.y2p = static_cast<uint16_t>(data); break;
    case 0x20: case 0x68: h.z2p = static_cast<uint16_t>(data); break;
    case 0x14: case 0x5C: h.x2s = static_cast<uint16_t>(data); break;
    case 0x1C: case 0x64: h.y2s = static_cast<uint16_t>(data); break;
    case 0x24: case 0x6C: h.z2s = static_cast<uint16_t>(data); break;
    case 0x70: h.org = static_cast<uint16_t>(data); break;
    default: break;
    }
    HitRecalc();
}

void Skns::Hit2Write(uint32_t data) {
    const uint8_t d = static_cast<uint8_t>(data >> 24);
    m_hit.disconnect = 1;
    switch (region) {
    case 'J': if (d == 0) m_hit.disconnect = 0; break;
    case 'U': if (d == 1) m_hit.disconnect = 0; break;
    case 'K': if (d == 2) m_hit.disconnect = 0; break;
    case 'E': if (d == 3) m_hit.disconnect = 0; break;
    case 'A': if (d < 2) m_hit.disconnect = 0; break;
    default: m_hit.disconnect = 0; break;
    }
}

uint32_t Skns::HitRead(uint32_t offset) {
    Hit &h = m_hit;
    if (h.disconnect) {
        return 0;
    }
    switch (offset & 0xFCu) {
    case 0x28:
        h.rng = h.rng * 1664525u + 1013904223u;
        return (h.rng >> 16) & 0xFFFFu;
    case 0x00: case 0x10: return static_cast<uint16_t>(h.x_in);
    case 0x04: case 0x14: return static_cast<uint16_t>(h.y_in);
    case 0x18: return static_cast<uint16_t>(h.z_in);
    case 0x08: case 0x1C: return h.flag;
    case 0x40: return h.x1p;
    case 0x48: return h.y1p;
    case 0x50: return h.z1p;
    case 0x44: return h.x1s;
    case 0x4C: return h.y1s;
    case 0x54: return h.z1s;
    case 0x58: return h.x2p;
    case 0x60: return h.y2p;
    case 0x68: return h.z2p;
    case 0x5C: return h.x2s;
    case 0x64: return h.y2s;
    case 0x6C: return h.z2s;
    case 0x70: return h.org;
    case 0x80: return h.x1tox2;
    case 0x84: return h.y1toy2;
    case 0x88: return h.z1toz2;
    case 0x90: return h.x1_p1;
    case 0xA0: return h.y1_p1;
    case 0xB0: return h.z1_p1;
    case 0x98: return h.x1_p2;
    case 0xA8: return h.y1_p2;
    case 0xB8: return h.z1_p2;
    case 0x94: return h.x2_p1;
    case 0xA4: return h.y2_p1;
    case 0xB4: return h.z2_p1;
    case 0x9C: return h.x2_p2;
    case 0xAC: return h.y2_p2;
    case 0xBC: return h.z2_p2;
    default: return 0;
    }
}

// ---------------------------------------------------------------------------------------------------------
// OKI MSM6242 RTC (deterministic clock starting 1998-01-01 00:00:00)

uint8_t Skns::RtcRead(uint32_t offset) const {
    const uint64_t secs = frame / 60;
    const uint32_t s = static_cast<uint32_t>(secs % 60);
    const uint32_t m = static_cast<uint32_t>((secs / 60) % 60);
    const uint32_t h = static_cast<uint32_t>((secs / 3600) % 24);
    switch (offset & 0x0Fu) {
    case 0x0: return static_cast<uint8_t>(s % 10);
    case 0x1: return static_cast<uint8_t>(s / 10);
    case 0x2: return static_cast<uint8_t>(m % 10);
    case 0x3: return static_cast<uint8_t>(m / 10);
    case 0x4: return static_cast<uint8_t>(h % 10);
    case 0x5: return static_cast<uint8_t>(h / 10);
    case 0x6: return 1; // day units
    case 0x7: return 0; // day tens
    case 0x8: return 1; // month units
    case 0x9: return 0; // month tens
    case 0xA: return 8; // year units (98)
    case 0xB: return 9; // year tens
    case 0xC: return 4; // Thursday
    case 0xD: return m_rtcRegs[0] & 0x0Fu;
    case 0xE: return m_rtcRegs[1] & 0x0Fu;
    case 0xF: return m_rtcRegs[2] & 0x0Fu;
    default: return 0;
    }
}

// ---------------------------------------------------------------------------------------------------------
// Bus

uint16 Skns::Fetch(uint32 address) {
    const uint32 a = address & 0x1FFFFFFEu;
    if (a < 0x00080000u) {
        return static_cast<uint16>(GetBig(&bios[a], 2));
    }
    if (a >= 0x04000000u && a < 0x04200000u) {
        return static_cast<uint16>(GetBig(&program[a - 0x04000000u], 2));
    }
    if (a >= 0x06000000u && a < 0x06100000u) {
        return static_cast<uint16>(GetBig(&ram[a - 0x06000000u], 2));
    }
    return 0;
}

uint32 Skns::Read(uint32 a, unsigned size) {
    if (a < 0x00080000u) {
        return GetBig(&bios[a], size);
    }
    if (a >= 0x04000000u && a < 0x04200000u) {
        return GetBig(&program[a - 0x04000000u], size);
    }
    if (a >= 0x00400000u && a < 0x00400010u) {
        if (onInputRead && a < 0x00400004u) {
            onInputRead(onInputReadContext);
        }
        uint32_t word = 0xFFFFFFFFu;
        if (a < 0x00400004u) {
            auto player = [&](uint32_t held, int shift) {
                static constexpr struct {
                    uint32_t from, bit;
                } kMap[] = {
                    {kInUp, 0x01}, {kInDown, 0x02}, {kInLeft, 0x04}, {kInRight, 0x08},
                    {kInButton1, 0x10}, {kInButton2, 0x20}, {kInButton3, 0x40},
                };
                for (const auto &m : kMap) {
                    if (held & m.from) {
                        word &= ~(m.bit << shift);
                    }
                }
            };
            player(inputs[0], 24);
            player(inputs[1], 16);
            if (system & kSysStart1)  word &= ~0x00000100u;
            if (system & kSysStart2)  word &= ~0x00000200u;
            if (system & kSysCoin1)   word &= ~0x00000400u;
            if (system & kSysCoin2)   word &= ~0x00000800u;
            if (system & kSysService) word &= ~0x00004000u;
        } else if (a < 0x00400008u) {
            // DIP / Test switches (bit 0 = Service/Test active low, bit 1 = Flip off, bit 6 = Backup RAM yes, bit 7 = no freeze)
            if (system & kSysTest) {
                word &= ~0x00000001u;
            }
        }
        const unsigned shift = (4 - size - (a & 3)) * 8;
        const uint32_t mask = size == 4 ? 0xFFFFFFFFu : ((1u << (size * 8)) - 1u);
        return (word >> shift) & mask;
    }
    if (a >= 0x00800000u && a < 0x00802000u) {
        return GetBig(&nvram[a - 0x00800000u], size);
    }
    if (a >= 0x00C00000u && a < 0x00C00004u) {
        ymz.RunTo(cpu.cycles, kCpuHz);
        return ymz.Read(a & 1, false);
    }
    if (a >= 0x01000000u && a < 0x01000010u) {
        return RtcRead(a & 0x0Fu);
    }
    if (a >= 0x02000000u && a < 0x02004000u) {
        return ReadWordArray(spriteram.data(), a - 0x02000000u, size);
    }
    if (a >= 0x02100000u && a < 0x02100040u) {
        return ReadWordArray(spcRegs.data(), a - 0x02100000u, size);
    }
    if (a >= 0x02400000u && a < 0x02400080u) {
        return ReadWordArray(v3Regs.data(), a - 0x02400000u, size);
    }
    if (a >= 0x02500000u && a < 0x02504000u) {
        return ReadWordArray(tilemapRam[0].data(), a - 0x02500000u, size);
    }
    if (a >= 0x02504000u && a < 0x02508000u) {
        return ReadWordArray(tilemapRam[1].data(), a - 0x02504000u, size);
    }
    if (a >= 0x02600000u && a < 0x02608000u) {
        return ReadWordArray(v3slcRam.data(), a - 0x02600000u, size);
    }
    if (a >= 0x02A00000u && a < 0x02A00020u) {
        return ReadWordArray(palRegs.data(), a - 0x02A00000u, size);
    }
    if (a >= 0x02A40000u && a < 0x02A60000u) {
        return ReadWordArray(paletteRam.data(), a - 0x02A40000u, size);
    }
    if (a >= 0x02F00000u && a < 0x02F00100u) {
        const uint32_t w = HitRead(a - 0x02F00000u);
        const unsigned shift = (4 - size - (a & 3)) * 8;
        const uint32_t mask = size == 4 ? 0xFFFFFFFFu : ((1u << (size * 8)) - 1u);
        return (w >> shift) & mask;
    }
    if (a >= 0x04800000u && a < 0x04840000u) {
        return ReadWordArray(v3tRam.data(), a - 0x04800000u, size);
    }
    if (getenv("SPELUNK_TRACE_BUS")) [[unlikely]] {
        fprintf(stderr, "skns: unmapped read%u @ %08X (PC=%08X)\n", size * 8, a, cpu.PC);
    }
    return 0;
}

void Skns::Write(uint32 a, uint32 v, unsigned size) {
    if (a >= 0x00400000u && a < 0x00400010u) {
        // I/O write (coin counters / IRQ clear — IRQs auto-clear on ack)
        return;
    }
    if (a >= 0x00800000u && a < 0x00802000u) {
        PutBig(&nvram[a - 0x00800000u], v, size);
        nvramChanged = true;
        return;
    }
    if (a >= 0x00C00000u && a < 0x00C00004u) {
        ymz.RunTo(cpu.cycles, kCpuHz);
        ymz.Write(a & 1, static_cast<uint8_t>(v));
        return;
    }
    if (a >= 0x01000000u && a < 0x01000010u) {
        const uint32_t reg = a & 0x0Fu;
        if (reg >= 0xD && reg <= 0xF) {
            m_rtcRegs[reg - 0xD] = static_cast<uint8_t>(v & 0x0Fu);
        }
        return;
    }
    if (a >= 0x01800000u && a < 0x01800004u) {
        const uint32_t val = (size == 1) ? (v << ((3 - (a & 3)) * 8)) : (size == 2 ? (v << ((2 - (a & 2)) * 8)) : v);
        Hit2Write(val);
        return;
    }
    if (a >= 0x02000000u && a < 0x02004000u) {
        WriteWordArray(spriteram.data(), a - 0x02000000u, v, size);
        m_spriteTouched = true;
        return;
    }
    if (a >= 0x02100000u && a < 0x02100040u) {
        WriteWordArray(spcRegs.data(), a - 0x02100000u, v, size);
        return;
    }
    if (a >= 0x02400000u && a < 0x02400080u) {
        WriteWordArray(v3Regs.data(), a - 0x02400000u, v, size);
        return;
    }
    if (a >= 0x02500000u && a < 0x02504000u) {
        WriteWordArray(tilemapRam[0].data(), a - 0x02500000u, v, size);
        return;
    }
    if (a >= 0x02504000u && a < 0x02508000u) {
        WriteWordArray(tilemapRam[1].data(), a - 0x02504000u, v, size);
        return;
    }
    if (a >= 0x02600000u && a < 0x02608000u) {
        WriteWordArray(v3slcRam.data(), a - 0x02600000u, v, size);
        return;
    }
    if (a >= 0x02A00000u && a < 0x02A00020u) {
        const uint32_t byteOff = a - 0x02A00000u;
        WriteWordArray(palRegs.data(), byteOff, v, size);
        PalRegsWrite(byteOff >> 2, palRegs[byteOff >> 2]);
        return;
    }
    if (a >= 0x02A40000u && a < 0x02A60000u) {
        const uint32_t byteOff = a - 0x02A40000u;
        WriteWordArray(paletteRam.data(), byteOff, v, size);
        PaletteSetBrightness(byteOff >> 2);
        return;
    }
    if (a >= 0x02F00000u && a < 0x02F00100u) {
        HitWrite(a - 0x02F00000u, v);
        return;
    }
    if (a >= 0x04800000u && a < 0x04840000u) {
        const uint32_t byteOff = a - 0x04800000u;
        WriteWordArray(v3tRam.data(), byteOff, v, size);
        const uint32_t idx = byteOff >> 2;
        const uint32_t word = v3tRam[idx];
        if (idx * 4 + 3 < tiles1.size()) {
            tiles1[idx * 4 + 0] = static_cast<uint8_t>(word >> 24);
            tiles1[idx * 4 + 1] = static_cast<uint8_t>(word >> 16);
            tiles1[idx * 4 + 2] = static_cast<uint8_t>(word >> 8);
            tiles1[idx * 4 + 3] = static_cast<uint8_t>(word);
        }
        return;
    }
    if (a >= 0x05000000u && a < 0x05000004u) {
        return; // watchdog
    }
    if (getenv("SPELUNK_TRACE_BUS")) [[unlikely]] {
        fprintf(stderr, "skns: unmapped write%u @ %08X <- %08X (PC=%08X)\n", size * 8, a, v, cpu.PC);
    }
}

// ---------------------------------------------------------------------------------------------------------
// State hashing & serialization

namespace {
uint64_t Fnv(uint64_t h, const void *data, size_t bytes) {
    const auto *p = static_cast<const uint8_t *>(data);
    for (size_t i = 0; i < bytes; i++) {
        h ^= p[i];
        h *= 1099511628211ull;
    }
    return h;
}
} // namespace

uint64_t Skns::StateHash() const {
    uint64_t h = 14695981039346656037ull;
    h = Fnv(h, cpu.R.data(), sizeof(cpu.R));
    h = Fnv(h, &cpu.PC, sizeof(cpu.PC));
    h = Fnv(h, &cpu.PR, sizeof(cpu.PR));
    h = Fnv(h, &cpu.GBR, sizeof(cpu.GBR));
    h = Fnv(h, &cpu.VBR, sizeof(cpu.VBR));
    h = Fnv(h, &cpu.MACH, sizeof(cpu.MACH));
    h = Fnv(h, &cpu.MACL, sizeof(cpu.MACL));
    const uint32_t sr = cpu.GetSR();
    h = Fnv(h, &sr, sizeof(sr));
    h = Fnv(h, ram.data(), ram.size());
    h = Fnv(h, spriteram.data(), spriteram.size() * sizeof(uint32_t));
    return h;
}

uint64_t Skns::StateHashPart(uint32_t part, uint32_t parts) const {
    uint64_t h = 14695981039346656037ull;
    if (part == 0) {
        h = Fnv(h, cpu.R.data(), sizeof(cpu.R));
        h = Fnv(h, &cpu.PC, sizeof(cpu.PC));
        h = Fnv(h, &cpu.PR, sizeof(cpu.PR));
        const uint32_t sr = cpu.GetSR();
        h = Fnv(h, &sr, sizeof(sr));
    }
    const size_t from = ram.size() * part / parts;
    const size_t to = ram.size() * (part + 1) / parts;
    return Fnv(h, ram.data() + from, to - from);
}

void Skns::Serialize(Archive &ar) {
    cpu.Serialize(ar);

    // Board memory & video state
    ar.Bytes(ram.data(), ram.size());
    ar.Bytes(nvram.data(), nvram.size());
    ar.Bytes(spriteram.data(), spriteram.size() * sizeof(uint32_t));
    ar.Bytes(spcRegs.data(), sizeof(spcRegs));
    ar.Bytes(v3Regs.data(), sizeof(v3Regs));
    ar.Bytes(tilemapRam[0].data(), tilemapRam[0].size() * sizeof(uint32_t));
    ar.Bytes(tilemapRam[1].data(), tilemapRam[1].size() * sizeof(uint32_t));
    ar.Bytes(v3slcRam.data(), v3slcRam.size() * sizeof(uint32_t));
    ar.Bytes(palRegs.data(), sizeof(palRegs));
    ar.Bytes(paletteRam.data(), paletteRam.size() * sizeof(uint32_t));
    ar.Bytes(v3tRam.data(), v3tRam.size() * sizeof(uint32_t));

    ar.Pod(m_hit);
    ar.Pod(m_irqPending);
    ar.Pod(m_nextInt15);
    ar.Pod(m_nextInt11);
    ar.Pod(m_nextInt9);
    ar.Pod(m_spriteTouched);
    ar.Pod(frame);
    ar.Pod(pictures);
    ar.Pod(m_useSpcBright);
    ar.Pod(m_useV3Bright);
    ar.Pod(m_brightSpcB);
    ar.Pod(m_brightSpcG);
    ar.Pod(m_brightSpcR);
    ar.Pod(m_brightSpcBTrans);
    ar.Pod(m_brightSpcGTrans);
    ar.Pod(m_brightSpcRTrans);
    ar.Pod(m_brightV3B);
    ar.Pod(m_brightV3G);
    ar.Pod(m_brightV3R);
    ar.Pod(m_brightV3BTrans);
    ar.Pod(m_brightV3GTrans);
    ar.Pod(m_brightV3RTrans);
    ar.Pod(m_spcChanged);
    ar.Pod(m_v3Changed);
    ar.Pod(m_paletteUpdated);
    ar.Pod(m_altEnableBg);
    ar.Pod(m_altEnableSprites);
    ar.Pod(m_spriteBuf);
    ar.Bytes(m_spriteBitmap[0].data(), m_spriteBitmap[0].size() * sizeof(uint16_t));
    ar.Bytes(m_spriteBitmap[1].data(), m_spriteBitmap[1].size() * sizeof(uint16_t));
    ar.Bytes(m_rtcRegs, sizeof(m_rtcRegs));

    ymz.Serialize(ar);

    if (!ar.Saving()) {
        // Restore RAM-based tiles into tiles1[0..0x3FFFF]
        if (tiles1.size() >= 0x40000) {
            for (size_t i = 0; i < v3tRam.size(); i++) {
                const uint32_t word = v3tRam[i];
                tiles1[i * 4 + 0] = static_cast<uint8_t>(word >> 24);
                tiles1[i * 4 + 1] = static_cast<uint8_t>(word >> 16);
                tiles1[i * 4 + 2] = static_cast<uint8_t>(word >> 8);
                tiles1[i * 4 + 3] = static_cast<uint8_t>(word);
            }
        }
        cpu.sh2.onExternalAck = &Skns::OnExternalAck;
        cpu.sh2.onExternalAckContext = this;
        UpdateIrq();
        RebuildPalette();
    }
}

void Skns::KeepNow(bool, int which) {
    m_kept[which].clear();
    Archive ar(m_kept[which], true);
    Serialize(ar);
    m_keptSound[which] = ymz.out.size();
}

void Skns::PutBack(int which, bool) {
    Archive ar(m_kept[which], false);
    Serialize(ar);
    if (ymz.out.size() > m_keptSound[which]) {
        ymz.out.resize(m_keptSound[which]);
    }
}

void Skns::SetAside(Aside &to) {
    to.state.clear();
    Archive ar(to.state, true);
    Serialize(ar);
}

void Skns::Trade(Aside &with, bool) {
    std::vector<uint8_t> save;
    Archive arSave(save, true);
    Serialize(arSave);
    Archive arLoad(with.state, false);
    Serialize(arLoad);
    with.state = std::move(save);
}

} // namespace spelunk
