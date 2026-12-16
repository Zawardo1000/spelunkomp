// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Hotdog Storm (hotdogst, Marble / Ace International, 1996): what is where in its memory.
#pragma once

#include <cstdint>

namespace spelunk::hotdogst {

// The credits, a byte of work RAM (found 2026-12-12: three coins, the sole byte that went 0, 1, 2, 3)
constexpr uint32_t kCredits = 0x3010A9;

} // namespace spelunk::hotdogst
