// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Battle Garegga (bgaregga, Raizing / Eighting, 1996): what is where in its memory.
#pragma once

#include <cstdint>

namespace spelunk::bgaregga {

// The credits, a byte of work RAM (found 2026-12-15: three coins at the title, the byte that went 1, 2, 3; 10CA33
// follows it)
constexpr uint32_t kCredits = 0x1000AC;

} // namespace spelunk::bgaregga
