// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef UI_OZONE_PLATFORM_FBDEV_FBDEV_REFRESH_QUEUE_H_
#define UI_OZONE_PLATFORM_FBDEV_FBDEV_REFRESH_QUEUE_H_

#include <algorithm>
#include <vector>

namespace ui {

// E-ink waveform choice (values up to 3 match libeink's eink_refresh modes).
enum class RefreshMode {
  kAuto = 0,   // the page waveform (FBDEV_WAVEFORM; default REAGL, or GLRC16
               // on a color panel)
  kFast = 1,   // black & white, fast (DU): typing, taps
  kFull = 2,   // full quality (GC16)
  kFlash = 3,  // full quality with a flash, clears ghosting
  kDrag = 6,   // the page under a moving finger: DU, then a flash when still (on
               // a color panel, the page waveform and no flash)
};

// Panel updates waiting for the one in progress, one region per mode. Fast
// updates answer a finger, so they go before the others, but never twice in a
// row while another waits. The rest keep their order of arrival.
template <class Rect>
class RefreshQueue {
 public:
  struct Update {
    Rect rect;
    RefreshMode mode;
  };

  bool empty() const { return pending_.empty(); }
  void clear() { pending_.clear(); }

  void Add(const Rect& rect, RefreshMode mode) {
    auto it = Find(mode);
    if (it != pending_.end()) {
      it->rect.Union(rect);
    } else {
      pending_.push_back({rect, mode});
    }
  }

  // Must not be empty.
  Update Take() {
    auto it = Find(RefreshMode::kFast);
    if (it == pending_.end()) {
      it = pending_.begin();
    } else if (took_fast_ && pending_.size() > 1) {
      it = it == pending_.begin() ? it + 1 : pending_.begin();
    }
    const Update update = *it;
    pending_.erase(it);
    took_fast_ = update.mode == RefreshMode::kFast;
    return update;
  }

 private:
  typename std::vector<Update>::iterator Find(RefreshMode mode) {
    return std::find_if(pending_.begin(), pending_.end(),
                        [mode](const Update& u) { return u.mode == mode; });
  }

  std::vector<Update> pending_;
  bool took_fast_ = false;
};

}  // namespace ui

#endif  // UI_OZONE_PLATFORM_FBDEV_FBDEV_REFRESH_QUEUE_H_
