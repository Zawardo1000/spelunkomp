// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// What the game program (port/main.cpp) does in the way of Seta's 68000 boards: the picture (the software
// model's, shown by the GPU: port/gpu_toaplan2.h), the training tools' memory of the game (runtime/moments.h: the whole board),
// the DIP switches and the jumper as the board's settings, and the sound.
#pragma once

#include "../machine/seta.h"
#include "../runtime/board_settings.h"
#include "../runtime/game.h"
#include "../runtime/moments.h"
#include "../runtime/state.h"
#include "gpu_toaplan2.h"
#include "hud.h"
#include "png_write.h"
#include "scene.h"
#include "scene_split.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace port {

using namespace spelunk;

struct Hw {
    static constexpr int kWidth = Seta::kWidth, kHeight = Seta::kHeight;
    // How many frames after its code ran a frame's picture is shown: hit boxes are drawn that late. Mad Shark (224 lines)
    // gives the chip its list as the next frame begins. Daioh (240) writes the list down a frame after it is made, turns
    // to it in the middle of the one after, and the chip takes it at the blank that follows
    static constexpr uint64_t kPictureLag = kHeight == 240 ? 3 : 1;
    // (nothing to take off: the sprites are taken as late as they can be)
    static constexpr bool kHasOneFrameLess = false;
    void SetOneFrameLess(bool) {}
    bool OneFrameLess() const { return false; }
    // The board's frame: 272 lines of 512 dots at 8 MHz (57.4449 Hz)
    static constexpr std::chrono::nanoseconds kFrameTime{Seta::kFrameNanoseconds};
    static constexpr int kNetMostAhead = 8;
    static constexpr const char *kStateHeader = "spelunkomp seta state 1 ";

    std::unique_ptr<Seta> &board; // (the program's: made anew at a reset)
    GpuToaplan2 gpu{Seta::kWidth, Seta::kHeight};
    bool useGpu = false, checkVideo = false;
    uint64_t renderedFrame = ~0ull;

    explicit Hw(std::unique_ptr<Seta> &board)
        : board(board) {}

    static void StartCpu(Seta &b) {
        b.mode = M68K::Mode::Native;
        if (ThisGame().start) {
            ThisGame().start(b);
        }
    }
    // Where the game's settings are: the DIP switches (runtime/board_settings.h: "dip B:low-high")
    SettingsStore Store() {
        SettingsStore store;
        store.words = board->dips;
        store.wordCount = 2;
        return store;
    }
    // The DIP switches, kept in the saves folder (the board keeps nothing else the game writes)
    uint8_t *Saved(size_t &size) {
        size = sizeof board->dips;
        return reinterpret_cast<uint8_t *>(board->dips);
    }
    bool &SavedChanged() {
        return m_changed;
    }
    void CarryOver(Seta &fresh) {
        std::memcpy(fresh.dips, board->dips, sizeof fresh.dips);
    }
    // (the board keeps nothing the game writes)
    static constexpr const char *kFlashFile = "eeprom.bin";
    std::vector<uint8_t> Flash() const {
        return {};
    }
    bool PutFlash(const std::vector<uint8_t> &) {
        return false;
    }
    // Work RAM: the game's score table is there, and lost at power off
    // (runtime/score_table.h)
    uint8_t *ScoreRam(uint32_t &base) {
        base = board->cpu.ramBase;
        return board->ram.data();
    }
    uint32_t SampleRate() const {
        return board->sound.SampleRate();
    }
    std::vector<int16_t> &Sound() {
        return board->SoundOut();
    }
    void SetTiming(int) {}

