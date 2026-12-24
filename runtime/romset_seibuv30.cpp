// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// A set of Seibu's two-V30 board (machine/seibuv30.h), laid out as MAME's raiden.cpp does: the main CPU's program from two
// pairs of ROMs, a byte of each word (`program`: 128 KB, then 256 KB), the sub CPU's from one pair (`program2`), the text's
// tiles from another (`chars`), the back and front layers' (`tiles`), the sprites', the Z80's program and the OKI's samples.
// The programs are scrambled in the ROMs (all of the sub CPU's, and the main one's second pair): each word has bits turned
// over by its place, then its bits moved about. The tables are MAME's (BSD-3-Clause), after Niclas Karlsson Mate, who
// worked the scrambling out.
#include "../machine/seibuv30.h"
#include "romset.h"
#include "romset_source.h"

#include <cstdlib>
#include <sstream>
#include <utility>

namespace spelunk {

using namespace romset;

namespace {
    using Bytes = std::vector<uint8_t>;

    void Unscramble(uint8_t *bytes, size_t size, const uint16_t *turned, unsigned turnedCount, const uint8_t (&from)[16]) {
        for (size_t i = 0; i + 1 < size; i += 2) {
            const unsigned was = (bytes[i] | bytes[i + 1] << 8) ^ turned[(i / 2) % turnedCount];
            unsigned now = 0;
            for (const uint8_t bit : from) { // (the top bit first)
                now = now << 1 | (was >> bit & 1);
            }
            bytes[i] = static_cast<uint8_t>(now);
            bytes[i + 1] = static_cast<uint8_t>(now >> 8);
        }
    }
    constexpr uint16_t kMainTurned[16] = {0x200E, 0x0006, 0x000A, 0x0002, 0x240E, 0x000E, 0x04C2, 0x00C2,
                                          0x008C, 0x0004, 0x0088, 0x0000, 0x048C, 0x000C, 0x04C0, 0x00C0};
    constexpr uint8_t kMainFrom[16] = {15, 14, 10, 12, 11, 13, 9, 8, 3, 2, 5, 4, 7, 1, 6, 0};
    constexpr uint16_t kSubTurned[8] = {0x0080, 0x0080, 0x0244, 0x0288, 0x0288, 0x0288, 0x1041, 0x1009};
    constexpr uint8_t kSubFrom[16] = {15, 14, 13, 9, 11, 10, 12, 8, 2, 0, 5, 4, 7, 3, 1, 6};

    // Four planes in each 16 bits, four dots of each: `size` lines of a tile's left eight dots, then (16 across) of its right
    void Decode(const Bytes &from, unsigned size, Bytes &to) {
        const size_t bytes = size * size / 2, count = from.size() / bytes;
        to.assign(count * size * size, 15);
        for (size_t tile = 0; tile < count; tile++) {
            for (unsigned y = 0; y < size; y++) {
                for (unsigned x = 0; x < size; x++) {
                    const uint8_t *at = &from[tile * bytes + (x / 8) * 64 + y * 4 + (x / 4 % 2) * 2];
                    const unsigned bit = 7 - x % 4;
                    const unsigned pen = (at[0] >> bit & 1) | (at[0] >> (bit - 4) & 1) << 1 | (at[1] >> bit & 1) << 2 |
                                         (at[1] >> (bit - 4) & 1) << 3;
                    to[(tile * size + y) * size + x] = static_cast<uint8_t>(pen);
                }
            }
        }
    }
} // namespace

bool LoadSet(const std::string &where, const GameConfig &config, SeibuV30 &board, std::string &error) {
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
        auto files = [&](const char *key, std::initializer_list<size_t> sizes, std::vector<Bytes> &into) {
            std::istringstream list(value(key));
            for (const size_t size : sizes) {
                std::string one, name;
                uint32_t crc = 0;
                Bytes data;
                if (!(list >> one) || !ParseFile(one, name, crc) || !source.FindAny(crc, data) || data.size() != size) {
                    missing = name.empty() ? key : name;
                    return false;
                }
                into.push_back(std::move(data));
            }
            return true;
        };
        std::vector<Bytes> main, sub, chars, tiles, sprites, z80, sound;
        if (!files("program", {0x10000, 0x10000, 0x20000, 0x20000}, main) || !files("program2", {0x20000, 0x20000}, sub) ||
            !files("chars", {0x8000, 0x8000}, chars) || !files("tiles", {0x80000, 0x80000}, tiles) ||
            !files("sprites", {0x80000}, sprites) || !files("z80", {0x10000}, z80) || !files("sound", {0x10000}, sound)) {
            continue;
        }
        auto paired = [](const std::vector<Bytes> &halves, Bytes &into) {
            into.clear();
            for (size_t n = 0; n + 1 < halves.size(); n += 2) {
                for (size_t i = 0; i < halves[n].size(); i++) {
                    into.push_back(halves[n][i]);
                    into.push_back(halves[n + 1][i]);
                }
            }
        };
        paired(main, board.program);
        Unscramble(board.program.data() + 0x20000, 0x40000, kMainTurned, 16, kMainFrom);
        paired(sub, board.subProgram);
        Unscramble(board.subProgram.data(), 0x40000, kSubTurned, 8, kSubFrom);
        Bytes letters;
        paired(chars, letters);
        Decode(letters, 8, board.text);
        Decode(tiles[0], 16, board.back);
        Decode(tiles[1], 16, board.front);
        Decode(sprites[0], 16, board.sprites);
        board.sound.rom = std::move(z80[0]);
        board.sound.samples = std::move(sound[0]);
        if (!value("dips").empty()) {
            board.dips[0] = static_cast<uint16_t>(std::strtoul(value("dips").c_str(), nullptr, 16));
        }
        board.Reset();
        return true;
    }
    missing = first.empty() ? missing : first;
    error = missing.empty() ? "no " + set + " set in " + where : "the " + set + " set in " + where + " has no " + missing + " with the checksum expected" + ParentsNeeded(value("rom_parent"));
    return false;
}

} // namespace spelunk
