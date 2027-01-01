// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Arcade Laoban. Part of spelunkomp.
//
// The ghost: another run's ship shown over the one being played, to follow and learn from.
//
//   GhostTrack   that run, small and with nothing of the game's in it: the ship's place and buttons each frame, where
//                stages began, every few frames where the enemies were (their hit boxes' corners) and the ship's shots, the
//                ships and bombs left, and which ship it is
//   GhostSync    which of its frames belongs to the one being played: the stage's time says it (the frames since the
//                stage began, in both runs), and the enemies set it right as it drifts: they come at the same moments of
//                a stage, so each one found where the track has one says how far apart the two runs are. The enemies
//                alone do not do: the same wave comes again later in a stage. Outside what the track recorded there is
//                no ghost. From the game it needs only Game::hitBoxes and Game::stage
//
// No game state is written: whatever shows the ghost, the game plays the same.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <deque>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace spelunk {

struct GhostBody {
    int16_t x0, y0, x1, y1;
};

// (enemies as one number, each added to those before it)
inline uint64_t GhostMix(uint64_t mix, const GhostBody &b) {
    uint64_t k = 0;
    std::memcpy(&k, &b, sizeof b);
    return ((mix ^ k) + 1) * 0x9E3779B97F4A7C15ull | 1;
}

class GhostTrack {
public:
    static constexpr uint32_t kVersion = 5, kEvery = 4, kShotsEvery = 2; // (the enemies, the shots kept each so many frames)
    static constexpr size_t kMostBodies = 24, kMostShots = 32;
    struct Frame {
        int16_t x = 0, y = 0;
        uint8_t buttons = 0, there = 0;
        int8_t ships = -1, bombs = -1; // (left, as the game counts them; -1: not known)
        int8_t faces = 0;              // (a game whose ship turns: -1 to the left, 1 to the right; 0: not known)
        uint8_t level = 0;             // (a game whose stages are chosen: the level chosen for this one, from 1; 0: none, or not known)
    };
    struct Start {
        uint32_t at = 0;
        int32_t stage = -1;
    };
    std::vector<Frame> frames;
    std::vector<Start> starts; // (Game::stage's changes: -1 too, out of play)
    int32_t into = -1;         // (its first frame in play already: how many frames after that stage began; -1: not known)
    int32_t entry = -1;        // (... and when the ship flew in there, StageClock::Entry, counted as `into`; -1: not known)
    int32_t mode = -1;         // (Game::mode as it was played; -1: the game has one, or a track from before it was kept)

    std::string ship;          // (which one, by its name: "Type B, Laser"; empty: not known)
    // What happened, worked out from the frames (Events): ships lost, where, and bombs used
    struct Event {
        uint32_t at;
        int16_t x, y;
    };
    std::vector<Event> lost, bombed;
    // The game's own time, each frame (a run of a game where it is known; else empty): how far the level has come (Game's
    // scroll or stage timer), and the steps the game has taken (none in a frame that slowdown swallows). By these the ghost
    // is where the player is in the LEVEL, however long either took to get there
    std::vector<int32_t> level, steps;
    bool Clocked() const { return !frames.empty() && level.size() == frames.size() && steps.size() == frames.size(); }

    void Clear() { *this = GhostTrack(); }
    bool Empty() const { return frames.empty(); }
    // The next frame of the run
    void Add(int stage, const Frame &f, const std::vector<GhostBody> &bodies, int playMode = -1, int64_t since = -1, int64_t shipIn = -1, const std::vector<GhostBody> &shots = {}, const int32_t *time = nullptr) {
        const uint32_t at = static_cast<uint32_t>(frames.size());
        if (at == 0) into = stage >= 0 ? static_cast<int32_t>(since) : -1;
        if (starts.empty() || starts.back().stage != stage) starts.push_back({at, stage});
        if (starts.size() == 1 && stage >= 0 && shipIn >= 0) entry = static_cast<int32_t>(shipIn);
        if (stage >= 0 && playMode >= 0) { // (the one played the longest: it may be chosen after its first stage is said to be on)
            mode = Longest(m_modes, playMode);
        }
        if (time && level.size() == frames.size()) level.push_back(time[0]), steps.push_back(time[1]);
        frames.push_back(f);
        if (at % kEvery == 0) {
            const size_t n = stage < 0 ? 0 : std::min(bodies.size(), kMostBodies);
            m_counts.push_back(static_cast<uint8_t>(n));
            m_bodies.insert(m_bodies.end(), bodies.begin(), bodies.begin() + static_cast<std::ptrdiff_t>(n));
        }
        if (at % kShotsEvery == 0) { // (too many: some of them, from all over)
            const size_t all = stage < 0 ? 0 : shots.size(), n = std::min(all, kMostShots);
            m_shotCounts.push_back(static_cast<uint8_t>(n));
            for (size_t i = 0; i < n; i++) m_shots.push_back(shots[i * all / n]);
        }
    }
    // Which ship it is now, by its name, asked every so often in play: the one flown the longest is kept
    void Flies(const std::string &name) {
        if (!name.empty()) ship = Longest(m_ships, name);
    }
    // The shots at its frame `at` (the last kept)
    template <class F> void EachShot(size_t at, F &&f) const {
        const size_t i = at / kShotsEvery;
        if (i + 1 >= m_shotAt.size()) return;
        for (size_t s = m_shotAt[i]; s < m_shotAt[i + 1]; s++) f(m_shots[s]);
    }
    // To be shown (after Read, or the last Add)
    void Events() {
        lost.clear();
        bombed.clear();
        m_shotAt.assign(1, 0);
        for (uint8_t n : m_shotCounts) m_shotAt.push_back(m_shotAt.back() + n);
        const auto jumps = [&](size_t i) { return !frames[i].there || std::abs(frames[i].x - frames[i - 1].x) + std::abs(frames[i].y - frames[i - 1].y) > 24; };
        size_t start = 0, seen = 0; // (seen: the last frame its ship was there before it was gone, or put elsewhere)
        bool any = false;
        for (size_t i = 1; i < frames.size(); i++) {
            while (start + 1 < starts.size() && starts[start + 1].at <= i) start++;
            if (frames[i - 1].there && jumps(i)) seen = i - 1, any = true;
            const Frame &a = frames[i - 1], &b = frames[i];
            if (starts.empty() || starts[start].stage < 0 || starts[start].at == i) continue;
            // (the count goes down as it is hit, or only as the next one comes in; one gone at a time, else it is a new game)
            if (a.ships > 0 && b.ships == a.ships - 1) {
                const size_t at = any && i - seen <= kLostFor ? seen : i;
                if (lost.empty() || at > lost.back().at + 30) lost.push_back({static_cast<uint32_t>(at), frames[at].x, frames[at].y});
            }
            if (a.bombs > 0 && b.bombs == a.bombs - 1 && b.there) bombed.push_back({static_cast<uint32_t>(i), b.x, b.y});
        }
    }
    // The last of them not after `at`, no more than `within` frames ago; null: none
    static const Event *Last(const std::vector<Event> &events, int64_t at, int64_t within) {
        const auto it = std::upper_bound(events.begin(), events.end(), at, [](int64_t a, const Event &e) { return a < static_cast<int64_t>(e.at); });
        return it == events.begin() || at - static_cast<int64_t>(std::prev(it)->at) > within ? nullptr : &*std::prev(it);
    }
    // The run went back to its frame `count` (a recording rewound): what came after is gone
    void Cut(size_t count) {
        if (count >= frames.size()) return;
        frames.resize(count);
        if (level.size() > count) level.resize(count), steps.resize(count);
        while (!starts.empty() && starts.back().at >= count) starts.pop_back();
        while (m_counts.size() > (count + kEvery - 1) / kEvery) {
            m_bodies.resize(m_bodies.size() - m_counts.back());
            m_counts.pop_back();
        }
        while (m_shotCounts.size() > (count + kShotsEvery - 1) / kShotsEvery) {
            m_shots.resize(m_shots.size() - m_shotCounts.back());
            m_shotCounts.pop_back();
        }
    }
    // Where its play begins: the first stage in `starts` that it plays; -1: none. Its first frame in play already
    // (Midway): the recording began somewhere in the stage, and that is not where the stage does
    int FirstPlay() const {
        for (size_t i = 0; i < starts.size(); i++) {
            if (Plays(i)) return static_cast<int>(i);
        }
        return -1;
    }
    // A stage begun that its ship is in, and not one said for a moment only (a board just switched on, a title: from memory
    // not cleared yet, or a stage before the ship is chosen), the same begun again later for longer
    static constexpr size_t kInPassing = 10;
    bool Plays(size_t i) const {
        if (starts[i].stage < 0) return false;
        const size_t end = End(i);
        if (end - starts[i].at < kInPassing && !Midway(starts[i])) return false; // (the number passed over, between two stages or as the last is over)
        if (end - starts[i].at < kShort) {
            for (size_t j = i + 1; j < starts.size(); j++) {
                if (starts[j].stage >= 0 && (starts[j].stage & 255) == (starts[i].stage & 255) && End(j) - starts[j].at > end - starts[i].at) return false;
            }
        }
        for (size_t at = starts[i].at; at < end; at++) {
            if (frames[at].there) return true;
        }
        return false;
    }
    static constexpr size_t kLeastChosen = 2400; // (longer than a stage's end and the map before the next one)
    // A game whose stages are chosen on a map: what this run chose for its stage `n` (from 0): which one (Game::stagePicture,
    // -1: not known) and its level. It is the one it was in the longest: before the choice the game says another
    struct Choice {
        int picture = -1, level = 0;
    };
    Choice Chose(int n) const {
        Choice c;
        size_t longest = kLeastChosen;
        for (size_t i = 0; i < starts.size(); i++) {
            if (starts[i].stage < 0 || (starts[i].stage & 255) != n || End(i) - starts[i].at < longest) continue;
            longest = End(i) - starts[i].at;
            c = {(starts[i].stage >> 8) - 1, frames[End(i) - 1].level};
        }
        return c;
    }
    size_t End(size_t i) const { return i + 1 < starts.size() ? starts[i + 1].at : frames.size(); }
    static bool Midway(const Start &s) { return s.at == 0; }
    int StageAt(size_t at) const {
        int stage = -1;
        for (const Start &s : starts) {
            if (s.at > at) break;
            stage = s.stage;
        }
        return stage;
    }
    template <class F> void EachBody(F &&f) const {
        size_t b = 0, start = 0;
        for (size_t i = 0; i < m_counts.size(); i++) {
            const uint32_t at = static_cast<uint32_t>(i) * kEvery;
            while (start + 1 < starts.size() && starts[start + 1].at <= at) start++;
            for (int n = m_counts[i]; n-- > 0;) f(at, starts[start].stage, m_bodies[b++]);
        }
    }

