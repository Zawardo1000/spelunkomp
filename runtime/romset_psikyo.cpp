// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// A Psikyo 68EC020 board's set (machine/psikyo.h): the program in two ROMs (each long word's high half in the first, its
// low in the second), the Z80's program, the sprites', the layers' tiles and the sound chip's samples (files one after
// another, as MAME's regions have them), the sprites' table, and the board's DIP switches as game.cfg sets them.
#include "../machine/psikyo.h"
#include "romset.h"
#include "romset_source.h"

#include <cstdlib>
#include <sstream>
#include <utility>

namespace spelunk {

using namespace romset;

bool LoadSet(const std::string &where, const GameConfig &config, Psikyo &board, std::string &error) {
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
        if (halves.size() != 2 || halves[0].size() != halves[1].size() || halves[0].size() % 2 || halves[0].size() > 0x80000) {
            missing = "program";
            continue;
        }
        // (1 MB on the board, what the ROMs do not fill 0; each 16-bit word in the files is low byte first)
        board.program.assign(0x100000, 0);
        for (size_t n = 0; n < halves[0].size(); n += 2) {
            for (size_t half = 0; half < 2; half++) {
                board.program[n * 2 + half * 2] = halves[half][n + 1];
                board.program[n * 2 + half * 2 + 1] = halves[half][n];
            }
        }
        std::vector<uint8_t> table;
        if (!joined("z80", board.sound.rom) || !joined("sprites", board.sprites) || !joined("tiles", board.tiles) ||
            !joined("sound", board.sound.samples) || !joined("sprite_table", table)) {
            continue;
        }
        board.sound.samplesB.clear();
        if (!value("sound_b").empty() && !joined("sound_b", board.sound.samplesB)) {
            continue;
        }
        // (`graphics_swap = 1`: 16-bit ROMs whose words are low byte first, as all but Tengai's are)
        if (value("graphics_swap") == "1") {
            for (std::vector<uint8_t> *graphics : {&board.sprites, &board.tiles}) {
                for (size_t n = 0; n + 1 < graphics->size(); n += 2) {
                    std::swap((*graphics)[n], (*graphics)[n + 1]);
                }
            }
        }
        // (`sound_swap = 1`: Samurai Aces' board has the samples' top two data lines crossed)
        if (value("sound_swap") == "1") {
            for (uint8_t &b : board.sound.samples) {
                b = static_cast<uint8_t>(((b & 0x40) << 1) | ((b & 0x80) >> 1) | (b & 0x3F));
            }
        }
        // (the table's words are low byte first; the board looks a number up with as many of its bits as there are)
        if (table.size() < 2 || (table.size() & (table.size() - 1))) {
            missing = "sprite_table";
            continue;
        }
        board.spriteTable.resize(table.size() / 2);
        for (size_t n = 0; n < board.spriteTable.size(); n++) {
            board.spriteTable[n] = static_cast<uint16_t>(table[n * 2] | (table[n * 2 + 1] << 8));
        }
        auto numbers = [&](const char *key) {
            std::istringstream list(value(key));
            std::vector<uint32_t> found;
            std::string one;
            while (list >> one) {
                found.push_back(static_cast<uint32_t>(strtoul(one.c_str(), nullptr, 16)));
            }
            return found;
        };
        const std::vector<uint32_t> dips = numbers("dips");
        for (size_t n = 0; n < 2 && n < dips.size(); n++) {
            board.dips[n] = static_cast<uint16_t>(dips[n]);
        }
        // (what SH404's PIC answers with, by index: the game's own game.cfg has it)
        std::vector<uint8_t> answers;
        for (uint32_t v : numbers("pic_table")) {
            answers.push_back(static_cast<uint8_t>(v));
        }
        if (!board.SetBoard(value("board"), answers)) {
            error = "no Psikyo board called " + value("board");
            return false;
        }
        board.Reset();
        return true;
    }
    missing = first.empty() ? missing : first;
    error = missing.empty() ? "no " + set + " set in " + where : "the " + set + " set in " + where + " has no " + missing + " with the checksum expected" + ParentsNeeded(value("rom_parent"));
    return false;
}

} // namespace spelunk
