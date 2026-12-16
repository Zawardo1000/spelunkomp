// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Armed Police Batrider (batrider, Raizing / Eighting, 1998): what is where in its memory.
#pragma once

#include <cstdint>

namespace spelunk::batrider {

// The credits, a byte of work RAM (found 2026-12-16: three coins at the title, the byte that went 1, 2, 3 and back to 2
// at a start; 20FA21 counts the coins too, but is not spent)
constexpr uint32_t kCredits = 0x203400;

} // namespace spelunk::batrider
