// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// Runs machine/v30.cpp against recordings of a real V30 (tools/v30test/run.sh): what each instruction leaves in the registers,
// the flags and the memory, how many clocks it takes, and the clock each of its reads and writes begins on.
#define V30_TUNE static
#include "../../machine/v30.cpp"

#include "../v25test/json.h"

#include <algorithm>
#include <atomic>
#include <dirent.h>
#include <thread>

using namespace spelunk;

namespace {

const char *const kNames[] = {"ax", "cx", "dx", "bx", "sp", "bp", "si", "di", "es", "cs", "ss", "ds", "ip", "flags"};

// (-p) A repeated instruction stopped at every word and gone on with, as when two CPUs take turns: the same result, on
// the same clocks
bool g_stopped = false;
void StepOne(V30 &cpu) {
    if (!g_stopped) {
        cpu.Step();
        return;
    }
    do {
        cpu.RunTo(cpu.cycles + 1);
    } while (cpu.InRepeat());
}

struct Cycle {
    int at;
    char kind; // R, W, I(n), O(ut), A(cknowledge)
    uint32_t address;
    bool operator==(const Cycle &o) const {
        return at == o.at && kind == o.kind && address == o.address;
    }
};

struct Case {
    std::string name;
    uint16_t before[14], after[14];
    std::vector<std::pair<uint32_t, uint8_t>> ram, ramAfter;
    std::vector<uint16_t> ports; // what each IN read
    std::vector<Cycle> cycles;
    int queue = 0, clocks = 0, pin = -1;
};

struct Form {
    std::string name;
    std::vector<Case> cases;
};

struct Bus : V30Bus {
    std::vector<uint8_t> mem = std::vector<uint8_t>(1 << 20, 0x90);
    std::vector<uint32_t> written;
    std::vector<Cycle> cycles;
    const Case *test = nullptr;
    unsigned port = 0;
    int vector = 0xFF;
    V30 *cpu = nullptr;
    int64_t zero = 0;

