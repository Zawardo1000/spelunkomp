// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
#include "gpu_toaplan2.h"

#include "shaders.inc"

#include <cstdio>
#include <cstring>

namespace spelunk {

namespace {
    constexpr int kW = Gp9001::kWidth, kH = Gp9001::kHeight;
}

GpuToaplan2::~GpuToaplan2() {
    Shutdown();
}

void GpuToaplan2::Shutdown() {
    if (!m_device) {
        return;
    }
    SDL_WaitForGPUIdle(m_device);
    if (m_picture) {
        SDL_ReleaseGPUTexture(m_device, m_picture);
    }
    m_picture = nullptr;
    Close();
}

bool GpuToaplan2::Init(SDL_Window *window) {
    if (!Open(window)) {
        return false;
    }
    m_picture = MakeTexture(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, kW, kH, SDL_GPU_TEXTUREUSAGE_SAMPLER);
    SDL_GPUShader *screen = MakeShader(k_screen_tp2_frag_spirv, sizeof k_screen_tp2_frag_spirv, k_screen_tp2_frag_msl, true, 1, 1);
    // (the base keeps the screen's shader: the window's pipeline, made again for another window)
    const bool ok = m_picture && screen && SetScreenShader(screen);
    if (!ok) {
        fprintf(stderr, "gpu: could not be set up: %s\n", SDL_GetError());
        Shutdown();
        return false;
    }
    return true;
}

void GpuToaplan2::Render(const uint32_t *pixels) {
    void *data = MapUpload(kW * kH * 4);
    std::memcpy(data, pixels, kW * kH * 4);
    SDL_UnmapGPUTransferBuffer(m_device, m_upload);
    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(m_device);
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
    UploadRows(copy, m_picture, 0, 0, kW, kH);
    SDL_EndGPUCopyPass(copy);
    SubmitWork(cmd);
}

void GpuToaplan2::PresentScreen(int turn, const SDL_FRect &to) {
    const int32_t params[4] = {turn, 0, 0, 0};
    Present(m_screenPipeline, m_picture, params, to, true);
}

void GpuToaplan2::ScreenToPixels(int turn, int width, int height, std::vector<uint32_t> &out) {
    const int32_t params[4] = {turn, 0, 0, 0};
    PresentToPixels(m_screenPipeline, m_picture, params, width, height, out);
}

void GpuToaplan2::ReadScreen(uint32_t *out) {
    Download(m_picture, 0, 0, kW, kH, out, kW * kH * 4);
}

void GpuToaplan2::StartScreenRead(int which) {
    StartRead(which, m_picture, 0, 0, kW, kH, kW * kH * 4);
}

bool GpuToaplan2::EndScreenRead(int which, uint32_t *out) {
    return EndRead(which, out, kW * kH * 4);
}

} // namespace spelunk
