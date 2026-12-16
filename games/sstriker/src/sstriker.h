// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Sorcer Striker (sstriker, Raizing, 1993): what is where in its memory.
#pragma once

#include <cstdint>

namespace spelunk::sstriker {

// The credits, a byte of work RAM (found 2026-12-15: three coins at the attract show, the byte that went 1, 2, 3 and
// back to 2 at a start; 100395 is the copy the screen shows, made from it each frame)
constexpr uint32_t kCredits = 0x100393;

} // namespace spelunk::sstriker
