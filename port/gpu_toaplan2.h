// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The picture of Toaplan's second board on the GPU: for now the software model's picture (machine/gp9001.cpp), sent
// to the GPU each frame and turned and stretched to the window there (port/shaders/screen_tp2.frag). The GP9001 drawn
// by the GPU itself, as the other boards' are, is to come.
#pragma once

#include "../machine/gp9001.h"
#include "gpu_base.h"

#include <vector>

namespace spelunk {

class GpuToaplan2 : public GpuBase {
public:
    ~GpuToaplan2();
    bool Init(SDL_Window *window);
    void Shutdown();

    // The picture as the board made it (320 x 240, 32 bits each, red in the low byte)
    void Render(const uint32_t *pixels);

    void PresentScreen(int turn, const SDL_FRect &to);
    void ScreenToPixels(int turn, int width, int height, std::vector<uint32_t> &out);
    void ReadScreen(uint32_t *out);
    void StartScreenRead(int which);
    bool EndScreenRead(int which, uint32_t *out);

    uint32_t spritesDrawn = 0;

private:
    SDL_GPUTexture *m_picture = nullptr;
};

} // namespace spelunk
