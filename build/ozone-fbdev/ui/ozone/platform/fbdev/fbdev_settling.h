// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef UI_OZONE_PLATFORM_FBDEV_FBDEV_SETTLING_H_
#define UI_OZONE_PLATFORM_FBDEV_FBDEV_SETTLING_H_

namespace ui {

// What an update leaves to do once the screen is still.
enum class Cleanup {
  kNone,    // it was already drawn in its final quality
  kRedraw,  // draw it again in full quality
  kFlash,   // only a flash clears what it left behind
};

// The updates since the screen was last still. Every redraw is visible to the
// reader, so it covers only what needs one.
template <class Rect>
class Settling {
 public:
  void Add(const Rect& rect, Cleanup cleanup) {
    changed_.Union(rect);
    if (cleanup != Cleanup::kNone) {
      unclean_.Union(rect);
    } else if (cleanup_ == Cleanup::kRedraw && rect.Contains(unclean_)) {
      // Drawn over in final quality: nothing is left to redraw.
      unclean_ = Rect();
      cleanup_ = Cleanup::kNone;
    }
    if (cleanup > cleanup_) {
      cleanup_ = cleanup;
    }
  }

  // Everything drawn, for counting ghosting.
  const Rect& changed() const { return changed_; }
  // The part to clean up, and how. Empty when cleanup() is kNone.
  const Rect& unclean() const { return unclean_; }
  Cleanup cleanup() const { return cleanup_; }

 private:
  Rect changed_;
  Rect unclean_;
  Cleanup cleanup_ = Cleanup::kNone;
};

}  // namespace ui

#endif  // UI_OZONE_PLATFORM_FBDEV_FBDEV_SETTLING_H_
