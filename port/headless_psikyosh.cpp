// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// A Psikyo SH-2 board (machine/psikyosh.h) with no window: runs a game for a number of frames with scripted input,
// and writes screenshots, RAM dumps, per-frame hashes and its sound.
//
//   --game games/<id>/game.cfg   --roms FOLDER   --frames N
//   --cpu interpreter|blocks|native   how the game's code is run (blocks and native once it is translated)
//   --shot FRAME:file.png   (--raw-shots: as the board draws it, 320 x 224)
//   --dump-ram FRAME:file   --hash-log FILE   --wav FILE   --record FILE [--record-static N]
//   --press FRAME:COUNT:BITS[:PLAYER]   --system FRAME:COUNT:BITS   --poke FROM:ADDRESS:VALUE[:BYTES]
//   --timing   the board's slowdown (the game program's "Slowdown", on there by default)
//   --jumpers HEX   the region jumpers in place of game.cfg's
//   SPELUNK_WATCH=lo-hi   SPELUNK_BREAK=addr,...   SPELUNK_TRACE_IRQ=1   SPELUNK_TRACE_ONCHIP=1   SPELUNK_TRACE_BUS=1
#include "../machine/psikyosh.h"
#include "../runtime/romset.h"
#include "png_write.h"

#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace spelunk;

namespace {
struct Held {
    uint64_t from, count;
    uint32_t bits;
    int player; // (-1: the system switches)
};

std::vector<uint32_t> Turned(const uint32_t *in, int w, int h, int degrees, int &outW, int &outH) {
    outW = degrees % 180 ? h : w;
    outH = degrees % 180 ? w : h;
    std::vector<uint32_t> out(static_cast<size_t>(outW) * outH);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int ox = x, oy = y;
            switch (degrees) {
            case 90: ox = h - 1 - y; oy = x; break;
            case 180: ox = w - 1 - x; oy = h - 1 - y; break;
            case 270: ox = y; oy = w - 1 - x; break;
            default: break;
            }
            out[static_cast<size_t>(oy) * outW + ox] = in[static_cast<size_t>(y) * w + x];
        }
    }
    return out;
}

void WriteWav(const std::string &path, const std::vector<int16_t> &samples, uint32_t rate) {
    FILE *f = fopen(path.c_str(), "wb");
    if (!f) {
        return;
    }
    const uint32_t bytes = static_cast<uint32_t>(samples.size() * 2);
    auto u32 = [&](uint32_t v) { fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { fwrite(&v, 2, 1, f); };
    fwrite("RIFF", 1, 4, f);
    u32(36 + bytes);
    fwrite("WAVEfmt ", 1, 8, f);
    u32(16);
    u16(1);
    u16(1);
    u32(rate);
    u32(rate * 2);
    u16(2);
    u16(16);
    fwrite("data", 1, 4, f);
    u32(bytes);
    fwrite(samples.data(), 2, samples.size(), f);
    fclose(f);
}
} // namespace

