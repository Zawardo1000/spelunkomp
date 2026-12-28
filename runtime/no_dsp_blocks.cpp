// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// A board with no translated DSP code: the interpreter runs it all (tools/translatev60.sh makes the other)
#include "native_dsp.h"

namespace spelunk {
const DspCode kDspCode = {nullptr, 0, 0};
} // namespace spelunk