    // The enemies kept at the moment `i` (its frame i * kEvery): the first of them and how many (after Read; for tests)
    size_t Moments() const { return m_bodyAt.empty() ? 0 : m_bodyAt.size() - 1; }
    std::pair<const GhostBody *, size_t> Bodies(size_t i) const { return {m_bodies.data() + m_bodyAt[i], m_bodyAt[i + 1] - m_bodyAt[i]}; }

    // As bytes, for a file (compress it: it packs well), and back; false: not one, or broken
    std::vector<uint8_t> Write() const {
        std::vector<uint8_t> out;
        const auto put = [&](const void *p, size_t n) { out.insert(out.end(), static_cast<const uint8_t *>(p), static_cast<const uint8_t *>(p) + n); };
        const uint32_t head[5] = {kVersion, static_cast<uint32_t>(frames.size()), static_cast<uint32_t>(starts.size()),
                                  static_cast<uint32_t>(m_counts.size()), static_cast<uint32_t>(m_bodies.size())};
        put(head, sizeof head);
        // (each column by itself, the places as steps: what a ship does packs to little)
        int16_t x = 0, y = 0;
        for (const Frame &f : frames) { const int16_t d = static_cast<int16_t>(f.x - x); put(&d, 2); x = f.x; }
        for (const Frame &f : frames) { const int16_t d = static_cast<int16_t>(f.y - y); put(&d, 2); y = f.y; }
        for (const Frame &f : frames) put(&f.buttons, 1);
        for (const Frame &f : frames) { // (what is said of the ship there in the same byte: an older reader sees that it is there)
            const uint8_t b = static_cast<uint8_t>(!f.there ? 0 : 1 | (f.faces ? 2 : 0) | (f.faces < 0 ? 4 : 0) | std::min<int>(f.level, 31) << 3);
            put(&b, 1);
        }
        for (const Start &s : starts) { put(&s.at, 4); put(&s.stage, 4); }
        put(m_counts.data(), m_counts.size());
        for (const GhostBody &b : m_bodies) put(&b, sizeof b);
        put(&mode, 4);
        put(&into, 4);
        put(&entry, 4);
        for (const Frame &f : frames) put(&f.ships, 1);
        for (const Frame &f : frames) put(&f.bombs, 1);
        const uint32_t more[3] = {static_cast<uint32_t>(m_shotCounts.size()), static_cast<uint32_t>(m_shots.size()), static_cast<uint32_t>(ship.size())};
        put(more, sizeof more);
        put(ship.data(), ship.size());
        put(m_shotCounts.data(), m_shotCounts.size());
        for (int16_t GhostBody::*c : {&GhostBody::x0, &GhostBody::y0, &GhostBody::x1, &GhostBody::y1}) {
            for (const GhostBody &b : m_shots) put(&(b.*c), 2);
        }
        const uint32_t timed = Clocked() ? 1 : 0;
        put(&timed, 4);
        for (const std::vector<int32_t> *v : {&level, &steps}) { // (as steps from frame to frame: they pack to nothing)
            uint32_t was = 0;
            for (size_t i = 0; timed && i < v->size(); i++) { const uint32_t d = static_cast<uint32_t>((*v)[i]) - was; put(&d, 4); was += d; }
        }
        return out;
    }
    bool Read(const std::vector<uint8_t> &in) {
        Clear();
        uint32_t head[5];
        size_t at = 0;
        const auto get = [&](void *p, size_t n) {
            if (n > in.size() - at) return false;
            if (n) std::memcpy(p, &in[at], n);
            at += n;
            return true;
        };
        if (!get(head, sizeof head) || head[0] < 1 || head[0] > kVersion) return false;
        const uint64_t want = sizeof head + uint64_t{head[1]} * 6 + uint64_t{head[2]} * 8 + head[3] + uint64_t{head[4]} * sizeof(GhostBody) + (head[0] >= 3 ? 12 : head[0] == 2 ? 8 : 0);
        if ((head[0] >= 4 ? want + uint64_t{head[1]} * 2 + 12 > in.size() : want != in.size()) || head[3] != (uint64_t{head[1]} + kEvery - 1) / kEvery || (head[1] && !head[2])) return false;
        frames.resize(head[1]);
        int16_t x = 0, y = 0, d = 0;
        for (Frame &f : frames) { get(&d, 2); f.x = x = static_cast<int16_t>(x + d); }
        for (Frame &f : frames) { get(&d, 2); f.y = y = static_cast<int16_t>(y + d); }
        for (Frame &f : frames) get(&f.buttons, 1);
        for (Frame &f : frames) {
            uint8_t b = 0;
            get(&b, 1);
            f.there = b & 1;
            f.faces = static_cast<int8_t>(b & 2 ? b & 4 ? -1 : 1 : 0);
            f.level = static_cast<uint8_t>(b >> 3);
        }
        starts.resize(head[2]);
        for (Start &s : starts) { get(&s.at, 4); get(&s.stage, 4); }
        m_counts.resize(head[3]);
        get(m_counts.data(), m_counts.size());
        size_t all = 0;
        for (uint8_t n : m_counts) all += n;
        bool ok = all == head[4] && (starts.empty() || starts[0].at == 0);
        for (size_t i = 1; i < starts.size(); i++) ok = ok && starts[i].at > starts[i - 1].at;
        ok = ok && (starts.empty() || starts.back().at < frames.size()); // (a file may be anyone's: no stage begins past its end)
        m_bodies.resize(head[4]);
        for (GhostBody &b : m_bodies) get(&b, sizeof b);
        if (head[0] >= 2) get(&mode, 4), get(&into, 4);
        if (head[0] >= 3) get(&entry, 4);
        if (ok && head[0] >= 4) {
            uint32_t more[3] = {};
            for (Frame &f : frames) get(&f.ships, 1);
            for (Frame &f : frames) get(&f.bombs, 1);
            get(more, sizeof more);
            const uint64_t rest = uint64_t{more[0]} + uint64_t{more[1]} * sizeof(GhostBody) + more[2], left = in.size() - at;
            uint32_t timed = 0;
            if (head[0] >= 5 && left >= rest + 4) std::memcpy(&timed, &in[at + static_cast<size_t>(rest)], 4);
            ok = more[0] == (uint64_t{head[1]} + kShotsEvery - 1) / kShotsEvery && left == rest + (head[0] < 5 ? 0 : timed ? 4 + uint64_t{head[1]} * 8 : 4);
            if (ok) {
                ship.resize(more[2]);
                get(ship.data(), ship.size());
                m_shotCounts.resize(more[0]);
                get(m_shotCounts.data(), m_shotCounts.size());
                m_shots.resize(more[1]);
                for (int16_t GhostBody::*c : {&GhostBody::x0, &GhostBody::y0, &GhostBody::x1, &GhostBody::y1}) {
                    for (GhostBody &b : m_shots) get(&(b.*c), 2);
                }
                size_t shots = 0;
                for (uint8_t n : m_shotCounts) shots += n;
                ok = shots == m_shots.size();
                if (timed) {
                    get(&timed, 4);
                    for (std::vector<int32_t> *v : {&level, &steps}) {
                        uint32_t was = 0, d = 0;
                        v->resize(head[1]);
                        for (int32_t &x : *v) { get(&d, 4); was += d; x = static_cast<int32_t>(was); }
                    }
                }
            }
        }
        if (!ok) {
            Clear();
            return false;
        }
        Events();
        m_bodyAt.assign(1, 0);
        for (uint8_t n : m_counts) m_bodyAt.push_back(m_bodyAt.back() + n);
        return ok;
    }

private:
    static constexpr size_t kShort = 600;
    std::vector<uint8_t> m_counts;
    std::vector<GhostBody> m_bodies;
    std::vector<size_t> m_bodyAt; // (each moment's first, for Bodies)
    static constexpr size_t kLostFor = 300; // (a ship lost comes in again within so many frames)
    template <class T> static T Longest(std::vector<std::pair<T, uint32_t>> &seen, const T &now) {
        auto it = std::find_if(seen.begin(), seen.end(), [&](const auto &m) { return m.first == now; });
        if (it == seen.end()) it = seen.insert(it, {now, 0u});
        it->second++;
        return std::max_element(seen.begin(), seen.end(), [](const auto &a, const auto &b) { return a.second < b.second; })->first;
    }
    std::vector<std::pair<int, uint32_t>> m_modes; // (each mode, each ship, how often seen)
    std::vector<std::pair<std::string, uint32_t>> m_ships;
    std::vector<uint8_t> m_shotCounts;
    std::vector<GhostBody> m_shots;
    std::vector<size_t> m_shotAt; // (each count's first, for EachShot)
};

