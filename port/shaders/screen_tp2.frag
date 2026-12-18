#version 450
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// The screen of a board whose picture is its software model's (Toaplan's second board's 320 x 240,
// port/gpu_toaplan2.h; Psikyo's SH-2 boards' 320 x 224, port/gpu_psikyosh.h): turned to stand as the player wants it
// and stretched over the viewport
layout(set = 2, binding = 0) uniform sampler2D picture;
layout(set = 3, binding = 0) uniform Params {
    ivec4 turn; // x: the turn in quarter turns clockwise
} u;
layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 o_colour;

void main() {
    const int turn = u.turn.x;
    const ivec2 own = textureSize(picture, 0);
    const ivec2 size = (turn & 1) != 0 ? own.yx : own;
    const ivec2 t = clamp(ivec2(v_uv * vec2(size)), ivec2(0), size - 1);
    ivec2 p = t;
    if (turn == 1) {
        p = ivec2(t.y, own.y - 1 - t.x);
    } else if (turn == 2) {
        p = ivec2(own.x - 1 - t.x, own.y - 1 - t.y);
    } else if (turn == 3) {
        p = ivec2(own.x - 1 - t.y, t.x);
    }
    o_colour = vec4(texelFetch(picture, p, 0).rgb, 1.0);
}
