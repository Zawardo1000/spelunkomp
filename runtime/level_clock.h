// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Arcade Laoban, Tommy McLeroy. Part of spelunkomp.
// A game's own time in work RAM, for the ghost (runtime/ghost.h, GhostTrack::level and steps): how far the level has come
// (its scroll, or its timer: it stands while a boss does, and begins again with a stage) and the steps the game has taken
// (none in a frame that slowdown swallows). game.cfg's level_clock says where, as offsets into the work RAM (hex) and bytes:
//   level_clock = level 1247c:2 | steps 12478:2     (no steps: the board's frames; "| little": little-endian RAM)
// Only read.
#pragma once

#include <cstdint>
#include <cstdio>
#include <string>

namespace spelunk {

struct LevelClock {
    struct Word {
        unsigned at = 0, bytes = 0; // (0 bytes: none)
    };
    Word level, steps;
    bool little = false;

    // False: none, or not one
    bool Parse(const std::string &text) {
        *this = LevelClock();
        if (sscanf(text.c_str(), " level %x:%u", &level.at, &level.bytes) != 2) {
            return false;
        }
        if (const size_t at = text.find("| steps "); at != std::string::npos &&
            sscanf(text.c_str() + at, "| steps %x:%u", &steps.at, &steps.bytes) != 2) {
            return false;
        }
        little = text.find("| little") != std::string::npos;
        return level.bytes >= 1 && level.bytes <= 4 && steps.bytes <= 4;
    }
    template <class Ram> int32_t Read(const Ram &ram, const Word &w) const {
        uint32_t v = 0;
        if (!w.bytes || size_t{w.at} + w.bytes > ram.size()) {
            return 0;
        }
        for (unsigned i = 0; i < w.bytes; i++) {
            v = v << 8 | static_cast<uint8_t>(ram[w.at + (little ? w.bytes - 1 - i : i)]);
        }
        return static_cast<int32_t>(v);
    }
};

} // namespace spelunk