// How long the stage played has lasted: told each frame run, it knows from the stage's first frame on. A rewind it follows
// by itself; a state's (or a replay's) stage time is kept beside the state and given back with it
class StageClock {
public:
    void Ran(int64_t now, int stage) {
        if (now != m_now + 1) { // (went back)
            while (!m_began.empty() && m_began.back().at > now) m_began.pop_back();
            if (m_began.empty() || m_began.back().stage != stage) m_began.assign(1, {now, stage, false, kNotKnown, 0});
            else if (Began &b = m_began.back(); b.enemy >= 0 && b.at + b.enemy > now) b.enemy = kNotYet; // (before its first enemy again)
            m_ship = false;
        } else if (m_began.empty() || m_began.back().stage != stage) {
            const size_t n = m_began.size();
            const int64_t out = n ? now - m_began[n - 1].at : 0;
            // (out of play for a moment. But one whose beginning is not known, away for longer: a new game, whose choice of a
            // ship still had the enemies of the last one)
            if (n >= 2 && m_began[n - 1].stage < 0 && m_began[n - 2].stage == stage && out <= (m_began[n - 2].known ? kGap : kFlicker)) m_began.pop_back();
            else m_began.push_back({now, stage, n > 0, kNotYet, 0}), m_ship = false, m_enemies = 0; // (not those last looked at, the game before: they moved since)
        }
        m_now = now;
    }
    // The frames since the stage began; -1: not known
    int64_t Since() const { return m_began.empty() || !m_began.back().known || m_began.back().stage < 0 ? -1 : m_now - m_began.back().at; }
    // When the ship flew in: a stage may begin at the choice of a ship, as long as the player takes over it. From the ship's
    // last jump into its place (or its appearing) before the stage's first enemy, it goes the same in every run (the first
    // enemy itself does not: it may be shot, or come a second later). Asked for until that enemy: the frame just run, looked
    // at. `enemies`: anything that changes as they move (0: none), as those of the game before may stand in memory yet
    static constexpr int kJump = 24;
    // (no enemy for so long, as in a stage that is all one boss whose places are not known: its jumps are new ships then)
    static constexpr int64_t kMostWait = 1800;
    bool WantsLook() const { return Since() >= 0 && Since() < kMostWait && m_began.back().enemy == kNotYet; }
    void Look(bool there, int x, int y, uint64_t enemies) {
        if (!WantsLook()) return;
        Began &b = m_began.back();
        if (there && Jumped(m_ship, m_x, m_y, x, y)) b.entry = Since(), b.flown = true;
        m_ship = there;
        m_x = x;
        m_y = y;
        const bool enemy = enemies && m_enemies && enemies != m_enemies;
        m_enemies = enemies;
        if (enemy) {
            if (!b.flown) b.known = false; // (enemies before any ship: no beginning, the stage goes on after a continue)
            b.enemy = Since();
        }
    }
    static bool Jumped(bool was, int x0, int y0, int x1, int y1) { return !was || std::abs(x1 - x0) + std::abs(y1 - y0) > kJump; }
    // The frames from the stage's beginning to it; -1: not known (yet: said once the first enemy is there)
    int64_t Entry() const { return Since() < 0 || m_began.back().enemy < 0 ? -1 : m_began.back().entry; }
    // Both as one number, to keep with a state (-1: not known; Since alone, as files from before have it, is one too)
    int64_t Keep() const { return Since() < 0 ? -1 : Since() | (m_began.back().enemy < 0 ? m_began.back().enemy + 2 : m_began.back().entry + 2) << 32; }
    // The board put somewhere else: its frame, stage and that place's Keep
    void Put(int64_t now, int stage, int64_t kept) {
        const int64_t since = kept < 0 ? -1 : kept & 0xFFFFFFFF, entry = kept <= 0 ? kNotYet : (kept >> 32) - 2;
        m_now = now;
        m_began.assign(1, {since >= 0 ? now - since : now, stage, since >= 0 || stage < 0, entry, std::max<int64_t>(entry, 0)});
        m_ship = false;
    }

private:
    static constexpr int kGap = 120, kFlicker = 30;
    static constexpr int64_t kNotKnown = -2, kNotYet = -1;
    struct Began {
        int64_t at;
        int stage;
        bool known;
        int64_t enemy, entry; // (from `at`: its first enemy, kNotYet or kNotKnown; the ship's last coming in before it)
        bool flown = false;   // (a ship has been in it)
    };
    bool m_ship = false; // (the ship, the enemies as last looked at)
    uint64_t m_enemies = 0;
    int m_x = 0, m_y = 0;
    std::vector<Began> m_began; // (this run's stages, the last the one played)
    int64_t m_now = -2;
};

