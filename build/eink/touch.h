/* Copyright 2026 The KOBrowser Authors.
 * BSD-3-Clause (see LICENSE).
 *
 * How raw touch coordinates map to framebuffer pixels: swap the axes first,
 * then mirror. The flags are the return value of eink_touch(). */
#ifndef EINK_TOUCH_H
#define EINK_TOUCH_H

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

#endif
