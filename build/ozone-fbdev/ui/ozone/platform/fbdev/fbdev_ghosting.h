// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef UI_OZONE_PLATFORM_FBDEV_FBDEV_GHOSTING_H_
#define UI_OZONE_PLATFORM_FBDEV_FBDEV_GHOSTING_H_

#include <cstdint>

namespace ui {

// Decides when the panel needs a flash. Every update without one leaves a
// little of the previous image behind, and another update without a flash does
// not remove it: the controller skips pixels whose value stays the same.
// Counts the area changed since the last flash, so a turned page weighs more
// than a typed letter.
class Ghosting {
 public:
  // Flash after |screens| screens' worth of changes; 0 or less never flashes.
  Ghosting(int64_t screen_area, int screens)
      : limit_(screens > 0 ? screen_area * screens : 0) {}

  void Add(int64_t area) { drawn_ += area; }
  bool NeedsFlash() const { return limit_ > 0 && drawn_ >= limit_; }
  void Flashed() { drawn_ = 0; }

 private:
  const int64_t limit_;
  int64_t drawn_ = 0;
};

}  // namespace ui

#endif  // UI_OZONE_PLATFORM_FBDEV_FBDEV_GHOSTING_H_
