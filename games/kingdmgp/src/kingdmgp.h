// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Kingdom Grandprix (kingdmgp, Raizing / Eighting, 1994): what is where in its memory.
#pragma once

#include <cstdint>

namespace spelunk::kingdmgp {

// The credits, a byte of work RAM (found 2026-12-16: three coins at the title, the byte that went 1, 2, 3; 10041F is
// the copy the screen shows, made from it each frame)
constexpr uint32_t kCredits = 0x10041D;

} // namespace spelunk::kingdmgp
