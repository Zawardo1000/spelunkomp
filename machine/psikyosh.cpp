// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Psikyo's SH-2 board (psikyosh.h): the memory map, the controls and EEPROM, the frame and the sound chip (ymfm's
// YMF278B: BSD-3-Clause, Aaron Giles). The picture is psikyosh_video.cpp.
#include "psikyosh.h"

#include "../runtime/state.h"
#include "../third_party/ymfm_opl.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace spelunk {

namespace {
    constexpr uint64_t kNever = ~0ull;
    constexpr uint64_t kSampleCycles = 768; // (the chip's clock is the CPU's: a sample every 768)
} // namespace

// The sound chip, with its timers, its busy flag and its samples counted in the CPU's cycles (the same clock)
struct PsikyoSh::Sound : public ymfm::ymfm_interface {
    std::unique_ptr<ymfm::ymf278b> chip;
    const std::vector<uint8_t> *rom = nullptr;
    struct Times {
        uint64_t now = 0;
        uint64_t timerAt[2] = {kNever, kNever};
        uint64_t busyUntil = 0;
        uint64_t sampleAt = kSampleCycles;
        bool irq = false;
        uint8_t pad[7] = {};
    } t;

    Sound() {
        chip = std::make_unique<ymfm::ymf278b>(*this);
        chip->reset();
    }
    void TimerExpired(uint32_t which) {
        m_engine->engine_timer_expired(which);
    }
    void ymfm_set_timer(uint32_t tnum, int32_t duration) override {
        t.timerAt[tnum] = duration < 0 ? kNever : t.now + static_cast<uint64_t>(duration);
    }
    void ymfm_set_busy_end(uint32_t clocks) override {
        t.busyUntil = t.now + clocks;
    }
    bool ymfm_is_busy() override {
        return t.now < t.busyUntil;
    }
    void ymfm_update_irq(bool asserted) override {
        t.irq = asserted;
    }
    uint8_t ymfm_external_read(ymfm::access_class type, uint32_t address) override {
        if (type != ymfm::ACCESS_PCM || !rom) {
            return 0;
        }
        return address < rom->size() ? (*rom)[address] : 0;
    }
};

PsikyoSh::PsikyoSh()
    : ram(SH3::kRamSize, 0)
    , program(0x180000, 0)
    , soundRom(0x400000, 0)
    , video(0x60000, 0)
    , m_sound(std::make_unique<Sound>()) {
    cpu.bus = this;
    cpu.ram = ram.data();
    cpu.program = program.data();
    eeprom.eightBit = true;
    eeprom.c66 = true; // (a 93C56 wired for bytes: 256 of them, with the 93C66's nine address bits, the top one unused)
    m_picture.assign(kWidth * kHeight, 0);
    m_z.assign(kWidth * kHeight, 0);
    m_zoomBuffer.assign(256 * 256, 0);
}

PsikyoSh::~PsikyoSh() = default;

void PsikyoSh::Reset() {
    std::fill(ram.begin(), ram.end(), 0);
    std::fill(video.begin(), video.end(), 0);
    m_sound->rom = &soundRom;
    m_sound->chip->reset();
    m_sound->t = {};
    m_vblankIrq = m_listDone = false;
    m_eepromLines = 0;
    frame = 0;
    m_sprites.clear();
    cpu.Reset();
    UpdateIrq();
}

void PsikyoSh::UpdateIrq() {
    cpu.SetExternalLevel(m_sound->t.irq ? 12 : m_vblankIrq ? 4 : 0);
}

// The sound chip brought up to the CPU's cycle `until`: its timers run out and its samples made
void PsikyoSh::RunSound(uint64_t until) {
    Sound &s = *m_sound;
    for (;;) {
        const uint64_t at = std::min({s.t.timerAt[0], s.t.timerAt[1], s.t.sampleAt});
        if (at > until) {
            break;
        }
        s.t.now = at;
        if (s.t.timerAt[0] == at || s.t.timerAt[1] == at) {
            const uint32_t which = s.t.timerAt[0] == at ? 0 : 1;
            s.t.timerAt[which] = kNever;
            const bool before = s.t.irq;
            s.TimerExpired(which);
            if (s.t.irq != before) {
                UpdateIrq();
            }
        } else {
            ymfm::ymf278b::output_data out;
            s.chip->generate(&out);
            // (the board's one speaker: every output of the chip into it, as MAME mixes them)
            int32_t mono = 0;
            for (int i = 0; i < 6; i++) {
                mono += out.data[i];
            }
            sound.push_back(static_cast<int16_t>(std::clamp(mono, -32768, 32767)));
            s.t.sampleAt += kSampleCycles;
        }
    }
    s.t.now = until;
}

