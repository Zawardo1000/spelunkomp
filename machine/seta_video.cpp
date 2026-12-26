// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The picture of Seta's 68000 boards (seta.h). What the layers' and the sprites' words mean, and where they stand, are as
// MAME's x1_012.cpp, x1_001.cpp and seta.cpp have them (BSD-3-Clause; Luca Elia, David Haywood), by way of Japhei's ports; when
// each is taken is Arcade-Seta_MiSTer's (ppriest; the facts only). The picture turned over (a switch of the board's) is
// not drawn: the game program turns its own.
#include "seta.h"

#include <algorithm>

namespace spelunk {

namespace {
    // xRRRRRGGGGGBBBBB
    uint32_t Colour(uint16_t c) {
        auto wide = [](uint32_t five) { return five << 3 | five >> 2; };
        return 0xFF000000u | wide(c & 31) << 16 | wide(c >> 5 & 31) << 8 | wide(c >> 10 & 31);
    }
    constexpr uint32_t kColours = 0x200; // the first of them in the palette's RAM (700400)
} // namespace

// --- when each is taken ---

void Seta::TakeLayers() {
    for (int n = 0; n < 2; n++) {
        // (bit 3 of the third register: the second of the layer's two maps)
        std::copy_n(&m_layers[n][m_scroll[n][2] & 8 ? 0x1000 : 0], 0x1000, m_taken.layers[n]);
    }
    std::memcpy(m_taken.scroll, m_scroll, sizeof m_scroll);
    m_taken.order = m_order;
}

// The list has two halves. A game that turns from one to the other itself says so that the half is whole: until it has,
// the chip goes on with the one before
void Seta::TakeSprites() {
    std::memcpy(m_taken.heights, m_heights, sizeof m_heights);
    std::memcpy(m_taken.control, m_spriteControl, sizeof m_spriteControl);
    if (m_turned || !m_ownTurn) {
        const unsigned control = m_spriteControl[1];
        std::copy_n(&m_sprites[(control ^ (~control << 1)) & 0x40 ? 0x1000 : 0], 0x800, m_taken.sprites);
    }
    m_turned = false;
}

// --- the layers ---

// 64 x 32 tiles of 16 x 16: 800 words of code (bit 14 turned left to right, 15 top to bottom), then 800 of colour
template <bool kSplit>
void Seta::DrawLayer(int layer, bool under, int number) {
    const std::vector<uint8_t> &shapes = tiles[layer];
    const uint32_t count = static_cast<uint32_t>(shapes.size() / 256);
    if (!count) {
        return;
    }
    const uint16_t *words = m_taken.layers[layer];
    const uint32_t base = layer ? 0x200 : 0x400;
    const int nudge = map == Map::Daioh ? 2 : 0; // (Daioh's layers stand two dots from the sprites' count)
    const uint32_t scrollX = m_taken.scroll[layer][0] + 0x10u + static_cast<uint32_t>(nudge);
    const uint32_t scrollY = m_taken.scroll[layer][1] - static_cast<uint32_t>(kTop);
    for (int y = 0; y < kHeight; y++) {
        const uint32_t v = (static_cast<uint32_t>(y + kTop) + scrollY) & 511;
        uint16_t *out = &m_dots[static_cast<size_t>(y) * kWidth];
        for (int x = 0; x < kWidth;) {
            const uint32_t h = (static_cast<uint32_t>(x) + scrollX) & 1023;
            const uint32_t at = (v >> 4) * 64 + (h >> 4);
            const uint16_t code = words[at];
            const uint32_t colour = (words[at + 0x800] & 0x1Fu) << 4;
            const uint8_t *row = &shapes[static_cast<size_t>((code & 0x3FFF) % count) * 256 + (code & 0x8000 ? 15 - (v & 15) : v & 15) * 16];
            for (uint32_t within = h & 15; within < 16 && x < kWidth; within++, x++) {
                const uint8_t dot = row[code & 0x4000 ? 15 - within : within];
                if (dot || under) {
                    out[x] = static_cast<uint16_t>(base + ((colour + dot) & 0x1FF)); // (of 6 bits: the top two added to the colour)
                    if constexpr (kSplit) {
                        tap->Put(number, static_cast<size_t>(y) * kWidth + x, Colour(m_palette[kColours + out[x]]));
                    }
                }
            }
        }
    }
}

// --- the X1-001 ---

template <bool kSplit>
void Seta::DrawTile(uint32_t code, uint16_t colour, bool flipX, bool flipY, int x, int y, int number) {
    const uint8_t *shape = &sprites[static_cast<size_t>(code) * 256 % sprites.size()];
    // (512 across and 256 down, going round)
    for (int row = 0; row < 16; row++) {
        const int into = ((y + row) & 255) - kTop;
        if (into < 0 || into >= kHeight) {
            continue;
        }
        const uint8_t *from = shape + (flipY ? 15 - row : row) * 16;
        uint16_t *out = &m_dots[static_cast<size_t>(into) * kWidth];
        for (int column = 0; column < 16; column++) {
            const int across = (x + column) & 511;
            const uint8_t dot = from[flipX ? 15 - column : column];
            if (dot && across < kWidth) {
                out[across] = static_cast<uint16_t>(colour << 4 | dot);
                if constexpr (kSplit) {
                    tap->Put(number, static_cast<size_t>(into) * kWidth + across, Colour(m_palette[kColours + out[across]]));
                }
            }
        }
    }
}

// The columns: up to 16 of them, 2 sprites across and 16 down, each with its own place
template <bool kSplit>
void Seta::DrawColumns(int number) {
    const uint8_t *control = m_taken.control;
    const int columns = (control[1] & 15) == 1 ? 16 : control[1] & 15;
    const int first = (control[0] & 1 ? 4 : 0) + (control[0] & 2 ? 8 : 0);
    const unsigned left = control[2] | control[3] << 8; // (each column's: 256 to the left)
    for (int n = 0; n < columns; n++) {
        const int placeX = m_taken.heights[0x200 + n * 16 + 4] - (left >> n & 1 ? 256 : 0);
        const int placeY = 1 - m_taken.heights[0x200 + n * 16];
        for (int i = 0; i < 32; i++) {
            const int at = ((n + first) & 15) * 32 + i;
            const uint16_t code = m_taken.sprites[0x400 + at];
            DrawTile<kSplit>(code & 0x3FFF, m_taken.sprites[0x600 + at] >> 11, code & 0x8000, code & 0x4000, placeX + (i & 1) * 16,
                             placeY + (i >> 1) * 16, number);
        }
    }
}

// The sprites, the first of the list in front
template <bool kSplit>
void Seta::DrawSprites(int number) {
    for (int i = 0x1FF; i >= 0; i--) {
        const uint16_t code = m_taken.sprites[i], place = m_taken.sprites[0x200 + i];
        const uint32_t bank = place >> 9 & 3;
        DrawTile<kSplit>((code & 0x3FFFu) + bank * 0x4000u, place >> 11, code & 0x8000, code & 0x4000, (place & 0xFF) - (place & 0x100),
                         256 - ((m_taken.heights[i] + 14) & 0xFF), number);
    }
}

// --- the picture ---

template <bool kSplit>
void Seta::Compose() {
    if constexpr (kSplit) {
        tap->Begin(kWidth, kHeight);
        tap->backdrop = 0;
    }
    std::fill(m_dots.begin(), m_dots.end(), uint16_t{0});
    // (bit 0: which layer is behind; bit 1: the sprites between them. A scene's numbers: its place from the back, times
    // four, and which it is)
    const int behind = m_taken.order & 1;
    int place = 0;
    auto layer = [&](int n, bool under) { DrawLayer<kSplit>(n, under, place++ * 4 + n); };
    auto objects = [&] {
        DrawColumns<kSplit>(place++ * 4 + 2);
        DrawSprites<kSplit>(place++ * 4 + 3);
    };
    layer(behind, true);
    if (m_taken.order & 2) {
        objects();
        layer(behind ^ 1, false);
    } else {
        layer(behind ^ 1, false);
        objects();
    }
}

// The picture's lines above `line` given the colours the palette holds now
void Seta::DrawLinesTo(int line) {
    line = std::min(line, static_cast<int>(kHeight));
    if (noPicture || line <= m_lines) {
        return;
    }
    for (size_t at = static_cast<size_t>(m_lines) * kWidth; at < static_cast<size_t>(line) * kWidth; at++) {
        m_picture[at] = Colour(m_palette[kColours + m_dots[at]]);
    }
    m_lines = line;
}

void Seta::Redraw() {
    tap ? Compose<true>() : Compose<false>();
    m_lines = 0;
    const bool none = noPicture;
    noPicture = false;
    DrawLinesTo(kHeight);
    noPicture = none;
}

} // namespace spelunk
