// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The player's bests for the gadget Score by stage (port/gadgets.h): the most each stage has made and the best total,
// for each of the game's modes, kept as text (stage-bests.txt in the saves folder). Taken from port/stage_scores.h's
// lines: only a game that counts there, begun at its first stage and played with no help.
#pragma once

#include "stage_scores.h"

#include <cstdint>
#include <algorithm>
#include <cstdio>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace port {

class StageBests {
public:
    // A stage's place in a game: its number and the loop, for a game whose stages begin at 0 again in the second loop
    static constexpr int kLoop = 100;
    static std::vector<int> Places(const std::vector<StageScores::Entry> &lines) {
        std::vector<int> out;
        int loop = 0;
        for (size_t i = 0; i < lines.size(); i++) {
            loop += i > 0 && lines[i].stage < lines[i - 1].stage;
            out.push_back(loop * kLoop + lines[i].stage);
        }
        return out;
    }
    // (-1: none yet)
    long long Stage(int mode, int place) const {
        const auto at = m_stages.find({mode, place});
        return at == m_stages.end() ? -1 : at->second;
    }
    long long Total(int mode) const {
        return Stage(mode, kTotal);
    }
    // After a frame: the stages finished, once the frame each ended at is a second past (run-ahead shows frames that
    // may yet be played otherwise). True if a best was made
    bool Follow(const StageScores &scores, uint64_t frame, int mode) {
        const std::vector<StageScores::Entry> lines = scores.Lines();
        if (!Counts(lines)) {
            return false;
        }
        const std::vector<int> places = Places(lines);
        bool made = false;
        for (size_t i = 0; i + 1 < lines.size(); i++) {
            const StageScores::Entry &next = lines[i + 1];
            if (!next.paid && frame >= next.frame + kSettled) {
                made |= Offer(mode, places[i], next.score - lines[i].score);
                made |= Offer(mode, kTotal, next.score);
            }
        }
        return made;
    }
    // The game is over or left: what its last stage made so far, and its total
    bool End(const StageScores &scores, int mode) {
        const std::vector<StageScores::Entry> lines = scores.Lines();
        if (!Counts(lines)) {
            return false;
        }
        const bool stage = Offer(mode, Places(lines).back(), scores.Score() - lines.back().score);
        return Offer(mode, kTotal, scores.Score()) || stage;
    }
    void Clear() {
        m_stages.clear();
    }
    bool Any() const {
        return !m_stages.empty();
    }
    std::string Write() const {
        std::string out = "stage bests 1\n";
        for (const auto &[at, score] : m_stages) {
            out += "mode " + std::to_string(at.first) + (at.second == kTotal ? " total " : " stage " + std::to_string(at.second) + " ") +
                   std::to_string(score) + "\n";
        }
        return out;
    }
    // False: not such a file (nothing is taken from it)
    bool Read(const std::string &text) {
        std::map<std::pair<int, int>, long long> stages;
        size_t at = text.find('\n');
        if (at == std::string::npos || text.substr(0, text.find_last_not_of('\r', at - 1) + 1) != "stage bests 1") {
            return false;
        }
        while (++at < text.size()) {
            const size_t end = std::min(text.find('\n', at), text.size());
            const std::string line = text.substr(at, end - at);
            int mode = 0, place = kTotal;
            long long score = 0;
            if (sscanf(line.c_str(), "mode %d stage %d %lld", &mode, &place, &score) == 3 ||
                (place = kTotal, sscanf(line.c_str(), "mode %d total %lld", &mode, &score) == 2)) {
                stages[{mode, place}] = score;
            } else if (line.find_first_not_of(" \r") != std::string::npos) {
                return false;
            }
            at = end;
        }
        m_stages = std::move(stages);
        return true;
    }

private:
    static constexpr int kTotal = -1;
    static constexpr uint64_t kSettled = 60;
    std::map<std::pair<int, int>, long long> m_stages; // (the mode and the place, kTotal for the total)

    static bool Counts(const std::vector<StageScores::Entry> &lines) {
        return !lines.empty() && lines.front().counts && lines.front().stage == 0;
    }
    bool Offer(int mode, int place, long long score) {
        if (score <= 0 || score <= Stage(mode, place)) {
            return false;
        }
        m_stages[{mode, place}] = score;
        return true;
    }
};

} // namespace port
