// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// A Seibu SPI set (machine/seibuspi.h), laid out as MAME's seibuspi.cpp does: the program from four EPROMs, a byte of
// each 32-bit word (ROM_LOAD32_BYTE); the text layer's three ROMs a byte of each 24 bits (ROM_LOAD24_BYTE); the layers' tiles
// in two halves, each a data ROM of 16-bit words and a plane ROM of bytes, 24 bits to the group (ROM_LOAD24_WORD and
// _BYTE); the sprites' three ROMs one after another; the cartridge's sound ROMs in the 386's map (a PCM ROM's words in
// the low halves of 32-bit words, its second half 4 MB on; a small ROM's bytes in the low bytes from 8 MB); and the
// board's first flash memory as it comes.
#include "../machine/seibuspi.h"
#include "romset.h"
#include "romset_source.h"

#include <cstring>
#include <sstream>
#include <utility>

namespace spelunk {

using namespace romset;

bool LoadSet(const std::string &where, const GameConfig &config, SeibuSpi &board, std::string &error) {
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
        auto files = [&](const char *key, size_t count, std::vector<std::vector<uint8_t>> &into) {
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
            if (into.size() != count) {
                missing = key;
                return false;
            }
            return true;
        };
        std::vector<std::vector<uint8_t>> prog, chars, tiles, sprites, pcm, pcm2, flash;
        if (!files("program", 4, prog) || !files("chars", 3, chars) || !files("tiles", 4, tiles) || !files("sprites", 3, sprites) ||
            !files("sound", 1, pcm) || !files("sound2", 1, pcm2) || !files("flash", 1, flash)) {
            continue;
        }
        std::fill(board.program.begin(), board.program.end(), 0);
        for (size_t f = 0; f < 4; f++) {
            for (size_t n = 0; n < prog[f].size() && n * 4 + f < board.program.size(); n++) {
                board.program[n * 4 + f] = prog[f][n];
            }
        }
        std::fill(board.chars.begin(), board.chars.end(), 0xFF);
        for (size_t f = 0; f < 3; f++) {
            for (size_t n = 0; n < chars[f].size() && n * 3 + f < board.chars.size(); n++) {
                board.chars[n * 3 + f] = chars[f][n];
            }
        }
        std::fill(board.tiles.begin(), board.tiles.end(), 0xFF);
        for (size_t half = 0; half < 2; half++) {
            const auto &words = tiles[half * 2], &planes = tiles[half * 2 + 1];
            const size_t at = half * 0x300000;
            for (size_t n = 0; n + 1 < words.size() && at + (n / 2) * 3 + 2 < board.tiles.size(); n += 2) {
                board.tiles[at + (n / 2) * 3 + 0] = words[n + 1];
                board.tiles[at + (n / 2) * 3 + 1] = words[n];
            }
            for (size_t n = 0; n < planes.size() && at + n * 3 + 2 < board.tiles.size(); n++) {
                board.tiles[at + n * 3 + 2] = planes[n];
            }
        }
        std::fill(board.sprites.begin(), board.sprites.end(), 0);
        for (size_t f = 0; f < 3; f++) {
            for (size_t n = 0; n < sprites[f].size() && f * 0x400000 + n < board.sprites.size(); n++) {
                board.sprites[f * 0x400000 + n] = sprites[f][n];
            }
        }
        std::fill(board.pcm.begin(), board.pcm.end(), 0);
        {
            const auto &d = pcm[0];
            const size_t half = d.size() / 2;
            for (size_t n = 0; n + 1 < half; n += 2) { // (the first half, then the second at 4 MB)
                const size_t w = n / 2;
                if (w * 4 + 1 < board.pcm.size()) {
                    board.pcm[w * 4] = d[n];
                    board.pcm[w * 4 + 1] = d[n + 1];
                }
                if (0x400000 + w * 4 + 1 < board.pcm.size()) {
                    board.pcm[0x400000 + w * 4] = d[half + n];
                    board.pcm[0x400000 + w * 4 + 1] = d[half + n + 1];
                }
            }
            for (size_t n = 0; n < pcm2[0].size() && 0x800000 + n * 4 < board.pcm.size(); n++) {
                board.pcm[0x800000 + n * 4] = pcm2[0][n];
            }
        }
        board.sound.LoadFlash0(flash[0]);
        board.Decode();
        board.Reset();
        return true;
    }
    missing = first.empty() ? missing : first;
    error = missing.empty() ? "no " + set + " set in " + where : "the " + set + " set in " + where + " has no " + missing + " with the checksum expected" + ParentsNeeded(value("rom_parent"));
    return false;
}

} // namespace spelunk