// ---------------------------------------------------------------------------------------------------------
// The frame

void PsikyoSh::RunFrame() {
    const uint64_t end = (frame + 1) * kFrameCycles;
    // (the CPU in steps, so that the sound chip's timers interrupt it near their time)
    while (cpu.cycles < end) {
        const uint64_t next = std::min({end, m_sound->t.timerAt[0], m_sound->t.timerAt[1], cpu.cycles + 4096});
        cpu.Run(next);
        RunSound(cpu.cycles);
    }
    frame++;
    // The vertical blank: the sprite list latched, the picture drawn, the interrupt raised
    LatchSprites();
    if (!noPicture) {
        Draw();
    }
    pictures += m_listDone;
    m_listDone = false;
    m_vblankIrq = true;
    UpdateIrq();
}

void PsikyoSh::Picture(uint32_t *out) const {
    for (size_t i = 0; i < m_picture.size(); i++) {
        const uint32_t c = m_picture[i];
        out[i] = 0xFF000000u | ((c >> 16) & 0xFF) | (c & 0xFF00) | ((c & 0xFF) << 16);
    }
}

// ---------------------------------------------------------------------------------------------------------
// The bus

namespace {
    uint32_t GetBig(const uint8_t *p, unsigned size) {
        uint32_t v = 0;
        for (unsigned i = 0; i < size; i++) {
            v = (v << 8) | p[i];
        }
        return v;
    }
    void PutBig(uint8_t *p, uint32_t v, unsigned size) {
        for (unsigned i = 0; i < size; i++) {
            p[i] = static_cast<uint8_t>(v >> ((size - 1 - i) * 8));
        }
    }
} // namespace

uint16 PsikyoSh::Fetch(uint32 address) {
    return static_cast<uint16>(GetBig(&program[address & 0xFFFFE], 2));
}

// A PS3-V1 address as the PS5's map has the same part (none: kNowhere)
uint32 PsikyoSh::Ps3ToPs5(uint32 a) const {
    if ((a & 0xFFF80000u) == 0x03000000u) {
        return 0x04000000u | (a & 0x7FFFFu); // (the video chip)
    }
    if ((a & 0xFFFE0000u) == 0x04060000u) {
        return a; // (the graphics ROM's window, where the PS5's is)
    }
    if ((a & 0xFFF00000u) == 0x04000000u) {
        return kNowhere;
    }
    if ((a & 0xFFFFFFF8u) == 0x05000000u) {
        return 0x03100000u | (a & 7); // (the sound chip)
    }
    if ((a & 0xFFFFFFF8u) == 0x05800000u) {
        return 0x03000000u | (a & 7); // (the controls and EEPROM)
    }
    if ((a & 0xFFF00000u) == 0x02000000u) {
        return kNowhere; // (the data ROM: read in Read itself, a whole MB of it)
    }
    if ((a & 0xFF000000u) == 0x05000000u || (a & 0xFF000000u) == 0x03000000u) {
        return kNowhere;
    }
    return a;
}

