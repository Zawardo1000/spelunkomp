// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The sound side of Seibu's SPI board (seibuspi_sound.h). The Z80's map and the FIFOs' use are MAME's seibuspi.cpp's
// (BSD-3-Clause; Ville Linde, hap, Nicola Salmoria): see THIRD_PARTY_NOTICES.md.
#include "seibuspi_sound.h"

#include "../runtime/native_z80.h"
#include "../runtime/state.h"

#include <algorithm>
#include <cstring>

namespace spelunk {

namespace {
    constexpr uint64_t kZ80Hz = 7159090; // 28.63636 MHz / 4
    constexpr uint64_t kCpuHz = 25000000;
    constexpr uint64_t kStep = 128; // the longest the Z80 runs before the chip is brought up to its time
} // namespace

SeibuSpiSound::SeibuSpiSound()
    : z80(*this)
    , m_rom(0x40000, 0)
    , m_flash(0x200000, 0xFF) {
    z80.acknowledge = [](void *) -> uint8_t { return 0xD7; }; // (the chip's interrupt: RST 10h on the bus)
    chip.readByte = [this](uint32_t address) { return FlashRead(address & 0x1FFFFF); };
    chip.writeByte = [this](uint32_t address, uint8_t value) {
        FlashWrite(address & 0x1FFFFF, value);
    };
    chip.irqHandler = [this](bool up) {
        m_irq = up;
        z80.SetInterruptLine(up);
    };
    chip.sink = [this](const int16_t *samples, size_t frames) {
        if (!held) {
            out.insert(out.end(), samples, samples + frames * 2);
        }
    };
}

void SeibuSpiSound::LoadFlash0(const std::vector<uint8_t> &data) {
    std::fill(m_flash.begin(), m_flash.end(), 0xFF);
    std::copy_n(data.begin(), std::min<size_t>(data.size(), 0x100000), m_flash.begin());
}

std::vector<uint8_t> SeibuSpiSound::FlashImage() const {
    return m_flash;
}

bool SeibuSpiSound::PutFlashImage(const std::vector<uint8_t> &image) {
    if (image.size() != m_flash.size()) {
        return false;
    }
    m_flash = image;
    flashReady = true;
    return true;
}

void SeibuSpiSound::Reset() {
    std::fill(std::begin(m_ram), std::end(m_ram), 0);
    std::fill(m_rom.begin(), m_rom.end(), 0);
    z80.codeDiffers = Z80CodeDiffers(m_rom.data());
    m_fifo[0] = Fifo();
    m_fifo[1] = Fifo();
    m_chips[0] = Flash();
    m_chips[1] = Flash();
    m_transferPos = 0;
    m_bank = 0;
    m_running = false;
    m_cycles386 = 0;
    m_irq = false;
    z80.Reset();
    // (Z80::Reset leaves the alternate set and the index registers as they were: a board started again must start as new)
    std::fill(std::begin(z80.r2), std::end(z80.r2), 0);
    z80.f2 = 0;
    z80.ix = z80.iy = 0;
    z80.cycles = 0;
    chip.Reset();
    out.clear();
    toZ80 = fromZ80 = chipWrites = 0;
}

void SeibuSpiSound::RunTo(uint64_t cpuCycles) {
    m_cycles386 = cpuCycles;
    const uint64_t target = static_cast<uint64_t>(static_cast<unsigned __int128>(cpuCycles) * kZ80Hz / kCpuHz);
    if (!m_running) {
        z80.cycles = target; // (held in reset: no time is owed)
        chip.RunTo(target, kZ80Hz);
        return;
    }
    while (z80.cycles < target) {
        z80.Run(std::min(target, z80.cycles + kStep), z80Mode);
        chip.RunTo(z80.cycles, kZ80Hz);
    }
}

// ---- the 386's side ----

uint8_t SeibuSpiSound::MainRead(uint32_t address) {
    switch (address) {
    case 0x680: // the Z80's data
        return m_fifo[1].Pop();
    case 0x684: // d0: the 386's FIFO is not full, d1: the Z80's is not empty
        return static_cast<uint8_t>(m_fifo[0].NotFull() | (m_fifo[1].NotEmpty() << 1));
    default:
        return 0;
    }
}

void SeibuSpiSound::MainWrite(uint32_t address, uint8_t value) {
    switch (address) {
    case 0x680:
        m_fifo[0].Push(value);
        toZ80++;
        break;
    case 0x688: // the Z80's program, a byte at a time
        if (m_transferPos < m_rom.size()) {
            if (m_transferPos < 0x2000) { // (what is translated: the banks are seen from 8000 on)
                Z80CodeWritten(z80, static_cast<uint16_t>(m_transferPos), m_rom[m_transferPos], value);
            }
            m_rom[m_transferPos++] = value;
        }
        break;
    case 0x68C: { // d0: the Z80's reset lifted
        m_transferPos = 0;
        const bool run = (value & 1) != 0;
        if (run && !m_running) {
            z80.Reset();
            z80.cycles = static_cast<uint64_t>(static_cast<unsigned __int128>(m_cycles386) * kZ80Hz / kCpuHz);
            m_bank = 0;
            z80.SetInterruptLine(m_irq);
        }
        m_running = run;
        break;
    }
    default:
        break;
    }
}

// ---- the Z80's side ----

uint8_t SeibuSpiSound::Read(uint16_t address) {
    if (address < 0x2000) {
        return m_rom[address];
    }
    if (address < 0x4000) {
        return m_ram[address - 0x2000];
    }
    if (address >= 0x8000) {
        return m_rom[(static_cast<size_t>(m_bank) << 15) + (address - 0x8000)];
    }
    switch (address) {
    case 0x4008:
        return m_fifo[0].Pop();
    case 0x4009: // d0: the 386's FIFO is not full, d1: this side's is not empty
        return static_cast<uint8_t>(m_fifo[1].NotFull() | (m_fifo[0].NotEmpty() << 1));
    case 0x400A:
        return jumper;
    case 0x4013:
        return static_cast<uint8_t>(~coins);
    default:
        break;
    }
    if (address >= 0x6000 && address < 0x6010) {
        chip.RunTo(z80.cycles, kZ80Hz);
        return chip.Read(address & 15);
    }
    return 0;
}

void SeibuSpiSound::Write(uint16_t address, uint8_t value) {
    if (address >= 0x2000 && address < 0x4000) {
        m_ram[address - 0x2000] = value;
        return;
    }
    switch (address) {
    case 0x4008:
        m_fifo[1].Push(value);
        fromZ80++;
        return;
    case 0x401B:
        m_bank = value & 7;
        return;
    default:
        break;
    }
    if (address >= 0x6000 && address < 0x6010) {
        chip.RunTo(z80.cycles, kZ80Hz);
        chip.Write(address & 15, value);
        chipWrites++;
    }
}

// ---- the flash memories (Intel E28F008SA: 1 MB, in 64 KB blocks) ----

uint8_t SeibuSpiSound::FlashRead(uint32_t address) {
    Flash &f = m_chips[(address >> 20) & 1];
    switch (f.mode) {
    case Flash::Id:
        return (address & 1) ? 0xA2 : 0x89;
    case Flash::Status:
    case Flash::Program:
    case Flash::EraseSetup:
        return f.status;
    default:
        return m_flash[address];
    }
}

void SeibuSpiSound::FlashWrite(uint32_t address, uint8_t value) {
    flashWrites++;
    Flash &f = m_chips[(address >> 20) & 1];
    switch (f.mode) {
    case Flash::Program:
        m_flash[address] &= value;
        f.mode = Flash::Status;
        return;
    case Flash::EraseSetup:
        if (value == 0xD0) {
            std::fill_n(m_flash.begin() + (address & ~0xFFFFu), 0x10000, 0xFF);
            f.mode = Flash::Status;
        } else {
            f.status |= 0x30; // (a bad command sequence)
            f.mode = Flash::Status;
        }
        return;
    default:
        break;
    }
    switch (value) {
    case 0xFF:
        f.mode = Flash::Array;
        break;
    case 0x90:
        f.mode = Flash::Id;
        break;
    case 0x70:
        f.mode = Flash::Status;
        break;
    case 0x50:
        f.status = 0x80;
        break;
    case 0x40:
    case 0x10:
        f.mode = Flash::Program;
        break;
    case 0x20:
        f.mode = Flash::EraseSetup;
        break;
    default:
        break;
    }
}

void SeibuSpiSound::Serialize(Archive &ar) {
    ar.Mark(0x53505353);
    z80.Serialize(ar);
    chip.Serialize(ar);
    ar.Pod(m_fifo);
    ar.Pod(m_ram);
    ar.Vec(m_rom);
    ar.Pod(m_chips);
    ar.Pod(m_transferPos);
    ar.Pod(m_bank);
    ar.Pod(m_running);
    ar.Pod(m_cycles386);
    ar.Pod(m_irq);
    ar.Pod(coins);
    if (!ar.Saving()) {
        z80.codeDiffers = Z80CodeDiffers(m_rom.data());
    }
}

} // namespace spelunk
