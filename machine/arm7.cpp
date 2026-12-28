// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The ARM7TDMI's interpreter: see arm7.h.
#include "arm7_core.h"

#include "../runtime/native_arm.h"

#include "../runtime/state.h"

namespace spelunk {

void Arm7::Reset() {
    std::memset(r, 0, sizeof r);
    std::memset(m_banked, 0, sizeof m_banked);
    std::memset(m_spsr, 0, sizeof m_spsr);
    m_n = m_z = m_c = m_v = false;
    m_irqOff = m_fiqOff = true;
    m_thumb = false;
    m_mode = kSupervisor;
    m_fiq = m_irq = false;
    m_next = 0;
    m_loopAt = ~0u;
}

// The registers of the mode left are put away and the new mode's taken out
void Arm7::SwitchMode(uint32_t mode) {
    const unsigned from = Bank(m_mode), to = Bank(mode);
    m_mode = mode;
    if (from == to) {
        return;
    }
    m_banked[from][5] = r[13];
    m_banked[from][6] = r[14];
    if (from == 1 || to == 1) {
        // (only FIQ has r8 to r12 of its own; every other mode's are the user's)
        const unsigned others = from == 1 ? 1 : 0, own = from == 1 ? 0 : 1;
        for (unsigned n = 0; n < 5; n++) {
            m_banked[others][n] = r[8 + n];
            r[8 + n] = m_banked[own][n];
        }
    }
    r[13] = m_banked[to][5];
    r[14] = m_banked[to][6];
}

void Arm7::SetCpsr(uint32_t value) {
    m_budget = 0; // (an interrupt may be let in: translated code leaves for its loop to look)
    SwitchMode(value & 0x1F);
    m_n = value >> 31;
    m_z = (value >> 30) & 1;
    m_c = (value >> 29) & 1;
    m_v = (value >> 28) & 1;
    m_irqOff = (value >> 7) & 1;
    m_fiqOff = (value >> 6) & 1;
    m_thumb = (value >> 5) & 1;
}

void Arm7::Exception(uint32_t mode, uint32_t vector, uint32_t returnAddress, bool fiqOff) {
    const uint32_t status = Cpsr();
    SwitchMode(mode);
    m_spsr[Bank(mode)] = status;
    r[14] = returnAddress;
    m_thumb = false;
    m_irqOff = true;
    m_fiqOff = fiqOff;
    m_next = vector;
    cycles += 3;
}

// An instruction that is none (or a coprocessor's, with no coprocessor to take it)
void Arm7::Undefined(uint32_t returnAddress) {
    Exception(kUndefined, 0x04, returnAddress, m_fiqOff);
}

uint32_t Arm7::Fetch32(uint32_t address) {
    for (const Code &c : code) {
        if (address - c.base < c.size) {
            uint32_t value;
            std::memcpy(&value, c.bytes + (address - c.base), 4);
            return value;
        }
    }
    return bus.ArmRead32(address);
}

uint32_t Arm7::Fetch16(uint32_t address) {
    for (const Code &c : code) {
        if (address - c.base < c.size) {
            uint16_t value;
            std::memcpy(&value, c.bytes + (address - c.base), 2);
            return value;
        }
    }
    return bus.ArmRead16(address);
}

// A branch backwards was taken (Run): the rounds of a loop that changes nothing counted, or this round remembered
void Arm7::Looped(uint64_t until) {
    const uint32_t status = Cpsr();
    if (m_next == m_loopAt && !touched && status == m_loopStatus && !std::memcmp(r, m_loopRegs, sizeof m_loopRegs) &&
        !std::memcmp(m_banked, m_loopBanked, sizeof m_banked) && !std::memcmp(m_spsr, m_loopSpsr, sizeof m_spsr)) {
        // (an interrupt line that is up is masked, or the loop would not have come round; it stays masked, the status
        // being the same each round)
        const uint64_t period = cycles - m_loopCycles, steppedIn = steps - m_loopSteps;
        if (skipWaits && period && cycles < until && until - cycles > period) {
            const uint64_t rounds = (until - cycles - 1) / period;
            cycles += rounds * period;
            steps += rounds * steppedIn;
            skipped += rounds * period;
        }
    } else {
        m_loopAt = m_next;
        m_loopStatus = status;
        std::memcpy(m_loopRegs, r, sizeof m_loopRegs);
        std::memcpy(m_loopBanked, m_banked, sizeof m_banked);
        std::memcpy(m_loopSpsr, m_spsr, sizeof m_spsr);
    }
    touched = false;
    m_loopCycles = cycles;
    m_loopSteps = steps;
}

bool Arm7::TakeInterrupt() {
    if (m_fiq && !m_fiqOff) {
        Exception(kFiq, 0x1C, m_next + 4, true);
        return true;
    }
    if (m_irq && !m_irqOff) {
        Exception(kIrq, 0x18, m_next + 4, m_fiqOff);
        return true;
    }
    return false;
}

void Arm7::Run(uint64_t until) {
    if (program) {
        program->Run(*this, until);
        return;
    }
    while (cycles < until) {
        const uint32_t at = m_next;
        Step();
        if (m_next <= at) {
            Looped(until);
        }
    }
}

void Arm7::RunThroughFiq(uint64_t limit) {
    if (program) {
        program->RunThroughFiq(*this, limit);
        return;
    }
    while (cycles < limit && (m_fiq || m_mode == kFiq)) {
        Step();
    }
}

void Arm7::Step() {
    if (TakeInterrupt()) {
        return;
    }
    steps++;
    const uint32_t at = m_next;
    if (m_thumb) {
        m_next = at + 2;
        r[15] = at + 4;
        ThumbOp(Fetch16(at));
        return;
    }
    m_next = at + 4;
    r[15] = at + 8;
    const uint32_t op = Fetch32(at);
    if ((op >> 28) != 14 && !Condition(op >> 28)) {
        cycles += 1;
        return;
    }
    Arm(op);
}

void Arm7::Serialize(Archive &ar) {
    ar.Mark(0x41524D37);
    ar.Pod(r);
    ar.Pod(m_next);
    ar.Pod(m_n);
    ar.Pod(m_z);
    ar.Pod(m_c);
    ar.Pod(m_v);
    ar.Pod(m_irqOff);
    ar.Pod(m_fiqOff);
    ar.Pod(m_thumb);
    ar.Pod(m_mode);
    ar.Pod(m_fiq);
    ar.Pod(m_irq);
    ar.Pod(m_banked);
    ar.Pod(m_spsr);
    ar.Pod(cycles);
    ar.Pod(steps);
    if (!ar.Saving()) {
        m_loopAt = ~0u; // (what Run remembers of the last loop is only a short cut: begun again)
    }
}

} // namespace spelunk
