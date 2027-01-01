// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// A Toaplan 2 board's set (machine/toaplan2.h): the program in pairs of halves (the even bytes, the odd) or one, the
// Z80's program, the video chip's tiles (files one after another, as MAME's region has them), the text layer's tiles
// (none on Batrider's board: RAM) and the OKIs' samples (Batrider's two, one after the other; Bakraid's YMZ280B's); the
// board's DIP switches as game.cfg sets them, and Bakraid's EEPROM.
#include "../machine/toaplan2.h"
#include "romset.h"
#include "romset_source.h"

#include <cstring>
#include <sstream>
#include <utility>

namespace spelunk {

using namespace romset;

namespace {
    // The video chip's tiles: the region's two halves each hold two of a pixel's four bits, a tile's rows two bytes
    // each (bit 7 the leftmost pixel); a 16 x 16 tile of 64 bytes is four 8 x 8 ones of 16 (MAME's layout for the
    // GP9001). Made into a byte a pixel, 8 x 8 tiles of 64 bytes
    std::vector<uint8_t> Gp9001Pixels(const std::vector<uint8_t> &region) {
        const size_t half = region.size() / 2, tiles = half / 16;
        std::vector<uint8_t> out(tiles * 64);
        for (size_t t = 0; t < tiles; t++) {
            for (int y = 0; y < 8; y++) {
                const uint8_t b0 = region[t * 16 + y * 2], b1 = region[t * 16 + y * 2 + 1];
                const uint8_t b2 = region[half + t * 16 + y * 2], b3 = region[half + t * 16 + y * 2 + 1];
                for (int x = 0; x < 8; x++) {
                    const int bit = 7 - x;
                    out[t * 64 + y * 8 + x] = static_cast<uint8_t>(((b0 >> bit) & 1) | (((b1 >> bit) & 1) << 1) | (((b2 >> bit) & 1) << 2) |
                                                                   (((b3 >> bit) & 1) << 3));
                }
            }
        }
        return out;
    }
    // The text layer's tiles: 4 bits a pixel packed, the leftmost pixel in a byte's high half, 4 bytes a row
    std::vector<uint8_t> TextPixels(const std::vector<uint8_t> &region) {
        std::vector<uint8_t> out(region.size() * 2);
        for (size_t n = 0; n < region.size(); n++) {
            out[n * 2] = region[n] >> 4;
            out[n * 2 + 1] = region[n] & 15;
        }
        return out;
    }
} // namespace

bool LoadSet(const std::string &where, const GameConfig &config, Toaplan2 &board, std::string &error) {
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
        // The files `key` lists (name:crc), one after another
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
            return true;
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
        auto otherRegion = [&](std::vector<std::vector<uint8_t>> &into) {
            std::istringstream wanted(value("program")), others(value("program_regions"));
            std::string one, name;
            uint32_t crc = 0, otherCrc = 0;
            wanted >> one;
            if (!ParseFile(one, name, crc)) {
                return false;
            }
            std::vector<uint8_t> data;
            while (others >> one) {
                std::string otherName;
                if (!ParseFile(one, otherName, otherCrc) || !source.FindAny(otherCrc, data) || data.empty()) {
                    continue;
                }
                data[0] = static_cast<uint8_t>(strtoul(value("program_region").c_str(), nullptr, 16));
                if (static_cast<uint32_t>(crc32(0, data.data(), static_cast<uInt>(data.size()))) != crc) {
                    continue;
                }
                into.clear();
                into.push_back(std::move(data));
                while (wanted >> one) { // (the rest of the program is the same in every region's set)
                    std::vector<uint8_t> rest;
                    if (!ParseFile(one, name, crc) || !source.FindAny(crc, rest)) {
                        missing = name;
                        return false;
                    }
                    into.push_back(std::move(rest));
                }
                return true;
            }
            return false;
        };
        // The program: the even bytes and the odd; or one 16-bit ROM, each word's low byte first (Sorcer Striker's,
        // V-Five's) or high byte first when `program_be = 1` (Truxton II's)
        std::vector<std::vector<uint8_t>> halves;
        if (!files("program", halves)) {
            // (another region's set: its first ROM is the one wanted but for the region, its first byte: `program_regions`)
            if (value("program_regions").empty() || !otherRegion(halves)) {
                continue;
            }
            missing.clear();
        }
        if (halves.size() == 1 && halves[0].size() % 2 == 0) {
            board.program = halves[0];
            if (value("program_be") != "1") {
                for (size_t n = 0; n < board.program.size(); n += 2) {
                    std::swap(board.program[n], board.program[n + 1]);
                }
            }
        } else if (halves.size() % 2 != 0) {
            missing = "program";
            continue;
        } else {
            // (each pair the even bytes and the odd of the next part: Batrider's 2 MB is two pairs)
            board.program.clear();
            bool same = true;
            for (size_t pair = 0; pair < halves.size(); pair += 2) {
                const auto &even = halves[pair], &odd = halves[pair + 1];
                same = same && even.size() == odd.size();
                for (size_t n = 0; n < even.size() && n < odd.size(); n++) {
                    board.program.push_back(even[n]);
                    board.program.push_back(odd[n]);
                }
            }
            if (!same) {
                missing = "program";
                continue;
            }
        }
        std::vector<uint8_t> tiles, tiles2, text;
        if (!joined("z80", board.z80.rom) || !joined("tiles", tiles) || !joined("sound", board.soundRom)) {
            continue;
        }
        // (Batsugun's and Dogyuun's boards: the second video chip's own tiles; `tiles_swap = 1` when the ROMs are 16-bit
        // word-swapped, as Dogyuun's are)
        if (!value("tiles2").empty() && !joined("tiles2", tiles2)) {
            continue;
        }
        if (value("tiles_swap") == "1") {
            for (size_t n = 0; n + 1 < tiles.size(); n += 2) {
                std::swap(tiles[n], tiles[n + 1]);
            }
            for (size_t n = 0; n + 1 < tiles2.size(); n += 2) {
                std::swap(tiles2[n], tiles2[n + 1]);
            }
        }
        board.video2.pixels = Gp9001Pixels(tiles2);
        if (!value("text").empty() && !joined("text", text)) {
            continue;
        }
        board.video.pixels = Gp9001Pixels(tiles);
        board.video.hasText = !text.empty();
        board.video.textPixels = TextPixels(text);
        // The DIP switches (hex: the two banks, then the third with the jumpers)
        {
            std::istringstream dips(value("dips"));
            for (uint16_t &d : board.dips) {
                std::string one;
                if (dips >> one) {
                    d = static_cast<uint16_t>(strtoul(one.c_str(), nullptr, 16));
                }
            }
        }
        if (!board.SetBoard(value("board"))) {
            error = "no Toaplan 2 board called " + value("board");
            return false;
        }
        // (Battle Bakraid's EEPROM as the set has it, the game's settings and its first scores: the FPGA core's MRA
        // loads the same 512 bytes)
        if (!value("eeprom").empty()) {
            std::vector<uint8_t> data;
            std::vector<std::vector<uint8_t>> parts;
            if (!files("eeprom", parts) || parts[0].size() != board.eeprom.Size()) {
                missing = "eeprom";
                continue;
            }
            if (board.eeprom.eightBit) {
                std::memcpy(board.eeprom.words, parts[0].data(), parts[0].size());
            } else {
                for (size_t i = 0; i * 2 + 1 < parts[0].size(); i++) {
                    board.eeprom.words[i] = static_cast<uint16_t>((parts[0][i * 2] << 8) | parts[0][i * 2 + 1]);
                }
            }
        }
        board.setRegion = board.program.empty() ? 0 : board.program[0];
        board.Reset();
        return true;
    }
    missing = first.empty() ? missing : first;
    error = missing.empty() ? "no " + set + " set in " + where : "the " + set + " set in " + where + " has no " + missing + " with the checksum expected" + ParentsNeeded(value("rom_parent"));
    return false;
}

} // namespace spelunk
