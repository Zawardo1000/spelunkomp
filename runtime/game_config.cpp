// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The game.cfg of the game this program is built for, and every game's (put in by the build from games/*/game.cfg)
#include "romset.h"
#include "romset_source.h"

#include "../machine/cave68k.h"
#include "../machine/cv1000.h"
#include "../machine/pgm.h"
#include "../machine/psikyo.h"
#include "../machine/taitof2.h"
#include "../machine/toaplan2.h"

#include <cstdio>
#include <initializer_list>
#include <memory>
#include <sstream>

namespace spelunk {

const char *BuiltInGameConfig() {
    return
#include "game_cfg.inc"
        ;
}

std::string GameConfigValue(const char *key) {
    static const GameConfig config = [] {
        GameConfig c;
        ParseGameConfig(BuiltInGameConfig(), c);
        return c;
    }();
    const auto it = config.find(key);
    return it == config.end() ? std::string() : it->second;
}

uint32_t VoiceBits(const std::string &text) {
    unsigned first = 0, last = 0;
    const int got = sscanf(text.c_str(), "%u-%u", &first, &last);
    if (got == 1) {
        last = first;
    }
    uint32_t bits = 0;
    for (unsigned n = first; got >= 1 && n <= last && n < 32; n++) {
        bits |= 1u << n;
    }
    return bits;
}

uint32_t MusicVoices() {
    static const uint32_t voices = VoiceBits(GameConfigValue("music_voices"));
    return voices;
}

const char *BuiltInGameConfigText() {
    return BuiltInGameConfig();
}

std::string GameConfigValueIn(const char *text, const char *key) {
    GameConfig config;
    ParseGameConfig(text, config);
    const auto it = config.find(key);
    return it == config.end() ? std::string() : it->second;
}

namespace {
// (Psikyo's SH-2 board is only compiled into SPELUNK_SH2 game binaries, so the launcher validates its ROM sets directly
// by CRC from game.cfg, matching runtime/romset_psikyosh.cpp)
bool CheckPsikyoShSet(const std::string &where, const GameConfig &config, std::string &error) {
    using namespace romset;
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
        auto checkFiles = [&](const char *key, size_t expectedCount, size_t expectedSize) {
            std::istringstream list(value(key));
            std::string one, name;
            uint32_t crc = 0;
            size_t count = 0;
            while (list >> one) {
                std::vector<uint8_t> data;
                if (!ParseFile(one, name, crc) || !source.FindAny(crc, data)) {
                    missing = name.empty() ? key : name;
                    return false;
                }
                if (expectedSize && data.size() != expectedSize) {
                    missing = name.empty() ? key : name;
                    return false;
                }
                count++;
            }
            if (expectedCount && count != expectedCount) {
                missing = key;
                return false;
            }
            return true;
        };
        if (!checkFiles("program", 2, 0)) {
            continue;
        }
        if (!value("data").empty() && !checkFiles("data", 0, 0)) {
            continue;
        }
        if (!checkFiles("tiles", 0, 0) || !checkFiles("sound", 0, 0)) {
            continue;
        }
        if (!value("eeprom").empty() && !checkFiles("eeprom", 1, 256)) {
            continue;
        }
        return true;
    }
    missing = first.empty() ? missing : first;
    error = missing.empty() ? "no " + set + " set in " + where : "the " + set + " set in " + where + " has no " + missing + " with the checksum expected" + ParentsNeeded(value("rom_parent"));
    return false;
}
// (Seibu's SPI set: the files named in game.cfg's program, chars, tiles, sprites, sound, sound2 and flash, found by
// checksum, as runtime/romset_seibuspi.cpp loads them)
bool CheckSeibuSpiSet(const std::string &where, const GameConfig &config, std::string &error) {
    using namespace romset;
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
        bool all = true;
        for (const char *key : {"program", "chars", "chars_region", "tiles", "sprites", "sound", "sound2", "flash"}) {
            std::istringstream list(value(key));
            std::string one, name;
            uint32_t crc = 0;
            while (all && list >> one) {
                std::vector<uint8_t> data;
                if (!ParseFile(one, name, crc) || !source.FindAny(crc, data)) {
                    missing = name.empty() ? key : name;
                    all = false;
                }
            }
        }
        if (all) {
            return true;
        }
    }
    missing = first.empty() ? missing : first;
    error = missing.empty() ? "no " + set + " set in " + where : "the " + set + " set in " + where + " has no " + missing + " with the checksum expected" + ParentsNeeded(value("rom_parent"));
    return false;
}
// (A set of files named under these keys of game.cfg, found by checksum: Seta's SSV sets, as runtime/romset_ssv.cpp loads
// them, and those of Seibu's V30 boards, as romset_seibuv30.cpp and romset_seibucop.cpp do)
bool CheckFiles(const std::string &where, const GameConfig &config, std::initializer_list<const char *> keys, std::string &error) {
    using namespace romset;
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
        bool all = true;
        for (const char *key : keys) {
            std::istringstream list(value(key));
            std::string one, name;
            uint32_t crc = 0;
            while (all && list >> one) {
                std::vector<uint8_t> data;
                if (!ParseFile(one, name, crc) || !source.FindAny(crc, data)) {
                    missing = name.empty() ? key : name;
                    all = false;
                }
            }
        }
        if (all) {
            return true;
        }
    }
    missing = first.empty() ? missing : first;
    error = missing.empty() ? "no " + set + " set in " + where : "the " + set + " set in " + where + " has no " + missing + " with the checksum expected" + ParentsNeeded(value("rom_parent"));
    return false;
}
bool CheckSknsSet(const std::string &where, const GameConfig &config, std::string &error) {
    using namespace romset;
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
        auto checkFiles = [&](const char *key, size_t wantCount) {
            std::istringstream list(value(key));
            std::string one, name;
            uint32_t crc = 0;
            size_t count = 0;
            while (list >> one) {
                std::vector<uint8_t> data;
                if (!ParseFile(one, name, crc) || !source.FindAny(crc, data)) {
                    missing = name.empty() ? key : name;
                    return false;
                }
                count++;
            }
            if (count == 0 || (wantCount && count != wantCount)) {
                missing = key;
                return false;
            }
            return true;
        };
        if (!checkFiles("bios", 1) || !checkFiles("program", 2) || !checkFiles("sprites", 0) || !checkFiles("tiles0", 0) || !checkFiles("tiles1", 0) || !checkFiles("sound", 0)) {
            continue;
        }
        return true;
    }
    missing = first.empty() ? missing : first;
    error = missing.empty() ? "no " + set + " set in " + where : "the " + set + " set in " + where + " has no " + missing + " with the checksum expected" + ParentsNeeded(parent);
    return false;
}
} // namespace

