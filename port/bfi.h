// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// Black frame insertion at 120 Hz or higher (120, 180, 240, 360, 480 Hz...): for each 60 Hz game frame, show the
// game's picture for one refresh (or half of the refreshes in Brighter mode) and pure black for the rest, VSynced so
// every subframe lands on its own display refresh. On a display that supports a higher valid BFI refresh rate at the
// current pixel resolution than the desktop is currently using (for example 60 Hz desktop on a 120/240 Hz screen, or
// 144 Hz on a screen that also has 120/240 Hz), full screen switches to that highest valid mode; when the desktop is
// already at the display's highest valid BFI rate (for example 4K 120 Hz), borderless full screen is kept untouched.
#pragma once

#include <SDL3/SDL.h>

#include <cmath>
#include <cstdio>

namespace port {

enum class BfiMode {
    Off = 0,
    Sharpest = 1, // 1 lit refresh + (N - 1) black refreshes
    Brighter = 2, // (N + 1) / 2 lit refreshes + the rest black (50% duty at 120/240/360/480 Hz)
};

struct BfiCadence {
    int refreshes = 1;      // display refreshes per game frame (N >= 2 when active)
    int lit = 1;            // lit (game) refreshes per game frame
    int black = 0;          // black refreshes per game frame
    double effectiveHz = 0; // displayHz / refreshes (near 60 Hz when active)

    bool active() const {
        return black > 0;
    }
};

// The subframe cadence for a display refresh rate and BFI mode. Pure, for tests: requires an integer multiple N >= 2
// of ~60 Hz (within 3 Hz of 60 Hz per game frame, so 119.88/120, 180, 239.76/240, 300, 360, 480 Hz are accepted, while
// 60, 75, 90, 144, 165 Hz are rejected rather than juddering or running far off-speed).
inline BfiCadence BfiCadenceFor(double displayHz, BfiMode mode) {
    if (mode == BfiMode::Off || displayHz < 110.0) {
        return {};
    }
    const int mult = static_cast<int>(std::lround(displayHz / 60.0));
    if (mult < 2) {
        return {};
    }
    const double effective = displayHz / static_cast<double>(mult);
    if (std::fabs(effective - 60.0) > 3.0) {
        return {};
    }
    const int lit = mode == BfiMode::Brighter ? (mult + 1) / 2 : 1;
    const int black = mult - lit;
    if (black <= 0) {
        return {};
    }
    return {mult, lit, black, effective};
}

// The best fullscreen display mode for BFI at the same pixel resolution and pixel density as `current`, or -1 if
// `current` is already the highest valid BFI refresh rate (so borderless desktop fullscreen stays untouched) or no
// valid >= 120 Hz mode exists. Pure, for tests.
inline int HighRefreshModeIndex(const SDL_DisplayMode *const *modes, int count, const SDL_DisplayMode &current) {
    const float curDensity = current.pixel_density > 0 ? current.pixel_density : 1.0f;
    const long curW = std::lround(current.w * curDensity);
    const long curH = std::lround(current.h * curDensity);
    const bool curValid = BfiCadenceFor(current.refresh_rate, BfiMode::Sharpest).active();

    int best = -1;
    float bestHz = 0;
    double bestOff = 0;
    for (int i = 0; modes && i < count; i++) {
        const SDL_DisplayMode &m = *modes[i];
        const float d = m.pixel_density > 0 ? m.pixel_density : 1.0f;
        if (std::lround(m.w * d) != curW || std::lround(m.h * d) != curH || std::fabs(d - curDensity) > 0.01f) {
            continue;
        }
        const BfiCadence c = BfiCadenceFor(m.refresh_rate, BfiMode::Sharpest);
        if (!c.active()) {
            continue;
        }
        const double off = std::fabs(c.effectiveHz - 60.0);
        const bool better = best < 0 || m.refresh_rate > bestHz + 0.5f || (std::fabs(m.refresh_rate - bestHz) <= 0.5f && off < bestOff);
        if (better) {
            best = i;
            bestHz = m.refresh_rate;
            bestOff = off;
        }
    }
    if (best < 0) {
        return -1;
    }
    if (curValid && bestHz <= current.refresh_rate + 1.0f) {
        return -1; // (desktop is already at the display's highest valid BFI refresh rate)
    }
    return best;
}

class Bfi {
public:
    // Called each frame (after ArcadeScreen::Follow) with the current window, chosen BFI mode, and whether an arcade
    // CRT mode is configured (arcade CRT modes always take precedence over BFI).
    void Follow(SDL_Window *window, BfiMode mode, bool arcadeRequested) {
        if (!window) {
            m_cadence = {};
            m_displayHz = 0;
            return;
        }
        const SDL_DisplayID display = SDL_GetDisplayForWindow(window);
        const bool full = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
        const bool changed = window != m_window || display != m_display || mode != m_mode || full != m_fullscreen ||
                             arcadeRequested != m_arcadeRequested;
        if (!changed) {
            return;
        }
        m_window = window;
        m_display = display;
        m_mode = mode;
        m_fullscreen = full;
        m_arcadeRequested = arcadeRequested;

        if (arcadeRequested) {
            m_ownsFullscreenMode = false;
            m_cadence = {};
            m_displayHz = 0;
            return;
        }

        if (mode == BfiMode::Off) {
            if (m_ownsFullscreenMode) {
                ApplyFullscreenMode(window, nullptr);
                m_ownsFullscreenMode = false;
            }
            m_cadence = {};
            m_displayHz = 0;
            m_lastLoggedActive = -1;
            return;
        }

        const SDL_DisplayMode *desktop = display ? SDL_GetCurrentDisplayMode(display) : nullptr;
        if (!desktop) {
            m_cadence = {};
            m_displayHz = 0;
            return;
        }

#ifndef __ANDROID__
        // Switch fullscreen mode only if the display supports a strictly better valid BFI refresh rate at the same
        // pixel resolution and density (never breaking HiDPI/HDR when the desktop is already at the highest BFI rate).
        int count = 0;
        SDL_DisplayMode **modes = SDL_GetFullscreenDisplayModes(display, &count);
        const int best = HighRefreshModeIndex(modes, count, *desktop);
        if (best >= 0) {
            const SDL_DisplayMode chosen = *modes[best];
            const SDL_DisplayMode *existing = SDL_GetWindowFullscreenMode(window);
            const bool same = existing && existing->w == chosen.w && existing->h == chosen.h &&
                              std::fabs(existing->refresh_rate - chosen.refresh_rate) < 0.05f &&
                              std::fabs(existing->pixel_density - chosen.pixel_density) < 0.01f;
            if (!same) {
                ApplyFullscreenMode(window, &chosen);
                fprintf(stderr, "bfi: full screen mode %dx%d at %.2f Hz\n", chosen.w, chosen.h, chosen.refresh_rate);
            }
            m_ownsFullscreenMode = true;
        } else if (m_ownsFullscreenMode) {
            ApplyFullscreenMode(window, nullptr);
            m_ownsFullscreenMode = false;
        }
        SDL_free(modes);
#endif

        const SDL_DisplayMode *activeMode = (full && SDL_GetWindowFullscreenMode(window)) ? SDL_GetWindowFullscreenMode(window) : desktop;
        m_displayHz = activeMode ? static_cast<double>(activeMode->refresh_rate) : 0.0;
        m_cadence = BfiCadenceFor(m_displayHz, mode);

        const int logKey = m_cadence.active() ? (m_cadence.refreshes * 16 + m_cadence.lit) : 0;
        if (logKey != m_lastLoggedActive) {
            m_lastLoggedActive = logKey;
            if (m_cadence.active()) {
                fprintf(stderr, "bfi: %.2f Hz (%d lit, %d black; %.2f Hz effective)\n", m_displayHz, m_cadence.lit, m_cadence.black,
                        m_cadence.effectiveHz);
            } else if (m_ownsFullscreenMode && !full) {
                fprintf(stderr, "bfi: window is on a %.2f Hz desktop; go full screen (F11) for high-refresh BFI\n", m_displayHz);
            } else {
                fprintf(stderr, "bfi: display is %.2f Hz (needs 120 Hz or a higher multiple of 60 Hz)\n", m_displayHz);
            }
        }
    }

