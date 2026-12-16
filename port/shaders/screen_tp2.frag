#version 450
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The screen of Toaplan's second board: the 320 x 240 picture (the board's software model's, port/gpu_toaplan2.h),
// turned to stand as the player wants it and stretched over the viewport
layout(set = 2, binding = 0) uniform sampler2D picture;
layout(set = 3, binding = 0) uniform Params {
    ivec4 turn; // x: the turn in quarter turns clockwise
} u;
layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 o_colour;

void main() {
    const int turn = u.turn.x;
    const ivec2 size = (turn & 1) != 0 ? ivec2(240, 320) : ivec2(320, 240);
    const ivec2 t = clamp(ivec2(v_uv * vec2(size)), ivec2(0), size - 1);
    ivec2 p = t;
    if (turn == 1) {
        p = ivec2(t.y, 239 - t.x);
    } else if (turn == 2) {
        p = ivec2(319 - t.x, 239 - t.y);
    } else if (turn == 3) {
        p = ivec2(319 - t.y, t.x);
    }
    o_colour = vec4(texelFetch(picture, p, 0).rgb, 1.0);
}
