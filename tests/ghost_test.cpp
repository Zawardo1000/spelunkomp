// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Arcade Laoban. Part of spelunkomp.
// runtime/ghost.h, with a made-up game: enemies come at set moments of a stage, on set ways; two runs kill different
// ones and slow down at different moments. The ghost must be at the same moment of the stage as the player.
#include "../port/ghost_files.h"
#include "../runtime/ghost.h"

#include <cstdio>
#include <cstdlib>

using namespace spelunk;
static int failed = 0;
#define CHECK(x) do { if (!(x)) { failed++; printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

struct Play {
    unsigned seed;
    int slow; // (a frame in so many is slowdown: the game stands still; 0: none)
    int stage = -1, tick = 0, frame = 0, since = -1;
    int held = 0; // (a boss holds the stage up so many frames, at its tick 600)
    explicit Play(unsigned s, int sl) : seed(s), slow(sl) {}
    std::vector<GhostBody> bodies;
    void Step() {
        frame++;
        if (frame < 50) return;
        const int was = stage;
        if (stage < 0) { stage = 0; tick = 0; }
        else if (tick == 600 && held > 0) held--;
        else if (!(slow && frame / 40 % 3 == 0 && frame % slow == 0)) tick++;
        if (tick == 2000) { tick = 0; stage++; }
        since = stage == was ? since + 1 : 0;
        bodies.clear();
        for (int e = 0; e < 60; e++) {
            const int born = e * 33, age = tick - born;
            if (age < 0 || age > 220 || (((e * 7919u) ^ (seed * 31u) ^ static_cast<unsigned>(stage)) % 5 < 2 && age > 40)) continue;
            const int x = (e * 53) % 200 + age * (e % 3), y = age * (1 + e % 2) - 10;
            bodies.push_back({static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(x + 12), static_cast<int16_t>(y + 12)});
        }
        bodies.push_back({5, 5, 30, 30}); // (one that never moves: it must say nothing)
    }
};

// A ghost file may be anyone's: damaged ones are refused, or are ghosts that can be shown (run it with the address sanitizer)
static void Damaged() {
    GhostTrack t;
    int32_t time[2] = {0, 0};
    for (int i = 0; i < 900; i++) {
        GhostTrack::Frame f;
        f.x = static_cast<int16_t>(i % 200);
        f.there = 1;
        time[0] += 2;
        time[1]++;
        t.Add(i / 300, f, {{1, 2, 3, 4}, {static_cast<int16_t>(i % 99), 5, 9, 9}}, 0, i % 300, 20, {{1, 1, 2, 2}}, time);
    }
    const std::vector<uint8_t> whole = t.Write();
    GhostTrack same;
    CHECK(same.Read(whole) && same.frames.size() == 900 && same.starts.size() == 3);
    std::vector<uint8_t> past = whole; // (the last stage said to begin past the run's end)
    const size_t at = 20 + 900 * 6 + 2 * 8;
    past[at + 2] = 0xFF;
    CHECK(!same.Read(past));
    uint32_t seed = 1;
    const auto next = [&] { return seed = seed * 1664525u + 1013904223u, seed >> 8; };
    for (int k = 0; k < 3000; k++) {
        std::vector<uint8_t> b = whole;
        for (unsigned n = next() % 4 + 1; n-- > 0;) b[next() % (next() % 3 ? 64 : b.size())] = static_cast<uint8_t>(next());
        if (next() % 4 == 0) b.resize(next() % b.size());
        GhostTrack g;
        if (!g.Read(b)) continue;
        g.EachBody([](uint32_t, int, const GhostBody &) {});
        for (size_t i = 0; i < g.frames.size() + 4; i += 7) g.EachShot(i, [](const GhostBody &) {});
        GhostSync s;
        s.Begin(g);
        for (int i = 0; i < 20; i++) s.Played(i, 0, {{1, 2, 3, 4}}, 0, i);
        s.Now(0);
    }
}

// The ghosts folder's files (port/ghost_files.h): what they carry after the track comes off, and a game finds its own
void Folder() {
    namespace files = port::ghost_files;
    const std::string track = "spkswitch ghost 1 game 3\ntrack", note = "Player: Someone (SO), traced\nScore: 5", replay = "the replay";
    std::vector<uint8_t> file(track.begin(), track.end());
    auto put = [&](const std::string &inside, const char *mark) {
        const uint64_t size = inside.size();
        file.insert(file.end(), inside.begin(), inside.end());
        for (int i = 0; i < 8; i++) file.push_back(static_cast<uint8_t>(size >> (8 * i)));
        file.insert(file.end(), mark, mark + 8);
    };
    std::vector<uint8_t> plain = file;
    CHECK(files::TakeExtras(plain).replay.empty() && plain == file);
    put(note, "SPKNOTES");
    put(replay, "SPKGHOST");
    put("places", "SPKJUMPS");
    const std::vector<uint8_t> whole = file;
    const files::Extras extras = files::TakeExtras(file);
    CHECK(extras.player == "Someone" && std::string(extras.replay.begin(), extras.replay.end()) == replay);
    CHECK(file == plain);
    // (damaged: a size past the file's start is left where it is, and no end of it reads outside)
    for (size_t n = 0; n < whole.size(); n++) {
        std::vector<uint8_t> cut(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(n));
        files::TakeExtras(cut);
        cut.assign(whole.end() - static_cast<std::ptrdiff_t>(n), whole.end());
        files::TakeExtras(cut);
    }
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "spelunk-ghost-test";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder / "1CC");
    for (const auto &[name, id] : {std::pair<std::string, std::string>{"1CC/B run.ghost", "game"}, {"A.ghost", "game"}, {"other.ghost", "game2"}, {"no.txt", "game"}}) {
        FILE *f = fopen((folder / name).string().c_str(), "wb");
        fprintf(f, "spkswitch ghost 1 %s 3\ntrack", id.c_str());
        fclose(f);
    }
    CHECK((files::Find(folder, "game") == std::vector<std::string>{"1CC/B run.ghost", "A.ghost"}));
    CHECK(files::Label("1CC/B run.ghost") == "B run" && files::Find(folder / "none", "game").empty());
    std::filesystem::remove_all(folder);
}

