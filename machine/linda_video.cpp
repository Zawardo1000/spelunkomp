// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Face's LINDA board's picture (linda.h): the two 038s' layers and the FX1037's sprites, as MAME's tmap038.cpp and
// mcatadv.cpp have them (BSD-3-Clause; Luca Elia, Paul Priest, David Haywood).
#include "linda.h"

#include <algorithm>

namespace spelunk {

namespace {
    constexpr uint16_t kBackdrop = 0x3F0;
    constexpr uint8_t kSpriteHere = 0x10;

    // (5 bits each: green on top, then red, then blue)
    uint32_t Colour(uint16_t c) {
        auto wide = [](uint32_t v) { return v << 3 | v >> 2; };
        return 0xFF000000u | wide(c & 31) << 16 | wide(c >> 10 & 31) << 8 | wide(c >> 5 & 31);
    }
} // namespace

// The half of the RAM the game has said is the list
void Linda::TakeSprites(std::vector<uint16_t> &into) const {
    std::memcpy(into.data(), &m_sprites[m_view[2] == 1 ? kListWords : 0], kListWords * 2);
}

// The tiles of a layer that have the priority `number` / 8: 16 x 16, 32 across and 32 down, each two words (its
// priority and colours, and its number)
template <bool kSplit>
void Linda::DrawLayer(int layer, int number) {
    const uint16_t *scroll = m_scroll[layer];
    if (scroll[2] & 0x10) {
        return; // (off)
    }
    const unsigned rank = static_cast<unsigned>(number) >> 3;
    const bool flipX = !(scroll[0] & 0x8000), flipY = !(scroll[1] & 0x8000);
    const uint16_t *map = m_layers[layer].data(), *lines = map + 0x800;
    const uint8_t *pixels = tiles[layer].data();
    const uint32_t bank = (scroll[2] & 0xF) * 0x40u, last = static_cast<uint32_t>(tiles[layer].size()) - 1;
    for (int y = 0; y < kHeight; y++) {
        int across = (scroll[0] & 0x1FF) - 0x194, up = (scroll[1] & 0x1FF) - 0x1DF;
        if (scroll[1] & 0x4000) { // (each line says which of the map's it shows)
            up = lines[((y + up) & 0x1FF) * 2 + 1] - y;
        }
        if (scroll[0] & 0x4000) { // (each line of the map's has a scroll of its own)
            across += lines[((y + up) & 0x1FF) * 2];
        }
        across -= flipX ? 0x19 : 0;
        up -= flipY ? 0x141 : 0;
        const int row = ((flipY ? kHeight - 1 - y : y) + up) & 0x1FF;
        for (int x = 0; x < kWidth;) {
            const int column = ((flipX ? kWidth - 1 - x : x) + across) & 0x1FF;
            const int run = std::min(kWidth - x, flipX ? (column & 15) + 1 : 16 - (column & 15));
            const uint16_t *tile = map + (row >> 4) * 64 + (column >> 4) * 2;
            if (tile[0] >> 14 == rank) {
                const uint32_t colour = ((tile[0] >> 8 & 0x3Fu) + bank) << 4;
                // (four of 8 x 8, across then down)
                const uint32_t from = (tile[1] * 4u + (row >> 3 & 1) * 2u) * 64u + (row & 7) * 8u;
                for (int n = 0; n < run; n++) {
                    const int in = (flipX ? column - n : column + n) & 15;
                    const uint8_t dot = pixels[std::min(from + (in >> 3) * 64u + (in & 7), last)];
                    if (dot) {
                        const size_t at = static_cast<size_t>(y) * kWidth + x + n;
                        m_dots[at] = static_cast<uint16_t>((colour + dot) & 0xFFF);
                        m_ranks[at] |= static_cast<uint8_t>(8 | rank);
                        if constexpr (kSplit) {
                            tap->Put(number, at, Colour(m_palette[m_dots[at]]));
                        }
                    }
                }
            }
            x += run;
        }
    }
}

// The sprites, the last of the list in front: the first drawn at a place keeps the others from it, even where a layer
// covers it (so a sprite is behind a layer of its own priority)
template <bool kSplit>
void Linda::DrawSprites(const std::vector<uint16_t> &list) {
    const int viewX = m_view[0] - 0x184, viewY = m_view[1] - 0x1F1;
    const uint32_t size = static_cast<uint32_t>(sprites.size());
    for (int n = static_cast<int>(kListWords) - 4; n >= 0; n -= 4) {
        const uint16_t *entry = &list[static_cast<size_t>(n)];
        const int width = (entry[2] >> 12) * 16, height = (entry[3] >> 12) * 16;
        if (!width || !height || entry[3] == entry[0]) { // (the second: the RAM as the game's test leaves it)
            continue;
        }
        auto place = [](uint16_t word) { return (word & 0x1FF) - (word & 0x200); };
        const int left = place(entry[2]) - viewX, top = place(entry[3]) - viewY;
        const uint8_t rank = static_cast<uint8_t>(8 | entry[0] >> 14);
        const uint16_t colour = static_cast<uint16_t>((entry[0] >> 8 & 0x3F) << 4);
        const bool flipX = entry[0] & 0x80, flipY = entry[0] & 0x40;
        for (int row = 0; row < height; row++) {
            const int y = top + (flipY ? height - 1 - row : row);
            if (y < 0 || y >= kHeight) {
                continue;
            }
            const uint32_t from = entry[1] * 256u + static_cast<uint32_t>(row * width);
            for (int column = 0; column < width; column++) {
                const int x = left + (flipX ? width - 1 - column : column);
                const uint32_t dotAt = from + static_cast<uint32_t>(column);
                if (x < 0 || x >= kWidth || dotAt >= size) {
                    continue;
                }
                const size_t at = static_cast<size_t>(y) * kWidth + x;
                const uint8_t dot = sprites[dotAt];
                if (!dot || (m_ranks[at] & kSpriteHere)) {
                    continue;
                }
                if constexpr (kSplit) {
                    tap->Put((rank & 3) * 8, at, Colour(m_palette[colour + dot]));
                }
                if (m_ranks[at] < rank) {
                    m_dots[at] = static_cast<uint16_t>(colour + dot);
                }
                m_ranks[at] |= kSpriteHere;
            }
        }
    }
}

template <bool kSplit>
void Linda::Compose(const std::vector<uint16_t> &list) {
    if constexpr (kSplit) {
        tap->Begin(kWidth, kHeight);
        tap->backdrop = Colour(m_palette[kBackdrop]);
    }
    std::fill(m_dots.begin(), m_dots.end(), kBackdrop);
    std::fill(m_ranks.begin(), m_ranks.end(), uint8_t{0});
    for (int rank = 0; rank < 4; rank++) {
        DrawLayer<kSplit>(0, rank * 8 + 1);
        DrawLayer<kSplit>(1, rank * 8 + 2);
    }
    DrawSprites<kSplit>(list);
    for (size_t at = 0; at < m_dots.size(); at++) {
        m_picture[at] = Colour(m_palette[m_dots[at]]);
    }
}

template void Linda::Compose<true>(const std::vector<uint16_t> &);
template void Linda::Compose<false>(const std::vector<uint16_t> &);

void Linda::Redraw() {
    tap ? Compose<true>(m_taken) : Compose<false>(m_taken);
}

} // namespace spelunk
