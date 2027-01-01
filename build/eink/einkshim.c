/* Copyright 2026 The KOBrowser Authors.
 * This file: BSD-3-Clause (see LICENSE). The libeink-*.so libraries built from
 * it link FBInk statically and are distributed under GPL-3.0-or-later, like
 * FBInk itself (see THIRD_PARTY_NOTICES.md).
 *
 * libeink.so: a small, stable C interface between Chromium's fbdev Ozone
 * platform and FBInk (https://github.com/NiLuJe/FBInk), which knows the e-ink
 * refresh ioctls of every Kindle and Kobo (i.MX mxcfb, MediaTek hwtcon,
 * Allwinner sunxi). Built once per FBInk target (KOBO=1, KINDLE=1) by
 * build/eink/build.sh; the browser dlopen()s it, so Chromium never sees
 * FBInk's own (versioned) structures.
 *
 *   int eink_init(void)                      0 on success
 *   int eink_refresh(top, left, w, h, mode)  region in framebuffer pixels
 *   int eink_wait(void)                      waits until the last refresh
 *                                            is on the panel
 *   const char* eink_device(void)            e.g. "Libra 2"
 *   int eink_touch(void)                     touch mapping (touch.h) for the
 *                                            rotation at eink_init(), or -1
 *                                            if unknown (Kindle)
 *   int eink_color(void)                     1 if the panel has a color filter
 *                                            (Kaleido) and the framebuffer
 *                                            holds colors, else 0
 *
 * mode: 0 auto (the controller picks), 1 fast black & white (DU),
 *       2 full quality (GC16), 3 full quality with a flash (clears ghosting),
 *       4 grayscale partial (GL16), 5 grayscale partial with ghosting
 *       reduction (REAGL; GL16 where the panel has none).
 * Where eink_color() is 1, modes 3 and 5 use the waveforms made for color
 * panels instead: GCC16 and GLRC16.
 */
#include <stdbool.h>
#include <string.h>

#include "fbink.h"
#include "touch.h"

#define EINK_EXPORT __attribute__((visibility("default")))

static int fd = -1;
static FBInkConfig cfg;
static FBInkState state;

EINK_EXPORT int eink_init(void) {
    if (fd >= 0) return 0;
    fd = fbink_open();
    if (fd < 0) return -1;
    memset(&cfg, 0, sizeof cfg);
    cfg.is_quiet = true;
    if (fbink_init(fd, &cfg) < 0) {
        fbink_close(fd);
        fd = -1;
        return -1;
    }
    fbink_get_state(&cfg, &state);
    return 0;
}

EINK_EXPORT int eink_color(void) {
    return fd >= 0 && state.has_color_panel && state.bpp > 8;
}

EINK_EXPORT int eink_refresh(int top, int left, int width, int height, int mode) {
    if (fd < 0 || width <= 0 || height <= 0) return -1;
    FBInkConfig c = cfg;
    const bool color = eink_color();
    switch (mode) {
        case 1: c.wfm_mode = WFM_DU; break;
        case 2: c.wfm_mode = WFM_GC16; break;
        case 3: c.wfm_mode = color ? WFM_GCC16 : WFM_GC16; c.is_flashing = true; break;
        case 4: c.wfm_mode = WFM_GL16; break;
        case 5:
            c.wfm_mode = color ? WFM_GLRC16 : WFM_REAGL;
            /* The drivers expect GLRC16 as a FULL update, which is what
             * is_flashing asks for. It is a REAGL waveform, so that isn't a
             * black flash, but KOReader saw repaints blink on Kindles. */
            c.is_flashing = color;
            break;
        default: c.wfm_mode = WFM_AUTO; break;
    }
    int rc = fbink_refresh(fd, (uint32_t)top, (uint32_t)left, (uint32_t)width, (uint32_t)height, &c);
    if (rc < 0 && mode == 5) {  /* no REAGL on this panel */
        c.wfm_mode = WFM_GL16;
        c.is_flashing = false;
        rc = fbink_refresh(fd, (uint32_t)top, (uint32_t)left, (uint32_t)width, (uint32_t)height, &c);
    }
    return rc;
}

EINK_EXPORT int eink_wait(void) {
    return fd >= 0 ? fbink_wait_for_complete(fd, LAST_MARKER) : -1;
}

EINK_EXPORT int eink_touch(void) {
#ifdef FBINK_FOR_KOBO
    if (fd < 0) return -1;
    const int upright = (state.touch_swap_axes ? TOUCH_SWAP_XY : 0) |
                        (state.touch_mirror_x ? TOUCH_MIRROR_X : 0) |
                        (state.touch_mirror_y ? TOUCH_MIRROR_Y : 0);
    return touch_flags_rotated(upright, fbink_rota_native_to_canonical(state.current_rota));
#else
    return -1;  /* FBInk has no touch data for Kindles. */
#endif
}

EINK_EXPORT const char* eink_device(void) {
    return fd >= 0 ? state.device_name : "";
}
