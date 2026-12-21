// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// A save written over the one before (machine/read_file.h), as the EEPROM, scores, flash, states and replays are, in a
// folder with an accent in its name too: on Windows std::rename puts no file over another, so only the first was kept.
// No game data. Built only when asked for (ninja save-file-test); CI runs it.
#include "../machine/read_file.h"

using namespace spelunk;

int main() {
    const std::u8string name = u8"spelunk-save-file-test-\u00e9\u6597";
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / std::filesystem::path(name);
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    const std::u8string whole = (folder / "eeprom.bin").u8string();
    const std::string path(whole.begin(), whole.end()), temp = path + ".new";
    int failed = 0;
    for (const uint8_t value : {1, 2, 3}) {
        FILE *f = OpenFile(temp, "wb");
        bool ok = f && fwrite(&value, 1, 1, f) == 1;
        ok = f && fclose(f) == 0 && ok && ReplaceFileWith(temp, path);
        std::vector<uint8_t> data;
        ok = ok && ReadWholeFile(path, data) && data.size() == 1 && data[0] == value && !std::filesystem::exists(folder / "eeprom.bin.new");
        printf("%s: save %d kept\n", ok ? "ok" : "FAIL", value);
        failed += !ok;
    }
    std::filesystem::remove_all(folder);
    return failed ? 1 : 0;
}
