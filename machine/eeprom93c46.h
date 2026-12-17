// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp; from cps2recomp: https://github.com/tmcleroy/cps2recomp
//
// A 93C46 serial EEPROM, 64 words of 16 bits (or wired as 128 bytes: eightBit), a board's settings memory,
// or the 93C66 that is four times its size (c66: 256 words, or 512 bytes; Battle Bakraid's),
// which the game talks to one bit at a time over three lines (select, clock, data in)
// and one back (data out).
#pragma once

#include <cstddef>
#include <cstdint>

namespace spelunk {

class Archive;

class Eeprom93c46 {
public:
    uint16_t words[256];  // (with eightBit, byte n is the nth byte of this as it is in memory; a 93C46 uses 64)
    bool changed = false; // (something was written since this was last cleared)
    bool eightBit = false; // (set by the machine for its board: not part of a save state)
    bool c66 = false;      // (the same: a 93C66)
    // The words in use, in bytes (what a save state and a state hash hold)
    size_t Size() const {
        return c66 ? 512 : 128;
    }

    Eeprom93c46();
    void SetLines(bool select, bool clock, bool dataIn);
    bool DataOut() const {
        return m_out;
    }
    void Serialize(Archive &ar);

private:
    int Bits() const {
        return eightBit ? 8 : 16;
    }
    int AddressBits() const {
        return (eightBit ? 7 : 6) + (c66 ? 2 : 0);
    }
    int AddressMask() const {
        return (1 << AddressBits()) - 1;
    }
    uint32_t Get(int at) const;
    void Set(int at, uint32_t value);
    bool m_select = false, m_clock = false;
    bool m_out = true;
    bool m_writable = false;
    bool m_started = false;   // the start bit has come
    uint32_t m_shift = 0;     // bits received since the start bit
    int m_count = 0;
    int m_reading = -1;       // bits left to send, or -1
    uint32_t m_sending = 0;
    int m_address = 0;
    int m_writing = 0; // 0: no; 1: one word; 2: every word
};

} // namespace spelunk