// Out of play and back in it: the same game, continued, or a new one? Told each frame. Out for long either may be (a continue is
// asked for as long as a title is up), but a new game's stage begins again, and one continued goes on from where it was left, or from
// the checkpoint before it. Measured on every game: scripts/game_over.sh
class NewGame {
public:
    static constexpr int kSettled = 200; // (in a stage for so long: before it some games show one for a moment, behind a title or a choice; Espgaluda for 147 frames)
    static constexpr int kLook = 1800;   // (the level's place may be the last game's for a while yet: till the choice of a ship is over)
    // `least`: out of play for less is a ship lost. `first`: a stage's beginning is where its level is that many frames in (Daioh goes
    // by so fast that its first checkpoint is among the first kLook too)
    void Begin(int least, int first = kLook) { *this = NewGame(); m_least = least, m_first = first; }
    int First() const { return m_first; }
    // Where a stage's level is First() frames in, or at its end before that, as another run has it (the ghost's)
    void Early(int stage, int64_t level) { m_early.emplace(stage, level); }
    // Out of play, and the game shows its title: the next is a new one (known in some games)
    void Title() { m_title = m_title || (m_stage >= 0 && m_out >= m_least); }
    // `level`: the level's place (GhostTrack::level), none in some games; there `since` and `entry` are StageClock's. True once, as
    // the game played is known to be a new one. The games' places only grow as a level goes on: a place before the one left, and among
    // the stage's first, is its beginning (not a boss whose scroll goes round)
    bool Ran(int stage, const int32_t *level, int64_t since, int64_t entry) {
        if (stage < 0) {
            if (m_in >= kSettled) m_left = std::max(m_last, m_ago.empty() ? m_last : m_ago.front()); // (Fixeight: another place already for its last 230 frames)
            m_ago.clear();
            if (m_in >= kSettled && m_fresh && level) Early(m_stage, m_last);
            m_out += (m_in < kSettled ? m_in : 0) + 1;
            m_in = 0;
            m_look = m_look && m_out < m_least;
            m_fresh = false;
            return false;
        }
        if (++m_in == 1) m_near = level ? *level : 0;
        if (level) m_near = std::min<int64_t>(m_near, *level);
        if (m_in < kSettled) return false;
        if (stage != m_stage) m_ago.clear();
        if (level) m_ago.push_back(m_last = *level);
        if (m_ago.size() > 300) m_ago.pop_front();
        if (m_in == kSettled) {
            const bool back = m_stage >= 0 && m_out >= m_least, title = m_title;
            m_out = 0;
            m_title = false;
            if (title || (back && stage < m_stage)) return Is(stage);
            m_look = m_look || (back && stage == m_stage);
            m_fresh = !m_look;
        }
        if (stage != m_stage) m_look = m_look && m_stage < 0; // (on to the next one)
        m_stage = stage;
        if (m_look && level) {
            const auto early = m_early.find(stage);
            if (m_near < m_left && early != m_early.end() && m_near <= early->second) return Is(stage);
        } else if (m_look && since >= 0 && entry >= 0) {
            return Is(stage);
        }
        if (m_fresh && level && m_in >= m_first) {
            Early(stage, *level);
            m_fresh = false;
        }
        if (m_in >= kLook || (m_look && !level && since < 0)) {
            m_look = m_fresh = false;
        }
        return false;
    }

private:
    bool Is(int stage) {
        m_look = m_fresh = false;
        m_stage = stage;
        return true;
    }
    std::map<int, int64_t> m_early;
    std::deque<int64_t> m_ago; // (the level of the last 300 frames in the stage)
    int m_least = 120, m_first = kLook, m_stage = -1, m_in = 0;
    int64_t m_out = 0, m_left = 0, m_last = 0, m_near = 0;
    bool m_look = false, m_fresh = false, m_title = false;
};

class GhostSync {
public:
    // (a place where the track has enemies at more moments than this says nothing: they stand still there)
    static constexpr size_t kMostMoments = 4;
    // What the enemies say, kept two ways: shortly, for a step of a frame or two (slowdown), and long, for a shift (a boss
    // that held the stage up longer in one run): that must be said much more than where the ghost is now
    static constexpr double kFade = 0.8, kEnough = 2, kBetter = 1.3;
    static constexpr int kFor = 3;
    static constexpr int kNear = 8;
    static constexpr double kFadeLong = 0.99, kEnoughLong = 40, kBetterLong = 4;
    // (slowdown spreads one place over so many frames to each side; the second for a shift past kDrift)
    static constexpr int kWide = 2, kWideLost = 6;
    // (so far from where the stage's time says it, no more. Further off it is mostly the same wave again, elsewhere: there,
    // and where the stage's time is not known, so much must say it, and so much more than all the other places together)
    static constexpr int64_t kDrift = 300;
    static constexpr int64_t kDriftMost = 3600;
    static constexpr double kEnoughLost = 60, kBetterLost = 4;
    static constexpr double kEnoughStage = 10;
    static constexpr size_t kMostKept = 4096;