uint32 PsikyoSh::Read(uint32 a, unsigned size) {
    if (a < 0x00100000u) {
        return GetBig(&program[a], size);
    }
    if (ps3) {
        if ((a & 0xFFF00000u) == 0x02000000u) {
            const size_t at = 0x100000 + (a & 0xFFFFF);
            return at + size <= program.size() ? GetBig(&program[at], size) : 0;
        }
        a = Ps3ToPs5(a);
        if (a == kNowhere) {
            return 0;
        }
    }
    if ((a & 0xFFFFFFF8u) == 0x03000000u) {
        // The controls (low when held) and the jumpers with the EEPROM's data out
        if (onInputRead) {
            onInputRead(onInputReadContext);
        }
        uint32_t in = 0xFFFFFFFFu;
        auto player = [&](uint32_t held, int shift) {
            static constexpr struct {
                uint32_t from, bit;
            } kMap[] = {{kInUp, 0x80}, {kInDown, 0x40}, {kInRight, 0x20}, {kInLeft, 0x10}, {kInButton1, 0x08}, {kInButton2, 0x04}, {kInButton3, 0x02}};
            for (const auto &m : kMap) {
                if (held & m.from) {
                    in &= ~(m.bit << shift);
                }
            }
        };
        player(inputs[0], 24);
        player(inputs[1], 16);
        if (system & kSysStart1) {
            in &= ~0x01000000u;
        }
        if (system & kSysStart2) {
            in &= ~0x00010000u;
        }
        if (system & kSysCoin1) {
            in &= ~0x01u;
        }
        if (system & kSysCoin2) {
            in &= ~0x02u;
        }
        if (system & kSysService) {
            in &= ~0x10u;
        }
        if (system & kSysTest) {
            in &= ~0x20u;
        }
        uint8_t bytes[8];
        PutBig(bytes, in, 4);
        PutBig(bytes + 4, jumpers | (eeprom.DataOut() ? 0x10000000u : 0), 4);
        return GetBig(bytes + (a & 7), size);
    }
    if ((a & 0xFFFFFFF8u) == 0x03100000u) {
        uint32_t v = 0;
        RunSound(cpu.cycles);
        for (unsigned i = 0; i < size; i++) {
            v = (v << 8) | m_sound->chip->read((a + i) & 7);
        }
        return v;
    }
    if ((a & 0xFFF80000u) == 0x04000000u) {
        const uint32_t o = a & 0x7FFFF;
        if (o >= 0x60000) {
            // (the graphics ROM through the window the ROM test reads)
            const size_t at = static_cast<size_t>(Reg(4) & 0xFFF) * 0x20000 + (o - 0x60000);
            uint32_t v = 0;
            for (unsigned i = 0; i < size; i++) {
                v = (v << 8) | (at + i < gfx.size() ? gfx[at + i] : 0);
            }
            return v;
        }
        if (o >= 0x5FFDC && o < 0x5FFE0) {
            return 0;
        }
        return GetBig(&video[o], size);
    }
    if ((a & 0xFFF80000u) == 0x05000000u) {
        const size_t at = 0x100000 + (a & 0x7FFFF);
        return at + size <= program.size() ? GetBig(&program[at], size) : 0;
    }
    if (getenv("SPELUNK_TRACE_BUS")) {
        fprintf(stderr, "psikyosh: read %08X (%u) pc %08X\n", a, size, cpu.PC);
    }
    return 0;
}

void PsikyoSh::Write(uint32 a, uint32 value, unsigned size) {
    if (ps3) {
        a = Ps3ToPs5(a);
        if (a == kNowhere) {
            return;
        }
    }
    if ((a & 0xFFFFFFF8u) == 0x03000000u) {
        // (the EEPROM's lines: a byte at 0x03000004, data in bit 5, clock bit 6, select bit 7)
        for (unsigned i = 0; i < size; i++) {
            if (((a + i) & 7) == 4) {
                const uint8_t b = static_cast<uint8_t>(value >> ((size - 1 - i) * 8));
                m_eepromLines = b;
                eeprom.SetLines(b & 0x80, b & 0x40, b & 0x20);
            }
        }
        return;
    }
    if ((a & 0xFFFFFFF8u) == 0x03100000u) {
        RunSound(cpu.cycles);
        const bool before = m_sound->t.irq;
        static const bool traceSound = getenv("SPELUNK_TRACE_SOUND_WRITES") != nullptr;
        if (traceSound) {
            fprintf(stderr, "ymf %llu %08X = %0*X\n", static_cast<unsigned long long>(frame), a, size * 2, value);
        }
        for (unsigned i = 0; i < size; i++) {
            m_sound->chip->write((a + i) & 7, static_cast<uint8_t>(value >> ((size - 1 - i) * 8)));
        }
        if (m_sound->t.irq != before) {
            UpdateIrq();
        }
        return;
    }
    if ((a & 0xFFF80000u) == 0x04000000u) {
        const uint32_t o = a & 0x7FFFF;
        if (o >= 0x60000) {
            return;
        }
        PutBig(&video[o], value, size);
        if (o >= 0x5FFDC && o < 0x5FFE0) {
            m_listDone = m_listDone || (o <= 0x5FFDD && o + size > 0x5FFDD && (video[0x5FFDD] & 1));
            // The interrupt register: the vertical blank's is let go by a write with bits 22-23 clear
            if (!(VideoLong(0x5FFDC) & 0x00C00000u)) {
                m_vblankIrq = false;
                UpdateIrq();
            }
        }
        return;
    }
    if (getenv("SPELUNK_TRACE_BUS")) {
        fprintf(stderr, "psikyosh: write %08X = %X (%u) pc %08X\n", a, value, size, cpu.PC);
    }
}

