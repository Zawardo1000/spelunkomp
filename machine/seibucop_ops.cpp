// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Seibu's COP, as Raiden II uses it (seibucop.h). The program gives it up to seven addresses (registers 0 to 6), then a
// command: the thing at register 0 moved by its speed, aimed at the one at register 1, its speed made from its angle, its
// box tested against another's. It also copies memory (the layers and the colours to the picture, a fade on the way), sorts,
// makes a number's digits and random numbers, and puts a thing's sprite in the list if it is on the screen.
//
// A thing in RAM, as the commands read it:
//   00  flags                              1E, 22  its place on the screen, moved with it
//   04, 08  its place (16.16)              34      its angle (256 to the turn)
//   10, 14  its speed (16.16)              36      how fast it goes
//   28, 2C  what its speed grows by        38      a distance, or a time
//
// What each command does is as MAME's seibucop.cpp, seibucop_cmd.ipp and seibucop_dma.ipp have it (Olivier Galibert, Angelo
// Salese, David Haywood, Tomasz Slanina; LGPL-2.1-or-later): THIRD_PARTY_NOTICES.md. The program also gives the COP a table
// of what each command is made of; it is kept in no use here, as there. The arithmetic is done in whole numbers where a
// machine's own could differ in the last place, as two players online must have the same. How long the COP takes is not known:
// here it takes no time (docs/SEIBUCOP.md).
#include "seibucop.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace spelunk {

namespace {
    constexpr double kPi = 3.14159265358979323846;

    // Tangents of 1/256 to 63/256 of a turn, in 16,777,216ths
    struct Tangents {
        uint64_t of[64];
        Tangents() {
            for (int n = 0; n < 64; n++) {
                of[n] = static_cast<uint64_t>(std::llround(std::tan(n * kPi / 128) * 16777216.0));
            }
        }
    };
    // The angle whose tangent is a / b, whole 256ths of a turn towards 0 from -63 to 63 (b: not 0)
    int ArcTangent(int32_t a, int32_t b) {
        static const Tangents tangents;
        const uint64_t up = static_cast<uint64_t>(std::llabs(static_cast<long long>(a))) << 24;
        const uint64_t across = static_cast<uint64_t>(std::llabs(static_cast<long long>(b)));
        int low = 0, high = 64; // (of[low] * across <= up < of[high] * across)
        while (high - low > 1) {
            const int middle = (low + high) / 2;
            (tangents.of[middle] * across <= up ? low : high) = middle;
        }
        return (a < 0) != (b < 0) ? -low : low;
    }
    uint16_t Distance(int32_t a, int32_t b) {
        const double squares = static_cast<double>(static_cast<int64_t>(a) * a + static_cast<int64_t>(b) * b);
        return static_cast<uint16_t>(static_cast<uint32_t>(std::sqrt(squares)));
    }
    // A colour's part of five bits at so many 31sts
    unsigned Part(unsigned part, unsigned of31) {
        return (of31 * (part << 5 | part) + 0x210) >> 10;
    }
} // namespace

// --- the commands ---

