// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The board the game this program is built for runs on (the build says which, from game.cfg's `hardware`): what the
// port, the features and a game's own sources call Board. (SPELUNK_CAVE68K is defined for every 68000 board of Cave's
// games, the PGM's and Toaplan's second board's too: what is the 68000's is shared; SPELUNK_PGM, SPELUNK_TOAPLAN2
// SPELUNK_PSIKYO, SPELUNK_TAITOF2, SPELUNK_SETA or SPELUNK_LINDA then picks the board. SPELUNK_PSIKYOSH, Psikyo's SH-2 boards, is an SH CPU's like the CV1000's: SPELUNK_CAVE68K is not
// defined for it.)
#pragma once

#if defined(SPELUNK_SSV)
#include "ssv.h"
namespace spelunk {
using Board = Ssv;
}
#elif defined(SPELUNK_SEIBUCOP)
#include "seibucop.h"
namespace spelunk {
using Board = SeibuCop;
}
#elif defined(SPELUNK_SEIBUV30)
#include "seibuv30.h"
namespace spelunk {
using Board = SeibuV30;
}
#elif defined(SPELUNK_SEIBUSPI)
#include "seibuspi.h"
namespace spelunk {
using Board = SeibuSpi;
}
#elif defined(SPELUNK_PSIKYOSH)
#include "psikyosh.h"
namespace spelunk {
using Board = PsikyoSh;
}
#elif defined(SPELUNK_SKNS)
#include "skns.h"
namespace spelunk {
using Board = Skns;
}
#elif defined(SPELUNK_PGM)
#include "pgm.h"
namespace spelunk {
using Board = Pgm;
}
#elif defined(SPELUNK_TOAPLAN2)
#include "toaplan2.h"
namespace spelunk {
using Board = Toaplan2;
}
#elif defined(SPELUNK_PSIKYO)
#include "psikyo.h"
namespace spelunk {
using Board = Psikyo;
}
#elif defined(SPELUNK_TAITOF2)
#include "taitof2.h"
namespace spelunk {
using Board = TaitoF2;
}
#elif defined(SPELUNK_SETA)
#include "seta.h"
namespace spelunk {
using Board = Seta;
}
#elif defined(SPELUNK_LINDA)
#include "linda.h"
namespace spelunk {
using Board = Linda;
}
#elif defined(SPELUNK_CAVE68K)
#include "cave68k.h"
namespace spelunk {
using Board = Cave68k;
}
#else
#include "cv1000.h"
namespace spelunk {
using Board = Cv1000;
}
#endif
