// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// A single asymmetric panel should read the same on the turned monitor. No ROM or window needed.
#include "../port/gadgets.h"

#include <memory>

int main() {
    auto board = std::make_unique<spelunk::Board>();
    spelunk::Game game{};
    std::vector<int> features(spelunk::AllFeatures().size());
    features.at(spelunk::FeatureIndex("gadget_controls")) = 1;
    port::Gadgets panels;
    std::vector<uint32_t> upright;
    // 360 lines fit three 112-dot columns. Give the upright panel the same width, on just one side.
    for (int side : {0, 1}) {
        SDL_FRect picture{side ? 0.f : 124.f, 0, 516, 360};
        for (int turn : {0, 90, 270, 180}) {
            if (!panels.Frame(game, *board, 0x12, 100, picture, 640, 360, features, port::OverlayOpacityOf(0), turn) ||
                panels.pixels.empty() || panels.width != 640 || panels.height != 360 || panels.bottom[1 - side]) {
                return 1;
            }
            // Read the occupied rectangle as the player sees it. The rest must be transparent.
            int left = 640, right = -1, top = 360, bottom = -1;
            for (int y = 0; y < 360; y++) {
                for (int x = 0; x < 640; x++) {
                    if (!panels.pixels[y * 640 + x]) {
                        continue;
                    }
                    left = std::min(left, x);
                    right = std::max(right, x);
                    top = std::min(top, y);
                    bottom = std::max(bottom, y);
                }
            }
            if (right < left || bottom >= panels.bottom[side] || (side ? left < 516 : right >= 124)) {
                return 2;
            }
            const int w = right - left + 1, h = bottom - top + 1;
            std::vector<uint32_t> panel;
            for (int y = top; y <= bottom; y++) {
                const auto row = panels.pixels.begin() + y * 640;
                panel.insert(panel.end(), row + left, row + right + 1);
            }
            std::vector<uint32_t> seen(panel.size());
            recomp::turn::TurnPixels(panel.data(), w, h, -turn, seen.data());
            if (!seen.front() || (!upright.empty() && upright != seen)) {
                return 3;
            }
            upright = seen;
        }
    }
}
