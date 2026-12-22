// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Japhei, Tommy McLeroy. Part of spelunkomp.
// Pink Sweets, Japhei Label (japhei.cpp).
#pragma once

#include "../../../runtime/game.h"

namespace spelunk::pinkswts {

recomp::FeatureInfo JapheiFeature();
// Before each frame: whether the feature is on, and what it does once a frame
void JapheiFrame(Board &board, bool on);
// The hooks, when the board is made
void InstallJaphei(Board &board);
// The bombs' counter, a bomb's flash and the title's label (Game::drawOver)
bool DrawJaphei(const Board &board, std::vector<uint32_t> &picture);

} // namespace spelunk::pinkswts
