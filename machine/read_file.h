// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp; from cps2recomp: https://github.com/tmcleroy/cps2recomp
// A file's whole contents
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace spelunk {

// A path from its UTF-8 text (C++17 too, which the launcher is built as)
inline std::filesystem::path PathOfUtf8(const std::string &text) {
#ifdef __cpp_lib_char8_t
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
#else
    return std::filesystem::u8path(text);
#endif
}

// A file opened by its path as the port keeps paths, UTF-8 text: on Windows by its wide name (its fopen reads a name in the
// system's code page, so nothing under a user's folder with an accent in its name would open)
inline FILE *OpenFile(const std::string &path, const char *mode) {
#ifdef _WIN32
    return _wfopen(PathOfUtf8(path).c_str(), std::wstring(mode, mode + std::strlen(mode)).c_str());
#else
    return fopen(path.c_str(), mode);
#endif
}

// A file written whole beside its place put there, over the one before. (Not std::rename: on Windows that fails where
// there is a file already, so only the first of a game's saves would ever be kept)
inline bool ReplaceFileWith(const std::string &fresh, const std::string &path) {
    std::error_code error;
    std::filesystem::rename(PathOfUtf8(fresh), PathOfUtf8(path), error);
    return !error;
}

inline bool ReadWholeFile(const std::string &path, std::vector<uint8_t> &data) {
    FILE *f = OpenFile(path, "rb");
    if (!f) {
        return false;
    }
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    data.resize(size > 0 ? static_cast<size_t>(size) : 0);
    const size_t got = fread(data.data(), 1, data.size(), f);
    fclose(f);
    return got == data.size();
}

} // namespace spelunk