void SeibuCop::Command(unsigned slot, uint16_t command) {
    const uint32_t thing = CopRegister(0), other = CopRegister(1);
    const uint32_t axis = slot * 4;
    m_cop.status &= 0x7FFF;
    switch (command) {
    case 0x0205: { // its place moved by its speed
        const uint32_t was = Long(thing + 0x04 + axis), now = was + Long(thing + 0x10 + axis);
        PutLong(thing + 0x04 + axis, now);
        Write16(thing + 0x1E + axis, static_cast<uint16_t>(Read16(thing + 0x1E + axis) + (now >> 16) - (was >> 16)));
        break;
    }
    case 0x0904: // its speed changed
        PutLong(thing + 0x10 + axis, Long(thing + 0x10 + axis) - Long(thing + 0x28 + axis));
        break;
    case 0x0905: PutLong(thing + 0x10 + axis, Long(thing + 0x10 + axis) + Long(thing + 0x28 + axis)); break;
    case 0x130E:
    case 0x138E:
    case 0x330E:
    case 0x338E: Aim(thing, other, command & 0x80); break;
    case 0x2208:
    case 0x2288: { // the angle it goes at
        const int32_t up = Read16(thing + 0x12), across = Read16(thing + 0x16);
        if (across) {
            m_cop.angle = static_cast<uint16_t>(ArcTangent(up, across));
        } else {
            m_cop.status |= 0x8000;
            m_cop.angle = 0;
        }
        if (command & 0x80) {
            Write8(thing + 0x34, static_cast<uint8_t>(m_cop.angle));
        }
        break;
    }
    case 0x2A05: { // moved as the other has moved
        const uint16_t by = Read16(other + 0x1E + axis);
        Write16(thing + 0x06 + axis, static_cast<uint16_t>(Read16(thing + 0x06 + axis) + by));
        Write16(thing + 0x1E + axis, static_cast<uint16_t>(Read16(thing + 0x1E + axis) + by));
        break;
    }
    case 0x39B0:
    case 0x3B30:
    case 0x3BB0: { // how far it is from the other
        const int32_t up = static_cast<int32_t>(Long(other + 4) - Long(thing + 4)) >> 16;
        const int32_t across = static_cast<int32_t>(Long(other + 8) - Long(thing + 8)) >> 16;
        m_cop.distance = Distance(up, across);
        if (command & 0x80) {
            Write16(thing + (command & 0x200 ? 0x3A : 0x38), m_cop.distance);
        }
        break;
    }
    case 0x42C2:   // the time it takes to go there, from its speed
    case 0x4AA0: { // the speed, from the time
        const bool time = command == 0x42C2;
        uint32_t by = Read16(thing + (time ? 0x36 : 0x38));
        if (!by && time) {
            m_cop.status |= 0x8000;
            Write16(thing + 0x38, 0);
            break;
        }
        by = by ? by : 1;
        m_cop.status = 7;
        Write16(thing + (time ? 0x38 : 0x36), static_cast<uint16_t>((static_cast<uint32_t>(m_cop.distance) << (5 - (Word(0x444) & 3))) / by));
        break;
    }
    case 0x5205:
    case 0x5A05: PutLong(other, Long(thing)); break;
    case 0x6200: Turn(thing); break;
    case 0x7E05: Write8(0x470, Read8(CopRegister(4))); break; // (Raiden DX)
    case 0x8100:   // its speed from its angle: up and down (a sine)
    case 0x8900: { // and across (a cosine)
        const unsigned angle = Read16(thing + 0x34) & 0xFF;
        double most = 2048.0 * (Read16(thing + 0x36) & 0xFF);
        const bool sine = command == 0x8100;
        if (angle == (sine ? 0xC0u : 0x80u)) {
            most *= 2; // (as the chip does: twice as fast in this one direction)
        }
        const double at = angle * kPi / 128;
        const int32_t speed = static_cast<int32_t>(most * (sine ? std::sin(at) : std::cos(at)));
        PutLong(thing + (sine ? 0x10 : 0x14), static_cast<uint32_t>(speed) << (Word(0x444) & 3));
        break;
    }
    case 0xA100:
    case 0xA180: TakePlace(0, thing, command & 0x80); break;
    case 0xA900:
    case 0xA980: TakePlace(1, other, command & 0x80); break;
    case 0xB100: TakeBox(0, CopRegister(2), true); break;
    case 0xB900: TakeBox(1, CopRegister(3), true); break;
    case 0xF205: PutLong(CopRegister(2), Long(thing + 4)); break;
    default: unknownCommands++; break;
    }
}

// The angle from one thing to another
void SeibuCop::Aim(uint32_t from, uint32_t to, bool put) {
    const int32_t up = static_cast<int32_t>(Long(to + 4) - Long(from + 4));
    const int32_t across = static_cast<int32_t>(Long(to + 8) - Long(from + 8));
    m_cop.status = 7;
    if (across) {
        m_cop.angle = static_cast<uint16_t>((ArcTangent(up, across) + (across < 0 ? 0x80 : 0)) & 0xFF);
    } else {
        m_cop.status |= 0x8000;
        m_cop.angle = 0;
    }
    if (put) {
        Write8(from + 0x34, static_cast<uint8_t>(m_cop.angle));
    }
}