int main(int argc, char **argv) {
    std::string configPath, romFolder = "rom", cpuMode = "interpreter", hashLog, wavPath, entriesPath, jumpersGiven;
    unsigned recordStatic = 0;
    uint64_t frames = 600;
    bool rawShots = false, timingOn = false;
    std::map<uint64_t, std::string> shots, dumps;
    std::vector<Held> held;
    struct Poke {
        uint64_t from;
        uint32_t address, value, bytes;
    };
    std::vector<Poke> pokes;
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        auto next = [&]() { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
        auto frameAnd = [&](std::map<uint64_t, std::string> &into) {
            const std::string v = next();
            const size_t colon = v.find(':');
            into[strtoull(v.substr(0, colon).c_str(), nullptr, 0)] = v.substr(colon + 1);
        };
        if (a == "--game") {
            configPath = next();
        } else if (a == "--roms") {
            romFolder = next();
        } else if (a == "--frames") {
            frames = strtoull(next().c_str(), nullptr, 0);
        } else if (a == "--cpu") {
            cpuMode = next();
        } else if (a == "--shot") {
            frameAnd(shots);
        } else if (a == "--timing") {
            timingOn = true;
        } else if (a == "--raw-shots") {
            rawShots = true;
        } else if (a == "--dump-ram") {
            frameAnd(dumps);
        } else if (a == "--hash-log") {
            hashLog = next();
        } else if (a == "--wav") {
            wavPath = next();
        } else if (a == "--record") {
            entriesPath = next();
        } else if (a == "--record-static") {
            recordStatic = static_cast<unsigned>(strtoul(next().c_str(), nullptr, 0));
        } else if (a == "--jumpers") {
            jumpersGiven = next();
        } else if (a == "--poke") {
            const std::string v = next();
            Poke poke{0, 0, 0, 1};
            char *end = nullptr;
            poke.from = strtoull(v.c_str(), &end, 0);
            poke.address = static_cast<uint32_t>(strtoul(*end ? end + 1 : end, &end, 0));
            poke.value = static_cast<uint32_t>(strtoul(*end ? end + 1 : end, &end, 0));
            if (*end) {
                poke.bytes = static_cast<uint32_t>(strtoul(end + 1, nullptr, 0));
            }
            pokes.push_back(poke);
        } else if (a == "--press" || a == "--system") {
            const std::string v = next();
            unsigned long long from = 0, count = 1;
            unsigned bits = 0;
            int player = 1;
            if (sscanf(v.c_str(), "%llu:%llu:%i:%d", &from, &count, &bits, &player) < 3) {
                fprintf(stderr, "%s wants FRAME:COUNT:BITS\n", a.c_str());
                return 2;
            }
            held.push_back({from, count, bits, a == "--system" ? -1 : (player == 2 ? 1 : 0)});
        } else {
            fprintf(stderr, "unknown argument %s\n", a.c_str());
            return 2;
        }
    }

    GameConfig config;
    std::string error;
    if (configPath.empty()) {
        ParseGameConfig(BuiltInGameConfig(), config);
    } else if (!ReadGameConfig(configPath, config, error)) {
        fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    auto board = std::make_unique<PsikyoSh>();
    if (!LoadSet(romFolder, config, *board, error)) {
        fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    if (!jumpersGiven.empty()) {
        board->jumpers = static_cast<uint32_t>(strtoul(jumpersGiven.c_str(), nullptr, 16));
    }
    SH3 &cpu = board->cpu;
    cpu.mode = cpuMode == "blocks" ? SH3::Mode::Blocks : cpuMode == "native" ? SH3::Mode::Native : SH3::Mode::Interpreter;
    if (cpu.mode == SH3::Mode::Native) {
        cpu.InstallTranslations();
    }
    cpu.SetTiming(timingOn);
    cpu.recording = !entriesPath.empty();
    cpu.recordStatic = recordStatic;
    if (const char *watch = getenv("SPELUNK_WATCH")) {
        unsigned lo = 0, hi = 0;
        if (sscanf(watch, "%x-%x", &lo, &hi) == 2) {
            cpu.watchLo = lo;
            cpu.watchHi = hi;
            cpu.watching = true;
        }
    }
    const int rotate = atoi(config["rotate"].c_str());
    FILE *hashes = hashLog.empty() ? nullptr : fopen(hashLog.c_str(), "w");
    std::vector<int16_t> wav;
    // (the frames the game finished no picture in, from frame SPELUNK_LATE_FROM on; SPELUNK_LATE_LOG=1: each of them)
    const uint64_t lateFrom = getenv("SPELUNK_LATE_FROM") ? strtoull(getenv("SPELUNK_LATE_FROM"), nullptr, 0) : 0;
    const bool lateLog = getenv("SPELUNK_LATE_LOG") != nullptr;
    uint64_t late = 0;
    for (uint64_t f = 0; f < frames; f++) {
        board->inputs[0] = board->inputs[1] = board->system = 0;
        for (const Held &h : held) {
            if (f >= h.from && f < h.from + h.count) {
                (h.player < 0 ? board->system : board->inputs[h.player]) |= h.bits;
            }
        }
        for (const Poke &p : pokes) {
            if (f >= p.from) {
                for (uint32_t b = 0; b < p.bytes; b++) {
                    board->ram[(p.address + b) & (SH3::kRamSize - 1)] = static_cast<uint8_t>(p.value >> ((p.bytes - 1 - b) * 8));
                }
            }
        }
        const uint32_t before = board->pictures;
        board->RunFrame();
        if (board->pictures == before && f >= lateFrom) {
            late++;
            if (lateLog) {
                fprintf(stderr, "late %llu\n", static_cast<unsigned long long>(f));
            }
        }
        if (!wavPath.empty()) {
            wav.insert(wav.end(), board->sound.begin(), board->sound.end());
        }
        board->sound.clear();
        if (hashes) {
            fprintf(hashes, "%llu %016llx\n", static_cast<unsigned long long>(f), static_cast<unsigned long long>(board->StateHash()));
        }
        if (auto it = shots.find(f); it != shots.end()) {
            std::vector<uint32_t> pixels(PsikyoSh::kWidth * PsikyoSh::kHeight);
            board->Picture(pixels.data());
            int w = PsikyoSh::kWidth, h = PsikyoSh::kHeight;
            if (!rawShots && rotate) {
                pixels = Turned(pixels.data(), PsikyoSh::kWidth, PsikyoSh::kHeight, rotate, w, h);
            }
            WritePng(it->second.c_str(), pixels.data(), w, h);
        }
        if (auto it = dumps.find(f); it != dumps.end()) {
            if (FILE *out = fopen(it->second.c_str(), "wb")) {
                fwrite(board->ram.data(), 1, board->ram.size(), out);
                fclose(out);
            }
        }
    }
    if (hashes) {
        fclose(hashes);
    }
    if (!wavPath.empty()) {
        WriteWav(wavPath, wav, PsikyoSh::kSoundHz);
    }
    if (!entriesPath.empty()) {
        cpu.SaveRecording(entriesPath.c_str());
    }
    fprintf(stderr, "ran %llu frames, %llu late, pc %08X\n", static_cast<unsigned long long>(frames),
            static_cast<unsigned long long>(late), cpu.PC);
    return 0;
}
