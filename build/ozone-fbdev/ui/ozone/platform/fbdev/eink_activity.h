// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef UI_OZONE_PLATFORM_FBDEV_EINK_ACTIVITY_H_
#define UI_OZONE_PLATFORM_FBDEV_EINK_ACTIVITY_H_

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <string_view>

namespace ui {

inline bool LowMemoryProfile() {
  static const bool enabled = [] {
    const char* value = std::getenv("KOBROWSER_LOW_MEMORY");
    return value && std::string_view(value) == "1";
  }();
  return enabled;
}

// KOBrowser composites in the browser process. The input and window threads
// publish activity to Viz without scheduling periodic work on an idle page.
class EinkActivity {
 public:
  using Clock = std::chrono::steady_clock;
  enum class State { kReading, kLoading, kTyping, kScrolling, kDragging, kTapping };

  // Typing only draws a line of text, so more frames cost little.
  static constexpr int kTypingFps = 10;

  explicit EinkActivity(bool low_memory = LowMemoryProfile())
      : normal_fps_(low_memory ? 3 : 5), scroll_fps_(low_memory ? 6 : 8) {}

  void SetLoading(bool loading) { loading_.store(loading); }
  void Scroll(Clock::time_point now = Clock::now()) {
    // Include the next frame even when the gesture ends between swaps.
    const auto until = now + std::chrono::milliseconds(350);
    scroll_until_.store(until.time_since_epoch().count());
  }
  // A finger moves the page. Showing the movement matters more than its looks:
  // a gray panel draws it in black and white and cleans up afterwards.
  void Drag(Clock::time_point now = Clock::now()) {
    Scroll(now);
    drag_until_.store(scroll_until_.load());
  }
  // A button turned the page. The next frames show the new page, not the answer
  // to the tap: the fast waveform would leave the old page behind wherever the
  // new one is gray.
  void TurnPage(Clock::time_point now = Clock::now()) {
    tap_until_.store(0);
    drag_until_.store(0);
    Scroll(now);
  }
  // A toolbar button or menu changed in answer to a finger.
  void Tap(Clock::time_point now = Clock::now()) {
    // The change is drawn up to two frames later: one to reach the next frame,
    // one more while the page in the same window is busy. At 3 Hz: 667 ms.
    const auto until = now + std::chrono::milliseconds(700);
    tap_until_.store(until.time_since_epoch().count());
  }
  // A key of the on-screen keyboard that edits text or moves the cursor, or
  // the keyboard opening: Viz picks up a new rate at the next swap, so the
  // first letter needs a frame before it.
  void Type(Clock::time_point now = Clock::now()) {
    const auto until = now + std::chrono::milliseconds(1500);
    type_until_.store(until.time_since_epoch().count());
  }
  State Get(Clock::time_point now = Clock::now()) const {
    if (now.time_since_epoch().count() < tap_until_.load()) {
      return State::kTapping;
    }
    if (now.time_since_epoch().count() < drag_until_.load()) {
      return State::kDragging;
    }
    if (now.time_since_epoch().count() < scroll_until_.load()) {
      return State::kScrolling;
    }
    if (now.time_since_epoch().count() < type_until_.load()) {
      return State::kTyping;
    }
    return loading_.load() ? State::kLoading : State::kReading;
  }

  int FramesPerSecond(Clock::time_point now = Clock::now()) const {
    const State state = Get(now);
    if (state == State::kTyping) {
      return kTypingFps;
    }
    return state == State::kScrolling || state == State::kDragging ||
                   state == State::kTapping
               ? scroll_fps_
               : normal_fps_;
  }

 private:
  const int normal_fps_;
  const int scroll_fps_;
  std::atomic<bool> loading_{false};
  std::atomic<Clock::rep> scroll_until_{0};
  std::atomic<Clock::rep> drag_until_{0};
  std::atomic<Clock::rep> tap_until_{0};
  std::atomic<Clock::rep> type_until_{0};
};

inline EinkActivity eink_activity;

}  // namespace ui

#endif  // UI_OZONE_PLATFORM_FBDEV_EINK_ACTIVITY_H_
