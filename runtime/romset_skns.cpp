// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// A Kaneko Super Nova (SKNS) board's set (machine/skns.h): the motherboard BIOS (skns.zip or in the game's archive),
// the game program (two byte-interleaved EPROMs, MAME's ROM_LOAD16_BYTE), the RLE sprite ROMs, the two tilemap
// planes (tiles1 starts at 0x400000 after the 256 KB RAM-tile area), and the YMZ280B sample ROM.
#include "../machine/skns.h"
#include "romset.h"
#include "romset_source.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <utility>

namespace spelunk {

using namespace romset;

bool LoadSet(const std::string &where, const GameConfig &config, Skns &board, std::string &error) {
    auto value = [&](const char *key) {
        const auto it = config.find(key);
        return it == config.end() ? std::string() : it->second;
    };
    const std::string set = value("rom_set");
    const std::string parent = value("rom_parent").empty() ? std::string("skns") : value("rom_parent");
    std::string missing, first;
    for (const std::string &place : Places(where, set, parent)) {
        Source source;
        if (!source.Open(place)) {
            continue;
        }
        source.OpenParents(place, where, parent);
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

        // Motherboard BIOS (512 KB at 0x00000000)
        std::vector<std::vector<uint8_t>> bios;
        if (!files("bios", bios) || bios.size() != 1) {
            missing = missing.empty() ? "bios" : missing;
            continue;
        }
        std::fill(board.bios.begin(), board.bios.end(), 0);
        std::memcpy(board.bios.data(), bios[0].data(), std::min(bios[0].size(), board.bios.size()));

        // Game program ROM (two byte-interleaved EPROMs at 0x04000000: even bytes, odd bytes)
        std::vector<std::vector<uint8_t>> prog;
        if (!files("program", prog) || prog.size() != 2 || prog[0].size() != prog[1].size()) {
            missing = missing.empty() ? "program" : missing;
            continue;
        }
        std::fill(board.program.begin(), board.program.end(), 0);
        for (size_t n = 0; n < prog[0].size() && 2 * n + 1 < board.program.size(); n++) {
            board.program[2 * n + 0] = prog[0][n];
            board.program[2 * n + 1] = prog[1][n];
        }

        // RLE-compressed sprite ROMs (concatenated, power-of-two size)
        std::vector<std::vector<uint8_t>> sprites;
        if (!files("sprites", sprites) || sprites.empty()) {
            missing = missing.empty() ? "sprites" : missing;
            continue;
        }
        size_t sprTotal = 0;
        for (const auto &p : sprites) sprTotal += p.size();
        size_t sprPow2 = 1;
        while (sprPow2 < sprTotal) sprPow2 <<= 1;
        board.spriteRom.assign(sprPow2, 0);
        size_t at = 0;
        for (const auto &p : sprites) {
            std::memcpy(board.spriteRom.data() + at, p.data(), p.size());
            at += p.size();
        }

        // Tilemap A ROMs (tiles0)
        std::vector<std::vector<uint8_t>> t0;
        if (!files("tiles0", t0) || t0.empty()) {
            missing = missing.empty() ? "tiles0" : missing;
            continue;
        }
        size_t t0Total = 0;
        for (const auto &p : t0) t0Total += p.size();
        board.tiles0.assign(t0Total, 0);
        at = 0;
        for (const auto &p : t0) {
            std::memcpy(board.tiles0.data() + at, p.data(), p.size());
            at += p.size();
        }

        // Tilemap B ROMs (tiles1: first 0x40000 bytes are RAM tiles, ROM loaded at 0x400000)
        std::vector<std::vector<uint8_t>> t1;
        if (!files("tiles1", t1) || t1.empty()) {
            missing = missing.empty() ? "tiles1" : missing;
            continue;
        }
        size_t t1Rom = 0;
        for (const auto &p : t1) t1Rom += p.size();
        board.tiles1.assign(0x400000 + t1Rom, 0);
        at = 0x400000;
        for (const auto &p : t1) {
            std::memcpy(board.tiles1.data() + at, p.data(), p.size());
            at += p.size();
        }

        // YMZ280B sample ROM
        std::vector<std::vector<uint8_t>> snd;
        if (!files("sound", snd) || snd.empty()) {
            missing = missing.empty() ? "sound" : missing;
            continue;
        }
        size_t sndTotal = 0;
        for (const auto &p : snd) sndTotal += p.size();
        board.soundRom.assign(std::max<size_t>(sndTotal, 0x400000), 0);
        at = 0;
        for (const auto &p : snd) {
            std::memcpy(board.soundRom.data() + at, p.data(), p.size());
            at += p.size();
        }

        // Region & sprite kludge
        const std::string reg = value("region");
        board.region = reg.empty() ? 'U' : reg[0];
        board.spriteKludgeX = 0;
        board.spriteKludgeY = 0;
        const std::string kludge = value("sprite_kludge");
        if (!kludge.empty()) {
            sscanf(kludge.c_str(), "%d %d", &board.spriteKludgeX, &board.spriteKludgeY);
        }

        board.Reset();
        return true;
    }
    missing = first.empty() ? missing : first;
    error = missing.empty() ? "no " + set + " set in " + where : "the " + set + " set in " + where + " has no " + missing + " with the checksum expected" + ParentsNeeded(parent);
    return false;
}

} // namespace spelunk
