// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// A Seta SSV set (machine/ssv.h), laid out as MAME's ssv.cpp does: the program from a 16-bit ROM at the start of the
// V60's 4 MB (`program`), and (`program2`) a pair of 8-bit ROMs, a byte of each 16-bit word, at 2 MB and again at 3 MB;
// the graphics' nine ROMs in three groups of three (`sprites`: each group 6 MB on, its ROMs 2 MB apart); the ES5506's
// samples (`sound`, bank 0, and `sound2`, bank 1: a ROM's bytes the high bytes of 16-bit words); and the ST010's
// program and data in one file (`data`). The board's sizes: ssv_ram, ssv_rom, ssv_width, ssv_line0_irq.
#include "../machine/ssv.h"
#include "romset.h"
#include "romset_source.h"

#include <algorithm>
#include <cstdlib>
#include <sstream>
#include <utility>

namespace spelunk {

using namespace romset;

bool LoadSet(const std::string &where, const GameConfig &config, Ssv &board, std::string &error) {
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
        auto files = [&](const char *key, size_t most, std::vector<std::vector<uint8_t>> &into) {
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
            if (into.size() > most) {
                missing = key;
                return false;
            }
            return true;
        };
        std::vector<std::vector<uint8_t>> prog, prog2, sprites, sound, sound2, data;
        if (!files("program", 1, prog) || !files("program2", 2, prog2) || !files("sprites", 9, sprites) || !files("sound", 1, sound) ||
            !files("sound2", 1, sound2) || !files("data", 1, data)) {
            continue;
        }
        if (prog.empty() || sprites.size() != 9 || sound.empty() || (prog2.size() != 0 && prog2.size() != 2)) {
            missing = prog.empty() ? "program" : sprites.size() != 9 ? "sprites" : sound.empty() ? "sound" : "program2";
            continue;
        }
        std::fill(board.program.begin(), board.program.end(), 0);
        std::copy_n(prog[0].begin(), std::min(prog[0].size(), board.program.size()), board.program.begin());
        if (prog2.size() == 2) {
            for (size_t i = 0; i < prog2[0].size() && 0x300000 + 2 * i + 1 < board.program.size(); i++) {
                for (size_t mirror : {0x200000u, 0x300000u}) {
                    board.program[mirror + 2 * i] = prog2[0][i];
                    board.program[mirror + 2 * i + 1] = i < prog2[1].size() ? prog2[1][i] : 0;
                }
            }
        }
        std::fill(board.gfx.begin(), board.gfx.end(), 0);
        for (size_t f = 0; f < 9; f++) {
            const size_t at = (f / 3) * 0x600000 + (f % 3) * 0x200000;
            for (size_t n = 0; n < sprites[f].size() && at + n < board.gfx.size(); n++) {
                board.gfx[at + n] = sprites[f][n];
            }
        }
        std::fill(board.sound0.begin(), board.sound0.end(), 0);
        std::fill(board.sound1.begin(), board.sound1.end(), 0);
        for (size_t n = 0; n < sound[0].size() && 2 * n < board.sound0.size(); n++) {
            board.sound0[2 * n] = sound[0][n];
        }
        if (!sound2.empty()) {
            for (size_t n = 0; n < sound2[0].size() && 2 * n < board.sound1.size(); n++) {
                board.sound1[2 * n] = sound2[0][n];
            }
        }
        board.dspProgram.clear();
        board.dspData.clear();
        if (!data.empty() && data[0].size() >= 0x11000) {
            board.dspProgram.assign(data[0].begin(), data[0].begin() + 0x10000);
            board.dspData.assign(data[0].begin() + 0x10000, data[0].begin() + 0x11000);
        }
        // (the board's sizes, as game.cfg has them)
        if (const std::string v = value("ssv_ram"); !v.empty()) {
            board.ramSize = static_cast<uint32_t>(std::strtoul(v.c_str(), nullptr, 16));
        }
        if (const std::string v = value("ssv_rom"); !v.empty()) {
            board.romBase = static_cast<uint32_t>(std::strtoul(v.c_str(), nullptr, 16));
        }
        if (const std::string v = value("ssv_width"); !v.empty()) {
            board.screenWidth = std::atoi(v.c_str());
        }
        board.line0Irq = value("ssv_line0_irq") == "1";
        // (the DIP switches as the ports read them, game.cfg's dips: DSW1 DSW2 in hex)
        std::istringstream dips(value("dips"));
        for (uint16_t &d : board.dips) {
            std::string one;
            if (dips >> one) {
                d = static_cast<uint16_t>(std::strtoul(one.c_str(), nullptr, 16));
            }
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
