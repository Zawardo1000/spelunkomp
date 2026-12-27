// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The sound side of Seibu's SPI board (machine/seibuspi.h): a Z80 at 7.15909 MHz whose program (256 KB, its first 8 KB at
// 0, the rest seen 32 KB at a time at 0x8000) the 386 writes into it a byte at a time and then lets go of its reset; two
// 512-byte FIFOs between the two CPUs (the 386 sends commands, the Z80 sends back its state and the coins); two 1 MB
// flash memories holding the samples (the game writes them, through the chip's memory port, when the board's jumper
// says the game has changed); and the Yamaha YMF271 (machine/ymf271.h), whose interrupt is the Z80's.
//
// Everything is timed in the 386's cycles: the board calls RunTo with them, and every access of the 386 to this side
// is made after it. The Z80 is run in short steps, and the chip brought up to its time after each.
//
// The maps are MAME's seibuspi.cpp's (BSD-3-Clause; see THIRD_PARTY_NOTICES.md): the Z80's at spi_soundmap, the
// flash chips' commands as Intel's E28F008SA has them.
#pragma once

#include "ymf271.h"
#include "z80.h"

#include <cstdint>
#include <vector>

namespace spelunk {

class Archive;

class SeibuSpiSound : public Z80Bus {
public:
    SeibuSpiSound();

    Z80 z80;
    Ymf271 chip;
    // The sound made since the board last took it: stereo, interleaved, at 44,100 Hz
    std::vector<int16_t> out;
    // Run-ahead: everything runs as ever, but no samples are kept
    bool held = false;

    // The set's flash 0 as it comes (the first bytes say the region), else all ones
    void LoadFlash0(const std::vector<uint8_t> &data);
    std::vector<uint8_t> FlashImage() const;
    bool PutFlashImage(const std::vector<uint8_t> &image);
    void SetFlashRegion(uint8_t region) {
        m_flash[0] = region;
    }
    uint64_t flashWrites = 0;

    void Reset();
    // Brings the Z80 and the chip up to the 386's time (cycles of its 25 MHz since reset)
    void RunTo(uint64_t cpuCycles);

    // The 386's side: the FIFOs and the Z80's reset (the byte at 0x680, 0x684, 0x688 and 0x68c)
    uint8_t MainRead(uint32_t address);
    void MainWrite(uint32_t address, uint8_t value);

    // The coin inputs, held (bit 0 coin 1, bit 1 coin 2)
    uint8_t coins = 0;
    // JP1 of the board (the Z80 reads it at 0x400a): 3 "update", 0 normal
    uint8_t jumper = 0; // (JP1 as the Z80 reads it: 0 normal, 3 the update that writes the flash)
    // The flash holds the samples (an image put in, or the update run): a board without runs the update first
    bool flashReady = false;
    bool Running() const {
        return m_running;
    }

    void Serialize(Archive &ar);
    template <typename Mix>
    void Hash(Mix &&mix) const {
        mix(&z80.pc, sizeof z80.pc);
        mix(z80.r, sizeof z80.r);
        mix(&z80.sp, sizeof z80.sp);
        mix(m_ram, sizeof m_ram);
        mix(&m_fifo[0].count, sizeof m_fifo[0].count);
        mix(&m_fifo[1].count, sizeof m_fifo[1].count);
        mix(&z80.cycles, sizeof z80.cycles);
    }

    // How the Z80 is run: its translated code (tools/translatei386.sh) or the interpreter
    Z80::Mode z80Mode = Z80::Mode::Native;
    // The Z80's program as the 386 has sent it (the 8 KB that are always there first)
    const std::vector<uint8_t> &Program() const {
        return m_rom;
    }

    // For the tools: traffic counts
    uint64_t toZ80 = 0, fromZ80 = 0, chipWrites = 0;

    // Z80Bus
    uint8_t Read(uint16_t address) override;
    void Write(uint16_t address, uint8_t value) override;

private:
    struct Fifo {
        uint8_t data[512] = {};
        uint16_t head = 0, tail = 0, count = 0;
        uint16_t pad = 0;
        void Push(uint8_t v) {
            if (count < 512) {
                data[tail] = v;
                tail = (tail + 1) & 511;
                count++;
            }
        }
        uint8_t Pop() {
            if (!count) {
                return 0;
            }
            const uint8_t v = data[head];
            head = (head + 1) & 511;
            count--;
            return v;
        }
        // The pins are active low as the chip's are: 1 for "not full" and "not empty"
        uint8_t NotFull() const {
            return count < 512;
        }
        uint8_t NotEmpty() const {
            return count > 0;
        }
    };
    struct Flash {
        enum Mode : uint8_t { Array, Id, Status, Program, EraseSetup };
        uint8_t mode = Array, status = 0x80;
        uint8_t pad[6] = {};
    };
    uint8_t FlashRead(uint32_t address);
    void FlashWrite(uint32_t address, uint8_t value);

    Fifo m_fifo[2]; // 0: 386 to Z80, 1: Z80 to 386
    uint8_t m_ram[0x2000] = {};
    std::vector<uint8_t> m_rom;   // 256 KB
    std::vector<uint8_t> m_flash; // 2 MB
    Flash m_chips[2];
    uint32_t m_transferPos = 0;
    uint8_t m_bank = 0;
    bool m_running = false;
    uint64_t m_cycles386 = 0;
    bool m_irq = false;
};

} // namespace spelunk
