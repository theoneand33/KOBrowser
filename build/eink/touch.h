/* Copyright 2026 The KOBrowser Authors.
 * BSD-3-Clause (see LICENSE).
 *
 * How raw touch coordinates map to framebuffer pixels: swap the axes first,
 * then mirror. The flags are the return value of eink_touch(). */
#ifndef EINK_TOUCH_H
#define EINK_TOUCH_H

#include "fbink.h"

enum { TOUCH_SWAP_XY = 1, TOUCH_MIRROR_X = 2, TOUCH_MIRROR_Y = 4 };

/* |upright|: the flags while the screen is upright. Returns the flags with the
 * screen turned by |rotation| quarter turns (FB_ROTATE_*, canonical). */
static inline int touch_flags_rotated(int upright, int rotation) {
    /* Match FBInk's utils/finger_trace.c. Rotation toggles the panel
     * flags in framebuffer axes, with Y flipped for CW and X for CCW. */
    static const int toggle[] = {
        0,
        TOUCH_SWAP_XY | TOUCH_MIRROR_Y,
        TOUCH_MIRROR_X | TOUCH_MIRROR_Y,
        TOUCH_SWAP_XY | TOUCH_MIRROR_X,
    };
    return upright ^ toggle[rotation & 3];
}

static inline int kobo_touch_flags(const FBInkState* state, int rotation) {
    const int upright = (state->touch_swap_axes ? TOUCH_SWAP_XY : 0) |
                        (state->touch_mirror_x ? TOUCH_MIRROR_X : 0) |
                        (state->touch_mirror_y ? TOUCH_MIRROR_Y : 0);
    /* Nickel's Libra 2 portrait framebuffer has the opposite origin from
     * FBInk's touch mapping. Its landscape origins already match. */
    if (state->device_id == DEVICE_KOBO_LIBRA_2 && !(rotation & 1)) {
        rotation ^= 2;
    }
    return touch_flags_rotated(upright, rotation);
}

#endif