    bool Init(SDL_Window *window, bool softwareOnly, bool check) {
        checkVideo = check;
        useGpu = !softwareOnly && gpu.Init(window);
        return useGpu;
    }
    void Attach() {
        renderedFrame = ~0ull;
        if (useGpu) {
            board->Redraw();
            Render(true);
        }
    }
    void SelfTest() {}
    bool SetWindow(SDL_Window *window) {
        return !useGpu || gpu.SetWindow(window);
    }
    void OutputSize(int &width, int &height) const {
        gpu.OutputSize(width, height);
    }
    void PresentPicture(const uint32_t *pixels, int width, int height, const SDL_FRect &to) {
        gpu.PresentPicture(pixels, width, height, to);
    }
    bool VramArt(const std::string &, int, std::vector<uint32_t> &, int &, int &) {
        return false;
    }
    bool LayerArt(const std::string &, std::vector<uint32_t> &) {
        return false;
    }
    void ReadScreen(uint32_t *out) {
        board->Picture(out);
    }
    void StartShadeRead() {
        gpu.StartScreenRead(gpu.kShadeRead);
    }
    bool EndShadeRead(uint32_t *out) {
        return gpu.EndScreenRead(gpu.kShadeRead, out);
    }
    // The board's picture to the GPU (once a frame; not for frames run unseen)
    void Render(bool always = false) {
        if (!useGpu || (!always && (board->noPicture || board->frame == renderedFrame))) {
            return;
        }
        renderedFrame = board->frame;
        m_pixels.resize(static_cast<size_t>(kWidth) * kHeight);
        board->Picture(m_pixels.data());
        gpu.Render(m_pixels.data());
    }
    // ---- The scene export (port/scene.h): run only when a scene is asked for (port/scene_split.h). Back to front: the
    // two tile layers, and the sprites (those in columns, then the rest) between them or in front
    void WantScene(bool on) { // (a clip begun or ended)
        m_scene.Want(board->tap, on);
    }
    bool TakeScene(Scene &scene, int) {
        scene.width = kWidth;
        scene.height = kHeight;
        scene.frame = board->frame;
        scene.picture.resize(static_cast<size_t>(kWidth) * kHeight);
        const SceneTap &tap = m_scene.Take<false>(*board, scene.picture.data());
        SplitScene(
            scene, tap,
            [](int n) {
                static const char *const kNames[] = {"layer1", "layer2", "columns", "sprites"};
                return SplitLayer{kNames[n % 4], n % 4 < 2 ? "scroll" : "objects", 16, "\"rank\": " + std::to_string(n / 4)};
            },
            [](uint32_t c) { return c; });
        return true;
    }

    // ---- The training tools: the practice point and rewind, each moment the whole board ----
    void MakeTools() {}
    void PointSet() {
        Keep(m_point);
        m_pointSet = true;
    }
    void PointBack() {
        Put(m_point);
        moments.Clear();
    }
    void ToolsLost() {
        moments.Clear();
    }
    void TimelineKeep() {
        Keep(m_now);
        moments.Keep(m_now);
    }
    bool TimelineStepBack() {
        const std::vector<uint8_t> *then = moments.StepBack();
        if (then) {
            m_now = *then;
            Put(m_now);
        }
        return then != nullptr;
    }
    struct PointView {
        Hw &hw;
        bool IsSet() const { return hw.m_pointSet; }
        void Clear() { hw.m_pointSet = false; }
    } point{*this};
    struct TimelineView {
        Hw &hw;
        bool Begun() const { return hw.moments.Begun(); }
        void Clear() { hw.moments.Clear(); }
        uint32_t Frames() const { return hw.moments.Frames(); }
        size_t Moments() const { return hw.moments.Count(); }
        size_t Bytes() const { return hw.moments.Bytes(); }
    } timeline{*this};
    Moments moments;

    void BeforeSave() {}
    void AfterLoad() {
        board->Redraw();
        Render(true);
    }