bool CheckSetFor(const char *text, const std::string &path, std::string &message) {
    GameConfig config;
    ParseGameConfig(text, config);
    // (the collection's launcher checks every game's set, whatever its hardware)
    if (config["hardware"] == "pgm") {
        auto board = std::make_unique<Pgm>();
        return LoadSet(path, config, *board, message);
    }
    if (config["hardware"] == "psikyosh") {
        return CheckPsikyoShSet(path, config, message);
    }
    if (config["hardware"] == "seibuspi") {
        return CheckSeibuSpiSet(path, config, message);
    }
    if (config["hardware"] == "seibuv30") {
        return CheckFiles(path, config, {"program", "program2", "chars", "tiles", "sprites", "z80", "sound"}, message);
    }
    if (config["hardware"] == "seibucop") {
        return CheckFiles(path, config, {"program", "chars", "tiles", "sprites", "z80", "sound"}, message);
    }
    if (config["hardware"] == "ssv") {
        return CheckFiles(path, config, {"program", "program2", "sprites", "sound", "sound2", "data"}, message);
    }
    if (config["hardware"] == "seta") {
        return CheckFiles(path, config, {"program", "sprites", "tiles", "tiles_low", "sound"}, message);
    }
    if (config["hardware"] == "linda") {
        return CheckFiles(path, config, {"program", "z80", "layer1", "layer2", "sprites", "sound"}, message);
    }
    if (config["hardware"] == "skns") {
        return CheckSknsSet(path, config, message);
    }
    if (config["hardware"] == "psikyo") {
        auto board = std::make_unique<Psikyo>();
        return LoadSet(path, config, *board, message);
    }
    if (config["hardware"] == "taitof2") {
        auto board = std::make_unique<TaitoF2>();
        return LoadSet(path, config, *board, message);
    }
    if (config["hardware"] == "toaplan2") {
        auto board = std::make_unique<Toaplan2>();
        return LoadSet(path, config, *board, message);
    }
    if (config["hardware"] == "cave68k") {
        auto board = std::make_unique<Cave68k>();
        return LoadSet(path, config, *board, message);
    }
    auto board = std::make_unique<Cv1000>();
    return LoadSet(path, config, *board, message);
}

const std::vector<GameEntry> &AllGames() {
    static const std::vector<GameEntry> games = {
#include "all_games.inc"
    };
    return games;
}

} // namespace spelunk
