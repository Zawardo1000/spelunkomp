#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
#
# The one change the releases make to SDL's source (lib.sh's sdl_source runs it on the unpacked archive):
# Razer's Panthera arcade sticks get no rumble and light packets. They have neither, and the PS4 one never answers the
# packet SDL's PS4 driver sends as it opens a stick, so the write waits until Linux gives up on it, 5 seconds: SDL reads
# nothing from the stick until then, and a program that ends sooner waits for it. SDL leaves the Victrix FS Pro out for
# the same reason, and this adds to its list. Nothing else changes: the same driver, buttons and names.
#   tools/release/patch_sdl.py path/to/SDL3-source
import os
import sys

path = os.path.join(sys.argv[1], "src/joystick/hidapi/SDL_hidapi_ps4.c")
old = """    device->joystick_type = joystick_type;
    device->type = SDL_GAMEPAD_TYPE_PS4;
"""
new = """    // (spelunkomp: tools/release/patch_sdl.py)
    if (device->vendor_id == USB_VENDOR_RAZER &&
        (device->product_id == USB_PRODUCT_RAZER_PANTHERA ||
         device->product_id == USB_PRODUCT_RAZER_PANTHERA_EVO)) {
        ctx->vibration_supported = false;
        ctx->effects_supported = false;
    }

"""
with open(path, encoding="utf-8", newline="") as f:
    text = f.read()
if new in text:
    sys.exit(0)
if text.count(old) != 1:
    sys.exit("patch_sdl.py: %s is not as expected: look at the change again for this SDL" % path)
with open(path, "w", encoding="utf-8", newline="") as f:
    f.write(text.replace(old, new + old))