    // ---- A frame ----
    void BeforeFrame() {
        picturesBefore = board->pictures;
    }
    // True: the game wrote no new sprite list this frame (it was late)
    bool AfterFrame(bool rewindOn) {
        if (rewindOn) {
            moments.Note();
        }
        Render();
        return board->pictures == picturesBefore;
    }
    void CheckFrame(uint64_t) {}
    void SetOverlay(const Hud &hud) {
        if (useGpu) {
            gpu.SetOverlay(hud.Any() ? hud.pixels.data() : nullptr, hud.width, hud.height);
        }
    }
    static constexpr int kAheadSlot = 2, kEarlySlot = 3;
    void BeginAhead() {
        board->KeepNow(false, kAheadSlot);
        if (useGpu) {
            gpu.AheadWork(true);
        }
    }
    void AheadFrame() {
        board->RunFrame();
        Render();
    }
    void EndAhead() {
        if (useGpu) {
            gpu.AheadWork(false);
        }
        board->PutBack(kAheadSlot);
    }
    void EarlyKeep() {
        board->KeepNow(true, kEarlySlot);
    }
    void EarlyBack() {
        board->PutBack(kEarlySlot);
        renderedFrame = ~0ull;
    }
    void EarlyDrop() {}
    // The input lag readout's looks (port/main.cpp): as the PGM's (port/hw_pgm.h)
    void LookKeep() {
        board->SetAside(m_looks[0]);
        m_lookCopy = true;
    }
    void LookIn(int which) {
        if (m_lookCopy) {
            m_looks[1] = m_looks[0];
            m_lookCopy = false;
        }
        board->Trade(m_looks[which], true);
    }
    void LookFrame(int read) {
        board->RunFrame();
        Render(true);
        LookRead(read);
    }
    bool LookReady(int read) {
        return !useGpu || gpu.ReadDone(read);
    }
    bool LookScreen(int read, uint32_t *out) {
        if (useGpu) {
            return gpu.EndScreenRead(read, out);
        }
        std::memcpy(out, m_lookScreens[read].data(), m_lookScreens[read].size() * 4);
        return true;
    }
    std::vector<uint32_t> m_lookScreens[2];
    void LookRead(int read) {
        if (useGpu) {
            gpu.StartScreenRead(read);
        } else {
            m_lookScreens[read].resize(static_cast<size_t>(kWidth) * kHeight);
            board->Picture(m_lookScreens[read].data());
        }
    }
    void LookOut(int which) {
        board->Trade(m_looks[which], false);
        Render(true);
    }
    void LookDrop() {
        m_looks[0] = {};
        m_looks[1] = {};
    }
    Seta::Aside m_looks[2];
    bool m_lookCopy = false;
    // Online play's rollback (port/netplay.h)
    void NetKeep(int which) {
        board->KeepNow(true, which);
    }
    void NetDrop(int) {}
    void NetBack(int which) {
        board->PutBack(which);
    }
    void NetFrame() {
        board->noPicture = true;
        board->RunFrame();
        board->noPicture = false;
    }
    void WindowShot(const std::string &path, int degrees, int w, int h) {
        std::vector<uint32_t> out;
        gpu.ScreenToPixels(degrees / 90, w, h, out);
        WritePng(path.c_str(), out.data(), static_cast<uint32_t>(w), static_cast<uint32_t>(h));
    }
    void PresentScreen(int degrees, const SDL_FRect &to) {
        gpu.PresentScreen(degrees / 90, to);
    }
    int Report() {
        if (getenv("SPELUNK_REPORT_STATE")) {
            fprintf(stderr, "state: frame %llu hash %016llx vram %016llx\n", static_cast<unsigned long long>(board->frame),
                    static_cast<unsigned long long>(board->StateHash()), 0ull);
        }
        return 0;
    }

private:
    SceneCapture m_scene;
    uint32_t picturesBefore = 0;
    bool m_pointSet = false, m_changed = false;
    std::vector<uint8_t> m_point, m_now;
    std::vector<uint32_t> m_pixels;
    void Keep(std::vector<uint8_t> &into) {
        into.clear();
        Archive ar(into, true);
        board->Serialize(ar);
    }
    void Put(std::vector<uint8_t> &from) {
        Archive ar(from, false);
        board->Serialize(ar);
        board->Redraw();
        Render(true);
        board->SoundOut().clear();
    }
};

} // namespace port
