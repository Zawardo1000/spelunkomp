// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// port/stage_bests.h: which games count, when a stage's best is taken, and the file.
#include "../port/stage_bests.h"

#include <cstdio>
#include <cstdlib>

namespace {
using port::StageBests;
using port::StageScores;
int g_checks = 0;
void Is(const char *what, long long is, long long want) {
    g_checks++;
    if (is != want) {
        fprintf(stderr, "FAILED: %s: %lld, not %lld\n", what, is, want);
        exit(1);
    }
}
} // namespace

int main() {
    StageBests b;
    StageScores s;
    // A game: 500 in the first stage, its bonus of 100 paid after the stage has moved on, then 50 and over
    s.Take(1, 0, 0);
    s.Take(1000, 500, 0);
    s.Take(1001, 500, 1, true);
    s.Take(1100, 600, 1, true);
    b.Follow(s, 1100, 0);
    Is("not while the bonus is paid", b.Stage(0, 0), -1);
    s.Take(1101, 600, 1);
    Is("a best made", b.Follow(s, 1101, 0), 1);
    Is("the first stage, with its bonus", b.Stage(0, 0), 600);
    Is("the same again is none", b.Follow(s, 1102, 0), 0);
    s.Take(1200, 650, 1);
    b.End(s, 0);
    Is("the stage it ended in", b.Stage(0, 1), 50);
    Is("the total", b.Total(0), 650);
    Is("another mode has none", b.Total(1), -1);

    // Run-ahead's frame of a stage's end, played otherwise after all
    s.Clear();
    s.Take(1, 0, 0);
    s.Take(2000, 9000, 1);
    b.Follow(s, 2000, 0);
    s.Take(1999, 700, 0);
    s.Take(2001, 800, 1);
    b.Follow(s, 2100, 0);
    Is("a frame taken back is not a best", b.Stage(0, 0), 800);

    // A helped game, one begun at a later stage, one from a state of elsewhere
    s.Clear();
    s.Take(1, 0, 0);
    s.Spoil();
    s.Take(1000, 99999, 1);
    b.Follow(s, 3000, 0);
    b.End(s, 0);
    Is("a helped game does not count", b.Total(0), 800);
    s.Take(3001, 0, 0);
    s.Take(4000, 900, 1);
    b.Follow(s, 4100, 0);
    Is("the next one does", b.Total(0), 900);
    s.Clear();
    s.Take(1, 0, 2);
    s.Take(1000, 99999, 3);
    b.Follow(s, 3000, 0);
    b.End(s, 0);
    Is("begun at a later stage: does not count", b.Total(0), 900);
    s.Lost();
    s.Take(1, 99999, 0);
    s.Take(2, 199999, 1);
    b.Follow(s, 3000, 0);
    Is("a state from elsewhere: does not count", b.Total(0), 900);

    // A continue: the score begins at 0 again in the stage it was
    s.Clear();
    s.Take(1, 0, 0);
    s.Take(1000, 1000, 1);
    s.Take(2000, 0, 1);
    s.Take(3000, 99999, 2);
    b.Follow(s, 3100, 0);
    b.End(s, 0);
    Is("a continue does not count", b.Total(0), 900);

    // Stages that begin at 0 again in the second loop
    s.Clear();
    s.Take(1, 0, 0);
    s.Take(1000, 1000, 1);
    s.Take(2000, 3000, 0);
    s.Take(3000, 9000, 1);
    b.Follow(s, 3100, 3);
    Is("the first loop's", b.Stage(3, 0), 1000);
    Is("the second loop's", b.Stage(3, StageBests::kLoop), 6000);

    StageBests c;
    Is("read back", c.Read(b.Write()), 1);
    Is("its total", c.Total(0), 900);
    Is("its second loop", c.Stage(3, StageBests::kLoop), 6000);
    Is("the same file again", c.Write() == b.Write(), 1);
    Is("not a file of bests", c.Read("something else\n"), 0);
    Is("a broken line", c.Read("stage bests 1\nmode 0 stage x\n"), 0);
    Is("what was there stays", c.Total(0), 900);
    c.Clear();
    Is("cleared", c.Any(), 0);
    printf("stage bests: %d checks passed\n", g_checks);
}
