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

#include <zlib.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <sstream>
#include <utility>

namespace spelunk {

using namespace romset;

// The sound flash as the game's own first start leaves it, made straight from the set: the program's last four bytes
// (the region and the game's mark), then the samples. The game takes 17,000 frames to write the same bytes. Empty
// unless it has the checksum in game.cfg, of the flash the game's update wrote.
constexpr size_t kFlashSize = 0x200000;

static std::vector<uint8_t> CheckedFlash(const SeibuSpi &board, std::vector<uint8_t> samples, const std::string &crc) {
    samples.resize(kFlashSize, 0xFF);
    std::copy_n(board.program.begin() + kFlashSize - 4, 4, samples.begin());
    if (crc.empty() || crc32(0, samples.data(), static_cast<uInt>(samples.size())) != std::strtoul(crc.c_str(), nullptr, 16)) {
        return {};
    }
    return samples;
}

// Raiden Fighters': the PCM ROM up to its unused end, then the small ROM
static std::vector<uint8_t> JoinedSamples(const std::vector<uint8_t> &pcm, const std::vector<uint8_t> &small) {
    size_t end = pcm.size();
    while (end > 0 && pcm[end - 1] == 0xFF) {
        end--;
    }
    std::vector<uint8_t> image(pcm.begin(), pcm.begin() + static_cast<std::ptrdiff_t>(end));
    image.insert(image.end(), small.begin(), small.end());
    return image;
}

// The later games': the parts in a list of the program's own (at `list`: 12 bytes each, the place, the length, how the
// bytes lie in the 386's map (0: one in four, 1: two in four, 2: all) and whether they are as they are; -1 ends it). A part
// that is not is packed: blocks of byte pairs, each byte that stands for two in a table before its block, and the bytes
// that come out each added to the one before (Raiden Fighters 2's routine at 0x2A1D20). Empty if the list makes no sense.
// Viper Phase 1's list (`steps`) has the step from a byte to the next as its third word instead, and all its parts packed: one
// in the PCM ROM, one in the program (its routine at 0x26417C)
static std::vector<uint8_t> ListedSamples(SeibuSpi &board, uint32_t list, bool steps) {
    std::vector<uint8_t> image(4, 0);
    for (int part = 0; part < 8; part++, list += 12) {
        uint32_t at = board.Read32(list);
        if (at == 0xFFFFFFFFu) {
            return image;
        }
        const uint32_t length = board.Read32(list + 4);
        const uint8_t lie = steps ? (board.Read8(list + 8) == 4 ? 0 : 2) : board.Read8(list + 8);
        const bool plain = !steps && board.Read8(list + 9) != 0;
        if (at < (steps ? 0x200000u : 0xA00000u) || at >= 0x1400000 || length > kFlashSize) {
            return {};
        }
        auto next = [&]() {
            const uint8_t v = board.Read8(at++);
            if (lie == 0) {
                at += 3;
            } else if (lie == 1 && !(at & 1)) {
                at += 2;
            }
            if (at > 0x400000 && !(at & 0x1FFFFF)) {
                at += 0x200000; // (the PCM ROM's second half is 4 MB on)
            }
            return v;
        };
        const size_t end = image.size() + length;
        if (end > kFlashSize) {
            return {};
        }
        if (plain) {
            while (image.size() < end) {
                image.push_back(next());
            }
            continue;
        }
        uint32_t blocks = next();
        blocks |= static_cast<uint32_t>(next()) << 8;
        uint8_t sum = 0;
        for (; blocks; blocks--) {
            uint8_t first[256], second[256];
            for (int i = 0; i < 256; i++) {
                first[i] = second[i] = static_cast<uint8_t>(i);
            }
            for (int c = 0; c < 256;) {
                int run = next();
                if (run & 0x80) {
                    c += run - 0x7F;
                    run = 0;
                }
                for (; run >= 0 && c < 256; run--, c++) {
                    first[c] = next();
                    if (first[c] != c) {
                        second[c] = next();
                    }
                }
            }
            uint32_t size = static_cast<uint32_t>(next()) << 8;
            size |= next();
            uint8_t waiting[256];
            size_t held = 0;
            while (held || size) {
                uint8_t v = 0;
                if (held) {
                    v = waiting[--held];
                } else {
                    size--;
                    v = next();
                }
                while (first[v] != v) {
                    if (held == sizeof waiting) {
                        return {};
                    }
                    waiting[held++] = second[v];
                    v = first[v];
                }
                sum = static_cast<uint8_t>(sum + v);
                if (image.size() == end) {
                    return {};
                }
                image.push_back(sum);
            }
        }
        if (image.size() != end) {
            return {};
        }
    }
    return {};
}

// The text layer's tiles, 24 bits to the group: a ROM for each byte, or two ROMs (Viper Phase 1's): 16-bit words, then bytes
template <class Bytes>
static void TextTiles(const std::vector<std::vector<uint8_t>> &roms, Bytes &chars) {
    std::fill(chars.begin(), chars.end(), 0xFF);
    if (roms.size() == 2) {
        for (size_t n = 0; n + 1 < roms[0].size() && n / 2 * 3 + 1 < chars.size(); n += 2) {
            chars[n / 2 * 3] = roms[0][n + 1];
            chars[n / 2 * 3 + 1] = roms[0][n];
        }
        for (size_t n = 0; n < roms[1].size() && n * 3 + 2 < chars.size(); n++) {
            chars[n * 3 + 2] = roms[1][n];
        }
        return;
    }
    for (size_t f = 0; f < roms.size(); f++) {
        for (size_t n = 0; n < roms[f].size() && n * 3 + f < chars.size(); n++) {
            chars[n * 3 + f] = roms[f][n];
        }
    }
}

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
        std::vector<std::vector<uint8_t>> prog, chars, regionChars, tiles, sprites, pcm, pcm2, flash;
        // (the sprites' planes are a ROM each, or two one after the other)
        std::istringstream spriteList(value("sprites"));
        // (the text's planes are a ROM each, or Viper Phase 1's two: one of 16-bit words, one of bytes)
        std::istringstream charsList(value("chars"));
        const size_t charsRoms = static_cast<size_t>(std::distance(std::istream_iterator<std::string>(charsList), {}));
        const size_t spriteRoms = static_cast<size_t>(std::distance(std::istream_iterator<std::string>(spriteList), {}));
        if (!files("program", 4, prog) || !files("chars", charsRoms == 2 ? 2 : 3, chars) || !files("chars_region", value("chars_region").empty() ? 0 : 2, regionChars) || !files("tiles", 4, tiles) || !files("sprites", spriteRoms == 6 ? 6 : 3, sprites) ||
            !files("sound", 1, pcm) || !files("sound2", value("sound2").empty() ? 0 : 1, pcm2) || !files("flash", 1, flash)) {
            continue;
        }
        std::fill(board.program.begin(), board.program.end(), 0);
        for (size_t f = 0; f < 4; f++) {
            for (size_t n = 0; n < prog[f].size() && n * 4 + f < board.program.size(); n++) {
                board.program[n * 4 + f] = prog[f][n];
            }
        }
        TextTiles(chars, board.chars);
        // (tiles the set's own ROMs have nothing in, from its parent's: Viper Phase 1's, whose program writes regions' names its
        // text has no pictures of)
        if (!regionChars.empty()) {
            std::vector<uint8_t> more(board.chars.size());
            TextTiles(regionChars, more);
            std::istringstream list(value("chars_region_tiles"));
            constexpr size_t kTile = 48;
            for (std::string range; list >> range;) {
                const size_t dash = range.find('-');
                const size_t from = std::strtoul(range.c_str(), nullptr, 16) * kTile;
                const size_t end = dash == std::string::npos ? from + kTile : (std::strtoul(range.c_str() + dash + 1, nullptr, 16) + 1) * kTile;
                if (from < end && end <= more.size() && end <= board.chars.size()) {
                    std::copy(more.begin() + static_cast<std::ptrdiff_t>(from), more.begin() + static_cast<std::ptrdiff_t>(end),
                              board.chars.begin() + static_cast<std::ptrdiff_t>(from));
                }
            }
        }
        // (the second half's place is the end of the first; Raiden Fighters Jet's second half is half the size)
        const size_t firstHalf = tiles[0].size() / 2 * 3;
        board.tiles.assign(firstHalf + tiles[2].size() / 2 * 3, 0xFF);
        for (size_t half = 0; half < 2; half++) {
            const auto &words = tiles[half * 2], &planes = tiles[half * 2 + 1];
            const size_t at = half * firstHalf;
            for (size_t n = 0; n + 1 < words.size() && at + (n / 2) * 3 + 2 < board.tiles.size(); n += 2) {
                board.tiles[at + (n / 2) * 3 + 0] = words[n + 1];
                board.tiles[at + (n / 2) * 3 + 1] = words[n];
            }
            for (size_t n = 0; n < planes.size() && at + n * 3 + 2 < board.tiles.size(); n++) {
                board.tiles[at + n * 3 + 2] = planes[n];
            }
        }
        board.sprites.clear();
        for (const std::vector<uint8_t> &rom : sprites) {
            board.sprites.insert(board.sprites.end(), rom.begin(), rom.end());
        }
        // (the board's own keys are Raiden Fighters' and the SEI252's)
        if (const std::string keys = value("tile_keys"); !keys.empty()) {
            std::istringstream list(keys);
            for (uint32_t &key : board.tileKeys) {
                list >> std::hex >> key;
            }
        }
        const std::string chip = value("sprite_chip");
        board.spriteChip = chip == "rise10"   ? SeibuSpi::SpriteChip::Rise10
                           : chip == "rise11" ? SeibuSpi::SpriteChip::Rise11
                                              : SeibuSpi::SpriteChip::Sei252;
        std::fill(board.pcm.begin(), board.pcm.end(), 0);
        {
            const auto &d = pcm[0];
            const size_t half = d.size() / 2;
            const bool bytes = value("sound_lie") == "bytes"; // (Viper Phase 1's: a byte of each 32-bit word)
            for (size_t n = 0; bytes && n < half && 0x400000 + n * 4 < board.pcm.size(); n++) {
                board.pcm[n * 4] = d[n];
                board.pcm[0x400000 + n * 4] = d[half + n];
            }
            for (size_t n = 0; !bytes && n + 1 < half; n += 2) { // (the first half, then the second at 4 MB)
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
            for (size_t n = 0; !pcm2.empty() && n < pcm2[0].size() && 0x800000 + n * 4 < board.pcm.size(); n++) {
                board.pcm[0x800000 + n * 4] = pcm2[0][n];
            }
        }
        board.setRegion = board.Region();
        board.sound.LoadFlash0(flash[0]);
        // (with no image, SeibuSpi::EnsureFlash runs the game's own update)
        const std::string list = value("flash_list");
        const auto samples = list.empty() ? JoinedSamples(pcm[0], pcm2.empty() ? std::vector<uint8_t>() : pcm2[0])
                                          : ListedSamples(board, static_cast<uint32_t>(std::strtoul(list.c_str(), nullptr, 16)), value("sound_lie") == "bytes");
        if (const auto image = CheckedFlash(board, samples, value("flash_filled")); !image.empty()) {
            board.PutFlashImage(image);
        }
        board.Decode();
        board.Reset();
        return true;
    }
    missing = first.empty() ? missing : first;
    error = missing.empty() ? "no " + set + " set in " + where : "the " + set + " set in " + where + " has no " + missing + " with the checksum expected" + ParentsNeeded(value("rom_parent"));
    return false;
}

} // namespace spelunk
