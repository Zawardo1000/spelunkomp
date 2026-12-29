// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Armed Police Batrider's board (machine/toaplan2.h, board = batrider), as psomashekar's Raizing FPGA core has it
// (cores/batrider: batrider_cpu.v, batrider_sound.v, TVRMCTL7.v; GPL-3.0). The memory map is also MAME's
// raizing_batrider.cpp (BSD-3-Clause; Quench, Yochizo, David Haywood).
#include "toaplan2.h"

#include <cstdio>
#include <cstdlib>

namespace spelunk {

namespace {
    uint16_t Word(const std::vector<uint8_t> &memory, uint32_t at) {
        return static_cast<uint16_t>((memory[at] << 8) | memory[at + 1]);
    }
} // namespace

// The Z80's interrupt for the 68000 (its access to port 44), when its side was last brought up: raised at its time,
// or now if that has passed
void Toaplan2::TakeSoundIrq() {
    uint64_t at = 0;
    if (!m_batrider || !z80.TakeSoundIrq(at)) {
        return;
    }
    m_soundIrq = true;
    const uint64_t when = at * z80.CpuCyclesPerCycle();
#ifdef SPELUNK_CHECK68K
    if (when >= m_soundIrqBy) {
        fprintf(stderr, "the Z80 raised its interrupt %llu cycles later than the 68000 looks for it\n",
                static_cast<unsigned long long>(when - m_soundIrqBy));
        _Exit(3);
    }
#endif
    UpdateIrq(when > cpu.cycles ? when : cpu.cycles);
}

// An answer of the Z80's, as the 68000 reads it: the Z80 brought to the last of its steps the 68000 has passed (translated
// code can be past one, inside a block, before RunFrame comes to it)
uint8_t Toaplan2::SoundAnswer(int which) {
    if (!sideRun && cpu.cycles > m_frameStart) {
        const uint64_t step = (cpu.cycles - m_frameStart) * kZ80StepsBatrider / FrameCycles();
        RunSoundTo(m_frameStart + FrameCycles() * step / kZ80StepsBatrider);
    }
    return z80.BatriderAnswer(which);
}

uint16_t Toaplan2::BatriderRead16(uint32_t address) {
    if (address < 0x200000) {
        return address + 1 < program.size() ? Word(program, address) : 0;
    }
    if (address < 0x210000) {
        return Word(ram, address & 0xFFFF);
    }
    if (address >= 0x300000 && address < 0x380000) {
        // (the Z80's program, a byte to a word, while the Z80 is held off its bus)
        const size_t at = (address & 0x7FFFF) >> 1;
        return z80.rom.empty() ? 0 : z80.rom[at % z80.rom.size()];
    }
    if (address >= 0x400000 && address < 0x400010) {
        // The video chip, as the core's gcu answers: its memory at the address and the word after it (8 and A; the
        // address does not move on), and the last of those words at any other register
        const uint32_t offset = address & 0xE;
        if (offset == 0x8 || offset == 0xA) {
            if (!sideRun) {
                uint16_t at = static_cast<uint16_t>((video.address + (offset == 0xA ? 1 : 0)) & 0x1FFF);
                video.lastRead = video.vram[at >= 0x1C00 ? at - 0x400 : at];
            }
            uint16_t at = static_cast<uint16_t>((video.address + (offset == 0xA ? 1 : 0)) & 0x1FFF);
            return video.vram[at >= 0x1C00 ? at - 0x400 : at];
        }
        return video.lastRead;
    }
    if (m_bakraid && address >= 0x500008 && address < 0x500080) {
        return BakraidRead16(address);
    }
    if (address >= 0x500000 && address < 0x500100) {
        const uint32_t system = this->system | systemHeld;
        switch (address & 0xFE) {
        case 0x00:
            if (onInputRead && !sideRun) {
                onInputRead(onInputReadContext);
            }
            return static_cast<uint16_t>((inputs[0] & 0x7F) | ((inputs[1] & 0x7F) << 8));
        case 0x02: {
            uint16_t held = 0;
            held |= (system & kSysService) ? 0x01 : 0;
            held |= (system & kSysTest) ? 0x04 : 0;
            held |= (system & kSysCoin1) ? 0x08 : 0;
            held |= (system & kSysCoin2) ? 0x10 : 0;
            held |= (system & kSysStart1) ? 0x20 : 0;
            held |= (system & kSysStart2) ? 0x40 : 0;
            return static_cast<uint16_t>(held | ((dips[2] & 0xFF) << 8));
        }
        case 0x04: return static_cast<uint16_t>((dips[0] & 0xFF) | ((dips[1] & 0xFF) << 8));
        case 0x06: return LineCounter(cpu.ReadTime());
        case 0x08: return SoundAnswer(0);
        case 0x0A: return SoundAnswer(1);
        case 0x0C: return m_busRequest;
        default: return 0;
        }
    }
    return 0;
}

void Toaplan2::BatriderWrite(uint32_t address, uint16_t value, uint16_t mask) {
    if (address >= 0x200000 && address < 0x210000) {
        const uint32_t at = address & 0xFFFE;
        if (mask & 0xFF00) {
            ram[at] = static_cast<uint8_t>(value >> 8);
        }
        if (mask & 0x00FF) {
            ram[at + 1] = static_cast<uint8_t>(value);
        }
        return;
    }
    if (address >= 0x400000 && address < 0x400010) {
        // (the registers in the other order from Garegga's chip: 0 scroll data, 4 the register, 8 and A data, C address)
        const uint32_t offset = (address & 0xE) ^ 0xC;
        video.Write(offset & 0xC, value, mask);
        return;
    }
    if (address < 0x500000 || address >= 0x500100) {
        return;
    }
    if (m_bakraid && BakraidWrite(address, value, mask)) {
        return;
    }
    switch (address & 0xFE) {
    case 0x20:
    case 0x22: {
        // A byte to the Z80's latch 0 or 1. The core raises the Z80's NMI with it (for latch 0 only when the byte is
        // 55, which the game writes with each command) and holds the 68000's bus cycle until the Z80 answers (its
        // write to port 46): the Z80 run on to that, and the 68000 waits as long (never more than a frame)
        if (!(mask & 0x00FF)) {
            return;
        }
        const uint8_t byte = static_cast<uint8_t>(value);
        const bool nmi = (address & 0xFE) == 0x22 || byte == 0x55;
        const uint64_t at = cpu.WriteTime();
        RunSoundTo(at);
        m_soundIrqBy = at + SoundIrqWindow(at);
        z80.BatriderLatch((address & 0xFE) == 0x22 ? 1 : 0, byte, nmi);
        if (!nmi) {
            return;
        }
        uint64_t to = at;
        while (z80.CommandWaits() && to < at + kFrameCycles) {
            to += 64;
            RunSoundTo(to);
        }
        if (!z80.CommandWaits()) {
            const uint64_t answered = z80.AcknowledgedAt() * z80.CpuCyclesPerCycle() + kAcknowledgeCycles;
            const uint64_t held = answered > at ? answered - at : 0;
            cpu.cycles += held;
            cpu.boardHeld += held;
        }
        TakeSoundIrq();
        return;
    }
    case 0x26:
        // (the Z80's interrupt cleared)
        m_soundIrq = false;
        UpdateIrq();
        return;
    case 0x60: m_busRequest = static_cast<uint16_t>((m_busRequest & ~mask) | (value & mask)); return;
    case 0x80: BatriderCopyText(true); return;
    case 0x82: BatriderCopyText(false); return;
    default:
        if ((address & 0xF0) == 0xC0 && (mask & 0x00FF)) {
            // (a tile bank: the core takes the low four bits)
            video.objectBank[(address >> 1) & 7] = value & 0x0F;
        }
        return;
    }
}

// Battle Bakraid's ports from 500008 (bakraid_cpu.v): the coin counters at 500009, the Z80's answers at 500011 and
// 500013, the 68000's latches at 500015 and 500017, the EEPROM's data out (bit 4) and the Z80 bus request (bit 0) at
// 500018, an unknown write at 50001A, the Z80's interrupt cleared at 50001C, the EEPROM's lines and the bus request
// at 50001F
uint16_t Toaplan2::BakraidRead16(uint32_t address) {
    switch (address & 0xFE) {
    case 0x10: return SoundAnswer(0);
    case 0x12: return SoundAnswer(1);
    case 0x18: return static_cast<uint16_t>((eeprom.DataOut() ? 0x10 : 0) | (m_busRequest & 1));
    default: return 0;
    }
}

bool Toaplan2::BakraidWrite(uint32_t address, uint16_t value, uint16_t mask) {
    switch (address & 0xFE) {
    case 0x08: return true;
    case 0x14:
    case 0x16: {
        // A byte to the Z80's latch 0 or 1: the Z80's NMI raised, and the 68000's bus cycle held, while neither of
        // the Z80's answers has come since its latches were written, until one does
        if (!(mask & 0x00FF)) {
            return true;
        }
        const uint64_t at = cpu.WriteTime();
        RunSoundTo(at);
        m_soundIrqBy = at + SoundIrqWindow(at);
        if (!z80.BakraidLatch((address & 0xFE) == 0x16 ? 1 : 0, static_cast<uint8_t>(value))) {
            return true;
        }
        uint64_t to = at;
        while (z80.BakraidHolding() && to < at + kFrameCycles) {
            to += 64;
            RunSoundTo(to);
        }
        if (!z80.BakraidHolding()) {
            const uint64_t answered = z80.AnsweredAt() * z80.CpuCyclesPerCycle() + kAcknowledgeCycles;
            const uint64_t held = answered > at ? answered - at : 0;
            cpu.cycles += held;
            cpu.boardHeld += held;
        }
        TakeSoundIrq();
        return true;
    }
    case 0x1A: return true;
    case 0x1C:
        m_soundIrq = false;
        UpdateIrq();
        return true;
    case 0x1E:
        if (mask & 0x00FF) {
            m_busRequest = (value >> 4) & 1;
            eeprom.SetLines(value & 0x01, value & 0x08, value & 0x04);
        }
        return true;
    default: return (address & 0xFE) >= 0x08 && (address & 0xFE) < 0x80;
    }
}

// The board's copies from work RAM (TVRMCTL7). The text tiles: 32 KB from 200000, once at power on (the core takes
// them as the 68000 writes them, until this). The rest, each frame: 0x1A00 words from 200000, the text layer's tiles
// (2000 bytes), the palette (1000), the line selects and the line scrolls (200 each); the 68000 is off the bus as long
// (BatriderWait)
void Toaplan2::BatriderCopyText(bool tiles) {
    if (tiles) {
        video.TextTilesFromRam(ram.data(), 0x8000);
        return;
    }
    auto words = [&](uint32_t from, std::vector<uint16_t> &into, size_t count) {
        for (size_t n = 0; n < count && n < into.size(); n++) {
            into[n] = Word(ram, static_cast<uint32_t>(from + n * 2));
        }
    };
    words(0x0000, video.textRam, 0x1000);
    words(0x2000, video.palette, 0x800);
    words(0x3000, video.lineSelect, 0x100);
    words(0x3200, video.lineScroll, 0x100);
}

// The board's waits (M68K::accessWait): the 68000 off the bus while the board copies the text layer and palette, as
// long as the copy takes, after its write to 500082 (counted as the write's wait: the interpreter and translated code
// alike, and the copy reads RAM the 68000 cannot change meanwhile)
uint32_t Toaplan2::BatriderWait(const void *, uint32_t address, uint64_t, bool write) {
    return write && (address & 0xFFFFFE) == 0x500082 ? static_cast<uint32_t>(kTextCopyCycles) : 0;
}

} // namespace spelunk
