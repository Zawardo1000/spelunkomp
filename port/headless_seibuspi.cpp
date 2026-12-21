// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// A Seibu SPI board (machine/seibuspi.h) with no window: runs a game for a number of frames with scripted input, and
// writes screenshots, RAM dumps, per-frame hashes and its sound.
//
//   --game games/<id>/game.cfg   --roms FOLDER   --frames N
//   --shot FRAME:file.png   (--raw-shots: as the board draws it, 320 x 240)
//   --dump-ram FRAME:file   --hash-log FILE   --wav FILE
//   --press FRAME:COUNT:BITS[:PLAYER]   --system FRAME:COUNT:BITS   --poke FROM:ADDRESS:VALUE[:BYTES]
//   --jumper N   the board's JP1 as the Z80 reads it (3 update, 0 normal)
//   --flash-in FILE / --flash-out FILE   the sound chip's flash memory kept between runs (2 MB)
//   --nvram-in FILE / --nvram-out FILE   the DS2404's RAM kept between runs (512 bytes)
//   --trace-pc N   the 386's program counter each N frames
#include "../machine/seibuspi.h"
#include "../runtime/romset.h"
#include "png_write.h"

#include <algorithm>
#include <chrono>
#include "../runtime/state.h"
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

bool ReadFileBytes(const std::string &path, std::vector<uint8_t> &out) {
    FILE *f = fopen(path.c_str(), "rb");
    if (!f) {
        return false;
    }
    fseek(f, 0, SEEK_END);
    out.resize(static_cast<size_t>(ftell(f)));
    fseek(f, 0, SEEK_SET);
    const size_t got = fread(out.data(), 1, out.size(), f);
    fclose(f);
    return got == out.size();
}

void WriteFileBytes(const std::string &path, const uint8_t *data, size_t size) {
    if (FILE *f = fopen(path.c_str(), "wb")) {
        fwrite(data, 1, size, f);
        fclose(f);
    }
}
} // namespace

