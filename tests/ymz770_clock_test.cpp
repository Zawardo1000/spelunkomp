// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kurt. Part of spelunkomp.
// The CV1000 sound chip's sample clock (machine/ymz770.cpp, Ymz770::RunTo): when a phrase changes the sample rate, the
// samples made at the old rate keep their exact time instead of dropping the fractional CPU cycle of each change. A
// synthetic ROM holds alternating 16 kHz and 44.1 kHz AMM frames (header only: eight unallocated bands, 36 slices,
// 1,152 samples each); the exact clock has made 80,133 samples by CPU cycle 350,500,000 where the old integer count
// made 80,134.
//   ninja -C build/<game> ymz770-clock-test && build/<game>/ymz770-clock-test
#include "../machine/ymz770.h"
#include "../runtime/state.h"

#include <cstdio>
#include <vector>

using namespace spelunk;

namespace {

constexpr uint64_t kCpuHz = 102400000;

struct BitWriter {
    std::vector<uint8_t> bytes;
    unsigned bits = 0;
    void Put(uint32_t value, int count) {
        for (int i = count - 1; i >= 0; i--) {
            if ((bits & 7) == 0) {
                bytes.push_back(0);
            }
            if (value & (1u << i)) {
                bytes.back() |= static_cast<uint8_t>(0x80u >> (bits & 7));
            }
            bits++;
        }
    }
};

// (an AMM frame whose header names the rate: 3-B.2c's eight bands, none allocated, 36 slices, mono)
void Frame(BitWriter &w, int rate) {
    const bool half = rate == 16000;
    w.Put(0xFFF, 12);              // (sync)
    w.Put(half ? 2 : 6, 3);        // (ID and layer II)
    w.Put(0, 1);                   // (older form)
    w.Put(11, 4);                  // (whole packets: 33 slices)
    w.Put(half ? 2 : 0, 2);        // (13818-3's half rate code 2 is 16000; 11172-3's code 0 is 44100)
    w.Put(3, 2);                   // (slices in the last packet: 3 more = 36)
    w.Put(3, 2);                   // (mono)
    w.Put(0, 2);                   // (mode extension)
    w.Put(2, 3);                   // (table 2: 3-B.2c)
    w.Put(0, 1);                   // (zero)
    for (int band = 0; band < 8; band++) {
        w.Put(0, band < 2 ? 4 : 3); // (allocation 0: the band is not sent)
    }
}

std::vector<uint8_t> MakeRom(int frames) {
    BitWriter w;
    for (int i = 0; i < frames; i++) {
        Frame(w, (i % 2) == 0 ? 16000 : 44100);
    }
    std::vector<uint8_t> rom(0x4000, 0);
    const unsigned start = 0x100;
    for (size_t i = 0; i < w.bytes.size(); i++) {
        rom[start + i] = w.bytes[i];
    }
    rom[0] = 0; // (phrase 0's table)
    rom[1] = static_cast<uint8_t>(start >> 16);
    rom[2] = static_cast<uint8_t>(start >> 8);
    rom[3] = static_cast<uint8_t>(start);
    return rom;
}

void Start(Ymz770 &chip) {
    chip.WriteRegister(0x40, 0);   // (phrase 0)
    chip.WriteRegister(0x41, 128); // (volume)
    chip.WriteRegister(0x42, 8);   // (pan)
    chip.WriteRegister(0x43, 3);   // (key on, looping)
}

} // namespace

int main() {
    unsigned failed = 0, count = 0;
    auto check = [&](const char *name, bool ok) {
        count++;
        if (!ok) {
            failed++;
            printf("FAIL %s\n", name);
        }
    };
    const std::vector<uint8_t> rom = MakeRom(1000);

    {
        Ymz770 chip;
        chip.rom = rom.data();
        chip.romSize = static_cast<uint32_t>(rom.size());
        chip.Reset();
        Start(chip);
        chip.RunTo(7379200, kCpuHz); // (1,153 samples at 16000: the switch to the 44.1 kHz frame)
        check("the rate switch is seen", chip.out.size() == 1153 && chip.sampleRate == 44100);
    }
    {
        Ymz770 one, chunked;
        for (Ymz770 *chip : {&one, &chunked}) {
            chip->rom = rom.data();
            chip->romSize = static_cast<uint32_t>(rom.size());
            chip->Reset();
            Start(*chip);
        }
        one.RunTo(350500000, kCpuHz);
        for (uint64_t c = 500000; c <= 350500000; c += 500000) {
            chunked.RunTo(c, kCpuHz);
        }
        check("the exact clock makes 80,133 samples by 350,500,000 cycles", one.out.size() == 80133);
        check("chunked RunTo calls make the same samples", chunked.out == one.out);
    }
    {
        Ymz770 chip;
        chip.rom = rom.data();
        chip.romSize = static_cast<uint32_t>(rom.size());
        chip.Reset();
        Start(chip);
        chip.RunTo(11000000, kCpuHz);
        std::vector<uint8_t> state;
        {
            Archive save(state, true);
            chip.Serialize(save);
        }
        const size_t made = chip.out.size();
        chip.RunTo(11040000, kCpuHz);
        std::vector<int16_t> tail(chip.out.begin() + static_cast<long>(made), chip.out.end());
        check("the clock has a phase to keep", made == 2452 && !tail.empty());
        Ymz770 loaded;
        loaded.rom = rom.data();
        loaded.romSize = static_cast<uint32_t>(rom.size());
        loaded.Reset();
        Archive load(state, false);
        loaded.Serialize(load);
        loaded.RunTo(11040000, kCpuHz);
        check("the phase survives a save state", load.Ok() && loaded.out == tail);
    }
    printf("ymz770-clock-test: %u of %u cases right\n", count - failed, count);
    return failed ? 1 : 0;
}
