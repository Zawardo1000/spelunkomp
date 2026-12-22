// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// Save states compressed and written off the game's thread. A CV1000's state is 75 MB, and compressing it takes about
// half a second on a fast computer, for which the game stood still. The game's thread now only copies the board; Save
// hands that copy to a thread of its own that compresses it, writes it beside its place and puts it there, then writes
// what the menu says of the slot. Until a state is written, Waiting gives it back as it was handed over, so one loaded
// straight after it was saved is that one and not the file before it. What is given is always written, in order: at the
// end of the run too (Flush, or the destructor).
#pragma once

#include "../machine/read_file.h"
#include "../recomp-common/state_slots.h"
#include "state_file.h"

#include <algorithm>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace port {

class StateSaver {
public:
    using Bytes = std::shared_ptr<const std::vector<uint8_t>>;
    struct Job {
        int slot = 0;
        std::string path;
        Bytes state;                  // (uncompressed)
        std::string where;            // (the stage and score, for the menu)
        std::vector<uint32_t> screen; // (its picture there, ABGR)
        int width = 0, height = 0;
    };
    struct Result {
        int slot = 0;
        bool saved = false;
    };

    // The state handed over. One still waiting for the same file is replaced by it. Waits only when kMost other states
    // are waiting already (saved to one slot after another faster than they are written), so memory stays bounded.
    void Save(Job job) {
        std::unique_lock<std::mutex> hold(m_mutex);
        if (!m_thread.joinable()) {
            m_thread = std::thread([this] { Run(); });
        }
        for (Job &waiting : m_jobs) {
            if (waiting.path == job.path) {
                waiting = std::move(job);
                return;
            }
        }
        m_done.wait(hold, [this] { return m_jobs.size() < kMost; });
        m_jobs.push_back(std::move(job));
        m_wake.notify_one();
    }
    // The newest state for this file that is not written yet; null: the file is as it was last saved
    Bytes Waiting(const std::string &path) {
        std::lock_guard<std::mutex> hold(m_mutex);
        for (const Job &job : m_jobs) {
            if (job.path == path) {
                return job.state;
            }
        }
        return m_writing && m_writingPath == path ? m_writing : nullptr;
    }
    // Those written, or not, since last asked
    std::vector<Result> Results() {
        std::lock_guard<std::mutex> hold(m_mutex);
        return std::exchange(m_results, {});
    }
    // Until every state given is written
    void Flush() {
        std::unique_lock<std::mutex> hold(m_mutex);
        m_done.wait(hold, [this] { return m_jobs.empty() && !m_writing; });
    }
    ~StateSaver() {
        {
            std::lock_guard<std::mutex> hold(m_mutex);
            m_stop = true;
            m_wake.notify_one();
        }
        if (m_thread.joinable()) {
            m_thread.join(); // (what was given still written first)
        }
    }

private:
    static constexpr size_t kMost = 2;

    static bool Write(const Job &job) {
        std::vector<uint8_t> packed;
        if (!spelunk::PackState(*job.state, packed)) {
            return false;
        }
        const std::string temp = job.path + ".new";
        FILE *f = spelunk::OpenFile(temp, "wb");
        if (!f) {
            return false;
        }
        const bool wrote = fwrite(packed.data(), 1, packed.size(), f) == packed.size();
        if (fclose(f) != 0 || !wrote || !spelunk::ReplaceFileWith(temp, job.path)) {
            return false;
        }
        recomp::slots::Write(job.path, job.where, job.screen.empty() ? nullptr : job.screen.data(), job.width, job.height, job.width,
                             recomp::slots::Pixels::Abgr);
        return true;
    }
    void Run() {
        std::unique_lock<std::mutex> hold(m_mutex);
        for (;;) {
            m_wake.wait(hold, [this] { return m_stop || !m_jobs.empty(); });
            if (m_jobs.empty()) {
                return; // (stopping, all written)
            }
            Job job = std::move(m_jobs.front());
            m_jobs.pop_front();
            m_writing = job.state;
            m_writingPath = job.path;
            m_done.notify_all(); // (room for another)
            hold.unlock();
            const bool saved = Write(job);
            hold.lock();
            m_writing = nullptr;
            m_results.push_back({job.slot, saved});
            m_done.notify_all();
        }
    }
    std::mutex m_mutex;
    std::condition_variable m_wake, m_done;
    std::deque<Job> m_jobs;
    Bytes m_writing; // (the one being written)
    std::string m_writingPath;
    std::vector<Result> m_results;
    bool m_stop = false;
    std::thread m_thread;
};

} // namespace port
