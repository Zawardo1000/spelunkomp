// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The opcode tables of Toaplan's NEC V25s, whose opcodes are scrambled (machine/v25.h, SetDecryption): a byte read as
// an opcode in the chip's secure mode is the table's entry for it. The tables are MAME's, kept as MAME publishes them
// (third_party/toaplan_v25_tables.h, BSD-3-Clause: THIRD_PARTY_NOTICES.md).
#pragma once

#include <cstdint>

namespace spelunk::toaplan_v25 {

using u8 = std::uint8_t; // (MAME's name for a byte, which its file uses)
#include "../third_party/toaplan_v25_tables.h"

// V-Five's and Grind Stormer's (MAME's "nitro" table)
inline constexpr const uint8_t *kNitro = toaplan_v25_tables::nitro_decryption_table;
// FixEight's (MAME's "ts001turbo" table)
inline constexpr const uint8_t *kTs001Turbo = toaplan_v25_tables::ts001turbo_decryption_table;

} // namespace spelunk::toaplan_v25
