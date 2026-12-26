// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Face's LINDA board (Nostradamus, 1993: LINDA25): a 68000 at 16 MHz with 64 KB of work RAM, two layers from two of the 038
// tile chips Cave's boards have too, Face's own sprite chip (the FX1037), a Z80 with a YM2610 for sound, and a watchdog the
// game counts on as it starts. The memory map and the formats are as MAME's mcatadv.cpp and tmap038.cpp have them
// (BSD-3-Clause; THIRD_PARTY_NOTICES.md); docs/LINDA.md.
#pragma once

#include "scene_tap.h"
#include "inputs.h"
#include "linda_sound.h"
#include "m68k.h"

#include <cstdint>
#include <cstring>
#include <vector>

namespace spelunk {

class Archive;

class Linda : public M68KBus {
public:
    static constexpr int kWidth = 320, kHeight = 224;

    Linda();

    M68K cpu;
    LindaSound sound;
    std::vector<uint8_t> ram;     // 64 KB, big-endian as the board holds it
    std::vector<uint8_t> program; // as the CPU sees it (big-endian)
    std::vector<uint8_t> tiles[2]; // each layer's, 8 x 8, a byte a pixel
    std::vector<uint8_t> sprites;  // a byte a pixel, in the order the chip counts them
    uint16_t dips[2] = {0xFFFF, 0xFFFF}; // The switches as the CPU reads them (0: on), a word for each eight
    std::vector<int16_t> &SoundOut() {
        return sound.out;
    }
    M68K::Mode mode = M68K::Mode::Interpreter;
    // After the set is loaded: starts the CPU at the program's reset vector
    void Reset();

    // What is held: each player's stick and buttons, and the coin, start and service switches
    uint32_t inputs[2] = {0, 0};
    uint32_t system = 0;
    uint32_t systemHeld = 0;
    uint32_t featureWords[5] = {}; // (the fifth: the game's own)
    // Called when the game reads the players' port (the port's frontend polls the host's devices then)
    void (*onInputRead)(void *context) = nullptr;
    void *onInputReadContext = nullptr;

    // One frame of the board's time, from one vertical blank's start to the next: a 60th of a second, 32 of its 256 lines
    // the blank. (No board has been measured: docs/LINDA.md.) As the blank starts the sprite chip takes its list, for the
    // picture after the one the beam is about to draw, and the CPU has its level 1 interrupt
    void RunFrame();
    static constexpr uint64_t kCpuKHz = 16000;
    static constexpr uint64_t kFrameNanoseconds = 16666667;
    // (266,666 2/3 cycles a frame: counted from the first, so that none is lost)
    static uint64_t FrameStart(uint64_t frame) {
        return (frame * 800000 + 2) / 3;
    }
    // The watchdog: this long with no word from the game and the CPUs start again (a guess of MAME's)
    static constexpr uint64_t kWatchdogCycles = 48000000;
    // (the sound side brought up to the CPU's time this often in a frame, besides when the CPU looks at it)
    static constexpr unsigned kSoundSteps = 64;
    uint64_t frame = 0;
    // Frames in which the game wrote to the sprite list (its own speed: one a frame when it keeps up)
    uint32_t pictures = 0;
    bool spritesWritten = false;
    // The picture on show: 320 x 224, 32 bits a pixel, red in the low byte
    void Picture(uint32_t *out) const {
        std::memcpy(out, m_picture.data(), m_picture.size() * 4);
    }
    bool noPicture = false;
    SceneTap *tap = nullptr; // (a scene wanted: the picture is told to it as it is drawn; scene_tap.h)
    std::vector<uint32_t> &PictureKept() { return m_picture; } // (for the scene export's still, to leave it)
    // One frame less (Input latency): the sprite list the game has just finished shown in this frame's picture, not the next
    // one's; nothing the game sees changed
    bool oneFrameLess = false;

    // A hash of what the game can see, for comparing runs
    uint64_t StateHash() const;
    uint64_t StateHashPart(uint32_t part, uint32_t parts) const;
    void Serialize(Archive &ar);
    void Redraw(); // (linda_video.cpp)
    void KeepNow(bool exact = false, int which = 0);
    void PutBack(int which = 0);
    struct Aside {
        std::vector<uint8_t> state;
        std::vector<uint32_t> picture;
    };
    void SetAside(Aside &to);
    void Trade(Aside &with, bool hold);

    // M68KBus
    uint8_t Read8(uint32_t address) override;
    uint16_t Read16(uint32_t address) override;
    void Write8(uint32_t address, uint8_t value) override;
    void Write16(uint32_t address, uint16_t value) override;
    uint16_t Fetch16(uint32_t address) override;
    bool IsMemory(uint32_t address) const override {
        return address < 0x800000;
    }

private:
    // The video's memory, as the CPU's words
    std::vector<uint16_t> m_palette, m_layers[2], m_sprites;
    uint16_t m_scroll[2][3] = {}; // each 038's registers: across, up, and its colours' bank and whether it is on
    uint16_t m_view[8] = {};      // the sprite chip's: where the picture is, and which half of the RAM is the list
    bool m_blankIrq = false, m_spritesWritten = false;
    uint64_t m_heard = 0; // when the watchdog last had word from the game
    // The list as the sprite chip took it as the last blank began, of the half it was told
    static constexpr unsigned kListWords = 0x2000;
    std::vector<uint16_t> m_taken;

    std::vector<uint16_t> m_dots; // the picture as colours' numbers
    std::vector<uint8_t> m_ranks; // what is in front there: the layers' tiles' priorities, and whether a sprite is
    std::vector<uint32_t> m_picture;
    std::vector<uint8_t> m_kept[4], m_traded;

    uint16_t *Video(uint32_t address);
    uint16_t ReadPort(uint32_t address);
    void Heard() {
        m_heard = cpu.cycles;
    }
    void RunTo(uint64_t until, bool exact);
    void TakeSprites(std::vector<uint16_t> &into) const;
    // (compiled twice: with and without telling `tap`)
    template <bool kSplit> void Compose(const std::vector<uint16_t> &list);
    template <bool kSplit> void DrawLayer(int layer, int number);
    template <bool kSplit> void DrawSprites(const std::vector<uint16_t> &list);
    void UpdateIrq(uint64_t at) {
        cpu.SetInterruptLevel(m_blankIrq ? 1 : 0, at);
    }
    void InterruptAck(unsigned) override {
        m_blankIrq = false;
        UpdateIrq(cpu.cycles);
    }
};

} // namespace spelunk
