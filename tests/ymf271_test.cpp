// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The YMF271's self-test (machine/ymf271.h): an FM slot's pitch against the datasheet's formula
// f = fnum * 2^(block - 21) * MUL * fs, the envelope's decay time, PCM playing 8- and 12-bit sample bytes and looping,
// the timers' periods (timer A 1024 - A samples, timer B 16 * (256 - B)), the end flags, and save states.
//   clang++ -std=c++20 -O1 tests/ymf271_test.cpp machine/ymf271.cpp -o /tmp/ymf271-test && /tmp/ymf271-test
#include "../machine/ymf271.h"
#include "../runtime/state.h"

#include <cmath>
#include <cstdio>
#include <vector>

using namespace spelunk;

namespace {

int failures = 0;
void Check(bool ok, const char *what) {
    printf("%s: %s\n", ok ? "ok  " : "FAIL", what);
    failures += !ok;
}

void Fm(Ymf271 &c, int bank, uint8_t addr, uint8_t data) {
    c.Write(bank * 2, addr);
    c.Write(bank * 2 + 1, data);
}
void Util(Ymf271 &c, uint8_t addr, uint8_t data) {
    c.Write(0xc, addr);
    c.Write(0xd, data);
}
void Pcm(Ymf271 &c, uint8_t addr, uint8_t data) {
    c.Write(8, addr);
    c.Write(9, data);
}

// Slot 0 (bank 0, group 0) alone (sync 3), a sine, as loud and fast to start as can be
void SetupSine(Ymf271 &c, int block, int fnum, int mul, bool keyOn = true) {
    Util(c, 0x00, 3);
    Fm(c, 0, 0x30, mul);
    Fm(c, 0, 0x40, 0);
    Fm(c, 0, 0x50, 0xff); // AR 31, KS 7: attack to 0 dB at once
    Fm(c, 0, 0x60, 0);
    Fm(c, 0, 0x70, 0);
    Fm(c, 0, 0x80, 0x0f); // D1L 0, RR 15
    Fm(c, 0, 0xa0, static_cast<uint8_t>(block << 4 | (fnum >> 8)));
    Fm(c, 0, 0x90, fnum & 0xff);
    Fm(c, 0, 0xb0, 0);
    Fm(c, 0, 0xc0, 15);
    Fm(c, 0, 0xd0, 0x00);
    Fm(c, 0, 0xe0, 0xff);
    if (keyOn) {
        Fm(c, 0, 0x00, 1);
    }
}

// Rising zero crossings in `n` samples of CH0 after skipping `skip`
int Crossings(Ymf271 &c, int skip, int n) {
    std::vector<int16_t> buf(2 * static_cast<size_t>(skip + n));
    c.Render(buf.data(), static_cast<size_t>(skip + n));
    int count = 0;
    for (int i = skip + 1; i < skip + n; i++) {
        if (buf[2 * (i - 1)] < 0 && buf[2 * i] >= 0) {
            count++;
        }
    }
    return count;
}

void TestPitch() {
    struct Case {
        int block, fnum, mul;
    } cases[] = {{7, 0x400, 1}, {6, 0x400, 2}, {7, 0x200, 3}, {7, 0x400, 0}};
    for (auto &k : cases) {
        Ymf271 c;
        c.Reset();
        SetupSine(c, k.block, k.fnum, k.mul);
        // datasheet: f = fnum * 2^(block - 21) * MUL (MUL 0 = 1/2) * fs; cycles in 6400 samples
        double mul = k.mul ? k.mul : 0.5;
        double expect = k.fnum * std::pow(2.0, k.block - 21) * mul * 6400;
        int got = Crossings(c, 64, 6400);
        char name[96];
        snprintf(name, sizeof name, "pitch block %d fnum 0x%X MUL %d: %d cycles (expected %.1f)", k.block, k.fnum, k.mul,
                 got, expect);
        Check(std::fabs(got - expect) <= 1.0, name);
    }
}

void TestEnvelope() {
    Ymf271 c;
    c.Reset();
    SetupSine(c, 7, 0x400, 1, false);
    Fm(c, 0, 0x50, 0x1f); // KS 0: no rate scaling, so the figures below are the plain rates
    Fm(c, 0, 0x60, 20); // D1R 20 -> rate 40: 4 attenuation units per 32 samples
    Fm(c, 0, 0x80, 0x4f); // D1L 4 -> 128 units, RR 15
    Fm(c, 0, 0x00, 1);
    int16_t b[2];
    int reached = -1;
    for (int i = 0; i < 4000; i++) {
        c.Render(b, 1);
        if (reached < 0 && c.EnvelopeState(0) == 2) {
            reached = i;
        }
    }
    // 128 units / (1/8 per sample) = 1024 samples
    char name[96];
    snprintf(name, sizeof name, "decay 1 reaches D1L after %d samples (expected ~1024)", reached);
    Check(reached > 1000 && reached < 1050, name);
    Check(c.EnvelopeState(0) == 2 && c.Attenuation(0) < 140, "D2R 0 holds at the sustain level");
    Fm(c, 0, 0x00, 0); // key off: RR 15 -> rate 60
    for (int i = 0; i < 3000; i++) {
        c.Render(b, 1);
    }
    Check(c.EnvelopeState(0) == 4, "key off releases to silence");
}

void SetupPcm(Ymf271 &c, int slot, uint32_t start, uint32_t end, uint32_t loop, bool bits12) {
    int nib = (slot / 4) << 4; // slot 4n has address nibble n in kPcmTab (0,1,2,4,5,6,8..)
    (void)nib;
    // (slot 0 only here)
    Util(c, 0x00, 3);
    Pcm(c, 0x00, start & 0xff);
    Pcm(c, 0x10, (start >> 8) & 0xff);
    Pcm(c, 0x20, (start >> 16) & 0x7f);
    Pcm(c, 0x30, end & 0xff);
    Pcm(c, 0x40, (end >> 8) & 0xff);
    Pcm(c, 0x50, (end >> 16) & 0x7f);
    Pcm(c, 0x60, loop & 0xff);
    Pcm(c, 0x70, (loop >> 8) & 0xff);
    Pcm(c, 0x80, (loop >> 16) & 0x7f);
    Pcm(c, 0x90, bits12 ? 4 : 0);
    Fm(c, 0, 0x30, 1);
    Fm(c, 0, 0x40, 0);
    Fm(c, 0, 0x50, 0xff);
    Fm(c, 0, 0x60, 0);
    Fm(c, 0, 0x70, 0);
    Fm(c, 0, 0x80, 0);
    Fm(c, 0, 0xa0, 0x00); // block 0, fnum 0: one sample per sample
    Fm(c, 0, 0x90, 0x00);
    Fm(c, 0, 0xb0, 7);
    Fm(c, 0, 0xc0, 15);
    Fm(c, 0, 0xd0, 0x00);
    Fm(c, 0, 0x00, 1);
}

void TestPcm() {
    std::vector<uint8_t> rom(64, 0);
    const int8_t samples[8] = {10, 20, 30, 40, 50, 60, 70, 80};
    for (int i = 0; i < 8; i++) {
        rom[16 + i] = static_cast<uint8_t>(samples[i]);
    }
    Ymf271 c;
    c.rom = rom.data();
    c.romSize = static_cast<uint32_t>(rom.size());
    c.Reset();
    SetupPcm(c, 0, 16, 8, 4, false); // 8 words, loop from word 4
    std::vector<int16_t> o(2 * 20);
    c.Render(o.data(), 20);
    // the sample times 16 (to 12 bits) times 4 (to 14), times the envelope's 2043/2048 at 0 dB
    bool ok = true;
    int expectIdx[20];
    for (int i = 0; i < 20; i++) {
        expectIdx[i] = i < 8 ? i : 4 + (i - 8) % 4;
    }
    for (int i = 0; i < 20; i++) {
        double e = samples[expectIdx[i]] * 64.0 * 2043 / 2048;
        if (std::fabs(o[2 * i] - e) > e * 0.002) {
            ok = false;
            printf("  sample %d: %d, expected %.1f\n", i, o[2 * i], e);
        }
    }
    Check(ok, "PCM plays 8-bit bytes in order, then loops words 4..7");
    Check((c.Read(0, false) & 0x08) != 0, "PCM end flag raised on reaching the end (status d3, slot 0)");
    Check((c.Read(0, false) & 0x08) == 0, "...and cleared by reading it");

    // 12-bit: words 0x123, 0x456 packed as 12 63 45; then 0xF00 (-256) and 0x0A1 as 3 bytes
    std::vector<uint8_t> rom12 = {0x12, 0x63, 0x45, 0xF0, 0x1A, 0x0A, 0, 0, 0, 0, 0, 0};
    Ymf271 d;
    d.rom = rom12.data();
    d.romSize = static_cast<uint32_t>(rom12.size());
    d.Reset();
    SetupPcm(d, 0, 0, 4, 0, true);
    int16_t s[8];
    d.Render(s, 4);
    // words: 0x123 = 291, 0x456 = 1110, 0xF00 -> bits: b0=F0,b1=1A,b2=0A: word2 = 0xF0<<4 | 0xA = 0xF0A (-246), word3
    // = 0x0A<<4 | 0x1 = 0xA1 (161)
    int exp12[4] = {0x123, 0x456, -246, 0xA1};
    bool ok12 = true;
    for (int i = 0; i < 4; i++) {
        double e = exp12[i] * 4.0 * 2043 / 2048;
        if (std::fabs(s[2 * i] - e) > std::fabs(e) * 0.002 + 1) {
            ok12 = false;
            printf("  12-bit word %d: %d, expected %.1f\n", i, s[2 * i], e);
        }
    }
    Check(ok12, "PCM unpacks 12-bit words (3 bytes to 2 words)");

    // the callback in place of the array, and the external write port
    Ymf271 e;
    uint32_t wroteAt = 0;
    uint8_t wrote = 0;
    e.readByte = [&](uint32_t a) { return static_cast<uint8_t>(a + 1); };
    e.writeByte = [&](uint32_t a, uint8_t v) {
        wroteAt = a;
        wrote = v;
    };
    e.Reset();
    Util(e, 0x14, 0x10);
    Util(e, 0x15, 0x02);
    Util(e, 0x16, 0x00); // write direction, address 0x0210
    Util(e, 0x17, 0x5A);
    Check(wroteAt == 0x211 && wrote == 0x5A, "external write port: address goes up, then the byte is written");
    Util(e, 0x14, 0x20);
    Util(e, 0x15, 0x00);
    Util(e, 0x16, 0x80); // read direction, address 0x20
    uint8_t r0 = e.Read(2), r1 = e.Read(2);
    Check(r0 == 0x21 && r1 == 0x22, "external read port reads through readByte, address going up");
}

void TestTimers() {
    Ymf271 c;
    bool line = false;
    c.irqHandler = [&](bool v) { line = v; };
    c.Reset();
    Util(c, 0x10, 250); // timer A = 250 << 2 | 0 = 1000: 24 samples
    Util(c, 0x11, 0);
    Util(c, 0x12, 250); // timer B: 16 * 6 = 96 samples
    Util(c, 0x13, 0x0f); // load both, interrupts on
    int16_t b[2];
    int a = -1, bb = -1;
    for (int i = 1; i <= 200; i++) {
        c.Render(b, 1);
        uint8_t st = c.Read(0, true);
        if (a < 0 && (st & 1)) {
            a = i;
        }
        if (bb < 0 && (st & 2)) {
            bb = i;
        }
    }
    char name[96];
    snprintf(name, sizeof name, "timer A flag after %d samples (expected 24), B after %d (expected 96)", a, bb);
    Check(a == 24 && bb == 96, name);
    Check(c.Irq() && line, "IRQ line up");
    Util(c, 0x13, 0x0f | 0x10 | 0x20); // clear both flags
    Check(!c.Irq() && !line && (c.Read(0, true) & 3) == 0, "flags clear, line down");
    // reloads on its own: A comes again 24 samples after the first (the 24th, 48th..)
    uint64_t next = c.SamplesToIrq();
    Check(next != ~0ull && next >= 1 && next <= 24, "SamplesToIrq points at the next timer");
}

void TestSerialize() {
    std::vector<uint8_t> rom(256);
    for (size_t i = 0; i < rom.size(); i++) {
        rom[i] = static_cast<uint8_t>(i * 37 + 11);
    }
    auto setup = [&](Ymf271 &c) {
        c.rom = rom.data();
        c.romSize = 256;
        c.Reset();
        // a 4-operator voice in group 1 (algorithm 1, feedback), with LFO, and PCM in slot 4
        Util(c, 0x10 - 0x10 + 0x01, 0); // sync of group 1: 4 operators
        for (int bank = 0; bank < 4; bank++) {
            Fm(c, bank, 0x31, 1 + bank);
            Fm(c, bank, 0x41, bank * 8);
            Fm(c, bank, 0x51, 0x1f | (bank << 5));
            Fm(c, bank, 0x61, 12);
            Fm(c, bank, 0x71, 3);
            Fm(c, bank, 0x81, 0x38);
            Fm(c, bank, 0x11, 0x90);
            Fm(c, bank, 0x21, 0x5b);
            Fm(c, bank, 0xb1, static_cast<uint8_t>(bank == 0 ? 0x30 : 0x20));
        }
        Fm(c, 0, 0xa1, 0x64);
        Fm(c, 0, 0x91, 0x40);
        Fm(c, 0, 0xc1, 1);
        Fm(c, 0, 0xd1, 0x00);
        Fm(c, 0, 0xe1, 0x00);
        Fm(c, 0, 0x01, 1);
        Pcm(c, 0x10, 0);
        Pcm(c, 0x40 + 0, 0);
        Pcm(c, 0x31, 0x40);
        Pcm(c, 0x61, 0x10);
        Pcm(c, 0x91, 0x0c);
        Fm(c, 0, 0x32, 1); // group 2 slot 0 independent? keep sync 0; PCM slot 4 is bank 1 group 0 (kPcmTab[1] = 4)
        Util(c, 0x13, 0x05);
        Util(c, 0x10, 200);
    };
    Ymf271 a;
    setup(a);
    int16_t tmp[2 * 777];
    a.Render(tmp, 777);
    std::vector<uint8_t> blob;
    Archive save(blob, true);
    a.Serialize(save);
    std::vector<int16_t> expect(2 * 1000);
    a.Render(expect.data(), 1000);
    Ymf271 b;
    b.rom = rom.data();
    b.romSize = 256;
    b.Reset();
    Archive load(blob, false);
    b.Serialize(load);
    std::vector<int16_t> got(2 * 1000);
    b.Render(got.data(), 1000);
    bool same = load.Ok() && expect == got;
    bool loud = false;
    for (int16_t v : expect) {
        loud = loud || v != 0;
    }
    Check(loud, "serialize test voice makes sound");
    Check(same, "Serialize mid-note round-trips: 1000 samples after load identical");
}

} // namespace

int main() {
    TestPitch();
    TestEnvelope();
    TestPcm();
    TestTimers();
    TestSerialize();
    printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures != 0;
}
