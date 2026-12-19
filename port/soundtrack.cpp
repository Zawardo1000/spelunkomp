// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
#include "soundtrack.h"

#include <SDL3/SDL.h>
#include <charconv>
#include <cstdio>
#include <fstream>
#include <string_view>

#define DR_MP3_NO_STDIO
#define DR_MP3_IMPLEMENTATION
#include "../third_party/dr_mp3.h"

namespace port {
namespace {
    // tune-5.mp3 or tune-5-stage-3.mp3. No paths from a playlist, and no guesswork from album order.
    bool Number(std::string_view &name, int &number) {
        auto result = std::from_chars(name.data(), name.data() + name.size(), number);
        if (result.ec != std::errc{} || number < 0 || number > 255) {
            return false;
        }
        name.remove_prefix(result.ptr - name.data());
        return true;
    }

    std::vector<int16_t> Decode(const std::filesystem::path &file, size_t room) {
        std::ifstream in(file, std::ios::binary | std::ios::ate);
        const auto length = in.tellg();
        if (length <= 0 || length > 32 * 1024 * 1024 || !room) {
            return {};
        }
        std::vector<uint8_t> bytes(static_cast<size_t>(length));
        if (!in.seekg(0).read(reinterpret_cast<char *>(bytes.data()), length)) {
            return {};
        }
        drmp3 mp3{};
        if (!drmp3_init_memory(&mp3, bytes.data(), bytes.size(), nullptr)) {
            return {};
        }
        const SDL_AudioSpec from{SDL_AUDIO_S16, static_cast<int>(mp3.channels), static_cast<int>(mp3.sampleRate)};
        const SDL_AudioSpec to{SDL_AUDIO_S16, 1, Soundtrack::kRate};
        SDL_AudioStream *stream = SDL_CreateAudioStream(&from, &to);
        bool ok = stream != nullptr;
        std::vector<int16_t> track;
        int16_t block[8192];
        while (ok) {
            const auto frames = drmp3_read_pcm_frames_s16(&mp3, 4096, block);
            ok = frames ? SDL_PutAudioStreamData(stream, block, static_cast<int>(frames * from.channels * sizeof(int16_t)))
                        : SDL_FlushAudioStream(stream);
            while (ok) {
                const int count = SDL_GetAudioStreamData(stream, block, sizeof block);
                if (count <= 0) {
                    ok = count == 0;
                    break;
                }
                const size_t samples = count / sizeof(int16_t);
                ok = track.size() + samples <= room;
                if (ok) {
                    track.insert(track.end(), block, block + samples);
                }
            }
            if (!frames) {
                break;
            }
        }
        SDL_DestroyAudioStream(stream);
        drmp3_uninit(&mp3);
        if (!ok || track.size() < Soundtrack::kRate / 10) {
            return {};
        }
        return track;
    }
} // namespace

void Soundtrack::Load(const std::filesystem::path &folder) {
    m_tracks.clear();
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    size_t room = 192 * 1024 * 1024 / sizeof(int16_t);
    for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
        const auto file = it->path();
        const auto utf8 = file.stem().u8string();
        const std::string stem(utf8.begin(), utf8.end());
        std::string_view name(stem);
        if ((file.extension() != ".mp3" && file.extension() != ".MP3") || !name.starts_with("tune-")) {
            continue;
        }
        name.remove_prefix(5);
        int tune = 0, stage = 0;
        if (!Number(name, tune)) {
            continue;
        }
        if (name.starts_with("-stage-")) {
            name.remove_prefix(7);
            if (!Number(name, stage) || stage == 0) {
                continue;
            }
        }
        std::error_code statusError;
        if (!name.empty() || !it->is_regular_file(statusError)) {
            continue;
        }
        auto track = Decode(file, room);
        if (track.empty()) {
            fprintf(stderr, "music: cannot use %s, keeping the board's music\n", stem.c_str());
            continue;
        }
        room -= track.size();
        fprintf(stderr, "music: %s loaded (%zu samples)\n", stem.c_str(), track.size());
        m_tracks[{tune, stage}] = std::move(track);
    }
}

const std::vector<int16_t> *Soundtrack::Find(int tune, int stage) const {
    auto it = m_tracks.find({tune, stage});
    if (stage && it == m_tracks.end()) {
        it = m_tracks.find({tune, 0});
    }
    return it == m_tracks.end() ? nullptr : &it->second;
}
} // namespace port
