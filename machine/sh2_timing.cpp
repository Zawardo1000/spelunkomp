// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The SH-2's timing (sh2_timing.h): what each instruction reads and loads, for the pipeline's stalls.
#include "sh2_timing.h"

namespace spelunk {

Sh2Timing::Op Sh2Timing::table[0x10000];

namespace {
constexpr int8_t kRn = -2, kRm = -3, kNone = -1;
struct Kind {
    uint16_t mask, match;
    int8_t reads[3]; // (the n field, the m field, or a number; 16: PR)
    uint8_t memory;
    int8_t loads;
    uint8_t shortBranch;
};
// (the instructions that touch no register or memory are not here)
constexpr Kind kKinds[] = {
    {0xF00F, 0x6003, {kRn, kRm, kNone}, 0, kNone, 0}, // MOV_R
    {0xF00F, 0x6000, {kRm, kNone, kNone}, 1, kRn, 0}, // MOVB_L
    {0xF00F, 0x6001, {kRm, kNone, kNone}, 1, kRn, 0}, // MOVW_L
    {0xF00F, 0x6002, {kRm, kNone, kNone}, 1, kRn, 0}, // MOVL_L
    {0xF00F, 0x000C, {kRm, 0, kNone}, 1, kRn, 0}, // MOVB_L0
    {0xF00F, 0x000D, {kRm, 0, kNone}, 1, kRn, 0}, // MOVW_L0
    {0xF00F, 0x000E, {kRm, 0, kNone}, 1, kRn, 0}, // MOVL_L0
    {0xFF00, 0x8400, {kRm, kNone, kNone}, 1, 0, 0}, // MOVB_L4
    {0xFF00, 0x8500, {kRm, kNone, kNone}, 1, 0, 0}, // MOVW_L4
    {0xF000, 0x5000, {kRm, kNone, kNone}, 1, kRn, 0}, // MOVL_L4
    {0xFF00, 0xC400, {kNone, kNone, kNone}, 1, 0, 0}, // MOVB_LG
    {0xFF00, 0xC500, {kNone, kNone, kNone}, 1, 0, 0}, // MOVW_LG
    {0xFF00, 0xC600, {kNone, kNone, kNone}, 1, 0, 0}, // MOVL_LG
    {0xF00F, 0x2004, {kRn, kRm, kNone}, 1, kNone, 0}, // MOVB_M
    {0xF00F, 0x2005, {kRn, kRm, kNone}, 1, kNone, 0}, // MOVW_M
    {0xF00F, 0x2006, {kRn, kRm, kNone}, 1, kNone, 0}, // MOVL_M
    {0xF00F, 0x6004, {kRm, kNone, kNone}, 1, kRn, 0}, // MOVB_P
    {0xF00F, 0x6005, {kRm, kNone, kNone}, 1, kRn, 0}, // MOVW_P
    {0xF00F, 0x6006, {kRm, kNone, kNone}, 1, kRn, 0}, // MOVL_P
    {0xF00F, 0x2000, {kRn, kRm, kNone}, 1, kNone, 0}, // MOVB_S
    {0xF00F, 0x2001, {kRn, kRm, kNone}, 1, kNone, 0}, // MOVW_S
    {0xF00F, 0x2002, {kRn, kRm, kNone}, 1, kNone, 0}, // MOVL_S
    {0xF00F, 0x0004, {kRn, kRm, 0}, 1, kNone, 0}, // MOVB_S0
    {0xF00F, 0x0005, {kRn, kRm, 0}, 1, kNone, 0}, // MOVW_S0
    {0xF00F, 0x0006, {kRn, kRm, 0}, 1, kNone, 0}, // MOVL_S0
    {0xFF00, 0x8000, {kRn, kRm, kNone}, 1, kNone, 0}, // MOVB_S4
    {0xFF00, 0x8100, {0, kRm, kNone}, 1, kNone, 0}, // MOVW_S4
    {0xF000, 0x1000, {kRn, kRm, kNone}, 1, kNone, 0}, // MOVL_S4
    {0xFF00, 0xC000, {kRn, kNone, kNone}, 1, kNone, 0}, // MOVB_SG
    {0xFF00, 0xC100, {0, kNone, kNone}, 1, kNone, 0}, // MOVW_SG
    {0xFF00, 0xC200, {0, kNone, kNone}, 1, kNone, 0}, // MOVL_SG
    {0xF000, 0xE000, {kRn, kNone, kNone}, 0, kNone, 0}, // MOV_I
    {0xF000, 0x9000, {kNone, kNone, kNone}, 1, kRn, 0}, // MOVW_I
    {0xF000, 0xD000, {kNone, kNone, kNone}, 1, kRn, 0}, // MOVL_I
    {0xFF00, 0xC700, {0, kNone, kNone}, 0, kNone, 0}, // MOVA
    {0xF0FF, 0x0029, {kRn, kNone, kNone}, 0, kNone, 0}, // MOVT
    {0xF00F, 0x600C, {kRn, kRm, kNone}, 0, kNone, 0}, // EXTUB
    {0xF00F, 0x600D, {kRn, kRm, kNone}, 0, kNone, 0}, // EXTUW
    {0xF00F, 0x600E, {kRn, kRm, kNone}, 0, kNone, 0}, // EXTSB
    {0xF00F, 0x600F, {kRn, kRm, kNone}, 0, kNone, 0}, // EXTSW
    {0xF00F, 0x6008, {kRn, kRm, kNone}, 0, kNone, 0}, // SWAPB
    {0xF00F, 0x6009, {kRn, kRm, kNone}, 0, kNone, 0}, // SWAPW
    {0xF00F, 0x200D, {kRn, kRm, kNone}, 0, kNone, 0}, // XTRCT
    {0xF0FF, 0x401E, {kRn, kNone, kNone}, 0, kNone, 0}, // LDC_GBR_R
    {0xF0FF, 0x400E, {kRn, kNone, kNone}, 0, kNone, 0}, // LDC_SR_R
    {0xF0FF, 0x402E, {kRn, kNone, kNone}, 0, kNone, 0}, // LDC_VBR_R
    {0xF0FF, 0x400A, {kRn, kNone, kNone}, 1, kNone, 0}, // LDS_MACH_R
    {0xF0FF, 0x401A, {kRn, kNone, kNone}, 1, kNone, 0}, // LDS_MACL_R
    {0xF0FF, 0x402A, {kRn, 16, kNone}, 0, kNone, 0}, // LDS_PR_R
    {0xF0FF, 0x0012, {kRn, kNone, kNone}, 0, kNone, 0}, // STC_GBR_R
    {0xF0FF, 0x0002, {kRn, kNone, kNone}, 0, kNone, 0}, // STC_SR_R
    {0xF0FF, 0x0022, {kRn, kNone, kNone}, 0, kNone, 0}, // STC_VBR_R
    {0xF0FF, 0x000A, {kNone, kNone, kNone}, 1, kRn, 0}, // STS_MACH_R
    {0xF0FF, 0x001A, {kNone, kNone, kNone}, 1, kRn, 0}, // STS_MACL_R
    {0xF0FF, 0x002A, {kRn, 16, kNone}, 0, kNone, 0}, // STS_PR_R
    {0xF0FF, 0x4017, {kRn, kNone, kNone}, 0, kNone, 0}, // LDC_GBR_M
    {0xF0FF, 0x4007, {kRn, kNone, kNone}, 0, kNone, 0}, // LDC_SR_M
    {0xF0FF, 0x4027, {kRn, kNone, kNone}, 0, kNone, 0}, // LDC_VBR_M
    {0xF0FF, 0x4006, {kRn, kNone, kNone}, 1, kNone, 0}, // LDS_MACH_M
    {0xF0FF, 0x4016, {kRn, kNone, kNone}, 1, kNone, 0}, // LDS_MACL_M
    {0xF0FF, 0x4026, {kRn, kNone, kNone}, 1, 16, 0}, // LDS_PR_M
    {0xF0FF, 0x4013, {kRn, kNone, kNone}, 0, kNone, 0}, // STC_GBR_M
    {0xF0FF, 0x4003, {kRn, kNone, kNone}, 0, kNone, 0}, // STC_SR_M
    {0xF0FF, 0x4023, {kRn, kNone, kNone}, 0, kNone, 0}, // STC_VBR_M
    {0xF0FF, 0x4002, {kRn, kNone, kNone}, 1, kNone, 0}, // STS_MACH_M
    {0xF0FF, 0x4012, {kRn, kNone, kNone}, 1, kNone, 0}, // STS_MACL_M
    {0xF0FF, 0x4022, {kRn, 16, kNone}, 1, kNone, 0}, // STS_PR_M
    {0xF00F, 0x300C, {kRn, kRm, kNone}, 0, kNone, 0}, // ADD
    {0xF000, 0x7000, {kRn, kNone, kNone}, 0, kNone, 0}, // ADD_I
    {0xF00F, 0x300E, {kRn, kRm, kNone}, 0, kNone, 0}, // ADDC
    {0xF00F, 0x300F, {kRn, kRm, kNone}, 0, kNone, 0}, // ADDV
    {0xF00F, 0x2009, {kRn, kRm, kNone}, 0, kNone, 0}, // AND_R
    {0xFF00, 0xC900, {0, kNone, kNone}, 0, kNone, 0}, // AND_I
    {0xFF00, 0xCD00, {0, kNone, kNone}, 1, kNone, 0}, // AND_M
    {0xF00F, 0x600B, {kRn, kRm, kNone}, 0, kNone, 0}, // NEG
    {0xF00F, 0x600A, {kRn, kRm, kNone}, 0, kNone, 0}, // NEGC
    {0xF00F, 0x6007, {kRn, kRm, kNone}, 0, kNone, 0}, // NOT
    {0xF00F, 0x200B, {kRn, kRm, kNone}, 0, kNone, 0}, // OR_R
    {0xFF00, 0xCB00, {0, kNone, kNone}, 0, kNone, 0}, // OR_I
    {0xFF00, 0xCF00, {0, kNone, kNone}, 1, kNone, 0}, // OR_M
    {0xF0FF, 0x4024, {kRn, kNone, kNone}, 0, kNone, 0}, // ROTCL
    {0xF0FF, 0x4025, {kRn, kNone, kNone}, 0, kNone, 0}, // ROTCR
    {0xF0FF, 0x4004, {kRn, kNone, kNone}, 0, kNone, 0}, // ROTL
    {0xF0FF, 0x4005, {kRn, kNone, kNone}, 0, kNone, 0}, // ROTR
    {0xF0FF, 0x4020, {kRn, kNone, kNone}, 0, kNone, 0}, // SHAL
    {0xF0FF, 0x4021, {kRn, kNone, kNone}, 0, kNone, 0}, // SHAR
    {0xF0FF, 0x4000, {kRn, kNone, kNone}, 0, kNone, 0}, // SHLL
    {0xF0FF, 0x4008, {kRn, kNone, kNone}, 0, kNone, 0}, // SHLL2
    {0xF0FF, 0x4018, {kRn, kNone, kNone}, 0, kNone, 0}, // SHLL8
    {0xF0FF, 0x4028, {kRn, kNone, kNone}, 0, kNone, 0}, // SHLL16
    {0xF0FF, 0x4001, {kRn, kNone, kNone}, 0, kNone, 0}, // SHLR
    {0xF0FF, 0x4009, {kRn, kNone, kNone}, 0, kNone, 0}, // SHLR2
    {0xF0FF, 0x4019, {kRn, kNone, kNone}, 0, kNone, 0}, // SHLR8
    {0xF0FF, 0x4029, {kRn, kNone, kNone}, 0, kNone, 0}, // SHLR16
    {0xF00F, 0x3008, {kRn, kRm, kNone}, 0, kNone, 0}, // SUB
    {0xF00F, 0x300A, {kRn, kRm, kNone}, 0, kNone, 0}, // SUBC
    {0xF00F, 0x300B, {kRn, kRm, kNone}, 0, kNone, 0}, // SUBV
    {0xF00F, 0x200A, {kRn, kRm, kNone}, 0, kNone, 0}, // XOR_R
    {0xFF00, 0xCA00, {0, kNone, kNone}, 0, kNone, 0}, // XOR_I
    {0xFF00, 0xCE00, {0, kNone, kNone}, 1, kNone, 0}, // XOR_M
    {0xF0FF, 0x4010, {kRn, kNone, kNone}, 0, kNone, 0}, // DT
    {0xFFFF, 0x0028, {kNone, kNone, kNone}, 1, kNone, 0}, // CLRMAC
    {0xF00F, 0x400F, {kRn, kNone, kNone}, 1, kNone, 0}, // MACW
    {0xF00F, 0x000F, {kRn, kNone, kNone}, 1, kNone, 0}, // MACL
    {0xF00F, 0x0007, {kRm, kNone, kNone}, 1, kNone, 0}, // MUL
    {0xF00F, 0x200F, {kRn, kRm, kNone}, 1, kNone, 0}, // MULS
    {0xF00F, 0x200E, {kRn, kRm, kNone}, 1, kNone, 0}, // MULU
    {0xF00F, 0x300D, {kRm, kNone, kNone}, 1, kNone, 0}, // DMULS
    {0xF00F, 0x3005, {kRm, kNone, kNone}, 1, kNone, 0}, // DMULU
    {0xF00F, 0x2007, {kRn, kRm, kNone}, 0, kNone, 0}, // DIV0S
    {0xF00F, 0x3004, {kRn, kRm, kNone}, 0, kNone, 0}, // DIV1
    {0xFF00, 0x8800, {0, kNone, kNone}, 0, kNone, 0}, // CMP_EQ_I
    {0xF00F, 0x3000, {kRn, kRm, kNone}, 0, kNone, 0}, // CMP_EQ_R
    {0xF00F, 0x3003, {kRn, kRm, kNone}, 0, kNone, 0}, // CMP_GE
    {0xF00F, 0x3007, {kRn, kRm, kNone}, 0, kNone, 0}, // CMP_GT
    {0xF00F, 0x3006, {kRn, kRm, kNone}, 0, kNone, 0}, // CMP_HI
    {0xF00F, 0x3002, {kRn, kRm, kNone}, 0, kNone, 0}, // CMP_HS
    {0xF0FF, 0x4015, {kRn, kNone, kNone}, 0, kNone, 0}, // CMP_PL
    {0xF0FF, 0x4011, {kRn, kNone, kNone}, 0, kNone, 0}, // CMP_PZ
    {0xF00F, 0x200C, {kRn, kRm, kNone}, 0, kNone, 0}, // CMP_STR
    {0xF0FF, 0x401B, {kRn, kNone, kNone}, 0, kNone, 0}, // TAS
    {0xF00F, 0x2008, {kRn, kRm, kNone}, 0, kNone, 0}, // TST_R
    {0xFF00, 0xC800, {0, kNone, kNone}, 0, kNone, 0}, // TST_I
    {0xFF00, 0xCC00, {0, kNone, kNone}, 0, kNone, 0}, // TST_M
    {0xF000, 0xA000, {kNone, kNone, kNone}, 0, kNone, 1}, // BRA
    {0xF0FF, 0x0023, {kRn, kNone, kNone}, 0, kNone, 0}, // BRAF
    {0xF000, 0xB000, {16, kNone, kNone}, 0, kNone, 1}, // BSR
    {0xF0FF, 0x0003, {kRn, 16, kNone}, 0, kNone, 0}, // BSRF
    {0xF0FF, 0x402B, {kRn, kNone, kNone}, 0, kNone, 0}, // JMP
    {0xF0FF, 0x400B, {kRn, 16, kNone}, 0, kNone, 0}, // JSR
    {0xFFFF, 0x002B, {15, kNone, kNone}, 0, kNone, 0}, // RTE
    {0xFFFF, 0x000B, {16, kNone, kNone}, 0, kNone, 0}, // RTS
};
} // namespace

void Sh2Timing::MakeTable(const uint8_t *cycles) {
    for (uint32_t op = 0; op < 0x10000; op++) {
        Op &o = table[op];
        o = Op{};
        o.cycles = cycles[op];
        const auto reg = [op](int8_t r) { return r == kRn ? static_cast<int>((op >> 8) & 15) : r == kRm ? static_cast<int>((op >> 4) & 15) : r; };
        for (const Kind &k : kKinds) {
            if ((op & k.mask) != k.match) {
                continue;
            }
            for (const int8_t r : k.reads) {
                if (r != kNone) {
                    o.reads |= 1u << reg(r);
                }
            }
            o.memory = k.memory != 0;
            o.shortBranch = k.shortBranch != 0;
            o.loads = static_cast<int8_t>(reg(k.loads));
            break;
        }
    }
}

} // namespace spelunk