// ---------------------------------------------------------------------------------------------------------
// State

uint64_t PsikyoSh::StateHash() const {
    uint64_t h = 1469598103934665603ull;
    auto add = [&](const uint8_t *p, size_t n) {
        for (size_t i = 0; i < n; i++) {
            h = (h ^ p[i]) * 1099511628211ull;
        }
    };
    add(ram.data(), ram.size());
    add(video.data(), video.size());
    add(reinterpret_cast<const uint8_t *>(cpu.R.data()), sizeof(uint32_t) * 16);
    add(reinterpret_cast<const uint8_t *>(&cpu.PC), 4);
    return h;
}

uint64_t PsikyoSh::StateHashPart(uint32_t part, uint32_t parts) const {
    uint64_t h = 0xCBF29CE484222325ull;
    const size_t words = ram.size() / 8;
    for (size_t i = words * part / parts * 8; i < words * (part + 1) / parts * 8; i += 8) {
        uint64_t v;
        std::memcpy(&v, &ram[i], 8);
        h = (h ^ v) * 0x100000001B3ull;
    }
    if (part == 0) {
        for (uint32 r : cpu.R) {
            h = (h ^ r) * 0x100000001B3ull;
        }
        h = (h ^ cpu.PC) * 0x100000001B3ull;
        h = (h ^ cpu.cycles) * 0x100000001B3ull;
    }
    return h;
}

void PsikyoSh::Serialize(Archive &ar) {
    ar.Mark(0x50534B59);
    cpu.Serialize(ar);
    ar.Vec(ram);
    ar.Vec(video);
    eeprom.Serialize(ar);
    ar.Pod(m_vblankIrq);
    ar.Pod(m_listDone);
    ar.Pod(m_eepromLines);
    ar.Pod(frame);
    std::vector<uint8_t> chip;
    if (ar.Saving()) {
        ymfm::ymfm_saved_state state(chip, true);
        m_sound->chip->save_restore(state);
    }
    ar.Vec(chip);
    if (!ar.Saving() && ar.Ok()) {
        ymfm::ymfm_saved_state state(chip, false);
        m_sound->chip->save_restore(state);
    }
    ar.Pod(m_sound->t);
    uint32_t count = static_cast<uint32_t>(m_sprites.size());
    ar.Pod(count);
    if (!ar.Saving()) {
        m_sprites.resize(count);
    }
    for (Sprite &s : m_sprites) {
        ar.Pod(s);
    }
    if (!ar.Saving()) {
        UpdateIrq();
    }
}

void PsikyoSh::KeepNow(bool, int which) {
    m_keptSound[which] = sound.size();
    m_kept[which].clear();
    Archive ar(m_kept[which], true);
    Serialize(ar);
}

void PsikyoSh::PutBack(int which, bool) {
    if (m_kept[which].empty()) {
        return;
    }
    Archive ar(m_kept[which], false);
    Serialize(ar);
    // (the sound made since it was kept is dropped: the frames run from there again make it again)
    if (sound.size() > m_keptSound[which]) {
        sound.resize(m_keptSound[which]);
    }
}

void PsikyoSh::SetAside(Aside &to) {
    to.state.clear();
    Archive ar(to.state, true);
    Serialize(ar);
}

void PsikyoSh::Trade(Aside &with, bool) {
    std::vector<uint8_t> now;
    {
        Archive ar(now, true);
        Serialize(ar);
    }
    if (!with.state.empty()) {
        Archive ar(with.state, false);
        Serialize(ar);
    }
    with.state.swap(now);
}

} // namespace spelunk
