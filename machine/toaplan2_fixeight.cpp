// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// FixEight's board (machine/toaplan2.h, board = fixeight: Toaplan's TP-026, 1992): a 68000 at 16 MHz with 16 KB of
// work RAM, one GP9001, a text layer whose 1,024 tiles are in 64 KB of RAM (low byte of each word), and a NEC V25 at
// 16 MHz (scrambled opcodes: ts001turbo) driving YM2151 (3.375 MHz), OKI MSM6295 (1 MHz, pin 7 high), and a 93C46
// 16-bit EEPROM on its P0 port. The memory map, clocks and interrupt are as MAME's fixeight.cpp describes them
// (BSD-3-Clause; Quench, Yochizo, David Haywood): see THIRD_PARTY_NOTICES.md.
//
//   000000  the program (512 KB, byte-swapped)  100000  work RAM (16 KB)
//   200000  player 1   200004  player 2   200008  player 3   200010  system   20001D  coin counters
//   280000  the RAM shared with the V25 (32 KB, on the odd bytes)
//   300000  the GP9001                          400000  the palette (4 KB)
//   500000  the text layer's tiles, 502000 line selects, 503000 line scrolls
//   600000  the text layer's tile graphics RAM (64 KB: 1,024 tiles, two 4-bit pixels in each word's low byte)
//   700001  the V25's reset line (bit 3: 1 running, 0 held in reset)
//   800000  the video's line counter
//   Interrupt: level 4 at the vertical blank; answered by writing the GP9001's register 0E or 0F.
#include "toaplan2.h"

namespace spelunk {

namespace {
    uint16_t Word(const std::vector<uint8_t> &memory, uint32_t at) {
        return static_cast<uint16_t>((memory[at] << 8) | memory[at + 1]);
    }
} // namespace

uint16_t Toaplan2::FixeightRead16(uint32_t address) {
    if (address < 0x100000) {
        return address + 1 < program.size() ? Word(program, address) : 0;
    }
    if (address < 0x104000) {
        return Word(ram, address & 0x3FFF);
    }
    if (address >= 0x200000 && address < 0x200020) {
        const uint32_t system = this->system | systemHeld;
        switch (address & 0x1E) {
        case 0x00:
            if (onInputRead && !sideRun) {
                onInputRead(onInputReadContext);
            }
            return static_cast<uint16_t>(inputs[0] & 0x7F);
        case 0x04: return static_cast<uint16_t>(inputs[1] & 0x7F);
        case 0x08: return 0; // (player 3)
        case 0x10: {
            uint16_t held = 0;
            held |= (system & kSysService) ? 0x01 : 0;
            held |= (system & kSysTest) ? 0x04 : 0; // (its test switch is a button: each press goes on a screen)
            held |= (system & kSysCoin1) ? 0x08 : 0;
            held |= (system & kSysCoin2) ? 0x10 : 0;
            held |= (system & kSysStart1) ? 0x20 : 0;
            held |= (system & kSysStart2) ? 0x40 : 0;
            return held;
        }
        default: return 0;
        }
    }
    if (address >= 0x280000 && address < 0x290000) {
        return 0xFF00 | z80.SharedRam()[(address >> 1) & 0x7FFF];
    }
    if (address >= 0x300000 && address < 0x300010) {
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
    if (address >= 0x400000 && address < 0x401000) {
        return video.palette[(address >> 1) & 0x7FF];
    }
    if (address >= 0x500000 && address < 0x504000) {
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
    if (address >= 0x600000 && address < 0x610000) {
        return video.textGfxRam[(address >> 1) & 0x7FFF];
    }
    if (address == 0x800000) {
        return LineCounter(cpu.ReadTime());
    }
    return 0;
}

void Toaplan2::FixeightWrite(uint32_t address, uint16_t value, uint16_t mask) {
    auto combine = [&](uint16_t &into) { into = static_cast<uint16_t>((into & ~mask) | (value & mask)); };
    if (address >= 0x100000 && address < 0x104000) {
        const uint32_t at = address & 0x3FFE;
        if (mask & 0xFF00) {
            ram[at] = static_cast<uint8_t>(value >> 8);
        }
        if (mask & 0x00FF) {
            ram[at + 1] = static_cast<uint8_t>(value);
        }
        return;
    }
    if (address >= 0x280000 && address < 0x290000) {
        if (mask & 0x00FF) {
            RunSoundTo(cpu.WriteTime());
            z80.WriteSharedV25((address >> 1) & 0x7FFF, static_cast<uint8_t>(value));
        }
        return;
    }
    if (address >= 0x300000 && address < 0x300010) {
        const uint32_t offset = address & 0xC;
        video.Write(offset, value, mask);
        if (offset == 0xC && ((video.reg & 0x7F) == 0x0E || (video.reg & 0x7F) == 0x0F)) {
            m_irq = false;
            UpdateIrq();
        }
        return;
    }
    if (address >= 0x400000 && address < 0x401000) {
        combine(video.palette[(address >> 1) & 0x7FF]);
        return;
    }
    if (address >= 0x500000 && address < 0x504000) {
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
    if (address >= 0x600000 && address < 0x610000) {
        video.WriteTextGfx((address >> 1) & 0x7FFF, value, mask);
        return;
    }
    if (address == 0x700000 && (mask & 0x00FF)) {
        RunSoundTo(cpu.WriteTime());
        z80.HoldV25(!(value & 0x08), cpu.WriteTime());
        return;
    }
}

} // namespace spelunk
