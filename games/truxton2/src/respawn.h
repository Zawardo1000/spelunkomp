// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Japhei, Tommy McLeroy. Part of spelunkomp.
// Truxton II, Respawn in place (respawn.cpp).
#pragma once

#include "../../../runtime/game.h"

namespace spelunk::truxton2 {

recomp::FeatureInfo RespawnFeature();
// Before each frame: whether the feature is on
void SetRespawn(bool on);
// The hooks, when the board is made
void InstallRespawn();

} // namespace spelunk::truxton2