    // `numbered`: a stage's number says which stage it is. Not so (a game that shuffles its first stages): the ghost is shown
    // once the enemies say that it is the same one
    void Begin(const GhostTrack &track, bool numbered = true) {
        End();
        m_numbered = numbered;
        m_track = &track;
        NoPasses();
        m_left = {};
        m_base = 0;
        m_places.clear();
        m_stage = kElsewhere;
        m_last = 0; // (its ship's last frame: a run lost, or won, goes on for a while without it)
        for (size_t i = track.frames.size(); i-- > 0 && !m_last;) if (track.frames[i].there && track.StageAt(i) >= 0) m_last = static_cast<int64_t>(i) + 60;
        m_plays.clear();
        for (size_t i = 0; i < track.starts.size(); i++) m_plays.push_back(track.Plays(i));
        m_runs.assign(track.starts.size(), {});
        // (the steps counted on where the game's own count starts over: 16 bits last 18 minutes, and some begin anew each stage)
        m_walk.assign(track.Clocked() ? track.steps.size() : 0, 0);
        for (size_t i = 1; i < m_walk.size(); i++) m_walk[i] = m_walk[i - 1] + (track.steps[i] < track.steps[i - 1] ? 1 : int64_t{track.steps[i]} - track.steps[i - 1]);
        for (size_t i = 0; track.Clocked() && i < track.starts.size(); i++) {
            for (size_t at = track.starts[i].at, end = track.End(i); m_plays[i] && at < end; at++) {
                if (m_runs[i].empty() || m_runs[i].back().level != track.level[at]) m_runs[i].push_back({track.level[at], static_cast<int64_t>(at), 0});
                m_runs[i].back().to = static_cast<int64_t>(at) + 1;
            }
        }
        m_usual.assign(m_runs.size(), 0); // (how far the level moves at a time)
        for (size_t s = 0; s < m_runs.size(); s++) {
            std::vector<int64_t> by;
            for (size_t i = 0; i + 1 < m_runs[s].size(); i++) by.push_back(std::abs(int64_t{m_runs[s][i + 1].level} - m_runs[s][i].level));
            if (by.empty()) continue;
            std::nth_element(by.begin(), by.begin() + static_cast<std::ptrdiff_t>(by.size() / 2), by.end());
            m_usual[s] = by[by.size() / 2];
        }
        // (when the ship flew into each stage, as StageClock says it of a run played)
        std::vector<int64_t> enemies(track.starts.size(), -1);
        m_entries.assign(track.starts.size(), -1);
        size_t start = 0;
        uint32_t of = 0; // (the moment `mix` is of; before it `was`)
        uint64_t mix = 0, was = 0;
        const auto moved = [&] { if (mix && was && mix != was && enemies[start] < 0) enemies[start] = of; };
        track.EachBody([&](uint32_t at, int stage, const GhostBody &b) {
            if (at != of) {
                moved();
                was = at == of + GhostTrack::kEvery ? mix : 0;
                mix = 0;
                of = at;
            }
            while (start + 1 < track.starts.size() && track.starts[start + 1].at <= at) start++, was = 0;
            mix = GhostMix(mix, b);
            auto &v = m_places[Key(stage, b)];
            if (v.size() <= kMostMoments) v.push_back(at);
        });
        if (!enemies.empty()) moved();
        for (size_t i = 0; i < track.starts.size(); i++) {
            if (GhostTrack::Midway(track.starts[i])) {
                m_entries[i] = track.entry < StageClock::kMostWait ? track.entry : -1;
                continue;
            }
            if (track.starts[i].stage < 0 || enemies[i] < 0 || enemies[i] - static_cast<int64_t>(track.starts[i].at) >= StageClock::kMostWait) continue;
            m_entries[i] = 0;
            bool flown = track.frames[track.starts[i].at].there;
            for (size_t at = track.starts[i].at + 1, end = static_cast<size_t>(enemies[i]); at <= end; at++) {
                const GhostTrack::Frame &a = track.frames[at - 1], &f = track.frames[at];
                if (f.there && StageClock::Jumped(a.there, a.x, a.y, f.x, f.y)) m_entries[i] = static_cast<int64_t>(at - track.starts[i].at);
                flown = flown || f.there;
            }
            if (!flown) m_entries[i] = -1;
        }
    }
    bool trims = true; // (test: the level's place alone)
    void End() {
        m_track = nullptr;
        m_trim = 0;
        m_trimIn = kElsewhere;
        m_known = false;
        m_kept.clear();
        Forget();
    }
    // The frame just played, number `now` (it may be anything after a state loaded or a rewind), and what is in it.
    // `since`: the frames since this stage began (-1: not known); `mode`: Game::mode; `entry`: StageClock::Entry; `gone`: the
    // frames the player's ship has not been there; `place`: Game::place, in a game that goes back to a checkpoint
    void Played(int64_t now, int stage, const std::vector<GhostBody> &bodies, int mode = -1, int64_t since = -1, int64_t entry = -1, int gone = 0, int64_t place = kNoPlace, const int32_t *time = nullptr) {
        if (!m_track) return;
        const bool on = now == m_now + 1;
        if (!on) Forget(), m_wait = m_stands = m_again = false, m_left.stage = -1; // (went back, or elsewhere: what was said may be of another place)
        m_now = now;
        // The game stands still while it asks for a continue: so does the ghost
        uint64_t mix = 0;
        for (const GhostBody &b : bodies) mix = GhostMix(mix, b);
        m_same = on && mix && mix == m_mix ? m_same + 1 : 0;
        m_mix = mix;
        // (not before the stage's first enemy: a ship being chosen stands as still, and the stage's time goes on)
        const bool begun = since < 0 || entry >= 0 || since >= StageClock::kMostWait;
        const int held = gone == 0 || !begun ? 0 : m_same == kStill ? kStill : m_same > kStill ? 1 : 0;
        m_left.held += held;
        if (mode >= 0 && m_track->mode >= 0 && mode != m_track->mode) stage = -1; // (Maniac's in Original: another game)
        const GhostTrack::Start *there = nullptr;
        for (size_t i = 0; stage >= 0 && i < m_track->starts.size() && !there; i++) {
            if (m_track->starts[i].stage == stage && m_plays[i]) there = &m_track->starts[i];
        }
        if (!there) { // (out of play, or a stage it does not have)
            m_trim = 0;
            if (m_known && m_stage >= 0 && stage < 0) m_left = {m_stage, now, m_apart, 0};
            m_wait = false;
            m_stage = stage < 0 ? -1 : stage;
            m_known = false;
            return;
        }
        if (time && m_track->Clocked() && m_numbered) {
            Timed(now, on, *there, since, time[0], time[1], gone);
            if (trims) Trim(on, *there, bodies);
            return;
        }
        // Where the stage's time says it is
        const bool midway = GhostTrack::Midway(*there), clocked = since >= 0 && (!midway || m_track->into >= 0);
        // (by the ships' flying in, once known: up to it one run may have taken longer, choosing its ship)
        const int64_t theirs = m_entries[static_cast<size_t>(there - m_track->starts.data())];
        const int64_t shift = !clocked || entry < 0 || theirs < 0 || std::abs(theirs - entry) <= kNear ? 0 : theirs - entry;
        const int64_t clock = (midway ? -static_cast<int64_t>(m_track->into) : static_cast<int64_t>(there->at)) + since - now + shift + (stage == m_stage ? m_base : 0);
        m_clocked = m_clocked || clocked;
        if (stage == m_stage && m_known && held) m_apart -= held, m_base -= held;
        if (stage == m_stage && m_known && clocked && shift != m_shift && m_shift != kNoShift) m_apart = clock, Forget();
        m_shift = shift;
        if (stage != m_stage) {
            Forget();
            m_known = clocked && m_numbered;
            m_apart = clock;
            m_base = 0;
            // (back in the stage it was in: a continue, or a new game? The stage's time says which, once the ship flies in, or
            // the enemies are there before it; till then there is no ghost)
            m_wait = m_stage == -1 && m_left.stage == stage && now - m_left.now < kLeftLong;
            // (a state loaded, the practice point: played here before, it is where it was then)
            for (size_t i = m_stage == kElsewhere ? m_kept.size() : 0; i-- > 0;) {
                if (m_kept[i].stage == stage && std::abs(m_kept[i].now - now) <= kKeepEvery && (!clocked || std::abs(m_kept[i].apart - clock) <= kDriftMost)) {
                    m_apart = m_kept[i].apart;
                    m_base = clocked ? m_apart - clock : 0;
                    m_known = true;
                    break;
                }
            }
            m_stage = stage;
        }
        if (m_wait) {
            m_known = false;
            if (!clocked && m_clocked && gone > 0) return; // (a game that tells the stage's time: it may yet)
            if (!clocked || since > now - m_left.now) { // (the stage goes on: a continue)
                m_apart = m_left.apart - m_left.held;
                m_base = clocked ? m_apart - clock : 0;
                m_known = true;
                m_wait = false;
                m_doubt = kDoubt;
            } else if (entry >= 0) { // (begun again: a new game)
                m_apart = clock;
                m_known = m_numbered;
                m_wait = false;
            }
            if (m_wait) return;
        }
        // A checkpoint: the game went back to a place in the level this player has been at, and the ghost goes back to where it was then
        if (place != kNoPlace) {
            const auto put = [&](int64_t apart) {
                m_base += apart - m_apart;
                m_apart = apart;
                m_known = true;
                m_doubt = 0;
                Forget();
            };
            const Pass *was = First(stage, place);
            if ((gone > 0 || m_gone > 0) && m_place != kNoPlace && m_way && place != m_place && (place > m_place) != (m_way > 0) && (was = Nearest(stage, place))) {
                // (the level stands there a while each time, not as long: the ghost waits where it was as the level moved on)
                const Pass *next = was + 1 < m_passes.data() + m_passes.size() && was[1].stage == stage ? was + 1 : was;
                if (!m_known) m_apart = clock;
                put(next->now + next->apart - 1 - now);
                m_again = m_stands = true;
                m_new = 0;
            } else if (m_again && m_stands && place == m_place) {
                put(m_apart - 1);
            } else if (m_again && place != m_place) {
                // (the same way again: at each place where it was then, as far as the player has been before)
                if (was && std::abs(was->now + was->apart - now - m_apart) > (m_stands ? 0 : 3)) put(was->now + was->apart - now);
                m_stands = false;
                // (over once it is further than it has ever been, or long in places it was never at)
                const Pass *last = Last(stage);
                m_new = was ? 0 : m_new + 1;
                m_again = last && (place - last->place) * (m_way > 0 ? 1 : -1) <= 0 && m_new < 600;
            }
            if (m_known && !m_again) Passed(now, stage, place, m_apart, gone > 0 || m_gone > 0);
            m_place = place;
        }
        m_gone = gone; // (some go back in the very frame the ship is there again)
        // (two runs come apart as the stage goes on: hardly in its first seconds, and never by more than it has lasted)
        // (after a ship lost, or a continue, by any part of it)
        const int64_t most = m_doubt ? std::max<int64_t>(since, 0) + 60 : std::clamp<int64_t>(since - 400, 60, kDriftMost);
        Fade(m_said, kFade);
        Fade(m_long, kFadeLong);
        for (size_t i = 0; i < bodies.size() && i < 64; i++) {
            const auto v = m_places.find(Key(stage, bodies[i]));
            if (v == m_places.end() || v->second.size() > kMostMoments) continue;
            for (uint32_t at : v->second) {
                const int64_t apart = static_cast<int64_t>(at) - now;
                if (clocked && std::abs(apart - clock) > most) continue;
                const double says = 1.0 / static_cast<double>(v->second.size());
                m_said[apart] += says;
                m_long[apart] += says;
            }
        }
        if (m_known) {
            const auto [near, much] = Most(m_said, m_apart - kNear, m_apart + kNear, m_apart);
            const auto ours = m_said.find(m_apart);
            if (much >= kEnough && near != m_apart && (ours == m_said.end() || much > ours->second * kBetter)) {
                // (for some frames running: enemies that move every other frame say two places by turns)
                m_for = std::abs(near - m_next) <= 3 ? m_for + 1 : 1;
                m_next = near;
                if (m_for >= kFor) m_apart = near, m_for = 0;
            } else {
                m_for = 0;
            }
        }
        int64_t far = m_apart;
        bool go = false;
        if (m_known && clocked) {
            far = Most(m_long, clock - (m_doubt ? kDriftMost : kDrift), clock + (m_doubt ? kDriftMost : kDrift), m_apart).first;
            if (m_doubt > 0) m_doubt--;
            go = Around(far) >= (m_doubt ? kEnoughStage : kEnoughLong) && Around(far) > kBetterLong * Around(m_apart);
        }
        if (!m_known && clocked && !m_numbered) { // (which stage it is not known: less will do, near where its time says, if all agree)
            far = Most(m_long, clock - kDrift, clock + kDrift, m_apart).first;
            const double said = Around(far, kWideLost);
            go = said >= kEnoughStage && said * (1 + 1 / kBetterLost) > All();
        }
        if (!go) {
            far = Most(m_long, INT64_MIN, INT64_MAX, m_apart).first;
            const double said = Around(far, kWideLost);
            go = said >= (m_doubt ? kEnoughLong / 2 : kEnoughLost) && said * (1 + 1 / kBetterLost) > All();
        }
        if (go && (!m_known || std::abs(far - m_apart) > kNear)) {
            if (m_doubt && clocked) m_base += far - m_apart; // (the stage's time is that much behind from now on)
            m_apart = far;
            m_known = true;
            m_for = m_doubt = 0;
        }
        if (m_known && now % kKeepEvery == 0) {
            if (m_kept.size() >= kMostKept) m_kept.erase(m_kept.begin(), m_kept.begin() + kMostKept / 2);
            m_kept.push_back({now, m_apart, stage});
        }
    }
    // By the game's own time (GhostTrack::level, steps): where the level is as far as the player's, there the ghost is. While the
    // level stands (a boss, a stage's end, a continue asked for) it goes on by the steps the game takes, as long as the
    // level stood in its run: there it waits for the player; and a player who is through before it takes it along
    void Timed(int64_t now, bool on, const GhostTrack::Start &there, int64_t since, int32_t level, int32_t steps, int gone) {
        const size_t s = static_cast<size_t>(&there - m_track->starts.data());
        const std::vector<Stand> &runs = m_runs[s];
        const int64_t first = there.at, end = static_cast<int64_t>(m_track->End(s));
        const bool goes = on && m_stage == there.stage && (m_known || (m_timed && m_hid));
        const bool came = on && m_stage == there.stage && m_timed && level != m_level; // (played on into this place, not put there)
        bool kept = false;
        if (gone >= 20) m_lostShip = 120; // (its way back may take the level back a while after)
        else if (m_lostShip) m_lostShip--;
        int64_t near = goes ? now + m_apart : first + (GhostTrack::Midway(there) ? -std::max(m_track->into, 0) : 0) + std::max<int64_t>(since, 0);
        for (size_t i = goes ? 0 : m_kept.size(); i-- > 0;) { // (a state loaded, a rewind: played here before)
            if (m_kept[i].stage != there.stage || std::abs(m_kept[i].now - now) > kKeepEvery) continue;
            near = now + m_kept[i].apart;
            kept = true;
            break;
        }
        if (!goes || !m_timed || level != m_level) {
            // (the same place in the level nearest to where it was: a scroll that goes round behind a boss has it many times)
            const auto far = [&](const Stand &r) { return near < r.from ? r.from - near : near >= r.to ? near - r.to + 1 : 0; };
            const Stand *best = nullptr;
            static thread_local Stand between;
            for (const Stand &r : runs) if (r.level == level && (!best || far(r) < far(*best))) best = &r;
            // (stepped over in its run: just before it went past. A scroll that goes round comes by a little beside its last
            // time: there the place passed over close by is the one, not the same one a round away; a jump, as where
            // it starts over, passes over nothing, unless there is nothing else)
            const int64_t exact = best ? far(*best) : INT64_MAX;
            for (int wide = 0; wide < (best ? 1 : 2) && best != &between; wide++) for (size_t i = 0; i + 1 < runs.size(); i++) {
                if (!wide && std::abs(int64_t{runs[i + 1].level} - runs[i].level) > m_usual[s] * 8) continue;
                if ((runs[i].level < level) == (level < runs[i + 1].level) && std::abs(int64_t{runs[i + 1].level} - runs[i].level) <= kMostStep) {
                    const Stand r{level, runs[i].to - 1, runs[i].to};
                    if (best != &between ? !best || far(r) + kAround < exact : far(r) < far(between)) between = r, best = &between;
                }
            }
            // (played on into a place it was only at before: the player is longer at it than its run was, as with a boss the scroll
            // goes round behind. It waits; back it goes only with the player, to a checkpoint, a rewind or a state)
            static thread_local Stand here;
            // (a place its run never was at, in passing: waited over; for longer, it is a part of the stage it does not have)
            if (best) m_outAt = -1;
            else if (m_outAt < 0) m_outAt = now;
            if (came && goes && !best && !kept && now == m_told + 1 && now - m_placeAt <= 4 && now - m_outAt < 12) here = {level, std::clamp(near - 1, first, end - 1), std::clamp(near, first + 1, end)}, best = &here;
            // (and a place well ahead must stay so for some frames: at the turn of a round the level is a little where the run never was)
            if (came && goes && best && !kept && !m_lostShip && now == m_told + 1 && (best->to + 1 < near || far(*best) > kAround)) {
                if (m_farAt < 0 || best->to <= near) m_farAt = now;
                if (best->to <= near) here = {level, std::max(near - 1, first), std::max(near, first + 1)}, best = &here;
                else if (now - m_placeAt <= 4 && now - m_farAt < 12) here = {level, std::min(near, end - 1), std::min(near + 1, end)}, best = &here;
                else m_farAt = -1;
            } else {
                m_farAt = -1;
            }
            m_placeAt = now;
            if (came) (!best ? m_nowhere : best == &between ? m_between : m_exact)++;
            // (as the level moves, the first frame there; put there from elsewhere, within it where it is thought to be)
            m_in = best ? *best : Stand{level, first, end};
            m_out = !best;
            // (its recording began while the level stood here: how long it had stood is not known, so not seen before the next place)
            m_cut = best && came && !kept && GhostTrack::Midway(there) && m_track->into > 10 && runs.size() > 1 && best->from == first;
            m_from = best && goes && m_timed ? best->from : std::clamp(near, m_in.from, m_in.to - 1);
            m_began = steps;
            near = m_from;
        } else {
            if (steps < m_steps) m_from = std::clamp(near, m_in.from, m_in.to - 1), m_began = steps; // (counted from anew)
            const int64_t want = m_walk[static_cast<size_t>(m_from)] + steps - m_began;
            near = std::clamp(near - 1, m_in.from, m_in.to - 1);
            if (steps != m_steps) while (near + 1 < m_in.to && m_walk[static_cast<size_t>(near + 1)] <= want) near++;
        }
        // (its recording ended while the level stood here: gone, not waiting; where it would be goes on, for a rewind)
        const int64_t past = m_walk[static_cast<size_t>(m_from)] + steps - m_began - m_walk.back();
        const bool over = !m_out && m_in.to == static_cast<int64_t>(m_track->frames.size()) && past > 0;
        if (over) near = m_in.to - 1 + past;
        m_level = level;
        m_steps = steps;
        m_told = now;
        m_timed = true;
        m_stage = there.stage;
        m_apart = near - now;
        m_wait = false;
        // (a part of the stage it never recorded: it began later, or its run ended)
        m_known = !(m_out && (GhostTrack::Midway(there) || s + 1 == m_track->starts.size())) && !m_cut && !over;
        m_hid = !m_known && !m_out;
        if (m_known && now % kKeepEvery == 0) {
            if (m_kept.size() >= kMostKept) m_kept.erase(m_kept.begin(), m_kept.begin() + kMostKept / 2);
            m_kept.push_back({now, m_apart, m_stage});
        }
    }
    // The level's time and its enemies do not always agree (a wave that comes when the one before is shot down, a boss that is waited
    // for in one word of the game and not in another): when the enemies around the ghost have clearly been those of a moment some way
    // before or after for a while, it is there that it belongs. The level's place stays the measure, the nearer to it the more
    // likely. Only when they say it overwhelmingly (scripts/trim_tune.cpp, 43 sessions of ready ghosts beside players who lag and
    // die: a bolder one wins more where the level's time is off, and loses it again where two waves look the same)
    void Trim(bool on, const GhostTrack::Start &there, const std::vector<GhostBody> &bodies) {
        const int64_t place = m_now + m_apart, moved = place - m_trimAt;
        if (!on || !m_known || m_trimIn != there.stage || std::abs(moved) > 120) {
            m_alike.fill(0);
            m_trim = 0;
            m_trimTo = kTrims;
            m_trimFor = 0;
        }
        m_trimAt = place;
        m_trimIn = there.stage;
        if (!m_known || (m_now & 1)) return;
        const size_t s = static_cast<size_t>(&there - m_track->starts.data());
        const int64_t first = there.at, end = static_cast<int64_t>(m_track->End(s));
        const int cur = kTrims + static_cast<int>(m_trim / GhostTrack::kEvery);
        const size_t ours = std::min<size_t>(bodies.size(), 12);
        int best = 0;
        for (int d = 0; d < 2 * kTrims + 1; d++) {
            double &sum = m_alike[static_cast<size_t>(d)];
            sum *= 0.98851; // (half after two seconds)
            const int64_t at = place + (d - kTrims) * int64_t{GhostTrack::kEvery};
            if (ours && at >= first && at < end && static_cast<size_t>(at / GhostTrack::kEvery) < m_track->Moments()) {
                const auto [theirs, n] = m_track->Bodies(static_cast<size_t>(at / GhostTrack::kEvery));
                for (size_t i = 0; i < ours; i++) {
                    const GhostBody &a = bodies[i];
                    int near = 24;
                    for (size_t j = 0; j < n; j++) {
                        const GhostBody &b = theirs[j];
                        const int off = std::abs(b.x0 - a.x0) + std::abs(b.y0 - a.y0);
                        if (off < near && std::abs((b.x1 - b.x0) - (a.x1 - a.x0)) <= 1 && std::abs((b.y1 - b.y0) - (a.y1 - a.y0)) <= 1) near = off;
                    }
                    sum += 1 - near / 24.0;
                }
            }
            if (Likely(d) > Likely(best)) best = d;
        }
        double next = 0, here = 0; // (the best of the others well beside it; where it is now)
        for (int d = 0; d < 2 * kTrims + 1; d++) {
            if (std::abs(d - best) > 4) next = std::max(next, Likely(d));
            if (std::abs(d - cur) <= 1) here = std::max(here, Likely(d));
        }
        if (std::abs(best - cur) > 1 && m_alike[static_cast<size_t>(best)] > 70 && Likely(best) > next * 1.2 && Likely(best) > here * 4) {
            if (std::abs(best - m_trimTo) > 1) m_trimTo = best, m_trimFor = 0;
            else if (++m_trimFor >= 10) m_trim = (best - kTrims) * int64_t{GhostTrack::kEvery}, m_trimFor = 0;
        } else {
            m_trimTo = cur;
            m_trimFor = 0;
        }
    }
    // The game may have stood still for the player (a continue asked for: the ship was gone for long): the enemies now say
    // where it is, and quickly
    void Held() { Forget(); m_doubt = kDoubt; }
    // Where in the level (`place`, Game::place) the board's frame `now` is, the track's being `apart` after it: told by Played,
    // and for the way to where the ghost was started, run unseen, by whoever runs it
    static constexpr int64_t kNoPlace = INT64_MIN;
    void Passed(int64_t now, int stage, int64_t place, int64_t apart, bool gone = false) {
        while (!m_passes.empty() && m_passes.back().now >= now) {
            m_firsts.erase({m_passes.back().stage, m_passes.back().place});
            m_passes.pop_back();
        }
        if (!gone && m_place != kNoPlace && place != m_place) m_way = std::clamp(m_way + (place > m_place ? 1 : -1), -1000, 1000);
        if (m_passes.size() < kMostPasses && !m_firsts.count({stage, place})) {
            m_firsts[{stage, place}] = m_passes.size();
            m_passes.push_back({now, place, apart, stage});
        }
        m_place = place;
    }
    void NoPasses() { m_passes.clear(); m_firsts.clear(); m_again = m_stands = false; m_place = kNoPlace; m_way = 0; }
    // The board is somewhere else (a state loaded, a stage begun from the menu)
    void Lost() { Forget(); m_trim = 0; m_timed = false; m_known = m_wait = m_stands = m_again = false; m_stage = kElsewhere; m_left.stage = -1; m_place = kNoPlace; }
    // The board was put where the track is: its frame `now` is `apart` before the track's
    void Put(int64_t now, int64_t apart, int stage) {
        Forget();
        m_now = now;
        m_apart = apart;
        m_trim = 0;
        m_stage = stage;
        m_shift = kNoShift;
        m_base = 0;
        m_wait = m_stands = m_again = m_timed = false;
        m_place = kNoPlace;
        m_known = m_track != nullptr;
    }
    bool Known() const { return m_track && m_known; }
    // (tests: the player's places in the level found in the track, only stepped over there, not there)
    int m_exact = 0, m_between = 0, m_nowhere = 0;
    // The track's frame its start number `i` is played from: its ship flown in, past the choice of it
    size_t From(size_t i) const { return m_track->starts[i].at + static_cast<size_t>(std::max<int64_t>(m_entries[i], 0)); }
    // Why there is no ghost, for the player: it did not play this stage, or another mode; its run is over
    enum class Why { Shown, NotThisStage, OtherMode, Over, NotFound };
    Why Missing(int stage, int mode = -1) const {
        if (!m_track) return Why::NotFound;
        if (mode >= 0 && m_track->mode >= 0 && mode != m_track->mode) return Why::OtherMode;
        bool has = false;
        for (size_t i = 0; i < m_plays.size(); i++) has = has || (m_plays[i] && m_track->starts[i].stage == stage);
        if (!has) return Why::NotThisStage;
        if (!m_known) return Why::NotFound;
        return At(0) > m_last ? Why::Over : Why::Shown;
    }
    int64_t Apart() const { return m_apart + m_trim; }
    // What the enemies say by themselves (for tests): the place most said, how much, and all there is said
    struct Heard { int64_t apart; double said, all; };
    Heard Hears() const { const int64_t far = Most(m_long, INT64_MIN, INT64_MAX, m_apart).first; return {far, Around(far), All()}; }
    // Which of the track's frames is `lead` frames after the one that belongs to the frame last played
    int64_t At(int lead) const { return m_now + m_apart + m_trim + lead; }
    // The track's frame `lead` frames after the one that belongs to the frame last played; null: none, or no ship then
    const GhostTrack::Frame *Now(int lead) const {
        if (!Known()) return nullptr;
        const int64_t at = At(lead);
        if (at < 0 || at >= static_cast<int64_t>(m_track->frames.size())) return nullptr;
        const GhostTrack::Frame &f = m_track->frames[static_cast<size_t>(at)];
        return f.there ? &f : nullptr;
    }

private:
    static constexpr int kKeepEvery = 30, kElsewhere = -2;
    static constexpr int kDoubt = 1200, kStill = 4;     // (frames; the enemies in one place for more than a slowdown: the game stands still)
    static constexpr int64_t kLeftLong = 3600;
    static constexpr size_t kMostPasses = 200000;
    struct Pass {
        int64_t now, place, apart;
        int stage;
    };
    // The first time the player was at a place; the nearest to it; the last new one (null: none)
    const Pass *First(int stage, int64_t place) const {
        const auto it = m_firsts.find({stage, place});
        return it == m_firsts.end() ? nullptr : &m_passes[it->second];
    }
    const Pass *Nearest(int stage, int64_t place) const {
        const Pass *best = nullptr;
        for (const Pass &p : m_passes) {
            if (p.stage == stage && (!best || std::abs(p.place - place) < std::abs(best->place - place))) best = &p;
        }
        return best;
    }
    const Pass *Last(int stage) const {
        for (size_t i = m_passes.size(); i-- > 0;) if (m_passes[i].stage == stage) return &m_passes[i];
        return nullptr;
    }
    std::map<std::pair<int, int64_t>, size_t> m_firsts; // (into m_passes)
    std::vector<Pass> m_passes;
    int64_t m_place = kNoPlace;             // (the last)
    int m_way = 0;                          // (over 0: the numbers grow as the level goes on, under: they fall)
    struct Left {
        int stage = -1;
        int64_t now = 0, apart = 0, held = 0;
    } m_left;                               // (the stage gone out of, as a continue is asked for; how long the game has stood still since)
    bool m_clocked = false; // (the stage's time has been told, some time)
    int m_gone = 0, m_new = 0;
    bool m_wait = false, m_stands = false, m_again = false; // (m_again: gone back to a checkpoint, on the way played before; m_stands: not moved on from it yet)
    uint64_t m_mix = 0;                     // (the enemies of the frame before, and for how many frames they are the same)
    int m_same = 0;
    int64_t m_base = 0;                     // (how far the stage's time is from the ghost's: a checkpoint gone back to, a continue)
    using Says = std::unordered_map<int64_t, double>; // (how far apart the runs are, by how much says so)
    struct Kept {
        int64_t now, apart;
        int stage;
    };
    static void Fade(Says &says, double by) {
        for (auto it = says.begin(); it != says.end();) {
            it->second *= by;
            it = it->second < 0.05 ? says.erase(it) : std::next(it);
        }
    }
    static std::pair<int64_t, double> Most(const Says &says, int64_t from, int64_t to, int64_t ours) {
        int64_t best = ours;
        double most = 0;
        for (const auto &[apart, said] : says) {
            if (apart < from || apart > to) continue;
            const int64_t a = std::abs(apart - ours), b = std::abs(best - ours);
            if (said > most || (said == most && (a < b || (a == b && apart < best)))) best = apart, most = said;
        }
        return {best, most};
    }
    double Likely(int d) const { return m_alike[static_cast<size_t>(d)] * (1 - 0.9 * std::abs(d - kTrims) / kTrims); }
    double Around(int64_t apart, int wide = kWide) const {
        double all = 0;
        for (int64_t i = apart - wide; i <= apart + wide; i++) {
            const auto it = m_long.find(i);
            if (it != m_long.end()) all += it->second;
        }
        return all;
    }
    double All() const {
        double all = 0;
        for (const auto &[apart, said] : m_long) all += said;
        return all;
    }
    void Forget() {
        m_said.clear();
        m_long.clear();
        m_for = 0;
    }
    static uint64_t Key(int stage, const GhostBody &b) {
        uint64_t k = 0;
        std::memcpy(&k, &b, sizeof b);
        k = (k ^ static_cast<uint64_t>(static_cast<uint32_t>(stage)) * 0x9E3779B97F4A7C15ull) * 0xBF58476D1CE4E5B9ull;
        return k ^ (k >> 29);
    }
    const GhostTrack *m_track = nullptr;
    std::unordered_map<uint64_t, std::vector<uint32_t>> m_places;
    Says m_said, m_long;
    static constexpr int64_t kNoShift = INT64_MIN;
    std::vector<int64_t> m_entries;
    static constexpr int64_t kMostStep = 1 << 21; // (the level moved so much in a frame: no more, else it is another place)
    struct Stand { // (frames of the track from..to in which the level was at one place)
        int32_t level;
        int64_t from, to;
    };
    std::vector<std::vector<Stand>> m_runs; // (of each stage begun)
    std::vector<int64_t> m_usual;           // (of each stage: how far the level moves at a time)
    static constexpr int64_t kAround = 20;  // (frames: less is the same time round)
    int64_t m_farAt = -1, m_outAt = -1, m_placeAt = 0;    // (since when its place is said to be well away; when the level moved last)
    int64_t m_told = -1;                    // (the frame Timed was told last)
    int m_lostShip = 0;                     // (the player's ship lost: for so many frames more the level may go back)
    std::vector<int64_t> m_walk;            // (the track's steps, never going back)
    Stand m_in{};
    int32_t m_level = 0, m_steps = 0, m_began = 0; // (the player's, last; its steps as the level came to this place)
    int64_t m_from = 0;                            // (the ghost's frame then)
    bool m_timed = false, m_out = false, m_cut = false, m_hid = false; // (hid: the place is known, the ghost not there to see)
    std::vector<bool> m_plays; // (GhostTrack::Plays)
    int64_t m_shift = 0;      // (between the two runs up to the ships' flying in; kNoShift: put there, not asked yet)
    std::vector<Kept> m_kept; // (where the ghost was, every half second)
    int64_t m_last = 0;
    int m_doubt = 0;          // (for so many frames less said by the enemies will do: Held)
    int64_t m_next = 0;       // (the place that may take over, and for how many frames it was the most said)
    int m_for = 0;
    static constexpr int kTrims = 80;            // (moments of the track either way: over five seconds)
    std::array<double, 2 * kTrims + 1> m_alike{}; // (how alike the enemies have been so far from the level's place)
    int64_t m_trim = 0, m_trimAt = 0;            // (how far the enemies say it is from there; that place, the frame before)
    int m_trimIn = kElsewhere, m_trimTo = kTrims, m_trimFor = 0;
    int64_t m_now = kElsewhere, m_apart = 0;
    int m_stage = kElsewhere;
    bool m_known = false, m_numbered = true;
};

} // namespace spelunk