// A thing turned towards an angle, by no more than a step; a flag when it is there
void SeibuCop::Turn(uint32_t thing) {
    const int wanted = Word(0x41C) & 0xFF, step = Word(0x41E) & 0xFF;
    int angle = Read8(thing + 0x34);
    uint16_t flags = Read16(thing) & 0xFFFB;
    const int away = static_cast<int8_t>(static_cast<uint8_t>(angle - wanted));
    if (std::abs(away) <= step) {
        angle = wanted;
        flags |= 4;
    } else {
        angle += away < 0 ? step : -step;
    }
    Write16(thing, flags);
    Write8(thing + 0x34, static_cast<uint8_t>(angle));
}

// --- the hit test: two places, then two boxes about them ---

void SeibuCop::TakePlace(int which, uint32_t thing, bool turns) {
    Cop::Thing &t = m_cop.things[which];
    t.turned = turns ? Read16(thing + 2) : 0;
    for (uint32_t axis = 0; axis < 3; axis++) {
        t.place[axis] = static_cast<int16_t>(Read16(thing + 6 + axis * 4));
    }
}

void SeibuCop::TakeBox(int which, uint32_t box, bool threeAxes) {
    // (at `box`, the box's own place: an offset, signed, and a length for each axis)
    uint32_t at = Read16(box) | static_cast<uint32_t>(Word(0x436)) << 16;
    const int axes = threeAxes ? 3 : 2;
    unsigned miss = threeAxes ? 7 : 3;
    Cop::Thing &t = m_cop.things[which];
    const Cop::Thing &a = m_cop.things[0], &b = m_cop.things[1];
    for (int axis = 0; axis < axes; axis++) {
        const int from = static_cast<int8_t>(Read8(at++)), length = Read8(at++);
        if (t.turned >> axis & 1) {
            t.high[axis] = static_cast<int16_t>(t.place[axis] - from);
            t.low[axis] = static_cast<int16_t>(t.high[axis] - length);
        } else {
            t.low[axis] = static_cast<int16_t>(t.place[axis] + from);
            t.high[axis] = static_cast<int16_t>(t.low[axis] + length);
        }
        if (a.high[axis] > b.low[axis] && a.low[axis] < b.high[axis]) {
            miss &= ~(1u << axis);
        }
        m_cop.apart[axis] = static_cast<uint16_t>(a.place[axis] - b.place[axis]);
    }
    m_cop.miss = static_cast<uint16_t>(miss);
}

// --- memory ---

void SeibuCop::Copy() {
    const unsigned mode = Word(0x47E) & 0x1FF;
    const uint32_t from = static_cast<uint32_t>(m_cop.dmaSource[mode]) << 6, to = static_cast<uint32_t>(m_cop.dmaTo[mode]) << 6;
    switch (mode) {
    case 0x14: { // the layers
        // (the game gives CFC0, a line of the copy before them, with a size and a place to match)
        const uint32_t start = from == 0xCFC0 ? kLayers : from;
        for (uint32_t i = 0; i < m_layers.size(); i++) {
            m_layers[i] = ram[(start + i) & 0x1FFFF];
        }
        break;
    }
    case 0x15: // the colours
        for (uint32_t i = 0; i < m_colours.size(); i++) {
            m_colours[i] = ram[(from + i) & 0x1FFFF];
        }
        break;
    case 0x80:
    case 0x81:
    case 0x82:
    case 0x83:
    case 0x84:
    case 0x85:
    case 0x86:
    case 0x87: Fade(); break;
    case 0x09:
    case 0x0E: {
        const uint32_t end = (static_cast<uint32_t>(m_cop.dmaSize[mode]) << 5) + 0x20;
        for (uint32_t i = 0; to + i < end; i += 2) {
            Write16(to + i, Read16(from + i));
        }
        break;
    }
    case 0x118:
    case 0x119:
    case 0x11A:
    case 0x11B:
    case 0x11C:
    case 0x11D:
    case 0x11E:
    case 0x11F: // filled with a long
        if (!to) {
            const uint32_t value = static_cast<uint32_t>(Word(0x42A)) << 16 | Word(0x428);
            for (uint32_t i = 0; i < (m_cop.dmaSize[mode] + 1u) << 5; i += 4) {
                PutLong(from + i, value);
            }
        }
        break;
    default: unknownCommands++; break;
    }
}

