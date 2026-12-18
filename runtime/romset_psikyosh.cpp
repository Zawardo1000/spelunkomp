// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// A Psikyo SH-2 board's set (machine/psikyosh.h): the program in two 16-bit EPROMs (the high words', then the low
// words'; each word's bytes the other way round in the files), a data ROM, the graphics ROMs in pairs (the low words', the high
// words') from the region's offset game.cfg gives, the sound chip's samples and the EEPROM as the set has it.
#include "../machine/psikyosh.h"
#include "romset.h"
#include "romset_source.h"

#include <cstring>
#include <sstream>
#include <utility>

namespace spelunk {

using namespace romset;

bool LoadSet(const std::string &where, const GameConfig &config, PsikyoSh &board, std::string &error) {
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
            return true;
        };
        // The program: the high words' EPROM and the low words', each word byte-swapped (MAME's ROM_LOAD32_WORD_SWAP)
        std::vector<std::vector<uint8_t>> prog;
        if (!files("program", prog) || prog.size() != 2 || prog[0].size() != prog[1].size()) {
            missing = missing.empty() ? "program" : missing;
            continue;
        }
        std::fill(board.program.begin(), board.program.end(), 0);
        for (size_t n = 0; n + 1 < prog[0].size() && 2 * n + 3 < board.program.size(); n += 2) {
            board.program[2 * n + 0] = prog[0][n + 1];
            board.program[2 * n + 1] = prog[0][n];
            board.program[2 * n + 2] = prog[1][n + 1];
            board.program[2 * n + 3] = prog[1][n];
        }
        // The data ROM at 0x05000000 (Strikers 1945 III's): one 16-bit ROM, each word byte-swapped in the file
        if (!value("data").empty()) {
            std::vector<std::vector<uint8_t>> data;
            if (!files("data", data)) {
                continue;
            }
            for (size_t n = 0; n + 1 < data[0].size() && 0x100000 + n + 1 < board.program.size(); n += 2) {
                board.program[0x100000 + n] = data[0][n + 1];
                board.program[0x100000 + n + 1] = data[0][n];
            }
        }
        // The graphics: pairs of the low words' ROM and the high words', one pair after another from tiles_at
        std::vector<std::vector<uint8_t>> tiles;
        if (!files("tiles", tiles) || tiles.size() % 2 != 0) {
            missing = missing.empty() ? "tiles" : missing;
            continue;
        }
        // (Sol Divide's have the bytes of each word the other way round: tiles_swap = 1)
        const size_t tilesSwap = value("tiles_swap") == "1" ? 1 : 0;
        size_t at = strtoul(value("tiles_at").c_str(), nullptr, 16);
        board.gfx.assign(strtoul(value("tiles_size").c_str(), nullptr, 16), 0);
        for (size_t pair = 0; pair < tiles.size(); pair += 2) {
            const auto &lo = tiles[pair], &hi = tiles[pair + 1];
            for (size_t n = 0; n + 1 < lo.size() && n + 1 < hi.size(); n += 2) {
                if (at + 4 > board.gfx.size()) {
                    break;
                }
                board.gfx[at + 0] = lo[n + tilesSwap];
                board.gfx[at + 1] = lo[n + 1 - tilesSwap];
                board.gfx[at + 2] = hi[n + tilesSwap];
                board.gfx[at + 3] = hi[n + 1 - tilesSwap];
                at += 4;
            }
        }
        std::vector<std::vector<uint8_t>> sound;
        if (!files("sound", sound)) {
            continue;
        }
        std::fill(board.soundRom.begin(), board.soundRom.end(), 0);
        size_t s = 0;
        for (const auto &part : sound) {
            for (uint8_t b : part) {
                if (s < board.soundRom.size()) {
                    board.soundRom[s++] = b;
                }
            }
        }
        // The EEPROM as the set has it (its words byte-swapped: MAME's ROM_LOAD16_WORD_SWAP); its 256 bytes seen twice
        // in the 93C66 model's 512
        board.eepromDefault.clear();
        if (!value("eeprom").empty()) {
            std::vector<std::vector<uint8_t>> e;
            if (!files("eeprom", e) || e[0].size() != 256) {
                missing = missing.empty() ? "eeprom" : missing;
                continue;
            }
            // (Dragon Blaze's file has its bytes the other way round in each pair: eeprom_swap = 1)
            const size_t swap = value("eeprom_swap") == "1" ? 1 : 0;
            board.eepromDefault.resize(512);
            for (size_t n = 0; n < 512; n++) {
                board.eepromDefault[n] = e[0][(n & 0xFF) ^ swap];
            }
            std::memcpy(board.eeprom.words, board.eepromDefault.data(), 512);
        }
        board.ps3 = value("board") == "ps3v1";
        if (!value("jumpers").empty()) {
            board.jumpers = static_cast<uint32_t>(strtoul(value("jumpers").c_str(), nullptr, 16));
        }
        board.Reset();
        return true;
    }
    missing = first.empty() ? missing : first;
    error = missing.empty() ? "no " + set + " set in " + where : "the " + set + " set in " + where + " has no " + missing + " with the checksum expected" + ParentsNeeded(value("rom_parent"));
    return false;
}

} // namespace spelunk
