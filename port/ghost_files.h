// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Arcade Laoban, Tommy McLeroy. Part of spelunkomp.
// The ghosts folder: ghost files the player put there (in folders of their own or not), each game's told by the files' first line
// (port/ghost_keeper.h). After its track a ghost to give away may carry, each with its size and its mark at its end, as the
// Switch port writes them: who played it (lines "what: words"), the replay it is from, and places to go to at once (not used).
#pragma once

#include "../machine/read_file.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace port::ghost_files {

inline std::filesystem::path PathFrom(const std::string &s) { return std::filesystem::path(std::u8string(s.begin(), s.end())); }
inline std::string Utf8(const std::filesystem::path &p) {
    const std::u8string s = p.generic_u8string();
    return std::string(s.begin(), s.end());
}

// The game's files in the folder, by their place in it ("1CC/Name.ghost"), in order
inline std::vector<std::string> Find(const std::filesystem::path &folder, const std::string &id) {
    std::vector<std::string> found;
    const std::string head = "spkswitch ghost 1 " + id + " ";
    std::error_code error;
    std::filesystem::recursive_directory_iterator it(folder, std::filesystem::directory_options::skip_permission_denied, error), end;
    for (int looked = 0; !error && it != end && looked < 5000 && found.size() < 300; it.increment(error), looked++) {
        std::error_code none;
        if (it.depth() >= 3) {
            it.disable_recursion_pending();
        }
        const std::string name = Utf8(it->path().filename());
        if (name.empty() || name[0] == '.' || it->path().extension() != ".ghost" || !it->is_regular_file(none)) {
            continue;
        }
        if (FILE *f = spelunk::OpenFile(Utf8(it->path()), "rb")) {
            std::string line(head.size(), ' ');
            if (fread(line.data(), 1, line.size(), f) == line.size() && line == head) {
                found.push_back(Utf8(it->path().lexically_relative(folder)));
            }
            fclose(f);
        }
    }
    std::sort(found.begin(), found.end());
    return found;
}
// As shown: its own name
inline std::string Label(const std::string &file) {
    const std::string name = file.substr(file.rfind('/') + 1);
    return name.size() > 6 ? name.substr(0, name.size() - 6) : name;
}

// What a file carries at its end under a mark of 8 letters, taken off it (none: empty)
inline std::vector<uint8_t> TakeOff(std::vector<uint8_t> &file, const char *mark) {
    uint64_t size = 0;
    if (file.size() < 16 || std::memcmp(&file[file.size() - 8], mark, 8) != 0) {
        return {};
    }
    std::memcpy(&size, &file[file.size() - 16], 8);
    if (size > file.size() - 16) {
        return {};
    }
    const auto from = file.end() - 16 - static_cast<std::ptrdiff_t>(size);
    std::vector<uint8_t> inside(from, file.end() - 16);
    file.erase(from, file.end());
    return inside;
}
struct Extras {
    std::vector<uint8_t> replay;
    std::string player; // ("" not said)
};
inline Extras TakeExtras(std::vector<uint8_t> &file) {
    Extras extras;
    TakeOff(file, "SPKJUMPS");
    extras.replay = TakeOff(file, "SPKGHOST");
    const std::vector<uint8_t> note = TakeOff(file, "SPKNOTES");
    const std::string text = "\n" + std::string(note.begin(), note.end()) + "\n";
    if (const size_t at = text.find("\nPlayer: "); at != std::string::npos) {
        extras.player = text.substr(at + 9, text.find('\n', at + 9) - at - 9);
        extras.player = extras.player.substr(0, extras.player.find_first_of(",(")); // ("IEG (...), traced from their video")
        while (!extras.player.empty() && static_cast<unsigned char>(extras.player.back()) <= ' ') {
            extras.player.pop_back();
        }
        extras.player.resize(std::min<size_t>(extras.player.size(), 40));
    }
    return extras;
}

} // namespace port::ghost_files
