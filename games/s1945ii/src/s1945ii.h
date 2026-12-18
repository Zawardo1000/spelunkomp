// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Strikers 1945 II: where things are in the game's memory, with what each was found from.
#pragma once

#include <cstdint>

namespace spelunk::s1945ii {

// The credits (a byte; found as the one byte of RAM that counts three coins in, 0 to 3, and gives one up to Start)
constexpr uint32_t kCredits = 0x0600C3BEu;

} // namespace spelunk::s1945ii
