// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Truxton II's board (machine/toaplan2.h, board = truxton2: Toaplan's TP-024, 1992): a 68000 at 16 MHz, one GP9001,
// a text layer whose 1,024 tiles are in 64 KB of RAM (low byte of each word), and a YM2151 (3.375 MHz) + OKI MSM6295
// (4 MHz) driven directly by the 68000 with no sound CPU. The memory map, clocks and interrupt are as MAME's
// truxton2.cpp describes them (BSD-3-Clause; Quench, Yochizo, David Haywood): see THIRD_PARTY_NOTICES.md.
//
//   000000  the program (512 KB, big-endian)  100000  work RAM (64 KB)
//   200000  the GP9001                        300000  the palette (4 KB)
//   400000  the text layer's tiles, 402000 line selects, 403000 line scrolls, 403200 extra RAM
//   500000  the text layer's tile graphics RAM (64 KB: 1,024 tiles, two 4-bit pixels in each word's low byte)
//   600000  the video's line counter
//   700000  SW1   700002  SW2   700004  region jumpers   700006  player 1   700008  player 2   70000A  system
//   700011  OKI MSM6295   700015, 700017  YM2151   70001F  coin counters
//   Interrupt: level 2 at the vertical blank; answered by writing the GP9001's register 0E or 0F.
#include "toaplan2.h"

namespace spelunk {

namespace {
    uint16_t Word(const std::vector<uint8_t> &memory, uint32_t at) {
        return static_cast<uint16_t>((memory[at] << 8) | memory[at + 1]);
    }
} // namespace

uint16_t Toaplan2::Truxton2Read16(uint32_t address) {
    if (address < 0x100000) {
        return address + 1 < program.size() ? Word(program, address) : 0;
    }
    if (address < 0x110000) {
        return Word(ram, address & 0xFFFF);
    }
    if (address >= 0x200000 && address < 0x200010) {
        const uint32_t offset = address & 0xC;
        if (offset == 0xC) {
            const unsigned line = Line(cpu.ReadTime());
            return line >= 230 && line <= 246 ? 1 : 0;
        }
        if (offset == 0x4 && sideRun) {
            if (m_side.run != sideRuns) {
                m_side = {sideRuns, video.address};
            }
            const uint16_t at = m_side.address++ & 0x1FFF;
            return video.vram[at >= 0x1C00 ? at - 0x400 : at];
        }
        return video.Read(offset, sideRun);
    }
    if (address >= 0x300000 && address < 0x301000) {
        return video.palette[(address >> 1) & 0x7FF];
    }
    if (address >= 0x400000 && address < 0x404000) {
        const uint32_t low = address & 0x3FFF;
        if (low < 0x2000) {
            return video.textRam[low >> 1];
        }
        if (low < 0x3000) {
            return video.lineSelect[(low - 0x2000) >> 1];
        }
        if (low < 0x3200) {
            return video.lineScroll[(low - 0x3000) >> 1];
        }
        return video.textExtra[(low - 0x3200) >> 1];
    }
    if (address >= 0x500000 && address < 0x510000) {
        return video.textGfxRam[(address >> 1) & 0x7FFF];
    }
    if (address == 0x600000) {
        return LineCounter(cpu.ReadTime());
    }
    if (address >= 0x700000 && address < 0x700020) {
        const uint32_t system = this->system | systemHeld;
        switch (address & 0x1E) {
        case 0x00: return dips[0];
        case 0x02: return dips[1];
        case 0x04: return dips[2];
        case 0x06:
            if (onInputRead && !sideRun) {
                onInputRead(onInputReadContext);
            }
            return static_cast<uint16_t>(inputs[0] & 0x7F);
        case 0x08: return static_cast<uint16_t>(inputs[1] & 0x7F);
        case 0x0A: {
            uint16_t held = 0;
            held |= (system & kSysService) ? 0x01 : 0;
            held |= (system & kSysTest) ? 0x04 : 0;
            held |= (system & kSysCoin1) ? 0x08 : 0;
            held |= (system & kSysCoin2) ? 0x10 : 0;
            held |= (system & kSysStart1) ? 0x20 : 0;
            held |= (system & kSysStart2) ? 0x40 : 0;
            return held;
        }
        case 0x10: return 0xFF00 | z80.DirectOkiRead(cpu.ReadTime(), sideRun);
        case 0x14: return 0xFF00 | z80.DirectYmRead(0, cpu.ReadTime(), sideRun);
        case 0x16: return 0xFF00 | z80.DirectYmRead(1, cpu.ReadTime(), sideRun);
        default: return 0;
        }
    }
    return 0;
}

void Toaplan2::Truxton2Write(uint32_t address, uint16_t value, uint16_t mask) {
    auto combine = [&](uint16_t &into) { into = static_cast<uint16_t>((into & ~mask) | (value & mask)); };
    if (address >= 0x100000 && address < 0x110000) {
        const uint32_t at = address & 0xFFFE;
        if (mask & 0xFF00) {
            ram[at] = static_cast<uint8_t>(value >> 8);
        }
        if (mask & 0x00FF) {
            ram[at + 1] = static_cast<uint8_t>(value);
        }
        return;
    }
    if (address >= 0x200000 && address < 0x200010) {
        const uint32_t offset = address & 0xC;
        video.Write(offset, value, mask);
        if (offset == 0xC && ((video.reg & 0x7F) == 0x0E || (video.reg & 0x7F) == 0x0F)) {
            m_irq = false;
            UpdateIrq();
        }
        return;
    }
    if (address >= 0x300000 && address < 0x301000) {
        combine(video.palette[(address >> 1) & 0x7FF]);
        return;
    }
    if (address >= 0x400000 && address < 0x404000) {
        const uint32_t low = address & 0x3FFE;
        if (low < 0x2000) {
            combine(video.textRam[low >> 1]);
        } else if (low < 0x3000) {
            combine(video.lineSelect[(low - 0x2000) >> 1]);
        } else if (low < 0x3200) {
            combine(video.lineScroll[(low - 0x3000) >> 1]);
        } else {
            combine(video.textExtra[(low - 0x3200) >> 1]);
        }
        return;
    }
    if (address >= 0x500000 && address < 0x510000) {
        video.WriteTextGfx((address >> 1) & 0x7FFF, value, mask);
        return;
    }
    if (address >= 0x700000 && address < 0x700020 && (mask & 0x00FF)) {
        switch (address & 0x1E) {
        case 0x10: z80.DirectOkiWrite(static_cast<uint8_t>(value), cpu.WriteTime()); break;
        case 0x14: z80.DirectYmWrite(0, static_cast<uint8_t>(value), cpu.WriteTime()); break;
        case 0x16: z80.DirectYmWrite(1, static_cast<uint8_t>(value), cpu.WriteTime()); break;
        default: break;
        }
        return;
    }
}

} // namespace spelunk
