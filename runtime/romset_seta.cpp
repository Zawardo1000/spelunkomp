// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// A Seta 68000 board's set (machine/seta.h): the program (a pair of ROMs: each word's high byte in the first, its low in the
// second), the sprites, the two layers' tiles, the X1-010's samples, and the board's switches as game.cfg sets them. Tiles of
// 4 bits a pixel are 16-bit words, a ROM a layer (`tiles`); of 6 bits, one 16-bit ROM and an 8-bit one beside it
// (`tiles_low`), half of each a layer's. How the pixels lie in them is as MAME's seta.cpp says.
#include "../machine/seta.h"
#include "romset.h"
#include "romset_source.h"

#include <algorithm>
#include <cstdlib>
#include <sstream>
#include <utility>

namespace spelunk {

using namespace romset;

bool LoadSet(const std::string &where, const GameConfig &config, Seta &board, std::string &error) {
    auto value = [&](const char *key) {
        const auto it = config.find(key);
        return it == config.end() ? std::string() : it->second;
    };
    const std::string set = value("rom_set");
    std::string missing, first;
    for (const std::string &place : Places(where, set, value("rom_parent"))) {
        Source source;
        if (!source.Open(place)) {
            continue;
        }
        source.OpenParents(place, where, value("rom_parent"));
        if (first.empty()) {
            first = missing;
        }
        missing.clear();
        auto files = [&](const char *key, std::vector<std::vector<uint8_t>> &into) {
            std::istringstream list(value(key));
            std::string one, name;
            uint32_t crc = 0;
            while (list >> one) {
                std::vector<uint8_t> data;
                if (!ParseFile(one, name, crc) || !source.FindAny(crc, data)) {
                    missing = name.empty() ? key : name;
                    return false;
                }
                into.push_back(std::move(data));
            }
            if (into.empty()) {
                missing = key;
            }
            return !into.empty();
        };
        auto joined = [&](const char *key, std::vector<uint8_t> &into) {
            std::vector<std::vector<uint8_t>> parts;
            if (!files(key, parts)) {
                return false;
            }
            into.clear();
            for (const auto &part : parts) {
                into.insert(into.end(), part.begin(), part.end());
            }
            return true;
        };
        std::vector<std::vector<uint8_t>> halves;
        if (!files("program", halves)) {
            continue;
        }
        bool pairs = halves.size() % 2 == 0;
        for (size_t n = 0; pairs && n < halves.size(); n += 2) {
            pairs = halves[n].size() == halves[n + 1].size();
        }
        if (!pairs) {
            missing = "program";
            continue;
        }
        board.program.clear();
        for (size_t n = 0; n < halves.size(); n += 2) {
            for (size_t i = 0; i < halves[n].size(); i++) {
                board.program.push_back(halves[n][i]);
                board.program.push_back(halves[n + 1][i]);
            }
        }
        if (board.program.size() > 0x100000) {
            missing = "program";
            continue;
        }
        std::vector<uint8_t> tiles, tilesLow, sprites;
        if (!joined("sprites", sprites) || !joined("tiles", tiles) || !joined("sound", board.sound.samples) ||
            (!value("tiles_low").empty() && !joined("tiles_low", tilesLow))) {
            continue;
        }
        if (!tilesLow.empty() && tilesLow.size() * 2 != tiles.size()) {
            missing = "tiles_low";
            continue;
        }
        // The tiles: four pixels in each two bytes (or three), their planes a nibble each from the lowest bit up; the
        // left four last. A tile's top eight lines, then its bottom eight
        const size_t half = tiles.size() / 4, group = tilesLow.empty() ? 2 : 3; // (words a layer)
        for (size_t layer = 0; layer < 2; layer++) {
            auto byteAt = [&](size_t at) -> uint8_t {
                const size_t word = layer * half + at / group, within = at % group;
                if (group == 3 && within == 0) {
                    return tilesLow[word];
                }
                return tiles[word * 2 + (group - 1 - within)]; // (the file has each word's low byte first)
            };
            const size_t bytes = 64 * group, count = half * group / bytes;
            std::vector<uint8_t> &out = board.tiles[layer];
            out.assign(count * 256, 0);
            for (size_t dot = 0; dot < out.size(); dot++) {
                const size_t x = dot & 15, y = dot >> 4 & 15;
                const size_t from = (dot >> 8) * bytes + (y >> 3) * 32 * group + (3 - (x >> 2)) * 8 * group + (y & 7) * group;
                for (size_t byte = 0; byte < group; byte++) {
                    const uint8_t bits = byteAt(from + byte);
                    out[dot] = static_cast<uint8_t>(out[dot] << 2 | (bits >> (7 - (x & 3)) & 1) << 1 | (bits >> (3 - (x & 3)) & 1));
                }
            }
        }
        // The sprites: two planes in each half of the ROMs, a byte each; the left eight pixels, then the right
        const size_t planes = sprites.size() / 2;
        if (value("board") == "madshark") { // (one ROM, with the halves the other way about)
            std::rotate(sprites.begin(), sprites.begin() + static_cast<std::ptrdiff_t>(planes), sprites.end());
        }
        board.sprites.assign(planes / 64 * 256, 0);
        for (size_t dot = 0; dot < board.sprites.size(); dot++) {
            const size_t x = dot & 15, y = dot >> 4 & 15;
            const size_t from = (dot >> 8) * 64 + (y >> 3) * 32 + (x >> 3) * 16 + (y & 7) * 2;
            const unsigned bit = 7 - (x & 7);
            board.sprites[dot] = static_cast<uint8_t>((sprites[planes + from + 1] >> bit & 1) << 3 | (sprites[planes + from] >> bit & 1) << 2 |
                                                      (sprites[from + 1] >> bit & 1) << 1 | (sprites[from] >> bit & 1));
        }
        const std::string map = value("board");
        if (map != "daioh" && map != "madshark") {
            error = "game.cfg: board = " + map + " is not one of Seta's that is known";
            return false;
        }
        board.map = map == "daioh" ? Seta::Map::Daioh : Seta::Map::MadShark;
        std::istringstream dips(value("dips"));
        dips >> std::hex;
        for (uint16_t &word : board.dips) {
            unsigned given = 0;
            if (dips >> given) {
                word = static_cast<uint16_t>(given);
            }
        }
        board.Reset();
        return true;
    }
    missing = first.empty() ? missing : first;
    error = missing.empty() ? "no " + set + " set in " + where : "the " + set + " set in " + where + " has no " + missing + " with the checksum expected" + ParentsNeeded(value("rom_parent"));
    return false;
}

} // namespace spelunk
