// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp; the chips' event loop is cps2recomp's CPS-1 sound board's.
// The ports, the clocks, the latches and the mix are as MAME's cave.cpp has them (BSD-3-Clause, Luca Elia); the FM
// chips are ymfm's (BSD-3-Clause, Aaron Giles).
#include "cave_z80.h"

#include "inputs.h"
#include "toaplan_v25.h"
#include "../runtime/native_z80.h"
#include "../runtime/state.h"
#include "../third_party/ymfm_opm.h"
#include "../third_party/ymfm_opn.h"

#include <algorithm>
#include <cstdlib>
#include <limits>

namespace spelunk {

namespace {
    constexpr uint64_t kNever = std::numeric_limits<uint64_t>::max();
    // Mazinger Z and Air Gallet: 500 Z80 cycles per OKI sample (1.056 MHz / 132 @ 4 MHz; 2.112 MHz / 132 @ 8 MHz).
    // Hotdog Storm: 264 Z80 cycles per OKI sample (2 MHz / 132 @ 4 MHz).
    constexpr uint64_t kOkiCycles = 500;
    constexpr uint64_t kOkiCyclesHotdogst = 264; // (Battle Garegga's too)
    // The longest the Z80 runs before the chips are looked at (a timer it has just started is seen run out no later)
    constexpr uint64_t kSlice = 256;
} // namespace

struct CaveZ80::Chips : public ymfm::ymfm_interface {
    std::unique_ptr<ymfm::ym2203> opn; // (Mazinger Z)
    std::unique_ptr<ymfm::ym2151> opm; // (Air Gallet)
    uint64_t hz = 4000000;
    // The chips' time is counted in `fine` parts of the Z80's cycle (1, but 27 on Sorcer Striker's board: its FM chip's
    // 3.375 MHz is 27 / 32 of the Z80's 4 MHz)
    uint64_t fine = 1;
    uint64_t ymScale = 1;   // the parts in one of the FM chip's clocks
    uint64_t ymCycles = 24; // the parts from one of the FM chip's samples to the next
    uint64_t okiStep = kOkiCycles; // the parts from one of the first OKI's samples to the next
    uint64_t oki2Step = kOkiCycles; // the second's: the same, but on Batrider's board (`Second`)

    // What is kept in a save state
    struct Times {
        uint64_t now = 0; // the time the FM chip's timers and its busy flag are counted from (a port access, RunTo)
        uint64_t timerAt[2] = {kNever, kNever};
        uint64_t busyUntil = 0;
        uint64_t ymAt = 0;               // the FM chip's next sample
        uint64_t okiAt = 0, okiLast = 0; // the OKIs' next sample, and when they made their last
        uint64_t outCount = 0, outAt = 0; // the output's samples made, and the next
        int64_t fmSum = 0, ssgSum = 0;   // the FM chip's samples since the last output (its FM part, its three SSG voices)
        int32_t ymCount = 0;
        int32_t fmLast = 0, ssgLast = 0;
        int32_t okiPrev[2] = {}, okiCur[2] = {}; // each OKI's last two samples
        bool irq = false;
        uint8_t pad[7] = {};
    } t;
    // The second OKI's next sample and its last. In a save state on Batrider's board only: on the others the two chips
    // keep the same time, `t`'s
    struct Second {
        uint64_t at = kNever, last = 0;
    } second;

    // --- ymfm_interface ---
    void ymfm_set_timer(uint32_t tnum, int32_t duration) override {
        t.timerAt[tnum] = duration < 0 ? kNever : t.now + static_cast<uint64_t>(duration) * ymScale;
    }
    void ymfm_set_busy_end(uint32_t clocks) override {
        t.busyUntil = t.now + clocks * ymScale;
    }
    bool ymfm_is_busy() override {
        return t.now < t.busyUntil;
    }
    void ymfm_update_irq(bool asserted) override {
        t.irq = asserted;
    }

