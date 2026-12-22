// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Japhei (Gun Frontier PC, its options), and Tommy McLeroy. Part of spelunkomp.
// Japhei's options for Gun Frontier, each off unless chosen (japhei.cpp).
#pragma once

#include "../../../runtime/game.h"

#include <vector>

namespace spelunk::gunfront {

std::vector<recomp::FeatureInfo> JapheisFeatures();
// Before each frame, with the values from the first of them; and their places hooked, as the board is made
void JapheisFrame(Board &board, const int *values);
void InstallJapheis(Board &board);

} // namespace spelunk::gunfront