    // Called when the window is destroyed and recreated (e.g. shader switch).
    void ResetWindow() {
        m_window = nullptr;
        m_display = 0;
        m_ownsFullscreenMode = false;
    }

    bool OwnsFullscreenMode() const {
        return m_ownsFullscreenMode;
    }
    const BfiCadence &Cadence() const {
        return m_cadence;
    }
    double DisplayHz() const {
        return m_displayHz;
    }

private:
    static void ApplyFullscreenMode(SDL_Window *window, const SDL_DisplayMode *mode) {
        const bool full = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
        if (full) {
            SDL_SetWindowFullscreen(window, false);
            SDL_SyncWindow(window);
        }
        if (!SDL_SetWindowFullscreenMode(window, mode)) {
            fprintf(stderr, "bfi: fullscreen mode: %s\n", SDL_GetError());
        }
        if (full) {
            SDL_SetWindowFullscreen(window, true);
            SDL_SyncWindow(window);
        }
    }

    SDL_Window *m_window = nullptr;
    SDL_DisplayID m_display = 0;
    BfiMode m_mode = BfiMode::Off;
    bool m_fullscreen = false;
    bool m_arcadeRequested = false;
    bool m_ownsFullscreenMode = false;
    int m_lastLoggedActive = -1;
    double m_displayHz = 0;
    BfiCadence m_cadence;
};

} // namespace port
