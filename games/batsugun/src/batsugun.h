// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Batsugun's places in its program and work RAM (its 68000's side: machine/toaplan2_batsugun.cpp).
#pragma once

#include <cstdint>

namespace spelunk::batsugun {

// The credits (a byte)
constexpr uint32_t kCredits = 0x100E85; // (the low byte of the word at 100E84: 097C on)

} // namespace spelunk::batsugun