    uint64_t OutAt() const {
        return (t.outCount + 1) * hz * fine / sampleRate;
    }
    uint64_t NextTimer() const {
        return std::min(t.timerAt[0], t.timerAt[1]);
    }
    void Run(OkiPair &oki, uint64_t now, CaveZ80::Kind kind, bool held, std::vector<int16_t> &out);
    int32_t fmPeak = 0, okiPeak = 0; // (for the tools)
};

// The chips: everything due up to the Z80's time now (timers run out, samples made)
void CaveZ80::Chips::Run(OkiPair &oki, uint64_t now, CaveZ80::Kind kind, bool held, std::vector<int16_t> &out) {
    const bool hasOpn = kind == CaveZ80::Kind::Mazinger || kind == CaveZ80::Kind::Hotdogst;
    const bool apart = kind == CaveZ80::Kind::Batrider; // (its second OKI makes samples at a rate of its own)
    const int okis = kind == CaveZ80::Kind::AirGallet ? 2 : 1;
    for (;;) {
        const uint64_t at = std::min({t.timerAt[0], t.timerAt[1], t.ymAt, t.okiAt, second.at, t.outAt});
        if (at > now) {
            break;
        }
        if (t.timerAt[0] == at || t.timerAt[1] == at) {
            // (the chip restarts the timer: it counts from here, so its period stays exact)
            const uint32_t which = t.timerAt[0] == at ? 0 : 1;
            t.now = at;
            t.timerAt[which] = kNever;
            m_engine->engine_timer_expired(which);
        } else if (t.ymAt == at) {
            if (!held) {
                if (hasOpn) {
                    ymfm::ym2203::output_data sample;
                    opn->generate(&sample);
                    t.fmLast = sample.data[0];
                    t.ssgLast = sample.data[1] + sample.data[2] + sample.data[3];
                } else {
                    ymfm::ym2151::output_data sample;
                    opm->generate(&sample);
                    t.fmLast = sample.data[0] + sample.data[1];
                }
                t.fmSum += t.fmLast;
                t.ssgSum += t.ssgLast;
                t.ymCount++;
            }
            t.ymAt += ymCycles;
        } else if (t.okiAt == at) {
            // (the OKIs run on while held too: the Z80 reads which of their voices are playing)
            for (int which = 0; which < okis; which++) {
                t.okiPrev[which] = t.okiCur[which];
                t.okiCur[which] = oki.Step(which);
            }
            t.okiLast = at;
            t.okiAt += okiStep;
        } else if (second.at == at) {
            t.okiPrev[1] = t.okiCur[1];
            t.okiCur[1] = oki.Step(1);
            second.last = at;
            second.at += oki2Step;
        } else {
            // The output: the FM chip's samples since the last averaged; a line drawn between the OKIs' last two
            // (so they are a sample late)
            if (!held) {
                const int32_t fm = t.ymCount ? static_cast<int32_t>(t.fmSum / t.ymCount) : t.fmLast;
                const int32_t ssg = t.ymCount ? static_cast<int32_t>(t.ssgSum / t.ymCount) : t.ssgLast;
                int32_t okis = 0;
                for (int which = 0; which < 2; which++) {
                    const uint64_t last = which && apart ? second.last : t.okiLast, next = which && apart ? second.at : t.okiAt;
                    const int64_t span = static_cast<int64_t>(next - last), into = static_cast<int64_t>(at - last);
                    okis += t.okiPrev[which] + static_cast<int32_t>((t.okiCur[which] - t.okiPrev[which]) * into / span);
                }
                // The mix (MAME's shares; an OKI's 12 bits are 16 times as much in 16). Mazinger Z: FM 0.6, SSG 0.2,
                // OKI 2.0. Hotdog Storm: FM 0.8, SSG 0.2, OKI 1.0. Air Gallet: YM2151 0.3 each, OKIs 1.0 each. Battle
                // Garegga: YM2151 0.3, OKI 0.6. Sorcer Striker: the FPGA core's shares, the YM2151 a quarter of the
                // OKI (0.15, 0.6). Armed Police Batrider: MAME's shares, YM2151 0.25 and each OKI 0.5 (12-bit OKI -> x16).
                // Batsugun: MAME's shares, the YM2151 and the OKI 0.5 each. V-Five: its YM2151 alone, 0.5
                const int32_t mix = kind == CaveZ80::Kind::Mazinger   ? (fm * 6 + ssg * 2 + okis * 320) / 10
                                    : kind == CaveZ80::Kind::Vfive    ? fm * 5 / 10
                                    : kind == CaveZ80::Kind::Batsugun || kind == CaveZ80::Kind::Truxton2 || kind == CaveZ80::Kind::Fixeight || kind == CaveZ80::Kind::Dogyuun ? (fm * 5 + okis * 80) / 10
                                    : kind == CaveZ80::Kind::Batrider ? (fm * 25 + okis * 800) / 100
                                    : kind == CaveZ80::Kind::Hotdogst ? (fm * 8 + ssg * 2 + okis * 160) / 10
                                    : kind == CaveZ80::Kind::Garegga  ? (fm * 3 + okis * 96) / 10
                                    : kind == CaveZ80::Kind::Mahoudai ? (fm * 15 + okis * 960) / 100
                                                                      : (fm * 3 + okis * 160) / 10;
                out.push_back(static_cast<int16_t>(std::clamp(mix, -32768, 32767)));
                fmPeak = std::max({fmPeak, std::abs(fm), std::abs(ssg)});
                okiPeak = std::max(okiPeak, std::abs(okis));
            }
            t.fmSum = t.ssgSum = 0;
            t.ymCount = 0;
            t.outCount++;
            t.outAt = OutAt();
        }
    }
}

CaveZ80::CaveZ80()
    : z80(*this)
    , m(std::make_unique<Chips>())
    , m_ram(0x2000, 0) {}

CaveZ80::~CaveZ80() = default;

void CaveZ80::Reset(Kind kind, uint64_t cpuCycles) {
    m_kind = kind;
    m->opn.reset();
    m->opm.reset();
    m->hz = Hz();
    // (Batrider's: the Z80 at 16/3 MHz, the YM2151 at 4: thirds of a Z80 cycle, four to the chip's clock)
    // (Batsugun's: the V25 at 16 MHz, the YM2151 at 3.375: 27ths of a V25 cycle, 128 to the chip's clock; V-Five's
    // V25 at 10 MHz, 80)
    m->fine = kind == Kind::Mahoudai || IsV25(kind) || IsDirect(kind) ? 27 : kind == Kind::Batrider ? 3 : 1;
    if (kind == Kind::Mazinger || kind == Kind::Hotdogst) {
        // (the least of ymfm's output rates: a 24th of the clock, three to an FM sample at the chip's own divider)
        m->opn = std::make_unique<ymfm::ym2203>(*m);
        m->opn->set_fidelity(ymfm::OPN_FIDELITY_MIN);
        m->opn->reset();
        m->ymScale = 1;
        m->ymCycles = 24;
    } else {
        // (the YM2151 at 4 MHz: Air Gallet's Z80 at twice that, Battle Garegga's at the same; Sorcer Striker's at
        // 3.375 MHz, 32 parts of the Z80's 27)
        const uint64_t scale = kind == Kind::Garegga    ? 1
                               : kind == Kind::Mahoudai ? 32
                               : kind == Kind::Batrider ? 4
                               : IsV25(kind) ? 27 * V25Hz(kind) / 3375000
                               : IsDirect(kind) ? 128
                                                        : 2;
        m->opm = std::make_unique<ymfm::ym2151>(*m);
        m->opm->reset();
        m->ymScale = scale;
        m->ymCycles = 64 * scale;
    }
    // (an OKI makes a sample every 132 of its clocks with its pin 7 high, every 165 with it low)
    // (the OKI: 1.056 MHz or 2.112 MHz to the Z80's 4 or 8, 2 MHz to 4, and Sorcer Striker's 1 MHz: 528 cycles)
    // Batrider's 3.2 MHz: 220 of its Z80's cycles, and 275 for its second, whose pin 7 is low: 165 clocks to a sample)
    m->okiStep = (kind == Kind::Hotdogst || kind == Kind::Garegga ? kOkiCyclesHotdogst
                  : kind == Kind::Mahoudai                       ? 528
                  : kind == Kind::Batrider                       ? 220
                  : kind == Kind::Fixeight                       ? 132 * 16                    // (FixEight's OKI at 1 MHz, pin 7 high)
                  : kind == Kind::Dogyuun                        ? 132 * 12                    // (Dogyuun's OKI at 25/24 MHz, pin 7 high)
                  : IsV25(kind)                                  ? 165 * V25Hz(kind) / 4000000 // (Batsugun's OKI at 4 MHz, pin 7 low)
                  : IsDirect(kind)                               ? 165 * 4                     // (Truxton II's OKI at 4 MHz, pin 7 low, at 16 MHz 68000)
                                                                 : kOkiCycles) *
                 m->fine;
    m->oki2Step = kind == Kind::Batrider ? 275 * m->fine : m->okiStep;
    const uint64_t z80Now = cpuCycles / CpuCyclesPerCycle();
    const uint64_t now = z80Now * m->fine;
    m->t = Chips::Times{};
    m->t.now = now;
    m->t.ymAt = now + m->ymCycles;
    m->t.okiLast = now;
    m->t.okiAt = now + m->okiStep;
    m->second = Chips::Second{};
    if (kind == Kind::Batrider) {
        m->second.last = now;
        m->second.at = now + m->oki2Step;
    }
    m->t.outCount = z80Now * sampleRate / m->hz;
    m->t.outAt = m->OutAt();
    // (Battle Garegga's OKI is paged as an NMK112 pages it, its phrase table a quarter with each bank; Sorcer
    // Striker's sees its 256 KB whole: four 64 KB banks in order)
    // Batrider's two each have the table paged)
    oki.halves = kind != Kind::Garegga && kind != Kind::Mahoudai && kind != Kind::Batrider && !IsV25(kind) && !IsDirect(kind);
    oki.pagedTable[0] = kind == Kind::Garegga || kind == Kind::Batrider;
    oki.pagedTable[1] = kind != Kind::Garegga && kind != Kind::Mahoudai && !IsV25(kind) && !IsDirect(kind);
    oki.Reset();
    if (kind == Kind::Mahoudai || IsV25(kind) || IsDirect(kind)) {
        for (int bank = 0; bank < 4; bank++) {
            oki.SetBank(bank, bank);
        }
    }
    m_ram.assign(IsV25(kind) ? 0x8000 : kind == Kind::Bakraid ? 0x4000 : 0x2000, 0);
    // (Batsugun's: the V25, held in reset until the 68000 lets it go)
    m_v25.reset();
    m_v25Held = true;
    if (IsV25(kind)) {
        m_v25 = std::make_unique<V25>(m_v25Bus);
        // (V-Five's, Dogyuun's and FixEight's V25s have their opcodes scrambled: Toaplan's tables, machine/toaplan_v25.h)
        m_v25->SetDecryption(kind == Kind::Vfive || kind == Kind::Dogyuun ? toaplan_v25::kNitro
                             : kind == Kind::Fixeight                     ? toaplan_v25::kTs001Turbo
                                                                          : nullptr);
        m_v25->Reset();
        m_v25->clocks = z80Now;
        v25Code.Attach(*m_v25, m_ram.data(), m_ram.size());
    }
    m_latches = Latches{};
    m_acks = 3;
    m_holding = false;
    m_holdingOn = 0;
    m_nextTick = z80Now + kBakraidTick;
    if (kind == Kind::Bakraid) {
        ymz.Reset();
    }
    // (the FPGA core starts the Z80's bank register at 2: its 8000 to BFFF is the program's own 8000 to BFFF)
    m_latches.bank = kind == Kind::Mahoudai || kind == Kind::Batrider ? 2 : 0;
    m_soundIrq = false;
    m_soundIrqAt = 0;
    z80.Reset();
    z80.cycles = z80Now;
    z80.SetInterruptLine(false);
    if (kind == Kind::Bakraid) {
        z80.RaiseInterrupt();
        z80.ClearInterrupt(); // (its interrupt an edge, held until taken)
    }
    if (!IsV25(kind) && !IsDirect(kind)) {
        std::vector<uint8_t> image;
        Image(image);
        Z80CodeLooked(z80, image.data());
    }
    if (!cpuCycles) {
        out.clear();
        commands = answers = fmWrites = okiWrites = 0;
    }
}

void CaveZ80::Image(std::vector<uint8_t> &image) {
    if (IsV25(m_kind)) {
        image = m_ram; // (Batsugun's: the V25's RAM, shared with the 68000, its 32 KB)
        return;
    }
    image.resize(0x10000);
    for (unsigned a = 0; a < 0x10000; a++) {
        // (Battle Garegga's chips are in its memory: not read for a picture of it)
        image[a] = (Raizing() || m_kind == Kind::Batrider) && a >= 0xE000 ? 0xFF : Read(static_cast<uint16_t>(a));
    }
}

// Where an address is in the RAM (-1: not RAM). Mazinger Z's is 2 KB at C000 and 2 KB at F800; Air Gallet's 8 KB at
// C000, again at E000
bool CaveZ80::IrqLine() const {
    return m_kind == Kind::Garegga ? m_latches.pending != 0 : m->t.irq;
}

int CaveZ80::RamAt(uint16_t address) const {
    if (m_kind == Kind::Bakraid) {
        return address >= 0xC000 ? address & 0x3FFF : -1;
    }
    if (m_kind == Kind::Mazinger) {
        return address >= 0xF800 ? 0x800 + (address & 0x7FF) : address >= 0xC000 && address < 0xC800 ? address & 0x7FF : -1;
    }
    if (m_kind == Kind::Hotdogst) {
        return address >= 0xE000 ? address & 0x1FFF : -1;
    }
    if (Raizing() || m_kind == Kind::Batrider) {
        return address >= 0xC000 && address < 0xE000 ? address & 0x1FFF : -1;
    }
    return address >= 0xC000 ? address & 0x1FFF : -1;
}

uint8_t CaveZ80::Read(uint16_t address) {
    if (m_kind == Kind::Bakraid) {
        // (its program to BFFF, not banked; its RAM, 16 KB, from C000)
        if (address < 0xC000) {
            return address < rom.size() ? rom[address] : 0xFF;
        }
        return m_ram[address & 0x3FFF];
    }
    if (Raizing()) {
        return GareggaRead(address);
    }
    if (m_kind == Kind::Batrider) {
        // (its program's first 32 KB, a 16 KB bank of it at 8000, its RAM at C000)
        if (address < 0x8000) {
            return address < rom.size() ? rom[address] : 0xFF;
        }
        if (address < 0xC000) {
            return rom.empty() ? 0xFF : rom[((static_cast<size_t>(m_latches.bank) << 14) | (address & 0x3FFF)) % rom.size()];
        }
        const int at = RamAt(address);
        return at < 0 ? 0xFF : m_ram[static_cast<size_t>(at)];
    }
    if (address < 0x4000) {
        return address < rom.size() ? rom[address] : 0xFF;
    }
    if (address < 0x8000) {
        return rom.empty() ? 0xFF : rom[((static_cast<size_t>(m_latches.bank) << 14) | (address & 0x3FFF)) % rom.size()];
    }
    const int at = RamAt(address);
    return at < 0 ? 0xFF : m_ram[static_cast<size_t>(at)];
}

void CaveZ80::Write(uint16_t address, uint8_t value) {
    if (Raizing() && address >= 0xE000) {
        GareggaWrite(address, value);
        return;
    }
    const int at = RamAt(address);
    if (at >= 0) {
        m_ram[static_cast<size_t>(at)] = value;
    }
}

void CaveZ80::RunTo(uint64_t cpuCycles) {
    const uint64_t to = cpuCycles / CpuCyclesPerCycle();
    if (m_kind == Kind::Bakraid) {
        BakraidRunTo(to);
        return;
    }
    if (IsV25(m_kind)) {
        BatsugunRunTo(to);
        return;
    }
    if (IsDirect(m_kind)) {
        m->Run(oki, to * m->fine, m_kind, held, out);
        fmPeak = m->fmPeak;
        okiPeak = m->okiPeak;
        return;
    }
    while (z80.cycles < to) {
        const uint64_t timer = m->NextTimer() == kNever ? kNever : (m->NextTimer() + m->fine - 1) / m->fine;
        const uint64_t slice = std::max(z80.cycles + 1, std::min({to, timer, z80.cycles + kSlice}));
        z80.Run(slice, z80Mode);
        m->Run(oki, z80.cycles * m->fine, m_kind, held, out);
        Lines();
    }
    fmPeak = m->fmPeak;
    okiPeak = m->okiPeak;
}

uint8_t CaveZ80::In(uint16_t port) {
    if (m_kind == Kind::Bakraid) {
        return BakraidIn(static_cast<uint8_t>(port));
    }
    if (m_kind == Kind::Batrider) {
        const uint8_t value = BatriderIn(static_cast<uint8_t>(port));
        Lines();
        return value;
    }
    const bool mazinger = m_kind == Kind::Mazinger;
    const bool hotdogst = m_kind == Kind::Hotdogst;
    auto sync = [&] {
        m->Run(oki, z80.cycles * m->fine, m_kind, held, out);
        m->t.now = z80.cycles * m->fine;
    };
    uint8_t value = 0xFF;
    switch (port & 0xFF) {
    case 0x20: // (Air Gallet: flags of the latches, never set)
        value = m_kind == Kind::AirGallet ? 0 : 0xFF;
        break;
    case 0x30: // The command's low byte
        m_latches.pending = 0;
        value = static_cast<uint8_t>(m_latches.command);
        break;
    case 0x40: // (Air Gallet, Hotdog Storm) its high byte
        if (!mazinger) {
            m_latches.pending = 0;
            value = static_cast<uint8_t>(m_latches.command >> 8);
        }
        break;
    case 0x50:
    case 0x51: // (Air Gallet: YM2151; Hotdog Storm: YM2203)
        if (!mazinger) {
            sync();
            value = hotdogst ? m->opn->read(port & 1) : m->opm->read(port & 1);
        }
        break;
    case 0x52:
    case 0x53: // (Mazinger Z) the YM2203: its status, the register chosen
        if (mazinger) {
            sync();
            value = m->opn->read(port & 1);
        }
        break;
    case 0x60: // (Air Gallet, Hotdog Storm) OKI 0 status
        if (!mazinger) {
            sync();
            value = oki.Read(0);
        }
        break;
    case 0x80: // (Air Gallet) OKI 1 status
        if (m_kind == Kind::AirGallet) {
            sync();
            value = oki.Read(1);
        }
        break;
    default: break;
    }
    Lines();
    return value;
}

void CaveZ80::Out(uint16_t port, uint8_t value) {
    if (m_kind == Kind::Bakraid) {
        BakraidOut(static_cast<uint8_t>(port), value);
        return;
    }
    if (m_kind == Kind::Batrider) {
        BatriderOut(static_cast<uint8_t>(port), value);
        Lines();
        return;
    }
    const bool mazinger = m_kind == Kind::Mazinger;
    const bool hotdogst = m_kind == Kind::Hotdogst;
    auto sync = [&] {
        m->Run(oki, z80.cycles * m->fine, m_kind, held, out);
        m->t.now = z80.cycles * m->fine;
    };
    const unsigned at = port & 0xFF;
    switch (at) {
    case 0x00: // The program ROM's bank
        m_latches.bank = value & (mazinger ? 0x07 : hotdogst ? 0x0F : 0x1F);
        break;
    case 0x10: // An answer for the 68000 (32 kept; one more is lost)
        if (!hotdogst) {
            if (m_latches.count < 32) {
                m_latches.answers[(m_latches.first + m_latches.count) & 31] = value;
                m_latches.count++;
            }
            answers++;
        }
        break;
    case 0x50:
    case 0x51: // The FM chip: the register, its value
        sync();
        fmWrites++;
        if (mazinger || hotdogst) {
            m->opn->write(at & 1, value);
        } else {
            m->opm->write(at & 1, value);
        }
        break;
    case 0x60:
        if (!mazinger) {
            sync();
            okiWrites++;
            oki.Write(0, value);
        }
        break;
    case 0x70: // Mazinger Z: the OKI. Air Gallet: OKI 0 ROM halves (4 bits each). Hotdog Storm: OKI 0 ROM halves (2 bits each)
        sync();
        if (mazinger) {
            okiWrites++;
            oki.Write(0, value);
        } else if (hotdogst) {
            oki.SetHalves(0, value & 3, (value >> 4) & 3);
        } else {
            oki.SetHalves(0, value & 0x0F, value >> 4);
        }
        break;
    case 0x74: // (Mazinger Z) the OKI's ROM halves (2 bits each)
        if (mazinger) {
            sync();
            oki.SetHalves(0, value & 3, (value >> 4) & 3);
        }
        break;
    case 0x80:
        if (m_kind == Kind::AirGallet) {
            sync();
            okiWrites++;
            oki.Write(1, value);
        }
        break;
    case 0xC0:
        if (m_kind == Kind::AirGallet) {
            sync();
            oki.SetHalves(1, value & 0x0F, value >> 4);
        }
        break;
    default: break;
    }
    Lines();
}

// Armed Police Batrider's Z80's ports, as the Raizing FPGA core (batrider_sound.v) has them: 40 and 42 its answers to
// the 68000, 44 the 68000's interrupt (any access), 46 the NMI and the 68000's wait ended, 48 and 4A the 68000's
// latches, 80 and 81 the YM2151, 82 and 84 the OKIs, 88 the program's bank, C0 to C6 the NMK112 (two banks a byte, low
// four bits then high: C0 the first OKI's banks 0 and 1, C2 its 2 and 3, C4 and C6 the second's)
uint8_t CaveZ80::BatriderIn(uint8_t port) {
    auto sync = [&] {
        m->Run(oki, z80.cycles * m->fine, m_kind, held, out);
        m->t.now = z80.cycles * m->fine;
    };
    switch (port) {
    case 0x44: SoundIrq(); return 0xFF;
    case 0x48: return static_cast<uint8_t>(m_latches.command);
    case 0x4A: return static_cast<uint8_t>(m_latches.command >> 8);
    case 0x81: sync(); return m->opm->read(1);
    case 0x82: sync(); return oki.Read(0);
    case 0x84: sync(); return oki.Read(1);
    default: return 0xFF;
    }
}

void CaveZ80::BatriderOut(uint8_t port, uint8_t value) {
    auto sync = [&] {
        m->Run(oki, z80.cycles * m->fine, m_kind, held, out);
        m->t.now = z80.cycles * m->fine;
    };
    switch (port) {
    case 0x40: m_latches.answers[0] = value; answers++; break;
    case 0x42: m_latches.answers[1] = value; answers++; break;
    case 0x44: SoundIrq(); break;
    case 0x46:
        // (the NMI's flip-flop and the 68000's wait both cleared, near the end of the 11-cycle OUT (n),A)
        m_latches.pending = 0;
        m_acknowledgedAt = z80.cycles + 11;
        break;
    case 0x80:
    case 0x81:
        sync();
        fmWrites++;
        m->opm->write(port & 1, value);
        break;
    case 0x82:
    case 0x84:
        sync();
        okiWrites++;
        oki.Write(port == 0x84 ? 1 : 0, value);
        break;
    case 0x88: m_latches.bank = value & 0x0F; break;
    case 0xC0:
    case 0xC2:
    case 0xC4:
    case 0xC6: {
        sync();
        const int chip = (port & 4) ? 4 : 0, first = port & 2;
        oki.SetBank(chip | first, value & 0x0F);
        oki.SetBank(chip | ((first + 1) & 3), value >> 4);
        break;
    }
    default: break;
    }
}

// Battle Bakraid's side (the Raizing FPGA core's bakraid_sound.v): the Z80 run to `to` (its cycles), its interrupt
// raised every 12,000 cycles from reset, the YMZ280B brought along and its samples added to the output
void CaveZ80::BakraidRunTo(uint64_t to) {
    while (z80.cycles < to) {
        const uint64_t slice = std::max(z80.cycles + 1, std::min({to, m_nextTick, z80.cycles + kSlice}));
        z80.Run(slice, z80Mode);
        while (z80.cycles >= m_nextTick) {
            z80.RaiseInterrupt();
            m_nextTick += kBakraidTick;
        }
    }
    BakraidChip();
}

// (the YMZ280B brought up to the Z80's time, its samples added to the output)
void CaveZ80::BakraidChip() {
    ymz.held = held;
    ymz.RunTo(z80.cycles, Hz());
    if (!held) {
        out.insert(out.end(), ymz.out.begin(), ymz.out.end());
    }
    ymz.out.clear();
}

// Its ports: 40 and 42 its answers to the 68000 (which end the 68000's wait), 44 the 68000's interrupt, 46 the NMI
// cleared, 48 and 4A the 68000's latches, 80 the YMZ280B's register and 81 its data
uint8_t CaveZ80::BakraidIn(uint8_t port) {
    switch (port) {
    case 0x48: return static_cast<uint8_t>(m_latches.command);
    case 0x4A: return static_cast<uint8_t>(m_latches.command >> 8);
    case 0x80:
    case 0x81:
        BakraidChip();
        return ymz.Read(port & 1, false);
    default: return 0xFF;
    }
}

void CaveZ80::BakraidOut(uint8_t port, uint8_t value) {
    switch (port) {
    case 0x40:
    case 0x42: {
        const int which = port == 0x42 ? 1 : 0;
        m_latches.answers[which] = value;
        answers++;
        if (m_holding) {
            // (the 68000's wait ends; the answer's flag stays down if the 68000's own latch write still clears it)
            m_holding = false;
            m_acknowledgedAt = z80.cycles + 11;
            if (which != m_holdingOn) {
                m_acks |= static_cast<uint8_t>(1 << which);
            }
        } else {
            m_acks |= static_cast<uint8_t>(1 << which);
        }
        break;
    }
    case 0x44: SoundIrq(); break;
    case 0x46: m_latches.pending = 0; break;
    case 0x80:
    case 0x81:
        BakraidChip();
        fmWrites++;
        ymz.Write(port & 1, value);
        break;
    default: break;
    }
}

bool CaveZ80::BakraidLatch(int which, uint8_t value) {
    m_latches.command = which ? static_cast<uint16_t>((m_latches.command & 0x00FF) | (value << 8))
                              : static_cast<uint16_t>((m_latches.command & 0xFF00) | value);
    commands++;
    if (!m_latches.pending) {
        z80.Nmi();
    }
    m_latches.pending = 1;
    m_acks &= static_cast<uint8_t>(~(1 << which));
    m_holding = m_acks == 0;
    m_holdingOn = which;
    return m_holding;
}

void CaveZ80::SoundIrq() {
    if (!m_soundIrq) {
        m_soundIrq = true;
        m_soundIrqAt = z80.cycles;
    }
}

void CaveZ80::BatriderLatch(int which, uint8_t value, bool nmi) {
    m_latches.command = which ? static_cast<uint16_t>((m_latches.command & 0x00FF) | (value << 8))
                              : static_cast<uint16_t>((m_latches.command & 0xFF00) | value);
    commands++;
    if (nmi) {
        // (the flip-flop set on the write's edge: the Z80's NMI as it goes low, and the 68000 held)
        if (!m_latches.pending) {
            z80.Nmi();
        }
        m_latches.pending = 1;
    }
}

// Battle Garegga's Z80: its program's first 32 KB, a 16 KB bank of it (16 settings, the 128 KB twice over), its RAM,
// then its chips: the YM2151 at E000, the OKI at E004, the OKI's banks at E006 to E008, the program's bank at E00A,
// the latch's acknowledgement at E00C (the interrupt down), the latch at E01C and whether it waits at E01D (0: it does)
uint8_t CaveZ80::GareggaRead(uint16_t address) {
    if (address < 0x8000) {
        return address < rom.size() ? rom[address] : 0xFF;
    }
    if (address < 0xC000) {
        const size_t bank = m_kind == Kind::Mahoudai ? m_latches.bank : m_latches.bank & 7;
        return rom.empty() ? 0xFF : rom[((bank << 14) | (address & 0x3FFF)) % rom.size()];
    }
    if (address < 0xE000) {
        return m_ram[address & 0x1FFF];
    }
    auto sync = [&] {
        m->Run(oki, z80.cycles * m->fine, m_kind, held, out);
        m->t.now = z80.cycles * m->fine;
    };
    switch (address) {
    case 0xE000:
    case 0xE001: sync(); return m->opm->read(address & 1);
    case 0xE004: sync(); return oki.Read(0);
    // (Sorcer Striker's board has no latch: the FPGA core reads 0 at both)
    case 0xE01C: return m_kind == Kind::Mahoudai ? 0 : static_cast<uint8_t>(m_latches.command);
    case 0xE01D: return m_kind == Kind::Mahoudai ? 0 : m_latches.pending ? 0 : 1;
    default: return 0xFF;
    }
}

void CaveZ80::GareggaWrite(uint16_t address, uint8_t value) {
    auto sync = [&] {
        m->Run(oki, z80.cycles * m->fine, m_kind, held, out);
        m->t.now = z80.cycles * m->fine;
    };
    switch (address) {
    case 0xE000:
    case 0xE001:
        sync();
        fmWrites++;
        m->opm->write(address & 1, value);
        if (m_kind == Kind::Mahoudai && (address & 1)) {
            // (Sorcer Striker's board as the FPGA core has it: the Z80 waits while the chip says it is busy, 64 of
            // its clocks after a value is written)
            z80.cycles += (m->t.busyUntil - m->t.now + m->fine - 1) / m->fine;
        }
        break;
    case 0xE004:
        sync();
        okiWrites++;
        oki.Write(0, value);
        break;
    case 0xE006:
    case 0xE007:
    case 0xE008: {
        // (two banks a byte, low four bits then high: E006 sets banks 0 and 1, E007 1 and 2, E008 2 and 3)
        sync();
        const unsigned first = address - 0xE006u;
        oki.SetBank(static_cast<int>(first), value & 0x0F);
        oki.SetBank(static_cast<int>(first + 1), value >> 4);
        break;
    }
    case 0xE00A: m_latches.bank = value & 0x0F; break;
    case 0xE00C:
        if (m_kind == Kind::Mahoudai) {
            break;
        }
        m_latches.pending = 0;
        m_acknowledgedAt = z80.cycles + 11;
        Lines();
        break;
    default: break; // (E00E: the coin counters)
    }
}

void CaveZ80::Command(uint16_t value) {
    if (m_kind == Kind::Garegga) {
        // (a byte, and the Z80's interrupt line up until it acknowledges it)
        m_latches.command = value & 0xFF;
        m_latches.pending = 1;
        Lines();
        commands++;
        return;
    }
    m_latches.command = value;
    if (!m_latches.pending) {
        z80.Nmi();
    }
    m_latches.pending = 1;
    commands++;
}

void CaveZ80::TakeAnswer() {
    if (m_latches.count) {
        m_latches.first = (m_latches.first + 1) & 31;
        m_latches.count--;
    }
}

void CaveZ80::Serialize(Archive &ar) {
    ar.Mark(0x435A3830);
    z80.Serialize(ar);
    ar.Vec(m_ram);
    ar.Pod(m_latches);
    std::vector<uint8_t> chip;
    if (ar.Saving()) {
        ymfm::ymfm_saved_state state(chip, true);
        if (m->opn) {
            m->opn->save_restore(state);
        } else if (m->opm) {
            m->opm->save_restore(state);
        }
    }
    ar.Vec(chip);
    if (!ar.Saving() && ar.Ok()) {
        ymfm::ymfm_saved_state state(chip, false);
        if (m->opn) {
            m->opn->save_restore(state);
        } else if (m->opm) {
            m->opm->save_restore(state);
        }
    }
    oki.Serialize(ar);
    ar.Pod(m->t);
    if (Batrider()) {
        ar.Pod(m_soundIrq);
        ar.Pod(m_soundIrqAt);
        ar.Pod(m_acknowledgedAt);
    }
    if (m_kind == Kind::Batrider) {
        // (the second OKI's own time: a state from before it had one has the two chips in step)
        if (ar.MarkIfThere(0x4F4B4933)) {
            ar.Pod(m->second);
        } else {
            m->second.last = m->t.okiLast;
            m->second.at = m->t.okiLast + m->oki2Step;
        }
    }
    if (IsV25(m_kind)) {
        ar.Pod(m_v25Held);
        m_v25->Serialize(ar);
        if (!ar.Saving()) {
            v25Code.Changed();
        }
    }
    if (m_kind == Kind::Bakraid) {
        ar.Pod(m_acks);
        ar.Pod(m_holding);
        ar.Pod(m_holdingOn);
        ar.Pod(m_nextTick);
        ymz.Serialize(ar);
    }
}

// --- Batsugun's board: the V25 ---
// Its memory as the board wires it (MAME's batsugun.cpp): the YM2151 at 00000 and 00001, the OKI at 00004, the RAM
// shared with the 68000 (32 KB) from 80000, again to FFFFF. Its ports: PT reads SW1, P0 SW2, P1 the region jumpers
// (each switch on: its bit 0)

uint8_t CaveZ80::V25Side::Read8(uint32_t address) {
    address &= 0xFFFFF;
    if (address >= 0x80000) {
        return side.m_ram[address & 0x7FFF];
    }
    auto sync = [&] {
        const uint64_t now = side.m_v25->clocks * side.m->fine;
        side.m->Run(side.oki, now, side.m_kind, side.held, side.out);
        side.m->t.now = now;
    };
    if (side.m_kind == Kind::Fixeight) {
        if (address == 0) {
            return side.inputs ? static_cast<uint8_t>(side.inputs[0] & 0x7F) : 0;
        }
        if (address == 2) {
            return side.inputs ? static_cast<uint8_t>(side.inputs[1] & 0x7F) : 0;
        }
        if (address == 4) {
            return 0; // (player 3)
        }
        if (address == 0xA || address == 0xB) {
            sync();
            return side.m->opm->read(address & 1);
        }
        if (address == 0xC) {
            sync();
            return side.oki.Read(0);
        }
        return 0xFF;
    }
    if (address < 2) {
        sync();
        return side.m->opm->read(address & 1);
    }
    if (address == 4) {
        sync();
        return side.oki.Read(0);
    }
    return 0xFF;
}

void CaveZ80::V25Side::Write8(uint32_t address, uint8_t value) {
    address &= 0xFFFFF;
    if (address >= 0x80000) {
        side.WriteSharedV25(address & 0x7FFF, value);
        return;
    }
    const uint64_t now = side.m_v25->clocks * side.m->fine;
    side.m->Run(side.oki, now, side.m_kind, side.held, side.out);
    side.m->t.now = now;
    if (side.m_kind == Kind::Fixeight) {
        if (address == 0xA || address == 0xB) {
            side.m->opm->write(address & 1, value);
            side.fmWrites++;
        } else if (address == 0xC) {
            side.oki.Write(0, value);
            side.okiWrites++;
        }
        return;
    }
    if (address < 2) {
        side.m->opm->write(address & 1, value);
        side.fmWrites++;
    } else if (address == 4) {
        side.oki.Write(0, value);
        side.okiWrites++;
    }
}

uint8_t CaveZ80::V25Side::ReadPort(int which) {
    if (side.m_kind == Kind::Fixeight) {
        // (FixEight's P0 bit 7: 93C46 EEPROM DO)
        return which == 0 && side.eeprom && side.eeprom->DataOut() ? 0x80 : 0;
    }
    // (PT, P0, P1: SW1, SW2, the jumpers on Batsugun/V-Five; SW2, SW1, the jumpers on Dogyuun; P2 is the fault output)
    const int bank = side.m_kind == Kind::Dogyuun ? (which == 3 ? 1 : which == 0 ? 0 : which == 1 ? 2 : -1)
                                                  : (which == 3 ? 0 : which == 0 ? 1 : which == 1 ? 2 : -1);
    if (bank < 0 || !side.dips) {
        return 0xFF;
    }
    // (the test switch is SW1's third)
    return static_cast<uint8_t>(~(side.dips[bank] | (bank == 0 && side.system && (*side.system & kSysTest) ? 4 : 0)));
}

void CaveZ80::V25Side::WritePort(int which, uint8_t value) {
    if (side.m_kind == Kind::Fixeight && which == 0 && side.eeprom) {
        // (FixEight's P0: bit 4 CS, bit 5 CLK, bit 6 DI)
        side.eeprom->SetLines((value & 0x10) != 0, (value & 0x20) != 0, (value & 0x40) != 0);
    }
}

void CaveZ80::HoldV25(bool hold, uint64_t cpuCycles) {
    if (!m_v25) {
        return;
    }
    if (m_v25Held && !hold) {
        // (let go: it begins from its reset, now)
        const uint64_t now = cpuCycles / CpuCyclesPerCycle();
        m_v25->Reset();
        m_v25->clocks = now;
    }
    m_v25Held = hold;
}

void CaveZ80::BatsugunRunTo(uint64_t to) {
    while (m_v25->clocks < to) {
        const uint64_t timer = m->NextTimer() == kNever ? kNever : (m->NextTimer() + m->fine - 1) / m->fine;
        const uint64_t slice = std::max(m_v25->clocks + 1, std::min({to, timer, m_v25->clocks + kSlice}));
        if (m_v25Held) {
            m_v25->clocks = slice;
        } else {
            m_v25->RunToClock(slice);
        }
        m->Run(oki, m_v25->clocks * m->fine, m_kind, held, out);
    }
    fmPeak = m->fmPeak;
    okiPeak = m->okiPeak;
}

uint8_t CaveZ80::DirectYmRead(uint8_t port, uint64_t cpuCycles, bool sideRun) {
    const uint64_t now = cpuCycles * m->fine;
    if (sideRun) {
        const uint64_t saved = m->t.now;
        m->t.now = now;
        uint8_t value = m->opm->read(port & 1);
        m->t.now = saved;
        if (now >= m->t.timerAt[0]) {
            value |= 1;
        }
        if (now >= m->t.timerAt[1]) {
            value |= 2;
        }
        return value;
    }
    m->Run(oki, now, m_kind, held, out);
    m->t.now = now;
    return m->opm->read(port & 1);
}

void CaveZ80::DirectYmWrite(uint8_t port, uint8_t value, uint64_t cpuCycles) {
    const uint64_t now = cpuCycles * m->fine;
    m->Run(oki, now, m_kind, held, out);
    m->t.now = now;
    m->opm->write(port & 1, value);
    fmWrites++;
}

uint8_t CaveZ80::DirectOkiRead(uint64_t cpuCycles, bool sideRun) {
    if (!sideRun) {
        const uint64_t now = cpuCycles * m->fine;
        m->Run(oki, now, m_kind, held, out);
        m->t.now = now;
    }
    return oki.Read(0);
}

void CaveZ80::DirectOkiWrite(uint8_t value, uint64_t cpuCycles) {
    const uint64_t now = cpuCycles * m->fine;
    m->Run(oki, now, m_kind, held, out);
    m->t.now = now;
    oki.Write(0, value);
    okiWrites++;
}

} // namespace spelunk
