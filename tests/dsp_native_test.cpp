// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The ST010's translated code against its interpreter, with no game: tests/dsp_native_test.sh makes a program of made-up
// instructions and translates it; from each place both are run from made-up registers and RAM. All of the chip must be the same.
//   dsp-native-test PROGRAM
#include "../runtime/native_dsp.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <vector>

using namespace spelunk;

int main(int argc, char **argv) {
    if (argc < 2) {
        return 2;
    }
    std::ifstream in(argv[1], std::ios::binary);
    const std::vector<uint8_t> program((std::istreambuf_iterator<char>(in)), {});
    uint32_t random = 96050;
    auto roll = [&]() {
        random ^= random << 13;
        random ^= random >> 17;
        random ^= random << 5;
        return random;
    };
    std::vector<uint8_t> data(0x1000);
    for (uint8_t &d : data) {
        d = static_cast<uint8_t>(roll() >> 8);
    }
    auto a = std::make_unique<necdsp_core>(program.data(), data.data()), b = std::make_unique<necdsp_core>(program.data(), data.data());
    DspProgram code[2];
    code[0].Attach(program.data(), program.size());
    code[1].Attach(program.data(), program.size());
    code[0].mode = DspProgram::Mode::Interpreter;
    if (!code[1].Has()) {
        fprintf(stderr, "dsp_native: the translated code is not this program's\n");
        return 1;
    }
    uint64_t runs = 0;
    int failures = 0;
    for (uint32_t pc = 0; pc < 0x4000 && failures < 20; pc++) {
        for (int round = 0; round < 24; round++) {
            necdsp_core::Regs regs;
            memset(&regs, 0, sizeof regs);
            auto word = [&]() { return static_cast<uint16_t>(round % 3 == 0 ? (roll() & 3) * 0x5555 + (roll() & 1) : roll() >> 7); };
            regs.pc = static_cast<uint16_t>(pc);
            for (uint16_t &s : regs.stack) {
                s = roll() >> 9 & 0x3FFF;
            }
            regs.rp = word(), regs.dp = word() & 0x7FF, regs.sp = roll() >> 5 & 15;
            regs.k = static_cast<int16_t>(word()), regs.l = static_cast<int16_t>(word());
            const int32_t product = static_cast<int32_t>(regs.k) * regs.l;
            regs.m = static_cast<int16_t>(product >> 15), regs.n = static_cast<int16_t>(product * 2u);
            regs.a = static_cast<int16_t>(word()), regs.b = static_cast<int16_t>(word());
            regs.flaga = roll() >> 4 & 63, regs.flagb = roll() >> 4 & 63;
            regs.tr = word(), regs.trb = word(), regs.sr = word(), regs.dr = word(), regs.si = word(), regs.so = word() & 0x3FFF, regs.idb = word();
            regs.siack = roll() >> 6 & 1, regs.soack = roll() >> 6 & 1;
            for (int n = 0; n < 2048; n += 1 + (roll() & 7)) { // (some of the RAM anew)
                a->dataRAM[n] = b->dataRAM[n] = word();
            }
            const int length = round & 1 ? 1 + static_cast<int>(roll() % 12) : 1;
            int which = 0;
            for (necdsp_core *d : {a.get(), b.get()}) {
                memcpy(&d->regs, &regs, sizeof regs);
                d->m_icount = 0;
                code[which++].Run(*d, length);
            }
            runs++;
            if (memcmp(&a->regs, &b->regs, sizeof regs) || memcmp(a->dataRAM, b->dataRAM, sizeof a->dataRAM) || a->m_icount != b->m_icount) {
                fprintf(stderr, "dsp_native: %04X (%02X%02X%02X), round %d, %d long: pc %04X %04X, a %04hX %04hX, b %04hX %04hX, flags %02X%02X %02X%02X, count %d %d\n", pc, program[4 * pc],
                        program[4 * pc + 1], program[4 * pc + 2], round, length, a->regs.pc, b->regs.pc, a->regs.a, b->regs.a, a->regs.b, b->regs.b,
                        static_cast<unsigned>(a->regs.flaga), static_cast<unsigned>(a->regs.flagb), static_cast<unsigned>(b->regs.flaga), static_cast<unsigned>(b->regs.flagb),
                        a->m_icount, b->m_icount);
                memcpy(a->dataRAM, b->dataRAM, sizeof a->dataRAM);
                failures++;
                break;
            }
        }
    }
    printf("dsp_native: %llu runs, %llu of %llu instructions interpreted beside the translated code: %s\n", static_cast<unsigned long long>(runs),
           static_cast<unsigned long long>(code[1].interpreted), static_cast<unsigned long long>(code[1].instructions), failures || !runs ? "FAILED" : "ok");
    return failures != 0 || !runs;
}