    void Log(char kind, uint32_t address) {
        cycles.push_back({static_cast<int>(static_cast<int64_t>(cpu->AccessTime()) - zero), kind, address});
    }
    uint8_t Read8(uint32_t a) override {
        Log('R', a);
        return mem[a];
    }
    uint16_t Read16(uint32_t a) override {
        Log('R', a);
        return static_cast<uint16_t>(mem[a] | mem[a + 1] << 8);
    }
    void Write8(uint32_t a, uint8_t v) override {
        Log('W', a);
        mem[a] = v;
        written.push_back(a);
    }
    void Write16(uint32_t a, uint16_t v) override {
        Log('W', a);
        mem[a] = static_cast<uint8_t>(v);
        mem[a + 1] = static_cast<uint8_t>(v >> 8);
        written.push_back(a);
        written.push_back(a + 1);
    }
    uint8_t Fetch8(uint32_t a) override {
        return mem[a];
    }
    uint8_t In8(uint16_t p) override {
        if (!(port & 1) || (p & 1) == 0) {
            Log('I', p);
        }
        return static_cast<uint8_t>(test->after[0] >> (8 * (port++ & 1)));
    }
    void Out8(uint16_t p, uint8_t) override {
        if (cycles.empty() || cycles.back().kind != 'O' || (p & 1) == 0) {
            Log('O', p);
        }
    }
    uint8_t InterruptAck() override {
        Log('A', 0);
        cpu->SetIrq(false);
        return static_cast<uint8_t>(vector);
    }
};

Case Read(const Json &j) {
    Case c;
    c.name = j.Get("name")->str;
    const Json &before = *j.Get("initial"), &after = *j.Get("final");
    for (int i = 0; i < 14; i++) {
        c.before[i] = c.after[i] = static_cast<uint16_t>(before.Get("regs")->Get(kNames[i])->Int());
        if (const Json *v = after.Get("regs")->Get(kNames[i])) {
            c.after[i] = static_cast<uint16_t>(v->Int());
        }
    }
    for (const Json &e : before.Get("ram")->arr) {
        c.ram.push_back({static_cast<uint32_t>(e.arr[0].Int()), static_cast<uint8_t>(e.arr[1].Int())});
    }
    for (const Json &e : after.Get("ram")->arr) {
        c.ramAfter.push_back({static_cast<uint32_t>(e.arr[0].Int()), static_cast<uint8_t>(e.arr[1].Int())});
    }
    c.queue = static_cast<int>(before.Get("queue")->arr.size());
    const std::vector<Json> &rows = j.Get("cycles")->arr;
    c.clocks = static_cast<int>(rows.size()) - 1;
    for (size_t t = 0; t < rows.size(); t++) {
        if (rows[t].arr[8].str != "T1") {
            continue;
        }
        std::string kind = t ? rows[t - 1].arr[7].str : rows[t].arr[7].str;
        if (kind == "PASV") {
            kind = rows[t].arr[7].str;
        }
        const uint32_t address = static_cast<uint32_t>(rows[t].arr[1].Int());
        const char k = kind == "MEMR" ? 'R' : kind == "MEMW" ? 'W' : kind == "IOR" ? 'I' : kind == "IOW" ? 'O' : kind == "INTA" ? 'A' : 0;
        if (k == 'A' && !c.cycles.empty() && c.cycles.back().kind == 'A') {
            c.cycles.back().at = static_cast<int>(t); // (the second of the two)
        } else if (k == 'A') {
            c.cycles.push_back({static_cast<int>(t), k, 0});
        } else if (k) {
            c.cycles.push_back({static_cast<int>(t), k, k == 'I' || k == 'O' ? address & 0xFFFF : address});
        }
    }
    if (const Json *e = j.Get("evt")) {
        c.pin = static_cast<int>(e->Get("delay")->Int());
    }
    return c;
}

struct Score {
    int total = 0, state = 0, clocks = 0, near = 0, bus = 0;
    long off = 0, all = 0, sum = 0;
};

Score Run(const Form &f, int verbose) {
    Bus bus;
    V30 cpu(bus);
    bus.cpu = &cpu;
    Score s;
    const bool interrupt = f.name.find("INT") != std::string::npos;
    for (const Case &c : f.cases) {
        cpu.cycles = 1000;
        bus.zero = 1000;
        cpu.SetIrq(false);
        cpu.Reset();
        for (int i = 0; i < 8; i++) {
            cpu.SetReg(i, c.before[i]);
        }
        for (int i = 0; i < 4; i++) {
            cpu.SetSeg(i, c.before[8 + i]);
        }
        cpu.SetIp(c.before[12]);
        cpu.SetPsw(c.before[13]);
        for (auto &e : c.ram) {
            bus.mem[e.first] = e.second;
        }
        bus.test = &c;
        bus.port = 0;
        bus.written.clear();
        bus.cycles.clear();
        cpu.SetQueue(static_cast<unsigned>(c.queue), c.queue ? 990 : 995);
        if (interrupt) {
            // (the recordings that begin with an empty queue count the pin's clocks from two before the first byte's)
            cpu.SetIrq(true, 1000 + static_cast<uint64_t>(c.pin) - (c.queue ? 0 : 2));
            for (int n = 0; n < 40 && std::none_of(bus.cycles.begin(), bus.cycles.end(), [](const Cycle &y) { return y.kind == 'A'; }); n++) {
                StepOne(cpu);
            }
        } else {
            StepOne(cpu);
        }
        s.total++;
        std::string why;
        char b[96];
        for (int i = 0; i < 14; i++) {
            const uint16_t got = i < 8 ? cpu.Reg(i) : i < 12 ? cpu.Seg(i - 8) : i == 12 ? cpu.Ip() : cpu.Psw();
            if (got != c.after[i]) {
                snprintf(b, sizeof(b), " %s %04X!=%04X", kNames[i], got, c.after[i]);
                why += b;
            }
        }
        for (auto &e : c.ramAfter) {
            if (bus.mem[e.first] != e.second) {
                snprintf(b, sizeof(b), " [%05X] %02X!=%02X", e.first, bus.mem[e.first], e.second);
                why += b;
            }
        }
        const bool state = why.empty();
        const int clocks = static_cast<int>(static_cast<int64_t>(cpu.NextOpcode()) - 1000);
        const int off = clocks - c.clocks;
        const bool same = bus.cycles == c.cycles;
        s.state += state;
        s.clocks += off == 0;
        s.near += off >= -1 && off <= 1;
        s.bus += same;
        s.off += off < 0 ? -off : off;
        s.sum += off;
        s.all += c.clocks;
        if (verbose && (!state || off || !same)) {
            verbose--;
            printf("  %s q%d ip%d:%s clocks %d want %d\n    got ", c.name.c_str(), c.queue, c.before[12] & 1, why.c_str(), clocks, c.clocks);
            for (const Cycle &y : bus.cycles) {
                printf(" %d%c%05X", y.at, y.kind, y.address);
            }
            printf("\n    want");
            for (const Cycle &y : c.cycles) {
                printf(" %d%c%05X", y.at, y.kind, y.address);
            }
            printf("\n");
        }
        for (uint32_t a : bus.written) {
            bus.mem[a & 0xFFFFF] = 0x90;
        }
        for (auto &e : c.ram) {
            bus.mem[e.first] = 0x90;
        }
        for (auto &e : c.ramAfter) {
            bus.mem[e.first] = 0x90;
        }
    }
    return s;
}

template <class F>
void Parallel(size_t n, F f) {
    std::atomic<size_t> next{0};
    std::vector<std::thread> threads;
    for (unsigned i = 0; i < std::min(6u, std::max(1u, std::thread::hardware_concurrency())); i++) {
        threads.emplace_back([&] {
            for (size_t k; (k = next++) < n;) {
                f(k);
            }
        });
    }
    for (std::thread &t : threads) {
        t.join();
    }
}

} // namespace

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "v30test FOLDER [-v N] [-t] [-p] [FORM...]\n");
        return 2;
    }
    const std::string folder = argv[1];
    int verbose = 0;
    bool tune = false;
    std::vector<std::string> only;
    for (int i = 2; i < argc; i++) {
        const std::string a = argv[i];
        if (a == "-v" && i + 1 < argc) {
            verbose = atoi(argv[++i]);
        } else if (a == "-p") {
            g_stopped = true;
        } else if (a == "-t") {
            tune = true;
        } else {
            only.push_back(a);
        }
    }
    std::vector<Form> forms;
    if (DIR *d = opendir(folder.c_str())) {
        while (dirent *e = readdir(d)) {
            const std::string n = e->d_name;
            if (n.size() < 9 || n.compare(n.size() - 8, 8, ".json.gz")) {
                continue;
            }
            const std::string form = n.substr(0, n.size() - 8);
            // (the pins the core has not: NMI, POLL, RESET)
            if (only.empty() ? form.find("NMI") != std::string::npos || form.find("POLL") != std::string::npos || form == "HLT.RES"
                             : std::find(only.begin(), only.end(), form) == only.end()) {
                continue;
            }
            forms.push_back({form, {}});
        }
        closedir(d);
    }
    if (forms.empty()) {
        fprintf(stderr, "no recordings in %s\n", folder.c_str());
        return 2;
    }
    std::sort(forms.begin(), forms.end(), [](const Form &a, const Form &b) { return a.name < b.name; });
    Parallel(forms.size(), [&](size_t i) {
        std::string text;
        ReadFile(folder + "/" + forms[i].name + ".json.gz", true, text);
        Parser p{text.data(), text.data() + text.size()};
        const Json j = p.Value();
        for (const Json &c : j.arr) {
            forms[i].cases.push_back(Read(c));
        }
    });
    auto all = [&](std::vector<Score> &scores) {
        scores.assign(forms.size(), {});
        if (verbose) {
            for (size_t i = 0; i < forms.size(); i++) {
                printf("%s\n", forms[i].name.c_str());
                scores[i] = Run(forms[i], verbose);
            }
        } else {
            Parallel(forms.size(), [&](size_t i) { scores[i] = Run(forms[i], 0); });
        }
        Score t;
        for (const Score &s : scores) {
            t.total += s.total, t.state += s.state, t.clocks += s.clocks, t.near += s.near, t.bus += s.bus;
            t.off += s.off, t.all += s.all, t.sum += s.sum;
        }
        return t;
    };
    std::vector<Score> scores;
    if (tune) {
        auto attempt = [&](const char *what, int &value, int from, int to) {
            const int keep = value;
            for (value = from; value <= to; value++) {
                const Score t = all(scores);
                printf("%s %d%s: clocks %d, bus %d, off %ld\n", what, value, value == keep ? " (as it is)" : "", t.clocks, t.bus, t.off);
            }
            value = keep;
        };
        attempt("ready", kReady, 4, 6);
        attempt("room", kRoom, 1, 3);
        attempt("idle", kIdle, 1, 3);
        attempt("reserve", kReserve, 1, 4);
        return 0;
    }
    const Score t = all(scores);
    for (size_t i = 0; i < forms.size(); i++) {
        const Score &s = scores[i];
        if (s.state != s.total || s.clocks != s.total || s.bus != s.total) {
            printf("%-7s of %d: state %d, clocks %d (within one: %d; off %+.2f), bus %d\n", forms[i].name.c_str(), s.total, s.state, s.clocks,
                   s.near, double(s.sum) / s.total, s.bus);
        }
    }
    printf("%zu forms, %d runs: state right %.2f%%, clocks exact %.2f%%, within one %.2f%%, every bus cycle on its clock %.2f%%; "
           "clocks in all %+.3f%%\n",
           forms.size(), t.total, 100.0 * t.state / t.total, 100.0 * t.clocks / t.total, 100.0 * t.near / t.total, 100.0 * t.bus / t.total,
           100.0 * t.sum / t.all);
    return t.state == t.total ? 0 : 1;
}
