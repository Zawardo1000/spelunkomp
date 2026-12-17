// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Battle Bakraid (bbakraid, Eighting, 1999): what is where in its memory.
#pragma once

#include <cstdint>

namespace spelunk::bbakraid {

// The credits, a byte of work RAM (to be found)
constexpr uint32_t kCredits = 0x203400;

} // namespace spelunk::bbakraid
