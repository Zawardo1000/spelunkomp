// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// A Taito F2 board's set (machine/taitof2.h): the program in pairs of ROMs (each word's high byte in a pair's first, its
// low in the second; the pairs one after another), the Z80's program, the layers' tiles, the sprites and the YM2610's
// samples, and the board's DIP switches as game.cfg sets them.
#include "../machine/taitof2.h"
#include "romset.h"
#include "romset_source.h"

#include <cstdlib>
#include <sstream>
#include <utility>

namespace spelunk {

using namespace romset;

bool LoadSet(const std::string &where, const GameConfig &config, TaitoF2 &board, std::string &error) {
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
        if (!joined("z80", board.sound.rom) || !joined("tiles", board.tiles) || !joined("sprites", board.sprites) ||
            !joined("sound", board.sound.samples)) {
            continue;
        }
        // (the tiles' ROM is a 16-bit one, its words low byte first in the file)
        for (size_t n = 0; n + 1 < board.tiles.size(); n += 2) {
            std::swap(board.tiles[n], board.tiles[n + 1]);
        }
        if (!value("dips").empty()) {
            board.dips[0] = static_cast<uint16_t>(strtoul(value("dips").c_str(), nullptr, 16));
        }
        board.Reset();
        return true;
    }
    missing = first.empty() ? missing : first;
    error = missing.empty() ? "no " + set + " set in " + where : "the " + set + " set in " + where + " has no " + missing + " with the checksum expected" + ParentsNeeded(value("rom_parent"));
    return false;
}

} // namespace spelunk