int main(int argc, char **argv) {
    std::string configPath, romFolder = "rom", hashLog, wavPath, flashIn, flashOut, nvramIn, nvramOut;
    uint64_t frames = 600, tracePc = 0;
    int jumper = -1;
    uint32_t layersOff = 0;
    std::string sheetPath, stateOut;
    int runFirst = 0;
    bool rawShots = false;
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
        } else if (a == "--shot") {
            frameAnd(shots);
        } else if (a == "--raw-shots") {
            rawShots = true;
        } else if (a == "--dump-ram") {
            frameAnd(dumps);
        } else if (a == "--hash-log") {
            hashLog = next();
        } else if (a == "--wav") {
            wavPath = next();
        } else if (a == "--layers-off") {
            layersOff = static_cast<uint32_t>(strtoul(next().c_str(), nullptr, 16));
        } else if (a == "--sprite-sheet") {
            sheetPath = next(); // FILE:FIRST:ROWS
        } else if (a == "--state-out") {
            stateOut = next();
        } else if (a == "--run-first") {
            runFirst = atoi(next().c_str());
        } else if (a == "--jumper") {
            jumper = atoi(next().c_str());
        } else if (a == "--flash-in") {
            flashIn = next();
        } else if (a == "--flash-out") {
            flashOut = next();
        } else if (a == "--nvram-in") {
            nvramIn = next();
        } else if (a == "--nvram-out") {
            nvramOut = next();
        } else if (a == "--trace-pc") {
            tracePc = strtoull(next().c_str(), nullptr, 0);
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
    auto board = std::make_unique<SeibuSpi>();
    if (!LoadSet(romFolder, config, *board, error)) {
        fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    board->layersOff = layersOff;
    if (jumper >= 0) {
        board->sound.jumper = static_cast<uint8_t>(jumper);
    }
    std::vector<uint8_t> bytes;
    if (!flashIn.empty() && ReadFileBytes(flashIn, bytes)) {
        board->PutFlashImage(bytes);
    }
    // (no flash given, and the jumper not asked for: the first start's update is run unseen, as the program does)
    if (jumper < 0 && !board->sound.flashReady) {
        const auto t0 = std::chrono::steady_clock::now();
        const bool ok = board->EnsureFlash();
        fprintf(stderr, "sound flash update %s in %.1f s\n", ok ? "done" : "DID NOT FINISH",
                std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    }
    if (!nvramIn.empty() && ReadFileBytes(nvramIn, bytes) && bytes.size() == SeibuSpi::kNvramSize) {
        std::copy(bytes.begin(), bytes.end(), board->Nvram());
    }
    if (runFirst > 0) {
        // (for checking that a board run, then reset, starts as a new one: this many frames, then the reset)
        for (int i = 0; i < runFirst; i++) {
            board->RunFrame();
        }
        const uint8_t j = board->sound.jumper;
        board->Reset();
        std::fill(board->Nvram(), board->Nvram() + SeibuSpi::kNvramSize, 0);
        board->sound.jumper = j;
    }
    if (!sheetPath.empty()) {
        const size_t c1 = sheetPath.find(':'), c2 = sheetPath.find(':', c1 + 1);
        std::vector<uint32_t> sheet;
        const uint32_t rows = static_cast<uint32_t>(atoi(sheetPath.substr(c2 + 1).c_str()));
        board->SpriteSheet(static_cast<uint32_t>(strtoul(sheetPath.substr(c1 + 1, c2 - c1 - 1).c_str(), nullptr, 0)), rows, sheet);
        WritePng(sheetPath.substr(0, c1).c_str(), sheet.data(), 512, static_cast<int>(rows * 16));
        return 0;
    }
    const int rotate = atoi(config["rotate"].c_str());
    FILE *hashes = hashLog.empty() ? nullptr : fopen(hashLog.c_str(), "w");
    std::vector<int16_t> wav;
    const auto begun = std::chrono::steady_clock::now();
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
                    board->ram[(p.address + b) & (board->ram.size() - 1)] = static_cast<uint8_t>(p.value >> ((p.bytes - 1 - b) * 8));
                }
            }
        }
        board->RunFrame();
        if (tracePc && f % tracePc == 0) {
            fprintf(stderr, "frame %llu eip %08X cycles %llu z80 pc %04X toZ80 %llu fromZ80 %llu chipWrites %llu flashWrites %llu\n",
                    static_cast<unsigned long long>(f), board->cpu.Eip(), static_cast<unsigned long long>(board->cpu.cycles),
                    board->sound.z80.pc, static_cast<unsigned long long>(board->sound.toZ80),
                    static_cast<unsigned long long>(board->sound.fromZ80), static_cast<unsigned long long>(board->sound.chipWrites),
                    static_cast<unsigned long long>(board->sound.flashWrites));
            fprintf(stderr, "  crtc bank %04X enable %04X scroll %04X %04X %04X %04X %04X %04X\n", board->CrtcRegister(0x1A), board->CrtcRegister(0x1C),
                    board->CrtcRegister(0x20), board->CrtcRegister(0x22), board->CrtcRegister(0x24), board->CrtcRegister(0x26),
                    board->CrtcRegister(0x28), board->CrtcRegister(0x2A));
        }
        if (!wavPath.empty()) {
            wav.insert(wav.end(), board->soundOut.begin(), board->soundOut.end());
        }
        board->soundOut.clear();
        if (hashes) {
            fprintf(hashes, "%llu %016llx\n", static_cast<unsigned long long>(f), static_cast<unsigned long long>(board->StateHash()));
        }
        if (auto it = shots.find(f); it != shots.end()) {
            std::vector<uint32_t> pixels(SeibuSpi::kWidth * SeibuSpi::kHeight);
            board->Picture(pixels.data());
            int w = SeibuSpi::kWidth, h = SeibuSpi::kHeight;
            if (!rawShots && rotate) {
                pixels = Turned(pixels.data(), SeibuSpi::kWidth, SeibuSpi::kHeight, rotate, w, h);
            }
            WritePng(it->second.c_str(), pixels.data(), w, h);
        }
        if (auto it = dumps.find(f); it != dumps.end()) {
            WriteFileBytes(it->second, board->ram.data(), board->ram.size());
        }
    }
    if (hashes) {
        fclose(hashes);
    }
    if (!wavPath.empty()) {
        WriteWav(wavPath, wav, SeibuSpi::kSoundHz);
    }
    if (!flashOut.empty()) {
        const std::vector<uint8_t> image = board->FlashImage();
        WriteFileBytes(flashOut, image.data(), image.size());
    }
    if (!nvramOut.empty()) {
        WriteFileBytes(nvramOut, board->Nvram(), SeibuSpi::kNvramSize);
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begun).count();
    if (!stateOut.empty()) {
        std::vector<uint8_t> state;
        Archive ar(state, true);
        board->Serialize(ar);
        if (FILE *f = fopen(stateOut.c_str(), "wb")) {
            fwrite(state.data(), 1, state.size(), f);
            fclose(f);
        }
    }
    fprintf(stderr, "ran %llu frames in %.2f s (%.1f fps), eip %08X, region %02X\n", static_cast<unsigned long long>(frames), seconds,
            seconds > 0 ? static_cast<double>(frames) / seconds : 0.0, board->cpu.Eip(), board->Region());
    return 0;
}
