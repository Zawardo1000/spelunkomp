// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Seta's 68000 boards (1989 to 1995), as Daioh's and Mad Shark's are: a 68000 at 16 MHz with 64 KB of work RAM, two layers
// of 16 x 16 tiles (an X1-012 each), an X1-001 (512 sprites, and 16 columns of them that make a layer), 1,536 colours, and
// an X1-010 for sound (machine/seta_sound.h); no second CPU. The games differ in their maps, in the tiles' depth (4 bits or
// 6), in the lines shown (240 or 224) and in their interrupts (docs/SETA.md):
//
//              work RAM   controls   switches   layers' order   X1-010    interrupts
//   Daioh      100000     400000     600000     500003          C00000    1 at line 240, 2 at line 112
//   Mad Shark  200000     500000     500008     600003          D00000    2 at line 240, 4 from an 8254 at C00000
//
//   on both: 700400 the palette   800000, 880000 the layers' RAM   900000, 980000 their registers
//            A00000 the sprites' heights and the X1-001's registers   B00000 the sprites
//
// The memory maps, the switches and the formats are as MAME's seta.cpp, x1_001.cpp and x1_012.cpp have them (BSD-3-Clause;
// Luca Elia, David Haywood, Nicola Salmoria and others), by way of Japhei's Daioh and Mad Shark PC ports. The frame, and when
// the chips take what they draw, are as Arcade-Seta_MiSTer has them (ppriest; the facts only).
#pragma once

#include "inputs.h"
#include "m68k.h"
#include "scene_tap.h"
#include "seta_sound.h"

#include <cstring>
#include <vector>

namespace spelunk {

class Archive;

class Seta : public M68KBus {
public:
#ifdef SPELUNK_SCREEN_HEIGHT
    static constexpr int kWidth = 384, kHeight = SPELUNK_SCREEN_HEIGHT;
#else
    static constexpr int kWidth = 384, kHeight = 240;
#endif

    Seta();

    enum class Map { Daioh, MadShark };
    Map map = Map::Daioh;

    M68K cpu;
    SetaSound sound;
    std::vector<uint8_t> ram;     // 64 KB, big-endian as the board holds it
    std::vector<uint8_t> program; // as the CPU sees it (big-endian)
    std::vector<uint8_t> tiles[2]; // each layer's, 16 x 16, a byte a pixel
    std::vector<uint8_t> sprites;  // the same
    // The switches as the CPU reads them (0: on): its first port in the high byte and its second in the low; then the
    // board's jumper (bit 0: the coin port's bit 7)
    uint16_t dips[2] = {0xFFFF, 0};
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

    // One frame of the board's time, from the beginning of line 240 to the next: 272 lines of 512 dots at 8 MHz (57.4449
    // Hz), as measured on a board with the same chips (docs/SETA.md). The layers are taken as the blank begins, the
    // sprites 5 lines before the count of lines wraps
    void RunFrame();
    static constexpr uint64_t kCpuKHz = 16000;
    static constexpr unsigned kLines = 272, kLineCycles = 1024, kFirstLine = 240;
    static constexpr uint64_t kFrameCycles = uint64_t{kLines} * kLineCycles;
    static constexpr uint64_t kFrameNanoseconds = kFrameCycles * 1000000 / kCpuKHz; // 17,408,000
    static constexpr int kTop = (256 - kHeight) / 2;                                // the first line shown
    static uint64_t FrameStart(uint64_t frame) {
        return frame * kFrameCycles;
    }
    uint64_t frame = 0;
    // Frames in which the game wrote to the sprite list (its own speed: one a frame when it keeps up)
    uint32_t pictures = 0;
    bool spritesWritten = false;
    // The picture on show: 32 bits a pixel, red in the low byte
    void Picture(uint32_t *out) const {
        std::memcpy(out, m_picture.data(), m_picture.size() * 4);
    }
    bool noPicture = false;
    static constexpr bool oneFrameLess = false; // (the sprites are taken as late as they can be: nothing to take off)
    SceneTap *tap = nullptr; // (a scene wanted: the picture is told to it as it is drawn; scene_tap.h)
    std::vector<uint32_t> &PictureKept() { return m_picture; } // (for the scene export's still, to leave it)

    // A hash of what the game can see, for comparing runs
    uint64_t StateHash() const;
    uint64_t StateHashPart(uint32_t part, uint32_t parts) const;
    void Serialize(Archive &ar);
    void Redraw(); // (seta_video.cpp)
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
        return address < 0x300000 || (address >= 0x700000 && address < 0x900000) || (address >= 0xB00000 && address < 0xB14000);
    }

private:
    // The video's memory, as the CPU's words (with the RAM beside what the chips use, which the games' tests walk)
    std::vector<uint16_t> m_palette, m_layers[2], m_sprites;
    uint8_t m_heights[0x300] = {}, m_spriteControl[4] = {};
    uint16_t m_scroll[2][3] = {};
    uint16_t m_spare = 0; // (a word of RAM at A80000)
    uint8_t m_order = 0;  // which layer is in front, and where the sprites go
    uint8_t m_lastShot = 0;
    bool m_irq[3] = {}; // (Daioh's lines 240 and 112; Mad Shark's line 240 and timer)
    bool m_spritesWritten = false;
    bool m_turned = false, m_ownTurn = false; // the game has turned to its list's other half (since the last taken; ever)

    // What the chips have taken to draw this frame from
    struct Taken {
        uint16_t layers[2][0x1000], scroll[2][3];
        uint16_t sprites[0x800];
        uint8_t heights[0x300], control[4];
        uint8_t order, pad[3];
    } m_taken = {};

    // The 8254's first counter (1 MHz: a count every 16 of the CPU's cycles), whose rise is an interrupt
    static constexpr uint64_t kNever = ~uint64_t{0}, kCountCycles = 16;
    struct Timer {
        uint64_t riseAt = ~uint64_t{0};
        uint32_t count = 0;
        uint8_t mode = 0, access = 3, low = 0, wroteLow = 0, readLow = 0, pad[7] = {};
    } m_timer;
    void WriteTimer(unsigned reg, uint8_t value);
    uint8_t ReadTimer(unsigned reg);
    void TimerRose();

    std::vector<uint16_t> m_dots; // the picture as colours' numbers
    std::vector<uint32_t> m_picture;
    int m_lines = 0; // of the picture given its colours so far
    std::vector<uint8_t> m_kept[4], m_traded;

    uint8_t ReadPort(uint32_t address);
    void WritePort(uint32_t address, uint8_t value);
    void WriteVideo(uint32_t address, uint16_t value, uint16_t mask);
    void RunTo(uint64_t until, bool exact);
    void TakeLayers();
    void TakeSprites();
    void DrawLinesTo(int line);
    // (compiled twice: with and without telling `tap`)
    template <bool kSplit> void Compose();
    template <bool kSplit> void DrawLayer(int layer, bool under, int number);
    template <bool kSplit> void DrawColumns(int number);
    template <bool kSplit> void DrawSprites(int number);
    template <bool kSplit> void DrawTile(uint32_t code, uint16_t colour, bool flipX, bool flipY, int x, int y, int number);
    void UpdateIrq(uint64_t at);
    void InterruptAck(unsigned level) override;
};

} // namespace spelunk
