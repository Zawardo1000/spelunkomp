// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// Save states written off the game's thread (port/state_saver.h): each is read back as it was given, one not written yet
// is given back from memory, the last of several to one slot is the one kept, one that cannot be written says so, and
// what is still waiting at the end is written. No game data. Built only when asked for (ninja state-saver-test); CI
// runs it.
#include "../port/state_saver.h"

#include <chrono>

using namespace spelunk;

static int failed = 0;
static void Check(bool ok, const char *what) {
    printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    failed += !ok;
}

static std::vector<uint8_t> State(uint32_t seed) {
    std::vector<uint8_t> data(8u << 20);
    for (size_t i = 0; i < data.size(); i++) {
        seed = seed * 1664525u + 1013904223u;
        data[i] = i % 4 ? static_cast<uint8_t>(i >> 12) : static_cast<uint8_t>(seed >> 24);
    }
    return data;
}

int main() {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() /
                                         ("spelunk-state-saver-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    auto pathOf = [&](int slot) {
        const std::u8string whole = (folder / ("state" + std::to_string(slot) + ".bin")).u8string();
        return std::string(whole.begin(), whole.end());
    };
    auto job = [&](int slot, const std::vector<uint8_t> &state) {
        port::StateSaver::Job j;
        j.slot = slot;
        j.path = pathOf(slot);
        j.state = std::make_shared<const std::vector<uint8_t>>(state);
        j.where = "Stage 2";
        j.screen.assign(64 * 48, 0xFF102030u);
        j.width = 64;
        j.height = 48;
        return j;
    };
    auto holds = [&](int slot, const std::vector<uint8_t> &state) {
        std::vector<uint8_t> data;
        return ReadWholeFile(pathOf(slot), data) && data.size() < state.size() && UnpackState(data) && data == state;
    };
    const std::vector<uint8_t> a = State(1), b = State(2), c = State(3);
    {
        port::StateSaver saver;
        Check(!saver.Waiting(pathOf(1)), "nothing waits before a save");
        saver.Save(job(1, a));
        const port::StateSaver::Bytes waiting = saver.Waiting(pathOf(1));
        Check(waiting ? *waiting == a : holds(1, a), "a state loaded straight after it was saved is that one");
        saver.Flush();
        Check(!saver.Waiting(pathOf(1)) && holds(1, a), "a state is written as it was given");
        const recomp::MenuSlotInfo info = recomp::slots::Read(pathOf(1));
        Check(info.used && info.where == "Stage 2" && info.picture.width == 64, "what the menu says of it is beside it");
        const auto results = saver.Results();
        Check(results.size() == 1 && results[0].slot == 1 && results[0].saved && saver.Results().empty(), "it is said once");

        for (const auto *state : {&a, &b, &c}) {
            saver.Save(job(2, *state));
        }
        const port::StateSaver::Bytes newest = saver.Waiting(pathOf(2));
        Check(newest ? *newest == c : holds(2, c), "the newest of several to a slot is the one given back");
        saver.Flush();
        Check(holds(2, c), "... and the one kept");
        saver.Results();

        port::StateSaver::Job bad = job(3, a);
        bad.path = pathOf(3) + "/none/state.bin";
        saver.Save(bad);
        saver.Flush();
        const auto after = saver.Results();
        Check(after.size() == 1 && after[0].slot == 3 && !after[0].saved, "one that cannot be written says so");

        for (int slot = 4; slot < 10; slot++) {
            saver.Save(job(slot, slot % 2 ? a : b));
        }
    }
    bool all = true;
    for (int slot = 4; slot < 10; slot++) {
        all = all && holds(slot, slot % 2 ? a : b);
    }
    Check(all, "those still waiting at the end are written");
    std::filesystem::remove_all(folder);
    return failed ? 1 : 0;
}