// Colours copied part of the way to others (`Word(0x476)` KB on), in 31sts
void SeibuCop::Fade() {
    const unsigned mode = Word(0x47E) & 0x1FF, far = Word(0x45A) & 0x1F;
    const uint32_t from = static_cast<uint32_t>(m_cop.dmaSource[mode]) << 6, to = static_cast<uint32_t>(m_cop.dmaTo[mode]) << 6;
    const uint32_t end = (static_cast<uint32_t>(m_cop.dmaSize[mode]) << 5) + 0x20, aim = Word(0x476) * 0x400u;
    for (uint32_t i = 0; to + i < end; i += 2) {
        uint16_t colour = Read16(from + i);
        if (Word(0x45C) == 5 && !(colour & 0x8000)) {
            const uint16_t other = Read16(from + aim + i);
            unsigned mixed = 0;
            for (unsigned shift = 0; shift < 15; shift += 5) {
                mixed |= ((Part(colour >> shift & 31, far ^ 31) + Part(other >> shift & 31, far)) & 31) << shift;
            }
            colour = static_cast<uint16_t>(mixed);
        }
        Write16(to + i, colour);
    }
}

// A list of things' offsets put in the order of a long in each
void SeibuCop::Sort(unsigned count) {
    const uint32_t things = static_cast<uint32_t>(Word(0x450)) << 16 | Word(0x452);
    const uint32_t list = static_cast<uint32_t>(Word(0x454)) << 16 | Word(0x456);
    struct Entry {
        int32_t key;
        uint16_t thing;
    };
    std::vector<Entry> entries(count);
    for (unsigned n = 0; n < count; n++) {
        entries[n].thing = Read16(list + 2 * n);
        entries[n].key = static_cast<int32_t>(Long(things + entries[n].thing));
    }
    if (Word(0x458) == 1) {
        std::stable_sort(entries.begin(), entries.end(), [](const Entry &a, const Entry &b) { return a.key < b.key; });
    } else if (Word(0x458) == 2) {
        std::stable_sort(entries.begin(), entries.end(), [](const Entry &a, const Entry &b) { return a.key > b.key; });
    }
    for (unsigned n = 0; n < count; n++) {
        Write16(list + 2 * n, entries[n].thing);
    }
}

// A thing's sprite put in the list, if any of it is on the screen (its flags' lowest bit then set)
void SeibuCop::PutSprite(uint32_t thing) {
    const int x = static_cast<int16_t>(Read16(thing + 0x0A) - Word(0x6D8)), y = static_cast<int16_t>(Read16(thing + 0x06) - Word(0x6DA));
    const uint32_t words = thing + Word(0x6C0);
    const uint16_t first = Read16(words), second = Read16(words + 2);
    const int width = ((first >> 8 & 7) + 1) * 16, height = ((first >> 12 & 7) + 1) * 16;
    const int left = x - width / 2, top = y - height / 2;
    const bool on = left > -width && left < Word(0x6DC) + width && top > -height && top < 256 + height;
    Write16(thing, static_cast<uint16_t>((Read16(thing) & 0xFFFE) | on));
    if (on) {
        const uint32_t to = m_cop.spriteTo;
        Write16(to, first);
        Write16(to + 2, second);
        Write16(to + 4, static_cast<uint16_t>(left));
        Write16(to + 6, static_cast<uint16_t>(top));
        m_cop.spriteTo = static_cast<uint16_t>(to + 8);
    }
}

// A number's digits as letters, the lowest first; spaces after its last (but a 0 has one)
uint8_t SeibuCop::Digit(unsigned which) const {
    uint32_t value = static_cast<uint32_t>(Word(0x422)) << 16 | Word(0x420);
    for (unsigned n = 0; n < which; n++) {
        value /= 10;
    }
    return which == 9 ? 0 : value || !which ? static_cast<uint8_t>(0x30 + value % 10) : Word(0x424) == 3 ? 0x30 : 0x20;
}

} // namespace spelunk
