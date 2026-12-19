// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// A local test. Pass a scratch music folder with tune-1.mp3, tune-1-stage-2.mp3 and
// an invalid tune-2.mp3, then the Mushihimesama sound ROMs in chip byte order.
#include "../port/soundtrack.h"
#include "../machine/ymz770.h"
#include <algorithm>
#include <cassert>
#include <fstream>
#include <iterator>

int main(int argc, char **argv) {
    assert(argc == 3);
    port::Soundtrack music;
    music.Load(argv[1]);
    const auto *generic = music.Find(1, 0);
    assert(generic && !generic->empty());
    assert(music.Find(1, 1) == generic);
    assert(music.Find(1, 2) && music.Find(1, 2) != generic);
    assert(!music.Find(2, 0) && !music.Find(3, 0));

    std::ifstream file(argv[2], std::ios::binary);
    std::vector<uint8_t> rom(std::istreambuf_iterator<char>{file}, {});
    assert(rom.size() == 0x800000);
    auto play = [&](int tune, int musicGain, int effectsGain, bool replace, bool effect) {
        spelunk::Ymz770 chip;
        chip.rom = rom.data();
        chip.romSize = static_cast<uint32_t>(rom.size());
        chip.Reset();
        chip.musicPercent = musicGain;
        chip.effectsPercent = effectsGain;
        if (replace) {
            chip.SetReplacement([&](int n) { return music.Find(n, 0); });
        }
        chip.WriteRegister(1, 128);
        chip.WriteRegister(0x80, static_cast<uint8_t>(tune));
        chip.WriteRegister(0x81, 2);
        if (effect) {
            chip.WriteRegister(0x44, 3);
            chip.WriteRegister(0x45, 64);
            chip.WriteRegister(0x46, 8);
            chip.WriteRegister(0x47, 2);
        }
        chip.RunTo(20000, 16000);
        assert(chip.sampleRate == 16000);
        std::vector<uint8_t> state;
        spelunk::Archive save(state, true);
        chip.Serialize(save);
        chip.KeepDecoders(0);
        chip.out.clear();
        chip.RunTo(22000, 16000);
        auto samples = chip.out;
        spelunk::Archive load(state, false);
        chip.Serialize(load);
        chip.PutBackDecoders(0);
        chip.out.clear();
        chip.RunTo(22000, 16000);
        assert(chip.out == samples);
        return std::make_pair(std::move(samples), std::move(state));
    };
    auto original = play(1, 100, 100, false, true);
    auto arranged = play(1, 100, 100, true, true);
    assert(original.first != arranged.first && original.second == arranged.second);
    assert(play(2, 100, 100, true, true) == play(2, 100, 100, false, true));
    auto effects = play(1, 0, 100, true, true);
    assert(effects == play(1, 0, 100, false, true));
    assert(std::any_of(effects.first.begin(), effects.first.end(), [](auto s) { return s != 0; }));
    assert(play(1, 100, 0, true, true).first == play(1, 100, 100, true, false).first);
    auto silent = play(1, 0, 0, true, true);
    assert(std::all_of(silent.first.begin(), silent.first.end(), [](auto s) { return s == 0; }));
}
