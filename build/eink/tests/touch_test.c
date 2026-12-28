/* Copyright 2026 The KOBrowser Authors.
 * BSD-3-Clause (see LICENSE). */
#include "touch.h"

#undef NDEBUG
#include <assert.h>

/* Applies |flags| like the browser does, on a |w| x |h| screen. */
static void map(int flags, int rx, int ry, int w, int h, int* x, int* y) {
    *x = flags & TOUCH_SWAP_XY ? ry : rx;
    *y = flags & TOUCH_SWAP_XY ? rx : ry;
    if (flags & TOUCH_MIRROR_X) *x = w - 1 - *x;
    if (flags & TOUCH_MIRROR_Y) *y = h - 1 - *y;
}

int main(void) {
    const FBInkState libra = {.device_id = DEVICE_KOBO_LIBRA_2, .touch_swap_axes = true};
    int x, y;
    /* NickelMenu portrait, then portrait with the buttons on the other side. */
    map(kobo_touch_flags(&libra, 0), 15, 1242, 1264, 1680, &x, &y);
    assert(x == 21 && y == 1664);
    map(kobo_touch_flags(&libra, 0), 1664, 21, 1264, 1680, &x, &y);
    assert(x == 1242 && y == 15);
    map(kobo_touch_flags(&libra, 2), 1664, 21, 1264, 1680, &x, &y);
    assert(x == 21 && y == 1664);
    map(kobo_touch_flags(&libra, 2), 15, 1242, 1264, 1680, &x, &y);
    assert(x == 1242 && y == 15);

    const FBInkState other = {.device_id = DEVICE_KOBO_CLARA_2E, .touch_swap_axes = true};
    assert(kobo_touch_flags(&other, 0) == TOUCH_SWAP_XY);
    assert(kobo_touch_flags(&other, 2) == (TOUCH_SWAP_XY | TOUCH_MIRROR_X | TOUCH_MIRROR_Y));

    /* Libra 2: the raw origin is at the bottom left with buttons on
     * top, and at the top right with buttons on the bottom. */
    map(kobo_touch_flags(&libra, 1), 21, 1248, 1680, 1264, &x, &y);
    assert(x == 21 && y == 15);
    map(kobo_touch_flags(&libra, 3), 1658, 15, 1680, 1264, &x, &y);
    assert(x == 21 && y == 15);

    map(kobo_touch_flags(&libra, 1), 1658, 15, 1680, 1264, &x, &y);
    assert(x == 1658 && y == 1248);
    map(kobo_touch_flags(&libra, 3), 21, 1248, 1680, 1264, &x, &y);
    assert(x == 1658 && y == 1248);

    enum { W = 30, H = 40 };
    for (int upright = 0; upright < 8; upright++) {
        const int swap = upright & TOUCH_SWAP_XY;
        for (int rx = 0; rx < (swap ? H : W); rx++) {
            for (int ry = 0; ry < (swap ? W : H); ry++) {
                int ux, uy;
                map(upright, rx, ry, W, H, &ux, &uy);
                map(touch_flags_rotated(upright, 0), rx, ry, W, H, &x, &y);
                assert(x == ux && y == uy);
                map(touch_flags_rotated(upright, 1), rx, ry, H, W, &x, &y);
                /* FBInk mirrors in output axes, after the axis swap. */
                int mx, my;
                map(upright, ry, rx, H, W, &mx, &my);
                assert(x == mx && y == W - 1 - my);
                map(touch_flags_rotated(upright, 2), rx, ry, W, H, &x, &y);
                assert(x == W - 1 - ux && y == H - 1 - uy);
                map(touch_flags_rotated(upright, 3), rx, ry, H, W, &x, &y);
                assert(x == H - 1 - mx && y == my);
            }
        }
    }
    return 0;
}
