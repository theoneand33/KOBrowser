/* Copyright 2026 The KOBrowser Authors.
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 *
 * What libeink asks of the panel, on gray and color ones. FBInk is replaced by
 * the functions below, which record the request. */
#undef NDEBUG
#include <assert.h>
#include <stdbool.h>
#include <string.h>

#include "fbink.h"

int eink_init(void);
int eink_color(void);
int eink_refresh(int top, int left, int width, int height, int mode);

static FBInkState panel;
static WFM_MODE_INDEX_T rejected = WFM_MAX;
static WFM_MODE_INDEX_T waveform;
static bool full;

int fbink_open(void) { return 3; }
int fbink_close(int fd) { (void)fd; return 0; }
int fbink_init(int fd, const FBInkConfig* c) { (void)fd; (void)c; return 0; }
void fbink_get_state(const FBInkConfig* c, FBInkState* s) { (void)c; *s = panel; }
int fbink_wait_for_complete(int fd, uint32_t marker) { (void)fd; (void)marker; return 0; }
int fbink_refresh(int fd, uint32_t top, uint32_t left, uint32_t width, uint32_t height,
                  const FBInkConfig* c) {
    (void)fd; (void)top; (void)left; (void)width; (void)height;
    waveform = c->wfm_mode;
    full = c->is_flashing;
    return waveform == rejected ? -1 : 0;
}

static void expect(int mode, WFM_MODE_INDEX_T want, bool want_full) {
    assert(eink_refresh(0, 0, 10, 10, mode) == 0);
    assert(waveform == want);
    assert(full == want_full);
}

int main(int argc, char** argv) {
    (void)argv;
    /* The library keeps the state of the panel it opened: one per process. */
    const int kind = argc - 1;  /* 0 gray, 1 color, 2 color panel drawn in gray */
    panel.has_color_panel = kind > 0;
    panel.bpp = kind == 1 ? 32 : 8;
    assert(eink_color() == 0);  /* not open yet */
    assert(eink_init() == 0);
    assert(eink_color() == (kind == 1));

    expect(1, WFM_DU, false);
    expect(2, WFM_GC16, false);
    expect(4, WFM_GL16, false);
    if (kind == 1) {
        expect(3, WFM_GCC16, true);
        expect(5, WFM_GLRC16, true);
        rejected = WFM_GLRC16;
    } else {
        expect(3, WFM_GC16, true);
        expect(5, WFM_REAGL, false);
        rejected = WFM_REAGL;
    }
    expect(5, WFM_GL16, false);  /* the fallback must not flash */
    return 0;
}
