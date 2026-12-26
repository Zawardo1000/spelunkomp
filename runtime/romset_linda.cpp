// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// A LINDA board's set (machine/linda.h): the program (each word's high byte in its first ROM, its low in the second), the
// Z80's program, each layer's tiles (`layer1`, `layer2`), the sprites in pairs of ROMs (as the program's) and the YM2610's
// samples, and the board's DIP switches as game.cfg sets them.
#include "../machine/linda.h"
#include "romset.h"
#include "romset_source.h"

#include <cstdlib>
#include <sstream>

namespace spelunk {

using namespace romset;

bool LoadSet(const std::string &where, const GameConfig &config, Linda &board, std::string &error) {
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
        auto pairs = [&](const char *key, std::vector<uint8_t> &into) {
            std::vector<std::vector<uint8_t>> halves;
            if (!files(key, halves)) {
                return false;
            }
            into.clear();
            for (size_t n = 0; n < halves.size(); n += 2) {
                if (n + 1 == halves.size() || halves[n].size() != halves[n + 1].size()) {
                    missing = key;
                    return false;
                }
                for (size_t i = 0; i < halves[n].size(); i++) {
                    into.push_back(halves[n][i]);
                    into.push_back(halves[n + 1][i]);
                }
            }
            return true;
        };
        std::vector<uint8_t> packed[3];
        if (!pairs("program", board.program) || !joined("z80", board.sound.rom) || !joined("layer1", packed[0]) ||
            !joined("layer2", packed[1]) || !pairs("sprites", packed[2]) || !joined("sound", board.sound.samples)) {
            continue;
        }
        if (board.program.size() > 0x100000) {
            missing = "program";
            continue;
        }
        // (two pixels to a byte: a tile's left one is its high half, a sprite's its low)
        for (int n = 0; n < 3; n++) {
            std::vector<uint8_t> &into = n < 2 ? board.tiles[n] : board.sprites;
            const unsigned first = n < 2 ? 4 : 0;
            into.resize(packed[n].size() * 2);
            for (size_t i = 0; i < packed[n].size(); i++) {
                into[i * 2] = packed[n][i] >> first & 15;
                into[i * 2 + 1] = packed[n][i] >> (first ^ 4) & 15;
            }
        }
        std::istringstream switches(value("dips"));
        std::string word;
        for (uint16_t &dips : board.dips) {
            if (switches >> word) {
                dips = static_cast<uint16_t>(strtoul(word.c_str(), nullptr, 16));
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