int main() {
    Damaged();
    Folder();
    Play a(1, 7);
    GhostTrack t;
    std::vector<int> ticks;
    for (int i = 0; i < 7000; i++) {
        a.Step();
        GhostTrack::Frame f;
        f.x = static_cast<int16_t>(a.tick % 240), f.y = static_cast<int16_t>(a.stage), f.there = a.stage >= 0;
        t.Add(a.stage, f, a.bodies, -1, a.since);
    }
    GhostTrack back;
    CHECK(back.Read(t.Write()) && back.Write() == t.Write());
    std::vector<uint8_t> broken = t.Write();
    broken.pop_back();
    CHECK(!GhostTrack().Read(broken));
    CHECK(!GhostTrack().Read({}));
    // (cut and gone on is the run without the cut)
    GhostTrack cut = t;
    cut.Cut(3001);
    CHECK(cut.frames.size() == 3001 && cut.starts.back().at < 3001 && GhostTrack().Read(cut.Write()));

    // Played beside it from the start, then from a state in the middle of a stage, then after a rewind
    for (int slow : {0, 5, 11}) {
        Play b(2, slow);
        GhostSync s;
        s.Begin(back);
        int right = 0, near = 0, shown = 0, n = 0;
        for (int i = 0; i < 5500; i++) {
            b.Step();
            s.Played(b.frame, b.stage, b.bodies, -1, b.since);
            if (b.stage < 0) continue;
            n++;
            if (const GhostTrack::Frame *f = s.Now(0)) {
                shown++;
                const int d = f->y == b.stage ? abs(f->x - b.tick % 240) : 99;
                right += d == 0;
                near += d <= 30 || d >= 210; // (half a second: its lead is that)
            }
        }
        printf("slow 1 in %d: shown %.1f%%, the very frame %.1f%%, within 30 %.1f%%\n", slow, 100.0 * shown / n, 100.0 * right / n, 100.0 * near / n);
        CHECK(shown > n * 98 / 100);
        CHECK(near > n * 97 / 100);
    }
    for (int from : {700, 1500, 2900, 4100}) {
        Play b(3, 0);
        while (b.frame < from) b.Step();
        GhostSync s;
        s.Begin(back);
        int after = -1;
        for (int i = 0; i < 300 && after < 0; i++) {
            b.Step();
            s.Played(b.frame + 100000, b.stage, b.bodies, -1, b.since);
            if (const GhostTrack::Frame *f = s.Now(0); f && f->y == b.stage && abs(f->x - b.tick % 240) <= 10) after = i;
        }
        printf("from frame %d: found after %d frames\n", from, after);
        CHECK(after >= 0 && after < 100);
    }
    // The stage's time: from its first frame on, through a rewind, a moment out of play, and a state put back
    {
        StageClock c;
        for (int i = 1; i <= 100; i++) c.Ran(i, i < 11 ? -1 : 0);
        CHECK(c.Since() == 89);
        c.Ran(51, 0); // (rewound)
        CHECK(c.Since() == 40);
        for (int i = 52; i < 60; i++) c.Ran(i, -1);
        CHECK(c.Since() == -1);
        c.Ran(60, 0);
        CHECK(c.Since() == 49);
        c.Ran(61, 1);
        CHECK(c.Since() == 0);
        c.Ran(30, 0); // (rewound into the stage before)
        CHECK(c.Since() == 19);
        c.Ran(5000, 3); // (a state of who knows where)
        CHECK(c.Since() == -1);
        c.Ran(5001, 4);
        CHECK(c.Since() == 0);
        c.Put(700, 2, 300);
        c.Ran(701, 2);
        CHECK(c.Since() == 301);
        c.Put(700, 2, -1);
        c.Ran(701, 2);
        CHECK(c.Since() == -1);
        // (the stage's first enemy: kept with a state, gone when rewound past; not known in a file that has the time alone)
        StageClock e;
        for (int i = 1; i <= 60; i++) {
            e.Ran(i, i < 11 ? -1 : 0);
            e.Look(i >= 15, i < 31 ? 100 + i : 200 + i, 50, i >= 40 ? static_cast<uint64_t>(i) : 0); // (there from 15, put in its place at 31)
        }
        CHECK(e.Since() == 49 && e.Entry() == 20 && !e.WantsLook());
        StageClock kept;
        kept.Put(900, 0, e.Keep());
        kept.Ran(901, 0);
        CHECK(kept.Since() == 50 && kept.Entry() == 20);
        kept.Put(900, 0, 49);
        CHECK(kept.Since() == 49 && kept.Entry() == -1 && !kept.WantsLook());
        e.Ran(30, 0);
        CHECK(e.Entry() == -1 && e.WantsLook());
        StageClock first; // (begun in the middle of a stage)
        first.Ran(9, 0);
        first.Ran(10, 0);
        CHECK(first.Since() == -1);
    }
    // A boss held this run's stage up for 15 s: the ghost is right again soon after
    {
        Play b(2, 0);
        b.held = 900;
        GhostSync s;
        s.Begin(back);
        int near = 0;
        for (int i = 0; i < 2850; i++) {
            b.Step();
            s.Played(b.frame, b.stage, b.bodies, -1, b.since);
            const GhostTrack::Frame *f = s.Now(0);
            if (i >= 1900) near += f && f->y == b.stage && (abs(f->x - b.tick % 240) <= 30 || abs(f->x - b.tick % 240) >= 210);
        }
        printf("held up 15 s: right again in %d of 950 frames\n", near);
        CHECK(near > 700);
    }
    // This run chose its ship ten seconds slower, the stage's time running: right from the first enemy on, and a piece too
    // (`stood`: things of the game before stand still behind the choice, which is no continue)
    for (const bool stood : {false, true}) for (const bool piece : {false, true}) {
        GhostTrack run;
        const auto body = [](int tick) { return std::vector<GhostBody>{{static_cast<int16_t>(tick % 200), 5, 20, 20}}; }; // (the same again and again: says little)
        for (int i = piece ? 300 : 0; i < 1500; i++) {
            GhostTrack::Frame f;
            f.there = 1;
            f.x = static_cast<int16_t>(i < 50 ? 500 + i : i); // (chosen elsewhere, then flown in)
            run.Add(0, f, i >= 100 ? body(i - 100) : std::vector<GhostBody>{}, 0, i, i >= 100 ? 50 : -1);
        }
        GhostTrack read;
        CHECK(read.Read(run.Write()) && read.entry == run.entry && run.entry == 50);
        GhostSync s;
        s.Begin(read);
        int right = 0;
        for (int i = 0; i < 2000; i++) {
            s.Played(5000 + i, 0, i >= 700 ? body(i - 700) : stood ? std::vector<GhostBody>{{7, 7, 9, 9}} : std::vector<GhostBody>{}, 0, i, i >= 700 ? 650 : -1, stood && i < 650 ? i + 1 : 0);
            const GhostTrack::Frame *f = s.Now(0);
            right += i >= 900 && f && abs(f->x - (i - 600)) <= 4;
        }
        printf("ten seconds slower at the start%s%s: right in %d of 1100 frames\n", piece ? ", a piece" : "", stood ? ", things standing behind" : "", right);
        CHECK(right >= 1095);
    }
    // Recorded in the middle of a stage only: seen there, and nowhere else, however the stage is reached
    {
        Play m(1, 0);
        GhostTrack part;
        while (m.frame < 2900) m.Step(); // (stage 1, its middle)
        for (int i = 0; i < 600; i++) {
            m.Step();
            GhostTrack::Frame f;
            f.x = static_cast<int16_t>(m.tick), f.y = static_cast<int16_t>(m.stage), f.there = 1;
            part.Add(m.stage, f, m.bodies, 1, m.since);
        }
        CHECK(part.FirstPlay() == 0 && GhostTrack::Midway(part.starts[0]) && part.mode == 1);
        CHECK(back.FirstPlay() == 1 && !GhostTrack::Midway(back.starts[1]));
        GhostTrack boot; // (a stage said at power on, with no ship)
        for (int i = 0; i < 90; i++) {
            GhostTrack::Frame f;
            f.there = i >= 60;
            boot.Add(i < 30 ? 59 : i < 40 ? -1 : 0, f, {});
        }
        CHECK(boot.FirstPlay() == 2 && boot.starts[2].at == 40);
        GhostTrack again;
        CHECK(again.Read(part.Write()) && again.mode == 1);
        const int first = part.frames.front().x, last = part.frames.back().x;
        for (int mode : {1, 2}) {
            Play b(2, 0);
            GhostSync s;
            s.Begin(again);
            int in = 0, right = 0, wrong = 0;
            for (int i = 0; i < 6500; i++) {
                b.Step();
                s.Played(b.frame, b.stage, b.bodies, mode, b.since);
                const bool here = b.stage == 1 && b.tick >= first && b.tick <= last;
                in += here;
                if (const GhostTrack::Frame *f = s.Now(0)) (here && abs(f->x - b.tick) <= 3 ? right : wrong)++;
            }
            printf("a piece of stage 2, mode %d: its %d frames, shown right %d, elsewhere %d\n", mode, in, right, wrong);
            CHECK(wrong == 0);
            CHECK(mode == 1 ? right > in * 9 / 10 : right == 0);
        }
        // (put there: with the player from the first frame, before any enemy says so)
        GhostSync s;
        s.Begin(again);
        s.Put(777, -778, 1);
        s.Played(778, 1, {}, 1);
        CHECK(s.Now(0) == &again.frames[0] && s.Now(30) == &again.frames[30]);
    }
    // A stage said to begin with enemies there and no ship: a continue in its middle, not a beginning
    {
        StageClock c;
        for (int i = 0; i < 100; i++) {
            c.Ran(i, i < 50 ? -1 : 0);
            c.Look(i >= 80, 100, 50, i >= 51 ? static_cast<uint64_t>(i) : 0);
        }
        CHECK(c.Since() == -1 && c.Entry() == -1);
        StageClock d; // (standing still: those of the game before)
        for (int i = 0; i < 100; i++) {
            d.Ran(i, i < 50 ? -1 : 0);
            d.Look(i >= 80, 100, 50, i >= 90 ? static_cast<uint64_t>(i) : 7);
        }
        CHECK(d.Since() == 49 && d.Entry() == 30);
    }
    // A new game after one over: the last one's enemies move on behind the choice of a ship, then the stage goes for a moment
    {
        StageClock c;
        for (int i = 0; i < 700; i++) {
            const bool out = i < 50 || (i >= 190 && i < 293) || (i >= 294 && i < 297);
            c.Ran(i, out ? -1 : 0);
            c.Look(i >= 320, 100, 50, i < 190 || i >= 600 ? static_cast<uint64_t>(i) : 0);
            if (i == 100) CHECK(c.Since() == -1);
        }
        CHECK(c.Since() == 406 && c.Entry() == 27);
    }
    // A stage without an enemy for a minute (one boss whose places are not known): a new ship is no flying in, and the ghost
    // stays by the stage's time when enemies come at last
    {
        StageClock c;
        GhostTrack t;
        for (int i = 0; i < 5000; i++) {
            GhostTrack::Frame f;
            f.there = i >= 100 && (i < 2500 || i >= 2600), f.x = 100;
            t.Add(i < 20 ? -1 : 0, f, i >= 3600 ? std::vector<GhostBody>{{static_cast<int16_t>(i % 200), 2, 3, 4}} : std::vector<GhostBody>{}, 1);
        }
        GhostSync s;
        s.Begin(t);
        CHECK(s.From(1) == 20);
        for (int i = 0; i < 4000; i++) {
            c.Ran(i, i < 10 ? -1 : 0);
            c.Look(i >= 100 && (i < 1500 || i >= 1600), 100, 50, i >= 3452 ? static_cast<uint64_t>(i) : 0);
            s.Played(i, i < 10 ? -1 : 0, {}, 1, c.Since(), c.Entry());
        }
        CHECK(c.Since() == 3989 && c.Entry() == -1 && s.Known() && s.Apart() == 10);
    }
    // A stage said for a moment before the real one: its play begins at the real one, where the ship flies in; why no ghost
    {
        GhostTrack t;
        for (int i = 0; i < 3000; i++) {
            GhostTrack::Frame f;
            f.there = i >= 400, f.x = static_cast<int16_t>(i < 900 ? 200 : 50);
            t.Add(i < 100 ? -1 : i < 500 ? 0 : i < 520 ? -1 : 0, f, i >= 1200 ? std::vector<GhostBody>{{static_cast<int16_t>(i % 200), 2, 3, 4}} : std::vector<GhostBody>{}, 1);
        }
        GhostSync s;
        s.Begin(t);
        CHECK(t.FirstPlay() == 3 && s.From(3) == 900);
        s.Put(10, 990, 0);
        CHECK(s.Missing(0, 1) == GhostSync::Why::Shown && s.Missing(1, 1) == GhostSync::Why::NotThisStage && s.Missing(0, 2) == GhostSync::Why::OtherMode);
        s.Put(10, 2990, 0);
        CHECK(s.Missing(0) == GhostSync::Why::Shown);
        s.Put(10, 3060, 0);
        CHECK(s.Missing(0) == GhostSync::Why::Over);
    }
    // The game stood still for 9 s in the middle of a stage (a continue asked for): right again quickly
    {
        Play a(1, 0), b(2, 0);
        GhostTrack track;
        for (int i = 0; i < 3500; i++) {
            a.Step();
            GhostTrack::Frame f;
            f.x = static_cast<int16_t>(a.tick), f.there = 1;
            track.Add(a.stage, f, a.bodies, -1, a.since);
        }
        GhostSync s;
        s.Begin(track);
        int64_t held = 0;
        int found = -1;
        for (int i = 0; i < 2400; i++) {
            if (i == 1200) held = 540, s.Held();
            b.Step();
            s.Played(b.frame + held, b.stage, b.bodies, -1, b.since + held);
            const GhostTrack::Frame *f = s.Now(0);
            if (i >= 1200 && found < 0 && f && abs(f->x - b.tick) <= 4) found = i - 1200;
        }
        printf("held up 9 s by a continue: right again after %d frames\n", found);
        CHECK(found >= 0 && found < 300);
    }
    // Shots, ships and bombs: kept and read back, what happened found from them; a stage number that does not say which stage
    {
        GhostTrack t;
        for (int i = 0; i < 1000; i++) {
            GhostTrack::Frame f;
            f.x = static_cast<int16_t>(i / 4), f.y = 200, f.there = i < 400 || i >= 460;
            f.y = i < 460 || i >= 490 ? 200 : 300, f.ships = i < 465 ? 3 : 2, // (counted as the next one is in)
            f.bombs = i < 200 ? 3 : i < 460 ? 2 : 3;
            std::vector<GhostBody> shots(static_cast<size_t>(i % 50), GhostBody{1, 2, 3, static_cast<int16_t>(i)});
            t.Add(0, f, {}, -1, -1, -1, shots);
        }
        t.ship = "Type B";
        GhostTrack r;
        CHECK(r.Read(t.Write()) && r.ship == "Type B" && r.Write() == t.Write());
        CHECK(r.bombed.size() == 1 && r.bombed[0].at == 200 && r.lost.size() == 1 && r.lost[0].at == 399 && r.lost[0].x == 99);
        CHECK(GhostTrack::Last(r.lost, 420, 60) == &r.lost[0] && !GhostTrack::Last(r.lost, 398, 60) && !GhostTrack::Last(r.lost, 500, 60));
        int n = 0, last = 0;
        r.EachShot(30, [&](const GhostBody &b) { n++, last = b.y1; });
        CHECK(n == 30 && last == 30);
        n = 0;
        r.EachShot(49, [&](const GhostBody &) { n++; });
        CHECK(n == static_cast<int>(GhostTrack::kMostShots));
        std::vector<uint8_t> cut = t.Write();
        cut.resize(cut.size() - 5);
        CHECK(!r.Read(cut));
        t.Cut(301);
        t.Events();
        CHECK(t.lost.empty() && t.bombed.size() == 1);
        for (bool same : {true, false}) {
            Play a(1, 0), b(2, 0);
            GhostTrack track;
            for (int i = 0; i < 2500; i++) {
                a.Step();
                GhostTrack::Frame f;
                f.x = static_cast<int16_t>(i), f.there = 1;
                track.Add(a.stage, f, a.bodies, -1, a.since);
            }
            GhostSync s;
            s.Begin(track, false);
            int first = -1;
            for (int i = 0; i < 2500; i++) {
                b.Step();
                std::vector<GhostBody> bodies = b.bodies;
                if (!same) for (GhostBody &q : bodies) q.x0 = static_cast<int16_t>(q.x0 + 1000);
                s.Played(b.frame, b.stage, bodies, -1, b.since);
                if (first < 0 && s.Now(0)) first = i;
            }
            printf("a stage not said by its number, %s: shown from frame %d\n", same ? "the same" : "another", first);
            CHECK(same ? first > 0 && first < 1200 : first < 0);
        }
    }
    // The player's level goes back to a checkpoint, or stands still for a continue (its stage said all along, or not while it
    // asks, or its time not known any more after): the ghost goes back, stands still, and is there again
    {
        const auto body = [](int tick) { return std::vector<GhostBody>{{static_cast<int16_t>(tick % 300), static_cast<int16_t>(tick / 300 * 7), 20, 20}, {static_cast<int16_t>(tick % 170), 90, 30, 95}}; };
        GhostTrack run;
        for (int i = 0; i < 9000; i++) {
            GhostTrack::Frame f;
            f.there = 1;
            f.x = static_cast<int16_t>(i);
            run.Add(0, f, body(i), 0, i, 0);
        }
        for (int how = 0; how < 4; how++) {
            GhostSync s;
            s.Begin(run);
            int64_t now = 100;
            int level = 0, since = 0, right = 0, seen = 0;
            const auto step = [&](int go, int stage, int gone, bool timed, bool count) {
                level += go;
                s.Played(now++, stage, body(level), 0, timed ? since : -1, timed ? 0 : -1, gone, how == 0 ? int64_t{level} * 3 : GhostSync::kNoPlace);
                since++;
                const GhostTrack::Frame *f = s.Now(0);
                if (count) seen++, right += f && abs(f->x - level) <= 8;
            };
            for (int i = 0; i < 4000; i++) step(1, 0, 0, true, true);
            for (int life = 0; life < 3; life++) {
                if (how == 0) { // (lost, a fade, back at the checkpoint)
                    for (int g = 1; g < 130; g++) step(1, 0, g, true, false);
                    level = 2500;
                    for (int g = 130; g < 210; g++) step(0, 0, g, true, false);
                } else {
                    for (int g = 1; g < 60; g++) step(1, 0, g, true, false);
                    for (int g = 60; g < 660; g++) step(0, how == 1 ? 0 : -1, g, true, false);
                }
                for (int i = 0; i < 1200; i++) step(1, 0, 0, how != 3, i >= 30);
            }
            static const char *const names[] = {"a checkpoint", "a continue", "a continue, out of the stage", "a continue, the time lost"};
            printf("%s: right in %d of %d frames\n", names[how], right, seen);
            CHECK(right >= seen * 99 / 100);
        }
    }
    // A game whose ship turns and whose stages are chosen on a map: a stage's end and the map say another stage (the list's own)
    // before the choice. Kept through a file; one with nothing said of it reads as not known; a run left on the map chose nothing
    {
        GhostTrack run, plain;
        const auto part = [&](int stage, int picture, int level, int frames, bool there, int faces) {
            for (int i = 0; i < frames; i++) {
                GhostTrack::Frame f;
                f.there = there, f.level = static_cast<uint8_t>(level), f.faces = static_cast<int8_t>(faces);
                run.Add(stage | (picture + 1) << 8, f, {}, -1, i);
                f.level = 0, f.faces = 0;
                plain.Add(stage | (picture + 1) << 8, f, {}, -1, i);
            }
        };
        part(0, 0, 0, 130, true, 1), part(0, 4, 1, 7000, true, -1);  // (the map, then C-1)
        part(1, 1, 0, 1900, true, 1), part(1, 5, 31, 7000, true, 1); // (a long wait on the map, then C-2)
        part(2, 2, 0, 1900, true, 1);                                // (left on the map)
        GhostTrack r, p;
        CHECK(r.Read(run.Write()) && r.Write() == run.Write() && p.Read(plain.Write()));
        CHECK(r.frames[5].faces == 1 && r.frames[500].faces == -1 && r.frames[500].there == 1 && p.frames[500].faces == 0 && p.frames[500].there == 1);
        CHECK(r.Chose(0).picture == 4 && r.Chose(0).level == 1 && r.Chose(1).picture == 5 && r.Chose(1).level == 31);
        CHECK(p.Chose(0).picture == 4 && p.Chose(0).level == 0 && r.Chose(2).picture == -1 && r.Chose(3).picture == -1);
    }
    // By the game's own time (GhostTrack::level, steps): the ghost is where the player's level is, whatever slows either down, however
    // long either's bosses and stage ends take, over rewinds and states; no enemy alike is needed
    {
        struct Run { // (a stage: the level moves 1000 steps, stands for a boss, moves 500 more, stands for the end, both as long as it takes)
            int slow, boss, tally;
            int stage = 0, level = 0, stood = 0, steps = 0, frame = 0, since = 0;
            bool Boss() const { return level == 1000 && stood > 0; }
            void Step() {
                frame++, since++;
                if (slow && frame / 50 % 2 == 0 && frame % slow != 0) return;
                steps++;
                const int most = level == 1000 ? boss : level == 1500 ? tally : 0;
                if (stood < most) { stood++; return; }
                stood = 0;
                if (++level > 1500) level = 0, stage++, since = 0;
            }
            void Time(int32_t *w) const { w[0] = stage * 7 % 3 * 100000 + level * 256, w[1] = steps & 0xFFFF; }
        };
        for (int kind = 0; kind < 6; kind++) {
            Run theirs{kind & 1 ? 3 : 0, 700, 200}, ours{kind & 1 ? 0 : 3, kind < 2 ? 1500 : kind < 4 ? 90 : 700, kind < 2 ? 40 : 900};
            GhostTrack track, read;
            std::vector<Run> at;
            const auto seen = [](const Run &r) { GhostTrack::Frame f; f.there = 1, f.x = static_cast<int16_t>(r.level / 8), f.y = static_cast<int16_t>(r.stage); return f; };
            for (int i = 0; i < 12000; i++) {
                int32_t w[2];
                theirs.Step();
                theirs.Time(w);
                at.push_back(theirs);
                track.Add(theirs.stage, seen(theirs), {}, -1, theirs.since, 0, {}, w);
            }
            CHECK(read.Read(track.Write()) && read.Clocked() && read.Write() == track.Write());
            GhostSync sync;
            sync.Begin(read);
            int wrong = 0, count = 0, back = 0;
            std::vector<Run> states;
            for (int i = 0; i < 12000 && ours.stage < 3; i++) {
                int32_t w[2];
                if (i % 3000 == 2999) { // (a rewind of ten seconds; every other one is a state from long before)
                    ours = states[states.size() - (i % 6000 == 5999 ? 2500 : 600)], back++;
                }
                ours.Step();
                ours.Time(w);
                states.push_back(ours);
                sync.Played(ours.frame, ours.stage, {}, -1, ours.since, 0, 0, GhostSync::kNoPlace, w);
                if (i < 3) continue; // (level 0: their run was past it in its first frame)
                count++;
                const int64_t g = sync.At(0);
                if (!sync.Known() || g < 0 || g >= static_cast<int64_t>(at.size())) { wrong++; continue; }
                const Run &r = at[static_cast<size_t>(g)];
                // (the same place in the level; in a stand as many steps in, or waiting at its own stand's end)
                const int most = ours.level == 1000 ? theirs.boss : theirs.tally;
                if (r.stage != ours.stage || r.level != ours.level || std::abs(r.stood - std::min(ours.stood, most)) > (back ? 4000 : 1)) wrong++;
            }
            printf("by the level's time, kind %d: %d wrong of %d\n", kind, wrong, count);
            CHECK(wrong == 0 && count > 3000);
        }
    }
    // (a recording begun and ended while the level stood: not seen in the part it does not have, on time in the rest; and
    // the game's count of steps starting over in the middle of a boss, theirs or ours)
    {
        const auto level = [](int t) { return t < 500 ? t / 100 : t < 1500 ? 5 : t < 1600 ? 6 : 7; }; // (100 frames a place, a boss of 1000, then the end)
        const auto run = [&](int from, int to, int off, int ourOff, int start, int longer = 0) { // (longer: how much later in its stage its recorder came here than we did)
            GhostTrack track;
            for (int t = from; t < to; t++) {
                const int32_t w[2] = {level(t), (t + off) & 0xFFFF};
                GhostTrack::Frame f;
                f.there = 1;
                track.Add(0, f, {}, -1, t, 0, {}, w);
            }
            if (from) track.into = from + longer;
            GhostSync sync;
            sync.Begin(track);
            std::vector<int> at;
            for (int t = 0; t < 2000; t++) {
                if (t < start) { at.push_back(-1); continue; }
                const int32_t w[2] = {level(t), (t + ourOff) & 0xFFFF};
                sync.Played(10 + t, 0, {}, -1, t, 0, 0, GhostSync::kNoPlace, w);
                at.push_back(sync.Known() ? static_cast<int>(sync.At(0)) : -1);
            }
            return at;
        };
        const auto wrong = [](const std::vector<int> &at, int from, int to, int first) {
            int n = 0;
            for (int t = 0; t < 2000; t++) if (t >= first) n += std::abs((t >= from && t < to ? t - from : -1) - at[static_cast<size_t>(t)]) > ((t >= from && t < to) ? 1 : 0);
            return n;
        };
        CHECK(wrong(run(0, 1900, 0, 0, 0), 0, 1900, 0) == 0);
        CHECK(wrong(run(0, 1000, 0, 0, 0), 0, 1000, 0) == 0);                    // (its run ended at the boss)
        CHECK(wrong(run(0, 1900, 65536 - 900, 0, 0), 0, 1900, 0) == 0);          // (their steps start over at the boss)
        CHECK(wrong(run(0, 1900, 0, 65536 - 900, 0), 0, 1900, 0) <= 1);          // (ours)
        const std::vector<int> cut = run(296, 1900, 0, 0, 0);                    // (begun 4 frames before the next place)
        CHECK(std::all_of(cut.begin(), cut.begin() + 300, [](int a) { return a < 0; }) && wrong(cut, 296, 1900, 300) == 0);
        for (const int longer : {-150, 60, 743}) CHECK(run(296, 1900, 0, 0, 0, longer) == cut);  // (as slow or as fast as its player was)
        CHECK(wrong(run(230, 1900, 0, 0, 230), 230, 1900, 230) == 0);            // (put on its first frame: seen from there on)
    }
    // (a boss with a scroll that goes round behind it, a little beside its last time each time round; ours shorter, as long, longer. In step
    // up to theirs' end or ours, then waiting there, never going round again; then on time after it)
    for (const int ours : {700, 1500, 1503, 4000}) {
        const auto level = [](int t, int boss) { return t < 1000 ? t * 256 : t < 1000 + boss ? 1000000 + (t - 1000) * 256 % 61517 : 3000000 + (t - boss) * 256; };
        GhostTrack track;
        for (int t = 0; t < 4000; t++) {
            const int32_t w[2] = {level(t, 1500), t};
            GhostTrack::Frame f;
            f.there = 1;
            track.Add(0, f, {}, -1, t, 0, {}, w);
        }
        GhostSync sync;
        sync.Begin(track);
        int wrong = 0, back = 0;
        int64_t was = 0;
        for (int t = 0; t < 2000 + ours; t++) {
            // (ours comes to the boss in another part of a scroll's step)
            const int32_t w[2] = {level(t, ours) + 90, t};
            sync.Played(10 + t, 0, {}, -1, t, 0, 0, GhostSync::kNoPlace, w);
            const int64_t g = sync.At(0), want = t < 1000 + ours ? std::min(t, 2499) : t - ours + 1500;
            // (shorter: which time round it is at the boss' end it cannot know before; longer: it may wait out to a round before the end)
            wrong += !sync.Known() || std::abs(g - want) > (t >= 2240 && t < 1000 + ours ? 260 : 2);
            back += t && g < was - 1;
            was = g;
        }
        printf("a boss with a scroll that goes round, ours %d of 1500: %d wrong, back %d\n", ours, wrong, back);
        CHECK(wrong <= (ours < 1500 ? 14 : 3) && back == 0); // (a jump ahead is believed after 12 frames)
    }
    // (a level's word that goes on while its enemies wait: from 1000 on they come 100 frames later than it says. The ghost goes to
    // them within some seconds, once, and back when the word is right again; the same wave over and over moves it nowhere)
    for (const bool same : {false, true}) {
        const auto wave = [&](int t) {
            std::vector<GhostBody> v;
            for (int i = 0; i < 4; i++) {
                const int k = t / 60 - i, age = t - k * 60;
                if (k < 0) continue;
                const int x = same ? 100 : (k * 7919) % 223, y = age * (same ? 1 : 1 + k % 3), size = same ? 16 : 10 + k * 31 % 23;
                v.push_back({static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(x + size), static_cast<int16_t>(y + size)});
            }
            return v;
        };
        GhostTrack track;
        for (int t = 0; t < 5000; t++) {
            const int32_t w[2] = {t * 256, t};
            GhostTrack::Frame f;
            f.there = 1;
            track.Add(0, f, wave(t), -1, t, 0, {}, w);
        }
        CHECK(track.Read(track.Write())); // (as from a file: its moments at hand)
        GhostSync sync;
        sync.Begin(track);
        int wrong = 0, moves = 0;
        int64_t was = 0;
        for (int t = 0; t < 4500; t++) {
            const int late = t >= 1000 && t < 3000 ? 100 : 0; // (what the enemies are behind the word)
            const int32_t w[2] = {t * 256, t};
            sync.Played(10 + t, 0, wave(t - late), -1, t, 0, 0, GhostSync::kNoPlace, w);
            const int64_t off = sync.At(0) - t;
            const bool settled = t < 1000 || (t >= 1600 && t < 3000) || t >= 3600;
            wrong += !sync.Known() || (settled && std::abs(off + (same ? 0 : late)) > 4);
            moves += off != was;
            was = off;
        }
        printf("enemies later than the level's word, %s: %d wrong, moved %d times\n", same ? "all waves the same" : "each wave its own", wrong, moves);
        CHECK(wrong == 0 && moves == (same ? 0 : 2));
    }
    // A new game or the same one continued (NewGame): out of play for `out` frames, back at `at` of a level that begins at `starts`,
    // its place still the last one's for `stale` frames
    const auto again = [](int64_t starts, int64_t left, int64_t at, int out, int stale, int stage = 0, bool flicker = false, bool clocked = true, int least = 120) {
        NewGame game;
        game.Begin(least);
        int said = 0;
        const auto run = [&](int s, int64_t from, int n, int64_t since, int64_t entry) {
            for (int i = 0; i < n; i++) {
                const int32_t v = static_cast<int32_t>(from + i / 10);
                said += game.Ran(s, clocked ? &v : nullptr, since < 0 ? -1 : since + i, entry);
            }
        };
        run(-1, 0, 500, -1, -1);
        run(1, 5000, 50, 0, -1); // (the attract show's place)
        run(1, starts, static_cast<int>(left - starts) * 10, 0, 60);
        CHECK(said == 0);
        run(-1, left, out, -1, -1);
        if (flicker) run(0, left, 80, 0, -1), run(-1, left, 300, -1, -1);
        const bool begun = at == starts;
        if (stale) run(stage, left, stale, 0, -1);
        run(stage, at, 2000, clocked || begun ? 0 : -1, begun ? 60 : -1);
        return said;
    };
    CHECK(again(0, 314, 314, 1215, 0, 1) == 0);           // (Ketsui, continued)
    CHECK(again(0, 314, 0, 412, 0, 1) == 1);              // (... begun again)
    CHECK(again(39, 92, 79, 133, 0, 1, false, true, 300) == 0);             // (Gun Frontier, from its checkpoint)
    CHECK(again(39, 92, 39, 447, 0, 1, true, true, 300) == 1);       // (... begun again: in a stage for a moment behind the title)
    CHECK(again(0, 202, 0, 185, 110, 1) == 1);            // (Futari: the last game's place for a while yet)
    CHECK(again(0, 314, 0, 412, 900, 1) == 1);            // (Ketsui IKD: for longer)
    CHECK(again(0, 314, 0, 30, 0, 1) == 0);               // (a ship lost)
    CHECK(again(0, 500, 0, 400, 0, 0) == 1);              // (lost in stage 2, begun again in stage 1)
    CHECK(again(0, 500, 0, 400, 0, 2) == 0);              // (the next stage)
    CHECK(again(0, 300, 200, 400, 0, 1, false, false) == 0); // (no word of the level: the stage's time says it goes on)
    CHECK(again(0, 300, 0, 400, 0, 1, false, false) == 1);
    { // (a title seen, in the games that say so; not one before the first game)
        NewGame game;
        game.Begin(120);
        int said = 0;
        const auto run = [&](int s, int n, bool title) { for (int i = 0; i < n; i++) { if (title) game.Title(); said += game.Ran(s, nullptr, -1, -1); } };
        run(-1, 500, true), run(0, 3000, false), run(-1, 400, false), run(0, 3000, false);
        CHECK(said == 0);
        run(-1, 400, true), run(0, 3000, false);
        CHECK(said == 1);
    }
    printf(failed ? "ghost: %d FAILED\n" : "ghost: all passed\n", failed);
    return failed != 0;
}
