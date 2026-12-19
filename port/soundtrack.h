// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <vector>

namespace port {

// Decoded only when the player enables their music. No file access or decoding on the chip's sample path.
class Soundtrack {
public:
    void Load(const std::filesystem::path &folder);
    // A stage-specific assignment wins over the same tune used throughout the game.
    const std::vector<int16_t> *Find(int tune, int stage) const;
    static constexpr unsigned kRate = 32000;

private:
    std::map<std::pair<int, int>, std::vector<int16_t>> m_tracks;
};
} // namespace port
